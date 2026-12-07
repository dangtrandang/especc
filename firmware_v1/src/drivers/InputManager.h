#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

enum class InputEvent : uint8_t {
    NONE = 0,
    ROTATE_LEFT,
    ROTATE_RIGHT,
    PRESS,
    LONG_PRESS
};

class InputManager {
public:
    bool begin();
    InputEvent poll();
    void prepareForDeepSleep();

    // Stage D: Light Sleep GPIO level wake-up for CLK/DT/SW (no-op without CONFIG_PM_ENABLE)
    bool isIdleForLightSleep() const;
    void armLightSleepWakeup();
    void disarmLightSleepWakeup();
    void handleLightSleepWake();
    bool consumeLightSleepEncoderWake();
    bool isLightSleepWakeArmed() const { return lightSleepWakeArmed_; }

    // Event-driven wait: blocks calling task until an encoder detent / button edge
    // notification arrives from ISR or maxWaitMs elapses.
    bool waitForEvent(uint32_t maxWaitMs);

    int32_t getPosition() const { return position_; }

private:
    static void IRAM_ATTR isrEncoder();
    static void IRAM_ATTR isrButton();

    static volatile int32_t rawQuarterSteps_;
    static volatile uint8_t prevAB_;
    static volatile bool    swEdgePending_;
    static volatile bool    lightSleepWakeArmed_;
    static volatile bool    wakeFromLightSleepPending_;
    static volatile bool    wakeFromEncoder_;
    static TaskHandle_t     notifyTask_;

    int32_t position_ = 0;

    // Button debounce & long-press state (processed in task context, never in ISR)
    static constexpr uint32_t DEBOUNCE_MS      = 30;
    static constexpr uint32_t LONG_PRESS_MS    = 650;
    static constexpr uint32_t WAKE_GRACE_MS    = 200;

    bool lastRawSw_ = true;       // HIGH = released (INPUT_PULLUP)
    bool stableSw_ = true;
    uint32_t lastBounceMs_ = 0;
    uint32_t pressStartMs_ = 0;
    uint32_t lastLightSleepWakeMs_ = 0;
    bool lightSleepEncoderWakeEvent_ = false;
    bool longPressFired_ = false;
};
