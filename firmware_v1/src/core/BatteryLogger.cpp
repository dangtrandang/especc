#include "BatteryLogger.h"
#include <Preferences.h>
#include <math.h>
#include <string.h>

namespace {
    constexpr const char* NVS_NS      = "bat_log";
    constexpr const char* KEY_BLOB    = "stats_v1";
    constexpr uint32_t    BLOB_MAGIC  = 0x42415431; // 'BAT1'

    struct NvsBatteryBlob {
        uint32_t         magic;
        uint8_t          sessionCount;
        uint8_t          dayCount;
        uint16_t         reserved;
        BatterySession   sessions[BatteryLogger::MAX_SESSIONS];
        DailyBatteryStat days[BatteryLogger::MAX_DAYS];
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

void BatteryLogger::clearHistory() {
    sessionCount_ = 0;
    dayCount_ = 0;
    memset(sessions_, 0, sizeof(sessions_));
    memset(days_, 0, sizeof(days_));
    sampleHead_ = 0;
    sampleCount_ = 0;
    saveToNvs();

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
    bool forceRefresh = modeChanged || (wasScreenOffBat_ && !isScreenOffBat);
    wasScreenOffBat_ = isScreenOffBat;

    uint32_t tickIntervalMs = isScreenOffBat ? 30000UL : 2000UL;
    if (!forceRefresh && (now - lastTickMs_) < tickIntervalMs) return;
    lastTickMs_ = now;

    bool curBat = power_.isBatteryMode();
    PowerStatus ps = power_.readStatus();
    DateTime dt = clock_.now();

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
