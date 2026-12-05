#pragma once

#include <Arduino.h>

struct DateTime {
    uint16_t year;
    uint8_t  month;   // 1..12
    uint8_t  day;     // 1..31
    uint8_t  hour;    // 0..23
    uint8_t  minute;  // 0..59
    uint8_t  second;  // 0..59
    uint8_t  weekday; // 0=Sun..6=Sat
};

class ClockManager {
public:
    bool begin(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second = 0);
    void setDateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second = 0);
    DateTime now() const;

    // Start non-blocking SNTP sync (default GMT+7 for Vietnam)
    void startNtpSync(long gmtOffsetSec = 7 * 3600);
    bool checkNtpSynced();
    bool isNtpSynced() const { return ntpSynced_; }

    static const char* weekdayShort(uint8_t weekday);
    static const char* monthShort(uint8_t month);

private:
    bool ntpRequested_ = false;
    bool ntpSynced_    = false;
    time_t preSyncEpoch_ = 0;
};
