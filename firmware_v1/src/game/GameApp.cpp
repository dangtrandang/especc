#include "GameApp.h"
#include <ArduinoJson.h>
#include <FS.h>
using fs::File;
#include <HTTPClient.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <esp_system.h>
#include <memory>
#include <stdio.h>
#include <string.h>

namespace {
    constexpr const char* GAME_NVS_NS   = "rc_game";
    constexpr const char* SNAP_FS_PATH  = "/rc_snap.bin";
    constexpr const char* OUTBOX_FS_PATH= "/rc_obx.bin";
    constexpr const char* DEVICE_ID     = "esp32-ts-s3";

    // Sepia Parchment / Bunker Dossier palette (RGB565)
    constexpr uint16_t COL_PAPER     = 0xF73A; // Warm parchment (#F2E8D2)
    constexpr uint16_t COL_CARD      = 0xFF5C; // Bright dossier card (#FAF4E6)
    constexpr uint16_t COL_BAR       = 0x3943; // Espresso ink header (#382A1E)
    constexpr uint16_t COL_INK       = 0x2922; // Primary dark brown text
    constexpr uint16_t COL_MUTED     = 0x7B4D; // Secondary muted brown
    constexpr uint16_t COL_BORDER    = 0xBDD2; // Warm border tan
    constexpr uint16_t COL_SEL_BG    = 0xEC46; // Warm amber highlight
    constexpr uint16_t COL_AMBER     = 0xB363; // #B46C1C
    constexpr uint16_t COL_RED       = 0xB184; // #B02E24
    constexpr uint16_t COL_GREEN     = 0x4387; // #40703C
    constexpr uint16_t COL_BAR_TRACK = 0xDEFA; // Progress bar track

    void gameTaskEntry(void* arg) {
        static_cast<GameApp*>(arg)->taskLoop();
        vTaskDelete(nullptr);
    }

    void copyStr(char* dst, size_t dstSize, const char* src) {
        if (!dst || dstSize == 0) return;
        if (!src) { dst[0] = '\0'; return; }
        strncpy(dst, src, dstSize - 1);
        dst[dstSize - 1] = '\0';
    }

    void truncatePx(TFT_eSprite& s, const char* src, int maxPx, char* dst, size_t dstSize) {
        if (!dst || dstSize == 0) return;
        if (!src) { dst[0] = '\0'; return; }
        copyStr(dst, dstSize, src);
        if (s.textWidth(dst) <= maxPx) return;

        size_t len = strlen(dst);
        while (len > 0) {
            len--;
            while (len > 0 && (static_cast<uint8_t>(dst[len]) & 0xC0) == 0x80) {
                len--;
            }
            dst[len] = '\0';
            if (len + 4 < dstSize) {
                char probe[120];
                snprintf(probe, sizeof(probe), "%s...", dst);
                if (s.textWidth(probe) <= maxPx) {
                    copyStr(dst, dstSize, probe);
                    return;
                }
            }
        }
    }

    // Word-wrap UTF-8 text into <= maxLines lines fitting maxPx
    int wrapLines(TFT_eSprite& s, const char* text, int maxPx, char lines[][56], int maxLines) {
        if (!text || text[0] == '\0' || maxLines <= 0) return 0;
        const char* p = text;
        int lineIdx = 0;

        while (*p != '\0' && lineIdx < maxLines) {
            while (*p == ' ' || *p == '\n' || *p == '\r') p++;
            if (*p == '\0') break;

            size_t len = strlen(p);
            size_t bestEnd = 0;
            size_t lastSpace = 0;

            for (size_t i = 0; i < len && i < 54; ) {
                uint8_t c = static_cast<uint8_t>(p[i]);
                size_t charLen = 1;
                if ((c & 0xE0) == 0xC0) charLen = 2;
                else if ((c & 0xF0) == 0xE0) charLen = 3;
                else if ((c & 0xF8) == 0xF0) charLen = 4;
                if (i + charLen > 54) break;

                if (p[i] == '\n') {
                    bestEnd = i;
                    break;
                }
                char probe[56];
                memcpy(probe, p, i + charLen);
                probe[i + charLen] = '\0';
                if (s.textWidth(probe) > maxPx) {
                    if (lastSpace > 0) bestEnd = lastSpace;
                    else if (bestEnd == 0) bestEnd = i;
                    break;
                }
                bestEnd = i + charLen;
                if (p[i] == ' ') lastSpace = i;
                i += charLen;
            }
            if (bestEnd == 0) bestEnd = 1;

            size_t copyLen = bestEnd;
            while (copyLen > 0 && p[copyLen - 1] == ' ') copyLen--;
            memcpy(lines[lineIdx], p, copyLen);
            lines[lineIdx][copyLen] = '\0';
            lineIdx++;

            p += bestEnd;
        }
        return lineIdx;
    }

    GameAlertPriority parseAlert(const char* str) {
        if (!str) return GameAlertPriority::NONE;
        if (strcmp(str, "CRISIS") == 0) return GameAlertPriority::CRISIS;
        if (strcmp(str, "EVENT") == 0) return GameAlertPriority::EVENT;
        if (strcmp(str, "CLAIM") == 0) return GameAlertPriority::CLAIM;
        if (strcmp(str, "RECRUIT") == 0) return GameAlertPriority::RECRUIT;
        return GameAlertPriority::NONE;
    }

    GameHapticType parseHaptic(const char* str) {
        if (!str) return GameHapticType::NONE;
        if (strcmp(str, "DANGER") == 0) return GameHapticType::DANGER;
        if (strcmp(str, "ALERT") == 0) return GameHapticType::ALERT;
        if (strcmp(str, "CONFIRM") == 0) return GameHapticType::CONFIRM;
        return GameHapticType::NONE;
    }

    const char* zoneShortCode(const char* zoneId, uint16_t& outColor) {
        if (!zoneId) { outColor = 0x528A; return "T09"; }
        if (strcmp(zoneId, "old_tenement") == 0)     { outColor = 0x6A86; return "K01"; }
        if (strcmp(zoneId, "abandoned_market") == 0) { outColor = 0x6325; return "K02"; }
        if (strcmp(zoneId, "field_hospital") == 0)   { outColor = 0x91A4; return "K03"; }
        if (strcmp(zoneId, "power_substation") == 0) { outColor = 0xA383; return "K04"; }
        if (strcmp(zoneId, "flooded_metro") == 0)    { outColor = 0x2B49; return "K05"; }
        if (strcmp(zoneId, "container_port") == 0)   { outColor = 0x42A8; return "K06"; }
        if (strcmp(zoneId, "research_lab") == 0)     { outColor = 0x5249; return "K07"; }
        if (strcmp(zoneId, "broadcast_tower") == 0)  { outColor = 0x89E4; return "K08"; }
        outColor = 0x528A;
        return "T09";
    }
}

GameApp::GameApp(SettingsManager& settings, WiFiManager& wifi, HapticManager& haptic)
    : settings_(settings), wifi_(wifi), haptic_(haptic) {}

void GameApp::begin() {
    mutex_ = xSemaphoreCreateMutex();
    loadFromNvs();

    if (settings_.get().gameToken[0] == '\0') {
        netState_ = GameNetState::NO_CONFIG;
    } else if (!wifi_.isConnected()) {
        netState_ = GameNetState::OFFLINE;
    }

    stopRequested_ = false;
    xTaskCreatePinnedToCore(gameTaskEntry, "game_task", 12288, this, 1, &taskHandle_, 0);
}

void GameApp::loadFromNvs() {
    LittleFS.begin(true);

    File fsSnap = LittleFS.open(SNAP_FS_PATH, FILE_READ);
    if (fsSnap) {
        if (fsSnap.size() == sizeof(GameSnapshot)) {
            GameSnapshot tmp;
            if (fsSnap.read(reinterpret_cast<uint8_t*>(&tmp), sizeof(tmp)) == sizeof(tmp) &&
                tmp.magic == GameSnapshot::MAGIC && tmp.version == GameSnapshot::VERSION) {
                snap_ = tmp;
            }
        }
        fsSnap.close();
    }

    File fsObx = LittleFS.open(OUTBOX_FS_PATH, FILE_READ);
    if (fsObx) {
        if (fsObx.size() == sizeof(GameOutboxStore)) {
            GameOutboxStore tmp;
            if (fsObx.read(reinterpret_cast<uint8_t*>(&tmp), sizeof(tmp)) == sizeof(tmp) &&
                tmp.magic == GameOutboxStore::MAGIC && tmp.version == GameOutboxStore::VERSION &&
                tmp.count <= GameOutboxStore::MAX_ITEMS) {
                outbox_ = tmp;
            }
        }
        fsObx.close();
    }

    // Reclaim tiny NVS partition space if an earlier build created rc_game
    Preferences prefs;
    if (prefs.begin(GAME_NVS_NS, false)) {
        prefs.clear();
        prefs.end();
    }
}

void GameApp::saveSnapshotToNvs() {
    GameSnapshot copy;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    copy = snap_;
    xSemaphoreGive(mutex_);

    File f = LittleFS.open(SNAP_FS_PATH, FILE_WRITE);
    if (!f) return;
    f.write(reinterpret_cast<const uint8_t*>(&copy), sizeof(copy));
    f.close();
}

void GameApp::saveOutboxToNvs() {
    GameOutboxStore copy;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    copy = outbox_;
    xSemaphoreGive(mutex_);

    File f = LittleFS.open(OUTBOX_FS_PATH, FILE_WRITE);
    if (!f) return;
    f.write(reinterpret_cast<const uint8_t*>(&copy), sizeof(copy));
    f.close();
}

void GameApp::onConfigUpdated() {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    if (settings_.get().gameToken[0] == '\0') {
        netState_ = GameNetState::NO_CONFIG;
        copyStr(netError_, sizeof(netError_), "Chưa cài Token");
    } else {
        netState_ = GameNetState::IDLE;
        netError_[0] = '\0';
        lastFailedSyncMs_ = 0;
        syncRequested_ = true;
    }
    xSemaphoreGive(mutex_);
    dataChanged_ = true;
    notifyTask();
}

void GameApp::requestSync() {
    if (settings_.get().gameToken[0] == '\0') {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        netState_ = GameNetState::NO_CONFIG;
        copyStr(netError_, sizeof(netError_), "Chưa có Device Token");
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        return;
    }
    lastFailedSyncMs_ = 0;
    syncRequested_ = true;
    notifyTask();
}

void GameApp::notifyTask() {
    if (taskHandle_) {
        xTaskNotifyGive(taskHandle_);
    }
}

void GameApp::clearOutbox() {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    outbox_.count = 0;
    xSemaphoreGive(mutex_);
    saveOutboxToNvs();
    dataChanged_ = true;
    Serial.println("[GAME] Cleared NVS outbox.");
}

void GameApp::prepareForDeepSleep(uint32_t timeoutMs) {
    stopRequested_ = true;
    notifyTask();
    uint32_t t0 = millis();
    while (busy_ && (millis() - t0) < timeoutMs) {
        delay(20);
    }
    saveOutboxToNvs();
    if (snap_.valid) {
        saveSnapshotToNvs();
    }
}

bool GameApp::isBusy() const {
    return busy_;
}

bool GameApp::consumeDataChanged() {
    if (!dataChanged_) return false;
    dataChanged_ = false;
    return true;
}

bool GameApp::consumeHaptic(GameHapticType& out) {
    GameHapticType h = pendingHaptic_;
    if (h == GameHapticType::NONE) return false;
    pendingHaptic_ = GameHapticType::NONE;
    out = h;
    return true;
}

bool GameApp::hasAlert() const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    bool alert = snap_.valid && (snap_.alertPriority != GameAlertPriority::NONE);
    uint8_t q = outbox_.count;
    xSemaphoreGive(mutex_);
    return alert || q > 0;
}

GameArtId GameApp::activeArtId() const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    GameSnapshot s = snap_;
    xSemaphoreGive(mutex_);

    if (!s.valid) return GameArtId::STATION_09;
    if (s.alertPriority == GameAlertPriority::EVENT || s.alertPriority == GameAlertPriority::CRISIS) {
        return GameArtId::RADIO_SIGNAL;
    }
    if (s.hasExp) {
        return GameArt::idForZone(s.zoneId);
    }
    return GameArtId::STATION_09;
}

const char* GameApp::summarySubtitle(char* buf, size_t len) const {
    if (!buf || len == 0) return "";
    const AppSettings& cfg = settings_.get();
    if (cfg.gameToken[0] == '\0') {
        snprintf(buf, len, "Cần nạp Token (Serial)");
        return buf;
    }

    xSemaphoreTake(mutex_, portMAX_DELAY);
    GameSnapshot s = snap_;
    uint8_t q = outbox_.count;
    xSemaphoreGive(mutex_);

    bool online = wifi_.isConnected();
    if (!s.valid) {
        snprintf(buf, len, online ? "Nhấn để đồng bộ Trạm 09" : "Mất sóng · Chưa có dữ liệu");
        return buf;
    }
    if (q > 0 && !online) {
        snprintf(buf, len, "Chờ mạng (%u lệnh) · %s", static_cast<unsigned>(q), s.syncHm);
        return buf;
    }
    if (s.alertPriority == GameAlertPriority::CRISIS) {
        snprintf(buf, len, "KHẨN: Sự cố căn cứ!");
        return buf;
    }
    if (s.alertPriority == GameAlertPriority::EVENT) {
        snprintf(buf, len, "ĐIỆN KHẨN: Chờ chỉ thị");
        return buf;
    }
    if (s.alertPriority == GameAlertPriority::CLAIM) {
        snprintf(buf, len, "Đã về cửa · Nhấn nhận đồ");
        return buf;
    }
    if (s.hasExp) {
        if (online && syncedThisSession_) {
            snprintf(buf, len, "%s %u%%", s.zoneName, static_cast<unsigned>(s.pct));
        } else {
            snprintf(buf, len, "[%s] %s %u%%", s.syncHm, s.zoneName, static_cast<unsigned>(s.pct));
        }
        return buf;
    }
    snprintf(buf, len, "N%d L%d Đ%d · %s", s.water, s.food, s.power, online ? "Online" : s.syncHm);
    return buf;
}

void GameApp::printStatus() const {
    const AppSettings& cfg = settings_.get();
    xSemaphoreTake(mutex_, portMAX_DELAY);
    GameSnapshot s = snap_;
    uint8_t q = outbox_.count;
    GameNetState st = netState_;
    char err[48];
    copyStr(err, sizeof(err), netError_);
    xSemaphoreGive(mutex_);

    const char* stName = "IDLE";
    switch (st) {
        case GameNetState::NO_CONFIG: stName = "NO_CONFIG"; break;
        case GameNetState::OFFLINE:   stName = "OFFLINE";   break;
        case GameNetState::SYNCING:   stName = "SYNCING";   break;
        case GameNetState::READY:     stName = "READY";     break;
        case GameNetState::ERROR:     stName = "ERROR";     break;
        default: break;
    }

    Serial.printf("[GAME] Net=%s URL='%s' Token=%s Valid=%d Rev=%lu Sync=%s Outbox=%u Err='%s'\n",
                  stName,
                  cfg.gameUrl[0] ? cfg.gameUrl : "(unset)",
                  cfg.gameToken[0] ? "SET (masked)" : "UNSET",
                  s.valid ? 1 : 0,
                  static_cast<unsigned long>(s.rev),
                  s.syncHm,
                  static_cast<unsigned>(q),
                  err);
    if (s.valid) {
        Serial.printf("       Base: W=%d F=%d P=%d Def=%d Hib=%d | Scav=%s | Exp=%s (%s %u%%)\n",
                      s.water, s.food, s.power, s.defense, s.hibernating ? 1 : 0,
                      s.hasScav ? s.scavName : "NONE",
                      s.hasExp ? s.zoneName : "NONE",
                      s.hasExp ? s.phase : "-",
                      static_cast<unsigned>(s.pct));
    }
}

void GameApp::setToast(const char* msg, uint32_t nowMs) {
    copyStr(toastMsg_, sizeof(toastMsg_), msg);
    toastUntilMs_ = nowMs + 2600UL;
}

void GameApp::enter(uint32_t nowMs) {
    active_ = true;
    lastTickSecMs_ = nowMs;
    toastMsg_[0] = '\0';

    xSemaphoreTake(mutex_, portMAX_DELAY);
    bool hasEv = snap_.valid && snap_.hasEvent;
    xSemaphoreGive(mutex_);

    view_ = hasEv ? GameView::EVENT : GameView::HUD;
    eventCursor_ = 0;
    actionIdx_ = 0;
    actionScroll_ = 0;
    gearIdx_ = 0;
    gearScroll_ = 0;
    inboxScroll_ = 0;

    if (wifi_.isConnected() && settings_.get().gameToken[0] != '\0') {
        if (!syncedThisSession_ || (nowMs - lastSyncMs_) > 20000UL) {
            requestSync();
        }
    }
}

void GameApp::exit() {
    active_ = false;
}

void GameApp::stepView(int dir) {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    bool hasEv = snap_.valid && snap_.hasEvent;
    xSemaphoreGive(mutex_);

    const GameView orderWithEv[5]   = {GameView::HUD, GameView::EVENT, GameView::ACTIONS, GameView::GEAR, GameView::INBOX};
    const GameView orderNoEv[4]     = {GameView::HUD, GameView::ACTIONS, GameView::GEAR, GameView::INBOX};
    const GameView* list = hasEv ? orderWithEv : orderNoEv;
    int count = hasEv ? 5 : 4;

    int cur = 0;
    for (int i = 0; i < count; ++i) {
        if (list[i] == view_) { cur = i; break; }
    }
    int next = (cur + dir + count) % count;
    view_ = list[next];
    eventCursor_ = 0;
    actionIdx_ = 0;
    actionScroll_ = 0;
    gearIdx_ = 0;
    gearScroll_ = 0;
    inboxScroll_ = 0;
}

bool GameApp::enqueueCommand(const char* commandType, const char* payloadJson, const char* label) {
    bool added = false;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    if (outbox_.count < GameOutboxStore::MAX_ITEMS) {
        GameOutboxEntry& e = outbox_.items[outbox_.count++];
        uint32_t seq = outbox_.nextSeq++;
        snprintf(e.idempotencyKey, sizeof(e.idempotencyKey), "esp-%lu-%lu",
                 static_cast<unsigned long>(seq), static_cast<unsigned long>(esp_random() & 0xFFFFUL));
        e.clientSeq = seq;
        copyStr(e.commandType, sizeof(e.commandType), commandType);
        copyStr(e.payloadJson, sizeof(e.payloadJson), (payloadJson && payloadJson[0]) ? payloadJson : "{}");
        copyStr(e.label, sizeof(e.label), label);
        added = true;
    }
    xSemaphoreGive(mutex_);

    if (added) {
        saveOutboxToNvs();
        dataChanged_ = true;
    }
    return added;
}

bool GameApp::handleInput(InputEvent ev, uint32_t nowMs) {
    if (ev == InputEvent::NONE) return true;

    if (view_ == GameView::HUD) {
        if (ev == InputEvent::ROTATE_RIGHT) {
            stepView(+1);
            haptic_.click();
        } else if (ev == InputEvent::ROTATE_LEFT) {
            stepView(-1);
            haptic_.click();
        } else if (ev == InputEvent::PRESS) {
            xSemaphoreTake(mutex_, portMAX_DELAY);
            bool hasEv = snap_.valid && snap_.hasEvent;
            bool valid = snap_.valid;
            xSemaphoreGive(mutex_);

            if (hasEv) {
                view_ = GameView::EVENT;
                eventCursor_ = 0;
                haptic_.confirm();
            } else if (!valid && wifi_.isConnected() && settings_.get().gameToken[0] != '\0') {
                requestSync();
                setToast("Đang đồng bộ...", nowMs);
                haptic_.confirm();
            } else {
                view_ = GameView::ACTIONS;
                actionIdx_ = 0;
                actionScroll_ = 0;
                haptic_.confirm();
            }
        } else if (ev == InputEvent::LONG_PRESS) {
            return false; // Exit GAME_PLAY to APP_GAME carousel
        }
        return true;
    }

    if (ev == InputEvent::LONG_PRESS) {
        view_ = GameView::HUD;
        haptic_.click();
        return true;
    }

    if (view_ == GameView::EVENT) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        GameSnapshot s = snap_;
        xSemaphoreGive(mutex_);

        if (!s.hasEvent) {
            view_ = GameView::HUD;
            return true;
        }
        int totalSlots = static_cast<int>(s.pageCount) + static_cast<int>(s.choiceCount);
        if (totalSlots <= 0) totalSlots = 1;

        if (ev == InputEvent::ROTATE_RIGHT) {
            eventCursor_ = static_cast<int8_t>((eventCursor_ + 1) % totalSlots);
            haptic_.click();
        } else if (ev == InputEvent::ROTATE_LEFT) {
            eventCursor_ = static_cast<int8_t>((eventCursor_ - 1 + totalSlots) % totalSlots);
            haptic_.click();
        } else if (ev == InputEvent::PRESS) {
            if (eventCursor_ < static_cast<int8_t>(s.pageCount)) {
                eventCursor_++;
                haptic_.click();
            } else {
                int cIdx = eventCursor_ - static_cast<int>(s.pageCount);
                if (cIdx >= 0 && cIdx < static_cast<int>(s.choiceCount)) {
                    char payload[96];
                    snprintf(payload, sizeof(payload), "{\"expedition_id\":\"%s\",\"choice_id\":\"%s\"}",
                             s.expId, s.choices[cIdx].id);
                    if (enqueueCommand("REPLY_EVENT", payload, s.choices[cIdx].label)) {
                        haptic_.confirm();
                        if (wifi_.isConnected() && settings_.get().gameToken[0] != '\0') {
                            requestSync();
                            setToast("Đang gửi chỉ thị...", nowMs);
                        } else {
                            setToast("Đã lưu chờ Wi-Fi", nowMs);
                        }
                        view_ = GameView::HUD;
                    } else {
                        setToast("Hàng đợi đầy (6)", nowMs);
                        haptic_.click();
                    }
                }
            }
        }
        return true;
    }

    if (view_ == GameView::ACTIONS) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        GameSnapshot s = snap_;
        xSemaphoreGive(mutex_);

        int total = 1 + static_cast<int>(s.actionCount);
        if (ev == InputEvent::ROTATE_RIGHT) {
            if (total > 1) actionIdx_ = static_cast<int8_t>((actionIdx_ + 1) % total);
            haptic_.click();
        } else if (ev == InputEvent::ROTATE_LEFT) {
            if (total > 1) actionIdx_ = static_cast<int8_t>((actionIdx_ - 1 + total) % total);
            haptic_.click();
        } else if (ev == InputEvent::PRESS) {
            if (actionIdx_ == 0) {
                if (!wifi_.isConnected()) {
                    setToast("Cần bật Wi-Fi để sync", nowMs);
                    haptic_.click();
                } else if (settings_.get().gameToken[0] == '\0') {
                    setToast("Chưa cài Device Token", nowMs);
                    haptic_.click();
                } else {
                    requestSync();
                    setToast("Đang đồng bộ...", nowMs);
                    haptic_.confirm();
                }
            } else {
                int idx = actionIdx_ - 1;
                if (idx >= 0 && idx < static_cast<int>(s.actionCount)) {
                    const GameActionItem& act = s.actions[idx];
                    if (strcmp(act.cmd, "REPLY_EVENT") == 0 && s.hasEvent) {
                        view_ = GameView::EVENT;
                        eventCursor_ = 0;
                        haptic_.confirm();
                    } else if (act.onlineOnly && !wifi_.isConnected()) {
                        setToast("Lệnh này cần Wi-Fi", nowMs);
                        haptic_.click();
                    } else if (settings_.get().gameToken[0] == '\0') {
                        setToast("Chưa cài Device Token", nowMs);
                        haptic_.click();
                    } else {
                        if (enqueueCommand(act.cmd, act.payloadJson, act.label)) {
                            haptic_.confirm();
                            if (wifi_.isConnected()) {
                                requestSync();
                                setToast("Đang gửi lệnh...", nowMs);
                            } else {
                                setToast("Đã lưu chờ Wi-Fi", nowMs);
                            }
                            view_ = GameView::HUD;
                        } else {
                            setToast("Hàng đợi đầy (6)", nowMs);
                            haptic_.click();
                        }
                    }
                }
            }
        }
        if (actionIdx_ < actionScroll_) actionScroll_ = actionIdx_;
        if (actionIdx_ >= actionScroll_ + 4) actionScroll_ = actionIdx_ - 3;
        return true;
    }

    if (view_ == GameView::GEAR) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        GameSnapshot s = snap_;
        xSemaphoreGive(mutex_);

        int total = static_cast<int>(s.gearCount);
        if (total <= 0) {
            if (ev == InputEvent::PRESS) {
                view_ = GameView::HUD;
                haptic_.click();
            }
            return true;
        }
        if (ev == InputEvent::ROTATE_RIGHT) {
            gearIdx_ = static_cast<int8_t>((gearIdx_ + 1) % total);
            haptic_.click();
        } else if (ev == InputEvent::ROTATE_LEFT) {
            gearIdx_ = static_cast<int8_t>((gearIdx_ - 1 + total) % total);
            haptic_.click();
        } else if (ev == InputEvent::PRESS) {
            const GameGearItem& g = s.gear[gearIdx_];
            if (g.eq) {
                setToast("Món này đang trang bị", nowMs);
                haptic_.click();
            } else {
                char payload[96];
                snprintf(payload, sizeof(payload), "{\"gear_id\":\"%s\"}", g.id);
                if (enqueueCommand("EQUIP_GEAR", payload, g.name)) {
                    haptic_.confirm();
                    if (wifi_.isConnected() && settings_.get().gameToken[0] != '\0') {
                        requestSync();
                        setToast("Đang mặc trang bị...", nowMs);
                    } else {
                        setToast("Đã lưu chờ Wi-Fi", nowMs);
                    }
                } else {
                    setToast("Hàng đợi đầy (6)", nowMs);
                    haptic_.click();
                }
            }
        }
        if (gearIdx_ < gearScroll_) gearScroll_ = gearIdx_;
        if (gearIdx_ >= gearScroll_ + 4) gearScroll_ = gearIdx_ - 3;
        return true;
    }

    if (view_ == GameView::INBOX) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        uint8_t cnt = snap_.inboxCount;
        xSemaphoreGive(mutex_);
        int maxScroll = (cnt > 2) ? static_cast<int>(cnt - 2) : 0;

        if (ev == InputEvent::ROTATE_RIGHT && inboxScroll_ < maxScroll) {
            inboxScroll_++;
            haptic_.click();
        } else if (ev == InputEvent::ROTATE_LEFT && inboxScroll_ > 0) {
            inboxScroll_--;
            haptic_.click();
        } else if (ev == InputEvent::PRESS) {
            if (wifi_.isConnected() && settings_.get().gameToken[0] != '\0') {
                requestSync();
                setToast("Đang làm mới...", nowMs);
                haptic_.confirm();
            } else {
                view_ = GameView::HUD;
                haptic_.click();
            }
        }
        return true;
    }

    return true;
}

bool GameApp::updateActive(uint32_t nowMs) {
    bool redraw = false;

    if (toastMsg_[0] != '\0' && static_cast<int32_t>(nowMs - toastUntilMs_) >= 0) {
        toastMsg_[0] = '\0';
        redraw = true;
    }

    // Honest offline rule: ONLY tick live countdown while Wi-Fi is connected & freshly synced!
    if ((nowMs - lastTickSecMs_) >= 1000UL) {
        lastTickSecMs_ = nowMs;
        if (wifi_.isConnected() && syncedThisSession_) {
            bool hitZero = false;
            xSemaphoreTake(mutex_, portMAX_DELAY);
            if (snap_.valid && snap_.hasExp && snap_.etaSec > 0 &&
                strcmp(snap_.phase, "WAITING_ORDER") != 0 &&
                strcmp(snap_.phase, "ARRIVED_WAIT_CLAIM") != 0) {
                snap_.etaSec--;
                if (snap_.etaSec == 0) hitZero = true;
                redraw = true;
            }
            xSemaphoreGive(mutex_);
            if (hitZero) {
                requestSync();
            }
        }
    }

    return redraw;
}

void GameApp::taskLoop() {
    uint32_t lastPeriodicMs = 0;
    while (!stopRequested_) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(5000));
        if (stopRequested_) break;

        uint32_t now = millis();
        const AppSettings& cfg = settings_.get();
        if (cfg.gameToken[0] == '\0' || cfg.gameUrl[0] == '\0') {
            xSemaphoreTake(mutex_, portMAX_DELAY);
            netState_ = GameNetState::NO_CONFIG;
            xSemaphoreGive(mutex_);
            syncRequested_ = false;
            continue;
        }

        if (!wifi_.isConnected()) {
            xSemaphoreTake(mutex_, portMAX_DELAY);
            netState_ = GameNetState::OFFLINE;
            xSemaphoreGive(mutex_);
            syncedThisSession_ = false;
            continue;
        }

        xSemaphoreTake(mutex_, portMAX_DELAY);
        size_t obxCount = outbox_.count;
        xSemaphoreGive(mutex_);

        bool periodicDue = active_ && ((now - lastPeriodicMs) >= 90000UL);
        bool retryReady  = (lastFailedSyncMs_ == 0) || ((now - lastFailedSyncMs_) >= 15000UL);
        bool shouldRun   = syncRequested_ || (obxCount > 0 && retryReady) || periodicDue;

        if (!shouldRun) continue;

        syncRequested_ = false;
        lastPeriodicMs = now;
        doHttpSyncOrFetch(obxCount > 0, obxCount);
    }
}

bool GameApp::doHttpSyncOrFetch(bool hasOutbox, size_t sentCount) {
    busy_ = true;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    netState_ = GameNetState::SYNCING;
    char baseUrl[96];
    char token[128];
    copyStr(baseUrl, sizeof(baseUrl), settings_.get().gameUrl);
    copyStr(token, sizeof(token), settings_.get().gameToken);

    String postBody;
    if (hasOutbox) {
        JsonDocument reqDoc;
        reqDoc["device_id"] = DEVICE_ID;
        JsonArray arr = reqDoc["commands"].to<JsonArray>();
        for (size_t i = 0; i < sentCount && i < outbox_.count; ++i) {
            JsonObject cmdObj = arr.add<JsonObject>();
            cmdObj["idempotency_key"] = outbox_.items[i].idempotencyKey;
            cmdObj["client_seq"] = outbox_.items[i].clientSeq;
            cmdObj["command_type"] = outbox_.items[i].commandType;
            JsonDocument pDoc;
            if (deserializeJson(pDoc, outbox_.items[i].payloadJson) == DeserializationError::Ok &&
                pDoc.is<JsonObject>()) {
                cmdObj["payload"] = pDoc.as<JsonObject>();
            } else {
                cmdObj["payload"].to<JsonObject>();
            }
        }
        serializeJson(reqDoc, postBody);
    }
    xSemaphoreGive(mutex_);

    String fullUrl = String(baseUrl) + (hasOutbox ? "/api/v1/esp/sync" : "/api/v1/esp/state");
    bool isHttps = fullUrl.startsWith("https://");

    HTTPClient http;
    std::unique_ptr<WiFiClient> plainClient;
    std::unique_ptr<WiFiClientSecure> tlsClient;
    http.setTimeout(10000);
    http.setReuse(false);

    bool begun = false;
    if (isHttps) {
        static const char* kAlpn[] = {"http/1.1", nullptr};
        tlsClient.reset(new WiFiClientSecure());
        tlsClient->setInsecure();
        tlsClient->setAlpnProtocols(kAlpn);
        tlsClient->setTimeout(10);
        tlsClient->setHandshakeTimeout(12);
        begun = http.begin(*tlsClient, fullUrl);
    } else {
        plainClient.reset(new WiFiClient());
        begun = http.begin(*plainClient, fullUrl);
    }

    if (!begun) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        netState_ = GameNetState::ERROR;
        copyStr(netError_, sizeof(netError_), "URL lỗi");
        xSemaphoreGive(mutex_);
        lastFailedSyncMs_ = millis();
        busy_ = false;
        dataChanged_ = true;
        return false;
    }

    String authHeader = String("Bearer ") + token;
    http.addHeader("Authorization", authHeader);
    http.addHeader("X-Device-Id", DEVICE_ID);
    http.addHeader("X-Device-Type", "ESP32");
    http.addHeader("User-Agent", "Mozilla/5.0");
    http.addHeader("Accept-Encoding", "identity");
    http.addHeader("Connection", "close");
    if (hasOutbox) {
        http.addHeader("Content-Type", "application/json");
    }

    int code = hasOutbox ? http.POST(postBody) : http.GET();
    String respBody = (code == 200) ? http.getString() : String();
    http.end();

    Serial.printf("[GAME] %s -> HTTP %d (%u B)\n",
                  hasOutbox ? "POST /esp/sync" : "GET /esp/state",
                  code, static_cast<unsigned>(respBody.length()));

    if (code == 200 && respBody.length() > 0 && parseStateDoc(respBody.c_str(), hasOutbox)) {
        if (hasOutbox && sentCount > 0) {
            xSemaphoreTake(mutex_, portMAX_DELAY);
            size_t shift = (sentCount < outbox_.count) ? sentCount : outbox_.count;
            for (size_t i = shift; i < outbox_.count; ++i) {
                outbox_.items[i - shift] = outbox_.items[i];
            }
            outbox_.count = static_cast<uint8_t>(outbox_.count - shift);
            xSemaphoreGive(mutex_);
            saveOutboxToNvs();
        }
        saveSnapshotToNvs();
        lastSyncMs_ = millis();
        lastFailedSyncMs_ = 0;
        syncedThisSession_ = true;
        xSemaphoreTake(mutex_, portMAX_DELAY);
        netState_ = GameNetState::READY;
        netError_[0] = '\0';
        xSemaphoreGive(mutex_);
        busy_ = false;
        dataChanged_ = true;
        return true;
    }

    xSemaphoreTake(mutex_, portMAX_DELAY);
    netState_ = GameNetState::ERROR;
    if (code == 401 || code == 403) {
        copyStr(netError_, sizeof(netError_), "Sai Device Token");
    } else if (code > 0) {
        snprintf(netError_, sizeof(netError_), "HTTP %d", code);
    } else {
        snprintf(netError_, sizeof(netError_), "Mất kết nối (%d)", code);
    }
    xSemaphoreGive(mutex_);
    lastFailedSyncMs_ = millis();
    busy_ = false;
    dataChanged_ = true;
    return false;
}

bool GameApp::parseStateDoc(const char* jsonBody, bool isSyncResponse) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, jsonBody);
    if (err) {
        Serial.printf("[GAME] JSON parse failed: %s\n", err.c_str());
        return false;
    }

    JsonVariantConst root = isSyncResponse ? doc["state"].as<JsonVariantConst>() : doc.as<JsonVariantConst>();
    if (root.isNull()) return false;

    GameSnapshot next;
    next.valid = true;
    next.rev = root["rev"] | 0U;
    copyStr(next.syncHm, sizeof(next.syncHm), root["sync_hm"] | "--:--");
    next.alertPriority = parseAlert(root["alert_priority"] | "NONE");
    next.haptic = parseHaptic(root["haptic"] | "NONE");
    copyStr(next.bulletin, sizeof(next.bulletin), root["bulletin"] | "");

    JsonVariantConst base = root["base"];
    next.water = base["water"] | 0;
    next.food = base["food"] | 0;
    next.power = base["power"] | 0;
    next.defense = base["defense"] | 0;
    next.hibernating = base["hibernating"] | false;

    JsonVariantConst scav = root["scav"];
    if (!scav.isNull()) {
        next.hasScav = true;
        copyStr(next.scavName, sizeof(next.scavName), scav["name"] | "");
        copyStr(next.scavBg, sizeof(next.scavBg), scav["bg"] | "");
        copyStr(next.scavStatus, sizeof(next.scavStatus), scav["status"] | "");
        next.hp = scav["hp"] | 0;
        next.stam = scav["stam"] | 0;
        next.rad = scav["rad"] | 0;
        next.mor = scav["mor"] | 0;
    }

    JsonVariantConst exp = root["exp"];
    if (!exp.isNull()) {
        next.hasExp = true;
        copyStr(next.expId, sizeof(next.expId), exp["id"] | "");
        copyStr(next.zoneId, sizeof(next.zoneId), exp["zone_id"] | "");
        copyStr(next.zoneName, sizeof(next.zoneName), exp["zone_name"] | "");
        copyStr(next.phase, sizeof(next.phase), exp["phase"] | "");
        next.etaSec = exp["eta_sec"] | 0;
        next.pct = exp["pct"] | 0;
    }

    JsonVariantConst pev = root["pending_event"];
    if (!pev.isNull()) {
        next.hasEvent = true;
        copyStr(next.evId, sizeof(next.evId), pev["id"] | "");
        copyStr(next.evTitle, sizeof(next.evTitle), pev["title"] | "Sự kiện thực địa");
        JsonArrayConst pages = pev["pages"].as<JsonArrayConst>();
        for (JsonVariantConst p : pages) {
            if (next.pageCount >= 4) break;
            copyStr(next.pages[next.pageCount++], sizeof(next.pages[0]), p.as<const char*>() ? p.as<const char*>() : "");
        }
        JsonArrayConst choices = pev["choices"].as<JsonArrayConst>();
        for (JsonVariantConst c : choices) {
            if (next.choiceCount >= 3) break;
            GameEventChoice& dst = next.choices[next.choiceCount++];
            copyStr(dst.id, sizeof(dst.id), c["id"] | "");
            copyStr(dst.label, sizeof(dst.label), c["label"] | "");
        }
    }

    JsonArrayConst inbox = root["inbox"].as<JsonArrayConst>();
    for (JsonVariantConst line : inbox) {
        if (next.inboxCount >= 5) break;
        copyStr(next.inbox[next.inboxCount++], sizeof(next.inbox[0]), line.as<const char*>() ? line.as<const char*>() : "");
    }

    JsonArrayConst acts = root["actions"].as<JsonArrayConst>();
    for (JsonVariantConst a : acts) {
        if (next.actionCount >= 8) break;
        GameActionItem& dst = next.actions[next.actionCount++];
        copyStr(dst.cmd, sizeof(dst.cmd), a["cmd"] | "");
        copyStr(dst.label, sizeof(dst.label), a["label"] | dst.cmd);
        dst.onlineOnly = a["online_only"] | false;
        if (!a["payload"].isNull()) {
            String pj;
            serializeJson(a["payload"], pj);
            copyStr(dst.payloadJson, sizeof(dst.payloadJson), pj.c_str());
        } else {
            copyStr(dst.payloadJson, sizeof(dst.payloadJson), "{}");
        }
    }

    JsonArrayConst gears = root["cache"]["gear"].as<JsonArrayConst>();
    for (JsonVariantConst g : gears) {
        if (next.gearCount >= 6) break;
        GameGearItem& dst = next.gear[next.gearCount++];
        copyStr(dst.id, sizeof(dst.id), g["id"] | "");
        copyStr(dst.name, sizeof(dst.name), g["name"] | "");
        copyStr(dst.slot, sizeof(dst.slot), g["slot"] | "");
        dst.dur = g["dur"] | 0;
        dst.maxDur = g["max"] | 0;
        dst.eq = g["eq"] | false;
        copyStr(dst.stats, sizeof(dst.stats), g["stats"] | "");
    }

    xSemaphoreTake(mutex_, portMAX_DELAY);
    bool alertEscalated = (!snap_.valid || snap_.alertPriority != next.alertPriority) &&
                          (next.alertPriority != GameAlertPriority::NONE);
    snap_ = next;
    xSemaphoreGive(mutex_);

    if (next.haptic != GameHapticType::NONE) {
        pendingHaptic_ = next.haptic;
    } else if (alertEscalated) {
        pendingHaptic_ = (next.alertPriority == GameAlertPriority::CRISIS) ? GameHapticType::DANGER : GameHapticType::ALERT;
    }

    return true;
}

// ==================== RENDERER (240x135 Sepia Parchment) ====================

void GameApp::drawTopBar(TFT_eSprite& s, const char* title, const char* syncHm, bool online, uint8_t qCount) {
    s.fillRect(0, 0, 240, 20, COL_BAR);
    s.drawFastHLine(0, 20, 240, COL_AMBER);

    s.setTextDatum(ML_DATUM);
    s.setTextColor(COL_PAPER, COL_BAR, false);
    s.drawString(title, 6, 10);

    char right[28];
    if (qCount > 0) {
        snprintf(right, sizeof(right), "%s · Q%u", online ? "LIVE" : syncHm, static_cast<unsigned>(qCount));
    } else if (online && syncedThisSession_) {
        snprintf(right, sizeof(right), "ONLINE %s", syncHm);
    } else if (online) {
        snprintf(right, sizeof(right), "CHỜ ĐỒNG BỘ");
    } else {
        snprintf(right, sizeof(right), "MẤT SÓNG %s", syncHm);
    }
    s.setTextDatum(MR_DATUM);
    uint16_t rCol = (qCount > 0) ? 0xFD80 : (online ? 0xAEEB : 0xDEBA);
    s.setTextColor(rCol, COL_BAR, false);
    s.drawString(right, 234, 10);
}

void GameApp::drawArtBadge(TFT_eSprite& s, int x, int y, int w, int h, const GameSnapshot& snap) {
    uint16_t bgCol = 0x528A;
    const char* code = "T09";
    GameArtId artId = GameArtId::STATION_09;

    if (snap.hasExp) {
        code = zoneShortCode(snap.zoneId, bgCol);
        artId = GameArt::idForZone(snap.zoneId);
    }
    if (snap.alertPriority == GameAlertPriority::EVENT || snap.alertPriority == GameAlertPriority::CRISIS) {
        bgCol = COL_RED;
        code = (snap.alertPriority == GameAlertPriority::CRISIS) ? "KHẨN" : "SOS";
        artId = GameArtId::RADIO_SIGNAL;
    } else if (snap.hibernating && !snap.hasExp) {
        code = "NGỦ";
    }

    s.fillRoundRect(x, y, w, h, 4, COL_CARD);
    s.drawRoundRect(x, y, w, h, 4, COL_BORDER);
    GameArt::blitArt(s, artId, x + 2, y + 2, 0, 0, GameArt::ART_W, GameArt::ART_H);

    // Compact corner tag so quick scanning works without covering the illustration
    s.fillRoundRect(x + 2, y + h - 14, 30, 12, 2, COL_BAR);
    s.drawFastHLine(x + 2, y + h - 14, 30, bgCol);
    s.setTextDatum(MC_DATUM);
    s.setTextColor(COL_PAPER, COL_BAR, false);
    s.drawString(code, x + 17, y + h - 8);
}

void GameApp::drawHud(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount) {
    drawTopBar(s, "TRẠM 09 · HỒ SƠ", snap.syncHm, online, qCount);

    if (settings_.get().gameToken[0] == '\0') {
        s.fillRoundRect(10, 30, 220, 74, 5, COL_CARD);
        s.drawRoundRect(10, 30, 220, 74, 5, COL_BORDER);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(COL_RED, COL_CARD, false);
        s.drawString("Chưa cấu hình Device Token", 120, 48);
        s.setTextColor(COL_INK, COL_CARD, false);
        s.drawString("1. Tạo token tại Web Tab 05", 120, 68);
        s.drawString("2. Serial: game set_token <tk>", 120, 86);
        s.setTextColor(COL_MUTED, COL_PAPER, false);
        s.drawString("Giữ nút để thoát", 120, 122);
        return;
    }

    if (!snap.valid) {
        s.fillRoundRect(10, 30, 220, 74, 5, COL_CARD);
        s.drawRoundRect(10, 30, 220, 74, 5, COL_BORDER);
        s.setTextDatum(MC_DATUM);
        s.setTextColor(COL_INK, COL_CARD, false);
        s.drawString(busy_ ? "Đang kết nối t09..." : (netError_[0] ? netError_ : "Chưa có dữ liệu Trạm 09"), 120, 56);
        s.setTextColor(COL_AMBER, COL_CARD, false);
        s.drawString(online ? "Nhấn để đồng bộ ngay" : "Bật Wi-Fi để tải trạng thái", 120, 80);
        s.setTextColor(COL_MUTED, COL_PAPER, false);
        s.drawString("Giữ nút để thoát", 120, 122);
        return;
    }

    // Left 58x58 Sepia illustration card (framed 62x62)
    drawArtBadge(s, 5, 24, 62, 62, snap);

    // Right info card
    s.fillRoundRect(71, 24, 164, 62, 4, COL_CARD);
    s.drawRoundRect(71, 24, 164, 62, 4, COL_BORDER);

    char line[48];
    s.setTextDatum(TL_DATUM);
    snprintf(line, sizeof(line), "N:%d L:%d Đ:%d Thủ:%d", snap.water, snap.food, snap.power, snap.defense);
    s.setTextColor(COL_INK, COL_CARD, false);
    s.drawString(line, 76, 28);

    if (snap.hasScav) {
        char scName[24];
        truncatePx(s, snap.scavName, 88, scName, sizeof(scName));
        snprintf(line, sizeof(line), "%s · HP %d · TL %d", scName, snap.hp, snap.stam);
        s.setTextColor(snap.hp <= 30 ? COL_RED : COL_MUTED, COL_CARD, false);
        s.drawString(line, 76, 45);
    } else {
        s.setTextColor(COL_RED, COL_CARD, false);
        s.drawString("Chưa có Scavenger trực", 76, 45);
    }

    if (snap.hasExp) {
        char zShort[28];
        truncatePx(s, snap.zoneName, 98, zShort, sizeof(zShort));
        if (strcmp(snap.phase, "WAITING_ORDER") == 0) {
            snprintf(line, sizeof(line), "%s · CHỜ LỆNH", zShort);
            s.setTextColor(COL_RED, COL_CARD, false);
        } else if (strcmp(snap.phase, "ARRIVED_WAIT_CLAIM") == 0) {
            snprintf(line, sizeof(line), "%s · VỀ CỬA", zShort);
            s.setTextColor(COL_GREEN, COL_CARD, false);
        } else if (online && syncedThisSession_) {
            int mins = (snap.etaSec + 59) / 60;
            snprintf(line, sizeof(line), "%s · %u%% (~%dp)", zShort, static_cast<unsigned>(snap.pct), mins);
            s.setTextColor(COL_AMBER, COL_CARD, false);
        } else {
            snprintf(line, sizeof(line), "%s %u%% (%s)", zShort, static_cast<unsigned>(snap.pct), snap.syncHm);
            s.setTextColor(COL_MUTED, COL_CARD, false);
        }
        s.drawString(line, 76, 61);

        // Progress bar
        s.fillRoundRect(76, 76, 152, 5, 2, COL_BAR_TRACK);
        int fillW = (152 * snap.pct) / 100;
        if (fillW > 0) {
            uint16_t barCol = (strcmp(snap.phase, "WAITING_ORDER") == 0) ? COL_RED : COL_AMBER;
            s.fillRoundRect(76, 76, fillW, 5, 2, barCol);
        }
    } else {
        s.setTextColor(snap.hibernating ? COL_AMBER : COL_GREEN, COL_CARD, false);
        s.drawString(snap.hibernating ? "Ngủ đông: Đang sạc bù" : "Trực tại Trạm 09 · Sẵn sàng", 76, 65);
    }

    // Bottom bulletin / toast strip
    s.fillRoundRect(6, 91, 228, 24, 4, COL_CARD);
    s.drawRoundRect(6, 91, 228, 24, 4, COL_BORDER);
    char bot[56];
    const char* rawBot = (toastMsg_[0] != '\0') ? toastMsg_ : (snap.bulletin[0] ? snap.bulletin : "Xoay xem tab · Nhấn ra lệnh");
    truncatePx(s, rawBot, 218, bot, sizeof(bot));
    s.setTextDatum(ML_DATUM);
    s.setTextColor(toastMsg_[0] != '\0' ? COL_RED : COL_INK, COL_CARD, false);
    s.drawString(bot, 11, 103);

    // Footer hint + sub-view hint
    s.setTextDatum(MC_DATUM);
    s.setTextColor(COL_MUTED, COL_PAPER, false);
    s.drawString(snap.hasEvent ? "Xoay: Tab · Nhấn: Trả lời bộ đàm" : "Xoay: Tab · Nhấn: Lệnh · Giữ: Thoát", 120, 125);
}

void GameApp::drawEvent(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount) {
    drawTopBar(s, "BỘ ĐÀM KHẨN", snap.syncHm, online, qCount);
    if (!snap.hasEvent) {
        s.setTextDatum(MC_DATUM);
        s.setTextColor(COL_MUTED, COL_PAPER, false);
        s.drawString("Không có sự kiện chờ", 120, 72);
        return;
    }

    char titleBuf[44];
    truncatePx(s, snap.evTitle, 224, titleBuf, sizeof(titleBuf));
    s.setTextDatum(TL_DATUM);
    s.setTextColor(COL_RED, COL_PAPER, false);
    s.drawString(titleBuf, 8, 23);

    if (eventCursor_ < static_cast<int8_t>(snap.pageCount)) {
        s.fillRoundRect(6, 40, 228, 72, 4, COL_CARD);
        s.drawRoundRect(6, 40, 228, 72, 4, COL_BORDER);

        char lines[4][56];
        int nLines = wrapLines(s, snap.pages[eventCursor_], 216, lines, 4);
        s.setTextColor(COL_INK, COL_CARD, false);
        for (int i = 0; i < nLines; ++i) {
            s.drawString(lines[i], 11, 44 + i * 16);
        }
        char hint[40];
        snprintf(hint, sizeof(hint), "Trang %d/%u · Xoay/Nhấn tiếp",
                 eventCursor_ + 1, static_cast<unsigned>(snap.pageCount));
        s.setTextDatum(MC_DATUM);
        s.setTextColor(COL_MUTED, COL_PAPER, false);
        s.drawString(hint, 120, 124);
    } else {
        int selChoice = eventCursor_ - static_cast<int>(snap.pageCount);
        for (int i = 0; i < static_cast<int>(snap.choiceCount) && i < 3; ++i) {
            int y = 41 + i * 24;
            bool sel = (i == selChoice);
            s.fillRoundRect(8, y, 224, 21, 4, sel ? COL_SEL_BG : COL_CARD);
            s.drawRoundRect(8, y, 224, 21, 4, sel ? COL_AMBER : COL_BORDER);
            char chBuf[40];
            truncatePx(s, snap.choices[i].label, 206, chBuf, sizeof(chBuf));
            s.setTextDatum(ML_DATUM);
            s.setTextColor(COL_INK, sel ? COL_SEL_BG : COL_CARD, false);
            s.drawString(chBuf, 14, y + 10);
        }
        s.setTextDatum(MC_DATUM);
        s.setTextColor(COL_MUTED, COL_PAPER, false);
        s.drawString("Nhấn chọn · Giữ quay lại", 120, 124);
    }
}

void GameApp::drawActions(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount) {
    drawTopBar(s, "CHỈ THỊ TRẠM 09", snap.syncHm, online, qCount);
    int total = 1 + static_cast<int>(snap.actionCount);

    for (int row = 0; row < 4; ++row) {
        int idx = actionScroll_ + row;
        if (idx >= total) break;
        int y = 24 + row * 24;
        bool sel = (idx == actionIdx_);
        uint16_t bg = sel ? COL_SEL_BG : COL_CARD;
        s.fillRoundRect(6, y, 228, 22, 4, bg);
        s.drawRoundRect(6, y, 228, 22, 4, sel ? COL_AMBER : COL_BORDER);

        char lbl[44];
        bool lockedOffline = false;
        if (idx == 0) {
            if (qCount > 0) {
                snprintf(lbl, sizeof(lbl), "Đồng bộ ngay (%u lệnh)", static_cast<unsigned>(qCount));
            } else {
                snprintf(lbl, sizeof(lbl), "Đồng bộ dữ liệu ngay");
            }
        } else {
            const GameActionItem& a = snap.actions[idx - 1];
            lockedOffline = a.onlineOnly && !online;
            truncatePx(s, a.label, 178, lbl, sizeof(lbl));
        }

        s.setTextDatum(ML_DATUM);
        s.setTextColor(lockedOffline ? COL_MUTED : COL_INK, bg, false);
        s.drawString(lbl, 12, y + 11);

        if (idx > 0) {
            const char* tag = snap.actions[idx - 1].onlineOnly ? "WIFI" : "Q-OK";
            s.setTextDatum(MR_DATUM);
            s.setTextColor(lockedOffline ? COL_RED : COL_MUTED, bg, false);
            s.drawString(tag, 228, y + 11);
        }
    }

    s.setTextDatum(MC_DATUM);
    s.setTextColor(toastMsg_[0] ? COL_RED : COL_MUTED, COL_PAPER, false);
    s.drawString(toastMsg_[0] ? toastMsg_ : "Nhấn thực hiện · Giữ về Hồ sơ", 120, 125);
}

void GameApp::drawGear(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount) {
    drawTopBar(s, "TRANG BỊ SCAVENGER", snap.syncHm, online, qCount);
    if (snap.gearCount == 0) {
        s.setTextDatum(MC_DATUM);
        s.setTextColor(COL_MUTED, COL_PAPER, false);
        s.drawString("Kho trang bị trống", 120, 70);
        s.drawString("Giữ nút để quay lại", 120, 122);
        return;
    }

    for (int row = 0; row < 4; ++row) {
        int idx = gearScroll_ + row;
        if (idx >= static_cast<int>(snap.gearCount)) break;
        const GameGearItem& g = snap.gear[idx];
        int y = 24 + row * 24;
        bool sel = (idx == gearIdx_);
        uint16_t bg = sel ? COL_SEL_BG : COL_CARD;
        s.fillRoundRect(6, y, 228, 22, 4, bg);
        s.drawRoundRect(6, y, 228, 22, 4, sel ? COL_AMBER : COL_BORDER);

        char nameBuf[36];
        truncatePx(s, g.name, 138, nameBuf, sizeof(nameBuf));
        s.setTextDatum(ML_DATUM);
        s.setTextColor(COL_INK, bg, false);
        s.drawString(nameBuf, 11, y + 11);

        char stBuf[24];
        snprintf(stBuf, sizeof(stBuf), "%s %d/%d", g.eq ? "[ĐEO]" : "", g.dur, g.maxDur);
        s.setTextDatum(MR_DATUM);
        s.setTextColor(g.eq ? COL_GREEN : COL_MUTED, bg, false);
        s.drawString(stBuf, 229, y + 11);
    }

    s.setTextDatum(MC_DATUM);
    s.setTextColor(toastMsg_[0] ? COL_RED : COL_MUTED, COL_PAPER, false);
    s.drawString(toastMsg_[0] ? toastMsg_ : "Nhấn mặc đồ · Giữ về Hồ sơ", 120, 125);
}

void GameApp::drawInbox(TFT_eSprite& s, const GameSnapshot& snap, bool online, uint8_t qCount) {
    drawTopBar(s, "NHẬT KÝ SỰ KIỆN", snap.syncHm, online, qCount);
    if (snap.inboxCount == 0) {
        s.setTextDatum(MC_DATUM);
        s.setTextColor(COL_MUTED, COL_PAPER, false);
        s.drawString("Chưa có nhật ký mới", 120, 70);
        s.drawString("Giữ nút để quay lại", 120, 122);
        return;
    }

    for (int row = 0; row < 2; ++row) {
        int idx = inboxScroll_ + row;
        if (idx >= static_cast<int>(snap.inboxCount)) break;
        int y = 25 + row * 44;
        s.fillRoundRect(6, y, 228, 40, 4, COL_CARD);
        s.drawRoundRect(6, y, 228, 40, 4, COL_BORDER);

        char lines[2][56];
        int n = wrapLines(s, snap.inbox[idx], 216, lines, 2);
        s.setTextDatum(TL_DATUM);
        s.setTextColor(COL_INK, COL_CARD, false);
        for (int i = 0; i < n; ++i) {
            s.drawString(lines[i], 11, y + 4 + i * 16);
        }
    }

    s.setTextDatum(MC_DATUM);
    s.setTextColor(COL_MUTED, COL_PAPER, false);
    s.drawString("Xoay cuộn · Nhấn sync · Giữ về Hồ sơ", 120, 124);
}

void GameApp::render(TFT_eSprite& s, uint32_t nowMs) {
    (void)nowMs;
    s.fillSprite(COL_PAPER);

    xSemaphoreTake(mutex_, portMAX_DELAY);
    GameSnapshot snapCopy = snap_;
    uint8_t qCount = outbox_.count;
    xSemaphoreGive(mutex_);

    bool online = wifi_.isConnected();
    switch (view_) {
        case GameView::HUD:     drawHud(s, snapCopy, online, qCount);     break;
        case GameView::EVENT:   drawEvent(s, snapCopy, online, qCount);   break;
        case GameView::ACTIONS: drawActions(s, snapCopy, online, qCount); break;
        case GameView::GEAR:    drawGear(s, snapCopy, online, qCount);    break;
        case GameView::INBOX:   drawInbox(s, snapCopy, online, qCount);   break;
    }
}
