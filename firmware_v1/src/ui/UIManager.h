#pragma once

#include <Arduino.h>
#include "drivers/DisplayDriver.h"
#include "drivers/InputManager.h"
#include "drivers/SensorManager.h"
#include "drivers/HapticManager.h"
#include "drivers/PowerManager.h"
#include "core/SettingsManager.h"
#include "core/ClockManager.h"
#include "core/CalendarManager.h"
#include "net/WiFiManager.h"
#include "net/BLEManager.h"
#include "net/HAManager.h"

enum class ScreenId : uint8_t {
    // 3 main carousel pages (Encoder rotate)
    HOME = 0,
    CALENDAR,
    HA_LIST,

    // Sub-screens accessed via Hold -> Menu
    MENU,
    CALENDAR_DETAIL,
    SENSORS,
    CONNECT,
    SETTINGS,
    CLOCK_SET
};

class UIManager {
public:
    UIManager(DisplayDriver& display,
              SensorManager& sensors,
              HapticManager& haptic,
              PowerManager& power,
              SettingsManager& settings,
              ClockManager& clock,
              CalendarManager& calendar,
              WiFiManager& wifi,
              BLEManager& ble,
              HAManager& ha);

    void begin();
    void handleInput(InputEvent ev);
    void update();
    void forceRedraw() { dirty_ = true; }
    void notifyActivity();

    ScreenId currentScreen() const { return screen_; }

private:
    enum class FontSlot : uint8_t { NONE = 0, VN14, VN16, CLOCK54 };

    void useFont(TFT_eSprite& s, FontSlot slot);
    void render();
    void drawWallpaper(TFT_eSprite& s, uint8_t wallpaperId);
    uint16_t wallpaperBgAt(uint8_t wallpaperId, int y) const;
    void drawWifiIcon(TFT_eSprite& s, int cx, int cy, bool connected, int32_t rssi);
    void drawHaIcon(TFT_eSprite& s, int cx, int cy, bool ok);
    void drawBatteryIcon(TFT_eSprite& s, int x, int y, uint8_t pct, bool charging, bool full);
    void drawStatusBar(TFT_eSprite& s);
    void drawPageDots(TFT_eSprite& s, uint8_t activePage, int cx, int cy);

    void drawHome(TFT_eSprite& s);
    void drawCalendar(TFT_eSprite& s, bool detailMode);
    void drawHaList(TFT_eSprite& s);
    void drawMenu(TFT_eSprite& s);
    void drawSensors(TFT_eSprite& s);
    void drawConnect(TFT_eSprite& s);
    void drawSettings(TFT_eSprite& s);
    void drawClockSet(TFT_eSprite& s);

    void openQuickMenu();
    void handleHomeInput(InputEvent ev);
    void handleCalendarInput(InputEvent ev);
    void handleCalendarDetailInput(InputEvent ev);
    void handleHaListInput(InputEvent ev);
    void handleMenuInput(InputEvent ev);
    void handleSensorsInput(InputEvent ev);
    void handleConnectInput(InputEvent ev);
    void handleSettingsInput(InputEvent ev);
    void handleClockSetInput(InputEvent ev);

    void applySettingsLive();
    void enterClockSet();
    void saveClockSet();

    DisplayDriver&   display_;
    SensorManager&   sensors_;
    HapticManager&   haptic_;
    PowerManager&    power_;
    SettingsManager& settings_;
    ClockManager&    clock_;
    CalendarManager& calendar_;
    WiFiManager&     wifi_;
    BLEManager&      ble_;
    HAManager&       ha_;

    ScreenId screen_ = ScreenId::HOME;
    FontSlot loadedFont_ = FontSlot::NONE;
    bool dirty_ = true;
    uint32_t lastPeriodicDrawMs_ = 0;
    uint32_t lastActivityMs_     = 0;

    // Menu state
    int8_t menuIndex_  = 0;
    int8_t menuScroll_ = 0;
    static constexpr int8_t MENU_COUNT = 5;

    // HA list state
    int haIndex_  = 0;
    int haScroll_ = 0;

    // Settings state
    int8_t settingsIndex_  = 0;
    int8_t settingsScroll_ = 0;
    bool   settingsEditing_ = false;
    static constexpr int8_t SETTINGS_COUNT = 11;

    // Clock edit state
    DateTime editDt_ = {};
    int8_t   clockField_ = 0;
};
