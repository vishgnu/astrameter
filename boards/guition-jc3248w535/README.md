# AstraMeter on a Guition JC3248W535

A 3.5" touch display (ESP32-S3, 16 MB flash, 8 MB PSRAM) running AstraMeter's
CT002 emulator, in portrait. It shows where the house's power comes from:
grid import or export, house and battery power, how much of the house the
battery covers, today's battery energy, the discharge cutoff and a 15-minute
trend. Tap through three pages: overview, details, info.
[preview.html](preview.html) is a mockup of all three.

## Build and flash

1. Copy `secrets.yaml.example` to `secrets.yaml` and fill in your Wi-Fi and an
   OTA password. The battery must be on the same Wi-Fi.
2. Build and flash with ESPHome 2026.12 or later, the first time over USB:

   ```bash
   esphome run astrameter-display.yaml
   ```

   Later updates go over Wi-Fi.

## Add it to the Marstek app

Stop any other AstraMeter on the network first. In the Marstek app, tap **+**
near the board and pick the CT named on the info page (`MST-TPM_xxxx`). The
board keeps its own Wi-Fi whatever you pick in the Wi-Fi step. Then choose
**Eigenverbrauch** for the battery and select the new CT. It shows as offline
in the app's device list, which is expected.

## Until the real CT is installed

The grid reading is a test value, set on the details page or on
`http://astrameter-display.local/`. When the CT002 is in, follow the
`REAL CT` notes in the YAML: the CT's IP in `ct_ip`, the `marstek_meter`
sensor in place of the two test sensors, `power_sensor_l2` / `l3` on `ct002:`,
and `test_mode` set to `false`. Keep the battery on this board's CT, not on
the real one: the board reads the real CT, the battery listens to the board.

Since the test value never reacts to the battery, a battery stays at phase
"detecting" until the real CT is in. That is expected.

## Settings worth knowing

- `rotation` (top of the YAML): `0` or `180`, whichever way up the board hangs.
  The pages are laid out for portrait.
- `discharge_cutoff: 2500` under `ct002:`: the batteries stop discharging above
  2500 W of household demand and resume below 2000 W. `0` turns it off.
- AstraMeter's own dashboard: `http://astrameter-display.local/astrameter`.
