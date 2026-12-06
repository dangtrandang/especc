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
    // Bitmask of sensors that any feature/plugin can request independently
    static constexpr uint8_t SENSOR_NONE    = 0x00;
    static constexpr uint8_t SENSOR_BMP280  = 0x01;
    static constexpr uint8_t SENSOR_QMI8658 = 0x02;
    static constexpr uint8_t SENSOR_ALL     = SENSOR_BMP280 | SENSOR_QMI8658;

    // Client IDs (0..31) for persistent demand registration (extensible for future plugins)
    static constexpr uint8_t CLIENT_UI_SENSORS = 0;
    static constexpr uint8_t CLIENT_WEB_API    = 1;
    static constexpr uint8_t CLIENT_PET        = 2;
    static constexpr uint8_t CLIENT_PLUGIN_0   = 8;

    bool begin();
    void update();
    void prepareForDeepSleep();

    // Persistent demand API: client holds sensors active until released
    void acquire(uint8_t clientId, uint8_t sensorMask);
    void release(uint8_t clientId, uint8_t sensorMask = SENSOR_ALL);
    void setClientDemand(uint8_t clientId, uint8_t sensorMask);

    // Transient demand API: auto-sleeps after durationMs if not refreshed
    void requestTemporary(uint8_t sensorMask, uint32_t durationMs = 5000);

    const SensorData& data() const { return data_; }
    bool isBmpReady() const { return data_.bmpReady; }
    bool isQmiReady() const { return data_.qmiReady; }
    bool isBmpActive() const { return bmpActive_; }
    bool isQmiActive() const { return qmiActive_; }
    uint32_t bmpClientMask() const { return bmpClients_; }
    uint32_t qmiClientMask() const { return qmiClients_; }

    // One-shot flag indicating fresh sensor samples were read (1Hz UI/Web cadence)
    bool consumeDataUpdated();
    // Dedicated one-shot flag for fast QMI8658C consumers (e.g. CLIENT_PET at 25Hz)
    bool consumeQmiUpdated();
    // Active QMI8658C sampling interval (40ms when CLIENT_PET holds QMI, else 1000ms)
    uint32_t currentQmiIntervalMs() const;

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
    uint32_t lastBmpReadMs_    = 0;
    uint32_t lastQmiReadMs_    = 0;
    uint32_t lastSlowNotifyMs_ = 0;

    uint32_t bmpClients_     = 0;
    uint32_t qmiClients_     = 0;
    uint32_t bmpTempUntilMs_ = 0;
    uint32_t qmiTempUntilMs_ = 0;
    bool     bmpTempActive_  = false;
    bool     qmiTempActive_  = false;
    bool     bmpActive_      = false;
    bool     qmiActive_      = false;
    bool     dataUpdated_    = false;
    bool     qmiUpdated_     = false;

    static constexpr uint32_t READ_INTERVAL_MS     = 1000;
    static constexpr uint32_t QMI_FAST_INTERVAL_MS = 40; // 25 Hz when CLIENT_PET is active
};
