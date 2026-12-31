<div align="center">

<img src="docs/images/banner.svg" alt="Unshell: Shelly Plug US Gen4 to ESPHome, in one upload" width="820">

**One file, uploaded from the Shelly web page. No tools, no opening the plug.**

[![Build](https://github.com/mguaylam/unshell/actions/workflows/build.yml/badge.svg)](https://github.com/mguaylam/unshell/actions/workflows/build.yml)
![ESPHome 2026.12.1](https://img.shields.io/badge/ESPHome-2026.12.1-16a34a)
![Status: beta](https://img.shields.io/badge/status-beta-f59e0b)
[![License: MIT](https://img.shields.io/badge/license-MIT-3b82f6)](LICENSE)

[Install](#install) · [Set up the plug](#set-up-the-plug) · [Ideas](#ideas) · [Problems](#problems) · [How it works](docs/how-it-works.md)

</div>

The plug ends up with ESPHome's own standard flash layout, so it behaves like
any other ESPHome device: it shows up in your dashboard, you adopt it, and you
update it over Wi-Fi.

<div align="center">
<a href="docs/how-it-works.md"><img src="docs/images/flash-layout.svg" alt="Flash layout before and after: Shelly OS on the left, ESPHome's default on the right" width="640"></a>
</div>

## Why

- **Local only.** No cloud, no account: the plug talks to Home Assistant directly.
- **Nothing to solder or open.** Everything goes through the Shelly web page.
- **A normal ESPHome device.** Standard layout, standard updates, your own YAML.
- **Careful.** The installer checks everything first, and puts Shelly OS back if
  something is wrong before the switch.

| How long it took on a real plug | |
|---|---|
| Official Shelly update, 1.7.99 to 2.2.2 | 1 min 10 s |
| Upload of the Unshell zip | 1 min 12 s |
| From the end of the upload to the ESPHome Wi-Fi network | about 20 s |

> [!WARNING]
> **Beta: one real plug converted so far**, plus many runs on a development board.
> - **There is no way back to Shelly OS** after a successful conversion. The
>   device's Shelly cloud and Matter keys are erased.
> - The plug cannot be opened without breaking it, so **a failed conversion may
>   not be repairable.** A power cut during one step of less than a second is
>   known to be fatal.
> - It switches mains power. You do this at your own risk.

## Is my device supported?

| Device | Supported |
|---|---|
| Shelly Plug US Gen4 (`S4PL-00116US`), app `PlugUSG4` | Yes, beta |
| The same plug running the Zigbee or Thread firmware (`PlugUSG4ZB`, `PlugUSG4TH`) | No |
| Any other Shelly | No. The file is made for this plug only |

## Install

### 1. Check the plug

Open this address in a browser, with the IP address of your plug:

```
http://PLUG-IP/rpc/Shelly.GetDeviceInfo
```

You need all three:

| Look for | Must be | If not |
|---|---|---|
| `"app"` | `"PlugUSG4"` | Stop: not supported |
| `"ver"` | `"2.2.2"` or `"2.2.0"` | Update from the Shelly web page. Other versions have not been tested |
| `"slot"` | `1` | See [My plug is in slot 0](#my-plug-is-in-slot-0) |

### 2. Prepare

- Unplug whatever is connected to the outlet. The relay may switch.
- Leave the plug running for **at least 2 minutes** after its last restart.

### 3. Upload

1. Download `unshell-plug-us-gen4.zip` from the
   [releases page](https://github.com/mguaylam/unshell/releases).
   Do not unzip it.
2. On the plug's web page, open the firmware settings and choose
   **Update from file**.
3. Select the zip and start the update.
4. **Do not unplug it.** It takes about a minute and a half, more on slow Wi-Fi.
   The Shelly page stops answering: that is expected.

### 4. Connect it to your Wi-Fi

1. Join the open Wi-Fi network `shelly-plug-us-gen4-xxxxxx`.
2. A setup page opens. If it does not, go to `http://192.168.4.1`.
3. Pick your network and enter its password.

### 5. Adopt it

The plug appears as discovered in your ESPHome dashboard. Click **Adopt**.

## Set up the plug

Right after adoption **the outlet does not switch yet**: the installed image
only handles Wi-Fi, updates and discovery. To get everything, edit the
configuration the dashboard created and point its package line to the complete
example:

```yaml
packages:
  mguaylam.shelly-plug-us-gen4: github://mguaylam/unshell/esphome/shelly-plug-us-gen4-full.yaml@main
```

Then install the update. You get the outlet switch, the button, the light ring,
voltage, current, power, energy, ambient light, and automatic switch-off above
1800 W, 15 A, 150 V or 95 °C.

> [!NOTE]
> The complete example works on one real plug, with a 935 W heater. The meter was
> not compared to a reference: check the readings with one you trust. The automatic
> switch-off takes seconds and does not replace a circuit breaker. The light
> sensor has only been seen to read 0 lx, in a dark room.

<details>
<summary><b>Pin map, to write your own configuration</b></summary>

| Function | Pins | Notes |
|---|---|---|
| Relay | GPIO4 | Strapping pin: ESPHome warns about it |
| Button | GPIO7 | Active low, needs the pull-up |
| Light ring | GPIO6 | 12 × WS2812, GRB |
| BL0942 power meter | TX GPIO18, RX GPIO19 | 9600 baud, RX needs the pull-up |
| LTR-329 light sensor | SDA GPIO10, SCL GPIO11 | Address 0x29 |

There is no temperature sensor other than the one inside the chip.

</details>

## Ideas

**Turn a plug-in heater into a smart thermostat.** The
[heater thermostat example](esphome/examples/heater-thermostat.yaml) reads the
room temperature from Home Assistant, and stops the heat if it loses the
temperature or the connection. The button turns it on and off, and the ring
blinks blue when it is offline. It is based on the configuration that runs on the
first converted plug.

**Know when an appliance is done.** Add this to your configuration to get a
"running" sensor for a washing machine:

```yaml
binary_sensor:
  - platform: template
    name: Running
    device_class: running
    lambda: 'return id(power_sensor).state > 10;'
    filters:
      - delayed_off: 3min
```

**Show the outlet state on the ring.** Soft green when it is on, dark when off:

```yaml
switch:
  - id: !extend relay
    on_turn_on:
      - light.turn_on: {id: ring, brightness: 20%, red: 0%, green: 100%, blue: 30%}
    on_turn_off:
      - light.turn_off: ring
```

## Problems

### My plug is in slot 0

The plug holds two copies of its firmware and the conversion only works from
slot 1. Installing an official update moves it to the other slot. If no update is
offered, install the current version again:

1. Open <https://updates.shelly.cloud/update/PlugUSG4> and copy the `url` listed
   under `stable`.
2. Paste it in **Update from link** in the firmware settings of the plug.
3. Wait 2 minutes, then check `"slot"` again.

### I uploaded the zip from slot 0

Nothing was converted and Shelly OS still runs, but the plug may now wrongly
report slot 1. Do not upload the zip again: do the steps above first.

### Shelly OS came back

A check failed before anything important was changed, so the installer put Shelly
OS back. Please open a [report](https://github.com/mguaylam/unshell/issues/new?template=conversion-report.yml).

### I don't see the new Wi-Fi network

Wait 5 minutes first: the installer restarts and tries again by itself after most
errors. Then unplug the plug, wait 30 seconds and plug it back in.

## Build it yourself

You need ESPHome 2026.12.1, Python 3, and podman or docker:

```sh
./build.sh
```

The zip is written to `dist/`. GitHub Actions makes the same build for every
change.

## Converted plugs

| Plug | From | Result |
|---|---|---|
| Plug US Gen4 | 1.7.99, official update to 2.2.2, slot 1 | Works: relay, button, ring, meter. The light sensor answers but reads 0 lx in a dark room |

Yours could be next in this table.

## Help the project

Did you convert a plug? A [report](https://github.com/mguaylam/unshell/issues/new?template=conversion-report.yml)
helps, whether it worked or not. Never post a flash dump or the "device data"
file: they contain your Wi-Fi password and keys.

## Thanks

- [automatous-io/shelly-gen4-esphome](https://github.com/automatous-io/shelly-gen4-esphome)
  found that the stock installer accepts such a zip, and mapped the pins of this
  plug. It supports more Gen4 models and keeps Shelly's flash layout.
- [free-shelly-ota](https://github.com/oxynatOr/free-shelly-ota) worked out where
  Shelly stores the meter calibration and how to convert it.

## License

[MIT](LICENSE) for the files in this repository. The zip also contains
[ESPHome](https://github.com/esphome/esphome) and ESP-IDF, under their own
licenses. This project is not affiliated with Shelly or ESPHome.
