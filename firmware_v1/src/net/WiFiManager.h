#pragma once

#include <Arduino.h>
#include "core/SettingsManager.h"
#include "core/ClockManager.h"

enum class WiFiState : uint8_t {
    OFF = 0,
    NO_SSID,
    CONNECTING,
    CONNECTED,
    FAILED
};

class WiFiManager {
public:
    WiFiManager(SettingsManager& settings, ClockManager& clock);

    void begin();
    void applyEnabled(bool enabled);
    void reconnect();
    void update();

    WiFiState state() const { return state_; }
    bool isConnected() const { return state_ == WiFiState::CONNECTED; }
    bool isNtpSynced() const { return ntpSaved_; }
    String ipString() const;
    int32_t rssi() const;
    const char* stateShort() const;

private:
    void startConnect();

    SettingsManager& settings_;
    ClockManager&    clock_;

    WiFiState state_ = WiFiState::OFF;
    uint32_t  connectStartMs_ = 0;
    uint32_t  lastRetryMs_    = 0;
    bool      ntpTriggered_   = false;
    bool      ntpSaved_       = false;

    static constexpr uint32_t CONNECT_TIMEOUT_MS = 15000;
    static constexpr uint32_t RETRY_INTERVAL_MS  = 15000;
};
