#include "CalendarManager.h"

void CalendarManager::setView(uint16_t year, uint8_t month) {
    viewYear_ = year;
    viewMonth_ = (month < 1) ? 1 : ((month > 12) ? 12 : month);
}

void CalendarManager::nextMonth() {
    if (viewMonth_ >= 12) {
        viewMonth_ = 1;
        if (viewYear_ < 2099) viewYear_++;
    } else {
        viewMonth_++;
    }
}

void CalendarManager::prevMonth() {
    if (viewMonth_ <= 1) {
        viewMonth_ = 12;
        if (viewYear_ > 2024) viewYear_--;
    } else {
        viewMonth_--;
    }
}

bool CalendarManager::isLeapYear(uint16_t year) {
    return ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
}

uint8_t CalendarManager::daysInMonth(uint16_t year, uint8_t month) {
    static const uint8_t DAYS[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 30;
    if (month == 2 && isLeapYear(year)) return 29;
    return DAYS[month - 1];
}

uint8_t CalendarManager::firstWeekdayMonFirst(uint16_t year, uint8_t month) {
    // Sakamoto's algorithm -> 0=Sun..6=Sat
    static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y = year;
    int m = month;
    if (m < 3) y -= 1;
    int sunFirst = (y + y / 4 - y / 100 + y / 400 + t[m - 1] + 1) % 7;
    // Convert 0=Sun..6=Sat to 0=Mon..6=Sun
    return static_cast<uint8_t>((sunFirst + 6) % 7);
}
