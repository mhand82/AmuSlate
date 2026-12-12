#include <Arduino.h>
#include <ArduinoJson.h>
#include <algorithm>
#include <esp_system.h>
#include <GxEPD2_4G_BW.h>
#include <GxEPD2_4G_4G.h>
#include <SPI.h>
#include <Wire.h>

#include "amuslate/esp32_i2c_transport.h"
#include <esp_sleep.h>
#include <esp_ota_ops.h>
#include "amuslate/h4_esp32_trial_startup.h"
#include "amuslate/h3_esp32_wake_scheduler.h"
#include "amuslate/amuslate_hal.h"
#include "amuslate/h2_esp32_pin_store.h"
#include "amuslate/h2_littlefs_files.h"
#include "amuslate/h2_persistent_storage.h"
#include "keypad_demo.h"
#include "home_ui.h"
#include "storage_probe.h"
#include "local_game.h"
#include "board_touch.h"
#include "refresh_taps.h"
#include "interaction_refresh.h"
#include "amuslate/h2_esp32_sd.h"
#include <SD.h>
#if __has_include("bench_auth_config.h")
#include "bench_auth_config.h"
#else
static constexpr const char* benchCa = nullptr;
static constexpr const char* benchProject = "";
static constexpr const char* benchKey = "";
#endif

#if __has_include("staging_clock_public_key.h")
#include "staging_clock_public_key.h"
#define AMUSLATE_SIGNED_CLOCK 1
#endif

namespace {
using namespace amuslate;

constexpr int displayCs = 27, displayDc = 14, displayReset = 12, displayBusy = 13;
constexpr int clockPin = 18, mosiPin = 23;
constexpr int touchSda = 32, touchScl = 33;
constexpr uint8_t touchAddress = 0x5D;
void pollDuringDisplayRefresh(const void*);

// The OS keypad draws one page at a time. Gray backgrounds become white,
// and black labels get visible borders against the white canvas.
class PrototypeDisplay final : public hal::DisplayHal {
public:
    PrototypeDisplay(const KeypadDemo& keypad, HomeUi& ui, LocalGame& game) : keypad_(keypad), ui_(ui), game_(game) {}

    DisplayResult init() override {
        pinMode(21, OUTPUT);
        digitalWrite(21, HIGH);
        SPI.begin(clockPin, 19, mosiPin, displayCs);
        panel_.init(115200);
        panel_.epd2.setBusyCallback(pollDuringDisplayRefresh);
        initialized_ = true;
        return DisplayResult::Ok;
    }
    bool isInitialized() const noexcept override { return initialized_; }
    DisplayResult clearCanvas(GrayLevel level) override {
        panel_.fillScreen(color(level));
        return DisplayResult::Ok;
    }
    DisplayResult fillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                           GrayLevel level) override {
        const bool selected = level == GrayLevel::LightGray && isPressed(x, top_ + y, w, h);
        panel_.fillRect(x, top_ + y, w, h, selected ? GxEPD_BLACK : color(level));
        if (level == GrayLevel::LightGray) panel_.drawRect(x, top_ + y, w, h, GxEPD_BLACK);
        if (selected) rememberHighlight(x, top_ + y, w, h);
        return DisplayResult::Ok;
    }
    DisplayResult drawText(uint16_t x, uint16_t y, const char* text, GrayLevel fg,
                           uint8_t scale) override {
        panel_.setCursor(x, top_ + y);
        panel_.setTextColor(fg == GrayLevel::Black && insideHighlight(x, top_ + y) ? GxEPD_WHITE : color(fg));
        panel_.setTextSize(scale);
        panel_.print(text);
        return DisplayResult::Ok;
    }
    DisplayResult renderGrayscaleFrame(hal::DrawGrayscalePage draw, const void* context) override {
        if (!initialized_) return DisplayResult::NotInitialized;
        if (keypadPartial_ && canUsePartial()) {
            panel_.setPartialWindow(0, 0, panel_.width(), panel_.height());
            ++partialUpdates_;
        } else {
            panel_.setFullWindow();
            partialUpdates_ = 0;
        }
        highlightW_ = 0;
        panel_.firstPage();
        uint8_t page = 0;
        do {
            top_ = page * config::kPageRows;
            if (ui_.screen == Screen::SignIn || ui_.screen == Screen::Pin) {
                if (ui_.screen == Screen::Pin && page == 0) {
                    drawText(20, 13, "Console PIN", GrayLevel::Black, 3);
                    drawText(20, 48, ui_.pinMessage, GrayLevel::Black, 2);
                    button(690, 8, 100, 52, "Home");
                    page = (page + 1) % config::kExpectedGrayscalePages;
                    continue;
                }
                const auto status = draw(*this, page, context);
                if (status != DisplayResult::Ok) return status;
                if (page == 0) {
                    button(690, 8, 100, 52, "Home");
                    drawText(20, 66, ui_.signInMessage, GrayLevel::Black, 1);
                }
            } else if (page == 0) {
                drawText(80, 14, "Amuslate OS", GrayLevel::Black, 4);
                drawText(80, 53, "Offline keypad demo", GrayLevel::Black, 2);
                button(656, 8, 120, 56, "Home");
            } else if (page == 1) {
                drawFeedback();
            } else {
                const auto status = draw(*this, page, context);
                if (status != DisplayResult::Ok) return status;
            }
            // Fast partial-capable panels repaint all six pages into the previous plane.
            page = (page + 1) % config::kExpectedGrayscalePages;
        } while (panel_.nextPage());
        return DisplayResult::Ok;
    }

    void useKeypadPartial(bool enabled) {
        keypadPartial_ = enabled && !lastWasGray_;
        lastWasGray_ = false;
    }
    void renderPin(size_t digits, bool partial) {
        clearTap();
        useKeypadPartial(partial);
        renderH2SignInKeypad(*this, digits);
        keypadPartial_ = false;
    }
    void selectTap(int x, int y) { pressedX_ = x; pressedY_ = y; }
    void clearTap() { pressedX_ = pressedY_ = -1; highlightW_ = 0; }

    bool canOpenLocalBoardWithPartial() const {
        const auto& board = game_.board();
        const unsigned remaining = std::count(board.begin(), board.end(), '-');
        return partialUpdates_ + 1 + remaining <=
               interactionPartialLimit(config::kMonoZoneMaxPartialBeforeFullRefresh, true);
    }
    uint32_t lastScreenRedraw() const { return lastScreenRedraw_; }
    bool refreshDue() const { return partialUpdates_ >= config::kMonoZoneMaxPartialBeforeFullRefresh; }
    bool canUsePartial() const {
        const auto screen = ui_.screen;
        const bool defer = screen == Screen::Keypad || screen == Screen::Pin ||
                           screen == Screen::SignIn || screen == Screen::Password ||
                           screen == Screen::Game || screen == Screen::OnlineGame;
        return partialUpdates_ < interactionPartialLimit(config::kMonoZoneMaxPartialBeforeFullRefresh, defer);
    }

    void renderScreen(bool partial = false) {
        const bool needsGray = ui_.screen == Screen::Grayscale;
        if(needsGray){
            drawingGray_=true; highlightW_=0;
            gray_.setFullWindow();
            gray_.firstPage();
            do {gray_.fillScreen(GxEPD_WHITE);paintScreen();}while(gray_.nextPage());
            drawingGray_=false;
            lastWasGray_=true;
            partialUpdates_=0;
            return;
        }
        if(lastWasGray_)partial=false;
        lastWasGray_=false;
        if (ui_.screen == Screen::Keypad) {
            keypadPartial_ = partial;
            renderH2SignInKeypad(*this, 0);
            keypadPartial_ = false;
            return;
        }
        highlightW_ = 0;
        if (partial && canUsePartial()) {
            panel_.setPartialWindow(0, 0, panel_.width(), panel_.height());
            ++partialUpdates_;
        } else {
            panel_.setFullWindow();
            partialUpdates_ = 0;
        }
        panel_.firstPage();
        do {
            panel_.fillScreen(GxEPD_WHITE);
            paintScreen();
        } while (panel_.nextPage());
        lastScreenRedraw_ = millis();
    }
    void renderLocalMove(unsigned cell, const LocalGame::Board& board) {
        localMovePreview_ = &board;
        paintBoardMove(cell, board, false);
        localMovePreview_ = nullptr;
    }

    const LocalGame::Board* localMovePreview_ = nullptr;

    void renderOnlineMove(unsigned cell) {
        LocalGame::Board board;
        std::copy_n(ui_.onlineBoard, board.size(), board.begin());
        paintBoardMove(cell, board, true);
    }

    void paintBoardMove(unsigned cell, const LocalGame::Board& board, bool online) {
        clearTap();
        if (lastWasGray_ || !canUsePartial()) {
            renderScreen(true);
            return;
        }
        constexpr int statusX = 424, statusY = 120, statusW = 376, statusH = 152;
        constexpr int cellW = 112; // Byte-aligned width, including the cell's alignment offset.
        static GFXcanvas1 square(cellW, kBoardCellWidth);
        static GFXcanvas1 status(statusW, statusH);
        if (!square.getBuffer() || !status.getBuffer()) {
            renderScreen(true);
            return;
        }
        const auto started = millis();
        const int x = ticTacToeCellX(cell), y = ticTacToeCellY(cell);
        const int alignedX = x - x % 8;
        square.fillScreen(1);
        square.drawRect(x - alignedX, 0, kBoardCellWidth, kBoardCellWidth, 0);
        if (board[cell] != '-') drawLabel(square, x - alignedX + 31, 23, String(board[cell]), 8, 0);

        status.fillScreen(1);
        if (online) paintOnlineGameStatus(status, statusX, statusY, 0, board);
        else paintLocalGameStatus(status, statusX, statusY, 0, board);
        panel_.epd2.writeImage(status.getBuffer(), statusX, statusY, statusW, statusH);
        panel_.epd2.writeImage(square.getBuffer(), alignedX, y, cellW, kBoardCellWidth);
        const int top = std::min(y, statusY);
        const int bottom = std::max(y + kBoardCellWidth, statusY + statusH);
        panel_.epd2.refresh(alignedX, top, statusX + statusW - alignedX, bottom - top);
        ++partialUpdates_;
        lastScreenRedraw_ = millis();
        Serial.printf("OS_PROTOTYPE GAME_REDRAW window=move elapsed_ms=%lu\n",
                      static_cast<unsigned long>(lastScreenRedraw_ - started));
    }
    DisplayResult drawPackedBitmap(uint16_t, uint16_t, uint16_t, uint16_t,
                                   uint16_t, const uint8_t*, size_t) override {
        return DisplayResult::Unsupported;
    }
    DisplayResult beginGrayscaleFrame() override { return DisplayResult::Unsupported; }
    DisplayResult submitCanvasPage(uint8_t) override { return DisplayResult::Unsupported; }
    DisplayResult submitGrayscalePage(uint8_t, const uint8_t*, size_t) override {
        return DisplayResult::Unsupported;
    }
    DisplayResult commitGrayscaleFrame() override { return DisplayResult::Unsupported; }
    DisplayResult cancelGrayscaleFrame() override { return DisplayResult::Unsupported; }
    DisplayResult refreshFullGrayscale() override { return DisplayResult::Unsupported; }
    DisplayResult refreshPartialMonoZone(uint16_t, uint16_t, uint16_t, uint16_t,
                                         const uint8_t*, size_t) override {
        return DisplayResult::Unsupported;
    }
    uint8_t submittedPageMask() const noexcept override { return 0; }
    bool isFrameInProgress() const noexcept override { return false; }

private:
    Adafruit_GFX& canvas() {return drawingGray_?static_cast<Adafruit_GFX&>(gray_):static_cast<Adafruit_GFX&>(panel_);}
    bool isPressed(int x, int y, int w, int h) const {
        return pressedX_ >= x && pressedX_ < x + w && pressedY_ >= y && pressedY_ < y + h;
    }

    void rememberHighlight(int x, int y, int w, int h) {
        highlightX_ = x;
        highlightY_ = y;
        highlightW_ = w;
        highlightH_ = h;
    }

    bool insideHighlight(int x, int y) const {
        return highlightW_ > 0 && x >= highlightX_ && x < highlightX_ + highlightW_ &&
               y >= highlightY_ && y < highlightY_ + highlightH_;
    }

    static void drawLabel(Adafruit_GFX& out, int x, int y, const String& value,
                          unsigned scale, uint16_t color) {
        out.setTextColor(color);
        out.setTextSize(scale);
        out.setTextWrap(false);
        out.setCursor(x, y);
        out.print(value);
    }

    void text(int x, int y, const String& value, unsigned scale = 2) {
        drawLabel(canvas(), x, y, value, scale, insideHighlight(x, y) ? GxEPD_WHITE : GxEPD_BLACK);
    }

    void paintOnlineGameStatus(Adafruit_GFX& out, int originX, int originY, uint16_t color,
                               const LocalGame::Board& board) {
        const auto won = LocalGame::winner(board);
        const char next = (ui_.onlineRevision - ui_.onlineBaseRevision) % 2 ? 'O' : 'X';
        drawLabel(out, 430 - originX, 130 - originY,
                  won == 'D' ? "Draw" : won == '-' ? String(next) + " to play" : String(won) + " wins", 3, color);
        drawLabel(out, 430 - originX, 192 - originY, ui_.gameMessage, 2, color);
        drawLabel(out, 430 - originX, 250 - originY, "Confirmed: " + String(ui_.onlineAck), 2, color);
    }

    void paintLocalGameStatus(Adafruit_GFX& out, int originX, int originY, uint16_t color,
                              const LocalGame::Board& board) {
        const auto won = LocalGame::winner(board);
        const char next = std::count(board.begin(), board.end(), '-') % 2 ? 'X' : 'O';
        drawLabel(out, 430 - originX, 130 - originY,
                  won == 'D' ? "Draw" : won == '-' ? String(next) + " to play" : String(won) + " wins", 3, color);
        drawLabel(out, 430 - originX, 192 - originY, ui_.gameMessage, 2, color);
    }

    void button(int x, int y, int w, int h, const String& label) {
        if (isPressed(x, y, w, h)) {
            canvas().fillRect(x, y, w, h, GxEPD_BLACK);
            rememberHighlight(x, y, w, h);
        } else {
            if(drawingGray_)canvas().fillRect(x,y,w,h,GxEPD_LIGHTGREY);
            canvas().drawRect(x, y, w, h, GxEPD_BLACK);
        }
        text(x + 14, y + 16, label, 2);
    }

    void paintWifi(int x, int y) {
        const int bars = ui_.bars();
        for (int i = 0; i < 4; ++i) {
            const int h = 7 + i * 6;
            if (i < bars) canvas().fillRect(x + 12 * i, y + 26 - h, 8, h, GxEPD_BLACK);
            else canvas().drawRect(x + 12 * i, y + 26 - h, 8, h, GxEPD_BLACK);
        }
        text(x - 12, y + 32, bars ? "Wi-Fi" : "Offline", 1);
    }

    void paintScreen() {
        int headerSize = 4;
        const char* title = "Amuslate";
        switch (ui_.screen) {
            case Screen::Networks: title = "Wi-Fi networks"; headerSize = 3; break;
            case Screen::Password: title = "Connect to Wi-Fi"; headerSize = 3; break;
            case Screen::Storage: title = "Storage"; break;
            case Screen::Grayscale: title = "Display"; break;
            case Screen::Library: title = "Game library"; break;
            case Screen::Game: title = "Tic-tac-toe"; break;
            case Screen::OnlineGame: title = ui_.matchmakingAvailable ? "Online Tic-tac-toe" :
                ui_.hostedPilot ? "Hosted test match" : "Online test match"; break;
            case Screen::Matchmaking: title = "Find online opponent"; break;
            case Screen::Settings: title = "Settings"; break;
            case Screen::SignIn: title = "Player sign-in"; break;
            case Screen::Pin: title = "Console PIN"; break;
            default: break;
        }
        text(30, 18, title, headerSize);
        paintWifi(548, 12);
        text(630, 10, "Battery", 1);
        text(630, 26, "--%", 2);
        if (ui_.screen != Screen::Home) button(690, 8, 100, 52, "Home");
        canvas().drawFastHLine(24, 78, 752, drawingGray_?GxEPD_DARKGREY:GxEPD_BLACK);
        if (ui_.screen == Screen::Home) {
            button(32, 96, 352, 110, "GAMES");
            text(50, 154, "Play offline");
            button(416, 96, 352, 110, "SETTINGS");
            text(434, 154, "Manage your console");
            button(32, 218, 352, 110, "KEYPAD");
            text(50, 276, "Try the touch controls");
            button(416, 218, 352, 110, "WI-FI");
            text(434, 276, ui_.bars() ? "Connected" : "Connect to a router");
            button(32, 340, 352, 110, "STORAGE");
            text(50, 398, ui_.storageOk ? "Internal storage ready" : "Storage unavailable");
            button(416, 340, 352, 110, "DISPLAY");
            text(434, 398, "Panel and shades");
        } else if (ui_.screen == Screen::Settings) {
            button(32,110,736,80,"Wi-Fi settings");
            button(32,210,736,80,"Storage status");
            if (ui_.playerSignedIn) {
                button(32,310,352,80,"Display settings");
                button(416,310,352,80,"Set console PIN");
            } else {
                button(32,310,736,80,"Display settings");
            }
            button(32,400,736,65,ui_.playerSignedIn?"Sign out of player account":"Player sign-in");
        } else if (ui_.screen == Screen::SignIn) {
            text(32,120,ui_.signInMessage,2);
#ifdef AMUSLATE_BROWSER_PAIRING
            if (strncmp(ui_.signInMessage, "Pair on staging.", 16) == 0)
                text(32,160,"console-pairing.amuslate-preview.pages.dev/player",2);
#endif
        } else if (ui_.screen == Screen::Pin) {
            text(32,120,ui_.pinMessage,2);
        } else if (ui_.screen == Screen::Library) {
            button(32,104,736,116,"Tic-tac-toe");
            text(50,165,game_.version() ? "Resume local two-player game" : "Start local two-player game");
            if (ui_.matchmakingAvailable) {
                button(32,240,736,116,"Find online opponent");
                text(50,302,ui_.playerSignedIn ? "Tic-tac-toe" : "Player sign-in required");
            } else if (ui_.onlineTestAvailable) {
                button(32,240,736,116,ui_.hostedPilot ? "Hosted test match" : "Online test match");
                text(50,302,ui_.playerSignedIn ? "Play or resume" : "Player sign-in required");
            }
        } else if (ui_.screen == Screen::Matchmaking) {
            text(32,120,ui_.matchmakingMessage,2);
        } else if (ui_.screen == Screen::Game || ui_.screen == Screen::OnlineGame) {
            const bool online = ui_.screen == Screen::OnlineGame;
            auto board = !online && localMovePreview_ ? *localMovePreview_ : game_.board();
            if (online) std::copy_n(ui_.onlineBoard, board.size(), board.begin());
            for(int i=0;i<9;++i){
                int x=ticTacToeCellX(i), y=ticTacToeCellY(i);
                if(online && isPressed(x,y,kBoardCellWidth,kBoardCellWidth)){canvas().fillRect(x,y,kBoardCellWidth,kBoardCellWidth,GxEPD_BLACK);rememberHighlight(x,y,kBoardCellWidth,kBoardCellWidth);}
                else canvas().drawRect(x,y,kBoardCellWidth,kBoardCellWidth,GxEPD_BLACK);
                const char cell=board[i];
                if(cell!='-')text(x+31,y+23,String(cell),8);
            }
            if (online) {
                const char won=LocalGame::winner(board);
                paintOnlineGameStatus(canvas(), 0, 0, GxEPD_BLACK, board);
                if (ui_.matchmakingAvailable && won != '-' && ui_.onlineAck == ui_.onlineRevision)
                    button(430,340,320,70,"Find another opponent");
            } else {
                paintLocalGameStatus(canvas(), 0, 0, GxEPD_BLACK, board);
                button(430,340,320,70,"New game");
            }
        } else if (ui_.screen == Screen::Networks) {
            text(30, 84, ui_.message, 1);
            if (ui_.bars()) text(430, 84, "Connected: " + WiFi.SSID().substring(0, 24), 1);
            for (int row = 0; row < 5 && ui_.first + row < ui_.count; ++row) {
                const int index = ui_.first + row;
                const int y = 104 + row * 60;
                button(30, y, 740, 56, WiFi.SSID(index).substring(0, 42));
                text(640, y + 16, String(WiFi.RSSI(index)) + "dBm", 1);
            }
            button(30, 414, 180, 54, "Scan again");
            if(ui_.hasSavedNetwork)button(214,414,110,54,"Forget");
            button(330, 414, 190, 54, "Previous");
            button(550, 414, 220, 54, "Next");
        } else if (ui_.screen == Screen::Password) {
            text(30, 88, ui_.ssid.substring(0, 36), 2);
            String masked;
            if (ui_.reveal) masked = ui_.password;
            else for (unsigned i = 0; i < ui_.password.length(); ++i) masked += '*';
            text(30, 118, ui_.openNetwork ? "Open network" : masked.substring(masked.length() > 38 ? masked.length() - 38 : 0), 2);
            button(510,84,136,50,ui_.remember?"Save: ON":"Save: OFF");
            button(650, 84, 120, 50, ui_.reveal ? "Hide" : "Show");
            for (int row = 0; row < 4; ++row) for (int col = 0; col < 10; ++col) {
                const char ch = HomeUi::keyAt(row, col, ui_.uppercase, ui_.symbols);
                button(24 + col * 75, 144 + row * 58, 70, 54, String(ch));
            }
            button(24, 400, 125, 65, ui_.uppercase ? "SHIFT" : "Shift");
            button(155, 400, 139, 65, ui_.symbols ? "Letters" : "Symbols");
            button(300, 400, 124, 65, "Space");
            button(430, 400, 119, 65, "Back");
            button(555, 400, 218, 65, "Connect");
        } else if (ui_.screen == Screen::Storage) {
            text(34, 115, ui_.storageOk ? "Internal LittleFS: ready" : "Internal LittleFS: unavailable", 3);
            text(34, 185, "Verified boot counter: " + String(ui_.boots), 2);
            if (ui_.storageOk) text(34, 230, "Capacity: " + String(LittleFS.totalBytes() / 1024) + " KiB", 2);
            text(34, 310, ui_.sdReady ? "microSD: mounted" : "microSD: unavailable", 2);
            if(ui_.sdReady)text(34,350,"Card capacity: "+String((uint32_t)(ui_.sdBytes/1000000ULL))+" MB",2);
        } else if (ui_.screen == Screen::Grayscale) {
            text(34, 115, "GDEY075T7 / 800 x 480", 3);
            text(34, 185, "Native four-level grayscale", 2);
            const uint16_t shades[]={GxEPD_BLACK,GxEPD_DARKGREY,GxEPD_LIGHTGREY,GxEPD_WHITE};
            const char* names[]={"Black","Dark gray","Light gray","White"};
            for(int i=0;i<4;++i){const int x=34+188*i;canvas().fillRect(x,240,160,100,shades[i]);canvas().drawRect(x,240,160,100,GxEPD_BLACK);text(x,355,names[i],2);}
        }
    }

    void drawFeedback() {
        for (unsigned i = 0; i < keypad_.count(); ++i) {
            panel_.fillCircle(88 + 22 * i, top_ + 36, 6, GxEPD_BLACK);
        }
        const char* label = keypad_.submitted() ? "Demo complete" :
                            (keypad_.count() == 0 ? "Tap a number" : "Ready to submit");
        drawText(344, 26, label, GrayLevel::Black, 2);
    }

    static uint16_t color(GrayLevel level) {
        return level == GrayLevel::Black ? GxEPD_BLACK : GxEPD_WHITE;
    }
    GxEPD2_750_GDEY075T7 driver_{displayCs,displayDc,displayReset,displayBusy};
    GxEPD2_4G_BW_R<GxEPD2_750_GDEY075T7, config::kPageRows> panel_{driver_};
    GxEPD2_4G_4G_R<GxEPD2_750_GDEY075T7, config::kPageRows> gray_{driver_};
    const KeypadDemo& keypad_;
    HomeUi& ui_;
    LocalGame& game_;
    bool initialized_ = false;
    bool keypadPartial_ = false;
    bool drawingGray_ = false;
    bool lastWasGray_ = false;
    int pressedX_ = -1, pressedY_ = -1;
    int highlightX_ = 0, highlightY_ = 0, highlightW_ = 0, highlightH_ = 0;
    unsigned partialUpdates_ = 0;
    uint32_t lastScreenRedraw_ = 0;
    uint16_t top_ = 0;
};

H2LittleFsFiles files;
H2Esp32PinStore protectedStore;
core::ResourceCoordinator resources;
H2Esp32Sd sdBackend(SPI,21);
H2SdFiles sdFiles(sdBackend,resources,1);
H2PersistentStorage storage(files, &protectedStore, &sdFiles);
#if defined(AMUSLATE_DISPOSABLE_FIXTURE) || defined(AMUSLATE_HOSTED_PILOT) || defined(AMUSLATE_MATCHMAKING_PREVIEW)
constexpr H2ReviewedRpcOptions reviewedRpcs{true, false, false, false, true};
#else
constexpr H2ReviewedRpcOptions reviewedRpcs{false, false, false, false, true};
#endif
H2Esp32Console console(storage, benchCa, benchProject, benchKey, reviewedRpcs, &protectedStore, &protectedStore);
hal::Esp32PowerHal wakePower;

bool runTimerWakeCheckin(HomeUi& ui) {
    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_TIMER) {
        Serial.println("H3_WAKE regular interactive boot");
        return false;
    }
    H2DeviceBinding binding;
    const auto battery = wakePower.readBattery(millis());
    if (!battery.valid || !battery.calibrationValid || !*benchProject || !*benchKey ||
        protectedStore.loadDevice(binding) != Status::Ok || !binding.hasValidToken()) {
        Serial.println("H3_WAKE timer check-in prerequisites unavailable");
        return false;
    }
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    ui.restoreNetwork();
    H3CheckinReceipt receipt;
    const auto result = runH3ScheduledWake(console, files, resources, 1,
        [](uint32_t now) { return wakePower.readBattery(now); }, std::nullopt, receipt);
    Serial.printf("H3_WAKE timer check-in status=%u\n", unsigned(result));
    return true;
}
H2SignInScreen signIn = console.createSignInScreen();
#ifdef AMUSLATE_MATCHMAKING_PREVIEW
std::string matchmakingAssignment;
uint32_t nextMatchmakingPoll = 0;
uint32_t matchmakingReplyWindowStarted = 0;
H2TicTacToeBoard matchmakingBoard;
bool requestNewMatch = false;
bool matchmakingSyncPending = false;
#endif
bool benchClockReady = false;
class BufferedSignInTouch final : public hal::TouchHal {
public:
    bool init(int, int) override { return false; }
    bool prepareWake(int) override { return false; }
    bool poll(TouchEvent& out) override {
        if (!pending) return false;
        out = *pending;
        pending.reset();
        return true;
    }
    std::optional<TouchEvent> pending;
};
BufferedSignInTouch signInTouch;
LocalGame game(console.kernel());
KeypadDemo keypad;
HomeUi ui;
PrototypeDisplay display(keypad, ui, game);
#ifdef AMUSLATE_BROWSER_PAIRING
std::string pairingSecret;
char pairingMessage[48]{};
uint32_t pairingStarted = 0;
uint32_t pairingPoll = 0;
#ifdef AMUSLATE_PAIRING_HARDWARE_TEST
bool pairingDropNextMove = false;
uint32_t pairingReconnectAt = 0;
#endif

int consolePairRequest(const char* action, const std::string& secret, ArduinoJson::JsonDocument& result) {
    const std::string body = std::string("{\"action\":\"") + action + "\",\"secret\":\"" + secret + "\"}";
    std::string response;
    const auto status = console.pairingRequest(benchProject, benchKey, body, response);
    const auto parsed = status == 200 && !deserializeJson(result, response);
    if (!response.empty()) memset(response.data(), 0, response.size());
    return parsed ? 200 : status == 200 ? -1 : status;
}

void clearBrowserPairing() {
    if (!pairingSecret.empty()) memset(pairingSecret.data(), 0, pairingSecret.size());
    pairingSecret.clear();
}

void beginBrowserPairing() {
    clearBrowserPairing();
    constexpr char hex[] = "0123456789abcdef";
    uint8_t bytes[32];
    esp_fill_random(bytes, sizeof(bytes));
    for (const auto byte : bytes) {
        pairingSecret.push_back(hex[byte >> 4]);
        pairingSecret.push_back(hex[byte & 15]);
    }
    ArduinoJson::JsonDocument result;
    const auto status = consolePairRequest("start", pairingSecret, result);
    const char* code = result["code"] | "";
    if (status != 200 || strlen(code) != 10) {
        clearBrowserPairing();
        ui.signInMessage = "Could not get a pairing code. Try again.";
        return;
    }
    pairingStarted = pairingPoll = millis();
    snprintf(pairingMessage, sizeof(pairingMessage), "Pair on staging. Code: %s", code);
    ui.signInMessage = pairingMessage;
#ifdef AMUSLATE_PAIRING_HARDWARE_TEST
    Serial.printf("OS_PROTOTYPE PAIR_CODE %s\n", code);
#endif
}

void pollBrowserPairing() {
    if (pairingSecret.empty()) return;
    if (ui.screen != Screen::SignIn) { clearBrowserPairing(); return; }
    const auto now = millis();
    if (now - pairingStarted >= 300000) {
        clearBrowserPairing();
        ui.signInMessage = "Pairing code expired. Start sign-in again.";
        display.renderScreen(true);
        return;
    }
    if (now - pairingPoll < 3000 || WiFi.status() != WL_CONNECTED) return;
    pairingPoll = now;
    ArduinoJson::JsonDocument result;
    if (consolePairRequest("redeem", pairingSecret, result) != 200) return;
    const auto* token = result["access_token"].as<const char*>();
    if (!token) return;
    std::string credential(token);
    result.clear();
    clearBrowserPairing();
    const auto signedIn = console.sessionControls().submitPlayerCredential(credential);
    ui.playerSignedIn = signedIn.code == Status::Ok && signedIn.canPlay;
    ui.signInMessage = ui.playerSignedIn ? "Player session verified" : "Pairing failed. Start sign-in again.";
    Serial.printf("OS_PROTOTYPE PAIR_SIGNIN status=%u verified=%u\n",
                  unsigned(signedIn.code), unsigned(ui.playerSignedIn));
    display.renderScreen(true);
}
#endif

hal::Esp32I2cTransport i2c(Wire);
hal::Gt911TouchHal touch(&i2c);
bool touchReady = false;
enum class KeypadLayout { None, Digits, Pin, Email, Code, Password, PasswordUpper, Symbols };
RefreshTaps refreshTaps;
bool captureKeypadTaps = false;

KeypadLayout activeKeypad() {
    switch (ui.screen) {
        case Screen::Keypad: return KeypadLayout::Digits;
        case Screen::Pin: return KeypadLayout::Pin;
        case Screen::SignIn:
            if (signIn.active())
                return signIn.editingEmail() ? KeypadLayout::Email : KeypadLayout::Code;
            return KeypadLayout::None;
        case Screen::Password:
            if (ui.symbols) return KeypadLayout::Symbols;
            return ui.uppercase ? KeypadLayout::PasswordUpper : KeypadLayout::Password;
        default: return KeypadLayout::None;
    }
}

bool isTypingTap(KeypadLayout layout, const TouchEvent& event) {
    if (event.kind != TouchEvent::Kind::Press) return false;
    switch (layout) {
        case KeypadLayout::Digits:
        case KeypadLayout::Pin:
        case KeypadLayout::Code: {
            const auto key = static_cast<char>(h2SignInKey(event));
            return (key >= '0' && key <= '9') || key == '\b';
        }
        case KeypadLayout::Email: {
            const auto key = h2EmailKey(event);
            return key >= ' ' || key == '\b';
        }
        case KeypadLayout::Password:
        case KeypadLayout::PasswordUpper:
        case KeypadLayout::Symbols: {
            const auto x = event.point.x, y = event.point.y;
            return (x >= 24 && x < 774 && y >= 144 && y < 376) ||
                   (x >= 300 && x < 555 && y >= 400 && y < 465);
        }
        default: return false;
    }
}

void pollDuringDisplayRefresh(const void*) {
    static uint32_t lastPoll = 0;
    const auto now = millis();
    if (touchReady && captureKeypadTaps && now - lastPoll >= 5) {
        lastPoll = now;
        const auto layout = activeKeypad();
        refreshTaps.selectLayout(unsigned(layout));
        TouchEvent event;
        if (touch.poll(event) && isTypingTap(layout, event)) refreshTaps.push(event, now);
    }
    delay(1);
}

class CaptureKeypadTaps {
public:
    explicit CaptureKeypadTaps(bool enabled) { captureKeypadTaps = enabled; }
    ~CaptureKeypadTaps() { captureKeypadTaps = false; }
};

bool otaStartupReady = false;
bool probeOtaApplicationHealth() {
    touchReady = i2c.begin(touchSda, touchScl) && touch.initPolling(touchAddress);
    Serial.printf("H4_STARTUP touch=%u\n", unsigned(touchReady));
    return touchReady;
}
constexpr size_t kConsolePinDigits = 4;
std::string pinEntry;
std::string pinConfirmation;
bool pinFinished = false;
TypingRedraw typingRedraw;
KeypadLayout typingLayout = KeypadLayout::None;
uint32_t lastInteraction = 0;

void clearPin(std::string& pin) {
    volatile char* bytes = pin.empty() ? nullptr : &pin[0];
    for (size_t i = 0; i < pin.size(); ++i) bytes[i] = 0;
    pin.clear();
}

void beginPinEnrollment() {
    clearPin(pinEntry);
    clearPin(pinConfirmation);
    pinFinished = false;
    ui.pinMessage = ui.protectedPinAvailable ? "Choose a four-digit PIN" :
        "Protected PIN storage is unavailable on this board";
    if (ui.protectedPinAvailable) display.renderPin(0, true);
    else display.renderScreen(true);
}

void handlePinTouch(const TouchEvent& event) {
    if (event.point.x >= 690 && event.point.y < 70) {
        clearPin(pinEntry);
        clearPin(pinConfirmation);
        ui.screen = Screen::Home;
        display.clearTap();
        display.renderScreen(true);
        return;
    }
    if (!ui.protectedPinAvailable || pinFinished) return;
    const char key = static_cast<char>(h2SignInKey(event));
    if (key >= '0' && key <= '9' && pinEntry.size() < kConsolePinDigits) {
        pinEntry.push_back(key);
    } else if (key == '\b' && !pinEntry.empty()) {
        pinEntry.back() = '\0';
        pinEntry.pop_back();
    } else if (key == '\r' && pinEntry.size() == kConsolePinDigits) {
        if (pinConfirmation.empty()) {
            pinConfirmation = pinEntry;
            clearPin(pinEntry);
            ui.pinMessage = "Enter the same four digits again";
        } else {
            if (pinEntry == pinConfirmation) {
                const auto result = console.enrollPin(pinEntry);
                pinFinished = result == Status::Ok;
                ui.pinMessage = pinFinished ? "PIN saved" : "PIN could not be saved";
            } else {
                ui.pinMessage = "PINs did not match. Choose four digits.";
            }
            clearPin(pinEntry);
            clearPin(pinConfirmation);
            if (pinFinished) {
                display.clearTap();
                display.renderScreen(true);
                return;
            }
        }
    } else {
        return;
    }
    display.clearTap();
    display.renderPin(pinEntry.size(), true);
}

void redrawKeyboard(KeypadLayout layout, bool partial) {
    const CaptureKeypadTaps capture(true);
    display.clearTap();
    if (layout == KeypadLayout::Pin && ui.protectedPinAvailable && !pinFinished) {
        display.renderPin(pinEntry.size(), partial);
    } else if ((layout == KeypadLayout::Email || layout == KeypadLayout::Code) && signIn.active()) {
        display.useKeypadPartial(partial);
        signIn.repaint(display);
    } else {
        display.renderScreen(partial);
    }
    Serial.printf("OS_PROTOTYPE KEYBOARD_REDRAW full=%u\n", unsigned(!partial));
}

void applyTypingTap(KeypadLayout layout, const TouchEvent& event) {
    bool changed = false;
    switch (layout) {
        case KeypadLayout::Digits:
            changed = keypad.apply(h2SignInKey(event));
            Serial.printf("OS_PROTOTYPE tap x=%u y=%u accepted=%u dots=%u submitted=%u\n",
                          unsigned(event.point.x), unsigned(event.point.y), unsigned(changed),
                          keypad.count(), unsigned(keypad.submitted()));
            break;
        case KeypadLayout::Pin:
            if (ui.protectedPinAvailable && !pinFinished) {
                const char key = static_cast<char>(h2SignInKey(event));
                if (key == '\b' && !pinEntry.empty()) {
                    pinEntry.back() = '\0';
                    pinEntry.pop_back();
                    changed = true;
                } else if (key >= '0' && key <= '9' && pinEntry.size() < kConsolePinDigits) {
                    pinEntry.push_back(key);
                    changed = true;
                }
            }
            break;
        case KeypadLayout::Email:
        case KeypadLayout::Code:
            changed = signIn.editKey(event);
            break;
        default: {
            const auto size = ui.password.length();
            ui.onTap(event.point.x, event.point.y);
            changed = ui.password.length() != size;
            break;
        }
    }
    if (changed) {
        typingLayout = layout;
        typingRedraw.edit(millis());
    }
}

void serviceInteractiveRefresh(KeypadLayout layout, uint32_t now) {
    if (typingLayout != layout) typingRedraw.clear();
    if (typingRedraw.ready(now)) {
        typingRedraw.clear();
        redrawKeyboard(layout, display.canUsePartial());
        return;
    }
    if (!display.refreshDue() || typingRedraw.pending()) return;
    bool onlineCleanupAllowed = ui.screen == Screen::OnlineGame && !ui.matchmakingAvailable;
#ifdef AMUSLATE_MATCHMAKING_PREVIEW
    if (ui.screen == Screen::OnlineGame && matchmakingBoard.completed)
        onlineCleanupAllowed = true;
#endif
    if (layout != KeypadLayout::None && now - lastInteraction >= 1200) {
        redrawKeyboard(layout, false);
    } else if ((onlineCleanupAllowed ||
                (ui.screen == Screen::Game && LocalGame::winner(game.board()) != '-')) &&
               now - lastInteraction >= 2200 && now - display.lastScreenRedraw() >= 2200) {
        display.clearTap();
        display.renderScreen();
    }
}

#if defined(AMUSLATE_DISPOSABLE_FIXTURE) || defined(AMUSLATE_HOSTED_PILOT)
#ifdef AMUSLATE_HOSTED_PILOT
constexpr auto fixtureAccount = AMUSLATE_PILOT_ACCOUNT;
constexpr int32_t fixtureBaseRevision = 1;
#else
constexpr auto fixtureAccount = "71000000-0000-0000-0000-000000000001";
constexpr int32_t fixtureBaseRevision = 0;
#endif
constexpr auto fixtureMatch = AMUSLATE_FIXTURE_MATCH;

Status loadOnlineFixture() {
    Checkpoint saved;
    const auto status = console.kernel().loadMatch(fixtureAccount, fixtureMatch, saved);
    if (status == Status::NotFound) {
        memcpy(ui.onlineBoard, "---------", sizeof(ui.onlineBoard));
        ui.onlineRevision = ui.onlineAck = fixtureBaseRevision;
        return status;
    }
    if (status != Status::Ok) return status;
    constexpr std::string_view prefix = "{\"board\":\"";
    if (saved.publicJson.size() != prefix.size() + 11 ||
        saved.publicJson.compare(0, prefix.size(), prefix) != 0 ||
        saved.publicJson.compare(prefix.size() + 9, 2, "\"}") != 0 ||
        saved.publicJson.substr(prefix.size(), 9).find_first_not_of("-XO") != std::string::npos)
        return Status::Corrupted;
    memcpy(ui.onlineBoard, saved.publicJson.data() + prefix.size(), 9);
    ui.onlineRevision = saved.stateVersion;
    ui.onlineAck = saved.ackedCloudVersion;
    return Status::Ok;
}

Status queueOnlineFixtureMove(unsigned cell) {
    if (!ui.playerSignedIn) return Status::AuthRequired;
    const auto loaded = loadOnlineFixture();
    if (loaded != Status::Ok && loaded != Status::NotFound) return loaded;
    if (ui.onlineRevision != ui.onlineAck) return Status::BadVersion;
#ifdef AMUSLATE_HOSTED_PILOT
    if (ui.onlineRevision > fixtureBaseRevision) return Status::BadArg;
#endif
    LocalGame::Board board;
    std::copy_n(ui.onlineBoard, board.size(), board.begin());
    if (cell >= board.size() || board[cell] != '-' || LocalGame::winner(board) != '-')
        return Status::BadArg;
    const auto expected = ui.onlineRevision;
    board[cell] = (expected - fixtureBaseRevision) % 2 ? 'O' : 'X';
    Checkpoint checkpoint;
    checkpoint.ownerAccountId = fixtureAccount;
    checkpoint.matchId = fixtureMatch;
    checkpoint.gameSlug = "tic-tac-toe";
    checkpoint.sessionId = "fixture";
    checkpoint.stateVersion = expected + 1;
    checkpoint.ackedCloudVersion = expected;
    checkpoint.activeSeat = (expected - fixtureBaseRevision + 1) % 2;
    checkpoint.topology = 2;
    checkpoint.turnState = LocalGame::winner(board) == '-' ? 1 : 3;
    checkpoint.lifecycle = LocalGame::winner(board) == '-' ? 1 : 3;
    checkpoint.publicJson = "{\"board\":\"" + std::string(board.data(), board.size()) + "\"}";
    char action[37];
    snprintf(action, sizeof(action), "74000000-0000-0000-0000-%012lu", (unsigned long)checkpoint.stateVersion);
    const auto queued = console.kernel().queueMultiplayerMove(fixtureAccount, checkpoint, action, expected, time(nullptr));
    if (queued == Status::Ok) {
        std::copy(board.begin(), board.end(), ui.onlineBoard);
        ui.onlineRevision = checkpoint.stateVersion;
    }
    return queued;
}
#endif

#ifdef AMUSLATE_DISPOSABLE_FIXTURE
bool runFixtureCommand(const String& cmd) {
    if (cmd == "FIXTURE_BEGIN") {
        signIn.cancel();
        const auto status = signIn.begin("player@example.test");
        if (status == Status::Ok) {
            ui.screen = Screen::SignIn;
            ui.signInMessage = "Enter the code from the disposable inbox";
            display.useKeypadPartial(false);
            signIn.poll(display, signInTouch);
        }
        Serial.printf("OS_PROTOTYPE FIXTURE_BEGIN status=%u\n", unsigned(status));
        return true;
    }
    if (cmd.startsWith("FIXTURE_CODE ")) {
        const auto code = cmd.substring(13);
        if (code.length() != 6 || !signIn.active() || signIn.digitCount() != 0) return true;
        for (const char digit : code) if (digit < '0' || digit > '9') return true;
        TouchEvent event{};
        event.kind = TouchEvent::Kind::Press;
        for (const char digit : code) {
            const int i = digit - '1';
            event.point.x = digit == '0' ? 340 : 180 + 160 * (i % 3);
            event.point.y = digit == '0' ? 420 : 180 + 80 * (i / 3);
            signIn.onTouch(event);
        }
        event.point.x = 500;
        event.point.y = 420;
        const auto result = signIn.onTouch(event);
        ui.playerSignedIn = result && result->canPlay && result->code == Status::Ok;
        ui.signInMessage = ui.playerSignedIn ? "Player session verified" : "Code rejected";
        if (ui.playerSignedIn) display.renderScreen();
        else signIn.render(display);
        Serial.printf("OS_PROTOTYPE FIXTURE_KEYPAD status=%u verified=%u\n",
                      unsigned(result ? result->code : Status::BadArg),unsigned(ui.playerSignedIn));
        return true;
    }
    if (cmd != "FIXTURE_QUEUE" && cmd != "FIXTURE_SEND" && cmd != "FIXTURE_STATUS") return false;
    Checkpoint checkpoint;
    auto& kernel = console.kernel();
    if (cmd == "FIXTURE_QUEUE") {
        const auto loaded = loadOnlineFixture();
        const auto status = loaded == Status::Ok || loaded == Status::NotFound
            ? queueOnlineFixtureMove(ui.onlineRevision == 0 ? 0 : 4) : loaded;
        Serial.printf("OS_PROTOTYPE FIXTURE_QUEUE status=%u revision=%ld\n", unsigned(status),(long)ui.onlineRevision);
    } else if (cmd == "FIXTURE_SEND") {
        const auto status = console.sendNextMove(fixtureMatch);
        Serial.printf("OS_PROTOTYPE FIXTURE_SEND status=%u\n", unsigned(status));
    } else {
        OutboxItem item;
        const auto loaded = kernel.loadMatch(fixtureAccount, fixtureMatch, checkpoint);
        const auto pending = kernel.nextPendingMove(fixtureAccount, fixtureMatch, item);
        Serial.printf("OS_PROTOTYPE FIXTURE_STATUS load=%u revision=%ld ack=%ld pending=%u state=%s\n",
                      unsigned(loaded),(long)checkpoint.stateVersion,(long)checkpoint.ackedCloudVersion,
                      unsigned(pending),checkpoint.publicJson.c_str());
    }
    return true;
}
#endif
}

#ifdef AMUSLATE_MATCHMAKING_PREVIEW
void pollMatchmakingBoard() {
    const auto account = console.playerAccount();
    if (account.empty()) return;
    Checkpoint pending;
    const auto loaded = console.kernel().loadMatch(account, matchmakingAssignment, pending);
    const bool pendingMove = loaded == Status::Ok &&
        pending.stateVersion > pending.ackedCloudVersion;
    matchmakingSyncPending = pendingMove;
    String message;
    if (pendingMove) {
        const auto synced = console.pollMoveSync(matchmakingAssignment, millis());
        if (!synced || *synced == Status::IoFail) {
            message = "Sending saved move...";
        } else if (*synced != Status::Ok) {
            message = "Move sync needs attention";
        } else {
            matchmakingSyncPending = false;
        }
    } else if (loaded != Status::Ok && loaded != Status::NotFound) {
        message = "Saved match unavailable";
    }
    if (!message.isEmpty()) {
        String& shown = ui.screen == Screen::Matchmaking ? ui.matchmakingMessage : ui.gameMessage;
        if (shown != message) {
            shown = message;
            display.renderScreen(true);
        }
        return;
    }

    H2TicTacToeBoard snapshot;
    const auto status = console.readTicTacToeBoard(matchmakingAssignment, snapshot);
    const bool opening = ui.screen == Screen::Matchmaking;
    if (status == Status::Ok && opening && loaded == Status::NotFound && !snapshot.completed)
        storage.prepareMoveSlot(account, matchmakingAssignment);
    if (status != Status::Ok) {
        String& shown = opening ? ui.matchmakingMessage : ui.gameMessage;
        message = status == Status::AuthRequired ? "Sign in again to continue" : "Reconnecting to match...";
        if (shown != message) {
            shown = message;
            display.renderScreen(true);
        }
        return;
    }
    // Our mark is already visible. While waiting for the opponent, a
    // confirmation of the same board need not spend another screen refresh.
    if (!opening && !snapshot.completed && snapshot.activeSeat != snapshot.seat &&
        snapshot.version == ui.onlineRevision && snapshot.board == ui.onlineBoard &&
        ui.gameMessage == "Waiting for reply...") {
        ui.onlineAck = snapshot.version;
        matchmakingBoard = std::move(snapshot);
        return;
    }
    message = String("You are ") + (snapshot.seat == 0 ? "X" : "O");
    if (!snapshot.completed)
        message += snapshot.activeSeat == snapshot.seat ? ". Your turn" : ". Opponent's turn";
    const bool saveResult = snapshot.completed && loaded == Status::Ok && !pendingMove &&
        LocalGame::applyTerminalSnapshot(pending, snapshot.board, snapshot.version, snapshot.activeSeat);
    const bool changed = opening || snapshot.version != matchmakingBoard.version || ui.gameMessage != message;
    std::optional<unsigned> changedCell;
    if (!opening && !snapshot.completed && snapshot.version == ui.onlineRevision + 1) {
        for (unsigned cell = 0; cell < 9; ++cell) {
            if (ui.onlineBoard[cell] == snapshot.board[cell]) continue;
            if (changedCell || ui.onlineBoard[cell] != '-') {
                changedCell.reset();
                break;
            }
            changedCell = cell;
        }
    }
    matchmakingBoard = std::move(snapshot);
    if (changed) {
        memcpy(ui.onlineBoard, matchmakingBoard.board.c_str(), sizeof(ui.onlineBoard));
        ui.onlineBaseRevision = 1;
        ui.onlineRevision = ui.onlineAck = matchmakingBoard.version;
        ui.gameMessage = message;
        ui.screen = Screen::OnlineGame;
        Serial.printf("OS_PROTOTYPE MATCHMAKING_BOARD revision=%ld seat=%u active=%u\n",
            (long)ui.onlineRevision, unsigned(matchmakingBoard.seat), unsigned(matchmakingBoard.activeSeat));
        display.clearTap();
        if (changedCell) display.renderOnlineMove(*changedCell);
        else display.renderScreen(!opening);
    }
    if (saveResult) {
        const auto saved = console.kernel().saveMoveAndCheckpoint(account, pending, nullptr, time(nullptr));
        if (saved != Status::Ok) {
            ui.gameMessage = "Result shown. Save pending.";
            display.renderScreen(true);
        }
    }
}

void findMatchmakingOpponent(bool rematch) {
    matchmakingAssignment.clear();
    requestNewMatch = rematch;
    matchmakingReplyWindowStarted = 0;
    nextMatchmakingPoll = millis();
    ui.matchmakingMessage = rematch ? "Finding another opponent..." : "Connecting...";
    ui.screen = Screen::Matchmaking;
}

void tapMatchmakingBoard(int x, int y) {
    if (matchmakingBoard.completed && !matchmakingSyncPending &&
        x >= 430 && x < 750 && y >= 340 && y < 410) {
        findMatchmakingOpponent(true);
        display.renderScreen(true);
        return;
    }
    const auto selected = ticTacToeCellAt(x, y);
    if (!selected || matchmakingSyncPending || matchmakingBoard.completed ||
        matchmakingBoard.activeSeat != matchmakingBoard.seat || WiFi.status() != WL_CONNECTED) return;
    const unsigned cell = *selected;
    if (matchmakingBoard.board[cell] != '-') return;

    std::string board = matchmakingBoard.board;
    board[cell] = matchmakingBoard.seat == 0 ? 'X' : 'O';
    Checkpoint move;
    move.ownerAccountId = console.playerAccount();
    move.matchId = matchmakingAssignment;
    move.gameSlug = "tic-tac-toe";
    move.sessionId = "matchmaking";
    move.stateVersion = matchmakingBoard.version + 1;
    move.ackedCloudVersion = matchmakingBoard.version;
    move.activeSeat = 1 - matchmakingBoard.seat;
    move.topology = 2;
    LocalGame::Board candidate;
    std::copy_n(board.begin(), candidate.size(), candidate.begin());
    move.turnState = move.lifecycle = LocalGame::winner(candidate) == '-' ? 1 : 3;
    move.publicJson = "{\"board\":\"" + board + "\"}";
    uint32_t entropy[4];
    esp_fill_random(entropy, sizeof(entropy));
    char action[37];
    snprintf(action, sizeof(action), "%08lx-%04lx-%04lx-%04lx-%04lx%08lx",
        (unsigned long)entropy[0], (unsigned long)(entropy[1] >> 16),
        (unsigned long)(0x4000 | (entropy[1] & 0xfff)),
        (unsigned long)(0x8000 | ((entropy[2] >> 16) & 0x3fff)),
        (unsigned long)(entropy[2] & 0xffff), (unsigned long)entropy[3]);
    // Give visual feedback before flash and HTTPS can block the UI.
    const auto tappedAt = millis();
    ui.onlineRevision = move.stateVersion;
    memcpy(ui.onlineBoard, board.c_str(), sizeof(ui.onlineBoard));
    ui.gameMessage = "Waiting for reply...";
    display.renderOnlineMove(cell);
    Serial.printf("OS_PROTOTYPE MATCHMAKING_FEEDBACK elapsed_ms=%lu\n",
                  static_cast<unsigned long>(millis() - tappedAt));

    const auto status = console.kernel().queueMultiplayerMove(
        move.ownerAccountId, move, action, matchmakingBoard.version, time(nullptr));
    Serial.printf("OS_PROTOTYPE MATCHMAKING_MOVE status=%u revision=%ld\n",
                  unsigned(status), (long)move.stateVersion);
    if (status == Status::Ok) {
#if defined(AMUSLATE_BROWSER_PAIRING) && defined(AMUSLATE_PAIRING_HARDWARE_TEST)
        if (pairingDropNextMove) {
            pairingDropNextMove = false;
            matchmakingSyncPending = true;
            WiFi.disconnect(false, false);
            pairingReconnectAt = millis() + 5000;
            Serial.printf("OS_PROTOTYPE PAIR_WIFI_DROP revision=%ld\n", (long)move.stateVersion);
            return;
        }
#endif
        // The move is already durable, so send it without reloading its checkpoint.
        const auto synced = console.pollMoveSync(matchmakingAssignment, millis());
        matchmakingSyncPending = !synced || *synced != Status::Ok;
        if (!matchmakingSyncPending) {
            ui.onlineAck = move.stateVersion;
            matchmakingReplyWindowStarted = millis();
        }
        nextMatchmakingPoll = millis();
    } else {
        ui.onlineRevision = matchmakingBoard.version;
        memcpy(ui.onlineBoard, matchmakingBoard.board.c_str(), sizeof(ui.onlineBoard));
        ui.gameMessage = "Could not save move";
        display.renderScreen(true);
    }
}

#endif

void setup() {
    Serial.begin(115200); Serial.setTimeout(100);
    H4TrialOutcome otaOutcome;
    const auto otaStatus = settleH4Esp32Startup(files, storage, resources, kH4VerifiedRollback,
                                               probeOtaApplicationHealth, otaOutcome);
    Serial.printf("H4_STARTUP status=%u outcome=%u\n", unsigned(otaStatus),
                  unsigned(otaStatus == Status::Ok ? otaOutcome : H4TrialOutcome::NoTrial));
    if (otaStatus != Status::Ok) return;
    otaStartupReady = true;
#ifdef AMUSLATE_MATCHMAKING_PREVIEW
    ui.matchmakingAvailable = true;
#endif
#if defined(AMUSLATE_DISPOSABLE_FIXTURE) || defined(AMUSLATE_HOSTED_PILOT)
    ui.onlineTestAvailable = true;
    ui.onlineBaseRevision = fixtureBaseRevision;
    ui.onlineRevision = ui.onlineAck = fixtureBaseRevision;
#endif
#ifdef AMUSLATE_HOSTED_PILOT
    ui.hostedPilot = true;
#endif
    ui.storageOk = mountPrototypeStorage("spiffs") && testPrototypeStorage(ui.boots);
    Serial.printf("OS_PROTOTYPE STORAGE %s boots=%lu\n", ui.storageOk ? "PASS" : "FAIL", (unsigned long)ui.boots);
    const auto protectedStatus = protectedStore.begin();
    const bool wakeStartedWifi = ui.storageOk && runTimerWakeCheckin(ui);
    ui.protectedPinAvailable = protectedStatus == Status::Ok;
    const auto boot = console.startGuest();
    Serial.printf("OS_PROTOTYPE guest=%u protected_storage=%u\n",
                  unsigned(boot.code), unsigned(protectedStatus));
    display.init();
    const auto sdStatus=sdFiles.mount();
    ui.sdReady=sdStatus==Status::Ok;
    ui.sdBytes=ui.sdReady?SD.cardSize():0;
    Serial.printf("OS_PROTOTYPE SD status=%u bytes=%llu\n",unsigned(sdStatus),(unsigned long long)ui.sdBytes);
    const auto gameStatus=game.load();
    ui.gameMessage=gameStatus==Status::Ok?"Saved game restored":gameStatus==Status::NotFound?"Ready to play":"Save unavailable";
    Serial.printf("OS_PROTOTYPE GAME_LOAD status=%u revision=%ld board=%.9s\n",unsigned(gameStatus),(long)game.version(),game.board().data());
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    if (!wakeStartedWifi) ui.restoreNetwork();
    display.renderScreen();
    Serial.println("OS_PROTOTYPE HOME_READY");
    ui.lastConnected = WiFi.status() == WL_CONNECTED;
    if (!touchReady) touchReady = i2c.begin(touchSda, touchScl) && touch.initPolling(touchAddress);
    Serial.printf("OS_PROTOTYPE GT911 %s\n", touchReady ? "READY" : "UNAVAILABLE");
}

#ifdef AMUSLATE_BATCH_SELFTEST
void runKeypadBatchSelftest() {
    if (ui.screen != Screen::Home || keypad.count() != 0) {
        Serial.println("BATCH_SELFTEST preconditions_failed");
        return;
    }
    ui.screen = Screen::Keypad;
    display.clearTap();
    display.renderScreen();
    refreshTaps.selectLayout(unsigned(KeypadLayout::Digits));
    const uint16_t points[][2] = {{378, 200}, {378, 277}, {378, 349}, {220, 425}};
    for (const auto& point : points) {
        TouchEvent press;
        press.kind = TouchEvent::Kind::Press;
        press.point.x = point[0];
        press.point.y = point[1];
        refreshTaps.push(press);
    }
    TouchEvent press;
    const unsigned expected[] = {1, 2, 3, 2};
    bool order = true;
    unsigned count = 0;
    while (refreshTaps.take(press)) {
        applyTypingTap(KeypadLayout::Digits, press);
        order &= count < 4 && keypad.count() == expected[count];
        ++count;
    }
    const auto last = millis();
    lastInteraction = last;
    serviceInteractiveRefresh(KeypadLayout::Digits, last + 40);
    const bool held = typingRedraw.pending();
    serviceInteractiveRefresh(KeypadLayout::Digits, last + 80);
    const bool rendered = !typingRedraw.pending();

    for (unsigned i = 1; i < config::kMonoZoneMaxPartialBeforeFullRefresh; ++i)
        redrawKeyboard(KeypadLayout::Digits, true);
    lastInteraction = millis();
    serviceInteractiveRefresh(KeypadLayout::Digits, lastInteraction + 100);
    const bool deferred = display.refreshDue();
    serviceInteractiveRefresh(KeypadLayout::Digits, lastInteraction + 1200);
    const bool cleared = !display.refreshDue();
    Serial.printf("BATCH_SELFTEST order=%u inputs=%u dots=%u held=%u drawn=%u delayed_full=%u idle_full=%u\n",
                  unsigned(order), count, keypad.count(), unsigned(held), unsigned(rendered),
                  unsigned(deferred), unsigned(cleared));
    keypad = {};
    ui.screen = Screen::Home;
    display.renderScreen();
}
#endif

void loop() {
    if (!otaStartupReady) { delay(50); return; }
#ifdef AMUSLATE_SIGNED_CLOCK
    static bool clockAttempted = false;
    if (!clockAttempted && ui.screen == Screen::Home && WiFi.status() == WL_CONNECTED) {
        clockAttempted = true;
        benchClockReady = console.bootstrapClock(benchProject, benchKey, stagingClockPublicKey);
        Serial.printf("OS_PROTOTYPE CLOCK_AUTO ready=%u\n", unsigned(benchClockReady));
    }
#endif
    console.serviceMatchConnection(ui.screen == Screen::OnlineGame);
    if(Serial.available()){
        String cmd=Serial.readStringUntil('\n');
        cmd.trim();
#if defined(AMUSLATE_BROWSER_PAIRING) && defined(AMUSLATE_PAIRING_HARDWARE_TEST)
        if (cmd == "PAIR_MATCH" && ui.playerSignedIn) {
            findMatchmakingOpponent(true);
            display.renderScreen(true);
            return;
        }
        if (cmd.startsWith("PAIR_SAVE ") && ui.playerSignedIn) {
            const std::string match(cmd.c_str() + 10);
            const auto account = console.playerAccount();
            Checkpoint saved;
            bool backup = false;
            const auto status = console.kernel().loadMatch(account, match, saved, &backup);
            Serial.printf("OS_PROTOTYPE PAIR_SAVE status=%u revision=%ld ack=%ld backup=%u state=%s\n",
                unsigned(status), (long)saved.stateVersion, (long)saved.ackedCloudVersion,
                unsigned(backup), saved.publicJson.c_str());
            return;
        }
        if (cmd == "PAIR_STATUS") {
            Serial.printf("OS_PROTOTYPE PAIR_MATCH revision=%ld ack=%ld board=%.9s\n",
                          (long)ui.onlineRevision, (long)ui.onlineAck, ui.onlineBoard);
            return;
        }
        if (cmd.startsWith("PAIR_MOVE ") && cmd.length() == 11 && ui.screen == Screen::OnlineGame) {
            const auto cell = cmd[10] - '0';
            if (cell >= 0 && cell < 9)
                tapMatchmakingBoard(ticTacToeCellX(cell) + 10, ticTacToeCellY(cell) + 10);
            return;
        }
        if (cmd == "PAIR_DROP_NEXT") {
            pairingDropNextMove = true;
            return;
        }
        if (cmd == "PAIR_TEST" && benchClockReady && !ui.playerSignedIn) {
            ui.screen = Screen::SignIn;
            beginBrowserPairing();
            display.renderScreen(true);
            return;
        }
#endif
#ifdef AMUSLATE_BATCH_SELFTEST
        if (cmd == "OS_BATCH_TEST") { runKeypadBatchSelftest(); return; }
#endif
#ifdef AMUSLATE_DISPOSABLE_FIXTURE
        if (runFixtureCommand(cmd)) return;
#ifdef AMUSLATE_MATCHMAKING_PREVIEW
        if (cmd == "FIXTURE_FIND" && ui.playerSignedIn) {
            findMatchmakingOpponent(false);
            display.renderScreen(true);
            return;
        }
        if (cmd == "FIXTURE_MATCHMAKING_TAP" && ui.screen == Screen::OnlineGame) {
            tapMatchmakingBoard(55, 110);
            return;
        }
        if (cmd == "FIXTURE_MATCHMAKING_STATUS") {
            Serial.printf("OS_PROTOTYPE FIXTURE_MATCHMAKING_STATUS playable=%u revision=%ld ack=%ld board=%.9s\n",
                unsigned(ui.screen == Screen::OnlineGame), (long)ui.onlineRevision, (long)ui.onlineAck, ui.onlineBoard);
            return;
        }
#endif
#endif
#ifdef AMUSLATE_HOSTED_PILOT
        if (cmd.startsWith("PILOT_EMAIL ") && benchClockReady && WiFi.status() == WL_CONNECTED) {
            if (signIn.active() || ui.playerSignedIn) {
                Serial.println("OS_PROTOTYPE PILOT_EMAIL already_active=1");
                return;
            }
            const auto email = cmd.substring(12);
            const auto status = signIn.begin(email.c_str());
            if (status == Status::Ok) {
                ui.screen = Screen::SignIn;
                ui.signInMessage = "Enter the code sent to your inbox";
                display.useKeypadPartial(true);
                signIn.poll(display, signInTouch);
            }
            Serial.printf("OS_PROTOTYPE PILOT_EMAIL status=%u\n", unsigned(status));
            return;
        }
        if (cmd == "PILOT_STATUS") {
            const auto status = loadOnlineFixture();
            Serial.printf("OS_PROTOTYPE PILOT_STATUS player=%u load=%u revision=%ld ack=%ld board=%.9s\n",
                          unsigned(ui.playerSignedIn), unsigned(status),
                          (long)ui.onlineRevision, (long)ui.onlineAck, ui.onlineBoard);
            return;
        }
#endif
#ifndef AMUSLATE_SIGNED_CLOCK
        if(cmd.startsWith("BENCH_TIME ") && benchCa){
            char* end = nullptr;
            const char* field = cmd.c_str() + 11;
            const auto epoch = strtoull(field, &end, 10);
            benchClockReady = end != field && *end == 0 && epoch >= 1767225600ULL &&
                              console.installTrustedTime(epoch);
            Serial.printf("OS_PROTOTYPE BENCH_TIME ready=%u\n", unsigned(benchClockReady));
        } else
#endif
        if(cmd=="GAME_TEST" && !ui.playerSignedIn && game.version()==0){
            auto a=game.move(0);
            auto b=a==Status::Ok?game.move(4):a;
            Serial.printf("OS_PROTOTYPE GAME_TEST first=%u second=%u revision=%ld board=%.9s\n",unsigned(a),unsigned(b),(long)game.version(),game.board().data());
        } else if(cmd=="OS_SD_TEST"){
            const uint8_t data[]={49,50,51,52,53,54,55,56,57};
            char name[32]; snprintf(name,sizeof(name),"diag-%08lx.txt",(unsigned long)esp_random());
            const std::string path=std::string("/amuslate/exports/guest/")+name;
            uint32_t bytes=0;
            if(sdBackend.size(path,bytes)==Status::NotFound && sdBackend.size(path+".part",bytes)==Status::NotFound){
                auto a=sdFiles.writeExport("guest",name,0,data,sizeof(data));
                auto b=a==Status::Ok?sdFiles.finishExport("guest",name,sizeof(data),0xcbf43926):a;
                uint8_t read[sizeof(data)]{};
                auto c=b==Status::Ok?sdBackend.read(path,0,read,sizeof(read)):b;
                bool same=c==Status::Ok && memcmp(read,data,sizeof(data))==0;
                auto d=sdBackend.remove(path);
                sdBackend.remove(path+".part");
                Serial.printf("OS_PROTOTYPE SD_TEST write=%u verify=%u read=%u same=%u cleanup=%u\n",unsigned(a),unsigned(b),unsigned(c),unsigned(same),unsigned(d));
            }
        } else if(cmd=="OS_STATUS"){
            Serial.printf("OS_PROTOTYPE STATUS sd=%u wifi=%u saved=%u touch=%u revision=%ld board=%.9s\n",unsigned(ui.sdReady),unsigned(ui.bars()),unsigned(ui.hasSavedNetwork),unsigned(touchReady),(long)game.version(),game.board().data());
        }
    }
    TouchEvent event;
    const auto layout = activeKeypad();
    refreshTaps.selectLayout(unsigned(layout));
    uint32_t capturedAt = millis();
    const bool buffered = touchReady && refreshTaps.take(event, &capturedAt);
    if (touchReady && (buffered || touch.poll(event)) && event.kind == TouchEvent::Kind::Press) {
        lastInteraction = millis();
        if (layout == KeypadLayout::Digits)
            Serial.printf("OS_PROTOTYPE KEYPAD_PRESS at_ms=%lu buffered=%u\n",
                          static_cast<unsigned long>(capturedAt), unsigned(buffered));
        if (isTypingTap(layout, event)) {
            if (typingLayout != layout) typingRedraw.clear();
            applyTypingTap(layout, event);
            // Keep the maximum batch age even during a continuous burst.
            serviceInteractiveRefresh(layout, millis());
            return;
        }
        if (ui.screen == Screen::Pin) {
            typingRedraw.clear();
            handlePinTouch(event);
            return;
        }
        if (ui.screen == Screen::SignIn && signIn.active()) {
            if (event.point.x >= 690 && event.point.y < 70) {
                signIn.cancel();
                ui.screen = Screen::Home;
                display.clearTap();
                display.renderScreen(true);
                return;
            }
            if (typingRedraw.pending() && typingLayout == layout) {
                typingRedraw.clear();
                redrawKeyboard(layout, false);
            }
            display.clearTap();
            signInTouch.pending = event;
            display.useKeypadPartial(true);
            const auto result = signIn.poll(display, signInTouch);
            if (result.codeRequest || result.boot) {
                const auto status = result.boot ? result.boot->code : *result.codeRequest;
                Serial.printf("OS_PROTOTYPE PLAYER_AUTH status=%u\n", unsigned(status));
                ui.signInMessage = status == Status::Ok ? "Code requested. Check your inbox." : "Request failed. Try again.";
                if (result.boot && result.boot->canPlay && status == Status::Ok) {
                    ui.playerSignedIn = true;
                    ui.signInMessage = "Player session verified";
                    display.clearTap();
                    display.renderScreen(true);
                } else if (signIn.active()) {
                    signIn.render(display);
                }
            }
            return;
        }
        typingRedraw.clear();
        const auto before = ui.screen;
        if (ui.onTap(event.point.x, event.point.y)) {
            display.selectTap(event.point.x, event.point.y);
            Serial.printf("OS_PROTOTYPE screen=%u\n", unsigned(ui.screen));
            const auto after = ui.screen;
            if (before != after) {
#ifdef AMUSLATE_MATCHMAKING_PREVIEW
                if (before == Screen::Matchmaking && matchmakingAssignment.empty() &&
                    WiFi.status() == WL_CONNECTED) {
                    console.requestTicTacToeAssignment(true, false, matchmakingAssignment);
                }
                if (after == Screen::Matchmaking) {
                    findMatchmakingOpponent(false);
                }
#endif
                // The destination is the feedback for a navigation tap. Repainting
                // the old page first can block touch polling through a full refresh.
                const auto navigationStart = millis();
                display.clearTap();
                if (after == Screen::SignIn) {
                    if (ui.playerSignedIn) {
                        const auto result = console.sessionControls().signOut();
                        ui.playerSignedIn = false;
                        const auto guest = console.startGuest();
                        if (guest.canPlay) game.load();
                        ui.signInMessage = result == Status::Ok && guest.canPlay ? "Signed out" : "Session ended. Check serial status.";
                        Serial.printf("OS_PROTOTYPE PLAYER_SIGNOUT status=%u guest=%u\n",unsigned(result),unsigned(guest.code));
                    } else if (!benchCa || WiFi.status() != WL_CONNECTED) {
                        ui.signInMessage = "Connect to Wi-Fi to sign in.";
                    } else if (!benchClockReady) {
#ifdef AMUSLATE_SIGNED_CLOCK
                        benchClockReady = console.bootstrapClock(benchProject, benchKey, stagingClockPublicKey);
                        Serial.printf("OS_PROTOTYPE CLOCK_AUTO ready=%u\n", unsigned(benchClockReady));
                        if (benchClockReady) {
                            ui.signInMessage = "";
#ifdef AMUSLATE_BROWSER_PAIRING
                            beginBrowserPairing();
#else
                            signIn.beginEmailEntry();
#endif
                        } else {
                            ui.signInMessage = "Could not verify time. Try signing in again.";
                        }
#else
                        ui.signInMessage = "Online sign-in needs a provisioned clock.";
#endif
                    } else {
                        ui.signInMessage = "";
#ifdef AMUSLATE_BROWSER_PAIRING
                        beginBrowserPairing();
#else
                        signIn.beginEmailEntry();
#endif
                    }
                    if (signIn.active()) {
                        display.useKeypadPartial(true);
                        signIn.poll(display, signInTouch);
                    } else display.renderScreen(true);
                } else if (after == Screen::Pin) {
                    beginPinEnrollment();
                } else {
#if defined(AMUSLATE_DISPOSABLE_FIXTURE) || defined(AMUSLATE_HOSTED_PILOT)
                    if (after == Screen::OnlineGame) {
                        const auto status = loadOnlineFixture();
                        ui.gameMessage = status == Status::NotFound ? "Tap a square to play" :
                            status != Status::Ok ? "Match unavailable" :
                            ui.onlineAck < ui.onlineRevision ? "Waiting to sync" : "Match restored";
                    }
#endif
                    display.renderScreen(after != Screen::Game || display.canOpenLocalBoardWithPartial());
                }
                Serial.printf("OS_PROTOTYPE NAV from=%u to=%u elapsed_ms=%lu\n",
                              unsigned(before), unsigned(after),
                              (unsigned long)(millis() - navigationStart));
            } else display.renderScreen(true);
        } else if (ui.screen == Screen::Keypad) {
            const auto key = h2SignInKey(event);
            const bool changed = keypad.apply(key);
            Serial.printf("OS_PROTOTYPE tap x=%u y=%u accepted=%u dots=%u submitted=%u\n",
                          unsigned(event.point.x), unsigned(event.point.y), unsigned(changed),
                          keypad.count(), unsigned(keypad.submitted()));
            if (changed) {
                display.selectTap(event.point.x, event.point.y);
                display.renderScreen(true);
            }
        } else if(ui.screen==Screen::Game || ui.screen==Screen::OnlineGame) {
            Status status=Status::BadArg;
            const int x=event.point.x,y=event.point.y;
#ifdef AMUSLATE_MATCHMAKING_PREVIEW
            if (ui.screen == Screen::OnlineGame) {
                tapMatchmakingBoard(x, y);
                return;
            }
#endif
#if defined(AMUSLATE_DISPOSABLE_FIXTURE) || defined(AMUSLATE_HOSTED_PILOT)
            if (ui.screen == Screen::OnlineGame) {
                if (const auto cell = ticTacToeCellAt(x, y)) {
                    status = queueOnlineFixtureMove(*cell);
                    Serial.printf("OS_PROTOTYPE ONLINE_TAP status=%u revision=%ld\n",
                                  unsigned(status),(long)ui.onlineRevision);
                    if (status != Status::BadArg) {
                        ui.gameMessage = status == Status::Ok ? "Move queued" :
                            status == Status::BadVersion ? "Waiting for previous move" : "Move unavailable";
                        display.selectTap(x,y);
                        display.renderScreen(true);
                    }
                }
                return;
            }
#endif
            if(ui.playerSignedIn) { ui.gameMessage = "Sign out to play the guest match"; display.renderScreen(true); return; }
            const auto cell = ticTacToeCellAt(x, y);
            const bool newGame = x >= 430 && x < 750 && y >= 340 && y < 410;
            const auto touchReadAt = capturedAt;
            uint32_t drawnAt = touchReadAt;
            if (newGame) {
                status = game.newGame();
            } else if (cell) {
                status = game.move(*cell, [&](const LocalGame::Board& next) {
                    ui.gameMessage = "";
                    display.renderLocalMove(*cell, next);
                    drawnAt = millis();
                });
            }
            if (status != Status::BadArg) {
                const auto savedAt = millis();
                Serial.printf("OS_PROTOTYPE GAME_SAVE status=%u revision=%ld board=%.9s\n",
                              unsigned(status), (long)game.version(), game.board().data());
                if (cell && status == Status::Ok) {
                    Serial.printf("OS_PROTOTYPE GAME_TIMING input_to_save=%lu input_to_draw=%lu\n",
                                  static_cast<unsigned long>(savedAt - touchReadAt),
                                  static_cast<unsigned long>(drawnAt - touchReadAt));
                } else {
                    ui.gameMessage = status == Status::Ok ? "" : "Save failed";
                    if (cell) {
                        display.renderLocalMove(*cell, game.board());
                    } else {
                        display.renderScreen(!newGame || display.canOpenLocalBoardWithPartial());
                    }
                }
            }
        }
    }
#if defined(AMUSLATE_DISPOSABLE_FIXTURE) || defined(AMUSLATE_HOSTED_PILOT)
    if (!ui.matchmakingAvailable && ui.screen == Screen::OnlineGame && ui.playerSignedIn && ui.onlineAck < ui.onlineRevision &&
        WiFi.status() == WL_CONNECTED) {
        const auto status = console.pollMoveSync(fixtureMatch, millis());
        if (status && *status == Status::Ok && loadOnlineFixture() == Status::Ok) {
            ui.gameMessage = ui.hostedPilot ? "Move confirmed. Test complete" : "Move confirmed";
            Serial.printf("OS_PROTOTYPE ONLINE_ACK revision=%ld\n",(long)ui.onlineAck);
            display.clearTap();
            display.renderScreen(true);
        }
    }
#endif
#ifdef AMUSLATE_MATCHMAKING_PREVIEW
    if ((ui.screen == Screen::Matchmaking || ui.screen == Screen::OnlineGame) &&
        static_cast<int32_t>(millis() - nextMatchmakingPoll) >= 0) {
        const auto now = millis();
        const bool quickReplyWindow = ui.screen == Screen::OnlineGame &&
            matchmakingReplyWindowStarted && now - matchmakingReplyWindowStarted < 8000;
        nextMatchmakingPoll = now + (quickReplyWindow ? 1200 : 5000);
        if (WiFi.status() == WL_CONNECTED && !matchmakingAssignment.empty()) {
            // The opponent cannot advance the board during our turn. Keep touch
            // polling responsive until we have a local move to send.
            if (matchmakingSyncPending || ui.onlineRevision > matchmakingBoard.version ||
                (!matchmakingBoard.completed && matchmakingBoard.activeSeat != matchmakingBoard.seat)) {
                pollMatchmakingBoard();
            }
        } else if (ui.screen == Screen::Matchmaking) {
            const auto status = WiFi.status() == WL_CONNECTED ?
                console.requestTicTacToeAssignment(false, requestNewMatch, matchmakingAssignment) :
                Status::IoFail;
            if (status == Status::Ok) requestNewMatch = false;
            if (!matchmakingAssignment.empty()) {
                pollMatchmakingBoard();
            } else {
                const String message = status == Status::AuthRequired ? "Sign in again to continue" :
                    status != Status::Ok ? "Matchmaking unavailable. Retrying..." : "Waiting for another player...";
                if (ui.matchmakingMessage != message) {
                    ui.matchmakingMessage = message;
                    display.renderScreen(true);
                }
            }
        }
    }
#endif
    serviceInteractiveRefresh(activeKeypad(), millis());
#ifdef AMUSLATE_BROWSER_PAIRING
    pollBrowserPairing();
#ifdef AMUSLATE_PAIRING_HARDWARE_TEST
    if (pairingReconnectAt && static_cast<int32_t>(millis() - pairingReconnectAt) >= 0) {
        pairingReconnectAt = 0;
        WiFi.reconnect();
        Serial.println("OS_PROTOTYPE PAIR_WIFI_RECONNECT");
    }
#endif
#endif
    if (ui.update()) display.renderScreen(true);
    delay(5);
}
