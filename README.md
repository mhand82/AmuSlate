# Enclosure

3D-printed case for the 7.5" e-ink touch display project, with a folio cover and magnets for sticking to a fridge.

**Status:** design v2 (concept). The Fusion script in `fusion/` is written from the agreed dimensions but has not been run end to end yet. Expect small fixes.

## Overview

| Item | Value |
| --- | --- |
| Case outer size | 182 x 128 mm |
| Thickness | 40.2 mm (43.9 mm with cover closed) |
| Window | 164 x 98.7 mm, centered in the front |
| Printed parts | 6 (bezel, frame, tray, lid, cover, TPU straps) |
| Magnets | 12 x 10 x 2.76 mm neodymium (4 bezel, 4 lid, 4 cover) |

Key ideas kept from the first design: battery and ESP32 on opposite sides of a divider rib, a 5 mm air gap behind the screen, vents along the top and bottom walls, and a cover that stays attached to the case.

## Hardware this case is built around

| Part | Size (mm) | Notes |
| --- | --- | --- |
| 7.5" e-paper touch panel | 170.2 x 111.2 x 2.13 +/-0.5 | Active area 163.2 x 97.92, centered 3.15 mm toward the top edge |
| ESP32-L v4.0 + ESP32-FTS02 v3.0 shield | 69.05 x 54.44 x 19.01 | GooDisplay boards stacked; ESP32-WROOM-32D (not an S3) |
| 3000 mAh LiPo (XMY 974058) | 60.03 x 39.56 x 9.36 | 2-pin JST connector |
| DRV2605L breakout | 18.03 x 15.90 x 2.81 | Mounting holes about 13 mm apart (estimated) |
| Coin vibration motor | 10.00 dia x 3.15 | Red and blue wire pair |
| USB-C female breakout | 22 x 13 | 6-pin, 2.54 mm pitch, for charging and data |
| Neodymium magnets | 10 x 2.76 | Embedded during the print |

See `docs/measurements.md` for how each number was obtained.

## Printed parts

| # | Part | Print orientation | Notes |
| --- | --- | --- | --- |
| 1 | Front bezel | Front face down | Pause for 4 magnets |
| 2 | Rear frame | Standing on its edge | Vents, USB-C port, screw holes |
| 3 | Carrier tray | Flat, ribs up | Cradles for battery, ESP stack, USB-C, motor, DRV |
| 4 | Back lid | Outer face down | Pause for 4 magnets |
| 5 | Folio cover | Front face down | Pause for 4 magnets |
| 6 | Hinge strap x2 | Flat, TPU | 52 x 12 x 1.2 mm |

Details are in `docs/print-and-assembly.md`.

## Building the model in Fusion

1. Press Shift+S in Fusion to open Scripts and Add-Ins.
2. On the Scripts tab, click the green + and create a script named `EinkCaseV2`.
3. Replace the generated `.py` file with `fusion/eink_case_v2_fusion.py`.
4. Run it. It builds every part as its own body in a new document.

Parameters (sizes, magnet positions, component positions) are at the top of the script.

## Open items

- Confirm magnet layout: 4 per plate at x = +/-55 mm, y = +/-56.7 mm.
- Check that the USB-C breakout has 5.1 kOhm resistors on CC1 and CC2.
- No charger board is included. A spare area is reserved next to the USB-C board.
- Hinge strap screw positions and USB-C board mounting holes are estimates.
- The ESP32-L power switch and its own USB-C are now inside the case.
- Connector positions on the shield were read from photos (P7 9.02 mm and P6 20.86 mm measured; P5 about 38.3 mm estimated).
