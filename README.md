# shelly-plug-us-gen4-esphome

One upload through the stock Shelly web UI that converts a Shelly Gen4
(ESP32-C6, 8 MB) device to ESPHome's **standard** flash layout: ESP-IDF
bootloader at `0x0` reading the partition table at `0x8000`, ESPHome's
default 8 MB table, and a stock ESPHome image ready for adoption.

**Status: research.** Nothing here is ready to flash. First target: the
Shelly Plug US Gen4 (`S4PL-00116US`, app code `PlugUSG4`).

## Idea

1. The stock installer accepts an unsigned zip whose manifest `name` is the
   device's app code (the path proven by
   [automatous-io/shelly-gen4-esphome](https://github.com/automatous-io/shelly-gen4-esphome)).
2. That zip installs a small intermediate ESP-IDF firmware carrying the final
   ESPHome image. No network transfer happens during the irreversible step.
3. The intermediate writes the ESPHome image, the new partition table, otadata
   and NVS while the old bootloader still boots it, verifies every write, and
   writes the standard bootloader **last**: one short critical window.
4. The final layout is ESPHome's exact default. Its `nvs` covers the stock
   `shelly` factory partition, so the device can never go back to stock.

The factory partition holds the device's keys. It also has a place, at
`0x7F1000`, where stock firmware looks for a meter calibration specific to the
unit. It was empty on the one Plug US Gen4 read so far, which used constants
built into the firmware for that model. The intermediate is to keep a
calibration if it finds one.

## Related projects

- [automatous-io/shelly-gen4-esphome](https://github.com/automatous-io/shelly-gen4-esphome):
  ready-made ESPHome conversion for several Gen4 models. It keeps Shelly's
  partition table at `0x10000` instead of moving to ESPHome's standard layout.
- [free-shelly-ota](https://github.com/oxynatOr/free-shelly-ota): conversion
  tools and device notes, including where the Plug S Gen3 stores its meter
  calibration.

## License

MIT, see [LICENSE](LICENSE).
