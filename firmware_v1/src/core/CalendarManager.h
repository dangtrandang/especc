#pragma once

#include <Arduino.h>

class CalendarManager {
public:
    void setView(uint16_t year, uint8_t month);
    void nextMonth();
    void prevMonth();

    uint16_t viewYear() const { return viewYear_; }
    uint8_t  viewMonth() const { return viewMonth_; }

    static bool    isLeapYear(uint16_t year);
    static uint8_t daysInMonth(uint16_t year, uint8_t month);
    // Returns 0=Mon, 1=Tue, ..., 6=Sun for the 1st of (year, month)
    static uint8_t firstWeekdayMonFirst(uint16_t year, uint8_t month);

private:
    uint16_t viewYear_ = 2026;
    uint8_t  viewMonth_ = 12;
};
