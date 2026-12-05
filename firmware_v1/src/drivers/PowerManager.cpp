#include "PowerManager.h"
#include "board_pins.h"
#include <Wire.h>
#include <stdio.h>
#include <soc/usb_serial_jtag_reg.h>

namespace {
    constexpr uint8_t MAX17048_ADDR = 0x36;

    uint32_t readUsbSofFrame() {
        return REG_GET_FIELD(USB_SERIAL_JTAG_FRAM_NUM_REG, USB_SERIAL_JTAG_SOF_FRAME_INDEX);
    }
}

bool PowerManager::begin() {
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);
    hasMax17048_ = probeI2cFuelGauge();
    if (!hasMax17048_) {
        setBatteryAdcPin(BoardPins::PIN_BAT_ADC, BoardPins::BAT_DIVIDER_RATIO);
    }
    lastSofNum_ = readUsbSofFrame();
    lastSofCheckMs_ = millis();
    usbConnected_ = (lastSofNum_ != 0);
    return true;
}

void PowerManager::update() {
    uint32_t now = millis();
    if ((now - lastSofCheckMs_) < 500) return;
    lastSofCheckMs_ = now;

    uint32_t curSof = readUsbSofFrame();
    // USB host sends SOF every 1ms; if frame index advanced, USB-C is actively connected
    usbConnected_ = (curSof != lastSofNum_);
    lastSofNum_ = curSof;
}

bool PowerManager::probeI2cFuelGauge() {
    Wire.beginTransmission(MAX17048_ADDR);
    return (Wire.endTransmission() == 0);
}

bool PowerManager::readMax17048(float& outV, int8_t& outPct) const {
    Wire.beginTransmission(MAX17048_ADDR);
    Wire.write(0x02);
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
    if (v <= 3.30f) return 0;
    if (v >= 4.20f) return 100;
    float pct = (v - 3.30f) / (4.20f - 3.30f) * 100.0f;
    return static_cast<int8_t>(pct + 0.5f);
}

void PowerManager::setBatteryAdcPin(int gpioPin, float dividerRatio) {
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
    Serial.printf("  I2C MAX17048 (0x36): %s | USB-C SOF active: %s\n",
                  hasMax17048_ ? "DETECTED" : "NOT FOUND",
                  usbConnected_ ? "YES" : "NO");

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
    st.usbConnected = usbConnected_;
    st.charging = false;
    st.batteryVoltage = NAN;
    st.batteryPercent = -1;
    st.sourceLabel = usbConnected_ ? "USB" : "BAT";
    st.chargeState = usbConnected_ ? "USB" : "BATTERY";
    st.adcPin = batAdcPin_;

    if (hasMax17048_) {
        float v = NAN;
        int8_t pct = -1;
        if (readMax17048(v, pct)) {
            st.hasBatteryMonitor = true;
            st.batteryVoltage = v;
            st.batteryPercent = pct;
        }
    } else if (batAdcPin_ >= 0) {
        uint32_t sum = 0;
        for (int k = 0; k < 16; ++k) sum += analogReadMilliVolts(batAdcPin_);
        float v = (static_cast<float>(sum) / 16000.0f) * dividerRatio_;
        if (v >= 2.5f && v <= 4.5f) {
            st.hasBatteryMonitor = true;
            st.batteryVoltage = v;
            st.batteryPercent = voltageToPercent(v);
        }
    }

    if (st.hasBatteryMonitor) {
        if (usbConnected_) {
            if (st.batteryVoltage >= 4.19f) {
                st.charging = false;
                st.sourceLabel = "FULL";
                st.chargeState = "FULL";
            } else {
                st.charging = true;
                st.sourceLabel = "CHG";
                st.chargeState = "CHARGING";
            }
        } else {
            st.charging = false;
            st.sourceLabel = "BAT";
            st.chargeState = "BATTERY";
        }
    }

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
