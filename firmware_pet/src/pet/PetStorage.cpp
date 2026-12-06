#include "PetStorage.h"
#include <Arduino.h>
#include <Preferences.h>
#include <sys/time.h>
#include <string.h>

namespace {
    constexpr uint32_t SNAP_MAGIC   = 0x50455453UL; // 'PETS'
    constexpr uint16_t SNAP_VERSION = 1;
    constexpr int64_t  BASE_EPOCH   = 1700000000LL; // Baseline epoch when no RTC time exists yet
    constexpr const char* NVS_NS    = "pet_v1";
    constexpr const char* NVS_KEY   = "snap";

    struct PetSnapshot {
        uint32_t magic;
        uint16_t version;
        uint16_t size;
        uint32_t checksum;
        uint8_t  hunger;
        uint8_t  happiness;
        uint8_t  energy;
        uint8_t  cleanliness;
        uint8_t  affection;
        uint8_t  sleeping;
        uint16_t reserved;
        uint32_t saveCount;
        int64_t  savedEpochSec;
    };

    RTC_NOINIT_ATTR PetSnapshot s_rtcSnap;

    uint32_t fnv1a32(const uint8_t* data, size_t len) {
        uint32_t h = 2166136261UL;
        for (size_t i = 0; i < len; ++i) {
            h ^= data[i];
            h *= 16777619UL;
        }
        return h;
    }

    uint32_t computeChecksum(const PetSnapshot& s) {
        const uint8_t* base = reinterpret_cast<const uint8_t*>(&s.hunger);
        size_t len = sizeof(PetSnapshot) - offsetof(PetSnapshot, hunger);
        return fnv1a32(base, len);
    }

    bool validateSnapshot(const PetSnapshot& s) {
        if (s.magic != SNAP_MAGIC) return false;
        if (s.version != SNAP_VERSION) return false;
        if (s.size != sizeof(PetSnapshot)) return false;
        if (s.hunger > 100 || s.happiness > 100 || s.energy > 100 ||
            s.cleanliness > 100 || s.affection > 100 || s.sleeping > 1) {
            return false;
        }
        return s.checksum == computeChecksum(s);
    }

    PetSnapshot makeSnapshot(const PetModel::PersistedState& st, uint32_t saveCount, int64_t epochSec) {
        PetSnapshot s;
        memset(&s, 0, sizeof(s));
        s.magic         = SNAP_MAGIC;
        s.version       = SNAP_VERSION;
        s.size          = sizeof(PetSnapshot);
        s.hunger        = st.hunger;
        s.happiness     = st.happiness;
        s.energy        = st.energy;
        s.cleanliness   = st.cleanliness;
        s.affection     = st.affection;
        s.sleeping      = st.sleeping ? 1 : 0;
        s.saveCount     = saveCount;
        s.savedEpochSec = epochSec;
        s.checksum      = computeChecksum(s);
        return s;
    }

    bool readNvsSnapshot(PetSnapshot& out) {
        Preferences prefs;
        if (!prefs.begin(NVS_NS, true)) return false;
        size_t len = prefs.getBytesLength(NVS_KEY);
        bool ok = false;
        if (len == sizeof(PetSnapshot)) {
            if (prefs.getBytes(NVS_KEY, &out, sizeof(PetSnapshot)) == sizeof(PetSnapshot)) {
                ok = validateSnapshot(out);
            }
        }
        prefs.end();
        return ok;
    }
}

int64_t PetStorage::currentEpochSec() {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return static_cast<int64_t>(tv.tv_sec);
}

void PetStorage::writeRtcSnapshot(const PetModel::PersistedState& st, int64_t epochSec) {
    // Torn-write protection: clear magic first, commit magic last
    s_rtcSnap.magic = 0;
    __sync_synchronize();

    PetSnapshot next = makeSnapshot(st, nvsSaveCount_, epochSec);
    s_rtcSnap.version       = next.version;
    s_rtcSnap.size          = next.size;
    s_rtcSnap.checksum      = next.checksum;
    s_rtcSnap.hunger        = next.hunger;
    s_rtcSnap.happiness     = next.happiness;
    s_rtcSnap.energy        = next.energy;
    s_rtcSnap.cleanliness   = next.cleanliness;
    s_rtcSnap.affection     = next.affection;
    s_rtcSnap.sleeping      = next.sleeping;
    s_rtcSnap.reserved      = 0;
    s_rtcSnap.saveCount     = next.saveCount;
    s_rtcSnap.savedEpochSec = next.savedEpochSec;
    __sync_synchronize();

    s_rtcSnap.magic = SNAP_MAGIC;
    __sync_synchronize();
}

bool PetStorage::stateChangedFromLastNvs(const PetModel::PersistedState& st) const {
    if (!hasLastNvsState_) return true;
    return st.hunger      != lastNvsState_.hunger ||
           st.happiness   != lastNvsState_.happiness ||
           st.energy      != lastNvsState_.energy ||
           st.cleanliness != lastNvsState_.cleanliness ||
           st.affection   != lastNvsState_.affection ||
           st.sleeping    != lastNvsState_.sleeping;
}

bool PetStorage::writeNvsSnapshot(const PetModel::PersistedState& st, int64_t epochSec) {
    Preferences prefs;
    if (!prefs.begin(NVS_NS, false)) return false;
    PetSnapshot snap = makeSnapshot(st, nvsSaveCount_ + 1, epochSec);
    size_t written = prefs.putBytes(NVS_KEY, &snap, sizeof(PetSnapshot));
    prefs.end();
    if (written == sizeof(PetSnapshot)) {
        nvsSaveCount_++;
        lastNvsState_ = st;
        hasLastNvsState_ = true;
        lastNvsWriteMs_ = millis();
        dirty_ = false;
        return true;
    }
    return false;
}

PetRestoreInfo PetStorage::beginAndRestore(PetModel& model, const DeepSleepBootInfo& boot) {
    PetRestoreInfo info;
    const bool wokeFromDeepSleep =
        (boot.wakeKind == BootWakeKind::DEEP_SLEEP_BUTTON) ||
        (boot.wakeKind == BootWakeKind::DEEP_SLEEP_OTHER);

    // CRITICAL: Never overwrite RTC clock when waking from Deep Sleep!
    // Only seed a baseline epoch on cold power-on when RTC time is uninitialized (< 100000).
    int64_t nowEpoch = currentEpochSec();
    if (!wokeFromDeepSleep && nowEpoch < 100000LL) {
        struct timeval tv;
        tv.tv_sec = static_cast<time_t>(BASE_EPOCH);
        tv.tv_usec = 0;
        settimeofday(&tv, nullptr);
        nowEpoch = BASE_EPOCH;
    }

    PetSnapshot nvsSnap;
    bool nvsOk = readNvsSnapshot(nvsSnap);
    if (nvsOk) {
        nvsSaveCount_ = nvsSnap.saveCount;
        lastNvsState_ = {
            nvsSnap.hunger, nvsSnap.happiness, nvsSnap.energy,
            nvsSnap.cleanliness, nvsSnap.affection, nvsSnap.sleeping != 0
        };
        hasLastNvsState_ = true;
    }

    bool rtcOk = wokeFromDeepSleep && validateSnapshot(s_rtcSnap);

    if (rtcOk) {
        PetModel::PersistedState st = {
            s_rtcSnap.hunger, s_rtcSnap.happiness, s_rtcSnap.energy,
            s_rtcSnap.cleanliness, s_rtcSnap.affection, s_rtcSnap.sleeping != 0
        };
        model.importState(st);
        info.restoredFromRtc = true;
        if (s_rtcSnap.savedEpochSec > 0 && nowEpoch > s_rtcSnap.savedEpochSec) {
            int64_t delta = nowEpoch - s_rtcSnap.savedEpochSec;
            if (delta > 0) {
                info.offlineSecRaw  = static_cast<uint32_t>(delta > 0xFFFFFFFFLL ? 0xFFFFFFFFLL : delta);
                info.offlineSecUsed = (info.offlineSecRaw > MAX_OFFLINE_SEC) ? MAX_OFFLINE_SEC : info.offlineSecRaw;
                model.simulateOffline(info.offlineSecUsed);
                if (info.offlineSecUsed >= 60) {
                    markDirty(millis());
                }
            }
        }
    } else if (nvsOk) {
        // Cold boot / power loss: restore last NVS stats safely with dt = 0 (no unfair penalty)
        model.importState(lastNvsState_);
        info.restoredFromNvs = true;
    }

    info.nvsSaveCount = nvsSaveCount_;
    lastRestore_ = info;
    lastNvsWriteMs_ = millis();
    return info;
}

void PetStorage::markDirty(uint32_t nowMs) {
    dirty_ = true;
    lastDirtyMs_ = nowMs;
}

bool PetStorage::update(const PetModel& model, uint32_t nowMs) {
    if (!dirty_) return false;

    const bool debounceReady = (nowMs - lastDirtyMs_) >= NVS_DEBOUNCE_MS;
    const bool periodicReady = (nowMs - lastNvsWriteMs_) >= NVS_PERIODIC_MS;
    if (!debounceReady && !periodicReady) {
        return false;
    }

    PetModel::PersistedState st = model.exportState();
    if (!stateChangedFromLastNvs(st)) {
        dirty_ = false;
        return false;
    }
    int64_t epoch = currentEpochSec();
    writeRtcSnapshot(st, epoch);
    return writeNvsSnapshot(st, epoch);
}

bool PetStorage::saveBeforeDeepSleep(const PetModel& model) {
    PetModel::PersistedState st = model.exportState();
    int64_t epoch = currentEpochSec();

    // Always update RTC snapshot with exact sleep-start timestamp (0 Flash wear)
    writeRtcSnapshot(st, epoch);

    // Only write NVS if stats actually changed since last Flash write
    if (stateChangedFromLastNvs(st)) {
        return writeNvsSnapshot(st, epoch);
    }
    return false;
}

bool PetStorage::forceSaveNvs(const PetModel& model) {
    PetModel::PersistedState st = model.exportState();
    int64_t epoch = currentEpochSec();
    writeRtcSnapshot(st, epoch);
    return writeNvsSnapshot(st, epoch);
}

void PetStorage::clearAll() {
    s_rtcSnap.magic = 0;
    __sync_synchronize();
    Preferences prefs;
    if (prefs.begin(NVS_NS, false)) {
        prefs.clear();
        prefs.end();
    }
    nvsSaveCount_ = 0;
    hasLastNvsState_ = false;
    dirty_ = false;
}
