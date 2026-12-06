#include "HapticManager.h"
#include "board_pins.h"

bool HapticManager::begin() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(BoardPins::VIB_IN, BoardPins::PWM_FREQ_HZ, BoardPins::PWM_RES_BITS);
#else
    ledcSetup(BoardPins::PWM_CH_HAPTIC, BoardPins::PWM_FREQ_HZ, BoardPins::PWM_RES_BITS);
    ledcAttachPin(BoardPins::VIB_IN, BoardPins::PWM_CH_HAPTIC);
#endif
    stop();
    cooldownUntilMs_ = 0;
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

void HapticManager::pulse(uint8_t intensityPercent, uint16_t durationMs, uint16_t cooldownMs) {
    if (!enabled_ || intensityPercent == 0 || durationMs == 0) {
        stop();
        return;
    }
    const uint32_t now = millis();
    if (active_ || static_cast<int32_t>(now - cooldownUntilMs_) < 0) {
        return; // Prevent continuous buzzing or overlapping spam
    }
    if (intensityPercent > 100) intensityPercent = 100;
    if (durationMs > 180) durationMs = 180; // Safety cap for battery & motor

    uint32_t duty = (static_cast<uint32_t>(intensityPercent) * 255U) / 100U;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BoardPins::VIB_IN, duty);
#else
    ledcWrite(BoardPins::PWM_CH_HAPTIC, duty);
#endif
    active_ = true;
    stopAtMs_ = now + durationMs;
    cooldownUntilMs_ = stopAtMs_ + cooldownMs;
}

void HapticManager::click() {
    pulse(55, 22, 45);
}

void HapticManager::positive() {
    pulse(75, 55, 180);
}

void HapticManager::warn() {
    pulse(92, 110, 350);
}

void HapticManager::confirm() {
    uint16_t dur = static_cast<uint16_t>(defaultDurationMs_ + 50);
    if (dur > 160) dur = 160;
    pulse(defaultIntensity_, dur, 150);
}

void HapticManager::stop() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BoardPins::VIB_IN, 0);
#else
    ledcWrite(BoardPins::PWM_CH_HAPTIC, 0);
#endif
    active_ = false;
}

void HapticManager::update() {
    if (active_ && static_cast<int32_t>(millis() - stopAtMs_) >= 0) {
        stop();
    }
}

void HapticManager::prepareForDeepSleep() {
    stop();
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcDetach(BoardPins::VIB_IN);
#else
    ledcDetachPin(BoardPins::VIB_IN);
#endif
    pinMode(BoardPins::VIB_IN, OUTPUT);
    digitalWrite(BoardPins::VIB_IN, LOW);
}
