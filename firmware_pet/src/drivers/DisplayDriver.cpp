#include "DisplayDriver.h"
#include "board_pins.h"

bool DisplayDriver::begin(uint8_t initialBrightnessPercent) {
    pinMode(BoardPins::PIN_TFT_I2C_POWER, OUTPUT);
    digitalWrite(BoardPins::PIN_TFT_I2C_POWER, HIGH);
    delay(50);

    // Explicitly turn OFF onboard WS2812 RGB LED (GPIO 33) so it doesn't glow purple
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    rgbLedWrite(BoardPins::PIN_RGB_LED, 0, 0, 0);
    delay(5);
    rgbLedWrite(BoardPins::PIN_RGB_LED, 0, 0, 0);
#else
    neopixelWrite(BoardPins::PIN_RGB_LED, 0, 0, 0);
#endif

#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcAttach(BoardPins::PIN_TFT_BL, BoardPins::PWM_FREQ_HZ, BoardPins::PWM_RES_BITS);
    ledcWrite(BoardPins::PIN_TFT_BL, 0);
#else
    ledcSetup(BoardPins::PWM_CH_BACKLIGHT, BoardPins::PWM_FREQ_HZ, BoardPins::PWM_RES_BITS);
    ledcAttachPin(BoardPins::PIN_TFT_BL, BoardPins::PWM_CH_BACKLIGHT);
    ledcWrite(BoardPins::PWM_CH_BACKLIGHT, 0);
#endif

    tft_.init();
    rotation_ = 1;
    tft_.setRotation(rotation_);
    tft_.fillScreen(TFT_BLACK);

    canvas_.setColorDepth(16);
    canvasCreated_ = (canvas_.createSprite(WIDTH, HEIGHT) != nullptr);
    if (canvasCreated_) {
        canvas_.fillSprite(TFT_BLACK);
    }

    asleep_ = false;
    setBrightness(initialBrightnessPercent);
    return true;
}

void DisplayDriver::setBrightness(uint8_t percent) {
    if (percent > 100) percent = 100;
    brightnessPercent_ = percent;
    if (!asleep_ && !dimmed_) {
        uint32_t duty = (static_cast<uint32_t>(percent) * 255U) / 100U;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
        ledcWrite(BoardPins::PIN_TFT_BL, duty);
#else
        ledcWrite(BoardPins::PWM_CH_BACKLIGHT, duty);
#endif
    }
}

void DisplayDriver::dim(uint8_t dimPercent) {
    if (asleep_ || dimmed_) return;
    uint8_t target = (dimPercent < brightnessPercent_) ? dimPercent : brightnessPercent_;
    uint32_t duty = (static_cast<uint32_t>(target) * 255U) / 100U;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BoardPins::PIN_TFT_BL, duty);
#else
    ledcWrite(BoardPins::PWM_CH_BACKLIGHT, duty);
#endif
    dimmed_ = true;
}

void DisplayDriver::undim() {
    if (!dimmed_) return;
    dimmed_ = false;
    if (!asleep_) {
        uint32_t duty = (static_cast<uint32_t>(brightnessPercent_) * 255U) / 100U;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
        ledcWrite(BoardPins::PIN_TFT_BL, duty);
#else
        ledcWrite(BoardPins::PWM_CH_BACKLIGHT, duty);
#endif
    }
}

void DisplayDriver::setRotation(uint8_t rotation) {
    uint8_t r = (rotation == 3) ? 3 : 1;
    if (r == rotation_) return;
    rotation_ = r;
    tft_.setRotation(rotation_);
    if (canvasCreated_ && !asleep_) {
        canvas_.pushSprite(0, 0);
    }
}

void DisplayDriver::sleep() {
    if (asleep_) return;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BoardPins::PIN_TFT_BL, 0);
#else
    ledcWrite(BoardPins::PWM_CH_BACKLIGHT, 0);
#endif
    tft_.writecommand(0x10);
    dimmed_ = false;
    asleep_ = true;
}

void DisplayDriver::wake() {
    if (!asleep_) {
        undim();
        return;
    }
    tft_.writecommand(0x11);
    delay(15);
    asleep_ = false;
    dimmed_ = false;
    uint32_t duty = (static_cast<uint32_t>(brightnessPercent_) * 255U) / 100U;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BoardPins::PIN_TFT_BL, duty);
#else
    ledcWrite(BoardPins::PWM_CH_BACKLIGHT, duty);
#endif
}

void DisplayDriver::pushCanvas() {
    if (canvasCreated_ && !asleep_) {
        canvas_.pushSprite(0, 0);
    }
}

void DisplayDriver::prepareForDeepSleep() {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    ledcWrite(BoardPins::PIN_TFT_BL, 0);
    ledcDetach(BoardPins::PIN_TFT_BL);
#else
    ledcWrite(BoardPins::PWM_CH_BACKLIGHT, 0);
    ledcDetachPin(BoardPins::PIN_TFT_BL);
#endif
    tft_.writecommand(0x28);
    tft_.writecommand(0x10);
    asleep_ = true;
    dimmed_ = false;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    rgbLedWrite(BoardPins::PIN_RGB_LED, 0, 0, 0);
#else
    neopixelWrite(BoardPins::PIN_RGB_LED, 0, 0, 0);
#endif
    pinMode(BoardPins::PIN_RGB_LED, OUTPUT);
    digitalWrite(BoardPins::PIN_RGB_LED, LOW);

    const int lowPins[] = {
        BoardPins::PIN_TFT_MOSI, BoardPins::PIN_TFT_SCLK, BoardPins::PIN_TFT_CS,
        BoardPins::PIN_TFT_DC,   BoardPins::PIN_TFT_RST,  BoardPins::PIN_TFT_BL
    };
    for (int p : lowPins) {
        pinMode(p, OUTPUT);
        digitalWrite(p, LOW);
    }
    pinMode(BoardPins::PIN_TFT_MISO, INPUT);
    pinMode(BoardPins::I2C_SDA, INPUT);
    pinMode(BoardPins::I2C_SCL, INPUT);
    pinMode(BoardPins::PIN_TFT_I2C_POWER, OUTPUT);
    digitalWrite(BoardPins::PIN_TFT_I2C_POWER, LOW);
}
