#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

class DisplayDriver {
public:
    static constexpr int WIDTH  = 240;
    static constexpr int HEIGHT = 135;

    bool begin(uint8_t initialBrightnessPercent = 80);

    void setBrightness(uint8_t percent);
    uint8_t getBrightness() const { return brightnessPercent_; }

    // Power-saving screen sleep/wake (turns off BL PWM + ST7789 SLPIN/SLPOUT)
    void sleep();
    void wake();
    bool isAsleep() const { return asleep_; }

    TFT_eSPI& tft() { return tft_; }
    TFT_eSprite& canvas() { return canvas_; }
    bool hasCanvas() const { return canvasCreated_; }

    void pushCanvas();

private:
    TFT_eSPI tft_;
    TFT_eSprite canvas_{&tft_};
    bool canvasCreated_ = false;
    bool asleep_ = false;
    uint8_t brightnessPercent_ = 80;
};
