#include <Arduino.h>
#include "board_pins.h"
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
#include "ui/UIManager.h"

DisplayDriver   display;
InputManager    input;
SensorManager   sensors;
HapticManager   haptic;
PowerManager    power;
SettingsManager settings;
ClockManager    clockMgr;
CalendarManager calendarMgr;
WiFiManager     wifiMgr(settings, clockMgr);
BLEManager      bleMgr;

UIManager ui(display, sensors, haptic, power, settings, clockMgr, calendarMgr, wifiMgr, bleMgr);

static String cliLine;

static void printCliHelp() {
    Serial.println("--- Serial CLI Commands (Stage 3) ---");
    Serial.println("  wifi set <ssid>|<pass>  : Save Wi-Fi credentials to NVS & connect");
    Serial.println("  wifi on | off | status  : Control/inspect Wi-Fi & NTP");
    Serial.println("  ntp sync                : Trigger NTP sync (when Wi-Fi connected)");
    Serial.println("  ble on | off | status   : Control/inspect BLE (TS-ESP32-S3)");
    Serial.println("  ble send <payload>      : Send CMD#seq:<payload> to phone & wait ACK");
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
    } else {
        Serial.printf("[CLI] Unknown command: '%s' (type 'help')\n", cmd.c_str());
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
        } else if (cliLine.length() < 120) {
            cliLine += c;
        }
    }
}

void setup() {
    Serial.begin(115200);
    uint32_t t0 = millis();
    while (!Serial && (millis() - t0 < 2500)) {
        delay(20);
    }
    delay(100);

    Serial.println("\n==========================================");
    Serial.println("  TS-ESP32-S3 FIRMWARE v1 - STAGE 3");
    Serial.println("  Connectivity: Wi-Fi + NTP + BLE (ACK)");
    Serial.println("==========================================");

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

    wifiMgr.begin();
    bleMgr.begin(cfg.bleEnabled);

    char pwrBuf[20];
    power.formatShort(pwrBuf, sizeof(pwrBuf));

    Serial.printf("[INIT] Settings (NVS): %s (WiFi=%d SSID='%s', BLE=%d)\n",
                  okSettings ? "OK" : "FAIL", cfg.wifiEnabled, cfg.wifiSsid, cfg.bleEnabled);
    Serial.printf("[INIT] ClockManager:   %s | Power: %s (%s)\n",
                  okClock ? "OK" : "FAIL", okPower ? "OK" : "FAIL", pwrBuf);
    Serial.printf("[INIT] Display: %s | Haptic: %s | Input: %s | BMP280: %s | QMI8658C: %s\n",
                  okDisplay ? "OK" : "FAIL", okHaptic ? "OK" : "FAIL", okInput ? "OK" : "FAIL",
                  sensors.isBmpReady() ? "OK" : "FAIL", sensors.isQmiReady() ? "OK" : "FAIL");
    printCliHelp();

    ui.begin();
    haptic.confirm();
    Serial.println("[STAGE 3] Ready.");
}

void loop() {
    haptic.update();
    sensors.update();
    wifiMgr.update();
    bleMgr.update();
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

    InputEvent ev = input.poll();
    if (ev != InputEvent::NONE) {
        ui.handleInput(ev);
    }

    ui.update();
    delay(2);
}
