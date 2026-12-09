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
    constexpr uint16_t COL_PURPLE_BG  = 0x4132;
    constexpr uint16_t COL_BLUE_BG    = 0x1295;

    const char* vnWeekdayName(uint8_t dowSun0) {
        static const char* kNames[7] = {
            "Chủ Nhật", "Thứ 2", "Thứ 3", "Thứ 4", "Thứ 5", "Thứ 6", "Thứ 7"
        };
        return kNames[dowSun0 % 7];
    }

    const char* vnHaStateLabel(const HaEntity& e, bool& outActive) {
        if (e.domain == HaDomain::SCRIPT || e.domain == HaDomain::SCENE) {
            outActive = true;
            return "CHẠY";
        }
        if (e.domain == HaDomain::BUTTON) {
            outActive = true;
            return "BẤM";
        }
        if (e.domain == HaDomain::COVER) {
            outActive = (strcmp(e.state, "open") == 0 || strcmp(e.state, "opening") == 0);
            return outActive ? "MỞ" : "ĐÓNG";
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
                     WallpaperManager& wallpaper,
                     BatteryLogger& batLog,
                     WiFiManager& wifi,
                     BLEManager& ble,
                     HAManager& ha,
                     PetApp& pet)
    : display_(display),
      sensors_(sensors),
      haptic_(haptic),
      power_(power),
      settings_(settings),
      clock_(clock),
      calendar_(calendar),
      wallpaper_(wallpaper),
      batLog_(batLog),
      wifi_(wifi),
      ble_(ble),
      ha_(ha),
      pet_(pet) {}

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
    wifi_.resetRetryBackoff();
    wifi_.wakeFromNap();
    if (display_.isAsleep()) {
        display_.wake();
        pet_.onPowerStateChanged(false, false, lastActivityMs_);
        dirty_ = true;
    } else if (display_.isDimmed()) {
        display_.undim();
        pet_.onPowerStateChanged(false, false, lastActivityMs_);
    }
}

bool UIManager::consumePowerOffRequest() {
    if (!powerOffRequested_) return false;
    powerOffRequested_ = false;
    return true;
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
    if (display_.isDimmed()) {
        display_.undim();
        pet_.onPowerStateChanged(false, false, millis());
    }
    lastActivityMs_ = millis();

    switch (screen_) {
        case ScreenId::HOME:
            handleHomeInput(ev);
            break;
        case ScreenId::APP_CALENDAR:
            handleAppPageInput(ev, ScreenId::HOME, ScreenId::APP_HA, ScreenId::CALENDAR_DETAIL);
            break;
        case ScreenId::APP_HA:
            handleAppPageInput(ev, ScreenId::APP_CALENDAR, ScreenId::APP_MUSIC, ScreenId::HA_LIST);
            break;
        case ScreenId::APP_MUSIC:
            handleAppPageInput(ev, ScreenId::APP_HA, ScreenId::APP_PET, ScreenId::MUSIC_CONTROL);
            break;
        case ScreenId::APP_PET:
            handleAppPageInput(ev, ScreenId::APP_MUSIC, ScreenId::HOME, ScreenId::PET_GAME);
            break;
        case ScreenId::CALENDAR_DETAIL:
            handleCalendarDetailInput(ev);
            break;
        case ScreenId::HA_LIST:
            handleHaListInput(ev);
            break;
        case ScreenId::MUSIC_CONTROL:
            handleMusicControlInput(ev);
            break;
        case ScreenId::PET_GAME:
            if (!pet_.handleInput(ev, lastActivityMs_)) {
                pet_.exit();
                screen_ = ScreenId::APP_PET;
                haptic_.confirm();
            }
            break;
        case ScreenId::MENU:
            handleMenuInput(ev);
            break;
        case ScreenId::SENSORS:
            handleSensorsInput(ev);
            break;
        case ScreenId::CONNECT:
            handleConnectInput(ev);
            break;
        case ScreenId::WIFI_AP_SETUP:
            handleWifiApSetupInput(ev);
            break;
        case ScreenId::SETTINGS:
            handleSettingsInput(ev);
            break;
        case ScreenId::CLOCK_SET:
            handleClockSetInput(ev);
            break;
        case ScreenId::BATTERY_INFO:
            handleBatteryInfoInput(ev);
            break;
        case ScreenId::POWER_OFF_CONFIRM:
            handlePowerOffConfirmInput(ev);
            break;
    }
    dirty_ = true;
}

void UIManager::update() {
    uint32_t now = millis();
    uint16_t timeoutSec = settings_.get().screenTimeoutSec;
    if (timeoutSec > 0 && !display_.isAsleep()) {
        uint32_t idleMs = now - lastActivityMs_;
        uint32_t timeoutMs = static_cast<uint32_t>(timeoutSec) * 1000UL;
        if (idleMs >= timeoutMs) {
            display_.sleep();
            pet_.onPowerStateChanged(true, false, now);
            uiSensorMask_ = SensorManager::SENSOR_NONE;
            sensors_.setClientDemand(SensorManager::CLIENT_UI_SENSORS, SensorManager::SENSOR_NONE);
            return;
        }
        if (timeoutSec >= 10 && !display_.isDimmed() && idleMs >= (timeoutMs / 2UL)) {
            display_.dim(20);
            pet_.onPowerStateChanged(false, true, now);
        }
    }

    bool screenAsleep = display_.isAsleep();
    pet_.onPowerStateChanged(screenAsleep, display_.isDimmed(), now);
    uint8_t activeUiMask = (!screenAsleep && screen_ == ScreenId::SENSORS)
                               ? uiSensorMask_
                               : SensorManager::SENSOR_NONE;
    sensors_.setClientDemand(SensorManager::CLIENT_UI_SENSORS, activeUiMask);

    if (screenAsleep) return;

    if (topbarVisible_ && static_cast<int32_t>(now - topbarHideAtMs_) >= 0) {
        topbarVisible_ = false;
        dirty_ = true;
    }

    if (screen_ == ScreenId::HOME && !display_.isDimmed() &&
        settings_.get().wallpaperId == 4 && wallpaper_.isGif()) {
        if (wallpaper_.tickAnimation()) {
            dirty_ = true;
        }
    }

    // Event-driven redraw triggers (avoid blind 500ms full-frame SPI redraws)
    if (screen_ == ScreenId::HOME) {
        DateTime dt = clock_.now();
        if (dt.minute != lastDrawnMinute_ || dt.hour != lastDrawnHour_ || dt.day != lastDrawnDay_) {
            dirty_ = true;
        }
        uint32_t statusInterval = topbarVisible_ ? 1000 : 5000;
        if ((now - lastHomeStatusMs_) >= statusInterval) {
            lastHomeStatusMs_ = now;
            bool wifiConn = wifi_.isConnected();
            PowerStatus ps = power_.readStatus();
            if (wifiConn != lastWifiConnected_ ||
                ps.usbConnected != lastUsbConnected_ ||
                ps.batteryPercent != lastBatteryPct_) {
                dirty_ = true;
            }
        }
    } else if (screen_ == ScreenId::PET_GAME) {
        if (pet_.updateActive(now)) {
            dirty_ = true;
        }
    } else if (screen_ == ScreenId::SENSORS) {
        if (sensors_.consumeDataUpdated()) {
            dirty_ = true;
        }
    } else if (screen_ == ScreenId::WIFI_AP_SETUP) {
        if ((now - lastPeriodicDrawMs_) >= 1000) {
            dirty_ = true;
        }
    } else if (screen_ == ScreenId::CONNECT || screen_ == ScreenId::BATTERY_INFO) {
        if ((now - lastPeriodicDrawMs_) >= 2000) {
            dirty_ = true;
        }
    } else {
        // Other screens are driven by input / HA / BLE events; 5s fallback keeps status icons fresh
        if ((now - lastPeriodicDrawMs_) >= 5000) {
            dirty_ = true;
        }
    }

    if (dirty_) {
        lastPeriodicDrawMs_ = now;
        dirty_ = false;
        if (screen_ == ScreenId::HOME) {
            DateTime dt = clock_.now();
            lastDrawnHour_ = dt.hour;
            lastDrawnMinute_ = dt.minute;
            lastDrawnDay_ = dt.day;
            lastWifiConnected_ = wifi_.isConnected();
            PowerStatus ps = power_.readStatus();
            lastUsbConnected_ = ps.usbConnected;
            lastBatteryPct_ = ps.batteryPercent;
        }
        render();
    }
}

// ==================== OUTER TIER INPUT HANDLERS ====================

void UIManager::handleHomeInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        screen_ = ScreenId::APP_CALENDAR;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        screen_ = ScreenId::APP_PET;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        // Single press does nothing (no accidental wallpaper switch); Double-Enter toggles Topbar (5s)
        uint32_t now = millis();
        if (lastHomePressMs_ != 0 && (now - lastHomePressMs_) <= 450) {
            topbarVisible_ = !topbarVisible_;
            topbarHideAtMs_ = topbarVisible_ ? (now + 5000UL) : 0;
            lastHomePressMs_ = 0;
            haptic_.click();
        } else {
            lastHomePressMs_ = now;
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        lastHomePressMs_ = 0;
        openQuickMenu();
    }
}

void UIManager::handleAppPageInput(InputEvent ev, ScreenId prevPage, ScreenId nextPage, ScreenId enterTarget) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        screen_ = nextPage;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        screen_ = prevPage;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        if (enterTarget == ScreenId::CALENDAR_DETAIL) {
            DateTime dt = clock_.now();
            calendar_.setView(dt.year, dt.month);
        } else if (enterTarget == ScreenId::HA_LIST) {
            haIndex_ = 0;
            haScroll_ = 0;
        } else if (enterTarget == ScreenId::MUSIC_CONTROL) {
            musicIndex_ = 1; // Default on Play/Pause
            musicMsg_[0] = '\0';
            if (ble_.state() == BleState::OFF) {
                settings_.get().bleEnabled = true;
                settings_.save();
                ble_.requestAdvertising(BLEManager::USE_HID_MEDIA, BLEManager::DEFAULT_ADV_WINDOW_MS);
            } else if (ble_.state() == BleState::STANDBY) {
                ble_.requestAdvertising(BLEManager::USE_HID_MEDIA, BLEManager::DEFAULT_ADV_WINDOW_MS);
            }
        } else if (enterTarget == ScreenId::PET_GAME) {
            pet_.enter(millis());
        }
        screen_ = enterTarget;
        haptic_.confirm();
    } else if (ev == InputEvent::LONG_PRESS) {
        openQuickMenu();
    }
}

// ==================== INNER TIER INPUT HANDLERS (LOCKED INSIDE APP) ====================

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
        screen_ = ScreenId::APP_CALENDAR;
        haptic_.confirm();
    }
}

void UIManager::handleHaListInput(InputEvent ev) {
    int count = ha_.entityCount();
    if (haIndex_ >= count) haIndex_ = (count > 0) ? (count - 1) : 0;
    if (haIndex_ < 0) haIndex_ = 0;

    // Clamped inside HA list — NEVER accidentally jumps to another page!
    if (ev == InputEvent::ROTATE_RIGHT) {
        if (count > 0 && haIndex_ < count - 1) {
            haIndex_++;
            haptic_.click();
        }
    } else if (ev == InputEvent::ROTATE_LEFT) {
        if (count > 0 && haIndex_ > 0) {
            haIndex_--;
            haptic_.click();
        }
    } else if (ev == InputEvent::PRESS) {
        if (count > 0) {
            ha_.requestToggle(haIndex_);
            haptic_.confirm();
        } else {
            ha_.requestReload();
            haptic_.confirm();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::APP_HA;
        haptic_.confirm();
    }

    constexpr int visible = 4;
    if (haIndex_ < haScroll_) haScroll_ = haIndex_;
    if (haIndex_ >= haScroll_ + visible) haScroll_ = haIndex_ - visible + 1;
}

void UIManager::handleMusicControlInput(InputEvent ev) {
    static constexpr int8_t BTN_COUNT = 5;
    if (ev == InputEvent::ROTATE_RIGHT) {
        musicIndex_ = (musicIndex_ + 1) % BTN_COUNT;
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        musicIndex_ = (musicIndex_ - 1 + BTN_COUNT) % BTN_COUNT;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        if (ble_.state() != BleState::CONNECTED) {
            snprintf(musicMsg_, sizeof(musicMsg_), "Chưa ghép đôi Bluetooth");
            haptic_.click();
            return;
        }
        static const MediaKey kKeys[BTN_COUNT] = {
            MediaKey::PREV, MediaKey::PLAY_PAUSE, MediaKey::NEXT, MediaKey::VOL_DOWN, MediaKey::VOL_UP
        };
        static const char* kSentLabels[BTN_COUNT] = {
            "Đã gửi: Lùi bài", "Đã gửi: Phát / Dừng", "Đã gửi: Qua bài", "Đã gửi: Giảm âm", "Đã gửi: Tăng âm"
        };
        if (ble_.sendMediaKey(kKeys[musicIndex_])) {
            snprintf(musicMsg_, sizeof(musicMsg_), "%s", kSentLabels[musicIndex_]);
            haptic_.confirm();
        } else {
            snprintf(musicMsg_, sizeof(musicMsg_), "Gửi lệnh thất bại");
            haptic_.click();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::APP_MUSIC;
        haptic_.confirm();
    }
}

// ==================== MENU & SYSTEM INPUT HANDLERS ====================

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
            case 0:
                ha_.requestReload();
                haIndex_ = 0;
                haScroll_ = 0;
                screen_ = ScreenId::HA_LIST;
                break;
            case 1:
                sensorSel_ = 0;
                uiSensorMask_ = SensorManager::SENSOR_NONE;
                screen_ = ScreenId::SENSORS;
                break;
            case 2:
                connectSel_ = 0;
                screen_ = ScreenId::CONNECT;
                break;
            case 3:
                screen_ = ScreenId::WIFI_AP_SETUP;
                break;
            case 4:
                sysPowerPage_ = 0;
                screen_ = ScreenId::BATTERY_INFO;
                break;
            case 5:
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

void UIManager::handleSensorsInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT || ev == InputEvent::ROTATE_LEFT) {
        sensorSel_ = (sensorSel_ == 0) ? 1 : 0;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        uint8_t bit = (sensorSel_ == 0) ? SensorManager::SENSOR_BMP280 : SensorManager::SENSOR_QMI8658;
        uiSensorMask_ ^= bit;
        sensors_.setClientDemand(SensorManager::CLIENT_UI_SENSORS, uiSensorMask_);
        haptic_.confirm();
    } else if (ev == InputEvent::LONG_PRESS) {
        uiSensorMask_ = SensorManager::SENSOR_NONE;
        sensors_.setClientDemand(SensorManager::CLIENT_UI_SENSORS, SensorManager::SENSOR_NONE);
        screen_ = ScreenId::MENU;
        haptic_.click();
    }
}

void UIManager::handleConnectInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT || ev == InputEvent::ROTATE_LEFT) {
        connectSel_ = (connectSel_ == 0) ? 1 : 0;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        AppSettings& cfg = settings_.get();
        if (connectSel_ == 0) {
            if (wifi_.isApSetupActive()) {
                wifi_.stopSetupAp(true);
            } else {
                cfg.wifiEnabled = !cfg.wifiEnabled;
                settings_.save();
                wifi_.applyEnabled(cfg.wifiEnabled);
            }
        } else {
            cfg.bleEnabled = !cfg.bleEnabled;
            settings_.save();
            ble_.setEnabled(cfg.bleEnabled);
        }
        haptic_.confirm();
    } else if (ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::MENU;
        haptic_.click();
    }
}

void UIManager::handleWifiApSetupInput(InputEvent ev) {
    if (ev == InputEvent::PRESS) {
        if (wifi_.isApSetupActive()) {
            wifi_.stopSetupAp(true);
        } else {
            wifi_.startSetupAp(WiFiManager::SETUP_AP_TIMEOUT_MS);
        }
        haptic_.confirm();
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
            } else if (settingsIndex_ == 11) {
                if (!power_.isUsbMode()) {
                    if (power_.remoteTempRemainingSec() > 0) {
                        power_.disableRemoteServicesTemp();
                    } else {
                        power_.enableRemoteServicesTemp(PowerManager::REMOTE_TEMP_DEFAULT_MS);
                    }
                }
                haptic_.confirm();
            } else if (settingsIndex_ == 13) {
                powerOffConfirmYes_ = false; // Default to Cancel to prevent accidental deep sleep
                screen_ = ScreenId::POWER_OFF_CONFIRM;
                haptic_.click();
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
            case 12: {
                static constexpr uint16_t kAutoDeepMins[] = {0, 30, 60, 120, 360};
                constexpr int kCount = 5;
                int idx = 0;
                for (int i = 0; i < kCount; ++i) {
                    if (cfg.autoDeepSleepMinutes == kAutoDeepMins[i]) idx = i;
                }
                idx = (idx + dir + kCount) % kCount;
                cfg.autoDeepSleepMinutes = kAutoDeepMins[idx];
                break;
            }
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

void UIManager::handleBatteryInfoInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT) {
        sysPowerPage_ = static_cast<uint8_t>((sysPowerPage_ + 1) % 4);
        haptic_.click();
    } else if (ev == InputEvent::ROTATE_LEFT) {
        sysPowerPage_ = static_cast<uint8_t>((sysPowerPage_ + 3) % 4);
        haptic_.click();
    } else if (ev == InputEvent::PRESS || ev == InputEvent::LONG_PRESS) {
        screen_ = ScreenId::MENU;
        haptic_.click();
    }
}

void UIManager::handlePowerOffConfirmInput(InputEvent ev) {
    if (ev == InputEvent::ROTATE_RIGHT || ev == InputEvent::ROTATE_LEFT) {
        powerOffConfirmYes_ = !powerOffConfirmYes_;
        haptic_.click();
    } else if (ev == InputEvent::PRESS) {
        if (powerOffConfirmYes_) {
            settings_.save();
            powerOffRequested_ = true;
            haptic_.confirm();
        } else {
            screen_ = ScreenId::SETTINGS;
            haptic_.click();
        }
    } else if (ev == InputEvent::LONG_PRESS) {
        powerOffConfirmYes_ = false;
        screen_ = ScreenId::SETTINGS;
        haptic_.click();
    }
}

// ==================== RENDERERS & ICONS ====================

void UIManager::render() {
    TFT_eSprite& s = display_.canvas();
    switch (screen_) {
        case ScreenId::HOME:            drawHome(s);           break;
        case ScreenId::APP_CALENDAR:    drawAppCalendar(s);    break;
        case ScreenId::APP_HA:          drawAppHa(s);          break;
        case ScreenId::APP_MUSIC:       drawAppMusic(s);       break;
        case ScreenId::APP_PET:         drawAppPet(s);         break;
        case ScreenId::CALENDAR_DETAIL: drawCalendarDetail(s); break;
        case ScreenId::HA_LIST:         drawHaList(s);         break;
        case ScreenId::MUSIC_CONTROL:   drawMusicControl(s);   break;
        case ScreenId::PET_GAME:
            useFont(s, FontSlot::VN14);
            pet_.render(s, millis());
            break;
        case ScreenId::MENU:            drawMenu(s);           break;
        case ScreenId::SENSORS:         drawSensors(s);        break;
        case ScreenId::CONNECT:         drawConnect(s);        break;
        case ScreenId::WIFI_AP_SETUP:   drawWifiApSetup(s);    break;
        case ScreenId::SETTINGS:        drawSettings(s);       break;
        case ScreenId::CLOCK_SET:       drawClockSet(s);       break;
        case ScreenId::BATTERY_INFO:    drawBatteryInfo(s);    break;
        case ScreenId::POWER_OFF_CONFIRM: drawPowerOffConfirm(s); break;
    }
    display_.pushCanvas();
}

uint16_t UIManager::wallpaperBgAt(uint8_t wallpaperId, int y) const {
    switch (wallpaperId) {
        case 0: return 0x0024;
        case 1: return 0x0008;
        case 2: return (y < 72) ? 0x38A9 : 0x5108;
        case 4: return 0x1082;
        default: return TFT_BLACK;
    }
}

void UIManager::drawWallpaper(TFT_eSprite& s, uint8_t wallpaperId) {
    if (wallpaperId == 4 && wallpaper_.drawTo(s)) {
        return;
    }
    switch (wallpaperId) {
        case 0: {
            s.fillSprite(0x0024);
            static constexpr int16_t sx[] = {14, 42, 68, 198, 224, 28, 212, 16, 228};
            static constexpr int16_t sy[] = {30, 38, 27, 32,  42,  86, 88,  98, 96};
            for (size_t i = 0; i < sizeof(sx) / sizeof(sx[0]); ++i) {
                s.drawPixel(sx[i], sy[i], (i % 2 == 0) ? COL_ACCENT : 0xAD55);
            }
            break;
        }
        case 1: {
            s.fillSprite(0x0008);
            for (int x = 0; x < DisplayDriver::WIDTH; x += 24) {
                s.drawFastVLine(x, 22, DisplayDriver::HEIGHT - 22, 0x0149);
            }
            for (int y = 26; y < DisplayDriver::HEIGHT; y += 22) {
                s.drawFastHLine(0, y, DisplayDriver::WIDTH, 0x0149);
            }
            break;
        }
        case 2: {
            s.fillRect(0, 0, DisplayDriver::WIDTH, 72, 0x38A9);
            s.fillRect(0, 72, DisplayDriver::WIDTH, DisplayDriver::HEIGHT - 72, 0x5108);
            break;
        }
        default:
            s.fillSprite(TFT_BLACK);
            break;
    }
}

void UIManager::drawWifiIcon(TFT_eSprite& s, int x, int y, bool connected, int32_t rssi) {
    int bars = 0;
    uint16_t col = COL_MUTED;
    if (connected) {
        if (rssi >= -55)      { bars = 4; col = COL_GREEN_SOFT; }
        else if (rssi >= -68) { bars = 3; col = COL_GREEN_SOFT; }
        else if (rssi >= -78) { bars = 2; col = TFT_YELLOW; }
        else                  { bars = 1; col = COL_SUNDAY; }
    }
    for (int i = 0; i < 4; ++i) {
        int bh = 3 + i * 2;
        int bx = x + i * 4;
        int by = y + (10 - bh);
        uint16_t c = (i < bars) ? col : 0x3186;
        s.fillRoundRect(bx, by, 3, bh, 1, c);
    }
    if (!connected) {
        s.drawLine(x, y + 1, x + 14, y + 10, COL_SUNDAY);
    }
}

void UIManager::drawHaIcon(TFT_eSprite& s, int x, int y, bool ok) {
    uint16_t col = ok ? COL_ACCENT : 0x4208;
    s.fillTriangle(x + 6, y, x, y + 5, x + 12, y + 5, col);
    s.fillRect(x + 2, y + 5, 9, 6, col);
    s.fillRect(x + 5, y + 7, 3, 4, COL_BAR_BG);
}

void UIManager::drawBatteryIcon(TFT_eSprite& s, int x, int y, uint8_t pct, bool charging, bool full) {
    uint16_t fillCol = COL_GREEN_SOFT;
    if (charging)      fillCol = TFT_YELLOW;
    else if (full)     fillCol = COL_GREEN_SOFT;
    else if (pct <= 20) fillCol = COL_SUNDAY;
    else if (pct <= 45) fillCol = TFT_YELLOW;

    s.drawRoundRect(x, y, 20, 10, 2, 0xCE79);
    s.fillRect(x + 20, y + 3, 2, 4, 0xCE79);

    int maxW = 16;
    int fw = (static_cast<int>(pct) * maxW) / 100;
    if (fw < 2 && pct > 0) fw = 2;
    if (fw > maxW) fw = maxW;
    s.fillRect(x + 2, y + 2, fw, 6, fillCol);
}

void UIManager::drawPageDots(TFT_eSprite& s, uint8_t activePage, uint8_t totalPages, int cx, int cy) {
    int spacing = 10;
    int startX = cx - ((static_cast<int>(totalPages) - 1) * spacing) / 2;
    for (uint8_t i = 0; i < totalPages; ++i) {
        int x = startX + static_cast<int>(i) * spacing;
        if (i == activePage) {
            s.fillCircle(x, cy, 3, COL_ACCENT);
        } else {
            s.fillCircle(x, cy, 2, 0x4208);
        }
    }
}

void UIManager::drawStatusBar(TFT_eSprite& s) {
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    drawWifiIcon(s, 8, 6, wifi_.isConnected(), wifi_.rssi());
    bool haOk = (ha_.state() == HaState::READY);
    drawHaIcon(s, 30, 5, haOk);

    if (ble_.state() != BleState::OFF) {
        uint16_t bCol = (ble_.state() == BleState::CONNECTED) ? COL_GREEN_SOFT : 0x5DDF;
        s.fillCircle(51, 11, 3, bCol);
    }

    // Center: Temperature from BMP280 (no pressure)
    useFont(s, FontSlot::VN14);
    const SensorData& sd = sensors_.data();
    if (sd.bmpReady) {
        char tBuf[14];
        snprintf(tBuf, sizeof(tBuf), "%.1f°C", sd.temperatureC);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(TFT_CYAN, COL_BAR_BG, false);
        s.drawString(tBuf, 120, 12);
    }

    PowerStatus ps = power_.readStatus();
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

// ==================== OUTER TIER PAGES (4 PAGES) ====================

// Page 1: Đồng hồ (Full-screen tối giản; Double-Enter hiện Topbar 5s)
void UIManager::drawHome(TFT_eSprite& s) {
    const AppSettings& cfg = settings_.get();
    drawWallpaper(s, cfg.wallpaperId);

    DateTime dt = clock_.now();
    uint8_t dispHour = dt.hour;
    const char* ampm = "";
    if (!cfg.clock24h) {
        ampm = (dt.hour >= 12) ? "CH" : "SA";
        dispHour = dt.hour % 12;
        if (dispHour == 0) dispHour = 12;
    }

    int clkY  = topbarVisible_ ? 66 : 56;
    int dateY = topbarVisible_ ? 108 : 100;

    char timeBuf[8];
    snprintf(timeBuf, sizeof(timeBuf), "%02u:%02u", dispHour, dt.minute);
    uint16_t clkBg = wallpaperBgAt(cfg.wallpaperId, clkY);

    useFont(s, FontSlot::CLOCK54);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, clkBg, false);
    s.drawString(timeBuf, cfg.clock24h ? 120 : 108, clkY);

    if (!cfg.clock24h) {
        useFont(s, FontSlot::VN14);
        s.setTextDatum(ML_DATUM);
        s.setTextColor(TFT_YELLOW, clkBg, false);
        s.drawString(ampm, 198, clkY + 6);
    }

    uint16_t dateBg = wallpaperBgAt(cfg.wallpaperId, dateY);
    useFont(s, FontSlot::VN14);
    char dateBuf[36];
    snprintf(dateBuf, sizeof(dateBuf), "%s, %02u/%02u/%04u",
             vnWeekdayName(dt.weekday), dt.day, dt.month, dt.year);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(0xDEFB, dateBg, false);
    s.drawString(dateBuf, 120, dateY);

    if (topbarVisible_) {
        drawStatusBar(s);
    } else {
        // Subtle 3px status dot only on low battery, charging, or Wi-Fi offline
        PowerStatus ps = power_.readStatus();
        if (!wifi_.isConnected() || (ps.hasBatteryMonitor && !ps.charging && ps.batteryPercent <= 20)) {
            s.fillCircle(DisplayDriver::WIDTH - 8, 8, 3, COL_SUNDAY);
        } else if (ps.hasBatteryMonitor && ps.charging) {
            s.fillCircle(DisplayDriver::WIDTH - 8, 8, 3, TFT_YELLOW);
        }
    }
}

// Page 2: Icon App Lịch
void UIManager::drawAppCalendar(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);

    DateTime dt = clock_.now();

    int ix = 94, iy = 22, iw = 52, ih = 46;
    s.fillRoundRect(ix, iy, iw, ih, 9, COL_BLUE_BG);
    s.drawRoundRect(ix, iy, iw, ih, 9, COL_ACCENT);
    s.fillRoundRect(ix + 1, iy + 1, iw - 2, 13, 8, COL_SUNDAY);
    s.fillRect(ix + 1, iy + 8, iw - 2, 6, COL_SUNDAY);
    s.fillRoundRect(ix + 12, iy - 3, 5, 8, 2, TFT_WHITE);
    s.fillRoundRect(ix + iw - 17, iy - 3, 5, 8, 2, TFT_WHITE);
    useFont(s, FontSlot::VN16);
    char dBuf[4];
    snprintf(dBuf, sizeof(dBuf), "%02u", dt.day);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, COL_BLUE_BG, false);
    s.drawString(dBuf, ix + iw / 2, iy + 30);

    s.setTextColor(TFT_WHITE, COL_BG_DARK, false);
    s.drawString("Lịch", 120, 84);

    useFont(s, FontSlot::VN14);
    char sub[36];
    snprintf(sub, sizeof(sub), "%s · Tháng %02u/%04u", vnWeekdayName(dt.weekday), dt.month, dt.year);
    s.setTextColor(COL_MUTED, COL_BG_DARK, false);
    s.drawString(sub, 120, 104);

    drawPageDots(s, 1, 5, 120, 125);
    if (topbarVisible_) drawStatusBar(s);
}

// Page 3: Icon App Home Assistant
void UIManager::drawAppHa(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);

    bool haOk = (ha_.state() == HaState::READY);
    int ix = 94, iy = 22, iw = 52, ih = 46;
    uint16_t boxBg = haOk ? COL_GREEN_BG : COL_CARD_BG;
    uint16_t boxBd = haOk ? COL_GREEN_SOFT : COL_MUTED;
    s.fillRoundRect(ix, iy, iw, ih, 9, boxBg);
    s.drawRoundRect(ix, iy, iw, ih, 9, boxBd);

    int cx = ix + iw / 2;
    s.fillTriangle(cx, iy + 9, cx - 16, iy + 23, cx + 16, iy + 23, TFT_WHITE);
    s.fillRect(cx - 11, iy + 23, 22, 15, TFT_WHITE);
    s.fillRect(cx - 4, iy + 28, 8, 10, boxBg);

    useFont(s, FontSlot::VN16);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, COL_BG_DARK, false);
    s.drawString("Home Assistant", 120, 84);

    useFont(s, FontSlot::VN14);
    char sub[36];
    snprintf(sub, sizeof(sub), "%d thiết bị · Nhấn để mở", ha_.entityCount());
    s.setTextColor(haOk ? COL_GREEN_SOFT : COL_MUTED, COL_BG_DARK, false);
    s.drawString(sub, 120, 104);

    drawPageDots(s, 2, 5, 120, 125);
    if (topbarVisible_) drawStatusBar(s);
}

// Page 4: Icon App Điều khiển nhạc (BLE HID)
void UIManager::drawAppMusic(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);

    bool bleConn = (ble_.state() == BleState::CONNECTED);
    int ix = 94, iy = 22, iw = 52, ih = 46;
    s.fillRoundRect(ix, iy, iw, ih, 9, COL_PURPLE_BG);
    s.drawRoundRect(ix, iy, iw, ih, 9, bleConn ? COL_GREEN_SOFT : COL_ACCENT);

    int nx = ix + 19, ny = iy + 12;
    s.fillRect(nx + 4, ny, 3, 21, TFT_WHITE);
    s.fillRect(nx + 17, ny - 2, 3, 20, TFT_WHITE);
    s.fillRect(nx + 4, ny, 16, 4, TFT_WHITE);
    s.fillCircle(nx + 2, ny + 21, 5, TFT_WHITE);
    s.fillCircle(nx + 15, ny + 18, 5, TFT_WHITE);

    useFont(s, FontSlot::VN16);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, COL_BG_DARK, false);
    s.drawString("Điều khiển nhạc", 120, 84);

    useFont(s, FontSlot::VN14);
    const char* sub = bleConn ? "Bluetooth: Đã kết nối" :
                      (ble_.state() == BleState::ADVERTISING ? "Chờ ghép đôi: TS-ESP32-S3" : "Nhấn để bật & mở");
    s.setTextColor(bleConn ? COL_GREEN_SOFT : COL_ACCENT, COL_BG_DARK, false);
    s.drawString(sub, 120, 104);

    drawPageDots(s, 3, 5, 120, 125);
    if (topbarVisible_) drawStatusBar(s);
}

// Page 5: Icon App Thú cưng ảo (Orange Cat Tamagotchi)
void UIManager::drawAppPet(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);

    const int ix = 94, iy = 22, iw = 52, ih = 46;
    const uint16_t boxBg  = s.color565(64, 42, 24);
    const uint16_t catOrg = s.color565(248, 166, 68);
    const uint16_t earPnk = s.color565(245, 138, 152);
    const uint16_t eyeDk  = s.color565(42, 20, 16);

    s.fillRoundRect(ix, iy, iw, ih, 9, boxBg);
    s.drawRoundRect(ix, iy, iw, ih, 9, catOrg);

    // Cute minimal orange cat face icon
    const int cx = ix + iw / 2;
    const int cy = iy + 27;
    s.fillTriangle(cx - 14, cy - 4, cx - 12, cy - 17, cx - 4, cy - 10, catOrg);
    s.fillTriangle(cx + 14, cy - 4, cx + 12, cy - 17, cx + 4, cy - 10, catOrg);
    s.fillTriangle(cx - 11, cy - 7, cx - 10, cy - 13, cx - 6, cy - 9, earPnk);
    s.fillTriangle(cx + 11, cy - 7, cx + 10, cy - 13, cx + 6, cy - 9, earPnk);
    s.fillCircle(cx, cy, 13, catOrg);
    s.fillCircle(cx - 5, cy - 2, 2, eyeDk);
    s.fillCircle(cx + 5, cy - 2, 2, eyeDk);
    s.fillCircle(cx - 8, cy + 2, 2, earPnk);
    s.fillCircle(cx + 8, cy + 2, 2, earPnk);
    s.fillTriangle(cx - 2, cy + 1, cx + 2, cy + 1, cx, cy + 3, earPnk);

    useFont(s, FontSlot::VN16);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, COL_BG_DARK, false);
    s.drawString("Thú cưng", 120, 84);

    useFont(s, FontSlot::VN14);
    const PetModel& pm = pet_.model();
    char sub[40];
    if (pm.isSleeping()) {
        snprintf(sub, sizeof(sub), "Đang ngủ · Năng lượng %u%%", pm.energy());
    } else {
        snprintf(sub, sizeof(sub), "No %u%% · Vui %u%% · Nhấn mở", pm.hunger(), pm.happiness());
    }
    s.setTextColor(catOrg, COL_BG_DARK, false);
    s.drawString(sub, 120, 104);

    drawPageDots(s, 4, 5, 120, 125);
    if (topbarVisible_) drawStatusBar(s);
}

// ==================== INNER TIER APPS (ENTER TO OPEN, HOLD TO EXIT) ====================

void UIManager::drawCalendarDetail(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    DateTime now = clock_.now();
    uint16_t yr = calendar_.viewYear();
    uint8_t  mo = calendar_.viewMonth();

    useFont(s, FontSlot::VN16);
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "← Tháng %02u/%04u →", mo, yr);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    s.drawString(hdr, 8, 12);

    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Giữ:Thoát", DisplayDriver::WIDTH - 6, 12);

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

void UIManager::drawHaList(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    int count = ha_.entityCount();
    bool haOk = (ha_.state() == HaState::READY);

    drawHaIcon(s, 8, 5, haOk);
    useFont(s, FontSlot::VN16);
    char hdr[36];
    snprintf(hdr, sizeof(hdr), "Thiết bị (%d)", count);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(haOk ? TFT_WHITE : COL_SUNDAY, COL_BAR_BG, false);
    s.drawString(hdr, 26, 12);

    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Giữ:Thoát", DisplayDriver::WIDTH - 6, 12);

    if (count == 0) {
        s.setTextDatum(MC_DATUM);
        s.setTextColor(TFT_WHITE, COL_BG_DARK, false);
        s.drawString("Chưa có thiết bị HA", 120, 58);
        s.setTextColor(COL_ACCENT, COL_BG_DARK, false);
        s.drawString("Vào Web để chọn thiết bị", 120, 82);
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

void UIManager::drawMusicControl(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);

    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    s.drawString("Nhạc (BLE)", 8, 12);

    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Giữ:Thoát", DisplayDriver::WIDTH - 6, 12);

    // Status line (y = 36)
    bool bleConn = (ble_.state() == BleState::CONNECTED);
    s.setTextDatum(MC_DATUM);
    if (musicMsg_[0] != '\0') {
        s.setTextColor(bleConn ? COL_GREEN_SOFT : COL_SUNDAY, COL_BG_DARK, false);
        s.drawString(musicMsg_, 120, 36);
    } else if (bleConn) {
        s.setTextColor(COL_GREEN_SOFT, COL_BG_DARK, false);
        s.drawString("Đã kết nối điện thoại", 120, 36);
    } else {
        s.setTextColor(TFT_YELLOW, COL_BG_DARK, false);
        s.drawString("Ghép đôi Bluetooth: TS-ESP32-S3", 120, 36);
    }

    // 5 crisp vector remote buttons: Prev, Play/Pause, Next, Vol-, Vol+
    const int bw = 42, bh = 42, gap = 5;
    const int startX = (DisplayDriver::WIDTH - (5 * bw + 4 * gap)) / 2;
    const int by = 54;

    for (int i = 0; i < 5; ++i) {
        int bx = startX + i * (bw + gap);
        int cx = bx + bw / 2;
        int cy = by + bh / 2;
        bool sel = (i == musicIndex_);
        uint16_t bg = sel ? COL_HIGHLIGHT : COL_CARD_BG;
        uint16_t fg = sel ? TFT_WHITE : 0xCE79;

        s.fillRoundRect(bx, by, bw, bh, 8, bg);
        if (sel) s.drawRoundRect(bx, by, bw, bh, 8, COL_ACCENT);

        switch (i) {
            case 0: // Previous (|<)
                s.fillRect(cx - 8, cy - 7, 3, 14, fg);
                s.fillTriangle(cx - 4, cy, cx + 8, cy - 7, cx + 8, cy + 7, fg);
                break;
            case 1: // Play / Pause (>|)
                s.fillTriangle(cx - 9, cy - 8, cx - 9, cy + 8, cx + 2, cy, fg);
                s.fillRect(cx + 5, cy - 7, 3, 14, fg);
                break;
            case 2: // Next (>|)
                s.fillTriangle(cx - 8, cy - 7, cx - 8, cy + 7, cx + 4, cy, fg);
                s.fillRect(cx + 5, cy - 7, 3, 14, fg);
                break;
            case 3: // Vol -
                s.fillRect(cx - 10, cy - 3, 4, 6, fg);
                s.fillTriangle(cx - 6, cy - 3, cx - 6, cy + 3, cx, cy - 8, fg);
                s.fillTriangle(cx - 6, cy + 3, cx, cy - 8, cx, cy + 8, fg);
                s.fillRect(cx + 3, cy - 1, 8, 2, fg);
                break;
            case 4: // Vol +
                s.fillRect(cx - 10, cy - 3, 4, 6, fg);
                s.fillTriangle(cx - 6, cy - 3, cx - 6, cy + 3, cx, cy - 8, fg);
                s.fillTriangle(cx - 6, cy + 3, cx, cy - 8, cx, cy + 8, fg);
                s.fillRect(cx + 3, cy - 1, 8, 2, fg);
                s.fillRect(cx + 6, cy - 4, 2, 8, fg);
                break;
        }
    }

    // Selected button label below
    static const char* kLabels[5] = {
        "Lùi bài", "Phát / Tạm dừng", "Qua bài", "Giảm âm lượng", "Tăng âm lượng"
    };
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(TFT_WHITE, COL_BG_DARK, false);
    s.drawString(kLabels[musicIndex_], 120, 115);
}

// ==================== MENU & SYSTEM RENDERERS ====================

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
        "Tải lại thiết bị HA",
        "Cảm biến chi tiết",
        "Kết nối Wi-Fi & BLE",
        "Phát Wi-Fi (AP)",
        "Hệ thống & Pin",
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
        if (idx == 3 && wifi_.isApSetupActive()) {
            s.setTextDatum(MR_DATUM);
            s.setTextColor(TFT_YELLOW, bg, false);
            s.drawString(sel ? "ĐANG PHÁT →" : "ĐANG PHÁT", DisplayDriver::WIDTH - 12, y + 12);
        } else if (sel) {
            s.setTextDatum(MR_DATUM);
            s.setTextColor(TFT_YELLOW, bg, false);
            s.drawString("→", DisplayDriver::WIDTH - 12, y + 12);
        }
    }
}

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
    s.drawString("Bấm:Bật/Tắt · Giữ:Thoát", DisplayDriver::WIDTH - 6, 12);

    const SensorData& sd = sensors_.data();
    char buf[64];

    // Card 0: BMP280
    bool bmpSel = (sensorSel_ == 0);
    bool bmpOn  = ((uiSensorMask_ & SensorManager::SENSOR_BMP280) != 0) || sensors_.isBmpActive();
    uint16_t bmpBg = bmpSel ? COL_HIGHLIGHT : COL_CARD_BG;
    s.fillRoundRect(6, 27, DisplayDriver::WIDTH - 12, 46, 6, bmpBg);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(TFT_CYAN, bmpBg, false);
    s.drawString("Môi trường (BMP280)", 14, 39);

    uint16_t bmpPillBg = bmpOn ? COL_GREEN_BG : COL_OFF_BG;
    uint16_t bmpPillFg = bmpOn ? COL_GREEN_SOFT : COL_MUTED;
    s.fillRoundRect(DisplayDriver::WIDTH - 52, 31, 40, 16, 4, bmpPillBg);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(bmpPillFg, bmpPillBg, false);
    s.drawString(bmpOn ? "BẬT" : "TẮT", DisplayDriver::WIDTH - 32, 39);

    s.setTextDatum(ML_DATUM);
    if (!sd.bmpReady) {
        s.setTextColor(COL_SUNDAY, bmpBg, false);
        s.drawString("Không tìm thấy cảm biến", 14, 59);
    } else if (!bmpOn) {
        s.setTextColor(COL_MUTED, bmpBg, false);
        s.drawString("Đang tắt · Bấm để bật đo", 14, 59);
    } else {
        snprintf(buf, sizeof(buf), "Nhiệt: %.1f°C · Áp: %.1f hPa", sd.temperatureC, sd.pressureHpa);
        s.setTextColor(TFT_WHITE, bmpBg, false);
        s.drawString(buf, 14, 59);
    }

    // Card 1: QMI8658C
    bool qmiSel = (sensorSel_ == 1);
    bool qmiOn  = ((uiSensorMask_ & SensorManager::SENSOR_QMI8658) != 0) || sensors_.isQmiActive();
    uint16_t qmiBg = qmiSel ? COL_HIGHLIGHT : COL_CARD_BG;
    s.fillRoundRect(6, 78, DisplayDriver::WIDTH - 12, 50, 6, qmiBg);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(TFT_YELLOW, qmiBg, false);
    s.drawString("6 trục (QMI8658C)", 14, 90);

    uint16_t qmiPillBg = qmiOn ? COL_GREEN_BG : COL_OFF_BG;
    uint16_t qmiPillFg = qmiOn ? COL_GREEN_SOFT : COL_MUTED;
    s.fillRoundRect(DisplayDriver::WIDTH - 52, 82, 40, 16, 4, qmiPillBg);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(qmiPillFg, qmiPillBg, false);
    s.drawString(qmiOn ? "BẬT" : "TẮT", DisplayDriver::WIDTH - 32, 90);

    s.setTextDatum(ML_DATUM);
    if (!sd.qmiReady) {
        s.setTextColor(COL_SUNDAY, qmiBg, false);
        s.drawString("Không tìm thấy cảm biến", 14, 108);
    } else if (!qmiOn) {
        s.setTextColor(COL_MUTED, qmiBg, false);
        s.drawString("Đang tắt · Bấm để bật đo", 14, 111);
    } else {
        snprintf(buf, sizeof(buf), "G: %.2f, %.2f, %.2f g", sd.ax, sd.ay, sd.az);
        s.setTextColor(TFT_WHITE, qmiBg, false);
        s.drawString(buf, 14, 106);
        snprintf(buf, sizeof(buf), "Q: %.0f, %.0f, %.0f dps", sd.gx, sd.gy, sd.gz);
        s.setTextColor(COL_MUTED, qmiBg, false);
        s.drawString(buf, 14, 120);
    }
}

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
    s.drawString("Bấm:Bật/Tắt · Giữ:Thoát", DisplayDriver::WIDTH - 6, 12);

    const AppSettings& cfg = settings_.get();
    char buf[64];

    // Card 0: Wi-Fi
    bool wifiSel = (connectSel_ == 0);
    bool wifiOn  = cfg.wifiEnabled;
    bool apOn    = wifi_.isApSetupActive();
    uint16_t wifiBg = wifiSel ? COL_HIGHLIGHT : COL_CARD_BG;
    s.fillRoundRect(6, 27, DisplayDriver::WIDTH - 12, 48, 6, wifiBg);
    s.setTextDatum(ML_DATUM);
    if (apOn) {
        s.setTextColor(TFT_YELLOW, wifiBg, false);
        s.drawString("AP: TS-ESP32-S3-Setup", 14, 40);
    } else if (!wifiOn) {
        s.setTextColor(TFT_CYAN, wifiBg, false);
        s.drawString("Wi-Fi 2.4GHz", 14, 40);
    } else if (wifi_.isConnected()) {
        String curSsid = wifi_.connectedSsid();
        char ssidBuf[24];
        truncateUtf8Px(s, curSsid.c_str(), 120, ssidBuf, sizeof(ssidBuf));
        snprintf(buf, sizeof(buf), "Wi-Fi: %s", ssidBuf);
        s.setTextColor(COL_GREEN_SOFT, wifiBg, false);
        s.drawString(buf, 14, 40);
    } else {
        s.setTextColor(COL_SUNDAY, wifiBg, false);
        s.drawString("Wi-Fi: Đang kết nối...", 14, 40);
    }

    uint16_t wifiPillBg = apOn ? COL_EDIT_BG : (wifiOn ? COL_GREEN_BG : COL_OFF_BG);
    uint16_t wifiPillFg = apOn ? TFT_YELLOW  : (wifiOn ? COL_GREEN_SOFT : COL_MUTED);
    s.fillRoundRect(DisplayDriver::WIDTH - 52, 31, 40, 16, 4, wifiPillBg);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(wifiPillFg, wifiPillBg, false);
    s.drawString(apOn ? "AP" : (wifiOn ? "BẬT" : "TẮT"), DisplayDriver::WIDTH - 32, 39);

    s.setTextDatum(ML_DATUM);
    if (apOn) {
        uint32_t rem = wifi_.apSetupRemainingSec();
        snprintf(buf, sizeof(buf), "http://%s (%lum%02lus)",
                 wifi_.apIpString().c_str(),
                 static_cast<unsigned long>(rem / 60UL),
                 static_cast<unsigned long>(rem % 60UL));
        s.setTextColor(TFT_WHITE, wifiBg, false);
        s.drawString(buf, 14, 60);
    } else if (!wifiOn) {
        s.setTextColor(COL_MUTED, wifiBg, false);
        s.drawString("Đang tắt · Bấm để bật Wi-Fi", 14, 60);
    } else {
        snprintf(buf, sizeof(buf), "IP: %s · %lddBm",
                 wifi_.ipString().c_str(), static_cast<long>(wifi_.rssi()));
        s.setTextColor(TFT_WHITE, wifiBg, false);
        s.drawString(buf, 14, 60);
    }

    // Card 1: Bluetooth BLE
    bool bleSel  = (connectSel_ == 1);
    bool bleOn   = cfg.bleEnabled;
    bool bleConn = (ble_.state() == BleState::CONNECTED);
    uint16_t bleBg = bleSel ? COL_HIGHLIGHT : COL_CARD_BG;
    s.fillRoundRect(6, 80, DisplayDriver::WIDTH - 12, 48, 6, bleBg);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(bleConn ? COL_GREEN_SOFT : TFT_YELLOW, bleBg, false);
    s.drawString("Bluetooth BLE", 14, 93);

    uint16_t blePillBg = bleOn ? COL_GREEN_BG : COL_OFF_BG;
    uint16_t blePillFg = bleOn ? COL_GREEN_SOFT : COL_MUTED;
    s.fillRoundRect(DisplayDriver::WIDTH - 52, 84, 40, 16, 4, blePillBg);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(blePillFg, blePillBg, false);
    s.drawString(bleOn ? "BẬT" : "TẮT", DisplayDriver::WIDTH - 32, 92);

    s.setTextDatum(ML_DATUM);
    if (!bleOn) {
        s.setTextColor(COL_MUTED, bleBg, false);
        s.drawString("Đang tắt · Bấm để bật BLE", 14, 113);
    } else if (bleConn) {
        snprintf(buf, sizeof(buf), "Đã nối ĐT · ACK: %lu", static_cast<unsigned long>(ble_.ackCount()));
        s.setTextColor(TFT_WHITE, bleBg, false);
        s.drawString(buf, 14, 113);
    } else if (ble_.state() == BleState::ADVERTISING) {
        snprintf(buf, sizeof(buf), "Đang phát (%lus) · 0dBm", static_cast<unsigned long>(ble_.advRemainingSec()));
        s.setTextColor(TFT_WHITE, bleBg, false);
        s.drawString(buf, 14, 113);
    } else {
        s.setTextColor(COL_MUTED, bleBg, false);
        s.drawString("Chờ (Standby) · Vào Nhạc để nối", 14, 113);
    }
}

void UIManager::drawWifiApSetup(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    s.drawString("Phát Wi-Fi (AP)", 8, 12);
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Giữ:Quay lại", DisplayDriver::WIDTH - 6, 12);

    char buf[64];
    bool apOn = wifi_.isApSetupActive();

    if (!apOn) {
        const AppSettings& cfg = settings_.get();
        s.fillRoundRect(6, 27, DisplayDriver::WIDTH - 12, 66, 6, COL_CARD_BG);
        s.setTextDatum(ML_DATUM);

        s.setTextColor(COL_MUTED, COL_CARD_BG, false);
        s.drawString("Trạng thái: Đang tắt", 14, 40);

        if (wifi_.isConnected()) {
            String cur = wifi_.connectedSsid();
            char ssidBuf[22];
            truncateUtf8Px(s, cur.c_str(), 125, ssidBuf, sizeof(ssidBuf));
            snprintf(buf, sizeof(buf), "Đang nối: %s", ssidBuf);
            s.setTextColor(COL_GREEN_SOFT, COL_CARD_BG, false);
        } else if (!cfg.wifiEnabled) {
            snprintf(buf, sizeof(buf), "Wi-Fi hiện tại: Đang tắt");
            s.setTextColor(COL_MUTED, COL_CARD_BG, false);
        } else {
            snprintf(buf, sizeof(buf), "Wi-Fi: Chưa kết nối");
            s.setTextColor(COL_SUNDAY, COL_CARD_BG, false);
        }
        s.drawString(buf, 14, 59);

        s.setTextColor(TFT_YELLOW, COL_CARD_BG, false);
        s.drawString("Bật AP sẽ tạm ngắt Wi-Fi cũ", 14, 79);

        s.fillRoundRect(6, 99, DisplayDriver::WIDTH - 12, 29, 6, COL_HIGHLIGHT);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(TFT_WHITE, COL_HIGHLIGHT, false);
        s.drawString("Bấm Enter: Bật phát AP (5 phút)", DisplayDriver::WIDTH / 2, 114);
    } else {
        uint32_t rem = wifi_.apSetupRemainingSec();
        uint8_t clients = wifi_.apClientCount();

        s.fillRoundRect(6, 26, DisplayDriver::WIDTH - 12, 72, 6, COL_CARD_BG);

        // Row 1: SSID + countdown pill
        s.setTextDatum(ML_DATUM);
        s.setTextColor(TFT_YELLOW, COL_CARD_BG, false);
        s.drawString("TS-ESP32-S3-Setup", 12, 38);

        snprintf(buf, sizeof(buf), "%lum%02lus",
                 static_cast<unsigned long>(rem / 60UL),
                 static_cast<unsigned long>(rem % 60UL));
        s.fillRoundRect(DisplayDriver::WIDTH - 58, 30, 46, 16, 4, COL_GREEN_BG);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(COL_GREEN_SOFT, COL_GREEN_BG, false);
        s.drawString(buf, DisplayDriver::WIDTH - 35, 38);

        // Row 2: Open network (no password)
        s.setTextDatum(ML_DATUM);
        s.setTextColor(COL_MUTED, COL_CARD_BG, false);
        s.drawString("Mật khẩu: Không có (Mở)", 12, 55);

        // Row 3: Full Web URL / IP
        snprintf(buf, sizeof(buf), "Web: http://%s", wifi_.apIpString().c_str());
        s.setTextColor(TFT_CYAN, COL_CARD_BG, false);
        s.drawString(buf, 12, 71);

        // Row 4: Connected clients count
        snprintf(buf, sizeof(buf), "Máy nối: %u · Vào Web nạp Wi-Fi", static_cast<unsigned>(clients));
        s.setTextColor(clients > 0 ? COL_GREEN_SOFT : TFT_WHITE, COL_CARD_BG, false);
        s.drawString(buf, 12, 87);

        // Bottom toggle button
        s.fillRoundRect(6, 102, DisplayDriver::WIDTH - 12, 26, 6, COL_EDIT_BG);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(TFT_YELLOW, COL_EDIT_BG, false);
        s.drawString("Bấm Enter: Tắt AP & nối lại Wi-Fi", DisplayDriver::WIDTH / 2, 115);
    }
}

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
        "Chỉnh ngày giờ",
        "Web UI (5 phút)",
        "Tự tắt sâu",
        "Tắt nguồn (Sleep)"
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
            case 11:
                if (power_.isUsbMode()) {
                    snprintf(val, sizeof(val), "USB (Bật)");
                } else {
                    uint32_t rem = power_.remoteTempRemainingSec();
                    if (rem > 0) {
                        snprintf(val, sizeof(val), "%lum%02lus",
                                 static_cast<unsigned long>(rem / 60UL),
                                 static_cast<unsigned long>(rem % 60UL));
                    } else {
                        snprintf(val, sizeof(val), "Tắt (Bấm)");
                    }
                }
                break;
            case 12:
                if (cfg.autoDeepSleepMinutes == 0) {
                    snprintf(val, sizeof(val), "Tắt");
                } else if (cfg.autoDeepSleepMinutes < 60) {
                    snprintf(val, sizeof(val), "%u phút", static_cast<unsigned>(cfg.autoDeepSleepMinutes));
                } else {
                    snprintf(val, sizeof(val), "%u giờ", static_cast<unsigned>(cfg.autoDeepSleepMinutes / 60U));
                }
                break;
            case 13:
                snprintf(val, sizeof(val), "Mở →");
                break;
        }
        s.setTextDatum(MR_DATUM);
        s.setTextColor(sel ? TFT_YELLOW : COL_ACCENT, bg, false);
        s.drawString(val, DisplayDriver::WIDTH - 12, y + 12);
    }
}

void UIManager::drawPowerOffConfirm(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_SUNDAY, COL_BAR_BG, false);
    s.drawString("Tắt nguồn sâu", 8, 12);

    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString("Xoay:Chọn · Bấm", DisplayDriver::WIDTH - 6, 12);

    s.setTextDatum(MC_DATUM);
    useFont(s, FontSlot::VN16);
    s.setTextColor(TFT_WHITE, COL_BG_DARK, false);
    s.drawString("Đưa máy vào Deep Sleep?", DisplayDriver::WIDTH / 2, 46);

    useFont(s, FontSlot::VN14);
    s.setTextColor(COL_MUTED, COL_BG_DARK, false);
    s.drawString("Nhấn nút xoay để bật lại", DisplayDriver::WIDTH / 2, 68);

    // Two side-by-side buttons: [ Hủy ] (default) | [ Tắt nguồn ]
    uint16_t cancelBg = !powerOffConfirmYes_ ? COL_HIGHLIGHT : COL_CARD_BG;
    uint16_t okBg     =  powerOffConfirmYes_ ? COL_SUNDAY    : COL_CARD_BG;

    s.fillRoundRect(16, 90, 96, 30, 6, cancelBg);
    s.fillRoundRect(128, 90, 96, 30, 6, okBg);

    useFont(s, FontSlot::VN16);
    s.setTextColor(TFT_WHITE, cancelBg, false);
    s.drawString("Hủy", 64, 106);

    s.setTextColor(powerOffConfirmYes_ ? TFT_BLACK : TFT_WHITE, okBg, false);
    s.drawString("Tắt nguồn", 176, 106);
}

void UIManager::drawBatteryInfo(TFT_eSprite& s) {
    s.fillSprite(COL_BG_DARK);
    s.fillRect(0, 0, DisplayDriver::WIDTH, 22, COL_BAR_BG);
    useFont(s, FontSlot::VN16);
    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_ACCENT, COL_BAR_BG, false);
    const char* pageTitle = (sysPowerPage_ == 0) ? "Pin & Thời lượng"
                          : (sysPowerPage_ == 1) ? "Ngủ nông (Light)"
                          : (sysPowerPage_ == 2) ? "Ngủ sâu (Deep)"
                                                 : "CPU & Hệ thống";
    const char* pageIdx   = (sysPowerPage_ == 0) ? "1/4 · Xoay"
                          : (sysPowerPage_ == 1) ? "2/4 · Xoay"
                          : (sysPowerPage_ == 2) ? "3/4 · Xoay"
                                                 : "4/4 · Xoay";
    s.drawString(pageTitle, 8, 12);
    useFont(s, FontSlot::VN14);
    s.setTextDatum(MR_DATUM);
    s.setTextColor(COL_MUTED, COL_BAR_BG, false);
    s.drawString(pageIdx, DisplayDriver::WIDTH - 6, 12);

    char buf[64];

    if (sysPowerPage_ == 0) {
        PowerStatus ps = power_.readStatus();
        ActiveBatterySession act = batLog_.activeSession();

        // Card 1: Battery Level Bar + Voltage + Charge State
        s.fillRoundRect(6, 26, DisplayDriver::WIDTH - 12, 42, 6, COL_CARD_BG);
        s.setTextDatum(ML_DATUM);
        if (ps.hasBatteryMonitor) {
            snprintf(buf, sizeof(buf), "%d%% · %.2fV", ps.batteryPercent, ps.batteryVoltage);
            s.setTextColor((ps.batteryPercent <= 20) ? COL_SUNDAY : COL_GREEN_SOFT, COL_CARD_BG, false);
        } else {
            snprintf(buf, sizeof(buf), "Nguồn: %s", ps.sourceLabel);
            s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
        }
        s.drawString(buf, 12, 38);

        const char* stLbl = ps.usbConnected ? (ps.charging ? "SẠC" : "ĐẦY") : "PIN";
        uint16_t pillBg = ps.usbConnected ? COL_BLUE_BG : ((ps.batteryPercent <= 20) ? COL_OFF_BG : COL_GREEN_BG);
        uint16_t pillFg = ps.usbConnected ? COL_ACCENT : ((ps.batteryPercent <= 20) ? COL_SUNDAY : COL_GREEN_SOFT);
        s.fillRoundRect(DisplayDriver::WIDTH - 52, 30, 40, 16, 4, pillBg);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(pillFg, pillBg, false);
        s.drawString(stLbl, DisplayDriver::WIDTH - 32, 38);

        // Progress bar (y = 53, h = 8)
        const int barX = 12, barY = 53, barW = DisplayDriver::WIDTH - 24, barH = 8;
        s.fillRoundRect(barX, barY, barW, barH, 3, COL_BG_DARK);
        if (ps.hasBatteryMonitor && ps.batteryPercent > 0) {
            int fillW = (barW * ps.batteryPercent) / 100;
            if (fillW < 4) fillW = 4;
            uint16_t barCol = (ps.batteryPercent <= 20) ? COL_SUNDAY : (ps.charging ? COL_ACCENT : COL_GREEN_SOFT);
            s.fillRoundRect(barX, barY, fillW, barH, 3, barCol);
        }

        // Card 2: Active / Last Session & Daily NVS
        s.fillRoundRect(6, 72, DisplayDriver::WIDTH - 12, 58, 6, COL_CARD_BG);
        s.setTextDatum(ML_DATUM);
        if (act.active) {
            uint32_t h = act.durationSec / 3600UL;
            uint32_t m = (act.durationSec % 3600UL) / 60UL;
            snprintf(buf, sizeof(buf), "Phiên: %lug %lup (%d→%d%%)",
                     static_cast<unsigned long>(h), static_cast<unsigned long>(m),
                     act.startPct, act.curPct);
            s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
            s.drawString(buf, 12, 85);

            if (act.avgMaEst >= 1.0f && act.remainSecEst > 0) {
                uint32_t rh = act.remainSecEst / 3600UL;
                uint32_t rm = (act.remainSecEst % 3600UL) / 60UL;
                snprintf(buf, sizeof(buf), "~%.0fmA · Còn ~%lug %lup",
                         act.avgMaEst, static_cast<unsigned long>(rh), static_cast<unsigned long>(rm));
            } else {
                snprintf(buf, sizeof(buf), "Đang tính dòng TB & còn lại...");
            }
            s.setTextColor(TFT_CYAN, COL_CARD_BG, false);
            s.drawString(buf, 12, 102);
        } else {
            BatterySession last;
            if (batLog_.getSession(0, last)) {
                uint32_t h = last.durationSec / 3600UL;
                uint32_t m = (last.durationSec % 3600UL) / 60UL;
                snprintf(buf, sizeof(buf), "Gần nhất: %lug %lup (%d→%d%%)",
                         static_cast<unsigned long>(h), static_cast<unsigned long>(m),
                         last.startPct, last.endPct);
                s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
                s.drawString(buf, 12, 85);
                snprintf(buf, sizeof(buf), "Dòng TB ước tính: ~%umA", static_cast<unsigned>(last.avgMaEst));
                s.setTextColor(TFT_CYAN, COL_CARD_BG, false);
                s.drawString(buf, 12, 102);
            } else {
                s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
                s.drawString("Đang dùng USB (chưa có phiên)", 12, 86);
                s.setTextColor(COL_MUTED, COL_CARD_BG, false);
                s.drawString("Rút USB để bắt đầu ghi log", 12, 103);
            }
        }

        DailyBatteryStat day0;
        if (batLog_.getDay(0, day0)) {
            uint32_t dh = day0.totalBatterySec / 3600UL;
            uint32_t dm = (day0.totalBatterySec % 3600UL) / 60UL;
            snprintf(buf, sizeof(buf), "Hôm nay: %lug %lup (%u phiên)",
                     static_cast<unsigned long>(dh), static_cast<unsigned long>(dm), day0.sessionCount);
        } else {
            snprintf(buf, sizeof(buf), "Chi tiết & biểu đồ: xem trên Web");
        }
        s.setTextColor(COL_MUTED, COL_CARD_BG, false);
        s.drawString(buf, 12, 119);
    } else if (sysPowerPage_ == 1) {
        // Page 2/3: Screen-Off Sleep Log (frozen pre-wake metrics, no fake mA)
        SleepDrainRecord rec;
        int slpCnt = batLog_.sleepRecordCount();

        s.fillRoundRect(6, 26, DisplayDriver::WIDTH - 12, 60, 6, COL_CARD_BG);
        s.setTextDatum(ML_DATUM);
        if (slpCnt > 0 && batLog_.getSleepRecord(0, rec)) {
            uint32_t sh = rec.durationSec / 3600UL;
            uint32_t sm = (rec.durationSec % 3600UL) / 60UL;
            if (sh > 0) {
                snprintf(buf, sizeof(buf), "Ngủ: %lug %lup (%02u:%02u→%02u:%02u)",
                         static_cast<unsigned long>(sh), static_cast<unsigned long>(sm),
                         rec.startHour, rec.startMin, rec.endHour, rec.endMin);
            } else {
                snprintf(buf, sizeof(buf), "Ngủ: %lup (%02u:%02u→%02u:%02u)",
                         static_cast<unsigned long>(sm),
                         rec.startHour, rec.startMin, rec.endHour, rec.endMin);
            }
            s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
            s.drawString(buf, 12, 39);

            int dPct = static_cast<int>(rec.startPct) - static_cast<int>(rec.endPct);
            snprintf(buf, sizeof(buf), "Pin: %d%% → %d%% (%s%d%%)",
                     rec.startPct, rec.endPct, dPct > 0 ? "-" : "", dPct > 0 ? dPct : 0);
            s.setTextColor(COL_GREEN_SOFT, COL_CARD_BG, false);
            s.drawString(buf, 12, 56);

            snprintf(buf, sizeof(buf), "Áp: %.2fV → %.2fV",
                     rec.startMv / 1000.0f, rec.endMv / 1000.0f);
            s.setTextColor(TFT_CYAN, COL_CARD_BG, false);
            s.drawString(buf, 12, 73);
        } else {
            s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
            s.drawString("Chưa có phiên ngủ tắt màn", 12, 46);
            s.setTextColor(COL_MUTED, COL_CARD_BG, false);
            s.drawString("Tắt màn trên pin ≥6p để ghi", 12, 66);
        }

        s.fillRoundRect(6, 90, DisplayDriver::WIDTH - 12, 40, 6, COL_CARD_BG);
        s.setTextDatum(ML_DATUM);
        if (slpCnt > 0 && batLog_.getSleepRecord(0, rec)) {
            snprintf(buf, sizeof(buf), "Mức sụt áp: %d mV/h", static_cast<int>(rec.mvPerHour));
            s.setTextColor(TFT_YELLOW, COL_CARD_BG, false);
            s.drawString(buf, 12, 102);
        } else {
            s.setTextColor(COL_MUTED, COL_CARD_BG, false);
            s.drawString("Mức sụt áp: -- mV/h", 12, 102);
        }
        snprintf(buf, sizeof(buf), "Đã lưu: %d phiên ngủ · LS:%s",
                 slpCnt, power_.isLightSleepConfigured() ? "ON" : "OFF");
        s.setTextColor(COL_MUTED, COL_CARD_BG, false);
        s.drawString(buf, 12, 119);
    } else if (sysPowerPage_ == 2) {
        // Page 3/4: Deep Sleep (Off -> Wake) battery delta log
        DeepSleepRecord dr;
        int deepCnt = batLog_.deepRecordCount();

        s.fillRoundRect(6, 26, DisplayDriver::WIDTH - 12, 60, 6, COL_CARD_BG);
        s.setTextDatum(ML_DATUM);
        if (deepCnt > 0 && batLog_.getDeepRecord(0, dr)) {
            const char* rLbl = (dr.reason == static_cast<uint8_t>(PowerOffReason::AUTO_IDLE))   ? "AUTO"
                             : (dr.reason == static_cast<uint8_t>(PowerOffReason::LOW_BATTERY)) ? "LOW5%"
                             : (dr.reason == static_cast<uint8_t>(PowerOffReason::USER_MENU))   ? "USER"
                                                                                                 : "CLI";
            uint32_t dh = dr.durationSec / 3600UL;
            uint32_t dm = (dr.durationSec % 3600UL) / 60UL;
            if (dr.durationSec > 0) {
                snprintf(buf, sizeof(buf), "Ngủ sâu: %lug %lup (%s)",
                         static_cast<unsigned long>(dh), static_cast<unsigned long>(dm), rLbl);
            } else {
                snprintf(buf, sizeof(buf), "Ngủ sâu: Dậy %02u:%02u (%s)",
                         dr.wakeHour, dr.wakeMin, rLbl);
            }
            s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
            s.drawString(buf, 12, 39);

            int dPct = static_cast<int>(dr.startPct) - static_cast<int>(dr.endPct);
            if (dr.wokeOnUsb) {
                snprintf(buf, sizeof(buf), "Pin: %d%% → %d%% (USB)", dr.startPct, dr.endPct);
            } else if (dPct > 0) {
                snprintf(buf, sizeof(buf), "Pin: %d%% → %d%% (-%d%%)", dr.startPct, dr.endPct, dPct);
            } else {
                snprintf(buf, sizeof(buf), "Pin: %d%% → %d%% (0%%)", dr.startPct, dr.endPct);
            }
            s.setTextColor(COL_GREEN_SOFT, COL_CARD_BG, false);
            s.drawString(buf, 12, 56);

            snprintf(buf, sizeof(buf), "Áp: %.2fV → %.2fV",
                     dr.startMv / 1000.0f, dr.endMv / 1000.0f);
            s.setTextColor(TFT_CYAN, COL_CARD_BG, false);
            s.drawString(buf, 12, 73);
        } else {
            s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
            s.drawString("Chưa có lịch sử ngủ sâu", 12, 46);
            s.setTextColor(COL_MUTED, COL_CARD_BG, false);
            s.drawString("Tắt sâu rồi nhấn Enter để đo", 12, 66);
        }

        s.fillRoundRect(6, 90, DisplayDriver::WIDTH - 12, 40, 6, COL_CARD_BG);
        s.setTextDatum(ML_DATUM);
        if (deepCnt > 0 && batLog_.getDeepRecord(0, dr)) {
            if (dr.wokeOnUsb) {
                snprintf(buf, sizeof(buf), "Chênh áp: Dậy lúc cắm USB");
            } else if (dr.deltaMv > 0) {
                snprintf(buf, sizeof(buf), "Chênh áp: -%d mV", static_cast<int>(dr.deltaMv));
            } else {
                snprintf(buf, sizeof(buf), "Chênh áp: +%d mV (giữ áp)", static_cast<int>(-dr.deltaMv));
            }
            s.setTextColor(TFT_YELLOW, COL_CARD_BG, false);
            s.drawString(buf, 12, 102);
        } else {
            s.setTextColor(COL_MUTED, COL_CARD_BG, false);
            s.drawString("Chênh áp: -- mV", 12, 102);
        }
        snprintf(buf, sizeof(buf), "Đã lưu: %d lần ngủ sâu (NVS)", deepCnt);
        s.setTextColor(COL_MUTED, COL_CARD_BG, false);
        s.drawString(buf, 12, 119);
    } else {
        // Page 4/4: CPU Frequency, Core 0 / Core 1 Load Bars, Heap & Power Profile
        s.fillRoundRect(6, 26, DisplayDriver::WIDTH - 12, 54, 6, COL_CARD_BG);
        s.setTextDatum(ML_DATUM);
        snprintf(buf, sizeof(buf), "CPU: %luMHz (%s) · %s",
                 static_cast<unsigned long>(power_.currentCpuMhz()),
                 power_.cpuProfileLabel(),
                 power_.isUsbMode() ? "USB" : "PIN");
        s.setTextColor(TFT_CYAN, COL_CARD_BG, false);
        s.drawString(buf, 12, 37);

        int8_t l0 = power_.cpuLoadCore0();
        int8_t l1 = power_.cpuLoadCore1();

        // Core 0 bar
        snprintf(buf, sizeof(buf), "C0: %s", l0 >= 0 ? "" : "--");
        if (l0 >= 0) snprintf(buf, sizeof(buf), "C0:%3d%%", l0);
        s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
        s.drawString(buf, 12, 53);
        s.fillRoundRect(68, 49, 152, 7, 3, COL_BG_DARK);
        if (l0 > 0) s.fillRoundRect(68, 49, (152 * l0) / 100, 7, 3, COL_ACCENT);

        // Core 1 bar
        if (l1 >= 0) snprintf(buf, sizeof(buf), "C1:%3d%%", l1);
        else snprintf(buf, sizeof(buf), "C1: --");
        s.drawString(buf, 12, 68);
        s.fillRoundRect(68, 64, 152, 7, 3, COL_BG_DARK);
        if (l1 > 0) s.fillRoundRect(68, 64, (152 * l1) / 100, 7, 3, COL_GREEN_SOFT);

        // Card 2: Memory, Uptime & Power Radios
        s.fillRoundRect(6, 84, DisplayDriver::WIDTH - 12, 46, 6, COL_CARD_BG);
        uint32_t freeKb = ESP.getFreeHeap() / 1024UL;
        uint32_t minKb  = ESP.getMinFreeHeap() / 1024UL;
        uint32_t upMin  = (millis() / 1000UL) / 60UL;
        snprintf(buf, sizeof(buf), "RAM: %luKB (Min %luKB) · %lup",
                 static_cast<unsigned long>(freeKb),
                 static_cast<unsigned long>(minKb),
                 static_cast<unsigned long>(upMin));
        s.setTextColor(TFT_WHITE, COL_CARD_BG, false);
        s.drawString(buf, 12, 97);

        snprintf(buf, sizeof(buf), "WiFi:%s · BLE:%s · LS:OFF",
                 wifi_.powerSaveLabel(), ble_.stateShort());
        s.setTextColor(COL_MUTED, COL_CARD_BG, false);
        s.drawString(buf, 12, 116);
    }
}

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
