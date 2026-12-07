#include "InputManager.h"
#include "board_pins.h"
#include <driver/gpio.h>
#if defined(CONFIG_PM_ENABLE)
#include <esp_sleep.h>
#include <hal/gpio_ll.h>
#include <soc/gpio_struct.h>
#endif

volatile int32_t InputManager::rawQuarterSteps_ = 0;
volatile uint8_t InputManager::prevAB_ = 0x03;
volatile bool    InputManager::swEdgePending_ = false;
volatile bool    InputManager::lightSleepWakeArmed_ = false;
volatile bool    InputManager::wakeFromLightSleepPending_ = false;
volatile bool    InputManager::wakeFromEncoder_ = false;
TaskHandle_t     InputManager::notifyTask_ = nullptr;

// Gray-code transition table calibrated from real HW-040 capture:
// CW  (right): 11 -> 01 -> 00 -> 10 -> 11 (+1 per quarter step)
// CCW (left):  11 -> 10 -> 00 -> 01 -> 11 (-1 per quarter step)
static const int8_t DRAM_ATTR QEM_TABLE[16] = {
     0, -1, +1,  0,
    +1,  0,  0, -1,
    -1,  0,  0, +1,
     0, +1, -1,  0
};

void IRAM_ATTR InputManager::isrEncoder() {
    uint8_t a = gpio_get_level(static_cast<gpio_num_t>(BoardPins::ENC_CLK)) ? 1 : 0;
    uint8_t b = gpio_get_level(static_cast<gpio_num_t>(BoardPins::ENC_DT))  ? 1 : 0;
    uint8_t curr = (a << 1) | b;
    uint8_t idx = ((prevAB_ & 0x03) << 2) | curr;
    int32_t steps = rawQuarterSteps_ + QEM_TABLE[idx];
    rawQuarterSteps_ = steps;
    prevAB_ = curr;

    bool wokeFromLs = false;
#if defined(CONFIG_PM_ENABLE)
    if (lightSleepWakeArmed_) {
        lightSleepWakeArmed_ = false;
        wakeFromLightSleepPending_ = true;
        wakeFromEncoder_ = true;
        wokeFromLs = true;
        // Disable level-triggered wake interrupts immediately (IRAM-safe) to prevent ISR storm;
        // loopTask restores GPIO_INTR_ANYEDGE within microseconds in handleLightSleepWake().
        gpio_ll_intr_disable(&GPIO, BoardPins::ENC_CLK);
        gpio_ll_intr_disable(&GPIO, BoardPins::ENC_DT);
        gpio_ll_intr_disable(&GPIO, BoardPins::ENC_SW);
    }
#endif

    if (notifyTask_ != nullptr && (wokeFromLs || steps >= 4 || steps <= -4)) {
        BaseType_t higherWoken = pdFALSE;
        vTaskNotifyGiveFromISR(notifyTask_, &higherWoken);
        if (higherWoken == pdTRUE) {
            portYIELD_FROM_ISR();
        }
    }
}

void IRAM_ATTR InputManager::isrButton() {
    swEdgePending_ = true;
#if defined(CONFIG_PM_ENABLE)
    if (lightSleepWakeArmed_) {
        lightSleepWakeArmed_ = false;
        wakeFromLightSleepPending_ = true;
        gpio_ll_intr_disable(&GPIO, BoardPins::ENC_CLK);
        gpio_ll_intr_disable(&GPIO, BoardPins::ENC_DT);
        gpio_ll_intr_disable(&GPIO, BoardPins::ENC_SW);
    }
#endif
    if (notifyTask_ != nullptr) {
        BaseType_t higherWoken = pdFALSE;
        vTaskNotifyGiveFromISR(notifyTask_, &higherWoken);
        if (higherWoken == pdTRUE) {
            portYIELD_FROM_ISR();
        }
    }
}

bool InputManager::begin() {
    pinMode(BoardPins::ENC_CLK, INPUT_PULLUP);
    pinMode(BoardPins::ENC_DT,  INPUT_PULLUP);
    pinMode(BoardPins::ENC_SW,  INPUT_PULLUP);

    uint8_t a = digitalRead(BoardPins::ENC_CLK) ? 1 : 0;
    uint8_t b = digitalRead(BoardPins::ENC_DT)  ? 1 : 0;
    prevAB_ = (a << 1) | b;
    rawQuarterSteps_ = 0;
    swEdgePending_ = false;
    notifyTask_ = xTaskGetCurrentTaskHandle();

    attachInterrupt(digitalPinToInterrupt(BoardPins::ENC_CLK), isrEncoder, CHANGE);
    attachInterrupt(digitalPinToInterrupt(BoardPins::ENC_DT),  isrEncoder, CHANGE);
    attachInterrupt(digitalPinToInterrupt(BoardPins::ENC_SW),  isrButton,  CHANGE);

    stableSw_ = digitalRead(BoardPins::ENC_SW);
    lastRawSw_ = stableSw_;
    return true;
}

void InputManager::prepareForDeepSleep() {
    disarmLightSleepWakeup();
    detachInterrupt(digitalPinToInterrupt(BoardPins::ENC_CLK));
    detachInterrupt(digitalPinToInterrupt(BoardPins::ENC_DT));
    detachInterrupt(digitalPinToInterrupt(BoardPins::ENC_SW));
    notifyTask_ = nullptr;
    swEdgePending_ = false;
    // Park CLK/DT as plain high-Z inputs (no internal pull fighting external resistors)
    pinMode(BoardPins::ENC_CLK, INPUT);
    pinMode(BoardPins::ENC_DT,  INPUT);
}

bool InputManager::isIdleForLightSleep() const {
    if (wakeFromLightSleepPending_) return false;
    if ((lastRawSw_ != stableSw_) || !stableSw_) return false;
    if (digitalRead(BoardPins::ENC_SW) == LOW) return false;
    if (lastLightSleepWakeMs_ != 0 && (millis() - lastLightSleepWakeMs_) < WAKE_GRACE_MS) {
        return false;
    }
    return true;
}

void InputManager::armLightSleepWakeup() {
#if defined(CONFIG_PM_ENABLE)
    if (lightSleepWakeArmed_ || !isIdleForLightSleep()) return;

    const gpio_num_t pinClk = static_cast<gpio_num_t>(BoardPins::ENC_CLK);
    const gpio_num_t pinDt  = static_cast<gpio_num_t>(BoardPins::ENC_DT);
    const gpio_num_t pinSw  = static_cast<gpio_num_t>(BoardPins::ENC_SW);

    // Sample resting levels with interrupts masked briefly so prevAB_ and wake polarity stay atomic
    noInterrupts();
    uint8_t a = gpio_get_level(pinClk) ? 1 : 0;
    uint8_t b = gpio_get_level(pinDt)  ? 1 : 0;
    uint8_t sw = gpio_get_level(pinSw) ? 1 : 0;
    if (sw == 0) {
        interrupts();
        return; // Button pressed right now; abort arming
    }
    prevAB_ = static_cast<uint8_t>((a << 1) | b);
    lightSleepWakeArmed_ = true;
    wakeFromLightSleepPending_ = false;
    wakeFromEncoder_ = false;
    interrupts();

    gpio_int_type_t clkWake = a ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL;
    gpio_int_type_t dtWake  = b ? GPIO_INTR_LOW_LEVEL : GPIO_INTR_HIGH_LEVEL;

    esp_err_t e1 = gpio_wakeup_enable(pinClk, clkWake);
    esp_err_t e2 = gpio_wakeup_enable(pinDt,  dtWake);
    esp_err_t e3 = gpio_wakeup_enable(pinSw,  GPIO_INTR_LOW_LEVEL);
    esp_err_t e4 = esp_sleep_enable_gpio_wakeup();

    if (e1 != ESP_OK || e2 != ESP_OK || e3 != ESP_OK || e4 != ESP_OK || wakeFromLightSleepPending_) {
        if (!wakeFromLightSleepPending_) {
            Serial.printf("[INPUT] Light Sleep GPIO wake arm error (clk=%d dt=%d sw=%d en=%d)\n",
                          e1, e2, e3, e4);
        }
        disarmLightSleepWakeup();
        return;
    }

    Serial.printf("[INPUT] Light Sleep GPIO wake ARMED (CLK%d=%s, DT%d=%s, SW%d=LOW)\n",
                  BoardPins::ENC_CLK, a ? "LOW" : "HIGH",
                  BoardPins::ENC_DT,  b ? "LOW" : "HIGH",
                  BoardPins::ENC_SW);
#endif
}

void InputManager::disarmLightSleepWakeup() {
#if defined(CONFIG_PM_ENABLE)
    if (!lightSleepWakeArmed_ && !wakeFromLightSleepPending_) return;

    const gpio_num_t pinClk = static_cast<gpio_num_t>(BoardPins::ENC_CLK);
    const gpio_num_t pinDt  = static_cast<gpio_num_t>(BoardPins::ENC_DT);
    const gpio_num_t pinSw  = static_cast<gpio_num_t>(BoardPins::ENC_SW);

    lightSleepWakeArmed_ = false;
    wakeFromLightSleepPending_ = false;

    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
    gpio_wakeup_disable(pinClk);
    gpio_wakeup_disable(pinDt);
    gpio_wakeup_disable(pinSw);

    // Restore normal CHANGE (ANYEDGE) interrupts and re-enable CPU GPIO interrupts
    gpio_set_intr_type(pinClk, GPIO_INTR_ANYEDGE);
    gpio_set_intr_type(pinDt,  GPIO_INTR_ANYEDGE);
    gpio_set_intr_type(pinSw,  GPIO_INTR_ANYEDGE);

    // Capture any CLK/DT edge that occurred during the ~20us wake handoff so no quarter-step is lost
    noInterrupts();
    uint8_t a = gpio_get_level(pinClk) ? 1 : 0;
    uint8_t b = gpio_get_level(pinDt)  ? 1 : 0;
    uint8_t curr = static_cast<uint8_t>((a << 1) | b);
    uint8_t idx = ((prevAB_ & 0x03) << 2) | curr;
    rawQuarterSteps_ += QEM_TABLE[idx];
    prevAB_ = curr;
    if (gpio_get_level(pinSw) == 0) {
        swEdgePending_ = true;
    }
    interrupts();

    gpio_intr_enable(pinClk);
    gpio_intr_enable(pinDt);
    gpio_intr_enable(pinSw);
#endif
}

void InputManager::handleLightSleepWake() {
#if defined(CONFIG_PM_ENABLE)
    if (!wakeFromLightSleepPending_) return;
    bool byEnc = wakeFromEncoder_;
    wakeFromEncoder_ = false;
    lastLightSleepWakeMs_ = millis();
    disarmLightSleepWakeup();
    if (byEnc) {
        // Detent #1 wakes the screen immediately; clear partial quarter-steps lost during
        // ~1-2ms PLL/cache wake-up so detent #1 never needs a 2nd detent and doesn't double-step.
        noInterrupts();
        rawQuarterSteps_ = 0;
        interrupts();
        lightSleepEncoderWakeEvent_ = true;
    }
    Serial.printf("[INPUT] Woke from Light Sleep via %s GPIO -> restored ANYEDGE\n",
                  byEnc ? "Encoder" : "Button");
#endif
}

bool InputManager::consumeLightSleepEncoderWake() {
    if (!lightSleepEncoderWakeEvent_) return false;
    lightSleepEncoderWakeEvent_ = false;
    return true;
}

bool InputManager::waitForEvent(uint32_t maxWaitMs) {
    if (maxWaitMs == 0) return false;

    noInterrupts();
    int32_t q = rawQuarterSteps_;
    bool swPending = swEdgePending_;
    bool lsWakePending = wakeFromLightSleepPending_;
    interrupts();

    if (q >= 4 || q <= -4 || swPending || lsWakePending) {
        return true;
    }

    // While button is debouncing or held for long-press, cap sleep to 10ms
    // so 30ms debounce and 650ms long-press timing stay accurate in task context.
    bool buttonActive = (lastRawSw_ != stableSw_) || (!stableSw_ && !longPressFired_);
    if (buttonActive && maxWaitMs > 10) {
        maxWaitMs = 10;
    }

    TickType_t ticks = pdMS_TO_TICKS(maxWaitMs);
    if (ticks == 0) ticks = 1;
    return ulTaskNotifyTake(pdTRUE, ticks) > 0;
}

InputEvent InputManager::poll() {
    // 1. Check quadrature detents (4 quarter-steps = 1 mechanical detent)
    noInterrupts();
    int32_t q = rawQuarterSteps_;
    int32_t detentDelta = 0;
    if (q >= 4) {
        detentDelta = 1;
        rawQuarterSteps_ -= 4;
    } else if (q <= -4) {
        detentDelta = -1;
        rawQuarterSteps_ += 4;
    }
    interrupts();

    if (detentDelta > 0) {
        position_++;
        return InputEvent::ROTATE_RIGHT;
    }
    if (detentDelta < 0) {
        position_--;
        return InputEvent::ROTATE_LEFT;
    }

    // 2. Check button SW (active LOW) with debounce + long press (task context)
    swEdgePending_ = false;
    uint32_t now = millis();
    bool rawSw = digitalRead(BoardPins::ENC_SW);
    if (rawSw != lastRawSw_) {
        lastBounceMs_ = now;
        lastRawSw_ = rawSw;
    }

    if ((now - lastBounceMs_) >= DEBOUNCE_MS && rawSw != stableSw_) {
        stableSw_ = rawSw;
        if (!stableSw_) {
            // Pressed
            pressStartMs_ = now;
            longPressFired_ = false;
        } else {
            // Released
            if (!longPressFired_) {
                return InputEvent::PRESS;
            }
        }
    }

    if (!stableSw_ && !longPressFired_ && (now - pressStartMs_) >= LONG_PRESS_MS) {
        longPressFired_ = true;
        return InputEvent::LONG_PRESS;
    }

    return InputEvent::NONE;
}
