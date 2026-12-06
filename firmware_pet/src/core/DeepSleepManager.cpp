#include "DeepSleepManager.h"
#include "board_pins.h"
#include <esp_sleep.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <string.h>

namespace {
    constexpr uint32_t JOURNAL_MAGIC    = 0x50455431UL; // 'PET1'
    constexpr uint16_t JOURNAL_VERSION  = 1;
    constexpr uint32_t HOLD_OWNER_MAGIC = 0x484F4C44UL; // 'HOLD'

    struct RtcHoldOwner {
        uint32_t magic;
        uint32_t inverse;
    };

    struct RtcPowerOffJournal {
        uint32_t magic;
        uint16_t version;
        uint16_t size;
        uint32_t checksum;
        uint32_t powerOffCount;
        uint8_t  reason;
        uint8_t  reserved[3];
    };

    RTC_NOINIT_ATTR RtcHoldOwner       s_holdOwner;
    RTC_NOINIT_ATTR RtcPowerOffJournal s_journal;

    uint32_t fnv1a32(const uint8_t* data, size_t len) {
        uint32_t h = 2166136261UL;
        for (size_t i = 0; i < len; ++i) {
            h ^= data[i];
            h *= 16777619UL;
        }
        return h;
    }

    uint32_t computeJournalChecksum(const RtcPowerOffJournal& j) {
        const uint8_t* base = reinterpret_cast<const uint8_t*>(&j.powerOffCount);
        size_t len = sizeof(RtcPowerOffJournal) - offsetof(RtcPowerOffJournal, powerOffCount);
        return fnv1a32(base, len);
    }

    bool holdOwnerValid() {
        return (s_holdOwner.magic == HOLD_OWNER_MAGIC) &&
               (s_holdOwner.inverse == ~HOLD_OWNER_MAGIC);
    }

    void markHoldOwner() {
        s_holdOwner.inverse = ~HOLD_OWNER_MAGIC;
        s_holdOwner.magic = HOLD_OWNER_MAGIC;
        __sync_synchronize();
    }

    void clearHoldOwner() {
        __sync_synchronize();
        s_holdOwner.magic = 0;
        s_holdOwner.inverse = 0;
    }

    bool validateJournal(const RtcPowerOffJournal& j) {
        if (j.magic != JOURNAL_MAGIC) return false;
        if (j.version != JOURNAL_VERSION) return false;
        if (j.size != sizeof(RtcPowerOffJournal)) return false;
        if (j.reason > static_cast<uint8_t>(PowerOffReason::AUTO_IDLE)) return false;
        return j.checksum == computeJournalChecksum(j);
    }

    void saveJournal(uint32_t count, PowerOffReason reason) {
        s_journal.magic = 0;
        __sync_synchronize();

        RtcPowerOffJournal next;
        memset(&next, 0, sizeof(next));
        next.version       = JOURNAL_VERSION;
        next.size          = sizeof(RtcPowerOffJournal);
        next.powerOffCount = count;
        next.reason        = static_cast<uint8_t>(reason);
        next.checksum      = computeJournalChecksum(next);

        s_journal.version       = next.version;
        s_journal.size          = next.size;
        s_journal.checksum      = next.checksum;
        s_journal.powerOffCount = next.powerOffCount;
        s_journal.reason        = next.reason;
        s_journal.reserved[0]   = 0;
        s_journal.reserved[1]   = 0;
        s_journal.reserved[2]   = 0;
        __sync_synchronize();

        s_journal.magic = JOURNAL_MAGIC;
        __sync_synchronize();
    }

    void releaseDeepSleepHolds() {
        const gpio_num_t heldPins[] = {
            static_cast<gpio_num_t>(BoardPins::PIN_TFT_I2C_POWER),
            static_cast<gpio_num_t>(BoardPins::VIB_IN)
        };
        for (gpio_num_t pin : heldPins) {
            gpio_hold_dis(pin);
            rtc_gpio_pulldown_dis(pin);
            rtc_gpio_pullup_dis(pin);
            rtc_gpio_deinit(pin);
        }
        gpio_deep_sleep_hold_dis();

        const gpio_num_t swPin = static_cast<gpio_num_t>(BoardPins::ENC_SW);
        rtc_gpio_pullup_dis(swPin);
        rtc_gpio_pulldown_dis(swPin);
        rtc_gpio_deinit(swPin);

        clearHoldOwner();
    }
}

DeepSleepBootInfo DeepSleepManager::s_bootInfo_;

bool DeepSleepManager::waitButtonReleased(uint32_t quietMs, uint32_t maxWaitMs) {
    pinMode(BoardPins::ENC_SW, INPUT_PULLUP);
    uint32_t startMs = millis();
    uint32_t highSinceMs = 0;

    while ((millis() - startMs) < maxWaitMs) {
        if (digitalRead(BoardPins::ENC_SW) == HIGH) {
            if (highSinceMs == 0) {
                highSinceMs = millis();
            } else if ((millis() - highSinceMs) >= quietMs) {
                return true;
            }
        } else {
            highSinceMs = 0;
        }
        delay(10);
    }
    return (digitalRead(BoardPins::ENC_SW) == HIGH);
}

DeepSleepBootInfo DeepSleepManager::earlyBootRecovery() {
    DeepSleepBootInfo info;
    esp_reset_reason_t rst = esp_reset_reason();
    esp_sleep_wakeup_cause_t wake = esp_sleep_get_wakeup_cause();

    if (holdOwnerValid() || rst == ESP_RST_DEEPSLEEP) {
        releaseDeepSleepHolds();
        info.holdsReleased = true;
    }

    if (validateJournal(s_journal)) {
        info.journalValid  = true;
        info.powerOffCount = s_journal.powerOffCount;
        info.lastReason    = static_cast<PowerOffReason>(s_journal.reason);
    }

    if (rst == ESP_RST_DEEPSLEEP) {
        info.wakeKind = (wake == ESP_SLEEP_WAKEUP_EXT1)
                        ? BootWakeKind::DEEP_SLEEP_BUTTON
                        : BootWakeKind::DEEP_SLEEP_OTHER;

        pinMode(BoardPins::ENC_SW, INPUT_PULLUP);
        if (digitalRead(BoardPins::ENC_SW) == LOW) {
            waitButtonReleased(120, 5000);
            info.waitedBtnRel = true;
        }
    } else if (rst == ESP_RST_POWERON) {
        info.wakeKind = BootWakeKind::POWER_ON;
    } else if (rst == ESP_RST_SW) {
        info.wakeKind = BootWakeKind::SOFTWARE_RESET;
    } else {
        info.wakeKind = BootWakeKind::ABNORMAL_RESET;
    }

    s_bootInfo_ = info;
    return info;
}

[[noreturn]] void DeepSleepManager::enterDeepSleep(PowerOffReason reason) {
    waitButtonReleased(150, 5000);

    uint32_t nextCount = validateJournal(s_journal) ? (s_journal.powerOffCount + 1) : 1;
    saveJournal(nextCount, reason);
    markHoldOwner();

    const gpio_num_t pwrPin = static_cast<gpio_num_t>(BoardPins::PIN_TFT_I2C_POWER);
    rtc_gpio_init(pwrPin);
    rtc_gpio_set_direction(pwrPin, RTC_GPIO_MODE_OUTPUT_ONLY);
    rtc_gpio_set_level(pwrPin, 0);
    rtc_gpio_pullup_dis(pwrPin);
    rtc_gpio_pulldown_en(pwrPin);
    gpio_hold_en(pwrPin);

    const gpio_num_t vibPin = static_cast<gpio_num_t>(BoardPins::VIB_IN);
    rtc_gpio_init(vibPin);
    rtc_gpio_set_direction(vibPin, RTC_GPIO_MODE_OUTPUT_ONLY);
    rtc_gpio_set_level(vibPin, 0);
    rtc_gpio_pullup_dis(vibPin);
    rtc_gpio_pulldown_en(vibPin);
    gpio_hold_en(vibPin);

    gpio_deep_sleep_hold_en();

    const gpio_num_t swPin = static_cast<gpio_num_t>(BoardPins::ENC_SW);
    rtc_gpio_init(swPin);
    rtc_gpio_set_direction(swPin, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pulldown_dis(swPin);
    rtc_gpio_pullup_en(swPin);

    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
    esp_sleep_enable_ext1_wakeup_io(1ULL << swPin, ESP_EXT1_WAKEUP_ANY_LOW);

    Serial.printf("[DEEPSLEEP] Sleeping (#%lu, reason=%s, wake=EXT1_LOW GPIO%d)\n",
                  static_cast<unsigned long>(nextCount), reasonLabel(reason), BoardPins::ENC_SW);
    Serial.flush();
    delay(20);

    esp_deep_sleep_start();
    for (;;) {
        delay(1000);
    }
}

const char* DeepSleepManager::wakeKindLabel(BootWakeKind kind) {
    switch (kind) {
        case BootWakeKind::POWER_ON:          return "POWER_ON";
        case BootWakeKind::DEEP_SLEEP_BUTTON: return "DEEP_SLEEP_EXT1_GPIO16";
        case BootWakeKind::DEEP_SLEEP_OTHER:  return "DEEP_SLEEP_OTHER";
        case BootWakeKind::SOFTWARE_RESET:    return "SOFTWARE_RESET";
        case BootWakeKind::ABNORMAL_RESET:    return "ABNORMAL_RESET";
        default:                              return "UNKNOWN";
    }
}

const char* DeepSleepManager::reasonLabel(PowerOffReason reason) {
    switch (reason) {
        case PowerOffReason::USER_MENU:  return "USER_MENU";
        case PowerOffReason::SERIAL_CLI: return "SERIAL_CLI";
        case PowerOffReason::AUTO_IDLE:  return "AUTO_IDLE";
        default:                         return "NONE";
    }
}
