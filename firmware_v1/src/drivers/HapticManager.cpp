#include "HapticManager.h"
#include "board_pins.h"

bool HapticManager::begin() {
    ledcSetup(BoardPins::PWM_CH_HAPTIC, BoardPins::PWM_FREQ_HZ, BoardPins::PWM_RES_BITS);
    ledcAttachPin(BoardPins::VIB_IN, BoardPins::PWM_CH_HAPTIC);
    stop();
    return true;
}

void HapticManager::configure(bool enabled, uint8_t defaultIntensityPercent, uint16_t defaultDurationMs) {
    enabled_ = enabled;
    defaultIntensity_ = (defaultIntensityPercent > 100) ? 100 : defaultIntensityPercent;
    defaultDurationMs_ = defaultDurationMs;
    if (!enabled_) {
        stop();
    }
}

void HapticManager::pulse(uint8_t intensityPercent, uint16_t durationMs) {
    if (!enabled_ || intensityPercent == 0 || durationMs == 0) {
        stop();
        return;
    }
    if (intensityPercent > 100) intensityPercent = 100;
    uint32_t duty = (static_cast<uint32_t>(intensityPercent) * 255U) / 100U;
    ledcWrite(BoardPins::PWM_CH_HAPTIC, duty);
    active_ = true;
    stopAtMs_ = millis() + durationMs;
}

void HapticManager::click() {
    pulse(defaultIntensity_, defaultDurationMs_);
}

void HapticManager::confirm() {
    uint16_t dur = static_cast<uint16_t>(defaultDurationMs_ + 80);
    if (dur > 200) dur = 200;
    pulse(defaultIntensity_, dur);
}

void HapticManager::stop() {
    ledcWrite(BoardPins::PWM_CH_HAPTIC, 0);
    active_ = false;
}

void HapticManager::update() {
    if (active_ && static_cast<int32_t>(millis() - stopAtMs_) >= 0) {
        stop();
    }
}
