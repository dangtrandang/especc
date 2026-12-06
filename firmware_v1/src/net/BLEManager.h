#pragma once

#include <Arduino.h>
#include <string>

enum class BleState : uint8_t {
    OFF = 0,
    ADVERTISING,
    STANDBY,     // Enabled & stack ready, advertising stopped after timeout to save power
    CONNECTED
};

enum class AckState : uint8_t {
    IDLE = 0,
    WAITING,
    ACK_OK,
    TIMEOUT
};

enum class MediaKey : uint8_t {
    PREV = 0,
    PLAY_PAUSE,
    NEXT,
    VOL_DOWN,
    VOL_UP
};

class BLEManager {
public:
    static constexpr const char* DEVICE_NAME = "TS-ESP32-S3";
    static constexpr const char* SERVICE_UUID = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
    static constexpr const char* RX_CHAR_UUID = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
    static constexpr const char* TX_CHAR_UUID = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";

    // Distinct BLE purpose flags (extensible for future phone companion features)
    static constexpr uint8_t USE_NONE      = 0x00;
    static constexpr uint8_t USE_HID_MEDIA = 0x01;
    static constexpr uint8_t USE_APP_COMM  = 0x02;
    static constexpr uint8_t USE_MANUAL    = 0x04;

    static constexpr uint32_t DEFAULT_ADV_WINDOW_MS = 60000;

    void begin(bool enabled);
    void setEnabled(bool enabled);
    void update();
    void shutdownForDeepSleep();

    // Demand-based advertising window (never advertises indefinitely)
    void requestAdvertising(uint8_t usageMask, uint32_t durationMs = DEFAULT_ADV_WINDOW_MS);
    void stopAdvertisingNow();
    uint32_t advRemainingSec() const;
    uint8_t  usageMask() const { return usageMask_; }

    // Send data/command to connected phone and wait for ACK (App NUS channel)
    bool sendCommand(const char* payload);

    // Send BLE HID Consumer Control media key (Play/Pause, Next, Prev, Vol+/-)
    bool sendMediaKey(MediaKey key);

    BleState state() const { return state_; }
    AckState ackState() const { return ackState_; }
    uint32_t txSeq() const { return txSeq_; }
    uint32_t ackCount() const { return ackCount_; }
    const char* lastTx() const { return lastTx_; }
    const char* lastRx() const { return lastRx_; }
    const char* stateShort() const;
    const char* ackShort() const;

    // Poll one-shot events on main loop (safe for UI/haptic)
    bool consumeAckEvent();
    bool consumeRxEvent();
    bool consumeStateChanged();

    // Internal callbacks invoked by NimBLE
    void onClientConnect(uint16_t connHandle);
    void onClientDisconnect();
    void onRxWrite(const std::string& value);

private:
    void startBleStack(uint32_t advDurationMs = DEFAULT_ADV_WINDOW_MS);
    void stopBleStack();

    bool initialized_ = false;
    bool enabled_     = false;
    BleState state_   = BleState::OFF;
    AckState ackState_ = AckState::IDLE;

    uint8_t  usageMask_     = USE_NONE;
    uint32_t advDeadlineMs_ = 0;

    uint32_t txSeq_         = 0;
    uint32_t ackCount_      = 0;
    uint32_t ackDeadlineMs_ = 0;

    char lastTx_[64] = "";
    char lastRx_[64] = "";

    volatile bool evAck_          = false;
    volatile bool evRx_           = false;
    volatile bool evStateChanged_ = false;

    static constexpr uint32_t ACK_TIMEOUT_MS = 8000;
};
