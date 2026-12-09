#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "core/SettingsManager.h"
#include "drivers/HapticManager.h"
#include "drivers/InputManager.h"
#include "game/GameArt.h"
#include "game/GameModel.h"
#include "net/WiFiManager.h"

enum class GameNetState : uint8_t {
    IDLE = 0,
    NO_CONFIG,
    OFFLINE,
    SYNCING,
    READY,
    ERROR
};

enum class GameView : uint8_t {
    HUD = 0,
    EVENT,
    ACTIONS,
    GEAR,
    INBOX
};

class GameApp {
public:
    GameApp(SettingsManager& settings, WiFiManager& wifi, HapticManager& haptic);

    void begin();
    void enter(uint32_t nowMs);
    void exit();

    // Returns false when LONG_PRESS at HUD exits back to outer APP_GAME carousel
    bool handleInput(InputEvent ev, uint32_t nowMs);
    bool updateActive(uint32_t nowMs);
    void render(TFT_eSprite& s, uint32_t nowMs);

    void requestSync();
    void onConfigUpdated();
    void notifyTask();
    void clearOutbox();
    void prepareForDeepSleep(uint32_t timeoutMs = 1500);

    bool isActive() const { return active_; }
    bool isBusy() const;
    bool consumeDataChanged();
    bool consumeHaptic(GameHapticType& out);
    bool hasAlert() const;
    GameArtId activeArtId() const;
    const char* summarySubtitle(char* buf, size_t len) const;
    void printStatus() const;

    // FreeRTOS worker hook
    void taskLoop();

private:
    void loadFromNvs();
    void saveSnapshotToNvs();
    void saveOutboxToNvs();

    bool enqueueCommand(const char* commandType, const char* payloadJson, const char* label);
    void setToast(const char* msg, uint32_t nowMs);

    bool doHttpSyncOrFetch(bool hasOutbox, size_t sentCount);
    bool parseStateDoc(const char* jsonBody, bool isSyncResponse);

    void stepView(int dir);
    void drawTopBar(TFT_eSprite& s, const char* title, const char* syncHm, bool online, uint8_t qCount);
    void drawArtBadge(TFT_eSprite& s, int x, int y, int w, int h, const GameSnapshot& snap);
    void drawHud(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount);
    void drawEvent(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount);
    void drawActions(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount);
    void drawGear(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount);
    void drawInbox(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount);

    SettingsManager& settings_;
    WiFiManager&     wifi_;
    HapticManager&   haptic_;

    mutable SemaphoreHandle_t mutex_ = nullptr;
    TaskHandle_t taskHandle_ = nullptr;

    GameSnapshot    snap_;
    GameOutboxStore outbox_;

    GameNetState netState_ = GameNetState::IDLE;
    char         netError_[48] = "";

    volatile bool active_             = false;
    volatile bool busy_               = false;
    volatile bool stopRequested_      = false;
    volatile bool syncRequested_      = false;
    volatile bool dataChanged_        = false;
    volatile bool syncedThisSession_  = false;
    volatile GameHapticType pendingHaptic_ = GameHapticType::NONE;

    uint32_t lastSyncMs_        = 0;
    uint32_t lastFailedSyncMs_  = 0;
    uint32_t lastTickSecMs_     = 0;

    GameView view_       = GameView::HUD;
    int8_t   eventCursor_ = 0; // 0..pageCount-1 = pages, pageCount.. = choices
    int8_t   actionIdx_   = 0;
    int8_t   actionScroll_= 0;
    int8_t   gearIdx_     = 0;
    int8_t   gearScroll_  = 0;
    int8_t   inboxScroll_ = 0;

    char     toastMsg_[44] = "";
    uint32_t toastUntilMs_ = 0;
};
