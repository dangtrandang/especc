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

void SensorManager::wakeQmi8658() {
    if (!data_.qmiReady || qmiActive_) return;
    if (qmiWriteReg(0x08, 0x03)) { // CTRL7: Enable Accel + Gyro
        qmiActive_ = true;
    }
}

void SensorManager::sleepQmi8658() {
    if (!data_.qmiReady) return;
    qmiWriteReg(0x08, 0x00); // CTRL7: Disable Accel + Gyro (low-power standby)
    qmiActive_ = false;
    qmiUpdated_ = false;
}

void SensorManager::wakeBmp280() {
    if (!data_.bmpReady || bmpActive_) return;
    bmp_.setSampling(Adafruit_BMP280::MODE_FORCED,
                     Adafruit_BMP280::SAMPLING_X2,
                     Adafruit_BMP280::SAMPLING_X16,
                     Adafruit_BMP280::FILTER_X4,
                     Adafruit_BMP280::STANDBY_MS_500);
    bmpActive_ = true;
}

void SensorManager::sleepBmp280() {
    if (!data_.bmpReady) return;
    bmp_.setSampling(Adafruit_BMP280::MODE_SLEEP,
                     Adafruit_BMP280::SAMPLING_X2,
                     Adafruit_BMP280::SAMPLING_X16,
                     Adafruit_BMP280::FILTER_OFF,
                     Adafruit_BMP280::STANDBY_MS_500);
    bmpActive_ = false;
}

bool SensorManager::readBmp280Forced() {
    if (!data_.bmpReady) return false;
    if (!bmp_.takeForcedMeasurement()) return false;
    data_.temperatureC = bmp_.readTemperature();
    data_.pressureHpa  = bmp_.readPressure() / 100.0f;
    return true;
}

bool SensorManager::begin() {
    Wire.begin(BoardPins::I2C_SDA, BoardPins::I2C_SCL, 100000);
    delay(20);

    // BMP280 @ 0x77: take one initial forced sample, then sleep until demanded
    data_.bmpReady = bmp_.begin(BoardPins::BMP280_ADDR);
    if (data_.bmpReady) {
        wakeBmp280();
        readBmp280Forced();
        sleepBmp280();
    }

    // QMI8658C @ 0x6B: verify & take one initial sample, then sleep until demanded
    data_.qmiReady = initQmi8658();
    if (data_.qmiReady) {
        sleepQmi8658();
    }

    uint32_t now = millis();
    lastBmpReadMs_    = now;
    lastQmiReadMs_    = now;
    lastSlowNotifyMs_ = now;
    dataUpdated_ = false;
    qmiUpdated_  = false;
    return data_.bmpReady && data_.qmiReady;
}

void SensorManager::prepareForDeepSleep() {
    bmpClients_ = 0;
    qmiClients_ = 0;
    bmpTempActive_ = false;
    qmiTempActive_ = false;
    sleepQmi8658();
    sleepBmp280();
    Wire.end();
}

void SensorManager::acquire(uint8_t clientId, uint8_t sensorMask) {
    if (clientId >= 32) return;
    uint32_t bit = (1UL << clientId);
    if (sensorMask & SENSOR_BMP280)  bmpClients_ |= bit;
    if (sensorMask & SENSOR_QMI8658) qmiClients_ |= bit;
}

void SensorManager::release(uint8_t clientId, uint8_t sensorMask) {
    if (clientId >= 32) return;
    uint32_t bit = (1UL << clientId);
    if (sensorMask & SENSOR_BMP280)  bmpClients_ &= ~bit;
    if (sensorMask & SENSOR_QMI8658) qmiClients_ &= ~bit;
}

void SensorManager::setClientDemand(uint8_t clientId, uint8_t sensorMask) {
    if (clientId >= 32) return;
    uint32_t bit = (1UL << clientId);
    if (sensorMask & SENSOR_BMP280)  bmpClients_ |= bit;
    else                             bmpClients_ &= ~bit;
    if (sensorMask & SENSOR_QMI8658) qmiClients_ |= bit;
    else                             qmiClients_ &= ~bit;
}

void SensorManager::requestTemporary(uint8_t sensorMask, uint32_t durationMs) {
    if (durationMs == 0) return;
    uint32_t until = millis() + durationMs;
    if (sensorMask & SENSOR_BMP280) {
        bmpTempActive_ = true;
        bmpTempUntilMs_ = until;
    }
    if (sensorMask & SENSOR_QMI8658) {
        qmiTempActive_ = true;
        qmiTempUntilMs_ = until;
    }
}

bool SensorManager::consumeDataUpdated() {
    if (!dataUpdated_) return false;
    dataUpdated_ = false;
    return true;
}

bool SensorManager::consumeQmiUpdated() {
    if (!qmiUpdated_) return false;
    qmiUpdated_ = false;
    return true;
}

uint32_t SensorManager::currentQmiIntervalMs() const {
    const bool petFast = (qmiClients_ & (1UL << CLIENT_PET)) != 0;
    return petFast ? QMI_FAST_INTERVAL_MS : READ_INTERVAL_MS;
}

void SensorManager::update() {
    uint32_t now = millis();

    if (bmpTempActive_ && static_cast<int32_t>(now - bmpTempUntilMs_) >= 0) {
        bmpTempActive_ = false;
    }
    if (qmiTempActive_ && static_cast<int32_t>(now - qmiTempUntilMs_) >= 0) {
        qmiTempActive_ = false;
    }

    bool wantBmp = data_.bmpReady && ((bmpClients_ != 0) || bmpTempActive_);
    bool wantQmi = data_.qmiReady && ((qmiClients_ != 0) || qmiTempActive_);

    bool bmpJustWoke = false;
    if (wantBmp && !bmpActive_) {
        wakeBmp280();
        bmpJustWoke = true;
    } else if (!wantBmp && bmpActive_) {
        sleepBmp280();
    }

    bool qmiJustWoke = false;
    if (wantQmi && !qmiActive_) {
        wakeQmi8658();
        qmiJustWoke = true;
    } else if (!wantQmi && qmiActive_) {
        sleepQmi8658();
    }

    if (!bmpActive_ && !qmiActive_) return;

    // BMP280: unchanged 1 Hz forced sampling cadence
    if (bmpActive_ && (bmpJustWoke || (now - lastBmpReadMs_) >= READ_INTERVAL_MS)) {
        lastBmpReadMs_ = now;
        if (readBmp280Forced()) {
            dataUpdated_ = true;
            lastSlowNotifyMs_ = now;
        }
    }

    // QMI8658C: 25 Hz only while CLIENT_PET holds QMI; 1 Hz for all other clients
    const uint32_t qmiInterval = currentQmiIntervalMs();
    if (qmiActive_ && (qmiJustWoke || (now - lastQmiReadMs_) >= qmiInterval)) {
        lastQmiReadMs_ = now;
        if (readQmi8658()) {
            qmiUpdated_ = true;
            // Preserve 1 Hz dataUpdated_ cadence so existing UI Sensors screen is never flooded
            if (qmiJustWoke || (now - lastSlowNotifyMs_) >= READ_INTERVAL_MS) {
                dataUpdated_ = true;
                lastSlowNotifyMs_ = now;
            }
        }
    }
}
