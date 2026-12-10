#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <GxEPD2_BW.h>
#include <Adafruit_DRV2605.h>
#include <TAMC_GT911.h>
#include "pins.h"
#include "ui_config.h"
#include "setup/console_setup.h"

// ============================================================================
// Amuslate Firmware Entry Point (ESP32-WROOM-32D)
// Display: Good Display GDEY075T7-T01 (800x480) via paged GxEPD2_750_T7
// Touch: GT911 (I2C) | Haptics: DRV2605L LRA (I2C) | Battery: ADC1 GPIO 34
// ============================================================================

// Paged 7.5" 800x480 display buffer (avoids full 48KB/96KB allocation on WROOM-32D)
GxEPD2_BW<GxEPD2_750_T7, AmuslateUI::PAGE_HEIGHT> display(
    GxEPD2_750_T7(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));

TAMC_GT911 touch(PIN_I2C_SDA, PIN_I2C_SCL, PIN_TOUCH_INT, PIN_TOUCH_RST,
                 AmuslateUI::SCREEN_WIDTH, AmuslateUI::SCREEN_HEIGHT);

Adafruit_DRV2605 haptic;

namespace {

bool hapticReady = false;
bool touchReady = false;
uint8_t partialRefreshCount = 0;
uint32_t lastTouchMs = 0;
uint32_t lastBatPollMs = 0;
uint8_t batteryPercent = 100;
#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP
ConsoleSetup consoleSetup;
bool touchHeld = false;
constexpr int16_t SETUP_MENU_Y = AmuslateUI::STATUS_BAR_HEIGHT + 14 + 7 * 48;
constexpr int16_t ACTION_Y = 390;
#endif

void triggerHaptic(uint8_t effectId) {
    if (!hapticReady) {
        return;
    }
    haptic.setWaveform(0, effectId);
    haptic.setWaveform(1, 0);
    haptic.go();
}

uint8_t readBatteryPercent() {
    // analogReadMilliVolts uses ESP32 ADC calibration curves
    uint32_t pinMv = analogReadMilliVolts(PIN_BAT_ADC);
    float packVolts = (pinMv / 1000.0f) * AmuslateUI::BAT_DIVIDER_RATIO;

    float pct = ((packVolts - AmuslateUI::BAT_VOLTAGE_EMPTY) /
                 (AmuslateUI::BAT_VOLTAGE_FULL - AmuslateUI::BAT_VOLTAGE_EMPTY)) * 100.0f;
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    return static_cast<uint8_t>(pct + 0.5f);
}

void drawBatteryHud(int16_t x, int16_t y, uint8_t pct) {
    constexpr int16_t iconW = 24;
    constexpr int16_t iconH = 12;
    constexpr int16_t tipW = 3;
    constexpr int16_t tipH = 6;

    // Outer battery shell + positive terminal nub
    display.drawRect(x, y, iconW, iconH, GxEPD_BLACK);
    display.fillRect(x + iconW, y + (iconH - tipH) / 2, tipW, tipH, GxEPD_BLACK);

    // Inner charge fill
    int16_t maxFillW = iconW - 4;
    int16_t fillW = static_cast<int16_t>((maxFillW * pct) / 100);
    if (fillW > 0) {
        display.fillRect(x + 2, y + 2, fillW, iconH - 4, GxEPD_BLACK);
    }

    // Charge percentage right beside the battery icon
    display.setCursor(x + iconW + tipW + 6, y + 10);
    display.print(pct);
    display.print("%");
}

void renderHomeScreen(bool fullRefresh) {
    bool useFull = fullRefresh || (partialRefreshCount >= AmuslateUI::PARTIAL_REFRESH_LIMIT);

    display.setFullWindow();
    display.firstPage();
    do {
        display.fillScreen(GxEPD_WHITE);
        display.setTextColor(GxEPD_BLACK);
        display.setTextSize(1);

        // Top 36px status bar (clean HUD: game title + battery icon & % only)
        display.drawFastHLine(0, AmuslateUI::STATUS_BAR_HEIGHT,
                              AmuslateUI::SCREEN_WIDTH, GxEPD_BLACK);
        display.setCursor(16, 14);
        display.print("AMUSLATE");

        drawBatteryHud(AmuslateUI::SCREEN_WIDTH - 86, 12, batteryPercent);

        // Left 180px navigation rail matching chess v.1 layout
        display.drawFastVLine(AmuslateUI::SIDEBAR_WIDTH,
                              AmuslateUI::STATUS_BAR_HEIGHT,
                              AmuslateUI::SCREEN_HEIGHT - AmuslateUI::STATUS_BAR_HEIGHT,
                              GxEPD_BLACK);

        const char* menuItems[] = {
            "Chess", "Checkers", "Othello",
            "Connect Four", "Battleship", "Go", "Bootlegger"
        };
        int16_t itemY = AmuslateUI::STATUS_BAR_HEIGHT + 20;
        for (size_t i = 0; i < sizeof(menuItems) / sizeof(menuItems[0]); ++i) {
            display.drawRect(14, itemY - 6, AmuslateUI::SIDEBAR_WIDTH - 28, 36, GxEPD_BLACK);
            display.setCursor(24, itemY + 8);
            display.print(menuItems[i]);
            itemY += 48;
        }

#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP
        display.drawRect(14, SETUP_MENU_Y, AmuslateUI::SIDEBAR_WIDTH - 28, 44, GxEPD_BLACK);
        display.setCursor(24, SETUP_MENU_Y + 18);
        display.print("Console setup");
#endif
        // Main viewport prompt area
        display.setCursor(AmuslateUI::CONTENT_X_OFFSET + 32,
                          AmuslateUI::STATUS_BAR_HEIGHT + 40);
        display.print("Select a game to begin.");

    } while (display.nextPage());

    if (useFull) {
        partialRefreshCount = 0;
    } else {
        ++partialRefreshCount;
    }
}

#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP
using SetupScreen = ConsoleSetup::Screen;

const char* setupMessage(SetupScreen screen) {
    switch (screen) {
        case SetupScreen::Unconfigured: return "Pairing is not configured in this build.";
        case SetupScreen::StorageError: return "Protected pairing storage is unavailable.";
        case SetupScreen::Working: return "Checking console setup. You can return home.";
        case SetupScreen::NeedsKey: return "Use local USB to enter the setup key and Wi-Fi details.";
        case SetupScreen::UsbInput: return "Send the setup details with the local USB tool.";
        case SetupScreen::UsbInvalid: return "USB input was invalid or timed out.";
        case SetupScreen::Resume: return "A pairing attempt is saved on this console.";
        case SetupScreen::WaitingForOwner: return "Enter this code on the signed-in Device setup page.";
        case SetupScreen::Paired: return "This console has a saved pairing.";
        case SetupScreen::Verified: return "The owner link is active.";
        case SetupScreen::Expired: return "The pairing code expired. Start again with a setup key.";
        case SetupScreen::Denied: return "Pairing was declined. Check the setup key.";
        case SetupScreen::Revoked: return "The server rejected this console's link.";
        case SetupScreen::ConfirmForget: return "A new setup key will be needed to pair again.";
        case SetupScreen::Retry: return "The response could not be confirmed. Try again.";
        case SetupScreen::NoConnection: return "Could not connect to Wi-Fi. Check the USB input.";
        case SetupScreen::NoClock: return "Could not set the clock for a secure connection.";
        case SetupScreen::Cleared: return "Local setup cleared. Use a current setup key.";
        case SetupScreen::Home: return "";
    }
    return "";
}

const char* setupAction(SetupScreen screen) {
    switch (screen) {
        case SetupScreen::NeedsKey:
        case SetupScreen::Cleared: return "Enter setup key";
        case SetupScreen::UsbInvalid: return "Retry USB";
        case SetupScreen::Resume:
        case SetupScreen::WaitingForOwner: return "Check pairing";
        case SetupScreen::Paired:
        case SetupScreen::Verified: return "Verify link";
        case SetupScreen::Expired:
        case SetupScreen::Denied: return "Clear pending setup";
        case SetupScreen::Revoked: return "Clear local link";
        case SetupScreen::ConfirmForget: return "Confirm clear";
        case SetupScreen::Retry: return "Retry";
        case SetupScreen::NoConnection:
        case SetupScreen::NoClock: return "Retry USB";
        default: return nullptr;
    }
}

void drawSetupButton(int16_t x, int16_t width, const char* text, bool primary) {
    if (primary) {
        display.fillRect(x, ACTION_Y, width, 54, GxEPD_BLACK);
        display.setTextColor(GxEPD_WHITE);
    } else {
        display.drawRect(x, ACTION_Y, width, 54, GxEPD_BLACK);
        display.setTextColor(GxEPD_BLACK);
    }
    display.setCursor(x + 12, ACTION_Y + 23);
    display.print(text);
    display.setTextColor(GxEPD_BLACK);
}

void renderConsoleSetup() {
    const auto screen = consoleSetup.screen();
    display.setFullWindow();
    display.firstPage();
    do {
        display.fillScreen(GxEPD_WHITE);
        display.setTextColor(GxEPD_BLACK);
        display.setTextSize(2);
        display.setCursor(38, 27);
        display.print("AMUSLATE");
        display.drawFastHLine(38, 52, 724, GxEPD_BLACK);
        drawBatteryHud(680, 30, batteryPercent);

        display.setTextSize(4);
        display.setCursor(40, 83);
        display.print("Console setup");
        display.setTextSize(2);
        display.setCursor(42, 147);
        display.print(setupMessage(screen));

        if (consoleSetup.hardwareId()[0]) {
            display.setCursor(42, 207);
            display.print("Device ID");
            display.setCursor(42, 235);
            display.print(consoleSetup.hardwareId());
        }
        if (screen == SetupScreen::WaitingForOwner) {
            display.setCursor(42, 282);
            display.print("Pairing code");
            display.setTextSize(3);
            display.setCursor(42, 313);
            for (uint8_t i = 0; i < 16; ++i) {
                if (i != 0 && i % 4 == 0) display.print('-');
                const char character = consoleSetup.displayCode()[i];
                display.print(character >= 'a' && character <= 'f'
                    ? static_cast<char>(character - ('a' - 'A')) : character);
            }
        }

        if (screen == SetupScreen::UsbInput) {
            display.setCursor(42, 288);
            display.print(consoleSetup.acceptsSetupKey() ? "Waiting for setup key + Wi-Fi" : "Waiting for Wi-Fi");
        }
        display.setTextSize(2);
        drawSetupButton(42, 130, "Back", false);
        if (const char* title = setupAction(screen)) drawSetupButton(189, 260, title, true);
        if (screen == SetupScreen::Resume || screen == SetupScreen::Retry) {
            drawSetupButton(463, 274, "Clear pending setup", false);
        }
    } while (display.nextPage());
    partialRefreshCount = 0;
}

void handleSetupTouch(int16_t x, int16_t y) {
    if (y < ACTION_Y || y >= ACTION_Y + 54) return;
    if (x >= 42 && x < 172) consoleSetup.close();
    else if (x >= 189 && x < 449) consoleSetup.activate();
    else if (x >= 463 && x < 737) consoleSetup.replacePending();
}
#endif

void initPeripherals() {
    // Prevent SPI chip-select contention before initializing EPD or microSD
    pinMode(PIN_EPD_CS, OUTPUT);
    pinMode(PIN_SD_CS, OUTPUT);
    digitalWrite(PIN_EPD_CS, HIGH);
    digitalWrite(PIN_SD_CS, HIGH);

    // Enable DRV2605L if EN pin is wired
    if (PIN_HAPTIC_EN >= 0) {
        pinMode(PIN_HAPTIC_EN, OUTPUT);
        digitalWrite(PIN_HAPTIC_EN, HIGH);
    }

    // Battery ADC1 setup
    analogReadResolution(12);
    analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);
    batteryPercent = readBatteryPercent();

    // Shared I2C bus (GT911 + DRV2605L)
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

    hapticReady = haptic.begin(&Wire);
    if (hapticReady) {
        haptic.selectLibrary(6); // LRA library
        haptic.setMode(DRV2605_MODE_INTTRIG);
    }

    touch.begin();
    touch.setRotation(ROTATION_NORMAL);
    touchReady = true;

    // Shared VSPI bus (GDEY075T7-T01)
    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_EPD_CS);
    display.init(115200, true, 50, false);
    display.setRotation(0); // 800x480 landscape
}

} // namespace

void setup() {
#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP
    Serial.setRxBufferSize(512);
#endif
    Serial.begin(115200);
    initPeripherals();
    lastBatPollMs = millis();
    renderHomeScreen(true);
    triggerHaptic(AmuslateUI::HAPTIC_TAP_LIGHT);
}

void loop() {
    uint32_t now = millis();
#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP
    consoleSetup.tick();
    if (consoleSetup.takeRedraw()) {
        if (consoleSetup.isOpen()) renderConsoleSetup();
        else renderHomeScreen(true);
    }
#endif

    // Periodic battery HUD update
    if (now - lastBatPollMs >= AmuslateUI::BAT_POLL_INTERVAL_MS) {
        lastBatPollMs = now;
        uint8_t updatedPct = readBatteryPercent();
        if (updatedPct != batteryPercent) {
            batteryPercent = updatedPct;
#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP
            // Do not refresh the e-ink panel while a USB packet or request
            // is in progress. The next setup redraw uses the latest battery.
            if (!consoleSetup.isOpen()) renderHomeScreen(false);
#else
            renderHomeScreen(false);
#endif
        }
    }

    // Poll GT911 capacitive touch with debounce and DRV2605L tactile feedback
    if (touchReady && (now - lastTouchMs >= AmuslateUI::TOUCH_DEBOUNCE_MS)) {
        touch.read();
#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP
        const bool pressed = touch.isTouched && touch.touches > 0;
        const bool newPress = pressed && !touchHeld;
        touchHeld = pressed;
        if (newPress) {
#else
        if (touch.isTouched && touch.touches > 0) {
#endif
            lastTouchMs = now;
            uint16_t tx = touch.points[0].x;
            uint16_t ty = touch.points[0].y;

#ifdef AMUSLATE_CONSOLE_PAIRING_SETUP
            if (consoleSetup.isOpen()) {
                handleSetupTouch(tx, ty);
                return;
            }
            if (tx >= 14 && tx < AmuslateUI::SIDEBAR_WIDTH - 14 &&
                ty >= SETUP_MENU_Y && ty < SETUP_MENU_Y + 44) {
                consoleSetup.open();
                return;
            }
#endif
            triggerHaptic(AmuslateUI::HAPTIC_TAP_LIGHT);

            // Left-rail game selection hit test
            if (tx < AmuslateUI::SIDEBAR_WIDTH && ty > AmuslateUI::STATUS_BAR_HEIGHT) {
                triggerHaptic(AmuslateUI::HAPTIC_MOVE_CONFIRM);
                Serial.printf("Selected left-rail item at (%u, %u)\n", tx, ty);
            }
        }
    }

    delay(15);
}
