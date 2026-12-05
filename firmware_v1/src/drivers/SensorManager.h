#pragma once

#include <Arduino.h>
#include <Adafruit_BMP280.h>

struct SensorData {
    bool bmpReady = false;
    float temperatureC = NAN;
    float pressureHpa  = NAN;

    bool qmiReady = false;
    float ax = NAN, ay = NAN, az = NAN; // g
    float gx = NAN, gy = NAN, gz = NAN; // dps
};

class SensorManager {
public:
    bool begin();
    void update();

    const SensorData& data() const { return data_; }
    bool isBmpReady() const { return data_.bmpReady; }
    bool isQmiReady() const { return data_.qmiReady; }

private:
    bool initQmi8658();
    bool readQmi8658();
    bool qmiReadReg(uint8_t reg, uint8_t* buf, size_t len);
    bool qmiWriteReg(uint8_t reg, uint8_t val);

    Adafruit_BMP280 bmp_;
    SensorData data_;
    uint32_t lastReadMs_ = 0;
    static constexpr uint32_t READ_INTERVAL_MS = 1000;
};
