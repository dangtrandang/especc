#pragma once

#include <Arduino.h>
#include "core/SettingsManager.h"
#include "core/ClockManager.h"

enum class WiFiState : uint8_t {
    OFF = 0,
    NO_SSID,
    CONNECTING,
    CONNECTED,
    FAILED,
    NAPPING
};

struct WiFiScanItem {
    char    ssid[33];
    int32_t rssi;
    int32_t channel;
    bool    secured;
    bool    connected;
};

class WiFiManager {
public:
    static constexpr int MAX_SCAN_RESULTS = 20;

    WiFiManager(SettingsManager& settings, ClockManager& clock);

    void begin();
    void applyEnabled(bool enabled);
    void reconnect();
    void update();
    void setPowerSave(bool batteryMode, bool screenAsleep);
    void updateNapPolicy(bool batteryMode, bool screenAsleep, bool networkBusy);
    void wakeFromNap();
    void resetRetryBackoff();

    WiFiState state() const { return state_; }
    bool isConnected() const { return state_ == WiFiState::CONNECTED; }
    bool isNapping() const { return state_ == WiFiState::NAPPING; }
    bool isWakingFromNap() const;
    bool isNtpSynced() const { return ntpSaved_; }
    String ipString() const;
    String connectedSsid() const;
    int32_t rssi() const;
    int32_t channel() const;
    const char* stateShort() const;
    const char* powerSaveLabel() const;
    int scanNetworks(WiFiScanItem* out, int maxItems);

private:
    void startConnect();

    SettingsManager& settings_;
    ClockManager&    clock_;

    WiFiState state_ = WiFiState::OFF;
    uint32_t  connectStartMs_     = 0;
    uint32_t  lastRetryMs_        = 0;
    uint32_t  napEligibleSinceMs_ = 0;
    uint32_t  wakeFromNapMs_      = 0;
    bool      ntpTriggered_       = false;
    bool      ntpSaved_           = false;
    bool      batteryMode_        = false;
    bool      deepModemSleep_     = false;
    bool      wakingFromNap_      = false;
    uint8_t   retryCount_         = 0;

    static constexpr uint32_t CONNECT_TIMEOUT_MS = 15000;
    static constexpr uint32_t RETRY_INTERVAL_MS  = 15000;
    static constexpr uint32_t NAP_WAKE_GRACE_MS  = 8000;
};
