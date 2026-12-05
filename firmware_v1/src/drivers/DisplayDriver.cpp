#include "DisplayDriver.h"
#include "board_pins.h"

bool DisplayDriver::begin(uint8_t initialBrightnessPercent) {
    // Enable onboard TFT & I2C power rail first
    pinMode(BoardPins::PIN_TFT_I2C_POWER, OUTPUT);
    digitalWrite(BoardPins::PIN_TFT_I2C_POWER, HIGH);
    delay(50);

    // Configure backlight on GPIO45 via dedicated LEDC PWM channel
    ledcSetup(BoardPins::PWM_CH_BACKLIGHT, BoardPins::PWM_FREQ_HZ, BoardPins::PWM_RES_BITS);
    ledcAttachPin(BoardPins::PIN_TFT_BL, BoardPins::PWM_CH_BACKLIGHT);
    ledcWrite(BoardPins::PWM_CH_BACKLIGHT, 0);

    tft_.init();
    tft_.setRotation(1); // Landscape 240x135
    tft_.fillScreen(TFT_BLACK);

    // Allocate 16-bit full-frame sprite (240*135*2 = 64.8 KB) for flicker-free rendering
    canvas_.setColorDepth(16);
    canvasCreated_ = (canvas_.createSprite(WIDTH, HEIGHT) != nullptr);
    if (canvasCreated_) {
        canvas_.fillSprite(TFT_BLACK);
    }

    setBrightness(initialBrightnessPercent);
    return true;
}

void DisplayDriver::setBrightness(uint8_t percent) {
    if (percent > 100) percent = 100;
    brightnessPercent_ = percent;
    uint32_t duty = (static_cast<uint32_t>(percent) * 255U) / 100U;
    ledcWrite(BoardPins::PWM_CH_BACKLIGHT, duty);
}

void DisplayDriver::pushCanvas() {
    if (canvasCreated_) {
        canvas_.pushSprite(0, 0);
    }
}
