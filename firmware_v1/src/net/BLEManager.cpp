#include "BLEManager.h"
#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <ctype.h>
#include <string.h>

namespace {
    NimBLEServer*         gServer     = nullptr;
    NimBLECharacteristic* gTxChar     = nullptr;
    NimBLECharacteristic* gRxChar     = nullptr;
    NimBLEHIDDevice*      gHid        = nullptr;
    NimBLECharacteristic* gMediaInput = nullptr;
    BLEManager*           gMgr        = nullptr;

    // Standard 1-byte HID Consumer Control Report Map (Report ID 1)
    // Bit 0: Next (0xB5), Bit 1: Prev (0xB6), Bit 2: Play/Pause (0xCD),
    // Bit 3: Vol+ (0xE9), Bit 4: Vol- (0xEA), Bit 5: Mute (0xE2)
    static const uint8_t kMediaReportMap[] = {
        0x05, 0x0C,       // Usage Page (Consumer)
        0x09, 0x01,       // Usage (Consumer Control)
        0xA1, 0x01,       // Collection (Application)
        0x85, 0x01,       //   Report ID (1)
        0x15, 0x00,       //   Logical Minimum (0)
        0x25, 0x01,       //   Logical Maximum (1)
        0x75, 0x01,       //   Report Size (1)
        0x95, 0x08,       //   Report Count (8)
        0x09, 0xB5,       //   Usage (Scan Next Track)
        0x09, 0xB6,       //   Usage (Scan Previous Track)
        0x09, 0xCD,       //   Usage (Play/Pause)
        0x09, 0xE9,       //   Usage (Volume Increment)
        0x09, 0xEA,       //   Usage (Volume Decrement)
        0x09, 0xE2,       //   Usage (Mute)
        0x09, 0xB7,       //   Usage (Stop)
        0x09, 0xB8,       //   Usage (Eject)
        0x81, 0x02,       //   Input (Data,Var,Abs)
        0xC0              // End Collection
    };

    class ServerCallbacks : public NimBLEServerCallbacks {
        void onConnect(NimBLEServer* /*pServer*/, ble_gap_conn_desc* desc) override {
            if (gMgr) gMgr->onClientConnect(desc ? desc->conn_handle : 0xFFFF);
        }
        void onDisconnect(NimBLEServer* /*pServer*/) override {
            if (gMgr) gMgr->onClientDisconnect();
        }
    };

    class RxCallbacks : public NimBLECharacteristicCallbacks {
        void onWrite(NimBLECharacteristic* pCharacteristic) override {
            if (gMgr) gMgr->onRxWrite(pCharacteristic->getValue());
        }
    };

    ServerCallbacks gServerCb;
    RxCallbacks     gRxCb;
}

void BLEManager::begin(bool enabled) {
    gMgr = this;
    setEnabled(enabled);
}

void BLEManager::startBleStack(uint32_t advDurationMs) {
    if (!initialized_) {
        NimBLEDevice::init(DEVICE_NAME);
        // Lower TX power from +6 dBm to 0 dBm (sufficient for handheld-to-phone range, saves battery)
        NimBLEDevice::setPower(ESP_PWR_LVL_N0);
        // Enable BLE bonding + Secure Connections (required by Android/iOS for HID Media Keys)
        NimBLEDevice::setSecurityAuth(true, false, true);

        gServer = NimBLEDevice::createServer();
        gServer->setCallbacks(&gServerCb);

        // 1. HID Consumer Control (Media Remote)
        gHid = new NimBLEHIDDevice(gServer);
        gMediaInput = gHid->inputReport(1);
        gHid->manufacturer()->setValue("TS-ESP32-S3");
        gHid->pnp(0x02, 0xe502, 0xa111, 0x0210);
        gHid->hidInfo(0x00, 0x01);
        gHid->reportMap(const_cast<uint8_t*>(kMediaReportMap), sizeof(kMediaReportMap));
        gHid->setBatteryLevel(100);
        gHid->startServices();

        // 2. Existing NUS UART service (App communication channel)
        NimBLEService* svc = gServer->createService(SERVICE_UUID);
        gTxChar = svc->createCharacteristic(
            TX_CHAR_UUID,
            NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY
        );
        gRxChar = svc->createCharacteristic(
            RX_CHAR_UUID,
            NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
        );
        gRxChar->setCallbacks(&gRxCb);
        svc->start();

        NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
        adv->setAppearance(HID_KEYBOARD);
        adv->addServiceUUID(gHid->hidService()->getUUID());
        adv->addServiceUUID(SERVICE_UUID);
        adv->setScanResponse(true);
        // Power-friendly advertising interval: 200ms..400ms (units of 0.625ms)
        adv->setMinInterval(0x0140);
        adv->setMaxInterval(0x0280);
        initialized_ = true;
    }

    NimBLEDevice::startAdvertising();
    state_ = BleState::ADVERTISING;
    advDeadlineMs_ = millis() + (advDurationMs > 0 ? advDurationMs : DEFAULT_ADV_WINDOW_MS);
    evStateChanged_ = true;
    Serial.printf("[BLE] Advertising as '%s' (HID + NUS, 0dBm, window=%lus)\n",
                  DEVICE_NAME, static_cast<unsigned long>((advDurationMs > 0 ? advDurationMs : DEFAULT_ADV_WINDOW_MS) / 1000UL));
}

void BLEManager::stopBleStack() {
    if (initialized_) {
        NimBLEDevice::stopAdvertising();
        if (gServer && gServer->getConnectedCount() > 0) {
            auto peers = gServer->getPeerDevices();
            for (auto connId : peers) {
                gServer->disconnect(connId);
            }
        }
    }
    state_ = BleState::OFF;
    ackState_ = AckState::IDLE;
    usageMask_ = USE_NONE;
    advDeadlineMs_ = 0;
    evStateChanged_ = true;
    Serial.println("[BLE] Disabled (OFF)");
}

void BLEManager::shutdownForDeepSleep() {
    stopBleStack();
    if (initialized_) {
        delay(20);
        // NimBLEDevice::deinit(bool) returns void in NimBLE-Arduino 1.4.3.
        // Use clearAll=false so NimBLE stops host + BT controller without deleting
        // static callback objects (&gServerCb / &gRxCb in .bss).
        NimBLEDevice::deinit(false);
        bool ok = !NimBLEDevice::getInitialized();
        if (ok) {
            Serial.println("[BLE] NimBLE deinit(false) OK.");
        } else {
            Serial.println("[BLE] ERROR: NimBLE deinit(false) failed (stack still initialized)!");
        }
        initialized_ = false;
        gServer = nullptr;
        gTxChar = nullptr;
        gRxChar = nullptr;
        gHid = nullptr;
        gMediaInput = nullptr;
    }
}

void BLEManager::setEnabled(bool enabled) {
    if (enabled == enabled_ && ((enabled && state_ != BleState::OFF) || (!enabled && state_ == BleState::OFF))) {
        return;
    }
    enabled_ = enabled;
    if (enabled_) {
        usageMask_ |= USE_MANUAL;
        startBleStack(DEFAULT_ADV_WINDOW_MS);
    } else {
        stopBleStack();
    }
}

void BLEManager::requestAdvertising(uint8_t usageMask, uint32_t durationMs) {
    usageMask_ |= usageMask;
    if (!enabled_) {
        enabled_ = true;
    }
    if (state_ == BleState::CONNECTED) {
        return;
    }
    startBleStack(durationMs > 0 ? durationMs : DEFAULT_ADV_WINDOW_MS);
}

void BLEManager::stopAdvertisingNow() {
    if (state_ == BleState::ADVERTISING && initialized_) {
        NimBLEDevice::stopAdvertising();
        state_ = BleState::STANDBY;
        advDeadlineMs_ = 0;
        evStateChanged_ = true;
        Serial.println("[BLE] Advertising stopped -> STANDBY");
    }
}

uint32_t BLEManager::advRemainingSec() const {
    if (state_ != BleState::ADVERTISING || advDeadlineMs_ == 0) return 0;
    int32_t rem = static_cast<int32_t>(advDeadlineMs_ - millis());
    return (rem > 0) ? static_cast<uint32_t>((rem + 999) / 1000) : 0;
}

void BLEManager::onClientConnect(uint16_t connHandle) {
    state_ = BleState::CONNECTED;
    ackState_ = AckState::IDLE;
    advDeadlineMs_ = 0;
    evStateChanged_ = true;
    // Request power-friendly connection params: 30..60ms interval, slave latency 4, timeout 4s
    if (gServer && connHandle != 0xFFFF) {
        gServer->updateConnParams(connHandle, 24, 48, 4, 400);
    }
    Serial.println("[BLE] Phone connected (conn params: 30-60ms, latency=4)!");
}

void BLEManager::onClientDisconnect() {
    ackState_ = AckState::IDLE;
    if (enabled_) {
        state_ = BleState::ADVERTISING;
        advDeadlineMs_ = millis() + DEFAULT_ADV_WINDOW_MS;
        NimBLEDevice::startAdvertising();
        Serial.printf("[BLE] Phone disconnected -> Advertising for %lus.\n",
                      static_cast<unsigned long>(DEFAULT_ADV_WINDOW_MS / 1000UL));
    } else {
        state_ = BleState::OFF;
        advDeadlineMs_ = 0;
    }
    evStateChanged_ = true;
}

void BLEManager::onRxWrite(const std::string& value) {
    if (value.empty()) return;

    // Copy & trim CR/LF/spaces
    char buf[64];
    size_t n = value.size();
    if (n >= sizeof(buf)) n = sizeof(buf) - 1;
    memcpy(buf, value.data(), n);
    buf[n] = '\0';
    while (n > 0 && (buf[n - 1] == '\r' || buf[n - 1] == '\n' || buf[n - 1] == ' ')) {
        buf[--n] = '\0';
    }
    if (n == 0) return;

    strncpy(lastRx_, buf, sizeof(lastRx_) - 1);
    lastRx_[sizeof(lastRx_) - 1] = '\0';

    // Check case-insensitive "ACK" prefix (e.g. "ACK", "ACK#1", "ack 1")
    bool isAck = (n >= 3 &&
                  toupper(static_cast<unsigned char>(buf[0])) == 'A' &&
                  toupper(static_cast<unsigned char>(buf[1])) == 'C' &&
                  toupper(static_cast<unsigned char>(buf[2])) == 'K');

    if (isAck) {
        ackState_ = AckState::ACK_OK;
        ackCount_++;
        evAck_ = true;
        Serial.printf("[BLE] RX ACK confirmed: '%s' (total ACKs=%lu)\n",
                      buf, static_cast<unsigned long>(ackCount_));
    } else {
        evRx_ = true;
        Serial.printf("[BLE] RX from phone: '%s'\n", buf);
        // Send ESP_ACK back to phone
        if (gTxChar && state_ == BleState::CONNECTED) {
            char reply[80];
            snprintf(reply, sizeof(reply), "ESP_ACK:%s", buf);
            gTxChar->setValue(reinterpret_cast<const uint8_t*>(reply), strlen(reply));
            gTxChar->notify();
        }
    }
}

bool BLEManager::sendCommand(const char* payload) {
    if (state_ != BleState::CONNECTED || !gTxChar || !payload) {
        Serial.println("[BLE] Cannot send: phone not connected.");
        return false;
    }

    txSeq_++;
    snprintf(lastTx_, sizeof(lastTx_), "CMD#%lu:%s", static_cast<unsigned long>(txSeq_), payload);
    gTxChar->setValue(reinterpret_cast<const uint8_t*>(lastTx_), strlen(lastTx_));
    gTxChar->notify();

    ackState_ = AckState::WAITING;
    ackDeadlineMs_ = millis() + ACK_TIMEOUT_MS;
    evStateChanged_ = true;
    Serial.printf("[BLE] TX -> '%s' (waiting for phone ACK...)\n", lastTx_);
    return true;
}

bool BLEManager::sendMediaKey(MediaKey key) {
    if (state_ != BleState::CONNECTED || !gMediaInput) {
        Serial.println("[BLE-HID] Cannot send media key: phone not connected.");
        return false;
    }

    uint8_t mask = 0;
    const char* name = "";
    switch (key) {
        case MediaKey::NEXT:       mask = 0x01; name = "NEXT"; break;
        case MediaKey::PREV:       mask = 0x02; name = "PREV"; break;
        case MediaKey::PLAY_PAUSE: mask = 0x04; name = "PLAY/PAUSE"; break;
        case MediaKey::VOL_UP:     mask = 0x08; name = "VOL+"; break;
        case MediaKey::VOL_DOWN:   mask = 0x10; name = "VOL-"; break;
    }

    uint8_t pressReport[1]   = { mask };
    uint8_t releaseReport[1] = { 0x00 };
    gMediaInput->setValue(pressReport, sizeof(pressReport));
    gMediaInput->notify();
    delay(25);
    gMediaInput->setValue(releaseReport, sizeof(releaseReport));
    gMediaInput->notify();

    snprintf(lastTx_, sizeof(lastTx_), "MEDIA:%s", name);
    Serial.printf("[BLE-HID] Sent media key: %s\n", name);
    return true;
}

void BLEManager::update() {
    uint32_t now = millis();
    if (state_ == BleState::ADVERTISING && advDeadlineMs_ != 0 &&
        static_cast<int32_t>(now - advDeadlineMs_) >= 0) {
        stopAdvertisingNow();
    }
    if (ackState_ == AckState::WAITING && static_cast<int32_t>(now - ackDeadlineMs_) >= 0) {
        ackState_ = AckState::TIMEOUT;
        evStateChanged_ = true;
        Serial.printf("[BLE] ACK timeout for CMD#%lu\n", static_cast<unsigned long>(txSeq_));
    }
}

const char* BLEManager::stateShort() const {
    switch (state_) {
        case BleState::OFF:         return "OFF";
        case BleState::ADVERTISING: return "ADV";
        case BleState::STANDBY:     return "IDLE";
        case BleState::CONNECTED:   return "OK";
        default:                    return "OFF";
    }
}

const char* BLEManager::ackShort() const {
    switch (ackState_) {
        case AckState::IDLE:    return "IDLE";
        case AckState::WAITING: return "WAIT...";
        case AckState::ACK_OK:  return "ACK OK";
        case AckState::TIMEOUT: return "TIMEOUT";
        default:                return "IDLE";
    }
}

bool BLEManager::consumeAckEvent() {
    if (!evAck_) return false;
    evAck_ = false;
    return true;
}

bool BLEManager::consumeRxEvent() {
    if (!evRx_) return false;
    evRx_ = false;
    return true;
}

bool BLEManager::consumeStateChanged() {
    if (!evStateChanged_) return false;
    evStateChanged_ = false;
    return true;
}
