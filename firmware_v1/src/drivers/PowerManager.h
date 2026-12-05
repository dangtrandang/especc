#pragma once

#include <Arduino.h>

struct PowerStatus {
    bool batteryInstalled;
    int8_t batteryPercent; // -1 when unknown/not installed (never simulated)
    const char* sourceLabel;
};

class PowerManager {
public:
    bool begin();
    PowerStatus readStatus() const;
    void formatShort(char* buf, size_t len) const;
};
