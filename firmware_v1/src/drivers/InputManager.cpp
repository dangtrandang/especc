#include "InputManager.h"
#include "board_pins.h"

volatile int32_t InputManager::rawQuarterSteps_ = 0;
volatile uint8_t InputManager::prevAB_ = 0x03;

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
    uint8_t a = digitalRead(BoardPins::ENC_CLK) ? 1 : 0;
    uint8_t b = digitalRead(BoardPins::ENC_DT)  ? 1 : 0;
    uint8_t curr = (a << 1) | b;
    uint8_t idx = ((prevAB_ & 0x03) << 2) | curr;
    rawQuarterSteps_ += QEM_TABLE[idx];
    prevAB_ = curr;
}

bool InputManager::begin() {
    pinMode(BoardPins::ENC_CLK, INPUT_PULLUP);
    pinMode(BoardPins::ENC_DT,  INPUT_PULLUP);
    pinMode(BoardPins::ENC_SW,  INPUT_PULLUP);

    uint8_t a = digitalRead(BoardPins::ENC_CLK) ? 1 : 0;
    uint8_t b = digitalRead(BoardPins::ENC_DT)  ? 1 : 0;
    prevAB_ = (a << 1) | b;
    rawQuarterSteps_ = 0;

    attachInterrupt(digitalPinToInterrupt(BoardPins::ENC_CLK), isrEncoder, CHANGE);
    attachInterrupt(digitalPinToInterrupt(BoardPins::ENC_DT),  isrEncoder, CHANGE);

    stableSw_ = digitalRead(BoardPins::ENC_SW);
    lastRawSw_ = stableSw_;
    return true;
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

    // 2. Check button SW (active LOW) with debounce + long press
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
