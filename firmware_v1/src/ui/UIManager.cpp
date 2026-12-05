#include "UIManager.h"
#include "ui/fonts/vn_font_14.h"
#include "ui/fonts/vn_font_16.h"
#include "ui/fonts/vn_clock_54.h"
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
    constexpr uint16_t COL_GREEN_BG   = 0x1B86;
    constexpr uint16_t COL_OFF_BG     = 0x2945;

    const char* vnWeekdayName(uint8_t dowSun0) {
        static const char* kNames[7] = {
            "Chủ Nhật", "Thứ 2", "Thứ 3", "Thứ 4", "Thứ 5", "Thứ 6", "Thứ 7"
        };
        return kNames[dowSun0 % 7];
    }

    const char* vnHaStateLabel(const HaEntity& e, bool& outActive) {
        if (e.domain == HaDomain::COVER) {
            outActive = (strcmp(e.state, "open") == 0 || strcmp(e.state, "opening") == 0);
            return outActive ? "MỞ" : "ĐÓNG";
        }
        if (e.domain == HaDomain::SCRIPT || e.domain == HaDomain::SCENE) {
            outActive = (strcmp(e.state, "on") == 0);
            return "CHẠY";
        }
        if (e.domain == HaDomain::BUTTON) {
            outActive = false;
            return "BẤM";
        }
        outActive = (strcmp(e.state, "on") == 0);
        return outActive ? "BẬT" : "TẮT";
    }

    void truncateUtf8Px(TFT_eSprite& s, const char* src, int maxPx, char* dst, size_t dstSize) {
        if (!dst || dstSize == 0) return;
        if (!src) { dst[0] = '\0'; return; }

        strncpy(dst, src, dstSize - 1);
        dst[dstSize - 1] = '\0';
        if (s.textWidth(dst) <= maxPx) return;

        size_t len = strlen(dst);
        while (len > 0) {
            len--;
            while (len > 0 && (static_cast<uint8_t>(dst[len]) & 0xC0) == 0x80) {
                len--;
            }
            dst[len] = '\0';
            if (len + 4 < dstSize) {
                char probe[72];
                snprintf(probe, sizeof(probe), "%s…", dst);
                if (s.textWidth(probe) <= maxPx) {
                    strncpy(dst, probe, dstSize - 1);
                    dst[dstSize - 1] = '\0';
                    return;
                }
            }
        }
    }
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

void UIManager::useFont(TFT_eSprite& s, FontSlot slot) {
    if (loadedFont_ == slot) return;
    if (loadedFont_ != FontSlot::NONE) {
        s.unloadFont();
    }
    if (slot == FontSlot::VN14) {
        s.loadFont(vn_font_14);
    } else if (slot == FontSlot::VN16) {
        s.loadFont(vn_font_16);
    } else if (slot == FontSlot::CLOCK54) {
        s.loadFont(vn_clock_54);
    }
    loadedFont_ = slot;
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

void UIManager::openQuickMenu() {
    menuIndex_ = 0;
    menuScroll_ = 0;
    screen_ = ScreenId::MENU;
    haptic_.confirm();
}

void UIManager::handleInput(InputEvent ev) {
    if (ev == InputEvent::NONE) return;

    if (display_.isAsleep()) {
        notifyActivity();
        haptic_.click();
        return;
    }
    lastActivityMs_ = millis();

    switch (screen_) {
        case ScreenId::HOME:            handleHomeInput(ev);           break;
        case ScreenId::CALENDAR:        handleCalendarInput(ev);       break;
        case ScreenId::HA_LIST:         handleHaListInput(ev);         break;
        case ScreenId::MENU:            handleMenuInput(ev);           break;
        case ScreenId::CALENDAR_DETAIL: handleCalendarDetailInput(ev); break;
        case ScreenId::SENSORS:         handleSensorsInput(ev);        break;
        case ScreenId::CONNECT:         handleConnectInput(ev);        break;
        case ScreenId::SETTINGS:        handleSettingsInput(ev);       break;
        case ScreenId::CLOCK_SET:       handleClockSetInput(ev);       break;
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
                         screen_ == ScreenId::CONNECT || screen_ == ScreenId::HA_LIST) ? 500 : 1000;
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
        int cnt = ha_.entityCount();
        haIndex_ = (cnt > 0) ? (cnt - 1) : 0;
        haScroll_ = (haIndex_ >= 4) ? (haIndex_ - 3) : 0;
        screen_ = ScreenId::HA_LIST;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        AppSettings& cfg = settings_.get();
        cfg.wallpaperId = (cfg.wallpaperId + 1) % SettingsManager::WALLPAPER_COUNT;
        settings_.save();
        haptic_.click();
    } else if (ev == InputEvent::LONG_PRESS) {
        openQuickMenu();
    }
}

void UIManager::handleCalendarInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        haIndex_ = 0;
        haScroll_ = 0;
        screen_ = ScreenId::HA_LIST;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        screen_ = ScreenId::HOME;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        DateTime dt = clock_.now();
        calendar_.setView(dt.year, dt.month);
        screen_ = ScreenId::CALENDAR_DETAIL;
        haptic_.click();
    } else if (ev == InputEvent::LONG_PRESS) {
        openQuickMenu();
    }
}

void UIManager::handleHaListInput(InputEvent ev) {
    int count = ha_.entityCount();
    if (haIndex_ >= count) haIndex_ = (count > 0) ? (count - 1) : 0;
    if (haIndex_ < 0) haIndex_ = 0;

    if (ev == InputEvent::ROTATE_RIGHT) {
        if (count == 0 || haIndex_ >= count - 1) {
            screen_ = ScreenId::HOME;
        } else {
            haIndex_++;
        }
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        if (count == 0 || haIndex_ <= 0) {
            DateTime dt = clock_.now();
            calendar_.setView(dt.year, dt.month);
            screen_ = ScreenId::CALENDAR;
        } else {
            haIndex_--;
        }
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        if (count > 0) {
            ha_.requestToggle(haIndex_);
            haptic_.confirm();
        } else {
            ha_.requestReload();
            haptic_.confirm();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        openQuickMenu();
    }

    constexpr int visible = 4;
    if (haIndex_ < haScroll_) haScroll_ = haIndex_;
    if (haIndex_ >= haScroll_ + visible) haScroll_ = haIndex_ - visible + 1;
}

void UIManager::handleMenuInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        menuIndex_ = (menuIndex_ + 1) % MENU_COUNT;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        menuIndex_ = (menuIndex_ - 1 + MENU_COUNT) % MENU_COUNT;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        haptic_.confirm();
        switch (menuIndex_) {
            case 0: {
                DateTime dt = clock_.now();
                calendar_.setView(dt.year, dt.month);
                screen_ = ScreenId::CALENDAR_DETAIL;
                break;
            }
            case 1:
                ha_.requestReload();
                haIndex_ = 0;
                haScroll_ = 0;
                screen_ = ScreenId::HA_LIST;
                break;
            case 2:
                screen_ = ScreenId::SENSORS;
                break;
            case 3:
                screen_ = ScreenId::CONNECT;
                break;
            case 4:
                settingsIndex_ = 0;
                settingsScroll_ = 0;
                settingsEditing_ = false;
                screen_ = ScreenId::SETTINGS;
                break;
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::HOME;
        haptic_.click();
    }

    constexpr int8_t visible = 4;
    if (menuIndex_ < menuScroll_) menuScroll_ = menuIndex_;
    if (menuIndex_ >= menuScroll_ + visible) menuScroll_ = menuIndex_ - visible + 1;
}

void UIManager::handleCalendarDetailInput(InputEvent ev) {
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
        DateTime dt = clock_.now();
        calendar_.setView(dt.year, dt.month);
        screen_ = ScreenId::CALENDAR;
        haptic_.confirm();
    }
}

void UIManager::handleSensorsInput(InputEvent ev) {
    if (ev == InputEvent::PRESS || ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::MENU;
        haptic_.click();
    }
}

void UIManager::handleConnectInput(InputEvent ev) {
    if (ev == InputEvent::PRESS) {
        if (ble_.state() != BleState::OFF) {
            ble_.sendCommand("PING_BTN");
            haptic_.confirm();
        } else if (wifi_.isConnected()) {
            clock_.startNtpSync(7 * 3600);
            haptic_.confirm();
        } else {
            haptic_.click();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::MENU;
        haptic_.click();
    }
}

void UIManager::handleSettingsInput(InputEvent ev) {
    AppSettings& cfg = settings_.get();

    if (!settingsEditing_) {
        if (ev == InputEvent::ROTATE_RIGHT) {
            settingsIndex_ = (settingsIndex_ + 1) % SETTINGS_COUNT;
            haptic_.click();
        } else if (ev == InputEvent::ROTATE_LEFT) {
            settingsIndex_ = (settingsIndex_ - 1 + SETTINGS_COUNT) % SETTINGS_COUNT;
            haptic_.click();
        } else if (ev == InputEvent::PRESS) {
            if (settingsIndex_ == 10) {
                enterClockSet();
                haptic_.confirm();
            } else {
                settingsEditing_ = true;
                haptic_.click();
            }
        } else if (ev == InputEvent::LONG_PRESS) {
            settings_.save();
            screen_ = ScreenId::MENU;
            haptic_.confirm();
        }

        constexpr int8_t visible = 4;
        if (settingsIndex_ < settingsScroll_) settingsScroll_ = settingsIndex_;
        if (settingsIndex_ >= settingsScroll_ + visible) settingsScroll_ = settingsIndex_ - visible + 1;
        return;
    }

    int8_t dir = 0;
    if (ev == InputEvent::ROTATE_RIGHT) dir = 1;
    else if (ev == InputEvent::ROTATE_LEFT) dir = -1;

    if (dir != 0) {
        switch (settingsIndex_) {
            case 0: {
                int val = static_cast<int>(cfg.brightness) + dir * 10;
                if (val < 10) val = 10;
                if (val > 100) val = 100;
                cfg.brightness = static_cast<uint8_t>(val);
                display_.setBrightness(cfg.brightness);
                break;
            }
            case 1:
                cfg.screenRotation = (cfg.screenRotation == 1) ? 3 : 1;
                display_.setRotation(cfg.screenRotation);
                break;
            case 2: {
                static constexpr uint16_t kTimeouts[] = {0, 5, 15, 30, 60, 120};
                int idx = 3;
                for (int i = 0; i < 6; ++i) if (cfg.screenTimeoutSec == kTimeouts[i]) idx = i;
                idx = (idx + dir + 6) % 6;
                cfg.screenTimeoutSec = kTimeouts[idx];
                break;
            }
            case 3:
                cfg.wallpaperId = (cfg.wallpaperId + dir + SettingsManager::WALLPAPER_COUNT) % SettingsManager::WALLPAPER_COUNT;
                break;
            case 4:
                cfg.clock24h = !cfg.clock24h;
                break;
            case 5:
                cfg.hapticEnabled = !cfg.hapticEnabled;
                haptic_.configure(cfg.hapticEnabled, cfg.hapticIntensity, cfg.hapticDurationMs);
                break;
            case 6: {
                int val = static_cast<int>(cfg.hapticIntensity) + dir * 20;
                if (val < 20) val = 20;
                if (val > 100) val = 100;
                cfg.hapticIntensity = static_cast<uint8_t>(val);
                haptic_.configure(cfg.hapticEnabled, cfg.hapticIntensity, cfg.hapticDurationMs);
                break;
            }
            case 7: {
                int val = static_cast<int>(cfg.hapticDurationMs) + dir * 20;
                if (val < 20) val = 20;
                if (val > 120) val = 120;
                cfg.hapticDurationMs = static_cast<uint16_t>(val);
                haptic_.configure(cfg.hapticEnabled, cfg.hapticIntensity, cfg.hapticDurationMs);
                break;
            }
            case 8:
                cfg.wifiEnabled = !cfg.wifiEnabled;
                wifi_.applyEnabled(cfg.wifiEnabled);
                break;
            case 9:
                cfg.bleEnabled = !cfg.bleEnabled;
                ble_.setEnabled(cfg.bleEnabled);
                break;
        }
        haptic_.click();
    } else if (ev == InputEvent::PRESS || ev == InputEvent::LONG_PRESS) {
        settingsEditing_ = false;
        settings_.save();
        haptic_.confirm();
    }
}

void UIManager::enterClockSet() {
    editDt_ = clock_.now();
    clockField_ = 0;
    screen_ = ScreenId::CLOCK_SET;
}

void UIManager::saveClockSet() {
    clock_.setDateTime(editDt_.year, editDt_.month, editDt_.day, editDt_.hour, editDt_.minute, 0);
    AppSettings& cfg = settings_.get();
    cfg.savedYear   = editDt_.year;
    cfg.savedMonth  = editDt_.month;
    cfg.savedDay    = editDt_.day;
    cfg.savedHour   = editDt_.hour;
    cfg.savedMinute = editDt_.minute;
    settings_.save();
    calendar_.setView(editDt_.year, editDt_.month);
}

void UIManager::handleClockSetInput(InputEvent ev) {
    int8_t dir = 0;
    if (ev == InputEvent::ROTATE_RIGHT) dir = 1;
    else if (ev == InputEvent::ROTATE_LEFT) dir = -1;

    if (dir != 0) {
        switch (clockField_) {
            case 0: editDt_.hour = static_cast<uint8_t>((editDt_.hour + dir + 24) % 24); break;
            case 1: editDt_.minute = static_cast<uint8_t>((editDt_.minute + dir + 60) % 60); break;
            case 2: {
                uint8_t maxD = CalendarManager::daysInMonth(editDt_.year, editDt_.month);
                int d = static_cast<int>(editDt_.day) + dir;
                if (d < 1) d = maxD;
                if (d > maxD) d = 1;
                editDt_.day = static_cast<uint8_t>(d);
                break;
            }
            case 3: {
                int m = static_cast<int>(editDt_.month) + dir;
                if (m < 1) m = 12;
                if (m > 12) m = 1;
                editDt_.month = static_cast<uint8_t>(m);
                uint8_t maxD = CalendarManager::daysInMonth(editDt_.year, editDt_.month);
                if (editDt_.day > maxD) editDt_.day = maxD;
                break;
            }
            case 4: {
                int y = static_cast<int>(editDt_.year) + dir;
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
            screen_ = ScreenId::SETTINGS;
            haptic_.confirm();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        saveClockSet();
        screen_ = ScreenId::SETTINGS;
        haptic_.confirm();
    }
}

// ==================== RENDERERS & ICONS ====================

void UIManager::render() {
    TFT_eSprite& s = display_.canvas();
    switch (screen_) {
        case ScreenId::HOME:            drawHome(s);              break;
        case ScreenId::CALENDAR:        drawCalendar(s, false);   break;
        case ScreenId::HA_LIST:         drawHaList(s);            break;
        case ScreenId::MENU:            drawMenu(s);              break;
        case ScreenId::CALENDAR_DETAIL: drawCalendar(s, true);    break;
        case ScreenId::SENSORS:         drawSensors(s);           break;
        case ScreenId::CONNECT:         drawConnect(s);           break;
        case ScreenId::SETTINGS:        drawSettings(s);          break;
        case ScreenId::CLOCK_SET:       drawClockSet(s);          break;
    }
    display_.pushCanvas();
}

uint16_t UIManager::wallpaperBgAt(uint8_t wallpaperId, int y) const {
    switch (wallpaperId) {
        case 0: return 0x0024; // Đêm sao (clean deep navy)
        case 1: return 0x0008; // Lưới số
        case 2: return (y < 72) ? 0x38A9 : 0x5108; // Hoàng hôn
        default: return TFT_BLACK; // Tối giản
    }
}

void UIManager::drawWallpaper(TFT_eSprite& s, uint8_t wallpaperId) {
    switch (wallpaperId) {
        case 0: { // Đêm sao (solid deep navy + subtle stars so smooth fonts blend razor-sharp)
            s.fillSprite(0x0024);
            static constexpr int16_t sx[] = {14, 42, 68, 198, 224, 28, 212, 16, 228};
            static constexpr int16_t sy[] = {30, 38, 27, 32,  42,  86, 88,  98, 96};
            for (size_t i = 0; i < sizeof(sx) / sizeof(sx[0]); ++i) {
                s.drawPixel(sx[i], sy[i], (i % 2 == 0) ? COL_ACCENT : 0xAD55);
            }
            break;
        }
        case 1: { // Lưới số
            s.fillSprite(0x0008);
            for (int x = 0; x < DisplayDriver::WIDTH; x += 24) {
                s.drawFastVLine(x, 22, DisplayDriver::HEIGHT - 22, 0x0149);
            }
            for (int y = 26; y < DisplayDriver::HEIGHT; y += 22) {
                s.drawFastHLine(0, y, DisplayDriver::WIDTH, 0x0149);
            }
            break;
        }
        case 2: { // Hoàng hôn (clean 2-band twilight)
            s.fillRect(0, 0, DisplayDriver::WIDTH, 72, 0x38A9);
            s.fillRect(0, 72, DisplayDriver::WIDTH, DisplayDriver::HEIGHT - 72, 0x5108);
            break;
        }
        default: // Tối giản
            s.fillSprite(TFT_BLACK);
            break;
    }
}

// Crisp 4-bar Wi-Fi signal icon (no text needed!)
void UIManager::drawWifiIcon(TFT_eSprite& s, int x, int y, bool connected, int32_t rssi) {
    // 4 ascending signal bars at (x, y) bottom-aligned, height 10px
    int bars = 0;
    uint16_t col = COL_MUTED;
    if (connected) {
        if (rssi >= -55)      { bars = 4; col = COL_GREEN_SOFT; }
        else if (rssi >= -68) { bars = 3; col = COL_GREEN_SOFT; }
        else if (rssi >= -78) { bars = 2; col = TFT_YELLOW; }
        else                  { bars = 1; col = COL_SUNDAY; }
    }
    for (int i = 0; i < 4; ++i) {
        int bh = 3 + i * 2; // 3, 5, 7, 9
        int bx = x + i * 4;
        int by = y + (10 - bh);
        uint16_t c = (i < bars) ? col : 0x3186;
        s.fillRoundRect(bx, by, 3, bh, 1, c);
    }
    if (!connected) {
        s.drawLine(x, y + 1, x + 14, y + 10, COL_SUNDAY);
    }
}

// Crisp Home Assistant house icon
void UIManager::drawHaIcon(TFT_eSprite& s, int x, int y, bool ok) {
    uint16_t col = ok ? COL_ACCENT : 0x4208;
    // Roof triangle
    s.fillTriangle(x + 6, y, x, y + 5, x + 12, y + 5, col);
    // House body
    s.fillRect(x + 2, y + 5, 9, 6, col);
    // Door cutout
    s.fillRect(x + 5, y + 7, 3, 4, COL_BAR_BG);
}

// Crisp Battery icon with proportional fill + charging indicator
void UIManager::drawBatteryIcon(TFT_eSprite& s, int x, int y, uint8_t pct, bool charging, bool full) {
    uint16_t fillCol = COL_GREEN_SOFT;
    if (charging)      fillCol = TFT_YELLOW;
    else if (full)     fillCol = COL_GREEN_SOFT;
    else if (pct <= 20) fillCol = COL_SUNDAY;
    else if (pct <= 45) fillCol = TFT_YELLOW;

    // Outer body (20x10) + right terminal nub (2x4)
    s.drawRoundRect(x, y, 20, 10, 2, 0xCE79);
    s.fillRect(x + 20, y + 3, 2, 4, 0xCE79);

    int maxW = 16;
    int fw = (static_cast<int>(pct) * maxW) / 100;
    if (fw < 2 && pct > 0) fw = 2;
    if (fw > maxW) fw = maxW;
    s.fillRect(x + 2, y + 2, fw, 6, fillCol);
}

void UIManager::drawPageDots(TFT_eSprite& s, uint8_t activePage, int cx, int cy) {
    for (uint8_t i = 0; i < 3; ++i) {
        int x = cx + (static_cast<int>(i) - 1) * 10;
        if (i == activePage) {
            s.fillCircle(x, cy, 3, COL_ACCENT);
        } else {
            s.fillCircle(x, cy, 2, 0x4208);
        }
    }
}

void UIManager::drawStatusBar(TFT_eSprite& s) {
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    // Left icons: Wi-Fi bars + HA house + BLE dot (if enabled)
    drawWifiIcon(s, 8, 6, wifi_.isConnected(), wifi_.rssi());
    bool haOk = ha_.isWsConnected() || ha_.state() == HaState::READY;
    drawHaIcon(s, 30, 5, haOk);

    if (ble_.state() != BleState::OFF) {
        uint16_t bCol = (ble_.state() == BleState::CONNECTED) ? COL_GREEN_SOFT : 0x5DDF;
        s.fillCircle(51, 11, 3, bCol);
    }

    // Right: Battery percentage + icon
    PowerStatus ps = power_.readStatus();
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    if (ps.hasBatteryMonitor) {
        bool full = (strcmp(ps.chargeState, "FULL") == 0);
        char pBuf[12];
        snprintf(pBuf, sizeof(pBuf), "%s%u%%", ps.charging ? "+" : "", ps.batteryPercent);
        uint16_t pCol = ps.charging ? TFT_YELLOW : (ps.batteryPercent <= 20 ? COL_SUNDAY : 0xE71C);
        s.setTextColor(pCol, COL_BAR_BG, false);
        s.drawString(pBuf, DisplayDriver::WIDTH - 32, 12);
        drawBatteryIcon(s, DisplayDriver::WIDTH - 28, 6, ps.batteryPercent, ps.charging, full);
    } else {
        s.setTextColor(0xE71C, COL_BAR_BG, false);
        s.drawString("USB", DisplayDriver::WIDTH - 8, 12);
    }
}

// Page 1: Đồng hồ (Clean Smartwatch Layout, NO seconds, Smooth 54px Clock)
void UIManager::drawHome(TFT_eSprite& s) {
    const AppSettings& cfg = settings_.get();
    drawWallpaper(s, cfg.wallpaperId);
    drawStatusBar(s);

    DateTime dt = clock_.now();
    uint8_t dispHour = dt.hour;
    const char* ampm = "";
    if (!cfg.clock24h) {
        ampm = (dt.hour >= 12) ? "CH" : "SA";
        dispHour = dt.hour % 12;
        if (dispHour == 0) dispHour = 12;
    }

    // Center giant smooth anti-aliased HH:MM (no seconds!)
    char timeBuf[8];
    snprintf(timeBuf, sizeof(timeBuf), "%02u:%02u", dispHour, dt.minute);
    uint16_t clkBg = wallpaperBgAt(cfg.wallpaperId, 52);

    useFont(s, FontSlot::CLOCK54);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, clkBg, false);
    s.drawString(timeBuf, cfg.clock24h ? 120 : 108, 56);

    if (!cfg.clock24h) {
        useFont(s, FontSlot::VN14);
        s.setTextDatum(ML_DATUM);
        s.setTextColor(TFT_YELLOW, clkBg, false);
        s.drawString(ampm, 198, 62);
    }

    // Vietnamese Date line centered cleanly below clock
    uint16_t dateBg = wallpaperBgAt(cfg.wallpaperId, 90);
    useFont(s, FontSlot::VN14);
    char dateBuf[36];
    snprintf(dateBuf, sizeof(dateBuf), "%s, %02u/%02u/%04u",
             vnWeekdayName(dt.weekday), dt.day, dt.month, dt.year);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(0xDEFB, dateBg, false);
    s.drawString(dateBuf, 120, 92);

    // Bottom info pill: Temperature + Pressure + Page Dots
    const SensorData& sd = sensors_.data();
    s.fillRoundRect(8, 108, DisplayDriver::WIDTH - 16, 23, 6, COL_BAR_BG);
    s.setTextDatum(ML_DATUM);
    if (sd.bmpReady) {
        char sBuf[40];
        snprintf(sBuf, sizeof(sBuf), "%.1f°C · %.0f hPa", sd.temperatureC, sd.pressureHpa);
        s.setTextColor(TFT_CYAN, COL_BAR_BG, false);
        s.drawString(sBuf, 16, 120);
    } else {
        s.setTextColor(COL_MUTED, COL_BAR_BG, false);
        s.drawString("Cảm biến: --", 16, 120);
    }
    drawPageDots(s, 0, DisplayDriver::WIDTH - 28, 119);
}

// Page 2 (detailMode=false): Lịch tháng hiện tại | Sub-screen (detailMode=true): Lịch chi tiết nhiều tháng
void UIManager::drawCalendar(TFT_eSprite& s, bool detailMode) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    DateTime now = clock_.now();
    uint16_t yr = detailMode ? calendar_.viewYear()  : now.year;
    uint8_t  mo = detailMode ? calendar_.viewMonth() : now.month;

    useFont(s, FontSlot::VN16);
    char hdr[32];
    snprintf(hdr, sizeof(hdr), detailMode ? "← Tháng %02u/%04u →" : "Tháng %02u / %04u", mo, yr);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(detailMode ? TFT_YELLOW : COL_ACCENT, COL_BAR_BG, false);
    s.drawString(hdr, 8, 12);

    if (!detailMode) {
        drawPageDots(s, 1, DisplayDriver::WIDTH - 24, 11);
    } else {
        useFont(s, FontSlot::VN14);
        s.setTextDatum(MR_DATUM);
        s.setTextColor(COL_MUTED, COL_BAR_BG, false);
        s.drawString("Giữ:Đóng", DisplayDriver::WIDTH - 6, 12);
    }

    useFont(s, FontSlot::VN14);
    static const char* WD[7] = {"T2", "T3", "T4", "T5", "T6", "T7", "CN"};
    const int x0 = 6;
    const int colW = 32;
    s.setTextDatum(MC_DATUM);
    for (int c = 0; c < 7; ++c) {
        s.setTextColor(c == 6 ? COL_SUNDAY : COL_MUTED, COL_BG_DARK, false);
        s.drawString(WD[c], x0 + c * colW + colW / 2, 31);
    }
    s.drawFastHLine(4, 40, DisplayDriver::WIDTH - 8, COL_CARD_BG);

    uint8_t firstCol = CalendarManager::firstWeekdayMonFirst(yr, mo);
    uint8_t days = CalendarManager::daysInMonth(yr, mo);
    const int y0 = 43;
    const int rowH = 15;

    for (uint8_t d = 1; d <= days; ++d) {
        uint8_t idx = firstCol + (d - 1);
        uint8_t r = idx / 7;
        uint8_t c = idx % 7;
        int cx = x0 + c * colW + colW / 2;
        int cy = y0 + r * rowH + rowH / 2;

        bool isToday = (yr == now.year && mo == now.month && d == now.day);
        uint16_t cellBg = COL_BG_DARK;
        uint16_t fg = (c == 6) ? COL_SUNDAY : TFT_WHITE;
        if (isToday) {
            s.fillRoundRect(x0 + c * colW + 4, y0 + r * rowH, colW - 8, rowH - 1, 3, COL_ACCENT);
            cellBg = COL_ACCENT;
            fg = TFT_BLACK;
        }
        char dayBuf[4];
        snprintf(dayBuf, sizeof(dayBuf), "%u", d);
        s.setTextColor(fg, cellBg, false);
        s.drawString(dayBuf, cx, cy);
    }
}

// Page 3: Danh sách thiết bị Home Assistant (1 nhấn bật/tắt ngay)
void UIManager::drawHaList(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    int count = ha_.entityCount();
    bool haOk = ha_.isWsConnected() || ha_.state() == HaState::READY;

    drawHaIcon(s, 8, 5, haOk);
    useFont(s, FontSlot::VN16);
    char hdr[36];
    snprintf(hdr, sizeof(hdr), "Thiết bị (%d)", count);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(haOk ? TFT_WHITE : COL_SUNDAY, COL_BAR_BG, false);
    s.drawString(hdr, 26, 12);

    drawPageDots(s, 2, DisplayDriver::WIDTH - 24, 11);

    useFont(s, FontSlot::VN14);

    if (count == 0) {
        s.setTextDatum(MC_DATUM);
        s.setTextColor(TFT_WHITE, COL_BG_DARK, false);
        if (ha_.catalogCount() > 0) {
            char msg[48];
            snprintf(msg, sizeof(msg), "Đã tải %d thiết bị từ HA", ha_.catalogCount());
            s.drawString(msg, 120, 56);
            s.setTextColor(COL_ACCENT, COL_BG_DARK, false);
            s.drawString("Vào Web để chọn thiết bị", 120, 78);
        } else {
            s.drawString("Chưa có thiết bị HA", 120, 58);
            s.setTextColor(COL_MUTED, COL_BG_DARK, false);
            s.drawString("Nhấn nút để tải lại", 120, 80);
        }
        s.setTextColor(COL_MUTED, COL_BG_DARK, false);
        s.drawString("Xoay: Đổi trang · Giữ: Menu", 120, 114);
        return;
    }

    constexpr int visible = 4;
    for (int row = 0; row < visible; ++row) {
        int idx = haScroll_ + row;
        if (idx >= count) break;

        HaEntity e;
        if (!ha_.getEntity(idx, e)) continue;

        int y = 26 + row * 26;
        bool sel = (idx == haIndex_);
        uint16_t rowBg = sel ? COL_HIGHLIGHT : COL_CARD_BG;
        s.fillRoundRect(5, y, DisplayDriver::WIDTH - 10, 23, 5, rowBg);

        char nameBuf[72];
        truncateUtf8Px(s, e.friendlyName, 160, nameBuf, sizeof(nameBuf));
        s.setTextDatum(ML_DATUM);
        s.setTextColor(TFT_WHITE, rowBg, false);
        s.drawString(nameBuf, 12, y + 12);

        bool active = false;
        const char* stLbl = vnHaStateLabel(e, active);
        uint16_t pillBg = active ? COL_GREEN_BG : COL_OFF_BG;
        uint16_t pillFg = active ? COL_GREEN_SOFT : COL_MUTED;
        s.fillRoundRect(DisplayDriver::WIDTH - 54, y + 3, 44, 17, 4, pillBg);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(pillFg, pillBg, false);
        s.drawString(stLbl, DisplayDriver::WIDTH - 32, y + 12);
    }
}

// Sub-screen: Menu nhanh (Hold)
void UIManager::drawMenu(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    s.drawString("Menu nhanh", 8, 12);
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Giữ:Đóng", DisplayDriver::WIDTH - 6, 12);

    static const char* ITEMS[MENU_COUNT] = {
        "Lịch chi tiết (xem tháng)",
        "Tải lại thiết bị HA",
        "Cảm biến chi tiết",
        "Kết nối Wi-Fi & BLE",
        "Cài đặt hệ thống"
    };

    constexpr int visible = 4;
    for (int row = 0; row < visible; ++row) {
        int idx = menuScroll_ + row;
        if (idx >= MENU_COUNT) break;
        int y = 27 + row * 26;
        bool sel = (idx == menuIndex_);
        uint16_t bg = sel ? COL_HIGHLIGHT : COL_CARD_BG;
        s.fillRoundRect(6, y, DisplayDriver::WIDTH - 12, 23, 5, bg);
        s.setTextDatum(ML_DATUM);
        s.setTextColor(TFT_WHITE, bg, false);
        s.drawString(ITEMS[idx], 14, y + 12);
        if (sel) {
            s.setTextDatum(MR_DATUM);
            s.setTextColor(TFT_YELLOW, bg, false);
            s.drawString("→", DisplayDriver::WIDTH - 12, y + 12);
        }
    }
}

// Sub-screen: Cảm biến chi tiết
void UIManager::drawSensors(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    s.drawString("Cảm biến", 8, 12);
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Giữ:Quay lại", DisplayDriver::WIDTH - 6, 12);

    const SensorData& sd = sensors_.data();
    char buf[64];

    s.fillRoundRect(6, 27, DisplayDriver::WIDTH - 12, 46, 6, COL_CARD_BG);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(TFT_CYAN, COL_CARD_BG, false);
    s.drawString("Môi trường (BMP280)", 14, 39);
    if (sd.bmpReady) {
        snprintf(buf, sizeof(buf), "Nhiệt: %.1f°C · Áp: %.1f hPa", sd.temperatureC, sd.pressureHpa);
        s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
        s.drawString(buf, 14, 59);
    } else {
        s.setTextColor(COL_SUNDAY, COL_CARD_BG, false);
        s.drawString("Không tìm thấy cảm biến", 14, 59);
    }

    s.fillRoundRect(6, 78, DisplayDriver::WIDTH - 12, 50, 6, COL_CARD_BG);
    s.setTextColor(TFT_YELLOW, COL_CARD_BG, false);
    s.drawString("Gia tốc & Con quay (QMI8658C)", 14, 90);
    if (sd.qmiReady) {
        snprintf(buf, sizeof(buf), "G: %.2f, %.2f, %.2f g", sd.ax, sd.ay, sd.az);
        s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
        s.drawString(buf, 14, 106);
        snprintf(buf, sizeof(buf), "Q: %.0f, %.0f, %.0f dps", sd.gx, sd.gy, sd.gz);
        s.setTextColor(COL_MUTED, COL_CARD_BG, false);
        s.drawString(buf, 14, 120);
    } else {
        s.setTextColor(COL_SUNDAY, COL_CARD_BG, false);
        s.drawString("Không tìm thấy cảm biến", 14, 108);
    }
}

// Sub-screen: Kết nối Wi-Fi & BLE
void UIManager::drawConnect(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    s.drawString("Kết nối", 8, 12);
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Giữ:Quay lại", DisplayDriver::WIDTH - 6, 12);

    char buf[64];

    s.fillRoundRect(6, 27, DisplayDriver::WIDTH - 12, 48, 6, COL_CARD_BG);
    s.setTextDatum(ML_DATUM);
    String curSsid = wifi_.connectedSsid();
    if (wifi_.isConnected()) {
        snprintf(buf, sizeof(buf), "Wi-Fi: %s (%lddBm)", curSsid.c_str(), static_cast<long>(wifi_.rssi()));
        s.setTextColor(COL_GREEN_SOFT, COL_CARD_BG, false);
    } else {
        snprintf(buf, sizeof(buf), "Wi-Fi: Chưa kết nối");
        s.setTextColor(COL_SUNDAY, COL_CARD_BG, false);
    }
    s.drawString(buf, 12, 40);
    snprintf(buf, sizeof(buf), "IP: %s · NTP: %s",
             wifi_.ipString().c_str(), wifi_.isNtpSynced() ? "OK" : "--");
    s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
    s.drawString(buf, 12, 60);

    s.fillRoundRect(6, 80, DisplayDriver::WIDTH - 12, 48, 6, COL_CARD_BG);
    bool bleConn = (ble_.state() == BleState::CONNECTED);
    bool bleOn   = (ble_.state() != BleState::OFF);
    snprintf(buf, sizeof(buf), "BLE: %s · ACK: %lu",
             bleConn ? "Đã nối" : (bleOn ? "Đang phát" : "Tắt"),
             static_cast<unsigned long>(ble_.ackCount()));
    s.setTextColor(bleConn ? COL_GREEN_SOFT : TFT_CYAN, COL_CARD_BG, false);
    s.drawString(buf, 12, 93);
    s.setTextColor(COL_MUTED, COL_CARD_BG, false);
    s.drawString("Nhấn nút: gửi PING / đồng bộ NTP", 12, 113);
}

// Sub-screen: Cài đặt hệ thống
void UIManager::drawSettings(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    s.drawString("Cài đặt", 8, 12);
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(settingsEditing_ ? TFT_YELLOW : COL_MUTED, COL_BAR_BG, false);
    s.drawString(settingsEditing_ ? "Xoay:Sửa · Nhấn:Lưu" : "Giữ:Quay lại", DisplayDriver::WIDTH - 6, 12);

    const AppSettings& cfg = settings_.get();
    static const char* LABELS[SETTINGS_COUNT] = {
        "Độ sáng",
        "Xoay màn hình",
        "Tự tắt màn hình",
        "Hình nền",
        "Định dạng giờ",
        "Rung phản hồi",
        "Lực rung",
        "Độ dài rung",
        "Bật Wi-Fi",
        "Bật BLE",
        "Chỉnh ngày giờ"
    };

    constexpr int visible = 4;
    for (int row = 0; row < visible; ++row) {
        int idx = settingsScroll_ + row;
        if (idx >= SETTINGS_COUNT) break;

        int y = 27 + row * 26;
        bool sel = (idx == settingsIndex_);
        uint16_t bg = COL_CARD_BG;
        if (sel) bg = settingsEditing_ ? COL_EDIT_BG : COL_HIGHLIGHT;

        s.fillRoundRect(6, y, DisplayDriver::WIDTH - 12, 23, 5, bg);
        s.setTextDatum(ML_DATUM);
        s.setTextColor(TFT_WHITE, bg, false);
        s.drawString(LABELS[idx], 12, y + 12);

        char val[24] = "";
        switch (idx) {
            case 0: snprintf(val, sizeof(val), "%u%%", cfg.brightness); break;
            case 1: snprintf(val, sizeof(val), "%s", cfg.screenRotation == 3 ? "180°" : "0°"); break;
            case 2:
                if (cfg.screenTimeoutSec == 0) snprintf(val, sizeof(val), "Không tắt");
                else snprintf(val, sizeof(val), "%u giây", cfg.screenTimeoutSec);
                break;
            case 3: snprintf(val, sizeof(val), "%s", SettingsManager::wallpaperName(cfg.wallpaperId)); break;
            case 4: snprintf(val, sizeof(val), "%s", cfg.clock24h ? "24 giờ" : "12 giờ"); break;
            case 5: snprintf(val, sizeof(val), "%s", cfg.hapticEnabled ? "Bật" : "Tắt"); break;
            case 6: snprintf(val, sizeof(val), "%u%%", cfg.hapticIntensity); break;
            case 7: snprintf(val, sizeof(val), "%ums", cfg.hapticDurationMs); break;
            case 8: snprintf(val, sizeof(val), "%s", cfg.wifiEnabled ? "Bật" : "Tắt"); break;
            case 9: snprintf(val, sizeof(val), "%s", cfg.bleEnabled ? "Bật" : "Tắt"); break;
            case 10: snprintf(val, sizeof(val), "Mở →"); break;
        }
        s.setTextDatum(MR_DATUM);
        s.setTextColor(sel ? TFT_YELLOW : COL_ACCENT, bg, false);
        s.drawString(val, DisplayDriver::WIDTH - 12, y + 12);
    }
}

// Sub-screen: Chỉnh ngày giờ
void UIManager::drawClockSet(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    s.drawString("Chỉnh ngày giờ", 8, 12);
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Giữ:Lưu", DisplayDriver::WIDTH - 6, 12);

    auto drawField = [&](int x, int y, int w, int h, const char* txt, bool active) {
        uint16_t bg = active ? COL_EDIT_BG : COL_CARD_BG;
        s.fillRoundRect(x, y, w, h, 5, bg);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(TFT_WHITE, bg, false);
        s.drawString(txt, x + w / 2, y + h / 2 + 1);
    };

    char b[8];
    useFont(s, FontSlot::VN16);
    snprintf(b, sizeof(b), "%02u", editDt_.hour);   drawField(54, 34, 52, 28, b, clockField_ == 0);
    s.setTextDatum(MC_DATUM); s.setTextColor(TFT_WHITE, COL_BG_DARK, false); s.drawString(":", 120, 48);
    snprintf(b, sizeof(b), "%02u", editDt_.minute); drawField(134, 34, 52, 28, b, clockField_ == 1);

    useFont(s, FontSlot::VN14);
    snprintf(b, sizeof(b), "%02u", editDt_.day);    drawField(26, 74, 48, 24, b, clockField_ == 2);
    s.setTextColor(COL_MUTED, COL_BG_DARK, false); s.drawString("/", 82, 86);
    snprintf(b, sizeof(b), "%02u", editDt_.month);  drawField(90, 74, 48, 24, b, clockField_ == 3);
    s.setTextColor(COL_MUTED, COL_BG_DARK, false); s.drawString("/", 146, 86);
    snprintf(b, sizeof(b), "%04u", editDt_.year);   drawField(154, 74, 62, 24, b, clockField_ == 4);

    s.setTextDatum(MC_DATUM);
    s.setTextColor(COL_MUTED, COL_BG_DARK, false);
    s.drawString("Xoay: Đổi giá trị · Nhấn: Ô tiếp", 120, 118);
}
