#pragma once

#include <Arduino.h>
#include <stdint.h>

enum class PowerOffReason : uint8_t {
    NONE = 0,
    USER_MENU,
    SERIAL_CLI,
    AUTO_IDLE,
    LOW_BATTERY
};

enum class BootWakeKind : uint8_t {
    POWER_ON = 0,
    DEEP_SLEEP_BUTTON,
    DEEP_SLEEP_OTHER,
    SOFTWARE_RESET,
    ABNORMAL_RESET
};

struct DeepSleepBootInfo {
    BootWakeKind   wakeKind       = BootWakeKind::POWER_ON;
    bool           journalValid   = false;
    bool           holdsReleased  = false;
    bool           waitedBtnRel   = false;
    uint32_t       powerOffCount  = 0;
    PowerOffReason lastReason     = PowerOffReason::NONE;
    bool           wasOnBattery   = false;
    int8_t         sleepPct       = -1;
    uint16_t       sleepMv        = 0;
    int64_t        sleepEpoch     = 0;
    int64_t        wakeEpoch      = 0;
};

class DeepSleepManager {
public:
    // Must be called at the very start of setup(), before Display/I2C/Haptic/Input init.
    // Releases any RTC GPIO pad holds, validates the RTC journal, classifies wake cause,
    // and waits for ENC_SW (GPIO16) release if the button is still held on Deep Sleep wake.
    static DeepSleepBootInfo earlyBootRecovery();

    // Wait until ENC_SW (GPIO16) stays HIGH continuously for quietMs (bounded by maxWaitMs).
    static bool waitButtonReleased(uint32_t quietMs = 150, uint32_t maxWaitMs = 5000);

    // Final stage of Deep Sleep Power Off (never returns on ESP32-S3 hardware).
    // Assumes all network services, tasks, peripherals, SPI/I2C lines, and sensors
    // have already been shut down safely by the caller.
    [[noreturn]] static void enterDeepSleep(PowerOffReason reason, bool onBattery,
                                            int8_t sleepPct = -1, uint16_t sleepMv = 0,
                                            int64_t sleepEpoch = 0);

    static const char* wakeKindLabel(BootWakeKind kind);
    static const char* reasonLabel(PowerOffReason reason);
    static const DeepSleepBootInfo& bootInfo() { return s_bootInfo_; }

private:
    static DeepSleepBootInfo s_bootInfo_;
};
