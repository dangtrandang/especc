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
#include "core/WallpaperManager.h"
#include "core/BatteryLogger.h"
#include "net/WiFiManager.h"
#include "net/BLEManager.h"
#include "net/HAManager.h"
#include "game/GameApp.h"

enum class ScreenId : uint8_t {
    // Outer tier (5 top-level pages via Encoder rotate)
    HOME = 0,
    APP_CALENDAR,
    APP_HA,
    APP_MUSIC,
    APP_GAME,

    // Inner tier (locked inside each app; Enter to enter, Hold to exit)
    CALENDAR_DETAIL,
    HA_LIST,
    MUSIC_CONTROL,
    GAME_PLAY,

    // Quick Menu & system sub-screens (Hold from outer tier)
    MENU,
    SENSORS,
    CONNECT,
    WIFI_AP_SETUP,
    SETTINGS,
    CLOCK_SET,
    BATTERY_INFO,
    POWER_OFF_CONFIRM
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
              WallpaperManager& wallpaper,
              BatteryLogger& batLog,
              WiFiManager& wifi,
              BLEManager& ble,
              HAManager& ha,
              GameApp& game);

    void begin();
    void handleInput(InputEvent ev);
    void update();
    void forceRedraw() { dirty_ = true; }
    void notifyActivity();
    bool consumePowerOffRequest();
    uint32_t lastActivityMs() const { return lastActivityMs_; }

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
    void drawPageDots(TFT_eSprite& s, uint8_t activePage, uint8_t totalPages, int cx, int cy);

    // Outer tier renderers
    void drawHome(TFT_eSprite& s);
    void drawAppCalendar(TFT_eSprite& s);
    void drawAppHa(TFT_eSprite& s);
    void drawAppMusic(TFT_eSprite& s);
    void drawAppGame(TFT_eSprite& s);

    // Inner tier renderers
    void drawCalendarDetail(TFT_eSprite& s);
    void drawHaList(TFT_eSprite& s);
    void drawMusicControl(TFT_eSprite& s);

    // Menu & system renderers
    void drawMenu(TFT_eSprite& s);
    void drawSensors(TFT_eSprite& s);
    void drawConnect(TFT_eSprite& s);
    void drawWifiApSetup(TFT_eSprite& s);
    void drawSettings(TFT_eSprite& s);
    void drawClockSet(TFT_eSprite& s);
    void drawBatteryInfo(TFT_eSprite& s);
    void drawPowerOffConfirm(TFT_eSprite& s);

    void openQuickMenu();
    void handleHomeInput(InputEvent ev);
    void handleAppPageInput(InputEvent ev, ScreenId prevPage, ScreenId nextPage, ScreenId enterTarget);
    void handleCalendarDetailInput(InputEvent ev);
    void handleHaListInput(InputEvent ev);
    void handleMusicControlInput(InputEvent ev);
    void handleMenuInput(InputEvent ev);
    void handleSensorsInput(InputEvent ev);
    void handleConnectInput(InputEvent ev);
    void handleWifiApSetupInput(InputEvent ev);
    void handleSettingsInput(InputEvent ev);
    void handleClockSetInput(InputEvent ev);
    void handleBatteryInfoInput(InputEvent ev);
    void handlePowerOffConfirmInput(InputEvent ev);

    void applySettingsLive();
    void enterClockSet();
    void saveClockSet();

    DisplayDriver&   display_;
    SensorManager&   sensors_;
    HapticManager&   haptic_;
    PowerManager&    power_;
    SettingsManager& settings_;
    ClockManager&     clock_;
    CalendarManager&  calendar_;
    WallpaperManager& wallpaper_;
    BatteryLogger&    batLog_;
    WiFiManager&      wifi_;
    BLEManager&      ble_;
    HAManager&       ha_;
    GameApp&         game_;

    ScreenId screen_ = ScreenId::HOME;
    FontSlot loadedFont_ = FontSlot::NONE;
    bool dirty_ = true;
    uint32_t lastPeriodicDrawMs_ = 0;
    uint32_t lastActivityMs_     = 0;
    uint32_t lastHomeStatusMs_   = 0;
    uint8_t  lastDrawnHour_      = 255;
    uint8_t  lastDrawnMinute_    = 255;
    uint8_t  lastDrawnDay_       = 255;
    bool     lastWifiConnected_  = false;
    bool     lastUsbConnected_   = false;
    int8_t   lastBatteryPct_     = -2;

    // Topbar overlay state (hidden by default on outer tier; Double-Enter on HOME toggles for 5s)
    bool     topbarVisible_   = false;
    uint32_t topbarHideAtMs_  = 0;
    uint32_t lastHomePressMs_ = 0;

    // Menu state
    int8_t menuIndex_  = 0;
    int8_t menuScroll_ = 0;
    static constexpr int8_t MENU_COUNT = 6;

    // System & Power screen page (0 = Battery & Sessions, 1 = CPU, RAM & Power)
    int8_t  sysPowerPage_ = 0;

    // Sensors screen state (0=BMP280, 1=QMI8658C; both OFF by default)
    int8_t  sensorSel_    = 0;
    uint8_t uiSensorMask_ = SensorManager::SENSOR_NONE;

    // Connect screen state (0=Wi-Fi, 1=BLE)
    int8_t  connectSel_   = 0;

    // HA list state
    int haIndex_  = 0;
    int haScroll_ = 0;

    // Music control state (5 buttons: Prev, Play/Pause, Next, Vol-, Vol+)
    int8_t musicIndex_ = 1;
    char   musicMsg_[40] = "";

    // Settings state
    int8_t settingsIndex_  = 0;
    int8_t settingsScroll_ = 0;
    bool   settingsEditing_ = false;
    static constexpr int8_t SETTINGS_COUNT = 14;

    // Power-off confirmation dialog state (default false = Cancel selected)
    bool   powerOffConfirmYes_ = false;
    bool   powerOffRequested_  = false;

    // Clock edit state
    DateTime editDt_ = {};
    int8_t   clockField_ = 0;
};
