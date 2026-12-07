#pragma once

#include <stdint.h>

// Avoid macro collision with default esp32s3 variant's `#define PIN_RGB_LED 48`
#ifdef PIN_RGB_LED
#undef PIN_RGB_LED
#endif

// Verified hardware pinout for TENSTAR ROBOT TS-ESP32-S3 (tested on real board)
namespace BoardPins {
    // Onboard ST7789 240x135 SPI Display
    static constexpr int PIN_TFT_MOSI      = 35;
    static constexpr int PIN_TFT_SCLK      = 36;
    static constexpr int PIN_TFT_MISO      = 37;
    static constexpr int PIN_TFT_CS        = 7;
    static constexpr int PIN_TFT_DC        = 39;
    static constexpr int PIN_TFT_RST       = 40;
    static constexpr int PIN_TFT_BL        = 45; // Controlled via LEDC PWM
    static constexpr int PIN_TFT_I2C_POWER = 21; // Active HIGH power switch for TFT & I2C

    // Onboard WS2812 RGB LED (GPIO 33) - turn OFF on boot
    static constexpr int PIN_RGB_LED       = 33;

    // Onboard I2C Bus (BMP280 @ 0x77, QMI8658C @ 0x6B)
    static constexpr int I2C_SDA           = 42;
    static constexpr int I2C_SCL           = 41;
    static constexpr uint8_t BMP280_ADDR   = 0x77;
    static constexpr uint8_t QMI8658C_ADDR = 0x6B;

    // External HW-040 Rotary Encoder (VCC -> 3V3, GND -> GND)
    static constexpr int ENC_CLK           = 18;
    static constexpr int ENC_DT            = 17;
    static constexpr int ENC_SW            = 16;

    // External Vibration Motor Module (VCC -> 3V3, GND -> GND)
    static constexpr int VIB_IN            = 15; // Controlled via LEDC PWM

    // Verified onboard LiPo VBAT 1:1 resistor divider (measured 2074mV float / 705mV pulldown -> 4.15V)
    static constexpr int PIN_BAT_ADC       = 4;
    static constexpr float BAT_DIVIDER_RATIO = 2.0f;

    // Dedicated LEDC PWM channels (ESP32-S3 Arduino 2.x LEDC API)
    static constexpr int PWM_CH_BACKLIGHT  = 0;
    static constexpr int PWM_CH_HAPTIC     = 1;
    static constexpr uint32_t PWM_FREQ_HZ  = 5000;
    static constexpr uint8_t  PWM_RES_BITS = 8;
}
