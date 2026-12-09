#pragma once

#include <Arduino.h>

struct SavedWifiCred {
    char ssid[33] = "";
    char pass[65] = "";
};

struct AppSettings {
    uint8_t  brightness       = 80;    // 10..100 %
    uint16_t screenTimeoutSec = 30;    // 0=OFF, 15, 30, 60, 120 seconds
    uint8_t  screenRotation   = 1;     // 1 = Normal (0 deg), 3 = Flipped (180 deg)
    uint8_t  wallpaperId      = 0;     // 0..3
    bool     hapticEnabled    = true;
    uint8_t  hapticIntensity  = 80;    // 20..100 %
    uint16_t hapticDurationMs = 45;    // 20..120 ms
    bool     clock24h         = true;
    bool     wifiEnabled      = false;
    bool     bleEnabled       = false;
    uint16_t wifiNapTimeoutSec  = 120; // 0=OFF, 60, 120, 300 seconds (Battery + Screen Off)
    uint16_t autoDeepSleepMinutes = 0; // 0=OFF, 30, 60, 120, 360 minutes (Battery + Screen Off idle)
    uint16_t batteryCapacityMah = 450; // 100..5000 mAh (user-configured battery capacity)

    // Wi-Fi credentials stored in NVS (active primary + up to 5 saved networks)
    char          wifiSsid[33]     = "";
    char          wifiPass[65]     = "";
    uint8_t       savedWifiCount   = 0;
    SavedWifiCred savedWifis[5]    = {};

    // Home Assistant config stored in NVS (never hardcoded, token never logged)
    char     haUrl[96]        = "";
    char     haToken[256]     = "";

    // Realchill (Tram 09) config stored in NVS (token never hardcoded/logged)
    char     gameUrl[96]      = "https://t09.hongngochuyenhoc.com";
    char     gameToken[128]   = "";

    // Saved manual/NTP clock baseline
    uint16_t savedYear        = 2026;
    uint8_t  savedMonth       = 12;
    uint8_t  savedDay         = 5;
    uint8_t  savedHour        = 15;
    uint8_t  savedMinute      = 30;
};

class SettingsManager {
public:
    static constexpr uint8_t WALLPAPER_COUNT = 5;
    static constexpr uint8_t MAX_SAVED_WIFIS = 5;

    bool begin();
    bool save();

    AppSettings& get() { return settings_; }
    const AppSettings& get() const { return settings_; }

    void setWifiCredentials(const char* ssid, const char* pass);
    bool selectSavedWifi(const char* ssid);
    bool removeSavedWifi(const char* ssid);
    bool hasAnyWifi() const { return settings_.wifiSsid[0] != '\0' || settings_.savedWifiCount > 0; }
    void setHaUrl(const char* url);
    void setHaToken(const char* token);
    void setGameUrl(const char* url);
    void setGameToken(const char* token);

    static const char* wallpaperName(uint8_t id);

private:
    AppSettings settings_;
    bool initialized_ = false;
};
