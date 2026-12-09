#include "BatteryLogger.h"
#include <Preferences.h>
#include <math.h>
#include <string.h>

namespace {
    constexpr const char* NVS_NS          = "bat_log";
    constexpr const char* KEY_BLOB        = "stats_v1";
    constexpr uint32_t    BLOB_MAGIC      = 0x42415431; // 'BAT1'
    constexpr const char* KEY_SLEEP_BLOB  = "sleep_v1";
    constexpr uint32_t    SLEEP_MAGIC     = 0x534C5031; // 'SLP1'
    constexpr const char* KEY_DEEP_BLOB   = "deep_v1";
    constexpr uint32_t    DEEP_MAGIC      = 0x444C5031; // 'DLP1'

    struct NvsBatteryBlob {
        uint32_t         magic;
        uint8_t          sessionCount;
        uint8_t          dayCount;
        uint16_t         reserved;
        BatterySession   sessions[BatteryLogger::MAX_SESSIONS];
        DailyBatteryStat days[BatteryLogger::MAX_DAYS];
    };

    struct NvsSleepBlob {
        uint32_t         magic;
        uint8_t          count;
        uint8_t          reserved[3];
        SleepDrainRecord records[BatteryLogger::MAX_SLEEP_RECORDS];
    };

    struct NvsDeepBlob {
        uint32_t        magic;
        uint8_t         count;
        uint8_t         reserved[3];
        DeepSleepRecord records[BatteryLogger::MAX_DEEP_RECORDS];
    };

    uint16_t voltageToMv(float v) {
        if (isnan(v) || v < 0.0f) return 0;
        return static_cast<uint16_t>(v * 1000.0f + 0.5f);
    }
}

BatteryLogger::BatteryLogger(PowerManager& power, ClockManager& clock)
    : power_(power), clock_(clock) {}

void BatteryLogger::begin() {
    loadFromNvs();
    loadSleepFromNvs();
    loadDeepFromNvs();

    PowerStatus ps = power_.readStatus();
    DateTime dt = clock_.now();
    inBatteryMode_ = power_.isBatteryMode();
    lastTickMs_ = millis();
    lastSampleMs_ = lastTickMs_;
    lastCheckpointMs_ = lastTickMs_;

    recordSample(ps, dt, inBatteryMode_);

    if (inBatteryMode_) {
        startSession(ps, dt);
    }
}

void BatteryLogger::loadFromNvs() {
    Preferences prefs;
    if (!prefs.begin(NVS_NS, true)) return;
    size_t len = prefs.getBytesLength(KEY_BLOB);
    if (len == sizeof(NvsBatteryBlob)) {
        NvsBatteryBlob* blob = static_cast<NvsBatteryBlob*>(malloc(sizeof(NvsBatteryBlob)));
        if (blob) {
            if (prefs.getBytes(KEY_BLOB, blob, sizeof(NvsBatteryBlob)) == sizeof(NvsBatteryBlob) &&
                blob->magic == BLOB_MAGIC &&
                blob->sessionCount <= MAX_SESSIONS &&
                blob->dayCount <= MAX_DAYS) {
                sessionCount_ = blob->sessionCount;
                dayCount_ = blob->dayCount;
                memcpy(sessions_, blob->sessions, sizeof(sessions_));
                memcpy(days_, blob->days, sizeof(days_));
                Serial.printf("[BATLOG] Loaded %d sessions, %d daily records from NVS.\n",
                              sessionCount_, dayCount_);
            }
            free(blob);
        }
    }
    prefs.end();
}

void BatteryLogger::saveToNvs() {
    NvsBatteryBlob* blob = static_cast<NvsBatteryBlob*>(calloc(1, sizeof(NvsBatteryBlob)));
    if (!blob) return;
    blob->magic = BLOB_MAGIC;
    blob->sessionCount = static_cast<uint8_t>(sessionCount_);
    blob->dayCount = static_cast<uint8_t>(dayCount_);
    memcpy(blob->sessions, sessions_, sizeof(sessions_));
    memcpy(blob->days, days_, sizeof(days_));

    Preferences prefs;
    if (prefs.begin(NVS_NS, false)) {
        prefs.putBytes(KEY_BLOB, blob, sizeof(NvsBatteryBlob));
        prefs.end();
    }
    free(blob);
}

void BatteryLogger::loadSleepFromNvs() {
    Preferences prefs;
    if (!prefs.begin(NVS_NS, true)) return;
    size_t len = prefs.getBytesLength(KEY_SLEEP_BLOB);
    if (len == sizeof(NvsSleepBlob)) {
        NvsSleepBlob* blob = static_cast<NvsSleepBlob*>(malloc(sizeof(NvsSleepBlob)));
        if (blob) {
            if (prefs.getBytes(KEY_SLEEP_BLOB, blob, sizeof(NvsSleepBlob)) == sizeof(NvsSleepBlob) &&
                blob->magic == SLEEP_MAGIC &&
                blob->count <= MAX_SLEEP_RECORDS) {
                sleepRecordCount_ = blob->count;
                memcpy(sleepRecords_, blob->records, sizeof(sleepRecords_));
                Serial.printf("[BATLOG] Loaded %d sleep drain records from NVS.\n", sleepRecordCount_);
            }
            free(blob);
        }
    }
    prefs.end();
}

void BatteryLogger::saveSleepToNvs() {
    NvsSleepBlob* blob = static_cast<NvsSleepBlob*>(calloc(1, sizeof(NvsSleepBlob)));
    if (!blob) return;
    blob->magic = SLEEP_MAGIC;
    blob->count = static_cast<uint8_t>(sleepRecordCount_);
    memcpy(blob->records, sleepRecords_, sizeof(sleepRecords_));

    Preferences prefs;
    if (prefs.begin(NVS_NS, false)) {
        prefs.putBytes(KEY_SLEEP_BLOB, blob, sizeof(NvsSleepBlob));
        prefs.end();
    }
    free(blob);
}

void BatteryLogger::loadDeepFromNvs() {
    Preferences prefs;
    if (!prefs.begin(NVS_NS, true)) return;
    size_t len = prefs.getBytesLength(KEY_DEEP_BLOB);
    if (len == sizeof(NvsDeepBlob)) {
        NvsDeepBlob* blob = static_cast<NvsDeepBlob*>(malloc(sizeof(NvsDeepBlob)));
        if (blob) {
            if (prefs.getBytes(KEY_DEEP_BLOB, blob, sizeof(NvsDeepBlob)) == sizeof(NvsDeepBlob) &&
                blob->magic == DEEP_MAGIC &&
                blob->count <= MAX_DEEP_RECORDS) {
                deepRecordCount_ = blob->count;
                memcpy(deepRecords_, blob->records, sizeof(deepRecords_));
                Serial.printf("[BATLOG] Loaded %d deep sleep records from NVS.\n", deepRecordCount_);
            }
            free(blob);
        }
    }
    prefs.end();
}

void BatteryLogger::saveDeepToNvs() {
    NvsDeepBlob* blob = static_cast<NvsDeepBlob*>(calloc(1, sizeof(NvsDeepBlob)));
    if (!blob) return;
    blob->magic = DEEP_MAGIC;
    blob->count = static_cast<uint8_t>(deepRecordCount_);
    memcpy(blob->records, deepRecords_, sizeof(deepRecords_));

    Preferences prefs;
    if (prefs.begin(NVS_NS, false)) {
        prefs.putBytes(KEY_DEEP_BLOB, blob, sizeof(NvsDeepBlob));
        prefs.end();
    }
    free(blob);
}

void BatteryLogger::recordDeepSleepWake(const DeepSleepBootInfo& boot) {
    bool isDeepWake = (boot.wakeKind == BootWakeKind::DEEP_SLEEP_BUTTON ||
                       boot.wakeKind == BootWakeKind::DEEP_SLEEP_OTHER);
    if (!isDeepWake || !boot.journalValid || boot.sleepMv == 0) return;

    PowerStatus ps = power_.readStatus();
    if (!ps.hasBatteryMonitor) return;
    uint16_t wakeMv = voltageToMv(ps.batteryVoltage);
    if (wakeMv == 0) return;

    DateTime dt = clock_.now();
    uint32_t durSec = 0;
    if (boot.sleepEpoch >= 1700000000LL && boot.wakeEpoch > boot.sleepEpoch) {
        int64_t diff = boot.wakeEpoch - boot.sleepEpoch;
        if (diff > 30LL * 86400LL) diff = 30LL * 86400LL;
        durSec = static_cast<uint32_t>(diff);
    }

    int moveCnt = (deepRecordCount_ < MAX_DEEP_RECORDS)
                      ? deepRecordCount_
                      : (MAX_DEEP_RECORDS - 1);
    if (moveCnt > 0) {
        memmove(&deepRecords_[1], &deepRecords_[0],
                static_cast<size_t>(moveCnt) * sizeof(DeepSleepRecord));
    }
    if (deepRecordCount_ < MAX_DEEP_RECORDS) deepRecordCount_++;

    DeepSleepRecord& r = deepRecords_[0];
    r.year        = dt.year;
    r.month       = dt.month;
    r.day         = dt.day;
    r.wakeHour    = dt.hour;
    r.wakeMin     = dt.minute;
    r.durationSec = durSec;
    r.startPct    = boot.sleepPct;
    r.endPct      = ps.batteryPercent;
    r.startMv     = boot.sleepMv;
    r.endMv       = wakeMv;
    r.wokeOnUsb   = ps.usbConnected ? 1 : 0;
    r.deltaMv     = ps.usbConnected
                        ? 0
                        : static_cast<int16_t>(static_cast<int32_t>(boot.sleepMv) - static_cast<int32_t>(wakeMv));
    r.reason      = static_cast<uint8_t>(boot.lastReason);

    saveDeepToNvs();
    Serial.printf("[BATLOG] Deep Sleep wake logged: %lus, %d%%->%d%%, %u->%umV (dMv=%d, usb=%u, reason=%s)\n",
                  static_cast<unsigned long>(r.durationSec),
                  r.startPct, r.endPct,
                  static_cast<unsigned>(r.startMv), static_cast<unsigned>(r.endMv),
                  static_cast<int>(r.deltaMv),
                  static_cast<unsigned>(r.wokeOnUsb),
                  DeepSleepManager::reasonLabel(boot.lastReason));
}

void BatteryLogger::finalizeSleepWindow() {
    if (sleepTracking_ && sleepHasLast_ && sleepLastMs_ > sleepStartMs_) {
        uint32_t durSec = (sleepLastMs_ - sleepStartMs_) / 1000UL;
        if (durSec >= MIN_SLEEP_LOG_SEC) {
            int moveCnt = (sleepRecordCount_ < MAX_SLEEP_RECORDS)
                              ? sleepRecordCount_
                              : (MAX_SLEEP_RECORDS - 1);
            if (moveCnt > 0) {
                memmove(&sleepRecords_[1], &sleepRecords_[0],
                        static_cast<size_t>(moveCnt) * sizeof(SleepDrainRecord));
            }
            if (sleepRecordCount_ < MAX_SLEEP_RECORDS) sleepRecordCount_++;

            int32_t deltaMv = static_cast<int32_t>(sleepStartMv_) - static_cast<int32_t>(sleepLastMv_);
            int16_t mvPerH = 0;
            if (deltaMv > 0) {
                float rate = (static_cast<float>(deltaMv) * 3600.0f) / static_cast<float>(durSec);
                if (rate > 9999.0f) rate = 9999.0f;
                mvPerH = static_cast<int16_t>(rate + 0.5f);
            }

            SleepDrainRecord& r = sleepRecords_[0];
            r.year        = sleepStartDt_.year;
            r.month       = sleepStartDt_.month;
            r.day         = sleepStartDt_.day;
            r.startHour   = sleepStartDt_.hour;
            r.startMin    = sleepStartDt_.minute;
            r.endHour     = sleepLastDt_.hour;
            r.endMin      = sleepLastDt_.minute;
            r.durationSec = durSec;
            r.startPct    = sleepStartPct_;
            r.endPct      = sleepLastPct_;
            r.startMv     = sleepStartMv_;
            r.endMv       = sleepLastMv_;
            r.mvPerHour   = mvPerH;

            saveSleepToNvs();
            Serial.printf("[BATLOG] Sleep drain saved: %lus, %d%%->%d%%, %u->%umV (%d mV/h)\n",
                          static_cast<unsigned long>(r.durationSec),
                          r.startPct, r.endPct,
                          static_cast<unsigned>(r.startMv), static_cast<unsigned>(r.endMv),
                          static_cast<int>(r.mvPerHour));
        }
    }
    sleepEnteredMs_ = 0;
    sleepTracking_  = false;
    sleepHasLast_   = false;
}

void BatteryLogger::clearHistory() {
    sessionCount_ = 0;
    dayCount_ = 0;
    memset(sessions_, 0, sizeof(sessions_));
    memset(days_, 0, sizeof(days_));
    sleepRecordCount_ = 0;
    memset(sleepRecords_, 0, sizeof(sleepRecords_));
    deepRecordCount_ = 0;
    memset(deepRecords_, 0, sizeof(deepRecords_));
    sampleHead_ = 0;
    sampleCount_ = 0;
    saveToNvs();
    saveSleepToNvs();
    saveDeepToNvs();

    PowerStatus ps = power_.readStatus();
    DateTime dt = clock_.now();
    recordSample(ps, dt, power_.isBatteryMode());
    Serial.println("[BATLOG] Cleared battery history.");
}

void BatteryLogger::setCapacityMah(uint16_t mah) {
    if (mah < 100) mah = 100;
    if (mah > 5000) mah = 5000;
    capacityMah_ = mah;
}

uint16_t BatteryLogger::computeAvgMa(int8_t startPct, int8_t endPct, uint32_t durationSec) const {
    if (startPct < 0 || endPct < 0 || durationSec < 120) return 0;
    int deltaPct = static_cast<int>(startPct) - static_cast<int>(endPct);
    if (deltaPct <= 0) return 0;
    float usedMah = (static_cast<float>(deltaPct) / 100.0f) * static_cast<float>(capacityMah_);
    float hours = static_cast<float>(durationSec) / 3600.0f;
    float ma = usedMah / hours;
    if (ma < 1.0f) ma = 1.0f;
    if (ma > 999.0f) ma = 999.0f;
    return static_cast<uint16_t>(ma + 0.5f);
}

void BatteryLogger::startSession(const PowerStatus& ps, const DateTime& dt) {
    sessionActive_ = true;
    sessionStartMs_ = millis();
    lastCheckpointMs_ = sessionStartMs_;
    lastCheckpointedSec_ = 0;
    lastCheckpointedPct_ = ps.batteryPercent;

    actYear_ = dt.year;
    actMonth_ = dt.month;
    actDay_ = dt.day;
    actStartHour_ = dt.hour;
    actStartMin_ = dt.minute;
    actStartPct_ = ps.batteryPercent;
    actStartMv_ = voltageToMv(ps.batteryVoltage);
    actCurPct_ = ps.batteryPercent;
    actCurMv_ = actStartMv_;
    actDurSec_ = 0;

    Serial.printf("[BATLOG] Battery session started at %02u:%02u (%d%%, %umV)\n",
                  actStartHour_, actStartMin_, actStartPct_, static_cast<unsigned>(actStartMv_));
}

void BatteryLogger::accumulateDaily(uint16_t year, uint8_t month, uint8_t day,
                                    uint32_t addSec, uint16_t addDropPct, bool newSession) {
    if (year < 2024) return;
    int idx = -1;
    for (int i = 0; i < dayCount_; ++i) {
        if (days_[i].year == year && days_[i].month == month && days_[i].day == day) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        // Shift right and insert newest day at index 0
        int moveCnt = (dayCount_ < MAX_DAYS) ? dayCount_ : (MAX_DAYS - 1);
        if (moveCnt > 0) {
            memmove(&days_[1], &days_[0], static_cast<size_t>(moveCnt) * sizeof(DailyBatteryStat));
        }
        if (dayCount_ < MAX_DAYS) dayCount_++;
        idx = 0;
        memset(&days_[0], 0, sizeof(DailyBatteryStat));
        days_[0].year = year;
        days_[0].month = month;
        days_[0].day = day;
    }

    days_[idx].totalBatterySec += addSec;
    days_[idx].totalDropPct += addDropPct;
    if (newSession && days_[idx].sessionCount < 255) {
        days_[idx].sessionCount++;
    }
}

void BatteryLogger::checkpointActiveSession(const PowerStatus& ps, const DateTime& dt) {
    if (!sessionActive_) return;
    uint32_t deltaSec = (actDurSec_ > lastCheckpointedSec_) ? (actDurSec_ - lastCheckpointedSec_) : 0;
    uint16_t deltaDrop = 0;
    if (lastCheckpointedPct_ >= 0 && ps.batteryPercent >= 0 && lastCheckpointedPct_ > ps.batteryPercent) {
        deltaDrop = static_cast<uint16_t>(lastCheckpointedPct_ - ps.batteryPercent);
    }
    if (deltaSec > 0) {
        accumulateDaily(dt.year, dt.month, dt.day, deltaSec, deltaDrop, lastCheckpointedSec_ == 0);
        lastCheckpointedSec_ = actDurSec_;
        lastCheckpointedPct_ = ps.batteryPercent;
        saveToNvs();
    }
}

void BatteryLogger::finishSession(const PowerStatus& ps, const DateTime& dt) {
    if (!sessionActive_) return;
    // Preserve last on-battery reading instead of charger-boosted USB voltage
    if (actCurPct_ < 0) {
        actCurPct_ = ps.batteryPercent;
        actCurMv_ = voltageToMv(ps.batteryVoltage);
    }
    actDurSec_ = (millis() - sessionStartMs_) / 1000UL;
    sessionActive_ = false;

    if (actDurSec_ < MIN_SESSION_SEC) {
        Serial.printf("[BATLOG] Short session (%lus < 60s) ignored.\n",
                      static_cast<unsigned long>(actDurSec_));
        return;
    }

    // Flush remaining daily delta since last checkpoint
    uint32_t remSec = (actDurSec_ > lastCheckpointedSec_) ? (actDurSec_ - lastCheckpointedSec_) : 0;
    uint16_t remDrop = 0;
    if (lastCheckpointedPct_ >= 0 && actCurPct_ >= 0 && lastCheckpointedPct_ > actCurPct_) {
        remDrop = static_cast<uint16_t>(lastCheckpointedPct_ - actCurPct_);
    }
    accumulateDaily(actYear_, actMonth_, actDay_, remSec, remDrop, lastCheckpointedSec_ == 0);

    // Shift sessions right and store newest at index 0
    int moveCnt = (sessionCount_ < MAX_SESSIONS) ? sessionCount_ : (MAX_SESSIONS - 1);
    if (moveCnt > 0) {
        memmove(&sessions_[1], &sessions_[0], static_cast<size_t>(moveCnt) * sizeof(BatterySession));
    }
    if (sessionCount_ < MAX_SESSIONS) sessionCount_++;

    BatterySession& s = sessions_[0];
    s.year        = actYear_;
    s.month       = actMonth_;
    s.day         = actDay_;
    s.startHour   = actStartHour_;
    s.startMin    = actStartMin_;
    s.endHour     = dt.hour;
    s.endMin      = dt.minute;
    s.durationSec = actDurSec_;
    s.startPct    = actStartPct_;
    s.endPct      = actCurPct_;
    s.startMv     = actStartMv_;
    s.endMv       = actCurMv_;
    s.avgMaEst    = computeAvgMa(actStartPct_, actCurPct_, actDurSec_);

    saveToNvs();
    Serial.printf("[BATLOG] Session saved: %lus, %d%%->%d%% (~%umA)\n",
                  static_cast<unsigned long>(s.durationSec), s.startPct, s.endPct,
                  static_cast<unsigned>(s.avgMaEst));
}

void BatteryLogger::recordSample(const PowerStatus& ps, const DateTime& dt, bool onBattery) {
    BatterySample& smp = samples_[sampleHead_];
    smp.hour      = dt.hour;
    smp.minute    = dt.minute;
    smp.percent   = ps.batteryPercent;
    smp.mv        = voltageToMv(ps.batteryVoltage);
    smp.onBattery = onBattery ? 1 : 0;

    sampleHead_ = (sampleHead_ + 1) % MAX_SAMPLES;
    if (sampleCount_ < MAX_SAMPLES) {
        sampleCount_++;
    }
}

void BatteryLogger::update() {
    uint32_t now = millis();
    bool isScreenOffBat = power_.isBatteryMode() &&
                          (power_.systemState() == SystemPowerState::SCREEN_OFF) &&
                          !power_.allowRemoteServices();
    bool modeChanged = (power_.isBatteryMode() != inBatteryMode_);
    bool wokeFromScreenOffBat = wasScreenOffBat_ && !isScreenOffBat;
    bool enteredScreenOffBat  = !wasScreenOffBat_ && isScreenOffBat;
    bool forceRefresh = modeChanged || wokeFromScreenOffBat;
    wasScreenOffBat_ = isScreenOffBat;

    // Freeze & save screen-off sleep drain BEFORE any awake/Wi-Fi/USB voltage reading
    if (wokeFromScreenOffBat) {
        finalizeSleepWindow();
    } else if (enteredScreenOffBat) {
        sleepEnteredMs_ = now;
        sleepTracking_  = false;
        sleepHasLast_   = false;
    }

    uint32_t tickIntervalMs = isScreenOffBat ? 30000UL : 2000UL;
    if (!forceRefresh && (now - lastTickMs_) < tickIntervalMs) return;
    lastTickMs_ = now;

    bool curBat = power_.isBatteryMode();
    PowerStatus ps = power_.readStatus();
    DateTime dt = clock_.now();

    // Update screen-off sleep drain window (after 3-min settle, while still asleep on battery)
    if (isScreenOffBat && ps.hasBatteryMonitor) {
        if (sleepEnteredMs_ == 0) {
            sleepEnteredMs_ = now;
        } else if ((now - sleepEnteredMs_) >= SLEEP_SETTLE_MS) {
            uint16_t mv = voltageToMv(ps.batteryVoltage);
            if (!sleepTracking_) {
                sleepTracking_ = true;
                sleepHasLast_  = true;
                sleepStartMs_  = now;
                sleepStartDt_  = dt;
                sleepStartPct_ = ps.batteryPercent;
                sleepStartMv_  = mv;
                sleepLastMs_   = now;
                sleepLastDt_   = dt;
                sleepLastPct_  = ps.batteryPercent;
                sleepLastMv_   = mv;
            } else {
                sleepLastMs_  = now;
                sleepLastDt_  = dt;
                sleepLastPct_ = ps.batteryPercent;
                sleepLastMv_  = mv;
                sleepHasLast_ = true;
            }
        }
    }

    if (curBat != inBatteryMode_) {
        inBatteryMode_ = curBat;
        recordSample(ps, dt, curBat);
        lastSampleMs_ = now;
        if (curBat) {
            startSession(ps, dt);
        } else {
            finishSession(ps, dt);
        }
        return;
    }

    if (sessionActive_) {
        actDurSec_ = (now - sessionStartMs_) / 1000UL;
        actCurPct_ = ps.batteryPercent;
        actCurMv_  = voltageToMv(ps.batteryVoltage);

        if ((now - lastCheckpointMs_) >= CHECKPOINT_INTERVAL_MS) {
            lastCheckpointMs_ = now;
            checkpointActiveSession(ps, dt);
        }
    }

    if ((now - lastSampleMs_) >= SAMPLE_INTERVAL_MS) {
        lastSampleMs_ = now;
        recordSample(ps, dt, curBat);
    }
}

void BatteryLogger::prepareForDeepSleep() {
    finalizeSleepWindow();
    if (!sessionActive_) return;
    // Flush active battery session to NVS using preserved on-battery SOC/mV
    PowerStatus ps = power_.readStatus();
    DateTime dt = clock_.now();
    finishSession(ps, dt);
}

ActiveBatterySession BatteryLogger::activeSession() const {
    ActiveBatterySession out;
    out.active = sessionActive_;
    out.year = actYear_;
    out.month = actMonth_;
    out.day = actDay_;
    out.startHour = actStartHour_;
    out.startMin = actStartMin_;
    out.durationSec = sessionActive_ ? ((millis() - sessionStartMs_) / 1000UL) : 0;
    out.startPct = actStartPct_;
    out.curPct = actCurPct_;
    out.startMv = actStartMv_;
    out.curMv = actCurMv_;

    if (sessionActive_ && out.startPct >= 0 && out.curPct >= 0 && out.durationSec >= 120) {
        uint16_t ma = computeAvgMa(out.startPct, out.curPct, out.durationSec);
        out.avgMaEst = static_cast<float>(ma);
        if (ma >= 1 && out.curPct > 0) {
            float remMah = (static_cast<float>(out.curPct) / 100.0f) * static_cast<float>(capacityMah_);
            out.remainSecEst = static_cast<uint32_t>((remMah / static_cast<float>(ma)) * 3600.0f);
        }
    }
    return out;
}

bool BatteryLogger::getSession(int index, BatterySession& out) const {
    if (index < 0 || index >= sessionCount_) return false;
    out = sessions_[index];
    return true;
}

bool BatteryLogger::getDay(int index, DailyBatteryStat& out) const {
    if (index < 0 || index >= dayCount_) return false;
    out = days_[index];
    return true;
}

bool BatteryLogger::getSample(int index, BatterySample& out) const {
    if (index < 0 || index >= sampleCount_) return false;
    int oldest = (sampleHead_ - sampleCount_ + MAX_SAMPLES) % MAX_SAMPLES;
    int pos = (oldest + index) % MAX_SAMPLES;
    out = samples_[pos];
    return true;
}

bool BatteryLogger::getSleepRecord(int index, SleepDrainRecord& out) const {
    if (index < 0 || index >= sleepRecordCount_) return false;
    out = sleepRecords_[index];
    return true;
}

bool BatteryLogger::getDeepRecord(int index, DeepSleepRecord& out) const {
    if (index < 0 || index >= deepRecordCount_) return false;
    out = deepRecords_[index];
    return true;
}
