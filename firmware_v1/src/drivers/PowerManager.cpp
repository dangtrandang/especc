#include "PowerManager.h"
#include "board_pins.h"
#include <Wire.h>
#include <stdio.h>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <soc/usb_serial_jtag_reg.h>
#if defined(CONFIG_PM_ENABLE)
#include <esp_pm.h>
#endif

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
    powerMode_ = usbConnected_ ? PowerMode::USB_MODE : PowerMode::BATTERY_MODE;
#if defined(CONFIG_PM_ENABLE)
    esp_err_t lockErr = esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "app_no_ls", &noLightSleepLock_);
    if (lockErr == ESP_OK && noLightSleepLock_ != nullptr) {
        esp_pm_lock_acquire(noLightSleepLock_);
        noLightSleepHeld_ = true;
    } else {
        Serial.printf("[POWER] esp_pm_lock_create(NO_LIGHT_SLEEP) failed: %s\n", esp_err_to_name(lockErr));
    }

    esp_pm_config_t pmCfg = {};
    pmCfg.max_freq_mhz       = 240;
    pmCfg.min_freq_mhz       = 80;
    pmCfg.light_sleep_enable = (noLightSleepLock_ != nullptr); // Stage C: enable Auto Light Sleep only if lock exists
    esp_err_t pmErr = esp_pm_configure(&pmCfg);
    lightSleepConfigured_ = (pmErr == ESP_OK && pmCfg.light_sleep_enable);
    Serial.printf("[POWER] esp_pm_configure(240/80MHz, light_sleep=%s) -> %s (lock=%s)\n",
                  pmCfg.light_sleep_enable ? "true" : "false",
                  esp_err_to_name(pmErr),
                  noLightSleepHeld_ ? "HELD" : "NONE");
#endif
    appliedCpuMhz_ = getCpuFrequencyMhz();
    return true;
}

void PowerManager::update() {
    uint32_t now = millis();

    if (remoteTempActive_ && static_cast<int32_t>(now - remoteTempUntil_) >= 0) {
        remoteTempActive_ = false;
        Serial.println("[POWER] Manual Web/OTA 5-min window expired -> OFF.");
    }

    bool pauseCpuLoad = (powerMode_ == PowerMode::BATTERY_MODE) &&
                        (sysState_ == SystemPowerState::SCREEN_OFF) &&
                        !remoteTempActive_;
    if (pauseCpuLoad) {
        if (!cpuLoadPaused_) {
            cpuLoadPaused_ = true;
            hasPrevCpuSample_ = false;
            cpuLoad0_ = -1;
            cpuLoad1_ = -1;
        }
    } else {
        if (cpuLoadPaused_) {
            // Immediately capture a fresh baseline upon wake, USB_MODE, or Web UI enable
            cpuLoadPaused_ = false;
            lastCpuSampleMs_ = now;
            updateCpuLoad();
        } else if ((now - lastCpuSampleMs_) >= 2000) {
            lastCpuSampleMs_ = now;
            updateCpuLoad();
        }
    }

    if ((now - lastSofCheckMs_) < 500) return;
    lastSofCheckMs_ = now;

    uint32_t curSof = readUsbSofFrame();
    // USB host sends SOF every 1ms; if frame index advanced, USB-C is actively connected
    bool rawUsb = (curSof != lastSofNum_);
    lastSofNum_ = curSof;
    usbConnected_ = rawUsb;

    // Debounce PowerMode transition (3 consecutive 500ms samples = 1.5s)
    PowerMode targetMode = rawUsb ? PowerMode::USB_MODE : PowerMode::BATTERY_MODE;
    if (targetMode != powerMode_) {
        usbDebounceCnt_++;
        if (usbDebounceCnt_ >= 3) {
            powerMode_ = targetMode;
            usbDebounceCnt_ = 0;
            Serial.printf("[POWER] Switched to %s\n", modeLabel());
        }
    } else {
        usbDebounceCnt_ = 0;
    }
}

void PowerManager::applyCpuFrequency(uint32_t targetMhz) {
    if (targetMhz < 80) targetMhz = 80; // Never drop below 80MHz (Wi-Fi & BLE require APB >= 80MHz)
    if (appliedCpuMhz_ == targetMhz) return;
#if defined(CONFIG_PM_ENABLE)
    esp_pm_config_t pmCfg = {};
    pmCfg.max_freq_mhz       = static_cast<int>(targetMhz);
    pmCfg.min_freq_mhz       = 80;
    pmCfg.light_sleep_enable = lightSleepConfigured_; // Gated by noLightSleepLock_
    esp_err_t err = esp_pm_configure(&pmCfg);
    if (err == ESP_OK) {
        appliedCpuMhz_ = targetMhz;
        Serial.printf("[POWER] PM DFS max=%luMHz min=80MHz light_sleep=%s (%s/%s)\n",
                      static_cast<unsigned long>(appliedCpuMhz_),
                      pmCfg.light_sleep_enable ? "true" : "false",
                      modeLabel(), stateLabel());
    } else {
        Serial.printf("[POWER] esp_pm_configure(%lu/80MHz) failed: %s\n",
                      static_cast<unsigned long>(targetMhz), esp_err_to_name(err));
    }
#else
    if (setCpuFrequencyMhz(targetMhz)) {
        appliedCpuMhz_ = getCpuFrequencyMhz();
        Serial.printf("[POWER] CPU frequency set to %lu MHz (%s/%s)\n",
                      static_cast<unsigned long>(appliedCpuMhz_), modeLabel(), stateLabel());
    }
#endif
}

void PowerManager::setLightSleepAllowed(bool allowed) {
    if (allowed == lightSleepAllowed_) return;
    lightSleepAllowed_ = allowed;
#if defined(CONFIG_PM_ENABLE)
    if (!lightSleepConfigured_ || noLightSleepLock_ == nullptr) return;
    if (allowed) {
        if (noLightSleepHeld_) {
            esp_pm_lock_release(noLightSleepLock_);
            noLightSleepHeld_ = false;
            Serial.println("[POWER] Automatic Light Sleep ALLOWED (NO_LIGHT_SLEEP lock released)");
        }
    } else {
        if (!noLightSleepHeld_) {
            esp_pm_lock_acquire(noLightSleepLock_);
            noLightSleepHeld_ = true;
            Serial.println("[POWER] Automatic Light Sleep BLOCKED (NO_LIGHT_SLEEP lock acquired)");
        }
    }
#endif
}

void PowerManager::syncSystemState(bool screenAsleep, bool screenDimmed) {
    if (screenAsleep) {
        sysState_ = SystemPowerState::SCREEN_OFF;
    } else if (screenDimmed) {
        sysState_ = SystemPowerState::DIM;
    } else {
        sysState_ = SystemPowerState::ACTIVE;
    }

    // Phase A2 CPU policy:
    // - USB_MODE: 240 MHz
    // - BATTERY_MODE + SCREEN_OFF: 80 MHz (APB stays 80 MHz -> Wi-Fi/BLE/LEDC/SysTimer safe)
    // - BATTERY_MODE + ACTIVE/DIM: 160 MHz (restored immediately on wake)
    uint32_t targetMhz = 240;
    if (powerMode_ == PowerMode::BATTERY_MODE) {
        targetMhz = (sysState_ == SystemPowerState::SCREEN_OFF) ? 80 : 160;
    }
    applyCpuFrequency(targetMhz);
}

uint32_t PowerManager::loopDelayMs() const {
    if (powerMode_ == PowerMode::USB_MODE) return 2;
    switch (sysState_) {
        case SystemPowerState::ACTIVE:     return 2;
        case SystemPowerState::DIM:        return 10;
        case SystemPowerState::SCREEN_OFF: return remoteTempActive_ ? 10 : 250;
        default:                           return 2;
    }
}

uint32_t PowerManager::currentCpuMhz() const {
    return getCpuFrequencyMhz();
}

int8_t PowerManager::cpuLoadAvg() const {
    if (cpuLoad0_ < 0 || cpuLoad1_ < 0) return -1;
    return static_cast<int8_t>((static_cast<int>(cpuLoad0_) + static_cast<int>(cpuLoad1_) + 1) / 2);
}

void PowerManager::updateCpuLoad() {
#if defined(configGENERATE_RUN_TIME_STATS) && (configGENERATE_RUN_TIME_STATS == 1)
    UBaseType_t nTasks = uxTaskGetNumberOfTasks();
    if (nTasks == 0 || nTasks > 48) return;

    TaskStatus_t* arr = static_cast<TaskStatus_t*>(malloc(nTasks * sizeof(TaskStatus_t)));
    if (!arr) return;

    uint32_t totalRunTime = 0;
    UBaseType_t got = uxTaskGetSystemState(arr, nTasks, &totalRunTime);
    uint32_t idle0 = 0;
    uint32_t idle1 = 0;
    bool found0 = false;
    bool found1 = false;

    for (UBaseType_t i = 0; i < got; ++i) {
        const char* nm = arr[i].pcTaskName;
        if (nm && strcmp(nm, "IDLE0") == 0) {
            idle0 = arr[i].ulRunTimeCounter;
            found0 = true;
        } else if (nm && strcmp(nm, "IDLE1") == 0) {
            idle1 = arr[i].ulRunTimeCounter;
            found1 = true;
        }
    }
    free(arr);

    if (!found0 || !found1) return;

    if (hasPrevCpuSample_) {
        uint32_t dTotal = totalRunTime - prevTotalRunTime_;
        if (dTotal > 0) {
            uint32_t dIdle0 = idle0 - prevIdle0Time_;
            uint32_t dIdle1 = idle1 - prevIdle1Time_;
            int l0 = 100 - static_cast<int>((static_cast<uint64_t>(dIdle0) * 100ULL) / dTotal);
            int l1 = 100 - static_cast<int>((static_cast<uint64_t>(dIdle1) * 100ULL) / dTotal);
            if (l0 < 0) l0 = 0;
            if (l0 > 100) l0 = 100;
            if (l1 < 0) l1 = 0;
            if (l1 > 100) l1 = 100;
            cpuLoad0_ = static_cast<int8_t>(l0);
            cpuLoad1_ = static_cast<int8_t>(l1);
        }
    }

    prevTotalRunTime_ = totalRunTime;
    prevIdle0Time_    = idle0;
    prevIdle1Time_    = idle1;
    hasPrevCpuSample_ = true;
#endif
}

const char* PowerManager::modeLabel() const {
    return (powerMode_ == PowerMode::USB_MODE) ? "USB_MODE" : "BATTERY_MODE";
}

const char* PowerManager::stateLabel() const {
    switch (sysState_) {
        case SystemPowerState::ACTIVE:     return "ACTIVE";
        case SystemPowerState::DIM:        return "DIM";
        case SystemPowerState::SCREEN_OFF: return "SCREEN_OFF";
        default:                           return "ACTIVE";
    }
}

bool PowerManager::allowRemoteServices() const {
    return (powerMode_ == PowerMode::USB_MODE) || remoteTempActive_;
}

void PowerManager::enableRemoteServicesTemp(uint32_t durationMs) {
    if (durationMs == 0) durationMs = REMOTE_TEMP_DEFAULT_MS;
    remoteTempActive_ = true;
    remoteTempUntil_ = millis() + durationMs;
    Serial.printf("[POWER] Manual Web/OTA enabled for %lus (Battery Mode).\n",
                  static_cast<unsigned long>(durationMs / 1000UL));
}

void PowerManager::disableRemoteServicesTemp() {
    remoteTempActive_ = false;
    remoteTempUntil_ = 0;
    Serial.println("[POWER] Manual Web/OTA disabled.");
}

uint32_t PowerManager::remoteTempRemainingSec() const {
    if (!remoteTempActive_) return 0;
    int32_t rem = static_cast<int32_t>(remoteTempUntil_ - millis());
    return (rem > 0) ? static_cast<uint32_t>((rem + 999) / 1000) : 0;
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
    // Nonlinear LiPo 1S discharge curve (more accurate than linear interpolation)
    static constexpr float kVolt[] = {3.30f, 3.68f, 3.73f, 3.76f, 3.79f, 3.82f, 3.87f, 3.95f, 4.02f, 4.11f, 4.20f};
    static constexpr float kPct[]  = {  0.0f,  10.0f, 20.0f, 30.0f, 40.0f, 50.0f, 60.0f, 70.0f, 80.0f, 90.0f, 100.0f};
    if (v <= kVolt[0]) return 0;
    if (v >= kVolt[10]) return 100;
    for (int i = 0; i < 10; ++i) {
        if (v <= kVolt[i + 1]) {
            float t = (v - kVolt[i]) / (kVolt[i + 1] - kVolt[i]);
            float pct = kPct[i] + t * (kPct[i + 1] - kPct[i]);
            return static_cast<int8_t>(pct + 0.5f);
        }
    }
    return 100;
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
