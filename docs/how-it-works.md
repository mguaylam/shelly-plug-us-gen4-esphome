# How it works

<img src="images/flash-layout.svg" alt="Flash layout before and after the conversion" width="760">

A Shelly Gen4 keeps its partition table at `0x10000`; ESPHome expects it at
`0x8000`. Changing the table means replacing the bootloader too, which no normal
update does. The zip therefore installs a small one-time firmware, the
*intermediate*, that carries the whole ESPHome image and rewrites the flash from
the inside. Nothing is downloaded during the conversion.

```mermaid
flowchart TD
    A[Shelly OS in slot 1] -->|zip uploaded| B[Intermediate starts from slot 0]
    B --> C{All checks pass?}
    C -->|no| R[Shelly OS is restored]
    C -->|yes| D[Write and verify ESPHome]
    D --> E[Copy the meter calibration, erase the keys]
    E --> F[Write the new partition table]
    F --> G[Write the bootloader, last]
    G --> H[ESPHome starts, ready for adoption]
    D & E & F -.->|reset or power cut| B
```

## Safety

- **Checks first.** Chip, flash size, running slot, bootloader and the integrity
  of every embedded part are verified before Shelly OS is touched. If one fails,
  or if the intermediate crashes three times, Shelly OS is put back.
- **Every step can be repeated.** Until the bootloader is written, the old one
  still starts the intermediate, which begins again and skips what is done.
- **One short critical moment.** Losing power while the bootloader is being
  written, about 0.5 to 0.8 s, leaves a device that cannot start.
- **No return after that.** The factory data is erased, and the space it used
  belongs to ESPHome's `nvs`.

## From an ESPHome that kept Shelly's layout

A plug already converted with
[automatous-io](https://github.com/automatous-io/shelly-gen4-esphome) runs ESPHome
with the table still at `0x10000`. The intermediate can be sent to it as a normal
ESPHome update, without going back to Shelly OS:

```sh
esphome upload plug.yaml --device PLUG-IP --file intermediate/build/intermediate.bin
```

- It must land in slot 0. If ESPHome runs from slot 0 itself, the intermediate
  lands in slot 1, refuses, and the previous ESPHome comes back. Upload the
  current ESPHome firmware once more, wait 2 minutes, then try again.
- Until all checks pass, any reset brings the previous ESPHome back.
- The saved settings are erased, and `build.sh` embeds the image for adoption,
  which starts its own hotspot. To embed your own configuration, compile it, give
  its `firmware.factory.bin` to `make_payload.py` with a folder name such as
  `payload-mine`, and build with `idf.py -B build-mine -DPAYLOAD=payload-mine build`.
  That image holds your Wi-Fi password: do not share it.
- For the Plug US Gen4 only. The intermediate cannot tell the model.

## Meter calibration

Shelly OS can hold calibration values specific to one device at `0x7F1000`. The
one plug read so far has none and uses constants built into the firmware for the
model. If values exist, the intermediate copies them to `nvs`, and the
[`shelly_calibration`](../components/shelly_calibration) component applies them
to ESPHome's `bl0942`. An ESPHome factory reset erases that copy; the model
constants are then used.

## What was tested

On an ESP32-C6 board with 8 MB of flash (chip revision 0.2), running the official
Plug US Gen4 firmware:

| Test | Result |
|---|---|
| Conversion from 2.2.0 and 2.2.2, slot 1, with the requests the web page sends | ESPHome runs, flash contents as intended |
| Resets at random moments, bootloader write excluded | Always completed |
| Failed check, repeated crash or hang before Shelly OS is overwritten | Shelly OS restored |
| Failure after Shelly OS is overwritten | Tried again and completed |
| Zip uploaded from slot 0 | Nothing converted, Shelly OS keeps running |
| Sent by Wi-Fi from an ESPHome in Shelly's layout (bootloader of automatous-io v1.5.2) | Converted, back on Wi-Fi, next update works |
| The same, landing in slot 1, or with a failed check or a crash | Previous ESPHome comes back |
| Discovery, then an update with the configuration made for adoption | Works, kept after a reset |

One real plug was converted too: from 1.7.99 in slot 0, official update to 2.2.2,
then the zip. Its relay switched a 935 W heater, and the voltage matched what
Shelly OS showed before.

**Not tested:** a real power cut, converting directly from versions older than
2.2.0, and the accuracy of the current and power readings.

Installing any firmware from the Shelly web page, official or not, can set a
permanent marker in the chip (eFuse BLOCK3). It has shown no effect on ESPHome.

## Source

| Path | Content |
|---|---|
| [`intermediate/`](../intermediate) | The one-time firmware (ESP-IDF 6.1.1) and the scripts that pack the zip |
| [`esphome/`](../esphome) | The installed image, the complete example and a heater thermostat |
| [`components/`](../components) | The calibration component |

For test builds that fail on purpose, see `FORCE_FAIL` in
[`main.c`](../intermediate/main/main.c).
