#include "UIManager.h"
#include <stdio.h>
#include <string.h>

namespace {
    constexpr uint16_t COL_BG_DARK    = 0x0841;
    constexpr uint16_t COL_BAR_BG     = 0x10A2;
    constexpr uint16_t COL_CARD_BG    = 0x18E3;
    constexpr uint16_t COL_ACCENT     = 0x05FF;
    constexpr uint16_t COL_HIGHLIGHT  = 0x03DF;
    constexpr uint16_t COL_EDIT_BG    = 0xD340;
    constexpr uint16_t COL_SUNDAY     = 0xFB48;
    constexpr uint16_t COL_MUTED      = 0x8410;
    constexpr uint16_t COL_GREEN_SOFT = 0x3F4A;
}

UIManager::UIManager(DisplayDriver& display,
                     SensorManager& sensors,
                     HapticManager& haptic,
                     PowerManager& power,
                     SettingsManager& settings,
                     ClockManager& clock,
                     CalendarManager& calendar,
                     WiFiManager& wifi,
                     BLEManager& ble,
                     HAManager& ha)
    : display_(display),
      sensors_(sensors),
      haptic_(haptic),
      power_(power),
      settings_(settings),
      clock_(clock),
      calendar_(calendar),
      wifi_(wifi),
      ble_(ble),
      ha_(ha) {}

void UIManager::begin() {
    DateTime dt = clock_.now();
    calendar_.setView(dt.year, dt.month);
    applySettingsLive();
    lastActivityMs_ = millis();
    dirty_ = true;
    render();
}

void UIManager::notifyActivity() {
    lastActivityMs_ = millis();
    if (display_.isAsleep()) {
        display_.wake();
        dirty_ = true;
    }
}

void UIManager::applySettingsLive() {
    const AppSettings& cfg = settings_.get();
    display_.setBrightness(cfg.brightness);
    display_.setRotation(cfg.screenRotation);
    haptic_.configure(cfg.hapticEnabled, cfg.hapticIntensity, cfg.hapticDurationMs);
}

void UIManager::handleInput(InputEvent ev) {
    if (ev == InputEvent::NONE) return;

    // First input while screen is asleep wakes the screen cleanly without triggering actions
    if (display_.isAsleep()) {
        notifyActivity();
        haptic_.click();
        return;
    }
    lastActivityMs_ = millis();

    switch (screen_) {
        case ScreenId::HOME:       handleHomeInput(ev);      break;
        case ScreenId::CALENDAR:   handleCalendarInput(ev);  break;
        case ScreenId::SENSORS:    handleSensorsInput(ev);   break;
        case ScreenId::CONNECT:    handleConnectInput(ev);   break;
        case ScreenId::HA_LIST:    handleHaListInput(ev);    break;
        case ScreenId::HA_CONTROL: handleHaControlInput(ev); break;
        case ScreenId::MENU:       handleMenuInput(ev);      break;
        case ScreenId::SETTINGS:   handleSettingsInput(ev);  break;
        case ScreenId::CLOCK_SET:  handleClockSetInput(ev);  break;
    }
    dirty_ = true;
}

void UIManager::update() {
    uint32_t now = millis();
    uint16_t timeoutSec = settings_.get().screenTimeoutSec;
    if (timeoutSec > 0 && !display_.isAsleep()) {
        if ((now - lastActivityMs_) >= (static_cast<uint32_t>(timeoutSec) * 1000UL)) {
            display_.sleep();
            return;
        }
    }
    if (display_.isAsleep()) return;

    uint32_t interval = (screen_ == ScreenId::HOME || screen_ == ScreenId::SENSORS ||
                         screen_ == ScreenId::CONNECT || screen_ == ScreenId::HA_LIST ||
                         screen_ == ScreenId::HA_CONTROL) ? 500 : 1000;
    if (dirty_ || (now - lastPeriodicDrawMs_) >= interval) {
        lastPeriodicDrawMs_ = now;
        dirty_ = false;
        render();
    }
}

// ==================== INPUT HANDLERS ====================

void UIManager::handleHomeInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        DateTime dt = clock_.now();
        calendar_.setView(dt.year, dt.month);
        screen_ = ScreenId::CALENDAR;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        screen_ = ScreenId::CONNECT;
        haptic_.click();
    } else if (ev == InputEvent::PRESS || ev == InputEvent::LONG_PRESS) {
        menuIndex_ = 0;
        menuScroll_ = 0;
        screen_ = ScreenId::MENU;
        haptic_.confirm();
    }
}

void UIManager::handleCalendarInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        calendar_.nextMonth();
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        calendar_.prevMonth();
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        DateTime dt = clock_.now();
        calendar_.setView(dt.year, dt.month);
        haptic_.click();
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::HOME;
        haptic_.confirm();
    }
}

void UIManager::handleSensorsInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        screen_ = ScreenId::CONNECT;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        DateTime dt = clock_.now();
        calendar_.setView(dt.year, dt.month);
        screen_ = ScreenId::CALENDAR;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        menuIndex_ = 3;
        screen_ = ScreenId::MENU;
        haptic_.click();
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::HOME;
        haptic_.confirm();
    }
}

void UIManager::handleConnectInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        screen_ = ScreenId::HOME;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        screen_ = ScreenId::SENSORS;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        if (ble_.state() == BleState::CONNECTED) {
            const SensorData& d = sensors_.data();
            char payload[40];
            if (d.bmpReady) {
                snprintf(payload, sizeof(payload), "T=%.1f,P=%.1f", d.temperatureC, d.pressureHpa);
            } else {
                snprintf(payload, sizeof(payload), "PING");
            }
            ble_.sendCommand(payload);
            haptic_.click();
        } else if (ble_.state() == BleState::OFF) {
            settings_.get().bleEnabled = true;
            settings_.save();
            ble_.setEnabled(true);
            haptic_.confirm();
        } else {
            haptic_.click();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::HOME;
        haptic_.confirm();
    }
}

void UIManager::handleHaListInput(InputEvent ev) {
    int count = ha_.entityCount();
    int totalRows = count + 1; // Last row is always "[Reload Entities]"

    if (haIndex_ >= totalRows) haIndex_ = totalRows - 1;
    if (haIndex_ < 0) haIndex_ = 0;

    if (ev == InputEvent::ROTATE_RIGHT) {
        haIndex_ = (haIndex_ + 1) % totalRows;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        haIndex_ = (haIndex_ + totalRows - 1) % totalRows;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        if (haIndex_ == count) {
            ha_.requestReload();
            haptic_.confirm();
        } else if (count > 0) {
            screen_ = ScreenId::HA_CONTROL;
            haptic_.click();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::MENU;
        haptic_.confirm();
    }

    if (haIndex_ < haScroll_) haScroll_ = haIndex_;
    else if (haIndex_ >= haScroll_ + 4) haScroll_ = haIndex_ - 3;
    if (haScroll_ < 0) haScroll_ = 0;
}

void UIManager::handleHaControlInput(InputEvent ev) {
    if (ev == InputEvent::PRESS) {
        ha_.requestToggle(haIndex_);
        haptic_.confirm();
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::HA_LIST;
        haptic_.click();
    }
}

void UIManager::handleMenuInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        menuIndex_ = (menuIndex_ + 1) % MENU_COUNT;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        menuIndex_ = (menuIndex_ + MENU_COUNT - 1) % MENU_COUNT;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        haptic_.confirm();
        switch (menuIndex_) {
            case 0: screen_ = ScreenId::HOME; break;
            case 1:
                haIndex_ = 0;
                haScroll_ = 0;
                screen_ = ScreenId::HA_LIST;
                break;
            case 2: {
                DateTime dt = clock_.now();
                calendar_.setView(dt.year, dt.month);
                screen_ = ScreenId::CALENDAR;
                break;
            }
            case 3: screen_ = ScreenId::SENSORS; break;
            case 4: screen_ = ScreenId::CONNECT; break;
            case 5:
                settingsEditing_ = false;
                screen_ = ScreenId::SETTINGS;
                break;
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::HOME;
        haptic_.confirm();
    }

    if (menuIndex_ < menuScroll_) menuScroll_ = menuIndex_;
    else if (menuIndex_ >= menuScroll_ + 4) menuScroll_ = menuIndex_ - 3;
}

void UIManager::handleSettingsInput(InputEvent ev) {
    AppSettings& cfg = settings_.get();

    if (!settingsEditing_) {
        if (ev == InputEvent::ROTATE_RIGHT) {
            settingsIndex_ = (settingsIndex_ + 1) % SETTINGS_COUNT;
            haptic_.click();
        } else if (ev == InputEvent::ROTATE_LEFT) {
            settingsIndex_ = (settingsIndex_ + SETTINGS_COUNT - 1) % SETTINGS_COUNT;
            haptic_.click();
        } else if (ev == InputEvent::PRESS) {
            if (settingsIndex_ == 5) {
                enterClockSet();
                haptic_.confirm();
            } else {
                settingsEditing_ = true;
                haptic_.click();
            }
        } else if (ev == InputEvent::LONG_PRESS) {
            screen_ = ScreenId::MENU;
            haptic_.confirm();
        }

        if (settingsIndex_ < settingsScroll_) settingsScroll_ = settingsIndex_;
        else if (settingsIndex_ >= settingsScroll_ + 4) settingsScroll_ = settingsIndex_ - 3;
        return;
    }

    int delta = 0;
    if (ev == InputEvent::ROTATE_RIGHT) delta = 1;
    else if (ev == InputEvent::ROTATE_LEFT) delta = -1;

    if (delta != 0) {
        switch (settingsIndex_) {
            case 0: {
                int v = static_cast<int>(cfg.brightness) + delta * 10;
                if (v < 10) v = 10;
                if (v > 100) v = 100;
                cfg.brightness = static_cast<uint8_t>(v);
                applySettingsLive();
                haptic_.click();
                break;
            }
            case 1: {
                int v = (static_cast<int>(cfg.wallpaperId) + delta + SettingsManager::WALLPAPER_COUNT) % SettingsManager::WALLPAPER_COUNT;
                cfg.wallpaperId = static_cast<uint8_t>(v);
                haptic_.click();
                break;
            }
            case 2:
                cfg.hapticEnabled = !cfg.hapticEnabled;
                applySettingsLive();
                if (cfg.hapticEnabled) haptic_.click();
                break;
            case 3: {
                int v = static_cast<int>(cfg.hapticIntensity) + delta * 20;
                if (v < 20) v = 20;
                if (v > 100) v = 100;
                cfg.hapticIntensity = static_cast<uint8_t>(v);
                applySettingsLive();
                haptic_.click();
                break;
            }
            case 4: {
                int v = static_cast<int>(cfg.hapticDurationMs) + delta * 20;
                if (v < 20) v = 20;
                if (v > 120) v = 120;
                cfg.hapticDurationMs = static_cast<uint16_t>(v);
                applySettingsLive();
                haptic_.click();
                break;
            }
            case 6:
                cfg.clock24h = !cfg.clock24h;
                haptic_.click();
                break;
            case 7:
                cfg.wifiEnabled = !cfg.wifiEnabled;
                wifi_.applyEnabled(cfg.wifiEnabled);
                haptic_.click();
                break;
            case 8:
                cfg.bleEnabled = !cfg.bleEnabled;
                ble_.setEnabled(cfg.bleEnabled);
                haptic_.click();
                break;
            case 9: {
                static const uint16_t TIMEOUTS[5] = {0, 15, 30, 60, 120};
                int curIdx = 2;
                for (int k = 0; k < 5; ++k) {
                    if (cfg.screenTimeoutSec == TIMEOUTS[k]) { curIdx = k; break; }
                }
                curIdx = (curIdx + delta + 5) % 5;
                cfg.screenTimeoutSec = TIMEOUTS[curIdx];
                lastActivityMs_ = millis();
                haptic_.click();
                break;
            }
            case 10:
                cfg.screenRotation = (cfg.screenRotation == 3) ? 1 : 3;
                display_.setRotation(cfg.screenRotation);
                haptic_.click();
                break;
            default:
                break;
        }
    } else if (ev == InputEvent::PRESS || ev == InputEvent::LONG_PRESS) {
        settingsEditing_ = false;
        bool saved = settings_.save();
        Serial.printf("[NVS] Settings saved=%s (BL=%u%%, Wall=%u, Hap=%d, WiFi=%d, BLE=%d)\n",
                      saved ? "OK" : "FAIL",
                      cfg.brightness, cfg.wallpaperId, cfg.hapticEnabled,
                      cfg.wifiEnabled, cfg.bleEnabled);
        haptic_.confirm();
    }
}

void UIManager::enterClockSet() {
    editDt_ = clock_.now();
    clockField_ = 0;
    screen_ = ScreenId::CLOCK_SET;
}

void UIManager::saveClockSet() {
    uint8_t maxD = CalendarManager::daysInMonth(editDt_.year, editDt_.month);
    if (editDt_.day > maxD) editDt_.day = maxD;
    clock_.setDateTime(editDt_.year, editDt_.month, editDt_.day, editDt_.hour, editDt_.minute, 0);

    AppSettings& cfg = settings_.get();
    cfg.savedYear   = editDt_.year;
    cfg.savedMonth  = editDt_.month;
    cfg.savedDay    = editDt_.day;
    cfg.savedHour   = editDt_.hour;
    cfg.savedMinute = editDt_.minute;
    settings_.save();

    calendar_.setView(editDt_.year, editDt_.month);
    Serial.printf("[CLOCK] Set & saved to NVS: %04u-%02u-%02u %02u:%02u\n",
                  editDt_.year, editDt_.month, editDt_.day, editDt_.hour, editDt_.minute);
    screen_ = ScreenId::SETTINGS;
}

void UIManager::handleClockSetInput(InputEvent ev) {
    int delta = 0;
    if (ev == InputEvent::ROTATE_RIGHT) delta = 1;
    else if (ev == InputEvent::ROTATE_LEFT) delta = -1;

    if (delta != 0) {
        switch (clockField_) {
            case 0: editDt_.hour = static_cast<uint8_t>((editDt_.hour + delta + 24) % 24); break;
            case 1: editDt_.minute = static_cast<uint8_t>((editDt_.minute + delta + 60) % 60); break;
            case 2: {
                uint8_t maxD = CalendarManager::daysInMonth(editDt_.year, editDt_.month);
                int d = static_cast<int>(editDt_.day) + delta;
                if (d < 1) d = maxD;
                if (d > maxD) d = 1;
                editDt_.day = static_cast<uint8_t>(d);
                break;
            }
            case 3: {
                int m = static_cast<int>(editDt_.month) + delta;
                if (m < 1) m = 12;
                if (m > 12) m = 1;
                editDt_.month = static_cast<uint8_t>(m);
                uint8_t maxD = CalendarManager::daysInMonth(editDt_.year, editDt_.month);
                if (editDt_.day > maxD) editDt_.day = maxD;
                break;
            }
            case 4: {
                int y = static_cast<int>(editDt_.year) + delta;
                if (y < 2024) y = 2024;
                if (y > 2099) y = 2099;
                editDt_.year = static_cast<uint16_t>(y);
                uint8_t maxD = CalendarManager::daysInMonth(editDt_.year, editDt_.month);
                if (editDt_.day > maxD) editDt_.day = maxD;
                break;
            }
        }
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        if (clockField_ < 4) {
            clockField_++;
            haptic_.click();
        } else {
            saveClockSet();
            haptic_.confirm();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        saveClockSet();
        haptic_.confirm();
    }
}

// ==================== RENDERING ====================

void UIManager::render() {
    if (!display_.hasCanvas()) return;
    TFT_eSprite& s = display_.canvas();

    switch (screen_) {
        case ScreenId::HOME:       drawHome(s);      break;
        case ScreenId::CALENDAR:   drawCalendar(s);  break;
        case ScreenId::SENSORS:    drawSensors(s);   break;
        case ScreenId::CONNECT:    drawConnect(s);   break;
        case ScreenId::HA_LIST:    drawHaList(s);    break;
        case ScreenId::HA_CONTROL: drawHaControl(s); break;
        case ScreenId::MENU:       drawMenu(s);      break;
        case ScreenId::SETTINGS:   drawSettings(s);  break;
        case ScreenId::CLOCK_SET:  drawClockSet(s);  break;
    }
    display_.pushCanvas();
}

void UIManager::drawWallpaper(TFT_eSprite& s, uint8_t wallpaperId) {
    const int W = DisplayDriver::WIDTH;
    const int H = DisplayDriver::HEIGHT;

    switch (wallpaperId) {
        case 0: {
            for (int y = 0; y < H; ++y) {
                uint8_t b = static_cast<uint8_t>(20 + (y * 38) / H);
                uint8_t g = static_cast<uint8_t>(8 + (y * 16) / H);
                uint8_t r = static_cast<uint8_t>(4 + (y * 10) / H);
                s.drawFastHLine(0, y, W, s.color565(r, g, b));
            }
            static const int16_t stars[][2] = {
                {18, 28}, {52, 34}, {95, 24}, {148, 30}, {212, 26},
                {30, 62}, {222, 54}, {198, 82}, {16, 92}, {175, 42}
            };
            for (const auto& pt : stars) s.drawPixel(pt[0], pt[1], TFT_LIGHTGREY);
            break;
        }
        case 1: {
            s.fillSprite(s.color565(4, 16, 22));
            uint16_t gridCol = s.color565(12, 52, 66);
            for (int x = 0; x < W; x += 24) s.drawFastVLine(x, 18, H - 18, gridCol);
            for (int y = 24; y < H; y += 22) s.drawFastHLine(0, y, W, gridCol);
            break;
        }
        case 2: {
            for (int y = 0; y < H; ++y) {
                uint8_t r = static_cast<uint8_t>(18 + (y * 92) / H);
                uint8_t g = static_cast<uint8_t>(10 + (y * 34) / H);
                uint8_t b = static_cast<uint8_t>(44 - (y * 28) / H);
                s.drawFastHLine(0, y, W, s.color565(r, g, b));
            }
            break;
        }
        default: {
            s.fillSprite(TFT_BLACK);
            s.drawFastHLine(12, 98, W - 24, s.color565(36, 48, 60));
            break;
        }
    }
}

void UIManager::drawStatusBar(TFT_eSprite& s) {
    s.fillRect(0, 0, DisplayDriver::WIDTH, 18, COL_BAR_BG);

    uint16_t wCol = COL_MUTED;
    if (wifi_.state() == WiFiState::CONNECTED) wCol = COL_GREEN_SOFT;
    else if (wifi_.state() == WiFiState::CONNECTING) wCol = TFT_YELLOW;
    else if (wifi_.state() == WiFiState::FAILED || wifi_.state() == WiFiState::NO_SSID) wCol = COL_SUNDAY;

    char wBuf[16];
    snprintf(wBuf, sizeof(wBuf), "W:%s", wifi_.stateShort());
    s.setTextDatum(TL_DATUM);
    s.setTextColor(wCol, COL_BAR_BG);
    s.drawString(wBuf, 5, 2, 2);

    uint16_t bCol = COL_MUTED;
    if (ble_.state() == BleState::CONNECTED) bCol = COL_GREEN_SOFT;
    else if (ble_.state() == BleState::ADVERTISING) bCol = COL_ACCENT;

    char bBuf[16];
    snprintf(bBuf, sizeof(bBuf), "B:%s", ble_.stateShort());
    s.setTextColor(bCol, COL_BAR_BG);
    s.drawString(bBuf, 82, 2, 2);

    PowerStatus ps = power_.readStatus();
    char pwrBuf[20];
    power_.formatShort(pwrBuf, sizeof(pwrBuf));
    uint16_t pCol = COL_GREEN_SOFT;
    if (ps.charging) pCol = TFT_YELLOW;
    else if (ps.hasBatteryMonitor && ps.batteryPercent >= 0 && ps.batteryPercent <= 25) pCol = COL_SUNDAY;
    s.setTextDatum(TR_DATUM);
    s.setTextColor(pCol, COL_BAR_BG);
    s.drawString(pwrBuf, DisplayDriver::WIDTH - 5, 2, 2);
}

void UIManager::drawHome(TFT_eSprite& s) {
    const AppSettings& cfg = settings_.get();
    drawWallpaper(s, cfg.wallpaperId);
    drawStatusBar(s);

    DateTime dt = clock_.now();
    uint8_t dispHour = dt.hour;
    const char* ampm = "";
    if (!cfg.clock24h) {
        ampm = (dt.hour >= 12) ? "PM" : "AM";
        dispHour = dt.hour % 12;
        if (dispHour == 0) dispHour = 12;
    }

    char timeBuf[8];
    snprintf(timeBuf, sizeof(timeBuf), "%02u:%02u", dispHour, dt.minute);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE);
    s.drawString(timeBuf, 104, 48, 6);

    char secBuf[8];
    snprintf(secBuf, sizeof(secBuf), ":%02u", dt.second);
    s.setTextDatum(TL_DATUM);
    s.setTextColor(COL_ACCENT);
    s.drawString(secBuf, 184, 30, 2);
    if (ampm[0] != '\0') {
        s.setTextColor(TFT_YELLOW);
        s.drawString(ampm, 186, 48, 2);
    }

    char dateBuf[24];
    snprintf(dateBuf, sizeof(dateBuf), "%s, %02u/%02u/%04u",
             ClockManager::weekdayShort(dt.weekday), dt.day, dt.month, dt.year);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_YELLOW);
    s.drawString(dateBuf, 120, 84, 2);

    s.fillRoundRect(6, 102, 228, 26, 6, COL_CARD_BG);
    s.drawRoundRect(6, 102, 228, 26, 6, s.color565(50, 70, 90));

    const SensorData& d = sensors_.data();
    char sBuf[40];
    s.setTextDatum(ML_DATUM);
    if (d.bmpReady) {
        s.setTextColor(TFT_WHITE, COL_CARD_BG);
        snprintf(sBuf, sizeof(sBuf), "%.1f C", d.temperatureC);
        s.drawString(sBuf, 16, 115, 2);

        s.setTextDatum(MR_DATUM);
        s.setTextColor(COL_ACCENT, COL_CARD_BG);
        snprintf(sBuf, sizeof(sBuf), "%.1f hPa", d.pressureHpa);
        s.drawString(sBuf, 224, 115, 2);
    } else {
        s.setTextDatum(MC_DATUM);
        s.setTextColor(TFT_RED, COL_CARD_BG);
        s.drawString("BMP280 ERR", 120, 115, 2);
    }
}

void UIManager::drawCalendar(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);

    DateTime today = clock_.now();
    uint16_t vy = calendar_.viewYear();
    uint8_t  vm = calendar_.viewMonth();

    s.fillRect(0, 0, DisplayDriver::WIDTH, 20, COL_BAR_BG);
    char hdr[24];
    snprintf(hdr, sizeof(hdr), "< %s %04u >", ClockManager::monthShort(vm), vy);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(TFT_WHITE, COL_BAR_BG);
    s.drawString(hdr, 6, 10, 2);

    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG);
    s.drawString("Hold:Home", DisplayDriver::WIDTH - 6, 10, 1);

    static const char* WD[7] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};
    const int colW = 33;
    const int x0 = 5;
    s.setTextDatum(MC_DATUM);
    for (int c = 0; c < 7; ++c) {
        s.setTextColor(c == 6 ? COL_SUNDAY : COL_ACCENT, COL_BG_DARK);
        s.drawString(WD[c], x0 + c * colW + colW / 2, 28, 1);
    }
    s.drawFastHLine(4, 35, DisplayDriver::WIDTH - 8, s.color565(40, 55, 70));

    uint8_t firstCol = CalendarManager::firstWeekdayMonFirst(vy, vm);
    uint8_t days = CalendarManager::daysInMonth(vy, vm);

    const int y0 = 38;
    const int rowH = 16;
    char dayBuf[4];

    for (uint8_t d = 1; d <= days; ++d) {
        int slot = firstCol + (d - 1);
        int row = slot / 7;
        int col = slot % 7;
        int cx = x0 + col * colW + colW / 2;
        int cy = y0 + row * rowH + rowH / 2;

        bool isToday = (vy == today.year && vm == today.month && d == today.day);
        snprintf(dayBuf, sizeof(dayBuf), "%u", d);

        if (isToday) {
            s.fillRoundRect(x0 + col * colW + 3, y0 + row * rowH + 1, colW - 6, rowH - 2, 4, COL_ACCENT);
            s.setTextColor(TFT_BLACK, COL_ACCENT);
        } else {
            s.setTextColor(col == 6 ? COL_SUNDAY : TFT_WHITE, COL_BG_DARK);
        }
        s.drawString(dayBuf, cx, cy, 2);
    }
}

void UIManager::drawSensors(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    drawStatusBar(s);

    const SensorData& d = sensors_.data();
    char buf[44];

    s.fillRoundRect(6, 24, 228, 46, 6, COL_CARD_BG);
    s.setTextDatum(TL_DATUM);
    s.setTextColor(COL_ACCENT, COL_CARD_BG);
    s.drawString("BMP280 (0x77)", 12, 28, 2);
    if (d.bmpReady) {
        s.setTextColor(TFT_WHITE, COL_CARD_BG);
        snprintf(buf, sizeof(buf), "T: %.2f C   P: %.1f hPa", d.temperatureC, d.pressureHpa);
        s.drawString(buf, 12, 48, 2);
    } else {
        s.setTextColor(TFT_RED, COL_CARD_BG);
        s.drawString("Sensor offline", 12, 48, 2);
    }

    s.fillRoundRect(6, 76, 228, 53, 6, COL_CARD_BG);
    s.setTextColor(TFT_YELLOW, COL_CARD_BG);
    s.drawString("QMI8658C (0x6B)", 12, 80, 2);
    if (d.qmiReady) {
        s.setTextColor(TFT_WHITE, COL_CARD_BG);
        snprintf(buf, sizeof(buf), "A: %.2f  %.2f  %.2f g", d.ax, d.ay, d.az);
        s.drawString(buf, 12, 97, 2);
        s.setTextColor(TFT_LIGHTGREY, COL_CARD_BG);
        snprintf(buf, sizeof(buf), "G: %.1f  %.1f  %.1f dps", d.gx, d.gy, d.gz);
        s.drawString(buf, 12, 113, 1);
    } else {
        s.setTextColor(TFT_RED, COL_CARD_BG);
        s.drawString("Sensor offline", 12, 98, 2);
    }
}

void UIManager::drawConnect(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    drawStatusBar(s);

    const AppSettings& cfg = settings_.get();
    char buf[48];

    s.fillRoundRect(6, 23, 228, 44, 6, COL_CARD_BG);
    s.setTextDatum(TL_DATUM);
    s.setTextColor(TFT_YELLOW, COL_CARD_BG);
    snprintf(buf, sizeof(buf), "WiFi: %s  NTP:%s", wifi_.stateShort(), wifi_.isNtpSynced() ? "OK" : "--");
    s.drawString(buf, 12, 27, 2);

    s.setTextColor(TFT_WHITE, COL_CARD_BG);
    if (wifi_.isConnected()) {
        snprintf(buf, sizeof(buf), "IP: %s (%lddBm)", wifi_.ipString().c_str(), static_cast<long>(wifi_.rssi()));
    } else if (cfg.wifiSsid[0] != '\0') {
        snprintf(buf, sizeof(buf), "SSID: %.18s", cfg.wifiSsid);
    } else {
        snprintf(buf, sizeof(buf), "No SSID (use Serial CLI)");
    }
    s.drawString(buf, 12, 46, 2);

    s.fillRoundRect(6, 72, 228, 58, 6, COL_CARD_BG);
    s.setTextColor(COL_ACCENT, COL_CARD_BG);
    snprintf(buf, sizeof(buf), "BLE: %s  ACK: %s", ble_.stateShort(), ble_.ackShort());
    s.drawString(buf, 12, 76, 2);

    s.setTextColor(TFT_WHITE, COL_CARD_BG);
    if (ble_.state() == BleState::CONNECTED) {
        snprintf(buf, sizeof(buf), "TX#%lu | ACKs:%lu | Press:Send",
                 static_cast<unsigned long>(ble_.txSeq()),
                 static_cast<unsigned long>(ble_.ackCount()));
        s.drawString(buf, 12, 95, 1);
        snprintf(buf, sizeof(buf), "RX: %.28s", ble_.lastRx()[0] ? ble_.lastRx() : "(none)");
        s.setTextColor(COL_GREEN_SOFT, COL_CARD_BG);
        s.drawString(buf, 12, 110, 1);
    } else if (ble_.state() == BleState::ADVERTISING) {
        s.drawString("Name: TS-ESP32-S3 (NUS)", 12, 95, 2);
        s.setTextColor(COL_MUTED, COL_CARD_BG);
        s.drawString("Connect phone & send ACK", 12, 114, 1);
    } else {
        s.setTextColor(COL_MUTED, COL_CARD_BG);
        s.drawString("Press encoder to enable BLE", 12, 98, 2);
    }
}

void UIManager::drawHaList(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    int count = ha_.entityCount();
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "HA: %s (%d)", ha_.stateShort(), count);
    uint16_t hdrCol = (ha_.state() == HaState::ERROR) ? COL_SUNDAY :
                      (ha_.isWsConnected() ? COL_GREEN_SOFT : TFT_WHITE);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(hdrCol, COL_BAR_BG);
    s.drawString(hdr, 6, 11, 2);

    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG);
    s.drawString("Hold:Menu", DisplayDriver::WIDTH - 6, 11, 1);

    int totalRows = count + 1;
    for (int row = 0; row < 4; ++row) {
        int idx = haScroll_ + row;
        if (idx >= totalRows) break;

        int y = 27 + row * 26;
        bool sel = (idx == haIndex_);
        uint16_t bg = sel ? COL_HIGHLIGHT : COL_CARD_BG;
        s.fillRoundRect(6, y, DisplayDriver::WIDTH - 16, 22, 5, bg);

        if (idx == count) {
            s.setTextDatum(MC_DATUM);
            s.setTextColor(sel ? TFT_WHITE : COL_ACCENT, bg);
            s.drawString("[ Reload Entities ]", (DisplayDriver::WIDTH - 6) / 2, y + 11, 2);
        } else {
            HaEntity e;
            if (ha_.getEntity(idx, e)) {
                char nameBuf[20];
                snprintf(nameBuf, sizeof(nameBuf), "%.17s", e.friendlyName);
                s.setTextDatum(ML_DATUM);
                s.setTextColor(sel ? TFT_WHITE : TFT_LIGHTGREY, bg);
                s.drawString(nameBuf, 12, y + 11, 2);

                bool isOn = (strcmp(e.state, "on") == 0 || strcmp(e.state, "open") == 0);
                uint16_t stCol = isOn ? COL_GREEN_SOFT : COL_MUTED;
                if (sel && isOn) stCol = TFT_YELLOW;
                else if (sel) stCol = TFT_WHITE;

                s.setTextDatum(MR_DATUM);
                s.setTextColor(stCol, bg);
                s.drawString(e.state, DisplayDriver::WIDTH - 16, y + 11, 2);
            }
        }
    }

    if (totalRows > 4) {
        int trackH = 102;
        int thumbH = (trackH * 4) / totalRows;
        if (thumbH < 12) thumbH = 12;
        int thumbY = 27 + (haScroll_ * (trackH - thumbH)) / (totalRows - 4);
        s.drawFastVLine(DisplayDriver::WIDTH - 5, 27, trackH, s.color565(40, 50, 60));
        s.fillRect(DisplayDriver::WIDTH - 6, thumbY, 3, thumbH, COL_ACCENT);
    }
}

void UIManager::drawHaControl(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    HaEntity e;
    if (!ha_.getEntity(haIndex_, e)) {
        screen_ = ScreenId::HA_LIST;
        return;
    }

    char hdr[28];
    snprintf(hdr, sizeof(hdr), "HA %s", HAManager::domainName(e.domain));
    s.setTextDatum(ML_DATUM);
    s.setTextColor(TFT_WHITE, COL_BAR_BG);
    s.drawString(hdr, 8, 11, 2);

    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG);
    s.drawString("Hold:Back", DisplayDriver::WIDTH - 8, 11, 1);

    // Entity name + ID
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, COL_BG_DARK);
    s.drawString(e.friendlyName, 120, 38, 2);

    s.setTextColor(COL_MUTED, COL_BG_DARK);
    s.drawString(e.entityId, 120, 55, 1);

    // State badge
    bool active = (strcmp(e.state, "on") == 0 || strcmp(e.state, "open") == 0);
    uint16_t badgeCol = active ? COL_GREEN_SOFT : COL_CARD_BG;
    s.fillRoundRect(50, 68, 140, 28, 8, badgeCol);
    s.setTextColor(active ? TFT_BLACK : TFT_WHITE, badgeCol);
    char stBuf[24];
    snprintf(stBuf, sizeof(stBuf), "STATE: %s", e.state);
    s.drawString(stBuf, 120, 82, 2);

    // Action hint
    const char* actionLabel = (e.domain == HaDomain::COVER)
                                  ? (active ? "Press: CLOSE" : "Press: OPEN")
                                  : (active ? "Press: TURN OFF" : "Press: TURN ON");
    s.fillRoundRect(30, 104, 180, 22, 6, COL_HIGHLIGHT);
    s.setTextColor(TFT_WHITE, COL_HIGHLIGHT);
    s.drawString(actionLabel, 120, 115, 2);
}

void UIManager::drawMenu(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(TFT_WHITE, COL_BAR_BG);
    s.drawString("MAIN MENU", 8, 11, 2);

    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG);
    s.drawString("Hold:Back", DisplayDriver::WIDTH - 8, 11, 1);

    static const char* ITEMS[MENU_COUNT] = {
        "Home (Clock)",
        "Home Assistant",
        "Calendar",
        "Sensors",
        "Connect (WiFi/BLE)",
        "Settings"
    };

    for (int row = 0; row < 4; ++row) {
        int idx = menuScroll_ + row;
        if (idx >= MENU_COUNT) break;
        int y = 27 + row * 26;
        bool sel = (idx == menuIndex_);
        uint16_t bg = sel ? COL_HIGHLIGHT : COL_CARD_BG;
        s.fillRoundRect(8, y, DisplayDriver::WIDTH - 18, 22, 5, bg);
        s.setTextDatum(ML_DATUM);
        s.setTextColor(sel ? TFT_WHITE : TFT_LIGHTGREY, bg);
        s.drawString(ITEMS[idx], 18, y + 11, 2);
        if (sel) {
            s.setTextDatum(MR_DATUM);
            s.drawString(">", DisplayDriver::WIDTH - 18, y + 11, 2);
        }
    }

    int trackH = 102;
    int thumbH = (trackH * 4) / MENU_COUNT;
    int thumbY = 27 + (menuScroll_ * (trackH - thumbH)) / (MENU_COUNT - 4);
    s.drawFastVLine(DisplayDriver::WIDTH - 5, 27, trackH, s.color565(40, 50, 60));
    s.fillRect(DisplayDriver::WIDTH - 6, thumbY, 3, thumbH, COL_ACCENT);
}

void UIManager::drawSettings(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(TFT_WHITE, COL_BAR_BG);
    s.drawString(settingsEditing_ ? "SETTINGS (EDIT)" : "SETTINGS (NVS)", 8, 11, 2);

    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG);
    s.drawString(settingsEditing_ ? "Press:Save" : "Hold:Menu", DisplayDriver::WIDTH - 8, 11, 1);

    const AppSettings& cfg = settings_.get();
    static const char* LABELS[SETTINGS_COUNT] = {
        "Brightness",
        "Wallpaper",
        "Haptic",
        "Vib Power",
        "Vib Time",
        "Set Clock",
        "Clock Mode",
        "WiFi",
        "BLE",
        "Screen Off",
        "Rotate"
    };

    char valBuf[20];
    for (int row = 0; row < 4; ++row) {
        int idx = settingsScroll_ + row;
        if (idx >= SETTINGS_COUNT) break;

        switch (idx) {
            case 0: snprintf(valBuf, sizeof(valBuf), "%u%%", cfg.brightness); break;
            case 1: snprintf(valBuf, sizeof(valBuf), "%s", SettingsManager::wallpaperName(cfg.wallpaperId)); break;
            case 2: snprintf(valBuf, sizeof(valBuf), "%s", cfg.hapticEnabled ? "ON" : "OFF"); break;
            case 3: snprintf(valBuf, sizeof(valBuf), "%u%%", cfg.hapticIntensity); break;
            case 4: snprintf(valBuf, sizeof(valBuf), "%ums", cfg.hapticDurationMs); break;
            case 5: snprintf(valBuf, sizeof(valBuf), "Edit >"); break;
            case 6: snprintf(valBuf, sizeof(valBuf), "%s", cfg.clock24h ? "24H" : "12H"); break;
            case 7: snprintf(valBuf, sizeof(valBuf), "%s", cfg.wifiEnabled ? "ON" : "OFF"); break;
            case 8: snprintf(valBuf, sizeof(valBuf), "%s", cfg.bleEnabled ? "ON" : "OFF"); break;
            case 9:
                if (cfg.screenTimeoutSec == 0) snprintf(valBuf, sizeof(valBuf), "OFF");
                else snprintf(valBuf, sizeof(valBuf), "%us", cfg.screenTimeoutSec);
                break;
            case 10:
                snprintf(valBuf, sizeof(valBuf), "%s", cfg.screenRotation == 3 ? "180 deg" : "0 deg");
                break;
        }

        int y = 27 + row * 26;
        bool sel = (idx == settingsIndex_);
        uint16_t rowBg = sel ? (settingsEditing_ ? COL_EDIT_BG : COL_HIGHLIGHT) : COL_CARD_BG;
        s.fillRoundRect(6, y, DisplayDriver::WIDTH - 16, 22, 5, rowBg);

        s.setTextDatum(ML_DATUM);
        s.setTextColor(sel ? TFT_WHITE : TFT_LIGHTGREY, rowBg);
        s.drawString(LABELS[idx], 14, y + 11, 2);

        s.setTextDatum(MR_DATUM);
        s.setTextColor(sel ? TFT_WHITE : COL_ACCENT, rowBg);
        s.drawString(valBuf, DisplayDriver::WIDTH - 16, y + 11, 2);
    }

    int trackH = 102;
    int thumbH = (trackH * 4) / SETTINGS_COUNT;
    int thumbY = 27 + (settingsScroll_ * (trackH - thumbH)) / (SETTINGS_COUNT - 4);
    s.drawFastVLine(DisplayDriver::WIDTH - 5, 27, trackH, s.color565(40, 50, 60));
    s.fillRect(DisplayDriver::WIDTH - 6, thumbY, 3, thumbH, COL_ACCENT);
}

void UIManager::drawClockSet(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(TFT_WHITE, COL_BAR_BG);
    s.drawString("SET CLOCK", 8, 11, 2);

    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG);
    s.drawString("Hold:Save", DisplayDriver::WIDTH - 8, 11, 1);

    char buf[8];
    const int ty = 48;
    uint16_t hBg = (clockField_ == 0) ? COL_EDIT_BG : COL_CARD_BG;
    uint16_t mBg = (clockField_ == 1) ? COL_EDIT_BG : COL_CARD_BG;
    s.fillRoundRect(52, ty - 16, 56, 32, 6, hBg);
    s.fillRoundRect(132, ty - 16, 56, 32, 6, mBg);

    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, hBg);
    snprintf(buf, sizeof(buf), "%02u", editDt_.hour);
    s.drawString(buf, 80, ty, 4);

    s.setTextColor(TFT_WHITE, COL_BG_DARK);
    s.drawString(":", 120, ty, 4);

    s.setTextColor(TFT_WHITE, mBg);
    snprintf(buf, sizeof(buf), "%02u", editDt_.minute);
    s.drawString(buf, 160, ty, 4);

    const int dy = 92;
    uint16_t dBg  = (clockField_ == 2) ? COL_EDIT_BG : COL_CARD_BG;
    uint16_t moBg = (clockField_ == 3) ? COL_EDIT_BG : COL_CARD_BG;
    uint16_t yBg  = (clockField_ == 4) ? COL_EDIT_BG : COL_CARD_BG;

    s.fillRoundRect(16, dy - 13, 46, 26, 5, dBg);
    s.fillRoundRect(78, dy - 13, 46, 26, 5, moBg);
    s.fillRoundRect(140, dy - 13, 84, 26, 5, yBg);

    s.setTextColor(TFT_WHITE, dBg);
    snprintf(buf, sizeof(buf), "%02u", editDt_.day);
    s.drawString(buf, 39, dy, 2);

    s.setTextColor(COL_MUTED, COL_BG_DARK);
    s.drawString("/", 70, dy, 2);

    s.setTextColor(TFT_WHITE, moBg);
    snprintf(buf, sizeof(buf), "%02u", editDt_.month);
    s.drawString(buf, 101, dy, 2);

    s.setTextColor(COL_MUTED, COL_BG_DARK);
    s.drawString("/", 132, dy, 2);

    s.setTextColor(TFT_WHITE, yBg);
    snprintf(buf, sizeof(buf), "%04u", editDt_.year);
    s.drawString(buf, 182, dy, 2);

    s.setTextColor(COL_ACCENT, COL_BG_DARK);
    s.drawString(clockField_ == 4 ? "Press to SAVE" : "Rotate:Adj  Press:Next", 120, 122, 1);
}
