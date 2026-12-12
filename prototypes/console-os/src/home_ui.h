#pragma once

#include <Arduino.h>
#include <algorithm>
#include <WiFi.h>
#include <esp_wifi.h>
#include <Preferences.h>

enum class Screen { Home, Keypad, Storage, Networks, Password, Grayscale, Library, Game, Settings, SignIn, OnlineGame, Pin, Matchmaking };

class HomeUi {
public:
    Screen screen = Screen::Home;
    uint32_t boots = 0;
    bool storageOk = false;
    bool playerSignedIn = false;
    bool protectedPinAvailable = false;
    const char* pinMessage = "Choose a four-digit PIN";
    bool onlineTestAvailable = false;
    bool hostedPilot = false;
    bool matchmakingAvailable = false;
    String matchmakingMessage;
    int32_t onlineBaseRevision = 0;
    char onlineBoard[10] = "---------";
    int32_t onlineRevision = 0;
    int32_t onlineAck = 0;
    const char* signInMessage = "";
    bool sdReady = false;
    uint64_t sdBytes = 0;
    String gameMessage;
    bool scanning = false;
    bool connecting = false;
    bool uppercase = false;
    bool symbols = false;
    bool reveal = false;
    bool remember = true;
    bool hasSavedNetwork = false;
    bool restoring = false;
    int count = 0;
    int first = 0;
    String ssid;
    String password;
    bool openNetwork = false;
    uint8_t bssid[6]{};
    int channel = 0;
    bool retryScan = false;
    bool scanRetried = false;
    const char* message = "";
    unsigned long connectStart = 0;
    unsigned long lastStatus = 0;

    bool lastConnected = false;
    struct SavedNetwork { char ssid[33]; char pass[64]; uint8_t open; };

    void clearPassword() {
        for(unsigned i=0;i<password.length();++i)password.setCharAt(i,'\0');
        password="";
    }

    void restoreNetwork() {
        Preferences prefs;
        if(!prefs.begin("amuslate-wifi",true))return;
        SavedNetwork record{};
        const size_t bytes=prefs.getBytesLength("network")==sizeof(record)?prefs.getBytes("network",&record,sizeof(record)):0;
        prefs.end();
        if(bytes!=sizeof(record)||record.ssid[32]||record.pass[63]||record.open>1)return;
        ssid=record.ssid;
        password=record.pass;
        const bool open=record.open;
        memset(&record,0,sizeof(record));
        if(ssid.length()==0 || ssid.length()>32 || (!open && (password.length()<8 || password.length()>63))) {
            clearPassword();
            return;
        }
        hasSavedNetwork=true;
        openNetwork=open;
        restoring=true;
        connecting=true;
        connectStart=millis();
        WiFi.begin(ssid.c_str(),open?nullptr:password.c_str());
        clearPassword();
        message="Reconnecting...";
        Serial.println("OS_PROTOTYPE WIFI_RESTORE_STARTED");
    }

    void saveNetwork() {
        Preferences prefs;
        if(prefs.begin("amuslate-wifi",false)){
            SavedNetwork record{};
            ssid.toCharArray(record.ssid,sizeof(record.ssid));
            password.toCharArray(record.pass,sizeof(record.pass));
            record.open=openNetwork;
            const bool saved=prefs.putBytes("network",&record,sizeof(record))==sizeof(record);
            memset(&record,0,sizeof(record));
            prefs.end();
            if(saved){hasSavedNetwork=true;Serial.println("OS_PROTOTYPE WIFI_SAVED");}
            else Serial.println("OS_PROTOTYPE WIFI_SAVE_FAILED");
        }
    }

    void forgetNetwork(bool disconnect=true) {
        Preferences prefs;
        if(prefs.begin("amuslate-wifi",false)){
            prefs.remove("network");prefs.end();
        }
        hasSavedNetwork=false;
        WiFi.setAutoReconnect(false); if(disconnect)WiFi.disconnect(false,false);
        clearPassword();
        Serial.println("OS_PROTOTYPE WIFI_FORGOTTEN");
    }

    int bars() const {
        if (WiFi.status() != WL_CONNECTED) return 0;
        const int rssi = WiFi.RSSI();
        return rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : 1;
    }

    void startScan() {
        if (connecting || scanning) return;
        scanRetried = false;
        beginScan();
    }

    void beginScan() {
        if (retryScan && WiFi.status() != WL_CONNECTED) {
            esp_wifi_scan_stop();
            WiFi.mode(WIFI_OFF);
            delay(150);
            WiFi.mode(WIFI_STA);
            WiFi.setAutoReconnect(false);
            delay(250);
        }
        retryScan = false;
        WiFi.scanDelete();
        count = 0;
        first = 0;
        const int result = WiFi.scanNetworks(true, false, false, 600);
        scanning = result == WIFI_SCAN_RUNNING;
        if (!scanning) {
            Serial.printf("OS_PROTOTYPE WIFI_SCAN_START error=%d\n", result);
            retryScan = true;
            message = "Scan unavailable. Try again.";
        }
    }

    bool update() {
        if (scanning) {
            const int found = WiFi.scanComplete();
            if (found != WIFI_SCAN_RUNNING) {
                scanning = false;
                count = min(255, max(0, found));
                Serial.printf("OS_PROTOTYPE WIFI_SCAN result=%d count=%d\n", found, count);
                if (found < 0 && !scanRetried && screen == Screen::Networks) {
                    retryScan = true;
                    scanRetried = true;
                    message = "Retrying network scan...";
                    beginScan();
                    return true;
                }
                if (found < 0) retryScan = true;
                message = found < 0 ? "Scan failed. Try again." : found == 0 ? "No networks found" : "Select your network";
                return screen == Screen::Networks;
            }
        }
        if (connecting) {
            if (WiFi.status() == WL_CONNECTED || millis() - connectStart > 20000) {
                connecting = false;
                if (WiFi.status() == WL_CONNECTED) {
                    message = "Connected";
                    Serial.printf("OS_PROTOTYPE WIFI_CONNECTED rssi=%d\n", WiFi.RSSI());
                    if (!restoring && remember) saveNetwork();
                    else if (!restoring && !remember && hasSavedNetwork) forgetNetwork(false); WiFi.setAutoReconnect(hasSavedNetwork);
                }
                else {
                    WiFi.disconnect(false, false);
                    retryScan = true;
                    message = "Connection failed. Scan again to retry.";
                    Serial.println("OS_PROTOTYPE WIFI_CONNECT_FAILED");
                }
                restoring=false;
                clearPassword();
                return screen == Screen::Networks;
            }
        }
        // Redraw for a link change only. The next user-driven redraw samples signal bars.
        if (millis() - lastStatus < 1000) return false;
        lastStatus = millis();
        const bool online = WiFi.status() == WL_CONNECTED;
        const bool changed = online != lastConnected;
        lastConnected = online;
        return changed && (screen == Screen::Home || screen == Screen::Networks);
    }

    static char keyAt(int row, int col, bool upper, bool special) {
        constexpr const char* normal[] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm._@"};
        constexpr const char* extra[] = {"!#$%&()*+=", "[]{}<>?/\\|", "~`^:;\"',-_", "1234567890"};
        if (row < 0 || row >= 4 || col < 0 || col >= 10) return 0;
        char ch = (special ? extra : normal)[row][col];
        return upper && ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch;
    }

    bool onTap(int x, int y) {
        if (screen != Screen::Home && x >= 656 && y < 72) {
            if (screen == Screen::Password) {
                clearPassword();
                screen = Screen::Networks;
            } else screen = Screen::Home;
            return true;
        }
        switch (screen) {
            case Screen::Home:
                if (y >= 96 && y < 206) screen = x < 400 ? Screen::Library : Screen::Settings;
                else if (y >= 218 && y < 328) screen = x < 400 ? Screen::Keypad : Screen::Networks;
                else if (y >= 340 && y < 450) screen = x < 400 ? Screen::Storage : Screen::Grayscale;
                else return false;
                if (screen == Screen::Networks) {message = "Scanning..."; startScan();}
                return true;
            case Screen::Library:
                if(x>=32 && x<768 && y>=104 && y<220){screen=Screen::Game;return true;}
                if (matchmakingAvailable && x >= 32 && x < 768 && y >= 240 && y < 356) {
                    screen = playerSignedIn ? Screen::Matchmaking : Screen::SignIn;
                    return true;
                }
                if (onlineTestAvailable && x >= 32 && x < 768 && y >= 240 && y < 356) {
                    screen = playerSignedIn ? Screen::OnlineGame : Screen::SignIn;
                    return true;
                }
                return false;
            case Screen::Settings:
                if(y>=110 && y<190){screen=Screen::Networks;message="Scanning...";startScan();return true;}
                if(y>=210 && y<290){screen=Screen::Storage;return true;}
                if(y>=310 && y<390){
                    if (playerSignedIn && x >= 400) screen = Screen::Pin;
                    else screen = Screen::Grayscale;
                    return true;
                }
                if(y>=400 && y<465){screen=Screen::SignIn;return true;}
                return false;
            case Screen::Networks:
                if (connecting) return false;
                if (y >= 414 && x < 210) {message = "Scanning..."; startScan(); return true;}
                if (y >= 414 && x >= 214 && x < 330 && hasSavedNetwork) {forgetNetwork();message="Network forgotten";return true;}
                if (y >= 414 && x >= 540 && first + 5 < count) { first += 5; return true;}
                if (y >= 414 && x >= 330 && x < 540 && first >= 5) { first -= 5; return true;}
                if (!scanning && y >= 104 && y < 404) {
                    const int index = first + (y - 104) / 60;
                    if (index >= count) return false;
                    ssid = WiFi.SSID(index);
                    openNetwork = WiFi.encryptionType(index) == WIFI_AUTH_OPEN;
                    channel = WiFi.channel(index);
                    const auto* address = WiFi.BSSID(index);
                    if (!address) return false;
                    memcpy(bssid, address, sizeof(bssid));
                    password = "";
                    uppercase = symbols = false;
                    reveal = false;
                    screen = Screen::Password;
                    return true;
                }
                return false;
            case Screen::Password:
                if (x>=510 && x<650 && y>=86 && y<144){remember=!remember;return true;}
                if (x >= 650 && y >= 86 && y < 144) {
                    reveal = !reveal;
                    return true;
                }
                if (y >= 144 && y < 376 && x >= 24 && x < 774) {
                    const auto row = std::min(3, (y - 144 + 2) / 58);
                    const auto col = std::min(9, (x - 24 + 2) / 75);
                    const auto ch = keyAt(row, col, uppercase, symbols);
                    if (ch && password.length() < 63) password += ch;
                    return true;
                }
                if (y >= 400) {
                    if (x < 155) uppercase = !uppercase;
                    else if (x < 300) symbols = !symbols;
                    else if (x < 430) { if (password.length() < 63) password += ' '; }
                    else if (x < 555) {if (password.length()) password.remove(password.length() - 1);}
                    else if (x >= 555 && (openNetwork || password.length() >= 8)) {
                        WiFi.scanDelete();
                        count = first = 0;
                        WiFi.setAutoReconnect(false);
                        reveal=false; WiFi.begin(ssid.c_str(), openNetwork ? nullptr : password.c_str(), channel, bssid);
                        screen = Screen::Networks;
                        connecting = true;
                        connectStart = millis();
                        message = "Connecting...";
                    }
                    return true;
                }
                return false;
            default:
                return false;
        }
    }
};
