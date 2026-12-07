#pragma once

#include <Arduino.h>
#if defined(CONFIG_PM_ENABLE)
#include <esp_pm.h>
#endif

enum class PowerMode : uint8_t {
    USB_MODE = 0,
    BATTERY_MODE
};

enum class SystemPowerState : uint8_t {
    ACTIVE = 0,
    DIM,
    SCREEN_OFF
};

struct PowerStatus {
    bool   hasBatteryMonitor;
    bool   usbConnected;
    bool   charging;
    float  batteryVoltage;  // V, NAN if no monitor
    int8_t batteryPercent;  // 0..100, or -1 if unknown (never simulated)
    const char* sourceLabel;
    const char* chargeState; // "CHARGING", "FULL", "BATTERY", "USB"
    int    adcPin;           // -1 if none / I2C gauge
};

class PowerManager {
public:
    static constexpr uint32_t REMOTE_TEMP_DEFAULT_MS = 300000; // 5 minutes

    bool begin();
    void update();
    void syncSystemState(bool screenAsleep, bool screenDimmed);
    void setLightSleepAllowed(bool allowed);
    bool isLightSleepConfigured() const { return lightSleepConfigured_; }
    bool isLightSleepAllowed() const { return lightSleepConfigured_ && lightSleepAllowed_; }

    PowerStatus readStatus() const;
    void formatShort(char* buf, size_t len) const;

    // Power profile & state getters
    PowerMode        powerMode() const { return powerMode_; }
    SystemPowerState systemState() const { return sysState_; }
    bool             isUsbMode() const { return powerMode_ == PowerMode::USB_MODE; }
    bool             isBatteryMode() const { return powerMode_ == PowerMode::BATTERY_MODE; }
    uint32_t         loopDelayMs() const;
    uint32_t         currentCpuMhz() const;
    const char*      modeLabel() const;
    const char*      stateLabel() const;
    const char*      cpuProfileLabel() const { return "AUTO"; }

    // Real FreeRTOS per-core CPU load (0..100%, or -1 before first 2s sample)
    int8_t           cpuLoadCore0() const { return cpuLoad0_; }
    int8_t           cpuLoadCore1() const { return cpuLoad1_; }
    int8_t           cpuLoadAvg() const;

    // Web Dashboard & OTA gate (always on in USB Mode; manual 5-min window in Battery Mode)
    bool     allowRemoteServices() const;
    void     enableRemoteServicesTemp(uint32_t durationMs = REMOTE_TEMP_DEFAULT_MS);
    void     disableRemoteServicesTemp();
    uint32_t remoteTempRemainingSec() const;

    // Non-destructive read-only scan of I2C fuel gauges (0x36) & free ADC1 pins
    void scanBatteryHardware();

    // Manually bind a verified VBAT ADC1 pin
    void setBatteryAdcPin(int gpioPin, float dividerRatio = 2.0f);

private:
    bool   probeI2cFuelGauge();
    bool   readMax17048(float& outV, int8_t& outPct) const;
    static int8_t voltageToPercent(float v);
    void   applyCpuFrequency(uint32_t targetMhz);
    void   updateCpuLoad();

    bool     hasMax17048_   = false;
    int      batAdcPin_     = -1;
    float    dividerRatio_  = 2.0f;

    // USB-Serial/JTAG SOF frame counter tracking (detects live USB-C host power)
    uint32_t lastSofCheckMs_ = 0;
    uint32_t lastSofNum_     = 0;
    bool     usbConnected_   = false;
    uint8_t  usbDebounceCnt_ = 0;

    PowerMode        powerMode_        = PowerMode::USB_MODE;
    SystemPowerState sysState_         = SystemPowerState::ACTIVE;
    uint32_t         appliedCpuMhz_    = 240;
    bool             remoteTempActive_ = false;
    uint32_t         remoteTempUntil_  = 0;

    // FreeRTOS runtime stats tracking for real CPU load %
    uint32_t         lastCpuSampleMs_  = 0;
    uint32_t         prevTotalRunTime_ = 0;
    uint32_t         prevIdle0Time_    = 0;
    uint32_t         prevIdle1Time_    = 0;
    bool             hasPrevCpuSample_ = false;
    bool             cpuLoadPaused_    = false;
    int8_t           cpuLoad0_         = -1;
    int8_t           cpuLoad1_         = -1;

    // ESP-IDF Automatic Light Sleep lock management (Stage C)
    bool             lightSleepConfigured_ = false;
    bool             lightSleepAllowed_    = false;
#if defined(CONFIG_PM_ENABLE)
    esp_pm_lock_handle_t noLightSleepLock_ = nullptr;
    bool                 noLightSleepHeld_ = false;
#endif
};
