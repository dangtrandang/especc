#include "ClockManager.h"
#include <sys/time.h>
#include <time.h>
#include <esp_sntp.h>

namespace {
    volatile bool gSntpSyncedFlag = false;

    void onSntpSyncCallback(struct timeval* /*tv*/) {
        gSntpSyncedFlag = true;
    }
}

bool ClockManager::begin(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second) {
    // Set GMT+7 (Vietnam) timezone BEFORE setting manual RTC time so TZ never shifts manual clock
    setenv("TZ", "ICT-7", 1);
    tzset();
    setDateTime(year, month, day, hour, minute, second);
    return true;
}

void ClockManager::setDateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second) {
    struct tm t = {};
    t.tm_year = static_cast<int>(year) - 1900;
    t.tm_mon  = static_cast<int>(month) - 1;
    t.tm_mday = static_cast<int>(day);
    t.tm_hour = static_cast<int>(hour);
    t.tm_min  = static_cast<int>(minute);
    t.tm_sec  = static_cast<int>(second);
    t.tm_isdst = -1;

    time_t epoch = mktime(&t);
    struct timeval tv;
    tv.tv_sec = epoch;
    tv.tv_usec = 0;
    settimeofday(&tv, nullptr);
}

DateTime ClockManager::now() const {
    time_t raw = time(nullptr);
    struct tm t;
    localtime_r(&raw, &t);

    DateTime dt;
    dt.year    = static_cast<uint16_t>(t.tm_year + 1900);
    dt.month   = static_cast<uint8_t>(t.tm_mon + 1);
    dt.day     = static_cast<uint8_t>(t.tm_mday);
    dt.hour    = static_cast<uint8_t>(t.tm_hour);
    dt.minute  = static_cast<uint8_t>(t.tm_min);
    dt.second  = static_cast<uint8_t>(t.tm_sec);
    dt.weekday = static_cast<uint8_t>(t.tm_wday);
    return dt;
}

void ClockManager::startNtpSync(long /*gmtOffsetSec*/) {
    ntpRequested_ = true;
    ntpSynced_ = false;
    gSntpSyncedFlag = false;
    preSyncEpoch_ = time(nullptr);
    sntp_set_time_sync_notification_cb(onSntpSyncCallback);
    configTzTime("ICT-7", "time.google.com", "time.cloudflare.com", "time.windows.com");
}

bool ClockManager::checkNtpSynced() {
    if (!ntpRequested_ || ntpSynced_) return ntpSynced_;
    if (gSntpSyncedFlag || sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
        ntpSynced_ = true;
        return true;
    }
    return false;
}

const char* ClockManager::weekdayShort(uint8_t weekday) {
    static const char* NAMES[7] = {"CN", "T2", "T3", "T4", "T5", "T6", "T7"};
    return (weekday < 7) ? NAMES[weekday] : "--";
}

const char* ClockManager::monthShort(uint8_t month) {
    static const char* NAMES[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    return (month >= 1 && month <= 12) ? NAMES[month - 1] : "---";
}
