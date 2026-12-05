#include "SensorManager.h"
#include "board_pins.h"
#include <Wire.h>

bool SensorManager::qmiReadReg(uint8_t reg, uint8_t* buf, size_t len) {
    Wire.beginTransmission(BoardPins::QMI8658C_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(static_cast<int>(BoardPins::QMI8658C_ADDR), static_cast<int>(len), 1) != len) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        buf[i] = Wire.read();
    }
    return true;
}

bool SensorManager::qmiWriteReg(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(BoardPins::QMI8658C_ADDR);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission(true) == 0;
}

bool SensorManager::initQmi8658() {
    uint8_t who = 0;
    if (!qmiReadReg(0x00, &who, 1) || who != 0x05) {
        return false;
    }
    if (!qmiWriteReg(0x02, 0x40)) return false; // CTRL1: ADDR_AI=1, little-endian
    if (!qmiWriteReg(0x03, 0x15)) return false; // CTRL2: Accel +/-4g (8192 LSB/g), 250Hz
    if (!qmiWriteReg(0x04, 0x55)) return false; // CTRL3: Gyro +/-512 dps (64 LSB/dps), 250Hz
    if (!qmiWriteReg(0x08, 0x03)) return false; // CTRL7: Enable Accel + Gyro
    delay(50);
    return readQmi8658();
}

bool SensorManager::readQmi8658() {
    uint8_t raw[12];
    if (!qmiReadReg(0x35, raw, 12)) return false;
    int16_t ax = static_cast<int16_t>((raw[1] << 8) | raw[0]);
    int16_t ay = static_cast<int16_t>((raw[3] << 8) | raw[2]);
    int16_t az = static_cast<int16_t>((raw[5] << 8) | raw[4]);
    int16_t gx = static_cast<int16_t>((raw[7] << 8) | raw[6]);
    int16_t gy = static_cast<int16_t>((raw[9] << 8) | raw[8]);
    int16_t gz = static_cast<int16_t>((raw[11] << 8) | raw[10]);

    data_.ax = ax / 8192.0f;
    data_.ay = ay / 8192.0f;
    data_.az = az / 8192.0f;
    data_.gx = gx / 64.0f;
    data_.gy = gy / 64.0f;
    data_.gz = gz / 64.0f;
    return true;
}

bool SensorManager::begin() {
    Wire.begin(BoardPins::I2C_SDA, BoardPins::I2C_SCL, 100000);
    delay(20);

    // BMP280 @ 0x77
    data_.bmpReady = bmp_.begin(BoardPins::BMP280_ADDR);
    if (data_.bmpReady) {
        bmp_.setSampling(Adafruit_BMP280::MODE_NORMAL,
                         Adafruit_BMP280::SAMPLING_X2,
                         Adafruit_BMP280::SAMPLING_X16,
                         Adafruit_BMP280::FILTER_X16,
                         Adafruit_BMP280::STANDBY_MS_500);
        delay(80);
        data_.temperatureC = bmp_.readTemperature();
        data_.pressureHpa  = bmp_.readPressure() / 100.0f;
    }

    // QMI8658C @ 0x6B
    data_.qmiReady = initQmi8658();

    lastReadMs_ = millis();
    return data_.bmpReady && data_.qmiReady;
}

void SensorManager::update() {
    uint32_t now = millis();
    if ((now - lastReadMs_) < READ_INTERVAL_MS) return;
    lastReadMs_ = now;

    if (data_.bmpReady) {
        data_.temperatureC = bmp_.readTemperature();
        data_.pressureHpa  = bmp_.readPressure() / 100.0f;
    }
    if (data_.qmiReady) {
        readQmi8658();
    }
}
