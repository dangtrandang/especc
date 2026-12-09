#include "WebManager.h"
#include <ArduinoJson.h>
#include <Update.h>
#include "WebIndexHtmlGz.h"

WebManager::WebManager(DisplayDriver& display,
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
                       UIManager& ui)
    : display_(display),
      sensors_(sensors),
      haptic_(haptic),
      power_(power),
      settings_(settings),
      clock_(clock),
      wallpaper_(wallpaper),
      batLog_(batLog),
      wifi_(wifi),
      ble_(ble),
      ha_(ha),
      ui_(ui) {}

void WebManager::begin() {
    registerRoutes();
}

void WebManager::registerRoutes() {
    server_.on("/", HTTP_GET, [this]() { handleRoot(); });
    server_.on("/api/status", HTTP_GET, [this]() { handleStatus(); });
    server_.on("/api/battery", HTTP_GET, [this]() { handleBattery(); });
    server_.on("/api/battery/clear", HTTP_POST, [this]() { handleBatteryClear(); });
    server_.on("/api/wifi/scan", HTTP_GET, [this]() { handleWifiScan(); });
    server_.on("/api/ha/catalog", HTTP_GET, [this]() { handleHaCatalog(); });
    server_.on("/api/display", HTTP_POST, [this]() { handleDisplay(); });
    server_.on("/api/haptic", HTTP_POST, [this]() { handleHaptic(); });
    server_.on("/api/ble", HTTP_POST, [this]() { handleBle(); });
    server_.on("/api/wifi", HTTP_POST, [this]() { handleWifi(); });
    server_.on("/api/ha", HTTP_POST, [this]() { handleHa(); });
    server_.on("/api/sensors", HTTP_POST, [this]() { handleSensors(); });
    server_.on("/api/system", HTTP_POST, [this]() { handleSystem(); });
    server_.on("/api/ota", HTTP_POST,
               [this]() { handleOtaDone(); },
               [this]() { handleOtaUpload(); });
    server_.on("/api/wallpaper", HTTP_POST,
               [this]() { handleWallpaperDone(); },
               [this]() { handleWallpaperUpload(); });
    server_.on("/api/wallpaper/delete", HTTP_POST, [this]() { handleWallpaperDelete(); });
}

void WebManager::update() {
    bool shouldRun = (wifi_.isConnected() && power_.allowRemoteServices()) || wifi_.isApSetupActive();
    if (shouldRun) {
        if (!running_) {
            server_.begin();
            running_ = true;
            Serial.printf("[WEB] Dashboard + OTA running at http://%s/ (%s)\n",
                          wifi_.ipString().c_str(),
                          wifi_.isApSetupActive() ? "AP_SETUP" : power_.modeLabel());
        }
        server_.handleClient();
    } else if (running_) {
        stop();
        Serial.printf("[WEB] Stopped (%s)\n",
                      wifi_.isConnected() ? "Battery Mode" : "Wi-Fi disconnected");
    }
}

void WebManager::stop() {
    if (running_) {
        server_.stop();
        running_ = false;
    }
}

bool WebManager::consumePowerOffRequest() {
    if (!powerOffRequested_) return false;
    powerOffRequested_ = false;
    return true;
}

void WebManager::handleRoot() {
    server_.sendHeader("Content-Encoding", "gzip");
    server_.sendHeader("Cache-Control", "no-cache");
    server_.send_P(200, "text/html; charset=utf-8",
                   reinterpret_cast<const char*>(INDEX_HTML_GZ),
                   INDEX_HTML_GZ_LEN);
}

void WebManager::handleStatus() {
    JsonDocument doc;
    const AppSettings& cfg = settings_.get();
    DateTime dt = clock_.now();
    PowerStatus ps = power_.readStatus();
    const SensorData& sd = sensors_.data();

    char pwrShort[24];
    if (!ps.hasBatteryMonitor || ps.batteryPercent < 0) {
        snprintf(pwrShort, sizeof(pwrShort), "%s / --%%", ps.sourceLabel);
    } else {
        snprintf(pwrShort, sizeof(pwrShort), "%s %d%%", ps.sourceLabel, ps.batteryPercent);
    }

    char clkBuf[28];
    snprintf(clkBuf, sizeof(clkBuf), "%02u:%02u:%02u %02u/%02u/%04u",
             dt.hour, dt.minute, dt.second, dt.day, dt.month, dt.year);

    doc["sys"]["freeHeap"]    = ESP.getFreeHeap();
    doc["sys"]["minFreeHeap"] = ESP.getMinFreeHeap();
    doc["sys"]["heapSize"]    = ESP.getHeapSize();
    doc["sys"]["uptime"]      = millis() / 1000;
    doc["sys"]["cpuMhz"]      = power_.currentCpuMhz();
    doc["sys"]["cpuLoad0"]    = power_.cpuLoadCore0();
    doc["sys"]["cpuLoad1"]    = power_.cpuLoadCore1();
    doc["sys"]["cpuLoadAvg"]  = power_.cpuLoadAvg();

    doc["clock"]["text"]    = clkBuf;
    doc["clock"]["ntp"]     = wifi_.isNtpSynced();
    doc["clock"]["mode24h"] = cfg.clock24h;

    doc["power"]["hasMonitor"]   = ps.hasBatteryMonitor;
    doc["power"]["usbConnected"] = ps.usbConnected;
    doc["power"]["charging"]     = ps.charging;
    doc["power"]["chargeState"]  = ps.chargeState;
    doc["power"]["voltage"]      = isnan(ps.batteryVoltage) ? 0.0f : ps.batteryVoltage;
    doc["power"]["percent"]      = ps.batteryPercent;
    doc["power"]["label"]        = pwrShort;
    doc["power"]["mode"]             = power_.modeLabel();
    doc["power"]["state"]            = power_.stateLabel();
    doc["power"]["cpuMhz"]           = power_.currentCpuMhz();
    doc["power"]["cpuProfile"]       = power_.cpuProfileLabel();
    doc["power"]["lightSleep"]       = power_.isLightSleepConfigured();
    doc["power"]["deepSleep"]        = false;
    doc["power"]["wifiSleep"]          = wifi_.powerSaveLabel();
    doc["power"]["wifiNapSec"]            = cfg.wifiNapTimeoutSec;
    doc["power"]["autoDeepSleepMinutes"]  = cfg.autoDeepSleepMinutes;
    doc["power"]["autoDeepSleepHours"]    = cfg.autoDeepSleepMinutes / 60U;
    doc["power"]["batteryCapacityMah"]    = cfg.batteryCapacityMah;
    doc["power"]["hasCurrentSensor"] = false;
    doc["power"]["webTempSec"]       = power_.remoteTempRemainingSec();

    String curSsid = wifi_.connectedSsid();
    doc["wifi"]["connected"] = wifi_.isConnected();
    doc["wifi"]["napping"]   = wifi_.isNapping();
    doc["wifi"]["apSetup"]   = wifi_.isApSetupActive();
    doc["wifi"]["apSsid"]    = WiFiManager::SETUP_AP_SSID;
    doc["wifi"]["apRemSec"]  = wifi_.apSetupRemainingSec();
    doc["wifi"]["state"]     = wifi_.stateShort();
    doc["wifi"]["ssid"]      = curSsid.length() ? curSsid : String(cfg.wifiSsid);
    doc["wifi"]["savedSsid"] = cfg.wifiSsid;
    doc["wifi"]["ip"]        = wifi_.ipString();
    doc["wifi"]["rssi"]      = wifi_.rssi();
    doc["wifi"]["channel"]   = wifi_.channel();
    JsonArray savedWifisArr  = doc["wifi"]["saved"].to<JsonArray>();
    for (uint8_t i = 0; i < cfg.savedWifiCount; ++i) {
        if (cfg.savedWifis[i].ssid[0] != '\0') {
            savedWifisArr.add(cfg.savedWifis[i].ssid);
        }
    }

    doc["display"]["brightness"] = cfg.brightness;
    doc["display"]["rotation"]   = cfg.screenRotation;
    doc["display"]["timeout"]    = cfg.screenTimeoutSec;
    doc["display"]["wallpaper"]  = cfg.wallpaperId;
    doc["display"]["sleeping"]   = display_.isAsleep();
    doc["display"]["customType"] = wallpaper_.typeShort();
    doc["display"]["customSize"] = wallpaper_.fileSize();
    doc["display"]["fsUsed"]     = wallpaper_.fsUsed();
    doc["display"]["fsTotal"]    = wallpaper_.fsTotal();

    doc["haptic"]["enabled"]   = cfg.hapticEnabled;
    doc["haptic"]["intensity"] = cfg.hapticIntensity;
    doc["haptic"]["duration"]  = cfg.hapticDurationMs;

    doc["sensors"]["bmpReady"]  = sd.bmpReady;
    doc["sensors"]["bmpActive"] = sensors_.isBmpActive();
    doc["sensors"]["temp"]      = isnan(sd.temperatureC) ? 0.0f : sd.temperatureC;
    doc["sensors"]["press"]     = isnan(sd.pressureHpa)  ? 0.0f : sd.pressureHpa;
    doc["sensors"]["qmiReady"]  = sd.qmiReady;
    doc["sensors"]["qmiActive"] = sensors_.isQmiActive();
    doc["sensors"]["ax"]       = isnan(sd.ax) ? 0.0f : sd.ax;
    doc["sensors"]["ay"]       = isnan(sd.ay) ? 0.0f : sd.ay;
    doc["sensors"]["az"]       = isnan(sd.az) ? 0.0f : sd.az;
    doc["sensors"]["gx"]       = isnan(sd.gx) ? 0.0f : sd.gx;
    doc["sensors"]["gy"]       = isnan(sd.gy) ? 0.0f : sd.gy;
    doc["sensors"]["gz"]       = isnan(sd.gz) ? 0.0f : sd.gz;

    doc["ble"]["state"]  = ble_.stateShort();
    doc["ble"]["ack"]    = ble_.ackShort();
    doc["ble"]["acks"]   = ble_.ackCount();
    doc["ble"]["lastTx"] = ble_.lastTx();
    doc["ble"]["lastRx"] = ble_.lastRx();

    char haDet[96];
    ha_.getLastDetail(haDet, sizeof(haDet));
    doc["ha"]["state"]        = ha_.stateShort();
    doc["ha"]["ws"]           = ha_.isWsConnected();
    doc["ha"]["url"]          = cfg.haUrl;
    doc["ha"]["tokenSet"]     = (cfg.haToken[0] != '\0');
    doc["ha"]["detail"]       = haDet;
    doc["ha"]["catalogCount"] = ha_.catalogCount();
    doc["ha"]["activeCount"]  = ha_.entityCount();

    JsonArray arr = doc["ha"]["entities"].to<JsonArray>();
    int cnt = ha_.entityCount();
    for (int i = 0; i < cnt; ++i) {
        HaEntity e;
        if (ha_.getEntity(i, e)) {
            JsonObject obj = arr.add<JsonObject>();
            obj["id"]    = e.entityId;
            obj["name"]  = e.friendlyName;
            obj["state"] = e.state;
        }
    }

    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json", out);
}

void WebManager::handleBattery() {
    JsonDocument doc;
    PowerStatus ps = power_.readStatus();
    ActiveBatterySession act = batLog_.activeSession();

    doc["now"]["percent"]     = ps.batteryPercent;
    doc["now"]["voltage"]     = isnan(ps.batteryVoltage) ? 0.0f : ps.batteryVoltage;
    doc["now"]["chargeState"] = ps.chargeState;
    doc["now"]["mode"]        = power_.modeLabel();
    doc["now"]["cpuMhz"]      = power_.currentCpuMhz();
    doc["now"]["capacityMah"] = batLog_.capacityMah();

    char tBuf[16];
    snprintf(tBuf, sizeof(tBuf), "%02u:%02u", act.startHour, act.startMin);
    doc["active"]["active"]       = act.active;
    doc["active"]["startTime"]    = tBuf;
    doc["active"]["durationSec"]  = act.durationSec;
    doc["active"]["startPct"]     = act.startPct;
    doc["active"]["curPct"]       = act.curPct;
    doc["active"]["startMv"]      = act.startMv;
    doc["active"]["curMv"]        = act.curMv;
    doc["active"]["avgMaEst"]     = act.avgMaEst;
    doc["active"]["remainSecEst"] = act.remainSecEst;

    JsonArray smpArr = doc["samples"].to<JsonArray>();
    int smpCnt = batLog_.sampleCount();
    for (int i = 0; i < smpCnt; ++i) {
        BatterySample sm;
        if (batLog_.getSample(i, sm)) {
            JsonObject o = smpArr.add<JsonObject>();
            snprintf(tBuf, sizeof(tBuf), "%02u:%02u", sm.hour, sm.minute);
            o["t"]   = tBuf;
            o["pct"] = sm.percent;
            o["mv"]  = sm.mv;
            o["bat"] = (sm.onBattery != 0);
        }
    }

    JsonArray dayArr = doc["days"].to<JsonArray>();
    int dayCnt = batLog_.dayCount();
    for (int i = 0; i < dayCnt; ++i) {
        DailyBatteryStat ds;
        if (batLog_.getDay(i, ds)) {
            JsonObject o = dayArr.add<JsonObject>();
            snprintf(tBuf, sizeof(tBuf), "%02u/%02u/%04u", ds.day, ds.month, ds.year);
            o["date"]     = tBuf;
            o["totalSec"] = ds.totalBatterySec;
            o["dropPct"]  = ds.totalDropPct;
            o["sessions"] = ds.sessionCount;
        }
    }

    JsonArray sesArr = doc["sessions"].to<JsonArray>();
    int sesCnt = batLog_.sessionCount();
    for (int i = 0; i < sesCnt; ++i) {
        BatterySession bs;
        if (batLog_.getSession(i, bs)) {
            JsonObject o = sesArr.add<JsonObject>();
            snprintf(tBuf, sizeof(tBuf), "%02u/%02u", bs.day, bs.month);
            o["date"]        = tBuf;
            char st[8], en[8];
            snprintf(st, sizeof(st), "%02u:%02u", bs.startHour, bs.startMin);
            snprintf(en, sizeof(en), "%02u:%02u", bs.endHour, bs.endMin);
            o["start"]       = st;
            o["end"]         = en;
            o["durationSec"] = bs.durationSec;
            o["startPct"]    = bs.startPct;
            o["endPct"]      = bs.endPct;
            o["startMv"]     = bs.startMv;
            o["endMv"]       = bs.endMv;
            o["avgMaEst"]    = bs.avgMaEst;
        }
    }

    JsonArray slpArr = doc["sleepLogs"].to<JsonArray>();
    int slpCnt = batLog_.sleepRecordCount();
    for (int i = 0; i < slpCnt; ++i) {
        SleepDrainRecord sr;
        if (batLog_.getSleepRecord(i, sr)) {
            JsonObject o = slpArr.add<JsonObject>();
            snprintf(tBuf, sizeof(tBuf), "%02u/%02u", sr.day, sr.month);
            o["date"]        = tBuf;
            char st[8], en[8];
            snprintf(st, sizeof(st), "%02u:%02u", sr.startHour, sr.startMin);
            snprintf(en, sizeof(en), "%02u:%02u", sr.endHour, sr.endMin);
            o["start"]       = st;
            o["end"]         = en;
            o["durationSec"] = sr.durationSec;
            o["startPct"]    = sr.startPct;
            o["endPct"]      = sr.endPct;
            o["startMv"]     = sr.startMv;
            o["endMv"]       = sr.endMv;
            o["mvPerHour"]   = sr.mvPerHour;
        }
    }

    JsonArray deepArr = doc["deepLogs"].to<JsonArray>();
    int deepCnt = batLog_.deepRecordCount();
    for (int i = 0; i < deepCnt; ++i) {
        DeepSleepRecord dr;
        if (batLog_.getDeepRecord(i, dr)) {
            JsonObject o = deepArr.add<JsonObject>();
            snprintf(tBuf, sizeof(tBuf), "%02u/%02u", dr.day, dr.month);
            o["date"]        = tBuf;
            char wk[8];
            snprintf(wk, sizeof(wk), "%02u:%02u", dr.wakeHour, dr.wakeMin);
            o["wake"]        = wk;
            o["durationSec"] = dr.durationSec;
            o["startPct"]    = dr.startPct;
            o["endPct"]      = dr.endPct;
            o["startMv"]     = dr.startMv;
            o["endMv"]       = dr.endMv;
            o["deltaMv"]     = dr.deltaMv;
            o["wokeOnUsb"]   = (dr.wokeOnUsb != 0);
            o["reason"]      = DeepSleepManager::reasonLabel(static_cast<PowerOffReason>(dr.reason));
        }
    }

    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json", out);
}

void WebManager::handleBatteryClear() {
    batLog_.clearHistory();
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleWifiScan() {
    WiFiScanItem items[WiFiManager::MAX_SCAN_RESULTS];
    int count = wifi_.scanNetworks(items, WiFiManager::MAX_SCAN_RESULTS);

    JsonDocument doc;
    doc["connected"] = wifi_.isConnected();
    doc["ssid"]      = wifi_.connectedSsid();
    doc["ip"]        = wifi_.ipString();
    doc["rssi"]      = wifi_.rssi();
    doc["channel"]   = wifi_.channel();

    JsonArray nets = doc["networks"].to<JsonArray>();
    for (int i = 0; i < count; ++i) {
        JsonObject o = nets.add<JsonObject>();
        o["ssid"]      = items[i].ssid;
        o["rssi"]      = items[i].rssi;
        o["ch"]        = items[i].channel;
        o["sec"]       = items[i].secured;
        o["connected"] = items[i].connected;
    }

    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json", out);
}

void WebManager::handleHaCatalog() {
    JsonDocument doc;
    JsonArray items = doc["items"].to<JsonArray>();
    int total = ha_.catalogCount();
    for (int i = 0; i < total; ++i) {
        HaEntity e;
        if (ha_.getCatalogEntity(i, e)) {
            JsonObject o = items.add<JsonObject>();
            o["id"]       = e.entityId;
            o["name"]     = e.friendlyName;
            o["state"]    = e.state;
            o["domain"]   = HAManager::domainName(e.domain);
            o["selected"] = ha_.isEntitySelected(e.entityId);
        }
    }
    String out;
    serializeJson(doc, out);
    server_.send(200, "application/json", out);
}

void WebManager::handleDisplay() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    AppSettings& cfg = settings_.get();
    bool saveNeeded = false;

    if (doc["brightness"].is<int>()) {
        int v = doc["brightness"].as<int>();
        if (v < 10) v = 10;
        if (v > 100) v = 100;
        cfg.brightness = static_cast<uint8_t>(v);
        display_.setBrightness(cfg.brightness);
        saveNeeded = true;
    }
    if (doc["rotation"].is<int>()) {
        int r = doc["rotation"].as<int>();
        cfg.screenRotation = (r == 3) ? 3 : 1;
        display_.setRotation(cfg.screenRotation);
        ui_.notifyActivity();
        saveNeeded = true;
    }
    if (doc["timeout"].is<int>()) {
        int v = doc["timeout"].as<int>();
        if (v < 0) v = 0;
        if (v > 600) v = 600;
        cfg.screenTimeoutSec = static_cast<uint16_t>(v);
        ui_.notifyActivity();
        saveNeeded = true;
    }
    if (doc["wallpaper"].is<int>()) {
        int v = doc["wallpaper"].as<int>();
        if (v >= 0 && v < SettingsManager::WALLPAPER_COUNT) {
            cfg.wallpaperId = static_cast<uint8_t>(v);
            saveNeeded = true;
        }
    }
    if (doc["clock24h"].is<bool>()) {
        cfg.clock24h = doc["clock24h"].as<bool>();
        saveNeeded = true;
    }
    if (doc["wake"] | false) {
        ui_.notifyActivity();
    }
    if (doc["sleep"] | false) {
        display_.sleep();
    }
    if (saveNeeded) {
        settings_.save();
    }
    ui_.forceRedraw();
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleHaptic() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    AppSettings& cfg = settings_.get();
    bool saveNeeded = false;

    if (doc["enabled"].is<bool>()) {
        cfg.hapticEnabled = doc["enabled"].as<bool>();
        saveNeeded = true;
    }
    if (doc["intensity"].is<int>()) {
        int v = doc["intensity"].as<int>();
        if (v < 20) v = 20;
        if (v > 100) v = 100;
        cfg.hapticIntensity = static_cast<uint8_t>(v);
        saveNeeded = true;
    }
    if (doc["duration"].is<int>()) {
        int v = doc["duration"].as<int>();
        if (v < 20) v = 20;
        if (v > 120) v = 120;
        cfg.hapticDurationMs = static_cast<uint16_t>(v);
        saveNeeded = true;
    }
    if (saveNeeded) {
        haptic_.configure(cfg.hapticEnabled, cfg.hapticIntensity, cfg.hapticDurationMs);
        settings_.save();
    }
    if (doc["test"] | false) {
        haptic_.confirm();
    }
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleBle() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    if (doc["enabled"].is<bool>()) {
        bool en = doc["enabled"].as<bool>();
        settings_.get().bleEnabled = en;
        settings_.save();
        ble_.setEnabled(en);
        ui_.forceRedraw();
    }
    if (doc["send"].is<const char*>()) {
        ble_.sendCommand(doc["send"].as<const char*>());
        ui_.forceRedraw();
    }
    if (doc["advertise"] | false) {
        settings_.get().bleEnabled = true;
        settings_.save();
        ble_.requestAdvertising(BLEManager::USE_MANUAL, BLEManager::DEFAULT_ADV_WINDOW_MS);
        ui_.forceRedraw();
    }
    if (doc["media"].is<const char*>()) {
        const char* mk = doc["media"].as<const char*>();
        if (strcmp(mk, "prev") == 0)          ble_.sendMediaKey(MediaKey::PREV);
        else if (strcmp(mk, "play") == 0)     ble_.sendMediaKey(MediaKey::PLAY_PAUSE);
        else if (strcmp(mk, "next") == 0)     ble_.sendMediaKey(MediaKey::NEXT);
        else if (strcmp(mk, "vol_down") == 0) ble_.sendMediaKey(MediaKey::VOL_DOWN);
        else if (strcmp(mk, "vol_up") == 0)   ble_.sendMediaKey(MediaKey::VOL_UP);
        ui_.forceRedraw();
    }
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleWifi() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    if (doc["ntp"] | false) {
        if (wifi_.isConnected()) clock_.startNtpSync(7 * 3600);
    }
    if (doc["deleteSsid"].is<const char*>()) {
        const char* del = doc["deleteSsid"].as<const char*>();
        bool removed = settings_.removeSavedWifi(del);
        if (removed) settings_.save();
        server_.send(200, "application/json", removed ? "{\"ok\":true}" : "{\"ok\":false}");
        return;
    }
    if (doc["connectSsid"].is<const char*>()) {
        const char* target = doc["connectSsid"].as<const char*>();
        if (settings_.selectSavedWifi(target)) {
            settings_.get().wifiEnabled = true;
            settings_.save();
            server_.send(200, "application/json", "{\"ok\":true}");
            delay(250);
            wifi_.applyEnabled(true);
            return;
        }
        server_.send(404, "application/json", "{\"ok\":false}");
        return;
    }
    if (doc["ssid"].is<const char*>()) {
        const char* ssid = doc["ssid"].as<const char*>();
        const char* pass = doc["pass"] | "";
        if (ssid && ssid[0] != '\0') {
            settings_.setWifiCredentials(ssid, pass);
            settings_.get().wifiEnabled = true;
            settings_.save();
            server_.send(200, "application/json", "{\"ok\":true}");
            delay(250);
            wifi_.applyEnabled(true);
            return;
        }
    }
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleHa() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    bool cfgChanged = false;
    if (doc["url"].is<const char*>()) {
        settings_.setHaUrl(doc["url"].as<const char*>());
        cfgChanged = true;
    }
    if (doc["token"].is<const char*>()) {
        const char* tok = doc["token"].as<const char*>();
        if (tok && tok[0] != '\0') {
            settings_.setHaToken(tok);
            cfgChanged = true;
        }
    }
    if (cfgChanged) {
        settings_.save();
        ha_.onConfigUpdated();
    }
    if (doc["test"] | false) {
        ha_.requestTest();
    }
    if (doc["reload"] | false) {
        ha_.requestReload();
    }
    if (doc["toggle"].is<int>()) {
        ha_.requestToggle(doc["toggle"].as<int>());
    }
    if (doc["select"].is<JsonArray>()) {
        JsonArray arr = doc["select"].as<JsonArray>();
        const char* ptrs[HAManager::MAX_ENTITIES];
        int cnt = 0;
        for (JsonVariant v : arr) {
            if (cnt >= HAManager::MAX_ENTITIES) break;
            if (v.is<const char*>()) {
                ptrs[cnt++] = v.as<const char*>();
            }
        }
        ha_.setSelectedEntities(ptrs, cnt);
    }
    if (doc["pick"].is<JsonObject>()) {
        const char* id = doc["pick"]["id"] | "";
        bool en = doc["pick"]["enabled"] | false;
        if (id[0] != '\0') {
            ha_.toggleEntitySelected(id, en);
        }
    }
    ui_.forceRedraw();
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleSensors() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    uint32_t ms = doc["ms"] | 10000;
    if (ms < 1000) ms = 1000;
    if (ms > 60000) ms = 60000;

    uint8_t mask = SensorManager::SENSOR_NONE;
    if (doc["all"] | false) mask |= SensorManager::SENSOR_ALL;
    if (doc["bmp"] | false) mask |= SensorManager::SENSOR_BMP280;
    if (doc["qmi"] | false) mask |= SensorManager::SENSOR_QMI8658;

    if (mask != SensorManager::SENSOR_NONE) {
        sensors_.requestTemporary(mask, ms);
    }
    server_.send(200, "application/json", "{\"ok\":true}");
}

void WebManager::handleSystem() {
    JsonDocument doc;
    if (deserializeJson(doc, server_.arg("plain")) != DeserializationError::Ok) {
        server_.send(400, "application/json", "{\"ok\":false}");
        return;
    }
    bool handled = false;
    bool saveNeeded = false;
    AppSettings& cfg = settings_.get();

    if (doc["autoDeepSleepMinutes"].is<int>()) {
        int m = doc["autoDeepSleepMinutes"].as<int>();
        if (m == 0 || m == 30 || m == 60 || m == 120 || m == 360) {
            cfg.autoDeepSleepMinutes = static_cast<uint16_t>(m);
            saveNeeded = true;
            handled = true;
        }
    } else if (doc["autoDeepSleepHours"].is<int>()) {
        int h = doc["autoDeepSleepHours"].as<int>();
        if (h == 0 || h == 1 || h == 2 || h == 6) {
            cfg.autoDeepSleepMinutes = static_cast<uint16_t>(h * 60);
            saveNeeded = true;
            handled = true;
        }
    }
    if (doc["wifiNapSec"].is<int>()) {
        int s = doc["wifiNapSec"].as<int>();
        if (s == 0 || s == 60 || s == 120 || s == 300) {
            cfg.wifiNapTimeoutSec = static_cast<uint16_t>(s);
            saveNeeded = true;
            handled = true;
        }
    }
    if (doc["batteryCapacityMah"].is<int>()) {
        int mah = doc["batteryCapacityMah"].as<int>();
        if (mah >= 100 && mah <= 5000) {
            cfg.batteryCapacityMah = static_cast<uint16_t>(mah);
            batLog_.setCapacityMah(cfg.batteryCapacityMah);
            saveNeeded = true;
            handled = true;
        }
    }
    if (doc["datetime"].is<JsonObject>()) {
        JsonObject dt = doc["datetime"].as<JsonObject>();
        int yr  = dt["year"]   | 0;
        int mo  = dt["month"]  | 0;
        int dy  = dt["day"]    | 0;
        int hr  = dt["hour"]   | -1;
        int mi  = dt["minute"] | -1;
        int sc  = dt["second"] | 0;
        if (yr >= 2020 && yr <= 2099 && mo >= 1 && mo <= 12 && dy >= 1 && dy <= 31 &&
            hr >= 0 && hr <= 23 && mi >= 0 && mi <= 59 && sc >= 0 && sc <= 59) {
            clock_.setDateTime(static_cast<uint16_t>(yr), static_cast<uint8_t>(mo),
                               static_cast<uint8_t>(dy), static_cast<uint8_t>(hr),
                               static_cast<uint8_t>(mi), static_cast<uint8_t>(sc));
            cfg.savedYear   = static_cast<uint16_t>(yr);
            cfg.savedMonth  = static_cast<uint8_t>(mo);
            cfg.savedDay    = static_cast<uint8_t>(dy);
            cfg.savedHour   = static_cast<uint8_t>(hr);
            cfg.savedMinute = static_cast<uint8_t>(mi);
            saveNeeded = true;
            handled = true;
        }
    }
    if (saveNeeded) {
        settings_.save();
        ui_.forceRedraw();
    }
    if (doc["deepSleep"] | false) {
        powerOffRequested_ = true;
        server_.send(200, "application/json", "{\"ok\":true,\"deepSleep\":true}");
        delay(120);
        return;
    }
    if (doc["reboot"] | false) {
        server_.send(200, "application/json", "{\"ok\":true,\"reboot\":true}");
        delay(200);
        ESP.restart();
        return;
    }
    if (handled) {
        server_.send(200, "application/json", "{\"ok\":true}");
        return;
    }
    server_.send(400, "application/json", "{\"ok\":false}");
}

void WebManager::handleOtaUpload() {
    HTTPUpload& upload = server_.upload();
    if (upload.status == UPLOAD_FILE_START) {
        otaError_ = false;
        otaErrMsg_ = "";
        ui_.notifyActivity();
        Serial.printf("[OTA] Start upload: %s\n", upload.filename.c_str());
        if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
            otaError_ = true;
            otaErrMsg_ = Update.errorString();
            Serial.printf("[OTA] Update.begin failed: %s\n", otaErrMsg_.c_str());
        }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (!otaError_) {
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                otaError_ = true;
                otaErrMsg_ = Update.errorString();
                Serial.printf("[OTA] Update.write failed: %s\n", otaErrMsg_.c_str());
            }
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        if (!otaError_) {
            if (Update.end(true)) {
                Serial.printf("[OTA] Success! Total=%u bytes. Rebooting...\n", upload.totalSize);
            } else {
                otaError_ = true;
                otaErrMsg_ = Update.errorString();
                Serial.printf("[OTA] Update.end failed: %s\n", otaErrMsg_.c_str());
            }
        }
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        Update.abort();
        otaError_ = true;
        otaErrMsg_ = "Aborted";
        Serial.println("[OTA] Upload aborted.");
    }
}

void WebManager::handleOtaDone() {
    if (otaError_ || Update.hasError()) {
        server_.send(500, "text/plain", otaErrMsg_.length() ? otaErrMsg_ : String(Update.errorString()));
        return;
    }
    server_.send(200, "application/json", "{\"ok\":true,\"reboot\":true}");
    delay(400);
    ESP.restart();
}

void WebManager::handleWallpaperUpload() {
    HTTPUpload& upload = server_.upload();
    if (upload.status == UPLOAD_FILE_START) {
        wallError_ = false;
        wallErrMsg_ = "";
        ui_.notifyActivity();
        String fname = upload.filename;
        fname.toLowerCase();
        bool isGif = fname.endsWith(".gif");
        Serial.printf("[WALL] Start upload: %s (isGif=%d)\n", upload.filename.c_str(), isGif);
        if (!wallpaper_.beginUpload(isGif)) {
            wallError_ = true;
            wallErrMsg_ = "Cannot open LittleFS for wallpaper";
        }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (!wallError_) {
            if (!wallpaper_.writeUpload(upload.buf, upload.currentSize)) {
                wallError_ = true;
                wallErrMsg_ = "File too large (max 115KB GIF / 64.8KB RGB565)";
            }
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        if (!wallpaper_.endUpload(!wallError_)) {
            wallError_ = true;
            if (!wallErrMsg_.length()) wallErrMsg_ = "Failed to load wallpaper/GIF";
        }
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        wallpaper_.endUpload(false);
        wallError_ = true;
        wallErrMsg_ = "Upload aborted";
    }
}

void WebManager::handleWallpaperDone() {
    if (wallError_ || !wallpaper_.hasCustom()) {
        server_.send(400, "text/plain", wallErrMsg_.length() ? wallErrMsg_ : String("Wallpaper upload failed"));
        return;
    }
    settings_.get().wallpaperId = 4; // Switch automatically to Custom wallpaper
    settings_.save();
    ui_.notifyActivity();
    ui_.forceRedraw();
    String resp = String("{\"ok\":true,\"type\":\"") + wallpaper_.typeShort() +
                  "\",\"size\":" + String(wallpaper_.fileSize()) + "}";
    server_.send(200, "application/json", resp);
}

void WebManager::handleWallpaperDelete() {
    wallpaper_.clearCustom();
    if (settings_.get().wallpaperId == 4) {
        settings_.get().wallpaperId = 0;
        settings_.save();
    }
    ui_.forceRedraw();
    server_.send(200, "application/json", "{\"ok\":true}");
}
