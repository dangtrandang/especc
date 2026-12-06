#pragma once

#include <stdint.h>
#include "core/DeepSleepManager.h"
#include "PetModel.h"

struct PetRestoreInfo {
    bool     restoredFromRtc = false;
    bool     restoredFromNvs = false;
    uint32_t offlineSecRaw   = 0;
    uint32_t offlineSecUsed  = 0;
    uint32_t nvsSaveCount    = 0;
};

class PetStorage {
public:
    static constexpr uint32_t NVS_DEBOUNCE_MS    = 60000UL;   // 60s debounce after interaction
    static constexpr uint32_t NVS_MAX_BACKOFF_MS = 300000UL;  // 5 min cap on NVS write failure retry
    static constexpr uint32_t NVS_PERIODIC_MS    = 900000UL;  // 15 min periodic checkpoint
    static constexpr uint32_t MAX_OFFLINE_SEC    = 86400UL;   // Clamp offline catch-up at 24h
    static constexpr int64_t  MIN_VALID_EPOCH    = 1700000000LL; // >= 2023-11-14 (reject unset 1970 clock)

    // IMPORTANT: In firmware_v1, call this BEFORE ClockManager::begin() so RTC
    // gettimeofday() preserved across Deep Sleep can be read before ClockManager
    // resets system time. Never calls settimeofday() itself.
    PetRestoreInfo beginAndRestore(PetModel& model, const DeepSleepBootInfo& boot);

    void markDirty(uint32_t nowMs);
    bool update(const PetModel& model, uint32_t nowMs);
    bool saveBeforeDeepSleep(const PetModel& model);
    bool forceSaveNvs(const PetModel& model);
    void clearAll();

    uint32_t nvsSaveCount() const { return nvsSaveCount_; }
    const PetRestoreInfo& lastRestore() const { return lastRestore_; }

    static int64_t currentEpochSec();

private:
    bool stateChangedFromLastNvs(const PetModel::PersistedState& st) const;
    bool writeNvsSnapshot(const PetModel::PersistedState& st, int64_t epochSec);
    void writeRtcSnapshot(const PetModel::PersistedState& st, int64_t epochSec);

    bool     dirty_           = false;
    uint32_t lastDirtyMs_     = 0;
    uint32_t lastNvsWriteMs_  = 0;
    uint32_t retryBackoffMs_  = NVS_DEBOUNCE_MS;
    uint32_t nvsSaveCount_    = 0;
    bool     hasLastNvsState_ = false;
    PetModel::PersistedState lastNvsState_ = {};
    PetRestoreInfo           lastRestore_  = {};
};
