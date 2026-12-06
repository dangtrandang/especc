#include "WiFiManager.h"
#include <WiFi.h>

WiFiManager::WiFiManager(SettingsManager& settings, ClockManager& clock)
    : settings_(settings), clock_(clock) {}

void WiFiManager::begin() {
    WiFi.persistent(false);
    WiFi.setAutoReconnect(true);
    applyEnabled(settings_.get().wifiEnabled);
}

void WiFiManager::applyEnabled(bool enabled) {
    napEligibleSinceMs_ = 0;
    wakingFromNap_ = false;
    if (!enabled) {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
        state_ = WiFiState::OFF;
        ntpTriggered_ = false;
        Serial.println("[WIFI] Disabled (OFF)");
        return;
    }

    if (settings_.get().wifiSsid[0] == '\0') {
        WiFi.mode(WIFI_OFF);
        state_ = WiFiState::NO_SSID;
        Serial.println("[WIFI] Enabled but no SSID configured. Use Serial: wifi set <ssid> <pass>");
        return;
    }

    startConnect();
}

void WiFiManager::reconnect() {
    if (settings_.get().wifiEnabled) {
        applyEnabled(true);
    }
}

void WiFiManager::setPowerSave(bool batteryMode, bool screenAsleep) {
    batteryMode_ = batteryMode;
    bool wantMaxModem = (batteryMode && screenAsleep);
    if (wantMaxModem == deepModemSleep_) return;
    deepModemSleep_ = wantMaxModem;
    if (state_ != WiFiState::OFF && state_ != WiFiState::NO_SSID && state_ != WiFiState::NAPPING) {
        WiFi.setSleep(deepModemSleep_ ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
        Serial.printf("[WIFI] Power save -> %s\n", deepModemSleep_ ? "MAX_MODEM" : "MIN_MODEM");
    }
}

bool WiFiManager::isWakingFromNap() const {
    if (!wakingFromNap_ || state_ != WiFiState::CONNECTING) return false;
    return (millis() - wakeFromNapMs_) < NAP_WAKE_GRACE_MS;
}

void WiFiManager::wakeFromNap() {
    napEligibleSinceMs_ = 0;
    if (state_ != WiFiState::NAPPING) return;

    const AppSettings& cfg = settings_.get();
    if (!cfg.wifiEnabled || cfg.wifiSsid[0] == '\0') {
        state_ = cfg.wifiEnabled ? WiFiState::NO_SSID : WiFiState::OFF;
        wakingFromNap_ = false;
        return;
    }

    wakingFromNap_ = true;
    wakeFromNapMs_ = millis();
    retryCount_ = 0;
    Serial.println("[WIFI] Waking from Wi-Fi Nap -> reconnecting...");
    startConnect();
}

void WiFiManager::updateNapPolicy(bool batteryMode, bool screenAsleep, bool networkBusy) {
    const AppSettings& cfg = settings_.get();
    bool napAllowed = batteryMode && screenAsleep && !networkBusy &&
                      cfg.wifiEnabled && (cfg.wifiNapTimeoutSec > 0);

    if (!napAllowed) {
        napEligibleSinceMs_ = 0;
        if (state_ == WiFiState::NAPPING) {
            wakeFromNap();
        }
        return;
    }

    if (state_ == WiFiState::NAPPING || state_ == WiFiState::OFF ||
        state_ == WiFiState::NO_SSID || state_ == WiFiState::CONNECTING) {
        return;
    }

    uint32_t now = millis();
    if (napEligibleSinceMs_ == 0) {
        napEligibleSinceMs_ = now;
        return;
    }

    uint32_t timeoutMs = static_cast<uint32_t>(cfg.wifiNapTimeoutSec) * 1000UL;
    if ((now - napEligibleSinceMs_) >= timeoutMs) {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
        state_ = WiFiState::NAPPING;
        wakingFromNap_ = false;
        ntpTriggered_ = false;
        Serial.printf("[WIFI] Entering Wi-Fi Nap (OFF after %us screen-off on battery)\n",
                      static_cast<unsigned>(cfg.wifiNapTimeoutSec));
    }
}

void WiFiManager::resetRetryBackoff() {
    retryCount_ = 0;
}

void WiFiManager::startConnect() {
    const AppSettings& cfg = settings_.get();
    if (cfg.wifiSsid[0] == '\0') {
        state_ = WiFiState::NO_SSID;
        return;
    }
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(deepModemSleep_ ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
    WiFi.begin(cfg.wifiSsid, cfg.wifiPass);
    state_ = WiFiState::CONNECTING;
    connectStartMs_ = millis();
    ntpTriggered_ = false;
    Serial.printf("[WIFI] Connecting to '%s'...\n", cfg.wifiSsid);
}

void WiFiManager::update() {
    if (state_ == WiFiState::OFF || state_ == WiFiState::NO_SSID || state_ == WiFiState::NAPPING) return;

    wl_status_t wl = WiFi.status();
    uint32_t now = millis();

    if (wl == WL_CONNECTED) {
        if (state_ != WiFiState::CONNECTED) {
            state_ = WiFiState::CONNECTED;
            wakingFromNap_ = false;
            retryCount_ = 0;
            Serial.printf("[WIFI] Connected! IP=%s RSSI=%ld dBm\n",
                          WiFi.localIP().toString().c_str(), static_cast<long>(WiFi.RSSI()));
        }
        if (!ntpTriggered_) {
            ntpTriggered_ = true;
            ntpSaved_ = false;
            clock_.startNtpSync(7 * 3600);
            Serial.println("[NTP] Sync requested (GMT+7)...");
        } else if (!ntpSaved_ && clock_.checkNtpSynced()) {
            ntpSaved_ = true;
            DateTime dt = clock_.now();
            AppSettings& cfg = settings_.get();
            cfg.savedYear   = dt.year;
            cfg.savedMonth  = dt.month;
            cfg.savedDay    = dt.day;
            cfg.savedHour   = dt.hour;
            cfg.savedMinute = dt.minute;
            settings_.save();
            Serial.printf("[NTP] Synced! Time=%04u-%02u-%02u %02u:%02u:%02u (saved to NVS)\n",
                          dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
        }
        return;
    }

    // Not connected
    if (state_ == WiFiState::CONNECTED) {
        Serial.println("[WIFI] Connection lost. Will retry...");
        state_ = WiFiState::FAILED;
        lastRetryMs_ = now;
        return;
    }

    if (state_ == WiFiState::CONNECTING) {
        if ((now - connectStartMs_) >= CONNECT_TIMEOUT_MS) {
            Serial.println("[WIFI] Connect timeout.");
            state_ = WiFiState::FAILED;
            wakingFromNap_ = false;
            lastRetryMs_ = now;
        }
        return;
    }

    if (state_ == WiFiState::FAILED) {
        uint32_t backoffMs = RETRY_INTERVAL_MS;
        if (batteryMode_) {
            if (retryCount_ == 1) backoffMs = 60000;
            else if (retryCount_ >= 2) backoffMs = 300000;
        }
        if ((now - lastRetryMs_) >= backoffMs) {
            if (retryCount_ < 10) retryCount_++;
            startConnect();
        }
    }
}

String WiFiManager::ipString() const {
    if (state_ == WiFiState::CONNECTED) {
        return WiFi.localIP().toString();
    }
    return String("--");
}

String WiFiManager::connectedSsid() const {
    if (state_ == WiFiState::CONNECTED) {
        return WiFi.SSID();
    }
    return String("");
}

int32_t WiFiManager::rssi() const {
    return (state_ == WiFiState::CONNECTED) ? WiFi.RSSI() : 0;
}

int32_t WiFiManager::channel() const {
    return (state_ == WiFiState::CONNECTED) ? WiFi.channel() : 0;
}

const char* WiFiManager::stateShort() const {
    switch (state_) {
        case WiFiState::OFF:        return "OFF";
        case WiFiState::NO_SSID:    return "NOSSID";
        case WiFiState::CONNECTING: return "...";
        case WiFiState::CONNECTED:  return "OK";
        case WiFiState::FAILED:     return "ERR";
        case WiFiState::NAPPING:    return "NAP";
        default:                    return "OFF";
    }
}

const char* WiFiManager::powerSaveLabel() const {
    if (state_ == WiFiState::NAPPING) return "NAP (OFF)";
    if (state_ == WiFiState::OFF || state_ == WiFiState::NO_SSID) return "OFF";
    return deepModemSleep_ ? "MAX_MODEM" : "MIN_MODEM";
}

int WiFiManager::scanNetworks(WiFiScanItem* out, int maxItems) {
    if (!out || maxItems <= 0) return 0;

    // ESP32-S3 radio scans 2.4GHz band (802.11 b/g/n)
    int n = WiFi.scanNetworks(false, false, false, 120);
    if (n <= 0) {
        WiFi.scanDelete();
        return 0;
    }

    String activeSsid = connectedSsid();
    int count = 0;

    for (int i = 0; i < n; ++i) {
        String s = WiFi.SSID(i);
        if (s.length() == 0) continue;

        int32_t r = WiFi.RSSI(i);
        int32_t ch = WiFi.channel(i);
        bool sec = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);

        // Deduplicate by SSID, keeping strongest RSSI
        int existing = -1;
        for (int j = 0; j < count; ++j) {
            if (strcmp(out[j].ssid, s.c_str()) == 0) {
                existing = j;
                break;
            }
        }

        if (existing >= 0) {
            if (r > out[existing].rssi) {
                out[existing].rssi = r;
                out[existing].channel = ch;
                out[existing].secured = sec;
            }
        } else if (count < maxItems) {
            memset(&out[count], 0, sizeof(WiFiScanItem));
            strncpy(out[count].ssid, s.c_str(), sizeof(out[count].ssid) - 1);
            out[count].rssi = r;
            out[count].channel = ch;
            out[count].secured = sec;
            out[count].connected = (isConnected() && activeSsid.length() > 0 && activeSsid == s);
            count++;
        }
    }

    WiFi.scanDelete();

    // Sort descending by RSSI (strongest first), keeping connected network on top
    for (int i = 0; i < count - 1; ++i) {
        for (int j = i + 1; j < count; ++j) {
            bool swapNeeded = false;
            if (out[j].connected && !out[i].connected) {
                swapNeeded = true;
            } else if (out[i].connected == out[j].connected && out[j].rssi > out[i].rssi) {
                swapNeeded = true;
            }
            if (swapNeeded) {
                WiFiScanItem tmp = out[i];
                out[i] = out[j];
                out[j] = tmp;
            }
        }
    }

    return count;
}
