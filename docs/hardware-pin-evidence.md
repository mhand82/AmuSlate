# Prototype hardware pin evidence

Owner photos identify the GooDisplay ESP32-FTS02 adapter v3.0-20250819 and the ESP32-L main board v4.0-20250609 with an ESP32-WROOM-32D module. The panel has an independent six-contact Goodix GT911 flex and a 24-contact e-paper flex. The adapter markings and kit guide identify P7 / TP-FPC2 for the 7.5-inch touch flex and P5 for the e-paper flex. [GooDisplay adapter schematic listing](https://www.good-display.com/companyfile/1964.html) · [Kit manual](https://manuals.plus/goodisplay/esp32-lfts02-e-paper-display-development-kit-manual.pdf#page=5)

The panel drawing names the touch-flex pins 1–6 as GND, VDD, RST, INT, SDA and SCL. These are connector pin numbers. The matching adapter schematic and main-board routing are needed to map these nets to ESP32 GPIOs. The photos do not establish either candidate INT/RST pair, and both firmware maps' SDA/SCL values still need board-level verification. [Panel drawing](https://www.laskakit.cz/user/related_files/gdey075t7-t01.pdf#page=1)

The DRV2605L breakout is shown disconnected. Its pads are marked IN, SDA, SCL, GND, and VIN, plus two motor outputs. The owner identified the J5019 module in image0.png as the planned battery board and confirmed that some components are still in transit. The battery-divider connection and ADC assignment are open until the schematic and prototype wiring are finalized. No firmware pin changes were made from these photos.

## Vendor firmware comparison

The ESP32-L(FTS02) kit manual selects the WEMOS LOLIN32 Arduino variant. Good Display's ESP32 library uses aliases for the e-paper control lines. Arduino-ESP32 2.0.17 resolves those aliases as shown below. These are vendor software assignments. Confirm that the exact photographed revision routes the same nets before selecting a board profile. [Kit manual](https://manuals.plus/goodisplay/esp32-lfts02-e-paper-display-development-kit-manual) · [Good Display SPI header](https://raw.githubusercontent.com/gooddisplayshare/ESP32epdx/main/src/EPD_SPI.h) · [Arduino-ESP32 2.0.17 LOLIN32 pin aliases](https://raw.githubusercontent.com/espressif/arduino-esp32/2.0.17/variants/lolin32/pins_arduino.h)

| Signal | Vendor software | AmuSlate overlay |
|---|---:|---:|
| E-paper BUSY | A14 → GPIO13 | GPIO4 |
| E-paper reset | A15 → GPIO12 | GPIO16 |
| E-paper D/C | A16 → GPIO14 | GPIO17 |
| E-paper CS | A17 → GPIO27 | GPIO5 |
| SPI clock | GPIO18 | GPIO18 |
| SPI data out to panel | GPIO23 | GPIO23 |
| microSD CS | Routing unconfirmed | GPIO13 |
| Touch INT, RST | Routing unconfirmed | GPIO33, GPIO25 |

Combining the vendor e-paper mapping with the overlay's microSD mapping would assign GPIO13 to both BUSY and SD CS. Combining it with the older integration branch's touch mapping would assign GPIO27 to both e-paper CS and touch INT. Verify the complete board map as a unit. The kit documentation identifies U3 as the microSD socket, P5 as the display flex and P7 as the large touch flex. The adapter P3 RESE selector for the UC8179 is the silkscreened 0.47 position. The main-board P3 power jumper is a different part. [Kit manual matching the adapter markings](https://manuals.plus/m/5a063daea3e35d00a2e675548fc1b04b29919315c63ba2a0d7b558a98754cacd) · [GDEY075T7-T01 panel specifications](https://www.good-display.com/blank7.html?productId=483)

The vendor download control resolves to `ESP32-FTS02_SCH-20250819.pdf`. The document could not be read through the available network paths. The matching panel example is listed as `T075T7_GT911_Arduino`. To finish the prototype map, trace touch RST/INT/SDA/SCL and U3 CS through the adapter and main-board headers, then cross-check the display control lines. Use continuity with the boards unpowered if either source leaves a routing gap. No board profile was enabled from these findings. [Adapter schematic listing](https://www.good-display.com/companyfile/1964.html) · [Panel ESP32 sample listing](https://www.good-display.com/companyfile/1838.html)

## UC8179 grayscale transport evidence

Good Display identifies the GDEY075T7-T01 controller as UC8179 and specifies four gray levels. The same-family GDEY075T7 grayscale source published by LaskaKit sends 48,000 bytes under data command `0x10`, then 48,000 under `0x13`, with a dedicated waveform configuration. Its bit pairs map black, dark gray, light gray and white to `00`, `01`, `10` and `11`. The photographed display flex matches the FPC-C001 marking used in a published GDEY075T7 test. The touch-specific vendor archive and the physical AmuSlate panel still need confirmation before selecting the init settings or waveform. [Touch panel specifications](https://www.good-display.com/blank7.html?productId=483) · [GDEY075T7 grayscale example](https://github.com/LaskaKit/Testcode_examples/blob/main/Displays/E-Paper/7-50/GDEY075T7/GDEY075T7_4Gray/GDEY075T7_4Gray.ino#L1901) · [Reported panel test](https://github.com/parkghost/esphome-epaper)

The example uses complete sequential planes. The earlier AmuSlate transport interface expects an addressable window for each page and plane. A full-plane HAL path now repaints the six 80-row pages in each of two passes, streaming one row at a time from the existing 16,000-byte canvas. The transport still owns the controller commands, waveform configuration and BUSY polarity. No UC8179 transport or GPIO profile was enabled by this change.
