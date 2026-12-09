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
    if (apSetupActive_) {
        apSetupActive_ = false;
        apSetupUntilMs_ = 0;
        WiFi.softAPdisconnect(true);
        WiFi.setAutoReconnect(true);
        Serial.println("[WIFI] Setup AP stopped (switching mode).");
    }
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
    if (state_ != WiFiState::OFF && state_ != WiFiState::NO_SSID &&
        state_ != WiFiState::NAPPING && state_ != WiFiState::AP_SETUP) {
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
    if (apSetupActive_) {
        napEligibleSinceMs_ = 0;
        return;
    }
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

void WiFiManager::startSetupAp(uint32_t durationMs) {
    napEligibleSinceMs_ = 0;
    wakingFromNap_ = false;
    if (durationMs < 15000UL) durationMs = SETUP_AP_TIMEOUT_MS;

    // Explicitly pause STA auto-reconnect & disconnect from current router (wifioff=false so
    // we do NOT destroy the STA esp_netif while mDNS/ArduinoOTA is active, avoiding Core 0 panic).
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    delay(50);
    WiFi.mode(WIFI_AP_STA);
    WiFi.setSleep(WIFI_PS_NONE);

    // Pre-scan 2.4GHz networks BEFORE starting SoftAP so /api/wifi/scan returns instantly
    // without leaving the SoftAP channel and resetting the client's TCP socket.
    apScanCacheCount_ = 0;
    int preFound = WiFi.scanNetworks(false, false, false, 80);
    apScanCacheCount_ = collectScanResults(preFound, apScanCache_, MAX_SCAN_RESULTS);
    Serial.printf("[WIFI] Pre-scan for Setup AP found %d networks.\n", apScanCacheCount_);

    bool ok = WiFi.softAP(SETUP_AP_SSID, nullptr, 6);
    if (!ok) {
        Serial.println("[WIFI] Failed to start Setup AP!");
        apSetupActive_ = false;
        apSetupUntilMs_ = 0;
        WiFi.setAutoReconnect(true);
        applyEnabled(settings_.get().wifiEnabled);
        return;
    }

    apSetupActive_ = true;
    apSetupUntilMs_ = millis() + durationMs;
    state_ = WiFiState::AP_SETUP;
    Serial.printf("[WIFI] Setup AP started: SSID='%s' IP=%s (timeout %lus)\n",
                  SETUP_AP_SSID, WiFi.softAPIP().toString().c_str(),
                  static_cast<unsigned long>(durationMs / 1000UL));
}

void WiFiManager::stopSetupAp(bool reconnectSta) {
    if (!apSetupActive_) return;
    apSetupActive_ = false;
    apSetupUntilMs_ = 0;
    WiFi.softAPdisconnect(true);
    WiFi.setAutoReconnect(true);
    Serial.println("[WIFI] Setup AP stopped.");
    if (reconnectSta) {
        applyEnabled(settings_.get().wifiEnabled);
    } else {
        WiFi.disconnect(true, false);
        WiFi.mode(WIFI_OFF);
        state_ = WiFiState::OFF;
    }
}

uint32_t WiFiManager::apSetupRemainingSec() const {
    if (!apSetupActive_) return 0;
    int32_t diff = static_cast<int32_t>(apSetupUntilMs_ - millis());
    if (diff <= 0) return 0;
    return static_cast<uint32_t>((diff + 999) / 1000);
}

String WiFiManager::apIpString() const {
    return apSetupActive_ ? WiFi.softAPIP().toString() : String("--");
}

uint8_t WiFiManager::apClientCount() const {
    return apSetupActive_ ? static_cast<uint8_t>(WiFi.softAPgetStationNum()) : 0;
}

void WiFiManager::startConnect() {
    if (!settings_.hasAnyWifi()) {
        state_ = WiFiState::NO_SSID;
        return;
    }
    activeCredIndex_ = 0;
    triedInCycle_ = 1;
    startConnectSlot(0);
}

void WiFiManager::startConnectSlot(uint8_t slotIndex) {
    const AppSettings& cfg = settings_.get();
    const char* ssid = cfg.wifiSsid;
    const char* pass = cfg.wifiPass;
    uint8_t total = cfg.savedWifiCount;
    if (total > 0 && slotIndex < total && cfg.savedWifis[slotIndex].ssid[0] != '\0') {
        ssid = cfg.savedWifis[slotIndex].ssid;
        pass = cfg.savedWifis[slotIndex].pass;
    }
    if (!ssid || ssid[0] == '\0') {
        state_ = WiFiState::NO_SSID;
        return;
    }
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(deepModemSleep_ ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
    WiFi.begin(ssid, pass);
    state_ = WiFiState::CONNECTING;
    connectStartMs_ = millis();
    ntpTriggered_ = false;
    Serial.printf("[WIFI] Connecting to '%s' (slot %u/%u)...\n",
                  ssid, static_cast<unsigned>(slotIndex + 1),
                  static_cast<unsigned>(total > 0 ? total : 1));
}

void WiFiManager::update() {
    if (apSetupActive_) {
        if (static_cast<int32_t>(millis() - apSetupUntilMs_) >= 0) {
            Serial.println("[WIFI] Setup AP timed out -> restoring Wi-Fi.");
            stopSetupAp(true);
        }
        return;
    }
    if (state_ == WiFiState::OFF || state_ == WiFiState::NO_SSID || state_ == WiFiState::NAPPING) return;

    wl_status_t wl = WiFi.status();
    uint32_t now = millis();

    if (wl == WL_CONNECTED) {
        if (state_ != WiFiState::CONNECTED) {
            state_ = WiFiState::CONNECTED;
            wakingFromNap_ = false;
            retryCount_ = 0;
            triedInCycle_ = 0;
            String actualSsid = WiFi.SSID();
            if (actualSsid.length() > 0 && strcmp(actualSsid.c_str(), settings_.get().wifiSsid) != 0) {
                if (settings_.selectSavedWifi(actualSsid.c_str())) {
                    settings_.save();
                    Serial.printf("[WIFI] Promoted '%s' as primary saved Wi-Fi.\n", actualSsid.c_str());
                }
            }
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
            uint8_t total = settings_.get().savedWifiCount;
            if (total > 1 && triedInCycle_ < total) {
                activeCredIndex_ = static_cast<uint8_t>((activeCredIndex_ + 1) % total);
                triedInCycle_++;
                Serial.printf("[WIFI] Connect timeout -> trying next saved network (%u/%u)...\n",
                              static_cast<unsigned>(triedInCycle_), static_cast<unsigned>(total));
                startConnectSlot(activeCredIndex_);
                return;
            }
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
    if (apSetupActive_) {
        return WiFi.softAPIP().toString();
    }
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
        case WiFiState::AP_SETUP:   return "AP";
        default:                    return "OFF";
    }
}

const char* WiFiManager::powerSaveLabel() const {
    if (state_ == WiFiState::AP_SETUP) return "AP_SETUP";
    if (state_ == WiFiState::NAPPING) return "NAP (OFF)";
    if (state_ == WiFiState::OFF || state_ == WiFiState::NO_SSID) return "OFF";
    return deepModemSleep_ ? "MAX_MODEM" : "MIN_MODEM";
}

int WiFiManager::collectScanResults(int n, WiFiScanItem* out, int maxItems) {
    if (!out || maxItems <= 0) {
        WiFi.scanDelete();
        return 0;
    }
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

int WiFiManager::scanNetworks(WiFiScanItem* out, int maxItems) {
    if (!out || maxItems <= 0) return 0;

    // In Setup AP mode, serve the pre-scanned cache immediately so the radio never leaves
    // the SoftAP channel and resets the client's HTTP connection.
    if (apSetupActive_ && apScanCacheCount_ > 0) {
        int nCopy = (apScanCacheCount_ < maxItems) ? apScanCacheCount_ : maxItems;
        memcpy(out, apScanCache_, sizeof(WiFiScanItem) * static_cast<size_t>(nCopy));
        return nCopy;
    }

    // ESP32-S3 radio scans 2.4GHz band (802.11 b/g/n)
    int n = WiFi.scanNetworks(false, false, false, apSetupActive_ ? 50 : 120);
    return collectScanResults(n, out, maxItems);
}
