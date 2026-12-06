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
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BoardPins::VIB_IN, duty);
#else
    ledcWrite(BoardPins::PWM_CH_HAPTIC, duty);
#endif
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
