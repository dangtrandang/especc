#pragma once

#include <Arduino.h>
#include <FS.h>
using fs::FS;
#include <WebServer.h>
#include "drivers/DisplayDriver.h"
#include "drivers/SensorManager.h"
#include "drivers/HapticManager.h"
#include "drivers/PowerManager.h"
#include "core/SettingsManager.h"
#include "core/ClockManager.h"
#include "core/WallpaperManager.h"
#include "core/BatteryLogger.h"
#include "net/WiFiManager.h"
#include "net/BLEManager.h"
#include "net/HAManager.h"
#include "ui/UIManager.h"

class WebManager {
public:
    WebManager(DisplayDriver& display,
               SensorManager& sensors,
               HapticManager& haptic,
               PowerManager& power,
               SettingsManager& settings,
               ClockManager& clock,
               WallpaperManager& wallpaper,
               BatteryLogger& batLog,
               WiFiManager& wifi,
               BLEManager& ble,
               HAManager& ha,
               UIManager& ui);

    void begin();
    void update();
    void stop();
    bool isRunning() const { return running_; }
    bool consumePowerOffRequest();

private:
    void registerRoutes();
    void handleRoot();
    void handleStatus();
    void handleBattery();
    void handleBatteryClear();
    void handleDisplay();
    void handleHaptic();
    void handleBle();
    void handleWifi();
    void handleWifiScan();
    void handleHa();
    void handleHaCatalog();
    void handleSensors();
    void handleSystem();
    void handleOtaDone();
    void handleOtaUpload();
    void handleWallpaperDone();
    void handleWallpaperUpload();
    void handleWallpaperDelete();

    bool otaError_ = false;
    String otaErrMsg_;
    bool wallError_ = false;
    String wallErrMsg_;
    bool powerOffRequested_ = false;

    WebServer server_{80};
    bool running_ = false;

    DisplayDriver&   display_;
    SensorManager&   sensors_;
    HapticManager&   haptic_;
    PowerManager&    power_;
    SettingsManager&  settings_;
    ClockManager&     clock_;
    WallpaperManager& wallpaper_;
    BatteryLogger&    batLog_;
    WiFiManager&      wifi_;
    BLEManager&      ble_;
    HAManager&       ha_;
    UIManager&       ui_;
};
