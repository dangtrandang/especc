#pragma once

#include <Arduino.h>

class HapticManager {
public:
    bool begin();
    void update();

    void configure(bool enabled, uint8_t defaultIntensityPercent, uint16_t defaultDurationMs);

    // Non-blocking vibration pulse (intensity 0-100%, duration in ms)
    void pulse(uint8_t intensityPercent, uint16_t durationMs);
    void click();      // Uses configured intensity/duration
    void confirm();    // Stronger/longer confirmation pulse
    void stop();
    void prepareForDeepSleep();

    bool isActive() const { return active_; }

private:
    bool enabled_ = true;
    uint8_t defaultIntensity_ = 80;
    uint16_t defaultDurationMs_ = 45;

    bool active_ = false;
    uint32_t stopAtMs_ = 0;
};
