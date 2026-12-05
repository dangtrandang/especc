#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "core/SettingsManager.h"
#include "net/WiFiManager.h"

enum class HaDomain : uint8_t {
    LIGHT = 0,
    SWITCH,
    FAN,
    COVER
};

enum class HaState : uint8_t {
    IDLE = 0,
    CONNECTING,
    READY,
    BUSY,
    ERROR
};

enum class HaError : uint8_t {
    NONE = 0,
    NO_WIFI,
    NO_CONFIG,
    INVALID_URL,
    AUTH_FAILED,
    UNREACHABLE,
    HTTP_ERROR
};

struct HaEntity {
    char     entityId[48];
    char     friendlyName[32];
    char     state[12];
    HaDomain domain;
};

class HAManager {
public:
    static constexpr int MAX_ENTITIES = 32;

    HAManager(SettingsManager& settings, WiFiManager& wifi);

    void begin();
    void onConfigUpdated();

    // Non-blocking requests processed by background FreeRTOS task
    void requestTest();
    void requestReload();
    void requestToggle(int index);

    // Thread-safe getters for UI & CLI
    HaState state() const;
    HaError lastError() const;
    bool    isWsConnected() const;
    int     entityCount() const;
    bool    getEntity(int index, HaEntity& out) const;
    bool    consumeDataChanged();
    bool    consumeWsUpdateEvent();

    const char* stateShort() const;
    const char* errorShort() const;
    static const char* domainName(HaDomain d);

    // Internal task/WS hooks
    void taskLoop();
    void handleWsText(uint8_t* payload, size_t length);
    void handleWsConnected();
    void handleWsDisconnected();

private:
    struct ParsedUrl {
        bool     valid = false;
        bool     isHttps = false;
        char     host[64] = "";
        uint16_t port = 80;
    };

    ParsedUrl parseUrl(const char* url) const;
    void loadCacheFromNvs();
    void saveCacheToNvs();

    bool doRestAuthCheck(const ParsedUrl& u);
    bool doRestFetchEntities(const ParsedUrl& u);
    bool doRestToggleEntity(const ParsedUrl& u, int index);
    void startWebSocket(const ParsedUrl& u);
    void stopWebSocket();

    SettingsManager& settings_;
    WiFiManager&     wifi_;

    mutable SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t taskHandle_ = nullptr;

    HaEntity entities_[MAX_ENTITIES];
    int      entityCount_ = 0;

    HaState  state_       = HaState::IDLE;
    HaError  lastError_   = HaError::NONE;
    bool     wsStarted_   = false;
    bool     wsAuthed_    = false;
    bool     prevWifiOk_  = false;
    uint32_t lastWsRetryMs_ = 0;

    // Pending async commands from UI/CLI
    volatile bool reqTest_     = false;
    volatile bool reqReload_   = false;
    volatile bool reqConfig_   = false;
    volatile int  reqToggleIdx_ = -1;

    volatile bool dataChanged_ = false;
    volatile bool wsUpdated_   = false;
};
