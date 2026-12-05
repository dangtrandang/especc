#pragma once

#include <Arduino.h>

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
    bool begin();
    void update();
    PowerStatus readStatus() const;
    void formatShort(char* buf, size_t len) const;

    // Non-destructive read-only scan of I2C fuel gauges (0x36) & free ADC1 pins
    void scanBatteryHardware();

    // Manually bind a verified VBAT ADC1 pin
    void setBatteryAdcPin(int gpioPin, float dividerRatio = 2.0f);

private:
    bool   probeI2cFuelGauge();
    bool   readMax17048(float& outV, int8_t& outPct) const;
    static int8_t voltageToPercent(float v);

    bool     hasMax17048_   = false;
    int      batAdcPin_     = -1;
    float    dividerRatio_  = 2.0f;

    // USB-Serial/JTAG SOF frame counter tracking (detects live USB-C host power)
    uint32_t lastSofCheckMs_ = 0;
    uint32_t lastSofNum_     = 0;
    bool     usbConnected_   = false;
};
