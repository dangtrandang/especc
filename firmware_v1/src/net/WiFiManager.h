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
    NAPPING,
    AP_SETUP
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
    static constexpr const char* SETUP_AP_SSID = "TS-ESP32-S3-Setup";
    static constexpr uint32_t SETUP_AP_TIMEOUT_MS = 300000UL; // 5 minutes

    WiFiManager(SettingsManager& settings, ClockManager& clock);

    void begin();
    void applyEnabled(bool enabled);
    void reconnect();
    void update();
    void setPowerSave(bool batteryMode, bool screenAsleep);
    void updateNapPolicy(bool batteryMode, bool screenAsleep, bool networkBusy);
    void wakeFromNap();
    void resetRetryBackoff();
    void startSetupAp(uint32_t durationMs = SETUP_AP_TIMEOUT_MS);
    void stopSetupAp(bool reconnectSta = true);

    WiFiState state() const { return state_; }
    bool isConnected() const { return state_ == WiFiState::CONNECTED; }
    bool isNapping() const { return state_ == WiFiState::NAPPING; }
    bool isApSetupActive() const { return apSetupActive_; }
    uint32_t apSetupRemainingSec() const;
    String apIpString() const;
    uint8_t apClientCount() const;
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
    void startConnectSlot(uint8_t slotIndex);
    int  collectScanResults(int rawCount, WiFiScanItem* out, int maxItems);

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
    bool      apSetupActive_      = false;
    uint32_t  apSetupUntilMs_     = 0;
    WiFiScanItem apScanCache_[MAX_SCAN_RESULTS] = {};
    int       apScanCacheCount_   = 0;
    uint8_t   activeCredIndex_    = 0;
    uint8_t   triedInCycle_       = 0;
    uint8_t   retryCount_         = 0;

    static constexpr uint32_t CONNECT_TIMEOUT_MS = 12000;
    static constexpr uint32_t RETRY_INTERVAL_MS  = 15000;
    static constexpr uint32_t NAP_WAKE_GRACE_MS  = 8000;
};
