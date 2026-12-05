#include "BLEManager.h"
#include <NimBLEDevice.h>
#include <ctype.h>
#include <string.h>

namespace {
    NimBLEServer*         gServer = nullptr;
    NimBLECharacteristic* gTxChar = nullptr;
    NimBLECharacteristic* gRxChar = nullptr;
    BLEManager*           gMgr    = nullptr;

    class ServerCallbacks : public NimBLEServerCallbacks {
        void onConnect(NimBLEServer* /*pServer*/) override {
            if (gMgr) gMgr->onClientConnect();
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

void BLEManager::startBleStack() {
    if (!initialized_) {
        NimBLEDevice::init(DEVICE_NAME);
        NimBLEDevice::setPower(ESP_PWR_LVL_P6);

        gServer = NimBLEDevice::createServer();
        gServer->setCallbacks(&gServerCb);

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
        adv->addServiceUUID(SERVICE_UUID);
        adv->setScanResponse(true);
        initialized_ = true;
    }

    NimBLEDevice::startAdvertising();
    state_ = BleState::ADVERTISING;
    evStateChanged_ = true;
    Serial.printf("[BLE] Advertising as '%s' (NUS UUID)\n", DEVICE_NAME);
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
    evStateChanged_ = true;
    Serial.println("[BLE] Disabled (OFF)");
}

void BLEManager::setEnabled(bool enabled) {
    if (enabled == enabled_ && ((enabled && state_ != BleState::OFF) || (!enabled && state_ == BleState::OFF))) {
        return;
    }
    enabled_ = enabled;
    if (enabled_) {
        startBleStack();
    } else {
        stopBleStack();
    }
}

void BLEManager::onClientConnect() {
    state_ = BleState::CONNECTED;
    ackState_ = AckState::IDLE;
    evStateChanged_ = true;
    Serial.println("[BLE] Phone connected!");
}

void BLEManager::onClientDisconnect() {
    ackState_ = AckState::IDLE;
    if (enabled_) {
        state_ = BleState::ADVERTISING;
        NimBLEDevice::startAdvertising();
        Serial.println("[BLE] Phone disconnected -> Advertising resumed.");
    } else {
        state_ = BleState::OFF;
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

void BLEManager::update() {
    if (ackState_ == AckState::WAITING && static_cast<int32_t>(millis() - ackDeadlineMs_) >= 0) {
        ackState_ = AckState::TIMEOUT;
        evStateChanged_ = true;
        Serial.printf("[BLE] ACK timeout for CMD#%lu\n", static_cast<unsigned long>(txSeq_));
    }
}

const char* BLEManager::stateShort() const {
    switch (state_) {
        case BleState::OFF:         return "OFF";
        case BleState::ADVERTISING: return "ADV";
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
