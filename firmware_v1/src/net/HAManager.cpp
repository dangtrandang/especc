#include "HAManager.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <stdarg.h>
#include <string.h>
#include <memory>

namespace {
    constexpr const char* CACHE_NS    = "ha_cache";
    constexpr const char* CACHE_KEY   = "entities_v2";
    constexpr const char* SEL_KEY     = "sel_v1";
    constexpr uint32_t    CACHE_MAGIC = 0x48414332; // 'HAC2'
    constexpr uint32_t    SEL_MAGIC   = 0x48415331; // 'HAS1'

    struct CacheBlob {
        uint32_t magic;
        uint16_t count;
        uint16_t reserved;
        HaEntity items[HAManager::MAX_ENTITIES];
    };

    struct SelBlob {
        uint32_t magic;
        uint16_t count;
        uint16_t reserved;
        char     ids[HAManager::MAX_ENTITIES][48];
    };

    // Stream wrapper that transparently decodes HTTP/1.1 Transfer-Encoding: chunked
    class ChunkedHttpStream : public Stream {
    public:
        ChunkedHttpStream(WiFiClient* raw, HTTPClient* http, bool chunked)
            : raw_(raw), http_(http), chunked_(chunked) {
            setTimeout(2500);
        }

        int available() override {
            if (peeked_ >= 0) return 1;
            if (eof_ || !raw_) return 0;
            return raw_->available();
        }

        int read() override {
            if (peeked_ >= 0) {
                int v = peeked_;
                peeked_ = -1;
                return v;
            }
            return nextByte();
        }

        int peek() override {
            if (peeked_ < 0) {
                peeked_ = nextByte();
            }
            return peeked_;
        }

        size_t write(uint8_t) override { return 0; }
        bool isEof() const { return eof_; }

    private:
        int readRawWait(uint32_t waitMs = 1800) {
            if (!raw_) return -1;
            uint32_t t0 = millis();
            while (raw_->available() <= 0) {
                if (!raw_->connected() && !http_->connected()) {
                    return -1;
                }
                if ((millis() - t0) >= waitMs) {
                    return -1;
                }
                vTaskDelay(pdMS_TO_TICKS(2));
            }
            return raw_->read();
        }

        bool readChunkSize() {
            char line[32];
            size_t pos = 0;
            while (true) {
                int c = readRawWait();
                if (c < 0) {
                    eof_ = true;
                    return false;
                }
                if (c == '\r') continue;
                if (c == '\n') {
                    if (pos == 0) continue; // skip blank CRLF between chunks
                    break;
                }
                if (pos + 1 < sizeof(line)) {
                    line[pos++] = static_cast<char>(c);
                }
            }
            line[pos] = '\0';
            // Strip optional chunk extensions (;...)
            char* semi = strchr(line, ';');
            if (semi) *semi = '\0';
            char* endPtr = nullptr;
            unsigned long sz = strtoul(line, &endPtr, 16);
            if (endPtr == line || sz == 0) {
                eof_ = true;
                return false;
            }
            chunkRem_ = static_cast<int32_t>(sz);
            return true;
        }

        int nextByte() {
            if (eof_ || !raw_) return -1;
            if (!chunked_) {
                int c = readRawWait();
                if (c < 0) eof_ = true;
                return c;
            }
            if (chunkRem_ <= 0) {
                if (!readChunkSize()) return -1;
            }
            int c = readRawWait();
            if (c < 0) {
                eof_ = true;
                return -1;
            }
            chunkRem_--;
            return c;
        }

        WiFiClient* raw_      = nullptr;
        HTTPClient* http_     = nullptr;
        bool        chunked_  = false;
        bool        eof_      = false;
        int32_t     chunkRem_ = 0;
        int         peeked_   = -1;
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
        if (strncmp(entityId, "light.", 6) == 0)          { outDomain = HaDomain::LIGHT;         return true; }
        if (strncmp(entityId, "switch.", 7) == 0)         { outDomain = HaDomain::SWITCH;        return true; }
        if (strncmp(entityId, "fan.", 4) == 0)            { outDomain = HaDomain::FAN;           return true; }
        if (strncmp(entityId, "cover.", 6) == 0)          { outDomain = HaDomain::COVER;         return true; }
        if (strncmp(entityId, "input_boolean.", 14) == 0) { outDomain = HaDomain::INPUT_BOOLEAN; return true; }
        if (strncmp(entityId, "script.", 7) == 0)         { outDomain = HaDomain::SCRIPT;        return true; }
        if (strncmp(entityId, "scene.", 6) == 0)          { outDomain = HaDomain::SCENE;         return true; }
        if (strncmp(entityId, "button.", 7) == 0)         { outDomain = HaDomain::BUTTON;        return true; }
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
    catalog_ = static_cast<HaEntity*>(calloc(MAX_CATALOG, sizeof(HaEntity)));
    loadSelectedFromNvs();
    loadCacheFromNvs();

    // Run HA network & TLS operations on Core 0 so UI/Clock/Encoder on Core 1 never freeze
    xTaskCreatePinnedToCore(haTaskEntry, "ha_task", 12288, this, 1, &taskHandle_, 0);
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

void HAManager::setDetailLocked(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(lastDetail_, sizeof(lastDetail_), fmt, args);
    va_end(args);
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

void HAManager::loadSelectedFromNvs() {
    Preferences prefs;
    if (!prefs.begin(CACHE_NS, true)) return;
    size_t len = prefs.getBytesLength(SEL_KEY);
    if (len == sizeof(SelBlob)) {
        SelBlob* blob = static_cast<SelBlob*>(malloc(sizeof(SelBlob)));
        if (blob) {
            if (prefs.getBytes(SEL_KEY, blob, sizeof(SelBlob)) == sizeof(SelBlob) &&
                blob->magic == SEL_MAGIC && blob->count <= MAX_ENTITIES) {
                xSemaphoreTake(mutex_, portMAX_DELAY);
                selectedCount_ = blob->count;
                memcpy(selectedIds_, blob->ids, sizeof(selectedIds_));
                xSemaphoreGive(mutex_);
                Serial.printf("[HA] Loaded %d selected entity IDs from NVS.\n", selectedCount_);
            }
            free(blob);
        }
    }
    prefs.end();
}

void HAManager::saveSelectedToNvs() {
    SelBlob* blob = static_cast<SelBlob*>(malloc(sizeof(SelBlob)));
    if (!blob) return;

    memset(blob, 0, sizeof(SelBlob));
    blob->magic = SEL_MAGIC;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    blob->count = static_cast<uint16_t>(selectedCount_);
    memcpy(blob->ids, selectedIds_, sizeof(selectedIds_));
    xSemaphoreGive(mutex_);

    Preferences prefs;
    if (prefs.begin(CACHE_NS, false)) {
        size_t written = prefs.putBytes(SEL_KEY, blob, sizeof(SelBlob));
        prefs.end();
        Serial.printf("[HA] Saved %u selected entity IDs to NVS (%u bytes).\n",
                      blob->count, static_cast<unsigned>(written));
    }
    free(blob);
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
                Serial.printf("[HA] Loaded %d cached active entities from NVS.\n", entityCount_);
            }
            free(blob);
        }
    }
    prefs.end();
}

void HAManager::saveCacheToNvs() {
    CacheBlob* blob = static_cast<CacheBlob*>(malloc(sizeof(CacheBlob)));
    if (!blob) return;

    memset(blob, 0, sizeof(CacheBlob));
    blob->magic = CACHE_MAGIC;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    blob->count = static_cast<uint16_t>(entityCount_);
    memcpy(blob->items, entities_, sizeof(HaEntity) * entityCount_);
    xSemaphoreGive(mutex_);

    Preferences prefs;
    if (prefs.begin(CACHE_NS, false)) {
        size_t written = prefs.putBytes(CACHE_KEY, blob, sizeof(CacheBlob));
        prefs.end();
        Serial.printf("[HA] Saved %u active entities to NVS cache (%u bytes).\n",
                      blob->count, static_cast<unsigned>(written));
    }
    free(blob);
}

void HAManager::rebuildActiveListLocked() {
    entityCount_ = 0;
    if (!catalog_ || catalogCount_ <= 0) return;

    // Preserve user's selected order
    for (int s = 0; s < selectedCount_ && entityCount_ < MAX_ENTITIES; ++s) {
        const char* wantId = selectedIds_[s];
        if (wantId[0] == '\0') continue;
        for (int c = 0; c < catalogCount_; ++c) {
            if (strcmp(catalog_[c].entityId, wantId) == 0) {
                entities_[entityCount_++] = catalog_[c];
                break;
            }
        }
    }
}

bool HAManager::isEntitySelected(const char* entityId) const {
    if (!entityId || entityId[0] == '\0') return false;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    bool found = false;
    for (int i = 0; i < selectedCount_; ++i) {
        if (strcmp(selectedIds_[i], entityId) == 0) {
            found = true;
            break;
        }
    }
    xSemaphoreGive(mutex_);
    return found;
}

void HAManager::setSelectedEntities(const char* const* ids, int count) {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    selectedCount_ = 0;
    memset(selectedIds_, 0, sizeof(selectedIds_));
    if (ids && count > 0) {
        for (int i = 0; i < count && selectedCount_ < MAX_ENTITIES; ++i) {
            if (!ids[i] || ids[i][0] == '\0') continue;
            // Deduplicate
            bool dup = false;
            for (int j = 0; j < selectedCount_; ++j) {
                if (strcmp(selectedIds_[j], ids[i]) == 0) { dup = true; break; }
            }
            if (!dup) {
                strncpy(selectedIds_[selectedCount_], ids[i], sizeof(selectedIds_[0]) - 1);
                selectedCount_++;
            }
        }
    }
    rebuildActiveListLocked();
    if (catalogCount_ > 0) {
        setDetailLocked("Loaded %d devices (%d active)", catalogCount_, entityCount_);
    }
    xSemaphoreGive(mutex_);

    saveSelectedToNvs();
    saveCacheToNvs();
    dataChanged_ = true;
}

void HAManager::toggleEntitySelected(const char* entityId, bool enable) {
    if (!entityId || entityId[0] == '\0') return;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    int idx = -1;
    for (int i = 0; i < selectedCount_; ++i) {
        if (strcmp(selectedIds_[i], entityId) == 0) {
            idx = i;
            break;
        }
    }
    if (enable && idx < 0 && selectedCount_ < MAX_ENTITIES) {
        strncpy(selectedIds_[selectedCount_], entityId, sizeof(selectedIds_[0]) - 1);
        selectedIds_[selectedCount_][sizeof(selectedIds_[0]) - 1] = '\0';
        selectedCount_++;
    } else if (!enable && idx >= 0) {
        for (int i = idx; i < selectedCount_ - 1; ++i) {
            memcpy(selectedIds_[i], selectedIds_[i + 1], sizeof(selectedIds_[0]));
        }
        selectedCount_--;
        memset(selectedIds_[selectedCount_], 0, sizeof(selectedIds_[0]));
    }
    rebuildActiveListLocked();
    if (catalogCount_ > 0) {
        setDetailLocked("Loaded %d devices (%d active)", catalogCount_, entityCount_);
    }
    xSemaphoreGive(mutex_);

    saveSelectedToNvs();
    saveCacheToNvs();
    dataChanged_ = true;
}

bool HAManager::doRestAuthCheck(const ParsedUrl& u) {
    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/";

    IPAddress resolvedIp;
    bool dnsOk = WiFi.hostByName(u.host, resolvedIp);
    Serial.printf("[HA-DBG] host=%s dnsOk=%d ip=%s freeHeap=%lu maxAlloc=%lu\n",
                  u.host, dnsOk, dnsOk ? resolvedIp.toString().c_str() : "0.0.0.0",
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));
    if (!dnsOk) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::UNREACHABLE;
        setDetailLocked("DNS failed for %s", u.host);
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        return false;
    }

    bool pausedWs = false;
    if (wsStarted_ && (u.isHttps || ESP.getFreeHeap() < 90000)) {
        stopWebSocket();
        pausedWs = true;
        vTaskDelay(pdMS_TO_TICKS(150));
    }

    HTTPClient http;
    std::unique_ptr<WiFiClient> plainClient;
    std::unique_ptr<WiFiClientSecure> tlsClient;

    http.setTimeout(10000);
    http.setReuse(false);

    bool begun = false;
    if (u.isHttps) {
        static const char* kAlpn[] = {"http/1.1", nullptr};
        tlsClient.reset(new WiFiClientSecure());
        tlsClient->setInsecure();
        tlsClient->setAlpnProtocols(kAlpn);
        tlsClient->setTimeout(12);
        tlsClient->setHandshakeTimeout(15);
        begun = http.begin(*tlsClient, fullUrl);
    } else {
        plainClient.reset(new WiFiClient());
        begun = http.begin(*plainClient, fullUrl);
    }

    if (!begun) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::INVALID_URL;
        setDetailLocked("Invalid URL format");
        xSemaphoreGive(mutex_);
        if (pausedWs) startWebSocket(u);
        return false;
    }

    String authHeader = String("Bearer ") + cfg.haToken;
    http.addHeader("Authorization", authHeader);
    http.addHeader("User-Agent", "Mozilla/5.0");
    http.addHeader("Accept-Encoding", "identity");
    http.addHeader("Connection", "close");

    int code = http.GET();
    char tlsErr[96] = "";
    int tlsErrCode = 0;
    if (code < 0 && u.isHttps && tlsClient) {
        tlsErrCode = tlsClient->lastError(tlsErr, sizeof(tlsErr));
        Serial.printf("[HA-DBG] TLS lastError=%d (%s) httpErr=%s\n",
                      tlsErrCode, tlsErr, http.errorToString(code).c_str());
    }
    http.end();

    Serial.printf("[HA] REST GET /api/ -> HTTP %d\n", code);

    xSemaphoreTake(mutex_, portMAX_DELAY);
    if (code == 200) {
        lastError_ = HaError::NONE;
        setDetailLocked("Auth OK (HTTP 200)");
        xSemaphoreGive(mutex_);
        if (pausedWs) startWebSocket(u);
        return true;
    } else if (code == 401 || code == 403) {
        state_ = HaState::ERROR;
        lastError_ = HaError::AUTH_FAILED;
        setDetailLocked("Auth failed (HTTP %d) - check Token", code);
    } else if (code < 0) {
        state_ = HaState::ERROR;
        lastError_ = HaError::UNREACHABLE;
        if (u.isHttps && tlsErrCode != 0) {
            setDetailLocked("TLS err %d: %s", tlsErrCode, tlsErr);
        } else {
            setDetailLocked("Connect err %d (%s)", code, http.errorToString(code).c_str());
        }
    } else {
        state_ = HaState::ERROR;
        lastError_ = HaError::HTTP_ERROR;
        setDetailLocked("HTTP %d from /api/", code);
    }
    xSemaphoreGive(mutex_);
    dataChanged_ = true;
    if (pausedWs && lastError_ != HaError::AUTH_FAILED) startWebSocket(u);
    return false;
}

bool HAManager::doRestFetchEntities(const ParsedUrl& u) {
    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/states";

    IPAddress resolvedIp;
    bool dnsOk = WiFi.hostByName(u.host, resolvedIp);
    Serial.printf("[HA] Fetch %s (dns=%d ip=%s heap=%lu maxAlloc=%lu)\n",
                  fullUrl.c_str(), dnsOk, dnsOk ? resolvedIp.toString().c_str() : "0.0.0.0",
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getMaxAllocHeap()));
    if (!dnsOk) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::UNREACHABLE;
        setDetailLocked("DNS failed for %s", u.host);
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        return false;
    }

    // Always pause WS before HTTPS REST to avoid dual-TLS heap fragmentation
    bool pausedWs = false;
    if (wsStarted_ && (u.isHttps || ESP.getFreeHeap() < 90000)) {
        stopWebSocket();
        pausedWs = true;
        vTaskDelay(pdMS_TO_TICKS(150));
    }

    HTTPClient http;
    std::unique_ptr<WiFiClient> plainClient;
    std::unique_ptr<WiFiClientSecure> tlsClient;

    http.setTimeout(15000);
    http.setReuse(false);
    const char* hdrKeys[] = {"Transfer-Encoding", "Content-Encoding"};
    http.collectHeaders(hdrKeys, 2);

    bool begun = false;
    if (u.isHttps) {
        static const char* kAlpn[] = {"http/1.1", nullptr};
        tlsClient.reset(new WiFiClientSecure());
        tlsClient->setInsecure();
        tlsClient->setAlpnProtocols(kAlpn);
        tlsClient->setTimeout(15);
        tlsClient->setHandshakeTimeout(15);
        begun = http.begin(*tlsClient, fullUrl);
    } else {
        plainClient.reset(new WiFiClient());
        begun = http.begin(*plainClient, fullUrl);
    }

    if (!begun) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::INVALID_URL;
        setDetailLocked("Invalid URL format");
        xSemaphoreGive(mutex_);
        if (pausedWs) startWebSocket(u);
        return false;
    }

    String authHeader = String("Bearer ") + cfg.haToken;
    http.addHeader("Authorization", authHeader);
    http.addHeader("User-Agent", "Mozilla/5.0");
    http.addHeader("Accept-Encoding", "identity");
    http.addHeader("Connection", "close");

    int code = http.GET();
    char tlsErr[96] = "";
    int tlsErrCode = 0;
    if (code < 0 && u.isHttps && tlsClient) {
        tlsErrCode = tlsClient->lastError(tlsErr, sizeof(tlsErr));
        Serial.printf("[HA] TLS lastError=%d (%s) httpErr=%s\n",
                      tlsErrCode, tlsErr, http.errorToString(code).c_str());
    }
    Serial.printf("[HA] REST GET /api/states -> HTTP %d (freeHeap=%lu)\n",
                  code, static_cast<unsigned long>(ESP.getFreeHeap()));

    if (code != 200) {
        http.end();
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        if (code == 401 || code == 403) {
            lastError_ = HaError::AUTH_FAILED;
            setDetailLocked("Auth failed (HTTP %d) - check Token", code);
        } else if (code < 0) {
            lastError_ = HaError::UNREACHABLE;
            if (u.isHttps && tlsErrCode != 0) {
                setDetailLocked("TLS %d (ip=%s): %s", tlsErrCode, resolvedIp.toString().c_str(), tlsErr);
            } else {
                setDetailLocked("Connect %d (ip=%s): %s", code, resolvedIp.toString().c_str(), http.errorToString(code).c_str());
            }
        } else {
            lastError_ = HaError::HTTP_ERROR;
            setDetailLocked("HTTP %d from /api/states", code);
        }
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        if (pausedWs && lastError_ != HaError::AUTH_FAILED) startWebSocket(u);
        return false;
    }

    String te = http.header("Transfer-Encoding");
    te.toLowerCase();
    bool isChunked = (te.indexOf("chunked") >= 0);
    String ce = http.header("Content-Encoding");
    Serial.printf("[HA] Response TE='%s' (chunked=%d) CE='%s'\n", te.c_str(), isChunked, ce.c_str());

    WiFiClient* rawStream = http.getStreamPtr();
    ChunkedHttpStream stream(rawStream, &http, isChunked);

    JsonDocument filter;
    filter["entity_id"] = true;
    filter["state"] = true;
    filter["attributes"]["friendly_name"] = true;

    HaEntity* tempList = static_cast<HaEntity*>(malloc(sizeof(HaEntity) * MAX_CATALOG));
    int tempCount = 0;

    if (tempList && rawStream && stream.find("[")) {
        JsonDocument doc;
        while (!stream.isEof()) {
            int c = stream.peek();
            if (c < 0) break;
            if (c == ' ' || c == '\r' || c == '\n' || c == '\t' || c == ',') {
                stream.read();
                continue;
            }
            if (c == ']') {
                stream.read();
                break;
            }

            doc.clear();
            DeserializationError err = deserializeJson(doc, stream, DeserializationOption::Filter(filter));
            if (err) {
                Serial.printf("[HA] Stream JSON parse stopped: %s\n", err.c_str());
                break;
            }

            const char* eid = doc["entity_id"] | "";
            HaDomain dom;
            if (tempCount < MAX_CATALOG && matchSupportedDomain(eid, dom)) {
                HaEntity& item = tempList[tempCount];
                memset(&item, 0, sizeof(item));
                strncpy(item.entityId, eid, sizeof(item.entityId) - 1);

                const char* fname = doc["attributes"]["friendly_name"] | eid;
                // UTF-8 safe copy so Vietnamese multi-byte chars are never cut in half
                size_t maxCopy = sizeof(item.friendlyName) - 1;
                size_t len = strlen(fname);
                if (len > maxCopy) {
                    len = maxCopy;
                    while (len > 0 && (static_cast<uint8_t>(fname[len]) & 0xC0) == 0x80) {
                        len--;
                    }
                }
                memcpy(item.friendlyName, fname, len);
                item.friendlyName[len] = '\0';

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
        if (catalog_) {
            catalogCount_ = tempCount;
            if (tempCount > 0) {
                memcpy(catalog_, tempList, sizeof(HaEntity) * tempCount);
            }
        }
        rebuildActiveListLocked();
        state_ = HaState::READY;
        lastError_ = HaError::NONE;
        setDetailLocked("Loaded %d devices (%d active)", catalogCount_, entityCount_);
        xSemaphoreGive(mutex_);
        free(tempList);

        Serial.printf("[HA] Catalog=%d, Active=%d.\n", catalogCount_, entityCount_);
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
    } else if (target.domain == HaDomain::SCRIPT || target.domain == HaDomain::SCENE) {
        service = "turn_on";
    } else if (target.domain == HaDomain::BUTTON) {
        service = "press";
    } else {
        service = active ? "turn_off" : "turn_on";
    }

    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/services/" + domainName(target.domain) + "/" + service;
    String body = String("{\"entity_id\":\"") + target.entityId + "\"}";

    bool pausedWs = false;
    if (wsStarted_ && (u.isHttps || ESP.getFreeHeap() < 90000)) {
        stopWebSocket();
        pausedWs = true;
        vTaskDelay(pdMS_TO_TICKS(120));
    }

    HTTPClient http;
    std::unique_ptr<WiFiClient> plainClient;
    std::unique_ptr<WiFiClientSecure> tlsClient;

    http.setTimeout(10000);
    http.setReuse(false);

    bool begun = false;
    if (u.isHttps) {
        static const char* kAlpn[] = {"http/1.1", nullptr};
        tlsClient.reset(new WiFiClientSecure());
        tlsClient->setInsecure();
        tlsClient->setAlpnProtocols(kAlpn);
        tlsClient->setTimeout(12);
        tlsClient->setHandshakeTimeout(15);
        begun = http.begin(*tlsClient, fullUrl);
    } else {
        plainClient.reset(new WiFiClient());
        begun = http.begin(*plainClient, fullUrl);
    }

    if (!begun) {
        if (pausedWs) startWebSocket(u);
        return false;
    }

    String authHeader = String("Bearer ") + cfg.haToken;
    http.addHeader("Authorization", authHeader);
    http.addHeader("User-Agent", "Mozilla/5.0");
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Connection", "close");

    int code = http.POST(body);
    http.end();

    Serial.printf("[HA] Service %s/%s (%s) -> HTTP %d\n",
                  domainName(target.domain), service, target.entityId, code);

    if (code == 200 || code == 201) {
        // Optimistic update (will also be confirmed by WebSocket state_changed)
        const char* nextSt = (target.domain == HaDomain::COVER)
                                 ? (active ? "closed" : "open")
                                 : ((target.domain == HaDomain::SCRIPT || target.domain == HaDomain::SCENE || target.domain == HaDomain::BUTTON)
                                        ? "scening"
                                        : (active ? "off" : "on"));
        xSemaphoreTake(mutex_, portMAX_DELAY);
        if (index < entityCount_ && strcmp(entities_[index].entityId, target.entityId) == 0) {
            strncpy(entities_[index].state, nextSt, sizeof(entities_[index].state) - 1);
            entities_[index].state[sizeof(entities_[index].state) - 1] = '\0';
        }
        if (catalog_) {
            for (int c = 0; c < catalogCount_; ++c) {
                if (strcmp(catalog_[c].entityId, target.entityId) == 0) {
                    strncpy(catalog_[c].state, nextSt, sizeof(catalog_[c].state) - 1);
                    catalog_[c].state[sizeof(catalog_[c].state) - 1] = '\0';
                    break;
                }
            }
        }
        state_ = HaState::READY;
        lastError_ = HaError::NONE;
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
    } else {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        if (code == 401 || code == 403) {
            lastError_ = HaError::AUTH_FAILED;
            setDetailLocked("Toggle auth err (HTTP %d)", code);
        } else if (code < 0) {
            lastError_ = HaError::UNREACHABLE;
            setDetailLocked("Toggle connect err %d", code);
        } else {
            lastError_ = HaError::HTTP_ERROR;
            setDetailLocked("Toggle HTTP %d", code);
        }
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
        setDetailLocked("WS auth_invalid - check Token");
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
        if (catalog_) {
            for (int c = 0; c < catalogCount_; ++c) {
                if (strcmp(catalog_[c].entityId, eid) == 0) {
                    strncpy(catalog_[c].state, newSt, sizeof(catalog_[c].state) - 1);
                    catalog_[c].state[sizeof(catalog_[c].state) - 1] = '\0';
                    break;
                }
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
        setDetailLocked("Config updated, connecting...");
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
            setDetailLocked("Wi-Fi disconnected");
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
        }
        prevWifiOk_ = false;

        if (reqTest_ || reqReload_ || reqToggleIdx_ >= 0) {
            reqTest_ = false;
            reqReload_ = false;
            reqToggleIdx_ = -1;
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::NO_WIFI;
            setDetailLocked("Wi-Fi not connected");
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
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::NO_CONFIG;
            setDetailLocked("Missing HA URL or Access Token");
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
            return;
        }
        if (!u.valid) {
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::INVALID_URL;
            setDetailLocked("URL must start with http:// or https://");
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
            return;
        }

        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::BUSY;
        setDetailLocked("Connecting to %s...", u.host);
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
    } else if (hasConfig && u.valid && state_ == HaState::READY) {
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

void HAManager::getLastDetail(char* out, size_t outSize) const {
    if (!out || outSize == 0) return;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    strncpy(out, lastDetail_, outSize - 1);
    out[outSize - 1] = '\0';
    xSemaphoreGive(mutex_);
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

int HAManager::catalogCount() const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    int c = catalogCount_;
    xSemaphoreGive(mutex_);
    return c;
}

bool HAManager::getCatalogEntity(int index, HaEntity& out) const {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    bool ok = (catalog_ != nullptr && index >= 0 && index < catalogCount_);
    if (ok) out = catalog_[index];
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
        case HaDomain::LIGHT:         return "light";
        case HaDomain::SWITCH:        return "switch";
        case HaDomain::FAN:           return "fan";
        case HaDomain::COVER:         return "cover";
        case HaDomain::INPUT_BOOLEAN: return "input_boolean";
        case HaDomain::SCRIPT:        return "script";
        case HaDomain::SCENE:         return "scene";
        case HaDomain::BUTTON:        return "button";
        default:                      return "switch";
    }
}
