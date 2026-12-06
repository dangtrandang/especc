#pragma once

#include <Arduino.h>

class HapticManager {
public:
    bool begin();
    void update();

    void configure(bool enabled, uint8_t defaultIntensityPercent, uint16_t defaultDurationMs);

    // Non-blocking vibration pulse with minimum cooldown protection
    void pulse(uint8_t intensityPercent, uint16_t durationMs, uint16_t cooldownMs = 60);
    void click();      // Subtle menu navigation tick
    void positive();   // Cheerful feedback for successful pet actions
    void warn();       // Distinct alert pulse for rejected action / shake
    void confirm();    // General confirmation pulse
    void stop();
    void prepareForDeepSleep();

    bool isActive() const { return active_; }

private:
    bool enabled_ = true;
    uint8_t defaultIntensity_ = 70;
    uint16_t defaultDurationMs_ = 30;

    bool active_ = false;
    uint32_t stopAtMs_ = 0;
    uint32_t cooldownUntilMs_ = 0;
};
