#pragma once

#include <stdint.h>
#include "core/DeepSleepManager.h"
#include "pet/PetModel.h"

struct PetRestoreInfo {
    bool     restoredFromRtc = false;
    bool     restoredFromNvs = false;
    uint32_t offlineSecRaw   = 0;
    uint32_t offlineSecUsed  = 0; // clamped to MAX_OFFLINE_SEC
    uint32_t nvsSaveCount    = 0;
};

class PetStorage {
public:
    static constexpr uint32_t NVS_DEBOUNCE_MS      = 60000UL;   // 60s after interaction
    static constexpr uint32_t NVS_PERIODIC_MS      = 900000UL;  // 15 min periodic checkpoint
    static constexpr uint32_t MAX_OFFLINE_SEC      = 86400UL;   // Clamp offline catch-up at 24h

    // Restores pet state from RTC journal (if waking from Deep Sleep) or NVS,
    // preserves RTC clock across Deep Sleep, and applies bounded offline delta.
    PetRestoreInfo beginAndRestore(PetModel& model, const DeepSleepBootInfo& boot);

    // Mark state dirty after user actions or significant stat changes
    void markDirty(uint32_t nowMs);

    // Periodic debounced NVS save check (safe to call every loop)
    bool update(const PetModel& model, uint32_t nowMs);

    // Commit both RTC snapshot and NVS (skips NVS Flash write if stats unchanged)
    bool saveBeforeDeepSleep(const PetModel& model);

    // Force immediate NVS save (e.g. CLI test)
    bool forceSaveNvs(const PetModel& model);

    // Wipe NVS + RTC snapshot (reset pet to defaults on next boot)
    void clearAll();

    uint32_t nvsSaveCount() const { return nvsSaveCount_; }
    const PetRestoreInfo& lastRestore() const { return lastRestore_; }

    static int64_t currentEpochSec();

private:
    bool stateChangedFromLastNvs(const PetModel::PersistedState& st) const;
    bool writeNvsSnapshot(const PetModel::PersistedState& st, int64_t epochSec);
    void writeRtcSnapshot(const PetModel::PersistedState& st, int64_t epochSec);

    bool     dirty_               = false;
    uint32_t lastDirtyMs_         = 0;
    uint32_t lastNvsWriteMs_      = 0;
    uint32_t nvsSaveCount_        = 0;
    bool     hasLastNvsState_     = false;
    PetModel::PersistedState lastNvsState_ = {};
    PetRestoreInfo           lastRestore_  = {};
};
