# Amuslate Hardware Wiring & Bus Reference

This document maps all physical connections between the **ESP32-WROOM-32D** (mounted on the `ESP32-L` / `ESP32-FTS02` carrier stack), the **Good Display GDEY075T7-T01** 7.5" E-ink panel with bonded **GT911** touch, the **DRV2605L** LRA haptic driver, and the **3000mAh LiPo / 6-pin USB-C** power system.

---

## 1. Power & Charging Distribution

* **Charging Input:** 6-pin USB-C female breakout board (`VBUS` 5V, `GND`, `CC1`/`CC2` 5.1kΩ pull-down resistors for USB-C C-to-C cable compatibility).
* **Battery Cell:** YDL 3.7V `3000mAh` LiPo cell connected to the charger/boost stage on the carrier board (`B+` / `B-`).
* **3.3V Logic Rail:** All peripherals (`GDEY075T7-T01`, `GT911`, `DRV2605L`, and `microSD`) operate strictly at **3.3V logic**. Do not feed 5V directly to the display or touch controller.
* **Battery Voltage Sense Divider:**
  * Connect `BAT+` through a `100kΩ` resistor (`R1`) to `GPIO 34`.
  * Connect `GPIO 34` through a `100kΩ` resistor (`R2`) to `GND`.
  * *Result:* Halves the 4.2V max battery voltage to `2.1V`, safely within the ESP32 ADC1 linear input range.

---

## 2. Shared SPI Bus (E-Ink Display + microSD)

Both the `GDEY075T7-T01` display adapter board (DESPI-C02 or carrier equivalent) and the `ESP32-FTS02` onboard `microSD` slot share the hardware VSPI bus using separate Chip Select (`CS`) pins.

| Peripheral Pin | Function | ESP32-WROOM-32D GPIO | Notes |
| :--- | :--- | :--- | :--- |
| **EPD / SD `SCK`** | SPI Clock | `GPIO 18` | Shared clock line |
| **SD `MISO`** | SPI Data In | `GPIO 19` | Required for microSD reads (EPD does not use MISO) |
| **EPD / SD `MOSI`** | SPI Data Out | `GPIO 23` | Shared data out line |
| **EPD `CS`** | E-Ink Chip Select | `GPIO 5` | Active LOW |
| **EPD `DC`** | Data / Command | `GPIO 17` | Display register/RAM toggle |
| **EPD `RST`** | E-Ink Reset | `GPIO 16` | Active LOW |
| **EPD `BUSY`** | E-Ink Busy Status | `GPIO 4` | Input; HIGH/LOW busy state read before refresh |
| **SD `CS`** | microSD Chip Select | `GPIO 13` | Active LOW (verify against `ESP32-FTS02` silkscreen) |
| **EPD / SD `VCC`** | Power | `3.3V` | Regulated 3.3V rail |
| **EPD / SD `GND`** | Ground | `GND` | Common ground |

---

## 3. Shared I2C Bus (GT911 Touch + DRV2605L Haptics)

The pre-bonded `GT911` capacitive touch controller and the `DRV2605L` haptic driver share the primary I2C bus without address conflicts (`0x5D`/`0x14` vs. `0x5A`).

| Peripheral Pin | Function | ESP32-WROOM-32D GPIO | I2C Address / Notes |
| :--- | :--- | :--- | :--- |
| **GT911 & DRV2605L `SDA`** | I2C Data | `GPIO 21` | Include 4.7kΩ pull-ups to 3.3V if not onboard |
| **GT911 & DRV2605L `SCL`** | I2C Clock | `GPIO 22` | Include 4.7kΩ pull-ups to 3.3V if not onboard |
| **GT911 `INT`** | Touch Interrupt | `GPIO 27` | Used during init to lock I2C address (`0x5D` or `0x14`) |
| **GT911 `RST`** | Touch Reset | `GPIO 26` | Active LOW reset line |
| **DRV2605L `EN`** | Driver Enable | `GPIO 25` | Drive HIGH during active play; LOW in deep sleep |
| **DRV2605L `OUT+ / OUT-`** | Actuator Drive | *LRA Leads* | Direct connection to Linear Resonant Actuator |
| **GT911 & DRV2605L `VIN`** | Power | `3.3V` | Regulated 3.3V rail |
| **GT911 & DRV2605L `GND`** | Ground | `GND` | Common ground |

---

## 4. Assembly & Pre-Power Checklist

1. **SPI Bus Contention:** Ensure both `PIN_EPD_CS` (`GPIO 5`) and `PIN_SD_CS` (`GPIO 13`) are driven `HIGH` in `setup()` before initializing either `GxEPD2` or `SD.begin()`.
2. **USB-C Cable Compatibility:** Confirm the 6-pin USB-C breakout board includes `5.1kΩ` pull-down resistors on `CC1` and `CC2` so modern USB-C PD chargers supply 5V cleanly.
3. **Magnetic Isolation:** Keep the `1" × 1/4"` side neodymium magnets clear of the LRA haptic actuator coil so the static magnetic field does not damp LRA resonance.
