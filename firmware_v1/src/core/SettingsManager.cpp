#include "SettingsManager.h"
#include <Preferences.h>
#include <string.h>

namespace {
    constexpr const char* NVS_NAMESPACE = "fw_v1_cfg";
}

bool SettingsManager::begin() {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        if (prefs.begin(NVS_NAMESPACE, false)) {
            prefs.end();
            initialized_ = true;
            return save();
        }
        return false;
    }

    settings_.brightness       = prefs.getUChar("bright", 80);
    settings_.screenTimeoutSec = prefs.getUShort("scr_to", 30);
    settings_.screenRotation   = prefs.getUChar("rot", 1);
    settings_.wallpaperId      = prefs.getUChar("wall", 0);
    settings_.hapticEnabled    = prefs.getBool("hap_en", true);
    settings_.hapticIntensity  = prefs.getUChar("hap_int", 80);
    settings_.hapticDurationMs = prefs.getUShort("hap_dur", 45);
    settings_.clock24h         = prefs.getBool("clk24", true);
    settings_.wifiEnabled       = prefs.getBool("wifi_en", false);
    settings_.bleEnabled        = prefs.getBool("ble_en", false);
    settings_.wifiNapTimeoutSec    = prefs.getUShort("w_nap", 120);
    if (prefs.isKey("ads_min")) {
        settings_.autoDeepSleepMinutes = prefs.getUShort("ads_min", 0);
    } else {
        uint8_t legacyHr = prefs.getUChar("ads_hr", 0);
        if (legacyHr == 3) legacyHr = 2;
        settings_.autoDeepSleepMinutes = static_cast<uint16_t>(legacyHr) * 60U;
    }
    settings_.batteryCapacityMah   = prefs.getUShort("bat_mah", 450);

    String ssid = prefs.getString("w_ssid", "");
    String pass = prefs.getString("w_pass", "");

    uint8_t cnt = prefs.getUChar("w_cnt", 0);
    if (cnt > MAX_SAVED_WIFIS) cnt = MAX_SAVED_WIFIS;
    settings_.savedWifiCount = 0;
    for (uint8_t i = 0; i < cnt; ++i) {
        char ks[8], kp[8];
        snprintf(ks, sizeof(ks), "ws%u", static_cast<unsigned>(i));
        snprintf(kp, sizeof(kp), "wp%u", static_cast<unsigned>(i));
        String s = prefs.getString(ks, "");
        String p = prefs.getString(kp, "");
        if (s.length() > 0 && settings_.savedWifiCount < MAX_SAVED_WIFIS) {
            SavedWifiCred& slot = settings_.savedWifis[settings_.savedWifiCount++];
            strncpy(slot.ssid, s.c_str(), sizeof(slot.ssid) - 1);
            slot.ssid[sizeof(slot.ssid) - 1] = '\0';
            strncpy(slot.pass, p.c_str(), sizeof(slot.pass) - 1);
            slot.pass[sizeof(slot.pass) - 1] = '\0';
        }
    }

    if (ssid.length() > 0) {
        setWifiCredentials(ssid.c_str(), pass.c_str());
    } else if (settings_.savedWifiCount > 0) {
        strncpy(settings_.wifiSsid, settings_.savedWifis[0].ssid, sizeof(settings_.wifiSsid) - 1);
        settings_.wifiSsid[sizeof(settings_.wifiSsid) - 1] = '\0';
        strncpy(settings_.wifiPass, settings_.savedWifis[0].pass, sizeof(settings_.wifiPass) - 1);
        settings_.wifiPass[sizeof(settings_.wifiPass) - 1] = '\0';
    }

    String haUrl = prefs.getString("ha_url", "");
    String haTok = prefs.getString("ha_tok", "");
    setHaUrl(haUrl.c_str());
    setHaToken(haTok.c_str());

    String gmUrl = prefs.getString("gm_url", "https://t09.hongngochuyenhoc.com");
    String gmTok = prefs.getString("gm_tok", "");
    setGameUrl(gmUrl.c_str());
    setGameToken(gmTok.c_str());

    settings_.savedYear        = prefs.getUShort("yr", 2026);
    settings_.savedMonth       = prefs.getUChar("mo", 12);
    settings_.savedDay         = prefs.getUChar("dy", 5);
    settings_.savedHour        = prefs.getUChar("hr", 15);
    settings_.savedMinute      = prefs.getUChar("mn", 30);

    prefs.end();

    if (settings_.brightness < 10) settings_.brightness = 10;
    if (settings_.brightness > 100) settings_.brightness = 100;
    if (settings_.screenRotation != 1 && settings_.screenRotation != 3) settings_.screenRotation = 1;
    if (settings_.wallpaperId >= WALLPAPER_COUNT) settings_.wallpaperId = 0;
    if (settings_.hapticIntensity < 20) settings_.hapticIntensity = 20;
    if (settings_.hapticIntensity > 100) settings_.hapticIntensity = 100;
    if (settings_.hapticDurationMs < 20) settings_.hapticDurationMs = 20;
    if (settings_.hapticDurationMs > 120) settings_.hapticDurationMs = 120;
    if (settings_.wifiNapTimeoutSec > 3600) settings_.wifiNapTimeoutSec = 120;
    if (settings_.autoDeepSleepMinutes != 0 &&
        settings_.autoDeepSleepMinutes != 30 &&
        settings_.autoDeepSleepMinutes != 60 &&
        settings_.autoDeepSleepMinutes != 120 &&
        settings_.autoDeepSleepMinutes != 360) {
        settings_.autoDeepSleepMinutes = 0;
    }
    if (settings_.batteryCapacityMah < 100 || settings_.batteryCapacityMah > 5000) {
        settings_.batteryCapacityMah = 450;
    }
    if (settings_.savedYear < 2024 || settings_.savedYear > 2099) settings_.savedYear = 2026;
    if (settings_.savedMonth < 1 || settings_.savedMonth > 12) settings_.savedMonth = 12;
    if (settings_.savedDay < 1 || settings_.savedDay > 31) settings_.savedDay = 5;
    if (settings_.savedHour > 23) settings_.savedHour = 15;
    if (settings_.savedMinute > 59) settings_.savedMinute = 30;

    initialized_ = true;
    return true;
}

bool SettingsManager::save() {
    if (!initialized_) return false;
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) return false;

    prefs.putUChar("bright",   settings_.brightness);
    prefs.putUShort("scr_to",  settings_.screenTimeoutSec);
    prefs.putUChar("rot",      settings_.screenRotation);
    prefs.putUChar("wall",     settings_.wallpaperId);
    prefs.putBool("hap_en",    settings_.hapticEnabled);
    prefs.putUChar("hap_int",  settings_.hapticIntensity);
    prefs.putUShort("hap_dur", settings_.hapticDurationMs);
    prefs.putBool("clk24",     settings_.clock24h);
    prefs.putBool("wifi_en",   settings_.wifiEnabled);
    prefs.putBool("ble_en",    settings_.bleEnabled);
    prefs.putUShort("w_nap",   settings_.wifiNapTimeoutSec);
    prefs.putUShort("ads_min", settings_.autoDeepSleepMinutes);
    prefs.putUShort("bat_mah", settings_.batteryCapacityMah);
    prefs.putString("w_ssid",  settings_.wifiSsid);
    prefs.putString("w_pass",  settings_.wifiPass);
    prefs.putUChar("w_cnt",    settings_.savedWifiCount);
    for (uint8_t i = 0; i < MAX_SAVED_WIFIS; ++i) {
        char ks[8], kp[8];
        snprintf(ks, sizeof(ks), "ws%u", static_cast<unsigned>(i));
        snprintf(kp, sizeof(kp), "wp%u", static_cast<unsigned>(i));
        if (i < settings_.savedWifiCount) {
            prefs.putString(ks, settings_.savedWifis[i].ssid);
            prefs.putString(kp, settings_.savedWifis[i].pass);
        } else {
            prefs.remove(ks);
            prefs.remove(kp);
        }
    }
    prefs.putString("ha_url",  settings_.haUrl);
    prefs.putString("ha_tok",  settings_.haToken);
    prefs.putString("gm_url",  settings_.gameUrl);
    prefs.putString("gm_tok",  settings_.gameToken);

    prefs.putUShort("yr",      settings_.savedYear);
    prefs.putUChar("mo",       settings_.savedMonth);
    prefs.putUChar("dy",       settings_.savedDay);
    prefs.putUChar("hr",       settings_.savedHour);
    prefs.putUChar("mn",       settings_.savedMinute);

    prefs.end();
    return true;
}

void SettingsManager::setWifiCredentials(const char* ssid, const char* pass) {
    if (!ssid) ssid = "";
    if (!pass) pass = "";
    strncpy(settings_.wifiSsid, ssid, sizeof(settings_.wifiSsid) - 1);
    settings_.wifiSsid[sizeof(settings_.wifiSsid) - 1] = '\0';
    strncpy(settings_.wifiPass, pass, sizeof(settings_.wifiPass) - 1);
    settings_.wifiPass[sizeof(settings_.wifiPass) - 1] = '\0';

    if (settings_.wifiSsid[0] == '\0') return;

    // Upsert into savedWifis[] and promote to slot 0 (most recently used)
    int found = -1;
    for (uint8_t i = 0; i < settings_.savedWifiCount; ++i) {
        if (strcmp(settings_.savedWifis[i].ssid, settings_.wifiSsid) == 0) {
            found = i;
            break;
        }
    }

    SavedWifiCred entry;
    strncpy(entry.ssid, settings_.wifiSsid, sizeof(entry.ssid) - 1);
    entry.ssid[sizeof(entry.ssid) - 1] = '\0';
    strncpy(entry.pass, settings_.wifiPass, sizeof(entry.pass) - 1);
    entry.pass[sizeof(entry.pass) - 1] = '\0';

    if (found >= 0) {
        for (int i = found; i > 0; --i) {
            settings_.savedWifis[i] = settings_.savedWifis[i - 1];
        }
        settings_.savedWifis[0] = entry;
    } else {
        uint8_t limit = (settings_.savedWifiCount < MAX_SAVED_WIFIS)
                            ? settings_.savedWifiCount
                            : (MAX_SAVED_WIFIS - 1);
        for (int i = static_cast<int>(limit); i > 0; --i) {
            settings_.savedWifis[i] = settings_.savedWifis[i - 1];
        }
        settings_.savedWifis[0] = entry;
        if (settings_.savedWifiCount < MAX_SAVED_WIFIS) {
            settings_.savedWifiCount++;
        }
    }
}

bool SettingsManager::selectSavedWifi(const char* ssid) {
    if (!ssid || ssid[0] == '\0') return false;
    for (uint8_t i = 0; i < settings_.savedWifiCount; ++i) {
        if (strcmp(settings_.savedWifis[i].ssid, ssid) == 0) {
            SavedWifiCred chosen = settings_.savedWifis[i];
            setWifiCredentials(chosen.ssid, chosen.pass);
            return true;
        }
    }
    return false;
}

bool SettingsManager::removeSavedWifi(const char* ssid) {
    if (!ssid || ssid[0] == '\0') return false;
    int found = -1;
    for (uint8_t i = 0; i < settings_.savedWifiCount; ++i) {
        if (strcmp(settings_.savedWifis[i].ssid, ssid) == 0) {
            found = i;
            break;
        }
    }
    if (found < 0) return false;

    for (uint8_t i = static_cast<uint8_t>(found); i + 1 < settings_.savedWifiCount; ++i) {
        settings_.savedWifis[i] = settings_.savedWifis[i + 1];
    }
    settings_.savedWifiCount--;
    memset(&settings_.savedWifis[settings_.savedWifiCount], 0, sizeof(SavedWifiCred));

    if (strcmp(settings_.wifiSsid, ssid) == 0) {
        if (settings_.savedWifiCount > 0) {
            strncpy(settings_.wifiSsid, settings_.savedWifis[0].ssid, sizeof(settings_.wifiSsid) - 1);
            settings_.wifiSsid[sizeof(settings_.wifiSsid) - 1] = '\0';
            strncpy(settings_.wifiPass, settings_.savedWifis[0].pass, sizeof(settings_.wifiPass) - 1);
            settings_.wifiPass[sizeof(settings_.wifiPass) - 1] = '\0';
        } else {
            settings_.wifiSsid[0] = '\0';
            settings_.wifiPass[0] = '\0';
        }
    }
    return true;
}

void SettingsManager::setHaUrl(const char* url) {
    if (!url) url = "";
    strncpy(settings_.haUrl, url, sizeof(settings_.haUrl) - 1);
    settings_.haUrl[sizeof(settings_.haUrl) - 1] = '\0';
    // Strip trailing slash for clean API endpoint joining
    size_t len = strlen(settings_.haUrl);
    while (len > 0 && settings_.haUrl[len - 1] == '/') {
        settings_.haUrl[--len] = '\0';
    }
}

void SettingsManager::setHaToken(const char* token) {
    if (!token) token = "";
    strncpy(settings_.haToken, token, sizeof(settings_.haToken) - 1);
    settings_.haToken[sizeof(settings_.haToken) - 1] = '\0';
}

void SettingsManager::setGameUrl(const char* url) {
    if (!url || url[0] == '\0') {
        url = "https://t09.hongngochuyenhoc.com";
    }
    strncpy(settings_.gameUrl, url, sizeof(settings_.gameUrl) - 1);
    settings_.gameUrl[sizeof(settings_.gameUrl) - 1] = '\0';
    size_t len = strlen(settings_.gameUrl);
    while (len > 0 && settings_.gameUrl[len - 1] == '/') {
        settings_.gameUrl[--len] = '\0';
    }
    if (settings_.gameUrl[0] == '\0') {
        strncpy(settings_.gameUrl, "https://t09.hongngochuyenhoc.com", sizeof(settings_.gameUrl) - 1);
        settings_.gameUrl[sizeof(settings_.gameUrl) - 1] = '\0';
    }
}

void SettingsManager::setGameToken(const char* token) {
    if (!token) token = "";
    strncpy(settings_.gameToken, token, sizeof(settings_.gameToken) - 1);
    settings_.gameToken[sizeof(settings_.gameToken) - 1] = '\0';
}

const char* SettingsManager::wallpaperName(uint8_t id) {
    switch (id) {
        case 0:  return "Đêm sao";
        case 1:  return "Lưới số";
        case 2:  return "Hoàng hôn";
        case 3:  return "Tối giản";
        case 4:  return "Tùy chỉnh";
        default: return "Đêm sao";
    }
}
