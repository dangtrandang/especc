#include "PowerManager.h"
#include "board_pins.h"
#include <Wire.h>
#include <stdio.h>

namespace {
    constexpr uint8_t MAX17048_ADDR = 0x36;
}

bool PowerManager::begin() {
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
    hasMax17048_ = probeI2cFuelGauge();
    if (!hasMax17048_) {
        setBatteryAdcPin(BoardPins::PIN_BAT_ADC, BoardPins::BAT_DIVIDER_RATIO);
    }
    return true;
}

bool PowerManager::probeI2cFuelGauge() {
    Wire.beginTransmission(MAX17048_ADDR);
    return (Wire.endTransmission() == 0);
}

bool PowerManager::readMax17048(float& outV, int8_t& outPct) const {
    Wire.beginTransmission(MAX17048_ADDR);
    Wire.write(0x02); // VCELL
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(static_cast<int>(MAX17048_ADDR), 4, 1) != 4) return false;
    uint16_t vRaw = (static_cast<uint16_t>(Wire.read()) << 8) | Wire.read();
    uint16_t sRaw = (static_cast<uint16_t>(Wire.read()) << 8) | Wire.read();
    outV = vRaw * 78.125e-6f;
    float pct = sRaw / 256.0f;
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    outPct = static_cast<int8_t>(pct + 0.5f);
    return true;
}

int8_t PowerManager::voltageToPercent(float v) {
    // LiPo 1S discharge curve approximation (3.30V = 0%, 4.20V = 100%)
    if (v <= 3.30f) return 0;
    if (v >= 4.20f) return 100;
    float pct = (v - 3.30f) / (4.20f - 3.30f) * 100.0f;
    return static_cast<int8_t>(pct + 0.5f);
}

void PowerManager::setBatteryAdcPin(int gpioPin, float dividerRatio) {
    // Only allow safe ADC1 pins on ESP32-S3 (GPIO 1..10, excluding 3=strapping, 7=TFT_CS)
    if (gpioPin >= 1 && gpioPin <= 10 && gpioPin != 3 && gpioPin != 7 && dividerRatio > 0.5f) {
        batAdcPin_ = gpioPin;
        dividerRatio_ = dividerRatio;
        pinMode(batAdcPin_, INPUT);
        Serial.printf("[POWER] Battery ADC bound to GPIO%d (ratio=%.2f)\n", batAdcPin_, dividerRatio_);
    } else {
        batAdcPin_ = -1;
        Serial.println("[POWER] Battery ADC disabled.");
    }
}

void PowerManager::scanBatteryHardware() {
    hasMax17048_ = probeI2cFuelGauge();
    Serial.println("[POWER] Scanning battery monitor hardware...");
    Serial.printf("  I2C MAX17048 (0x36): %s\n", hasMax17048_ ? "DETECTED" : "NOT FOUND");

    // Read-only ADC1 probe on free GPIOs (skip GPIO3=strapping, GPIO7=TFT_CS)
    static const int ADC1_PINS[] = {1, 2, 4, 5, 6, 8, 9, 10};
    for (int p : ADC1_PINS) {
        pinMode(p, INPUT);
        delay(2);
        uint32_t sum = 0;
        for (int k = 0; k < 8; ++k) {
            sum += analogReadMilliVolts(p);
            delay(1);
        }
        uint32_t mv = sum / 8;
        // Also check pull-down response to distinguish floating pin from real resistor divider
        pinMode(p, INPUT_PULLDOWN);
        delay(2);
        uint32_t mvPd = analogReadMilliVolts(p);
        pinMode(p, INPUT);
        Serial.printf("  ADC1 GPIO%-2d: FLOAT=%4lumV | PULLDOWN=%4lumV\n",
                      p, static_cast<unsigned long>(mv), static_cast<unsigned long>(mvPd));
    }
}

PowerStatus PowerManager::readStatus() const {
    PowerStatus st;
    st.hasBatteryMonitor = false;
    st.batteryVoltage = NAN;
    st.batteryPercent = -1;
    st.sourceLabel = "PWR";
    st.adcPin = batAdcPin_;

    if (hasMax17048_) {
        float v = NAN;
        int8_t pct = -1;
        if (readMax17048(v, pct)) {
            st.hasBatteryMonitor = true;
            st.batteryVoltage = v;
            st.batteryPercent = pct;
            st.sourceLabel = "BAT";
            return st;
        }
    }

    if (batAdcPin_ >= 0) {
        uint32_t sum = 0;
        for (int k = 0; k < 8; ++k) sum += analogReadMilliVolts(batAdcPin_);
        float v = (static_cast<float>(sum) / 8000.0f) * dividerRatio_;
        if (v >= 2.5f && v <= 4.5f) {
            st.hasBatteryMonitor = true;
            st.batteryVoltage = v;
            st.batteryPercent = voltageToPercent(v);
            st.sourceLabel = "BAT";
            return st;
        }
    }

    // No verified battery sense hardware -> never fake percentage
    st.sourceLabel = "USB";
    st.batteryPercent = -1;
    return st;
}

void PowerManager::formatShort(char* buf, size_t len) const {
    PowerStatus st = readStatus();
    if (!st.hasBatteryMonitor || st.batteryPercent < 0) {
        snprintf(buf, len, "%s / --%%", st.sourceLabel);
    } else {
        snprintf(buf, len, "%s %d%%", st.sourceLabel, st.batteryPercent);
    }
}
