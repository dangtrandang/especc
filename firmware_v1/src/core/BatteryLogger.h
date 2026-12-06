#pragma once

#include <Arduino.h>
#include "drivers/PowerManager.h"
#include "core/ClockManager.h"

struct BatterySample {
    uint8_t  hour;
    uint8_t  minute;
    int8_t   percent;
    uint16_t mv;
    uint8_t  onBattery; // 1 = battery, 0 = USB
};

struct BatterySession {
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint8_t  startHour;
    uint8_t  startMin;
    uint8_t  endHour;
    uint8_t  endMin;
    uint32_t durationSec;
    int8_t   startPct;
    int8_t   endPct;
    uint16_t startMv;
    uint16_t endMv;
    uint16_t avgMaEst; // Estimated from 450mAh * deltaPct / hours (0 if not enough data)
};

struct DailyBatteryStat {
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
    uint32_t totalBatterySec;
    uint16_t totalDropPct;
    uint8_t  sessionCount;
};

struct ActiveBatterySession {
    bool     active       = false;
    uint16_t year         = 0;
    uint8_t  month        = 0;
    uint8_t  day          = 0;
    uint8_t  startHour    = 0;
    uint8_t  startMin     = 0;
    uint32_t durationSec  = 0;
    int8_t   startPct     = -1;
    int8_t   curPct       = -1;
    uint16_t startMv      = 0;
    uint16_t curMv        = 0;
    float    avgMaEst     = 0.0f;
    uint32_t remainSecEst = 0;
};

class BatteryLogger {
public:
    static constexpr float   BATTERY_CAPACITY_MAH = 450.0f;
    static constexpr int     MAX_SESSIONS         = 12;
    static constexpr int     MAX_DAYS             = 7;
    static constexpr int     MAX_SAMPLES          = 96; // 5-min intervals -> 8 hours

    BatteryLogger(PowerManager& power, ClockManager& clock);

    void begin();
    void update();
    void prepareForDeepSleep();
    void clearHistory();
    void setCapacityMah(uint16_t mah);
    uint16_t capacityMah() const { return capacityMah_; }

    ActiveBatterySession activeSession() const;

    int  sessionCount() const { return sessionCount_; }
    bool getSession(int index, BatterySession& out) const; // 0 = most recent

    int  dayCount() const { return dayCount_; }
    bool getDay(int index, DailyBatteryStat& out) const;   // 0 = most recent

    int  sampleCount() const { return sampleCount_; }
    bool getSample(int index, BatterySample& out) const;   // 0 = oldest

private:
    void loadFromNvs();
    void saveToNvs();
    void startSession(const PowerStatus& ps, const DateTime& dt);
    void finishSession(const PowerStatus& ps, const DateTime& dt);
    void checkpointActiveSession(const PowerStatus& ps, const DateTime& dt);
    void recordSample(const PowerStatus& ps, const DateTime& dt, bool onBattery);
    void accumulateDaily(uint16_t year, uint8_t month, uint8_t day,
                         uint32_t addSec, uint16_t addDropPct, bool newSession);
    uint16_t computeAvgMa(int8_t startPct, int8_t endPct, uint32_t durationSec) const;

    PowerManager& power_;
    ClockManager& clock_;
    uint16_t capacityMah_ = 450;

    bool     inBatteryMode_        = false;
    bool     wasScreenOffBat_      = false;
    bool     sessionActive_        = false;
    uint32_t sessionStartMs_       = 0;
    uint32_t lastTickMs_           = 0;
    uint32_t lastSampleMs_         = 0;
    uint32_t lastCheckpointMs_     = 0;
    uint32_t lastCheckpointedSec_  = 0;
    int8_t   lastCheckpointedPct_  = -1;

    // Active session metadata
    uint16_t actYear_      = 0;
    uint8_t  actMonth_     = 0;
    uint8_t  actDay_       = 0;
    uint8_t  actStartHour_ = 0;
    uint8_t  actStartMin_  = 0;
    int8_t   actStartPct_  = -1;
    uint16_t actStartMv_   = 0;
    int8_t   actCurPct_    = -1;
    uint16_t actCurMv_     = 0;
    uint32_t actDurSec_    = 0;

    // Completed sessions (newest at index 0)
    BatterySession sessions_[MAX_SESSIONS] = {};
    int            sessionCount_           = 0;

    // Daily aggregates (newest at index 0)
    DailyBatteryStat days_[MAX_DAYS] = {};
    int              dayCount_       = 0;

    // Ring buffer of periodic samples (RAM)
    BatterySample samples_[MAX_SAMPLES] = {};
    int           sampleHead_           = 0;
    int           sampleCount_          = 0;

    static constexpr uint32_t SAMPLE_INTERVAL_MS     = 300000; // 5 minutes
    static constexpr uint32_t CHECKPOINT_INTERVAL_MS = 600000; // 10 minutes
    static constexpr uint32_t MIN_SESSION_SEC        = 60;     // Ignore < 60s unplugs
};
