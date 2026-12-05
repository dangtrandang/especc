#include "HAManager.h"
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <string.h>

namespace {
    constexpr const char* CACHE_NS  = "ha_cache";
    constexpr const char* CACHE_KEY = "entities_v1";
    constexpr uint32_t    CACHE_MAGIC = 0x48414331; // 'HAC1'

    struct CacheBlob {
        uint32_t magic;
        uint16_t count;
        uint16_t reserved;
        HaEntity items[HAManager::MAX_ENTITIES];
    };

    WebSocketsClient gWs;
    HAManager*       gHaMgr = nullptr;

    void wsEventHandler(WStype_t type, uint8_t* payload, size_t length) {
        if (!gHaMgr) return;
        switch (type) {
            case WStype_CONNECTED:
                gHaMgr->handleWsConnected();
                break;
            case WStype_DISCONNECTED:
                gHaMgr->handleWsDisconnected();
                break;
            case WStype_TEXT:
                gHaMgr->handleWsText(payload, length);
                break;
            default:
                break;
        }
    }

    void haTaskEntry(void* arg) {
        HAManager* mgr = static_cast<HAManager*>(arg);
        for (;;) {
            mgr->taskLoop();
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }

    bool matchSupportedDomain(const char* entityId, HaDomain& outDomain) {
        if (!entityId) return false;
        if (strncmp(entityId, "light.", 6) == 0)  { outDomain = HaDomain::LIGHT;  return true; }
        if (strncmp(entityId, "switch.", 7) == 0) { outDomain = HaDomain::SWITCH; return true; }
        if (strncmp(entityId, "fan.", 4) == 0)    { outDomain = HaDomain::FAN;    return true; }
        if (strncmp(entityId, "cover.", 6) == 0)  { outDomain = HaDomain::COVER;  return true; }
        return false;
    }

    bool isEntityActiveState(const HaEntity& e) {
        if (e.domain == HaDomain::COVER) {
            return (strcmp(e.state, "open") == 0 || strcmp(e.state, "opening") == 0);
        }
        return (strcmp(e.state, "on") == 0);
    }
}

HAManager::HAManager(SettingsManager& settings, WiFiManager& wifi)
    : settings_(settings), wifi_(wifi) {}

void HAManager::begin() {
    gHaMgr = this;
    mutex_ = xSemaphoreCreateMutex();
    loadCacheFromNvs();

    // Run HA network & TLS operations on Core 0 so UI/Clock/Encoder on Core 1 never freeze
    xTaskCreatePinnedToCore(haTaskEntry, "ha_task", 10240, this, 1, &taskHandle_, 0);
}

void HAManager::onConfigUpdated() {
    reqConfig_ = true;
}

void HAManager::requestTest() {
    reqTest_ = true;
}

void HAManager::requestReload() {
    reqReload_ = true;
}

void HAManager::requestToggle(int index) {
    if (index >= 0 && index < MAX_ENTITIES) {
        reqToggleIdx_ = index;
    }
}

HAManager::ParsedUrl HAManager::parseUrl(const char* url) const {
    ParsedUrl out;
    if (!url || url[0] == '\0') return out;

    const char* p = nullptr;
    if (strncmp(url, "https://", 8) == 0) {
        out.isHttps = true;
        out.port = 443;
        p = url + 8;
    } else if (strncmp(url, "http://", 7) == 0) {
        out.isHttps = false;
        out.port = 80;
        p = url + 7;
    } else {
        return out;
    }

    const char* slash = strchr(p, '/');
    size_t hostPortLen = slash ? static_cast<size_t>(slash - p) : strlen(p);
    if (hostPortLen == 0 || hostPortLen >= sizeof(out.host)) return out;

    char hostPort[64];
    memcpy(hostPort, p, hostPortLen);
    hostPort[hostPortLen] = '\0';

    char* colon = strchr(hostPort, ':');
    if (colon) {
        *colon = '\0';
        int portVal = atoi(colon + 1);
        if (portVal <= 0 || portVal > 65535) return out;
        out.port = static_cast<uint16_t>(portVal);
    }

    if (hostPort[0] == '\0') return out;
    strncpy(out.host, hostPort, sizeof(out.host) - 1);
    out.host[sizeof(out.host) - 1] = '\0';
    out.valid = true;
    return out;
}

void HAManager::loadCacheFromNvs() {
    Preferences prefs;
    if (!prefs.begin(CACHE_NS, true)) return;
    size_t len = prefs.getBytesLength(CACHE_KEY);
    if (len == sizeof(CacheBlob)) {
        CacheBlob* blob = static_cast<CacheBlob*>(malloc(sizeof(CacheBlob)));
        if (blob) {
            if (prefs.getBytes(CACHE_KEY, blob, sizeof(CacheBlob)) == sizeof(CacheBlob) &&
                blob->magic == CACHE_MAGIC && blob->count <= MAX_ENTITIES) {
                xSemaphoreTake(mutex_, portMAX_DELAY);
                entityCount_ = blob->count;
                memcpy(entities_, blob->items, sizeof(HaEntity) * entityCount_);
                xSemaphoreGive(mutex_);
                Serial.printf("[HA] Loaded %d cached entities from NVS.\n", entityCount_);
            }
            free(blob);
        }
    }
    prefs.end();
}

void HAManager::saveCacheToNvs() {
    CacheBlob* blob = static_cast<CacheBlob*>(malloc(sizeof(CacheBlob)));
    if (!blob) return;

    blob->magic = CACHE_MAGIC;
    blob->reserved = 0;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    blob->count = static_cast<uint16_t>(entityCount_);
    memcpy(blob->items, entities_, sizeof(HaEntity) * entityCount_);
    xSemaphoreGive(mutex_);

    Preferences prefs;
    if (prefs.begin(CACHE_NS, false)) {
        size_t written = prefs.putBytes(CACHE_KEY, blob, sizeof(CacheBlob));
        prefs.end();
        Serial.printf("[HA] Saved %u entities to NVS cache (%u bytes).\n",
                      blob->count, static_cast<unsigned>(written));
    }
    free(blob);
}

bool HAManager::doRestAuthCheck(const ParsedUrl& u) {
    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/";

    HTTPClient http;
    WiFiClient plainClient;
    WiFiClientSecure tlsClient;

    http.setTimeout(8000);
    http.setReuse(false);

    bool begun = false;
    if (u.isHttps) {
        tlsClient.setInsecure();
        begun = http.begin(tlsClient, fullUrl);
    } else {
        begun = http.begin(plainClient, fullUrl);
    }

    if (!begun) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::INVALID_URL;
        xSemaphoreGive(mutex_);
        return false;
    }

    String authHeader = String("Bearer ") + cfg.haToken;
    http.addHeader("Authorization", authHeader);
    http.addHeader("Content-Type", "application/json");

    IPAddress resolvedIp;
    bool dnsOk = WiFi.hostByName(u.host, resolvedIp);
    Serial.printf("[HA-DBG] host=%s dnsOk=%d ip=%s freeHeap=%lu maxAlloc=%lu\n",
                  u.host, dnsOk, dnsOk ? resolvedIp.toString().c_str() : "0.0.0.0",
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));

    int code = http.GET();
    if (code < 0 && u.isHttps) {
        char tlsErr[128] = "";
        int errCode = tlsClient.lastError(tlsErr, sizeof(tlsErr));
        Serial.printf("[HA-DBG] TLS lastError=%d (%s) httpErr=%s\n",
                      errCode, tlsErr, http.errorToString(code).c_str());
    }
    http.end();

    Serial.printf("[HA] REST GET /api/ -> HTTP %d\n", code);

    xSemaphoreTake(mutex_, portMAX_DELAY);
    if (code == 200) {
        lastError_ = HaError::NONE;
        xSemaphoreGive(mutex_);
        return true;
    } else if (code == 401 || code == 403) {
        state_ = HaState::ERROR;
        lastError_ = HaError::AUTH_FAILED;
    } else if (code < 0) {
        state_ = HaState::ERROR;
        lastError_ = HaError::UNREACHABLE;
    } else {
        state_ = HaState::ERROR;
        lastError_ = HaError::HTTP_ERROR;
    }
    xSemaphoreGive(mutex_);
    dataChanged_ = true;
    return false;
}

bool HAManager::doRestFetchEntities(const ParsedUrl& u) {
    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/states";

    // Temporarily stop WS if free heap is tight before opening a second TLS stream
    bool pausedWs = false;
    if (wsStarted_ && ESP.getFreeHeap() < 75000) {
        stopWebSocket();
        pausedWs = true;
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    HTTPClient http;
    WiFiClient plainClient;
    WiFiClientSecure tlsClient;

    http.setTimeout(12000);
    http.useHTTP10(true); // Critical: disables HTTP/1.1 chunked framing for clean stream parsing
    http.setReuse(false);

    bool begun = false;
    if (u.isHttps) {
        tlsClient.setInsecure();
        begun = http.begin(tlsClient, fullUrl);
    } else {
        begun = http.begin(plainClient, fullUrl);
    }

    if (!begun) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::INVALID_URL;
        xSemaphoreGive(mutex_);
        if (pausedWs) startWebSocket(u);
        return false;
    }

    String authHeader = String("Bearer ") + cfg.haToken;
    http.addHeader("Authorization", authHeader);

    int code = http.GET();
    Serial.printf("[HA] REST GET /api/states -> HTTP %d (freeHeap=%lu)\n",
                  code, static_cast<unsigned long>(ESP.getFreeHeap()));

    if (code != 200) {
        http.end();
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        if (code == 401 || code == 403) lastError_ = HaError::AUTH_FAILED;
        else if (code < 0) lastError_ = HaError::UNREACHABLE;
        else lastError_ = HaError::HTTP_ERROR;
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        if (pausedWs && lastError_ != HaError::AUTH_FAILED) startWebSocket(u);
        return false;
    }

    WiFiClient* stream = http.getStreamPtr();
    JsonDocument filter;
    filter["entity_id"] = true;
    filter["state"] = true;
    filter["attributes"]["friendly_name"] = true;

    HaEntity* tempList = static_cast<HaEntity*>(malloc(sizeof(HaEntity) * MAX_ENTITIES));
    int tempCount = 0;

    if (tempList && stream && stream->find("[")) {
        JsonDocument doc;
        while (http.connected() || stream->available()) {
            // Skip whitespace & commas
            int c = stream->peek();
            uint32_t waitStart = millis();
            while (c < 0 && (http.connected() || stream->available()) && (millis() - waitStart) < 1500) {
                vTaskDelay(pdMS_TO_TICKS(2));
                c = stream->peek();
            }
            if (c < 0) break;
            if (c == ' ' || c == '\r' || c == '\n' || c == '\t' || c == ',') {
                stream->read();
                continue;
            }
            if (c == ']') {
                stream->read();
                break;
            }

            doc.clear();
            DeserializationError err = deserializeJson(doc, *stream, DeserializationOption::Filter(filter));
            if (err) {
                Serial.printf("[HA] Stream JSON parse stopped: %s\n", err.c_str());
                break;
            }

            const char* eid = doc["entity_id"] | "";
            HaDomain dom;
            if (tempCount < MAX_ENTITIES && matchSupportedDomain(eid, dom)) {
                HaEntity& item = tempList[tempCount];
                memset(&item, 0, sizeof(item));
                strncpy(item.entityId, eid, sizeof(item.entityId) - 1);

                const char* fname = doc["attributes"]["friendly_name"] | eid;
                strncpy(item.friendlyName, fname, sizeof(item.friendlyName) - 1);

                const char* st = doc["state"] | "unknown";
                strncpy(item.state, st, sizeof(item.state) - 1);
                item.domain = dom;
                tempCount++;
            }
            vTaskDelay(1); // Yield to Wi-Fi/IDLE tasks
        }
    }

    http.end();

    if (tempList) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        entityCount_ = tempCount;
        if (tempCount > 0) {
            memcpy(entities_, tempList, sizeof(HaEntity) * tempCount);
        }
        state_ = HaState::READY;
        lastError_ = HaError::NONE;
        xSemaphoreGive(mutex_);
        free(tempList);

        Serial.printf("[HA] Loaded %d entities (light/switch/fan/cover).\n", entityCount_);
        for (int i = 0; i < entityCount_; ++i) {
            Serial.printf("  [%d] %s | %s | %s\n",
                          i, entities_[i].entityId, entities_[i].friendlyName, entities_[i].state);
        }
        saveCacheToNvs();
        dataChanged_ = true;
    }

    if (pausedWs) {
        startWebSocket(u);
    }
    return true;
}

bool HAManager::doRestToggleEntity(const ParsedUrl& u, int index) {
    HaEntity target;
    if (!getEntity(index, target)) return false;

    const char* service = nullptr;
    bool active = isEntityActiveState(target);
    if (target.domain == HaDomain::COVER) {
        service = active ? "close_cover" : "open_cover";
    } else {
        service = active ? "turn_off" : "turn_on";
    }

    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/services/" + domainName(target.domain) + "/" + service;
    String body = String("{\"entity_id\":\"") + target.entityId + "\"}";

    bool pausedWs = false;
    if (wsStarted_ && ESP.getFreeHeap() < 70000) {
        stopWebSocket();
        pausedWs = true;
        vTaskDelay(pdMS_TO_TICKS(80));
    }

    HTTPClient http;
    WiFiClient plainClient;
    WiFiClientSecure tlsClient;

    http.setTimeout(8000);
    http.setReuse(false);

    bool begun = false;
    if (u.isHttps) {
        tlsClient.setInsecure();
        begun = http.begin(tlsClient, fullUrl);
    } else {
        begun = http.begin(plainClient, fullUrl);
    }

    if (!begun) {
        if (pausedWs) startWebSocket(u);
        return false;
    }

    String authHeader = String("Bearer ") + cfg.haToken;
    http.addHeader("Authorization", authHeader);
    http.addHeader("Content-Type", "application/json");

    int code = http.POST(body);
    http.end();

    Serial.printf("[HA] Service %s/%s (%s) -> HTTP %d\n",
                  domainName(target.domain), service, target.entityId, code);

    if (code == 200 || code == 201) {
        // Optimistic update (will also be confirmed by WebSocket state_changed)
        xSemaphoreTake(mutex_, portMAX_DELAY);
        if (index < entityCount_ && strcmp(entities_[index].entityId, target.entityId) == 0) {
            const char* nextSt = (target.domain == HaDomain::COVER)
                                     ? (active ? "closed" : "open")
                                     : (active ? "off" : "on");
            strncpy(entities_[index].state, nextSt, sizeof(entities_[index].state) - 1);
        }
        state_ = HaState::READY;
        lastError_ = HaError::NONE;
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
    } else {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        if (code == 401 || code == 403) lastError_ = HaError::AUTH_FAILED;
        else if (code < 0) lastError_ = HaError::UNREACHABLE;
        else lastError_ = HaError::HTTP_ERROR;
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
    }

    if (pausedWs) {
        startWebSocket(u);
    }
    return (code == 200 || code == 201);
}

void HAManager::startWebSocket(const ParsedUrl& u) {
    if (!u.valid || !wifi_.isConnected()) return;
    gWs.onEvent(wsEventHandler);
    gWs.setReconnectInterval(5000);
    gWs.enableHeartbeat(25000, 5000, 2);
    if (u.isHttps) {
        gWs.beginSSL(u.host, u.port, "/api/websocket");
    } else {
        gWs.begin(u.host, u.port, "/api/websocket");
    }
    wsStarted_ = true;
    wsAuthed_ = false;
    Serial.printf("[HA-WS] Connecting %s://%s:%u/api/websocket\n",
                  u.isHttps ? "wss" : "ws", u.host, u.port);
}

void HAManager::stopWebSocket() {
    if (wsStarted_) {
        gWs.disconnect();
        wsStarted_ = false;
        wsAuthed_ = false;
    }
}

void HAManager::handleWsConnected() {
    Serial.println("[HA-WS] Transport connected, waiting for auth_required...");
    dataChanged_ = true;
}

void HAManager::handleWsDisconnected() {
    if (wsAuthed_) {
        Serial.println("[HA-WS] Disconnected (auto-reconnect enabled).");
    }
    wsAuthed_ = false;
    dataChanged_ = true;
}

void HAManager::handleWsText(uint8_t* payload, size_t length) {
    if (!payload || length == 0) return;

    JsonDocument filter;
    filter["type"] = true;
    filter["event"]["event_type"] = true;
    filter["event"]["data"]["entity_id"] = true;
    filter["event"]["data"]["new_state"]["state"] = true;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload, length, DeserializationOption::Filter(filter));
    if (err) return;

    const char* type = doc["type"] | "";
    if (strcmp(type, "auth_required") == 0) {
        // Send auth token without logging it
        String authMsg = String("{\"type\":\"auth\",\"access_token\":\"") + settings_.get().haToken + "\"}";
        gWs.sendTXT(authMsg);
        return;
    }

    if (strcmp(type, "auth_ok") == 0) {
        wsAuthed_ = true;
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::READY;
        lastError_ = HaError::NONE;
        xSemaphoreGive(mutex_);
        gWs.sendTXT("{\"id\":1,\"type\":\"subscribe_events\",\"event_type\":\"state_changed\"}");
        Serial.println("[HA-WS] Authenticated & subscribed to state_changed!");
        dataChanged_ = true;
        return;
    }

    if (strcmp(type, "auth_invalid") == 0) {
        Serial.println("[HA-WS] Auth invalid! Check HA token.");
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::AUTH_FAILED;
        xSemaphoreGive(mutex_);
        stopWebSocket();
        dataChanged_ = true;
        return;
    }

    if (strcmp(type, "event") == 0) {
        const char* eid = doc["event"]["data"]["entity_id"] | "";
        const char* newSt = doc["event"]["data"]["new_state"]["state"] | "";
        if (eid[0] == '\0' || newSt[0] == '\0') return;

        bool matched = false;
        xSemaphoreTake(mutex_, portMAX_DELAY);
        for (int i = 0; i < entityCount_; ++i) {
            if (strcmp(entities_[i].entityId, eid) == 0) {
                if (strcmp(entities_[i].state, newSt) != 0) {
                    strncpy(entities_[i].state, newSt, sizeof(entities_[i].state) - 1);
                    entities_[i].state[sizeof(entities_[i].state) - 1] = '\0';
                    matched = true;
                }
                break;
            }
        }
        xSemaphoreGive(mutex_);

        if (matched) {
            Serial.printf("[HA-WS] State changed: %s -> %s\n", eid, newSt);
            dataChanged_ = true;
            wsUpdated_ = true;
        }
    }
}

void HAManager::taskLoop() {
    bool wifiOk = wifi_.isConnected();

    if (reqConfig_) {
        reqConfig_ = false;
        stopWebSocket();
        xSemaphoreTake(mutex_, portMAX_DELAY);
        lastError_ = HaError::NONE;
        state_ = HaState::IDLE;
        xSemaphoreGive(mutex_);
        if (wifiOk) {
            reqReload_ = true;
        }
    }

    if (!wifiOk) {
        if (prevWifiOk_) {
            stopWebSocket();
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::NO_WIFI;
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
        }
        prevWifiOk_ = false;

        if (reqTest_ || reqReload_ || reqToggleIdx_ >= 0) {
            reqTest_ = false;
            reqReload_ = false;
            reqToggleIdx_ = -1;
            Serial.println("[HA] Error: Wi-Fi not connected.");
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::NO_WIFI;
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
        }
        return;
    }

    // Wi-Fi is connected
    const AppSettings& cfg = settings_.get();
    bool hasConfig = (cfg.haUrl[0] != '\0' && cfg.haToken[0] != '\0');
    ParsedUrl u = parseUrl(cfg.haUrl);

    if (!prevWifiOk_) {
        prevWifiOk_ = true;
        if (hasConfig && u.valid) {
            reqReload_ = true;
        }
    }

    if (reqTest_ || reqReload_) {
        bool isTest = reqTest_;
        reqTest_ = false;
        reqReload_ = false;

        if (!hasConfig) {
            Serial.println("[HA] Error: URL or token not configured.");
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::NO_CONFIG;
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
            return;
        }
        if (!u.valid) {
            Serial.println("[HA] Error: Invalid URL (must start with http:// or https://).");
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::INVALID_URL;
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
            return;
        }

        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::BUSY;
        xSemaphoreGive(mutex_);
        dataChanged_ = true;

        bool ok = true;
        if (isTest) {
            ok = doRestAuthCheck(u);
        }
        if (ok) {
            ok = doRestFetchEntities(u);
        }
        if (ok && !wsStarted_) {
            startWebSocket(u);
        }
    }

    if (reqToggleIdx_ >= 0) {
        int idx = reqToggleIdx_;
        reqToggleIdx_ = -1;
        if (hasConfig && u.valid) {
            doRestToggleEntity(u, idx);
        }
    }

    if (wsStarted_) {
        gWs.loop();
    } else if (hasConfig && u.valid && lastError_ != HaError::AUTH_FAILED) {
        if ((millis() - lastWsRetryMs_) >= 10000) {
            lastWsRetryMs_ = millis();
            startWebSocket(u);
        }
    }
}

HaState HAManager::state() const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    HaState s = state_;
    xSemaphoreGive(mutex_);
    return s;
}

HaError HAManager::lastError() const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    HaError e = lastError_;
    xSemaphoreGive(mutex_);
    return e;
}

bool HAManager::isWsConnected() const {
    return wsAuthed_;
}

int HAManager::entityCount() const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    int c = entityCount_;
    xSemaphoreGive(mutex_);
    return c;
}

bool HAManager::getEntity(int index, HaEntity& out) const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    bool ok = (index >= 0 && index < entityCount_);
    if (ok) out = entities_[index];
    xSemaphoreGive(mutex_);
    return ok;
}

bool HAManager::consumeDataChanged() {
    if (!dataChanged_) return false;
    dataChanged_ = false;
    return true;
}

bool HAManager::consumeWsUpdateEvent() {
    if (!wsUpdated_) return false;
    wsUpdated_ = false;
    return true;
}

const char* HAManager::stateShort() const {
    switch (state()) {
        case HaState::IDLE:       return "IDLE";
        case HaState::CONNECTING: return "CONN";
        case HaState::READY:      return isWsConnected() ? "WS OK" : "OK";
        case HaState::BUSY:       return "LOAD...";
        case HaState::ERROR:      return errorShort();
        default:                  return "IDLE";
    }
}

const char* HAManager::errorShort() const {
    switch (lastError()) {
        case HaError::NONE:        return "OK";
        case HaError::NO_WIFI:     return "NO WIFI";
        case HaError::NO_CONFIG:   return "NO CFG";
        case HaError::INVALID_URL: return "BAD URL";
        case HaError::AUTH_FAILED: return "AUTH ERR";
        case HaError::UNREACHABLE: return "OFFLINE";
        case HaError::HTTP_ERROR:  return "HTTP ERR";
        default:                   return "ERR";
    }
}

const char* HAManager::domainName(HaDomain d) {
    switch (d) {
        case HaDomain::LIGHT:  return "light";
        case HaDomain::SWITCH: return "switch";
        case HaDomain::FAN:    return "fan";
        case HaDomain::COVER:  return "cover";
        default:               return "switch";
    }
}
