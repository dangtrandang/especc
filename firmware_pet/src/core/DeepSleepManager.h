#pragma once

#include <Arduino.h>
#include <stdint.h>

enum class PowerOffReason : uint8_t {
    NONE = 0,
    USER_MENU,
    SERIAL_CLI,
    AUTO_IDLE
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
};

class DeepSleepManager {
public:
    // Must be called at the very start of setup(), before Display/I2C/Haptic/Input init.
    static DeepSleepBootInfo earlyBootRecovery();

    static bool waitButtonReleased(uint32_t quietMs = 150, uint32_t maxWaitMs = 5000);

    // Final stage of Deep Sleep (never returns on hardware).
    [[noreturn]] static void enterDeepSleep(PowerOffReason reason);

    static const char* wakeKindLabel(BootWakeKind kind);
    static const char* reasonLabel(PowerOffReason reason);
    static const DeepSleepBootInfo& bootInfo() { return s_bootInfo_; }

private:
    static DeepSleepBootInfo s_bootInfo_;
};
