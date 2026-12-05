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

void WiFiManager::startConnect() {
    const AppSettings& cfg = settings_.get();
    if (cfg.wifiSsid[0] == '\0') {
        state_ = WiFiState::NO_SSID;
        return;
    }
    WiFi.mode(WIFI_STA);
    WiFi.begin(cfg.wifiSsid, cfg.wifiPass);
    state_ = WiFiState::CONNECTING;
    connectStartMs_ = millis();
    ntpTriggered_ = false;
    Serial.printf("[WIFI] Connecting to '%s'...\n", cfg.wifiSsid);
}

void WiFiManager::update() {
    if (state_ == WiFiState::OFF || state_ == WiFiState::NO_SSID) return;

    wl_status_t wl = WiFi.status();
    uint32_t now = millis();

    if (wl == WL_CONNECTED) {
        if (state_ != WiFiState::CONNECTED) {
            state_ = WiFiState::CONNECTED;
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
            lastRetryMs_ = now;
        }
        return;
    }

    if (state_ == WiFiState::FAILED) {
        if ((now - lastRetryMs_) >= RETRY_INTERVAL_MS) {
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

int32_t WiFiManager::rssi() const {
    return (state_ == WiFiState::CONNECTED) ? WiFi.RSSI() : 0;
}

const char* WiFiManager::stateShort() const {
    switch (state_) {
        case WiFiState::OFF:        return "OFF";
        case WiFiState::NO_SSID:    return "NOSSID";
        case WiFiState::CONNECTING: return "...";
        case WiFiState::CONNECTED:  return "OK";
        case WiFiState::FAILED:     return "ERR";
        default:                    return "OFF";
    }
}
