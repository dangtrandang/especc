#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>
#include "board_pins.h"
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
#include "core/DeepSleepManager.h"
#include "net/WiFiManager.h"
#include "net/BLEManager.h"
#include "net/HAManager.h"
#include "net/WebManager.h"
#include "game/GameApp.h"
#include "ui/UIManager.h"

DisplayDriver   display;
InputManager    input;
SensorManager   sensors;
HapticManager   haptic;
PowerManager    power;
SettingsManager settings;
ClockManager     clockMgr;
CalendarManager  calendarMgr;
WallpaperManager wallMgr;
BatteryLogger    batLog(power, clockMgr);
WiFiManager      wifiMgr(settings, clockMgr);
BLEManager       bleMgr;
HAManager        haMgr(settings, wifiMgr);
GameApp          gameApp(settings, wifiMgr, haptic);

UIManager ui(display, sensors, haptic, power, settings, clockMgr, calendarMgr, wallMgr, batLog, wifiMgr, bleMgr, haMgr, gameApp);
WebManager webMgr(display, sensors, haptic, power, settings, clockMgr, wallMgr, batLog, wifiMgr, bleMgr, haMgr, ui);

static String cliLine;
static bool otaStarted = false;

static void executePowerOffDeepSleep(PowerOffReason reason) {
    // 0. Lock out Automatic Light Sleep & disarm Light Sleep GPIO wake BEFORE any shutdown delay()
    //    so FreeRTOS Tickless Idle cannot re-enable ESP_SLEEP_WAKEUP_TIMER during shutdown.
    power.setLightSleepAllowed(false);
    input.disarmLightSleepWakeup();

    Serial.printf("[POWEROFF] Starting Deep Sleep shutdown (reason=%s)...\n",
                  DeepSleepManager::reasonLabel(reason));
    Serial.flush();

    bool onBattery = power.isBatteryMode();
    PowerStatus psOff = power.readStatus();
    int8_t   sleepPct   = psOff.hasBatteryMonitor ? psOff.batteryPercent : -1;
    uint16_t sleepMv    = (psOff.hasBatteryMonitor && !isnan(psOff.batteryVoltage) && psOff.batteryVoltage > 0.0f)
                              ? static_cast<uint16_t>(psOff.batteryVoltage * 1000.0f + 0.5f)
                              : 0;
    int64_t  sleepEpoch = static_cast<int64_t>(time(nullptr));

    // 1. Stop OTA, Web Server, and Home Assistant REST task safely
    if (otaStarted) {
        ArduinoOTA.end();
        otaStarted = false;
    }
    webMgr.stop();
    haMgr.prepareForDeepSleep(1500);
    gameApp.prepareForDeepSleep(1500);

    // 2. Flush active battery session to NVS before cutting rails
    batLog.prepareForDeepSleep();

    // 3. Shut down Wi-Fi and BLE completely (preserves NVS credentials)
    wifiMgr.stopSetupAp(false);
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_OFF);
    bleMgr.shutdownForDeepSleep();

    // 4. Sleep sensors & stop I2C, stop haptic, park SPI/I2C pins & cut GPIO21 rail
    sensors.prepareForDeepSleep();
    haptic.prepareForDeepSleep();
    display.prepareForDeepSleep();
    input.prepareForDeepSleep();

    // 5. Wait for button release, write RTC journal, hold pads, arm EXT1 GPIO16, sleep
    DeepSleepManager::enterDeepSleep(reason, onBattery, sleepPct, sleepMv, sleepEpoch);
}

static void printCliHelp() {
    Serial.println("--- Serial CLI Commands (Stage 4) ---");
    Serial.println("  wifi set <ssid>|<pass>  : Save Wi-Fi credentials to NVS & connect");
    Serial.println("  wifi on | off | status  : Control/inspect Wi-Fi & NTP");
    Serial.println("  wifi ap                 : Toggle 5-min Setup AP (TS-ESP32-S3-Setup / 192.168.4.1)");
    Serial.println("  wifi nap <sec>          : Set Wi-Fi Nap timeout (0=OFF, default 120s)");
    Serial.println("  ntp sync                : Trigger NTP sync");
    Serial.println("  ble on | off | status   : Control/inspect BLE");
    Serial.println("  ble send <payload>      : Send CMD#seq:<payload> to phone & wait ACK");
    Serial.println("  ha set_url <url>        : Save Home Assistant URL to NVS");
    Serial.println("  ha set_token <token>    : Save HA Long-Lived Token to NVS (masked)");
    Serial.println("  ha status               : Show HA state, URL, masked token, entities");
    Serial.println("  ha test                 : Test REST auth, load entities & start WSS");
    Serial.println("  ha reload               : Reload filtered entity list");
    Serial.println("  ha toggle <idx>         : Toggle entity by index");
    Serial.println("  game set_url <url>      : Save Realchill server URL to NVS");
    Serial.println("  game set_token <token>  : Save Realchill Device Token to NVS (masked)");
    Serial.println("  game status | sync      : Inspect Realchill state or sync now");
    Serial.println("  game clear_outbox       : Clear pending offline game commands");
    Serial.println("  power scan              : Scan I2C fuel gauge & ADC1 pins for battery");
    Serial.println("  power status            : Show USB/Battery mode, CPU MHz, state, sensors");
    Serial.println("  power off               : Enter Deep Sleep Power Off (wake via ENC_SW GPIO16)");
    Serial.println("  web temp                : Enable Web/OTA for 5 minutes in Battery Mode");
    Serial.println("  screen sleep | wake     : Sleep or wake ST7789 display");
}

static void handleCliCommand(String cmd) {
    cmd.trim();
    if (cmd.length() == 0) return;

    if (cmd.equalsIgnoreCase("help")) {
        printCliHelp();
    } else if (cmd.startsWith("wifi set ")) {
        String rest = cmd.substring(9);
        rest.trim();
        String ssid, pass;
        int sep = rest.indexOf('|');
        if (sep > 0) {
            ssid = rest.substring(0, sep);
            pass = rest.substring(sep + 1);
        } else {
            int sp = rest.indexOf(' ');
            ssid = (sp > 0) ? rest.substring(0, sp) : rest;
            pass = (sp > 0) ? rest.substring(sp + 1) : "";
        }
        ssid.trim();
        pass.trim();
        settings.setWifiCredentials(ssid.c_str(), pass.c_str());
        settings.get().wifiEnabled = true;
        settings.save();
        Serial.printf("[CLI] Saved Wi-Fi SSID='%s' to NVS.\n", ssid.c_str());
        wifiMgr.applyEnabled(true);
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("wifi on")) {
        settings.get().wifiEnabled = true;
        settings.save();
        wifiMgr.applyEnabled(true);
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("wifi off")) {
        settings.get().wifiEnabled = false;
        settings.save();
        wifiMgr.applyEnabled(false);
        ui.forceRedraw();
    } else if (cmd.startsWith("wifi nap ")) {
        int sec = cmd.substring(9).toInt();
        if (sec < 0) sec = 0;
        if (sec > 3600) sec = 3600;
        settings.get().wifiNapTimeoutSec = static_cast<uint16_t>(sec);
        settings.save();
        Serial.printf("[WIFI] Wi-Fi Nap timeout set to %us (0=OFF)\n", static_cast<unsigned>(sec));
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("wifi ap")) {
        if (wifiMgr.isApSetupActive()) {
            wifiMgr.stopSetupAp(true);
        } else {
            wifiMgr.startSetupAp(WiFiManager::SETUP_AP_TIMEOUT_MS);
        }
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("wifi status")) {
        DateTime dt = clockMgr.now();
        Serial.printf("[WIFI] State=%s SSID='%s' IP=%s RSSI=%ld NTP=%s Time=%04u-%02u-%02u %02u:%02u:%02u\n",
                      wifiMgr.stateShort(), settings.get().wifiSsid,
                      wifiMgr.ipString().c_str(), static_cast<long>(wifiMgr.rssi()),
                      wifiMgr.isNtpSynced() ? "OK" : "NO",
                      dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);
    } else if (cmd.equalsIgnoreCase("ntp sync")) {
        if (wifiMgr.isConnected()) {
            clockMgr.startNtpSync(7 * 3600);
            Serial.println("[CLI] NTP sync requested (GMT+7).");
        } else {
            Serial.println("[CLI] Wi-Fi not connected.");
        }
    } else if (cmd.equalsIgnoreCase("ble on")) {
        settings.get().bleEnabled = true;
        settings.save();
        bleMgr.setEnabled(true);
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("ble off")) {
        settings.get().bleEnabled = false;
        settings.save();
        bleMgr.setEnabled(false);
        ui.forceRedraw();
    } else if (cmd.startsWith("ble send ")) {
        String payload = cmd.substring(9);
        payload.trim();
        bleMgr.sendCommand(payload.c_str());
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("ble status")) {
        Serial.printf("[BLE] State=%s ACK=%s TX#%lu ACKs=%lu LastTX='%s' LastRX='%s'\n",
                      bleMgr.stateShort(), bleMgr.ackShort(),
                      static_cast<unsigned long>(bleMgr.txSeq()),
                      static_cast<unsigned long>(bleMgr.ackCount()),
                      bleMgr.lastTx(), bleMgr.lastRx());
    } else if (cmd.startsWith("ha set_url ")) {
        String url = cmd.substring(11);
        url.trim();
        settings.setHaUrl(url.c_str());
        settings.save();
        haMgr.onConfigUpdated();
        Serial.printf("[HA] Saved URL='%s' to NVS.\n", settings.get().haUrl);
        ui.forceRedraw();
    } else if (cmd.startsWith("ha set_token ")) {
        String tok = cmd.substring(13);
        tok.trim();
        settings.setHaToken(tok.c_str());
        settings.save();
        haMgr.onConfigUpdated();
        // NEVER print token value to Serial!
        Serial.printf("[HA] Saved token to NVS (masked, len=%u).\n",
                      static_cast<unsigned>(strlen(settings.get().haToken)));
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("ha status")) {
        const AppSettings& cfg = settings.get();
        size_t tokLen = strlen(cfg.haToken);
        Serial.printf("[HA] State=%s Error=%s WS=%s URL='%s' Token=%s Entities=%d FreeHeap=%lu\n",
                      haMgr.stateShort(), haMgr.errorShort(),
                      haMgr.isWsConnected() ? "CONNECTED" : "DISCONNECTED",
                      cfg.haUrl[0] ? cfg.haUrl : "(unset)",
                      tokLen > 0 ? "SET (masked)" : "UNSET",
                      haMgr.entityCount(),
                      static_cast<unsigned long>(ESP.getFreeHeap()));
        for (int i = 0; i < haMgr.entityCount(); ++i) {
            HaEntity e;
            if (haMgr.getEntity(i, e)) {
                Serial.printf("  [%d] %s | %s | %s\n", i, e.entityId, e.friendlyName, e.state);
            }
        }
    } else if (cmd.equalsIgnoreCase("ha test")) {
        Serial.println("[HA] Running REST auth test + entity fetch + WSS...");
        haMgr.requestTest();
    } else if (cmd.equalsIgnoreCase("ha reload")) {
        Serial.println("[HA] Reloading entity list...");
        haMgr.requestReload();
    } else if (cmd.startsWith("ha toggle ")) {
        int idx = cmd.substring(10).toInt();
        Serial.printf("[HA] Requesting toggle for entity index %d...\n", idx);
        haMgr.requestToggle(idx);
    } else if (cmd.startsWith("game set_url ")) {
        String url = cmd.substring(13);
        url.trim();
        settings.setGameUrl(url.c_str());
        settings.save();
        gameApp.onConfigUpdated();
        Serial.printf("[GAME] Saved URL='%s' to NVS.\n", settings.get().gameUrl);
        ui.forceRedraw();
    } else if (cmd.startsWith("game set_token ")) {
        String tok = cmd.substring(15);
        tok.trim();
        settings.setGameToken(tok.c_str());
        settings.save();
        gameApp.onConfigUpdated();
        // NEVER print token value to Serial!
        Serial.printf("[GAME] Saved token to NVS (masked, len=%u).\n",
                      static_cast<unsigned>(strlen(settings.get().gameToken)));
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("game status")) {
        gameApp.printStatus();
    } else if (cmd.equalsIgnoreCase("game sync")) {
        Serial.println("[GAME] Requesting sync with Realchill server...");
        gameApp.requestSync();
    } else if (cmd.equalsIgnoreCase("game clear_outbox")) {
        gameApp.clearOutbox();
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("power scan")) {
        power.scanBatteryHardware();
    } else if (cmd.equalsIgnoreCase("power status")) {
        char pwrBuf[24];
        power.formatShort(pwrBuf, sizeof(pwrBuf));
        Serial.printf("[POWER] Mode=%s State=%s CPU=%luMHz Bat=(%s) Web/OTA=%s(rem=%lus) BMP=%s QMI=%s BLE=%s LS=%s\n",
                      power.modeLabel(), power.stateLabel(),
                      static_cast<unsigned long>(power.currentCpuMhz()),
                      pwrBuf,
                      power.allowRemoteServices() ? "ON" : "OFF",
                      static_cast<unsigned long>(power.remoteTempRemainingSec()),
                      sensors.isBmpActive() ? "ON" : "SLEEP",
                      sensors.isQmiActive() ? "ON" : "SLEEP",
                      bleMgr.stateShort(),
                      power.isLightSleepAllowed() ? "ALLOW" : (power.isLightSleepConfigured() ? "LOCK" : "OFF"));
    } else if (cmd.equalsIgnoreCase("power off")) {
        executePowerOffDeepSleep(PowerOffReason::SERIAL_CLI);
    } else if (cmd.equalsIgnoreCase("web temp")) {
        power.enableRemoteServicesTemp(PowerManager::REMOTE_TEMP_DEFAULT_MS);
        ui.forceRedraw();
    } else if (cmd.equalsIgnoreCase("screen sleep")) {
        display.sleep();
    } else if (cmd.equalsIgnoreCase("screen wake")) {
        ui.notifyActivity();
    } else {
        Serial.printf("[CLI] Unknown command (type 'help')\n");
    }
}

static void pollSerialCli() {
    while (Serial.available()) {
        char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            if (cliLine.length() > 0) {
                handleCliCommand(cliLine);
                cliLine = "";
            }
        } else if (cliLine.length() < 384) {
            cliLine += c;
        }
    }
}

void setup() {
    // Must run BEFORE any peripheral/Display/I2C/Haptic/Input init
    DeepSleepBootInfo boot = DeepSleepManager::earlyBootRecovery();

    Serial.begin(115200);
    uint32_t t0 = millis();
    while (!Serial && (millis() - t0 < 2500)) {
        delay(20);
    }
    delay(100);

    Serial.println("\n==========================================");
    Serial.println("  TS-ESP32-S3 FIRMWARE v1 - STAGE 4");
    Serial.println("  Home Assistant Direct Wi-Fi (REST + WSS)");
    Serial.println("==========================================");
    Serial.printf("[BOOT] Wake=%s | Journal=%s | OffCount=%lu | HoldsRel=%d | BtnWait=%d\n",
                  DeepSleepManager::wakeKindLabel(boot.wakeKind),
                  boot.journalValid ? "OK" : "NONE",
                  static_cast<unsigned long>(boot.powerOffCount),
                  boot.holdsReleased ? 1 : 0,
                  boot.waitedBtnRel ? 1 : 0);

    bool okSettings = settings.begin();
    const AppSettings& cfg = settings.get();

    bool okPower   = power.begin();
    bool okDisplay = display.begin(cfg.brightness);
    bool okHaptic  = haptic.begin();
    haptic.configure(cfg.hapticEnabled, cfg.hapticIntensity, cfg.hapticDurationMs);
    bool okInput   = input.begin();
    bool okSensors = sensors.begin();
    bool okClock   = clockMgr.begin(cfg.savedYear, cfg.savedMonth, cfg.savedDay,
                                    cfg.savedHour, cfg.savedMinute, 0);
    wallMgr.begin();
    batLog.setCapacityMah(cfg.batteryCapacityMah);
    batLog.begin();
    batLog.recordDeepSleepWake(boot);

    wifiMgr.begin();
    bleMgr.begin(cfg.bleEnabled);
    haMgr.begin();
    gameApp.begin();
    webMgr.begin();

    char pwrBuf[20];
    power.formatShort(pwrBuf, sizeof(pwrBuf));

    Serial.printf("[INIT] Settings (NVS): %s (WiFi=%d SSID='%s', BLE=%d, HA_URL=%s, HA_TOK=%s)\n",
                  okSettings ? "OK" : "FAIL", cfg.wifiEnabled, cfg.wifiSsid, cfg.bleEnabled,
                  cfg.haUrl[0] ? cfg.haUrl : "(unset)",
                  cfg.haToken[0] ? "SET(masked)" : "UNSET");
    Serial.printf("[INIT] ClockManager:   %s | Power: %s (%s)\n",
                  okClock ? "OK" : "FAIL", okPower ? "OK" : "FAIL", pwrBuf);
    Serial.printf("[INIT] Display: %s | Haptic: %s | Input: %s | BMP280: %s | QMI8658C: %s\n",
                  okDisplay ? "OK" : "FAIL", okHaptic ? "OK" : "FAIL", okInput ? "OK" : "FAIL",
                  sensors.isBmpReady() ? "OK" : "FAIL", sensors.isQmiReady() ? "OK" : "FAIL");
    printCliHelp();

    ui.begin();
    haptic.confirm();
    Serial.println("[STAGE 4] Ready.");
}

void loop() {
    haptic.update();
    sensors.update();
    power.update();
    batLog.update();
    wifiMgr.update();
    bleMgr.update();
    webMgr.update();
    if (wifiMgr.isConnected() && power.allowRemoteServices()) {
        if (!otaStarted) {
            ArduinoOTA.setHostname("TS-ESP32-S3");
            ArduinoOTA.begin();
            otaStarted = true;
            Serial.println("[OTA] ArduinoOTA ready (hostname: TS-ESP32-S3)");
        }
        ArduinoOTA.handle();
    } else if (otaStarted) {
        ArduinoOTA.end();
        otaStarted = false;
        Serial.println("[OTA] ArduinoOTA stopped.");
    }
    pollSerialCli();

    if (bleMgr.consumeAckEvent()) {
        haptic.confirm();
        ui.forceRedraw();
    }
    if (bleMgr.consumeRxEvent()) {
        haptic.click();
        ui.forceRedraw();
    }
    if (bleMgr.consumeStateChanged()) {
        ui.forceRedraw();
    }
    if (haMgr.consumeDataChanged()) {
        ui.forceRedraw();
    }
    if (haMgr.consumeWsUpdateEvent()) {
        ui.forceRedraw();
    }
    if (gameApp.consumeDataChanged()) {
        ui.forceRedraw();
    }
    GameHapticType gameHaptic = GameHapticType::NONE;
    if (gameApp.consumeHaptic(gameHaptic)) {
        if (gameHaptic == GameHapticType::DANGER) {
            haptic.pulse(100, 120);
        } else if (gameHaptic == GameHapticType::ALERT) {
            haptic.pulse(80, 70);
        } else {
            haptic.confirm();
        }
    }

    input.handleLightSleepWake();
    if (input.consumeLightSleepEncoderWake() && display.isAsleep()) {
        ui.handleInput(InputEvent::ROTATE_RIGHT);
    }
    InputEvent ev = input.poll();
    if (ev != InputEvent::NONE) {
        ui.handleInput(ev);
    }
    if (ui.consumePowerOffRequest() || webMgr.consumePowerOffRequest()) {
        executePowerOffDeepSleep(PowerOffReason::USER_MENU);
    }

    ui.update();
    power.syncSystemState(display.isAsleep(), display.isDimmed());
    wifiMgr.setPowerSave(power.isBatteryMode(), display.isAsleep());
    bool netBusy = power.allowRemoteServices() || haMgr.isBusy() || gameApp.isBusy() || wifiMgr.isApSetupActive();
    wifiMgr.updateNapPolicy(power.isBatteryMode(), display.isAsleep(), netBusy);
    bool allowLightSleep = power.isBatteryMode() &&
                           display.isAsleep() &&
                           !power.allowRemoteServices() &&
                           !webMgr.isRunning() &&
                           !haMgr.isBusy() &&
                           !gameApp.isBusy() &&
                           !haptic.isActive() &&
                           !sensors.isBmpActive() &&
                           !sensors.isQmiActive() &&
                           !wifiMgr.isWakingFromNap() &&
                           !wifiMgr.isApSetupActive() &&
                           (wifiMgr.state() != WiFiState::CONNECTING) &&
                           input.isIdleForLightSleep();
    if (allowLightSleep) {
        input.armLightSleepWakeup();
    } else {
        input.disarmLightSleepWakeup();
    }
    power.setLightSleepAllowed(allowLightSleep);
    static bool prevWifiConnected = false;
    bool curWifiConnected = wifiMgr.isConnected();
    if (curWifiConnected && !prevWifiConnected) {
        haMgr.notifyTask();
        gameApp.notifyTask();
    }
    prevWifiConnected = curWifiConnected;

    // Auto Deep Sleep (OFF / 30m / 1h / 2h / 6h): only counts while BATTERY_MODE + SCREEN_OFF + no veto
    static uint32_t autoDeepSleepSinceMs = 0;
    static uint32_t lastSeenActivityMs   = 0;
    uint32_t curActivityMs = ui.lastActivityMs();
    if (curActivityMs != lastSeenActivityMs) {
        lastSeenActivityMs = curActivityMs;
        autoDeepSleepSinceMs = 0;
    }
    uint16_t adsMinutes = settings.get().autoDeepSleepMinutes;
    bool adsVeto = !power.isBatteryMode() ||
                   !display.isAsleep() ||
                   power.allowRemoteServices() ||
                   webMgr.isRunning() ||
                   haMgr.isBusy() ||
                   gameApp.isBusy() ||
                   haptic.isActive() ||
                   wifiMgr.isWakingFromNap() ||
                   wifiMgr.isApSetupActive();
    if (adsMinutes == 0 || adsVeto) {
        autoDeepSleepSinceMs = 0;
    } else {
        uint32_t nowMs = millis();
        if (autoDeepSleepSinceMs == 0) {
            autoDeepSleepSinceMs = nowMs;
        } else {
            uint32_t thresholdMs = static_cast<uint32_t>(adsMinutes) * 60UL * 1000UL;
            if ((nowMs - autoDeepSleepSinceMs) >= thresholdMs) {
                executePowerOffDeepSleep(PowerOffReason::AUTO_IDLE);
            }
        }
    }

    // Low-Battery Deep Sleep Guard: if battery stays <= 5% continuously for 3 minutes on battery,
    // enter Deep Sleep to prevent deep LiPo discharge. Checks every 10s to avoid extra ADC overhead.
    static uint32_t lowBatLastCheckMs = 0;
    static uint32_t lowBatSinceMs     = 0;
    if (!power.isBatteryMode()) {
        lowBatSinceMs = 0;
    } else {
        uint32_t nowMs = millis();
        if ((nowMs - lowBatLastCheckMs) >= 10000UL) {
            lowBatLastCheckMs = nowMs;
            PowerStatus psLow = power.readStatus();
            if (psLow.hasBatteryMonitor && psLow.batteryPercent >= 0 && psLow.batteryPercent <= 5) {
                if (lowBatSinceMs == 0) {
                    lowBatSinceMs = nowMs;
                    Serial.printf("[POWER] Low battery (%d%% <= 5%%) detected; Deep Sleep in 3 min if sustained.\n",
                                  psLow.batteryPercent);
                } else if ((nowMs - lowBatSinceMs) >= 180000UL) {
                    executePowerOffDeepSleep(PowerOffReason::LOW_BATTERY);
                }
            } else {
                lowBatSinceMs = 0;
            }
        }
    }

    uint32_t waitMs = power.loopDelayMs();
    if (haptic.isActive() && waitMs > 10) {
        waitMs = 10;
    }
    input.waitForEvent(waitMs);
}
