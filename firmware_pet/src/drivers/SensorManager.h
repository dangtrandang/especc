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
    static constexpr uint8_t SENSOR_NONE    = 0x00;
    static constexpr uint8_t SENSOR_BMP280  = 0x01;
    static constexpr uint8_t SENSOR_QMI8658 = 0x02;
    static constexpr uint8_t SENSOR_ALL     = SENSOR_BMP280 | SENSOR_QMI8658;

    static constexpr uint8_t CLIENT_PET_IMU = 0;
    static constexpr uint8_t CLIENT_STATS   = 1;

    bool begin();
    void update();
    void prepareForDeepSleep();

    void setQmiReadIntervalMs(uint32_t intervalMs) { qmiReadIntervalMs_ = (intervalMs < 20) ? 20 : intervalMs; }

    void acquire(uint8_t clientId, uint8_t sensorMask);
    void release(uint8_t clientId, uint8_t sensorMask = SENSOR_ALL);
    void requestTemporary(uint8_t sensorMask, uint32_t durationMs = 2000);

    const SensorData& data() const { return data_; }
    bool isBmpReady() const { return data_.bmpReady; }
    bool isQmiReady() const { return data_.qmiReady; }
    bool isBmpActive() const { return bmpActive_; }
    bool isQmiActive() const { return qmiActive_; }

    bool consumeQmiUpdated();

private:
    bool initQmi8658();
    bool readQmi8658();
    void wakeQmi8658();
    void sleepQmi8658();
    void wakeBmp280();
    void sleepBmp280();
    bool readBmp280Forced();
    bool qmiReadReg(uint8_t reg, uint8_t* buf, size_t len);
    bool qmiWriteReg(uint8_t reg, uint8_t val);

    Adafruit_BMP280 bmp_;
    SensorData data_;
    uint32_t lastQmiReadMs_ = 0;
    uint32_t lastBmpReadMs_ = 0;

    uint32_t bmpClients_     = 0;
    uint32_t qmiClients_     = 0;
    uint32_t bmpTempUntilMs_ = 0;
    uint32_t qmiTempUntilMs_ = 0;
    bool     bmpTempActive_  = false;
    bool     qmiTempActive_  = false;
    bool     bmpActive_      = false;
    bool     qmiActive_      = false;
    bool     qmiUpdated_     = false;

    uint32_t qmiReadIntervalMs_ = 40;   // 25 Hz for responsive tilt & shake detection
    static constexpr uint32_t BMP_READ_INTERVAL_MS = 2000;
};
