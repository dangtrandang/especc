#include "HAManager.h"
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <stdarg.h>
#include <string.h>
#include <memory>

namespace {
    constexpr const char* CACHE_NS    = "ha_cache";
    constexpr const char* CACHE_KEY   = "ent_v3";
    constexpr const char* SEL_STR_KEY = "sel_str";
    constexpr const char* SEL_OLD_KEY = "sel_v1";
    constexpr uint32_t    CACHE_MAGIC = 0x48414333; // 'HAC3'
    constexpr uint32_t    SEL_MAGIC   = 0x48415331; // 'HAS1'

    struct CacheHeader {
        uint32_t magic;
        uint16_t count;
        uint16_t reserved;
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
                    if (pos == 0) continue;
                    break;
                }
                if (pos + 1 < sizeof(line)) {
                    line[pos++] = static_cast<char>(c);
                }
            }
            line[pos] = '\0';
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

    void haTaskEntry(void* arg) {
        HAManager* mgr = static_cast<HAManager*>(arg);
        for (;;) {
            mgr->taskLoop();
            // Event-driven sleep: wakes immediately on requestToggle/Test/Reload/Config,
            // or every 2000ms as a lightweight safety check for Wi-Fi state changes.
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(2000));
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
}

HAManager::HAManager(SettingsManager& settings, WiFiManager& wifi)
    : settings_(settings), wifi_(wifi) {}

void HAManager::begin() {
    mutex_ = xSemaphoreCreateMutex();
    catalog_ = static_cast<HaEntity*>(calloc(MAX_CATALOG, sizeof(HaEntity)));
    loadSelectedFromNvs();
    loadCacheFromNvs();

    // Run HA network & TLS operations on Core 0 so UI/Clock/Encoder on Core 1 never freeze
    xTaskCreatePinnedToCore(haTaskEntry, "ha_task", 12288, this, 1, &taskHandle_, 0);
}

void HAManager::notifyTask() {
    if (taskHandle_) {
        xTaskNotifyGive(taskHandle_);
    }
}

void HAManager::prepareForDeepSleep(uint32_t timeoutMs) {
    shuttingDown_ = true;
    reqTest_ = false;
    reqReload_ = false;
    reqConfig_ = false;
    reqToggleIdx_ = -1;
    notifyTask();

    uint32_t startMs = millis();
    while ((millis() - startMs) < timeoutMs) {
        if (state() != HaState::BUSY) {
            break;
        }
        delay(20);
    }
}

void HAManager::onConfigUpdated() {
    reqConfig_ = true;
    notifyTask();
}

void HAManager::requestTest() {
    reqTest_ = true;
    notifyTask();
}

void HAManager::requestReload() {
    reqReload_ = true;
    notifyTask();
}

void HAManager::requestToggle(int index) {
    if (index >= 0 && index < MAX_ENTITIES) {
        reqToggleIdx_ = index;
        notifyTask();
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

    if (prefs.isKey(SEL_STR_KEY)) {
        String s = prefs.getString(SEL_STR_KEY, "");
        xSemaphoreTake(mutex_, portMAX_DELAY);
        selectedCount_ = 0;
        memset(selectedIds_, 0, sizeof(selectedIds_));
        int start = 0;
        int len = s.length();
        while (start < len && selectedCount_ < MAX_ENTITIES) {
            int nl = s.indexOf('\n', start);
            String line = (nl < 0) ? s.substring(start) : s.substring(start, nl);
            line.trim();
            if (line.length() > 0) {
                strncpy(selectedIds_[selectedCount_], line.c_str(), sizeof(selectedIds_[0]) - 1);
                selectedCount_++;
            }
            if (nl < 0) break;
            start = nl + 1;
        }
        xSemaphoreGive(mutex_);
        Serial.printf("[HA] Loaded %d selected entity IDs from NVS (compact).\n", selectedCount_);
        prefs.end();
        return;
    }

    size_t len = prefs.getBytesLength(SEL_OLD_KEY);
    if (len == sizeof(SelBlob)) {
        SelBlob* blob = static_cast<SelBlob*>(malloc(sizeof(SelBlob)));
        if (blob) {
            if (prefs.getBytes(SEL_OLD_KEY, blob, sizeof(SelBlob)) == sizeof(SelBlob) &&
                blob->magic == SEL_MAGIC && blob->count <= MAX_ENTITIES) {
                xSemaphoreTake(mutex_, portMAX_DELAY);
                selectedCount_ = blob->count;
                memcpy(selectedIds_, blob->ids, sizeof(selectedIds_));
                xSemaphoreGive(mutex_);
                Serial.printf("[HA] Migrated %d selected entity IDs from legacy NVS.\n", selectedCount_);
            }
            free(blob);
        }
    }
    prefs.end();
}

void HAManager::saveSelectedToNvs() {
    String joined;
    xSemaphoreTake(mutex_, portMAX_DELAY);
    for (int i = 0; i < selectedCount_; ++i) {
        if (selectedIds_[i][0] == '\0') continue;
        if (joined.length() > 0) joined += '\n';
        joined += selectedIds_[i];
    }
    int cnt = selectedCount_;
    xSemaphoreGive(mutex_);

    Preferences prefs;
    if (prefs.begin(CACHE_NS, false)) {
        prefs.remove("entities_v1");
        prefs.remove("entities_v2");
        prefs.remove(SEL_OLD_KEY);
        size_t written = prefs.putString(SEL_STR_KEY, joined);
        prefs.end();
        Serial.printf("[HA] Saved %d selected entity IDs to NVS (%u bytes).\n",
                      cnt, static_cast<unsigned>(written));
    }
}

void HAManager::loadCacheFromNvs() {
    Preferences prefs;
    if (!prefs.begin(CACHE_NS, true)) return;
    size_t len = prefs.getBytesLength(CACHE_KEY);
    if (len >= sizeof(CacheHeader)) {
        uint8_t* buf = static_cast<uint8_t*>(malloc(len));
        if (buf) {
            if (prefs.getBytes(CACHE_KEY, buf, len) == len) {
                CacheHeader hdr;
                memcpy(&hdr, buf, sizeof(CacheHeader));
                size_t expected = sizeof(CacheHeader) + static_cast<size_t>(hdr.count) * sizeof(HaEntity);
                if (hdr.magic == CACHE_MAGIC && hdr.count <= MAX_ENTITIES && len == expected) {
                    xSemaphoreTake(mutex_, portMAX_DELAY);
                    entityCount_ = hdr.count;
                    if (entityCount_ > 0) {
                        memcpy(entities_, buf + sizeof(CacheHeader), entityCount_ * sizeof(HaEntity));
                    }
                    xSemaphoreGive(mutex_);
                    Serial.printf("[HA] Loaded %d cached active entities from NVS.\n", entityCount_);
                }
            }
            free(buf);
        }
    }
    prefs.end();
}

void HAManager::saveCacheToNvs() {
    xSemaphoreTake(mutex_, portMAX_DELAY);
    uint16_t cnt = static_cast<uint16_t>(entityCount_);
    size_t totalBytes = sizeof(CacheHeader) + static_cast<size_t>(cnt) * sizeof(HaEntity);
    uint8_t* buf = static_cast<uint8_t*>(malloc(totalBytes));
    if (buf) {
        CacheHeader hdr{CACHE_MAGIC, cnt, 0};
        memcpy(buf, &hdr, sizeof(CacheHeader));
        if (cnt > 0) {
            memcpy(buf + sizeof(CacheHeader), entities_, cnt * sizeof(HaEntity));
        }
    }
    xSemaphoreGive(mutex_);
    if (!buf) return;

    Preferences prefs;
    if (prefs.begin(CACHE_NS, false)) {
        prefs.remove("entities_v1");
        prefs.remove("entities_v2");
        size_t written = prefs.putBytes(CACHE_KEY, buf, totalBytes);
        prefs.end();
        Serial.printf("[HA] Saved %u active entities to NVS cache (%u/%u bytes).\n",
                      cnt, static_cast<unsigned>(written), static_cast<unsigned>(totalBytes));
    }
    free(buf);
}

void HAManager::rebuildActiveListLocked() {
    // Keep a snapshot of current active entities so reordering works even before catalog is fetched
    HaEntity prev[MAX_ENTITIES];
    int prevCnt = entityCount_;
    if (prevCnt > 0) {
        memcpy(prev, entities_, prevCnt * sizeof(HaEntity));
    }

    entityCount_ = 0;
    for (int s = 0; s < selectedCount_ && entityCount_ < MAX_ENTITIES; ++s) {
        const char* wantId = selectedIds_[s];
        if (wantId[0] == '\0') continue;

        bool found = false;
        if (catalog_ && catalogCount_ > 0) {
            for (int c = 0; c < catalogCount_; ++c) {
                if (strcmp(catalog_[c].entityId, wantId) == 0) {
                    entities_[entityCount_++] = catalog_[c];
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (int p = 0; p < prevCnt; ++p) {
                if (strcmp(prev[p].entityId, wantId) == 0) {
                    entities_[entityCount_++] = prev[p];
                    found = true;
                    break;
                }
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
    setDetailLocked("Sẵn sàng (%d thiết bị kích hoạt)", entityCount_);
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
    setDetailLocked("Sẵn sàng (%d thiết bị kích hoạt)", entityCount_);
    xSemaphoreGive(mutex_);

    saveSelectedToNvs();
    saveCacheToNvs();
    dataChanged_ = true;
}

bool HAManager::doRestAuthCheck(const ParsedUrl& u) {
    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/";

    IPAddress resolvedIp;
    if (!WiFi.hostByName(u.host, resolvedIp)) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::UNREACHABLE;
        setDetailLocked("DNS failed: %s", u.host);
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        return false;
    }

    HTTPClient http;
    std::unique_ptr<WiFiClient> plainClient;
    std::unique_ptr<WiFiClientSecure> tlsClient;

    http.setTimeout(8000);
    http.setReuse(false);

    bool begun = false;
    if (u.isHttps) {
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
        state_ = HaState::ERROR;
        lastError_ = HaError::INVALID_URL;
        setDetailLocked("URL không hợp lệ");
        xSemaphoreGive(mutex_);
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
    }
    http.end();

    Serial.printf("[HA] REST GET /api/ -> HTTP %d\n", code);

    xSemaphoreTake(mutex_, portMAX_DELAY);
    if (code == 200) {
        state_ = HaState::READY;
        lastError_ = HaError::NONE;
        setDetailLocked("Kết nối HA OK (HTTP 200)");
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        return true;
    } else if (code == 401 || code == 403) {
        state_ = HaState::ERROR;
        lastError_ = HaError::AUTH_FAILED;
        setDetailLocked("Sai Token (HTTP %d)", code);
    } else if (code < 0) {
        state_ = HaState::ERROR;
        lastError_ = HaError::UNREACHABLE;
        if (u.isHttps && tlsErrCode != 0) {
            setDetailLocked("TLS %d: %s", tlsErrCode, tlsErr);
        } else {
            setDetailLocked("Lỗi kết nối %d (%s)", code, http.errorToString(code).c_str());
        }
    } else {
        state_ = HaState::ERROR;
        lastError_ = HaError::HTTP_ERROR;
        setDetailLocked("HTTP %d từ /api/", code);
    }
    xSemaphoreGive(mutex_);
    dataChanged_ = true;
    return false;
}

bool HAManager::doRestFetchEntities(const ParsedUrl& u) {
    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/states";

    IPAddress resolvedIp;
    if (!WiFi.hostByName(u.host, resolvedIp)) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        lastError_ = HaError::UNREACHABLE;
        setDetailLocked("DNS failed: %s", u.host);
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        return false;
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
        setDetailLocked("URL không hợp lệ");
        xSemaphoreGive(mutex_);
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
    }
    Serial.printf("[HA] REST GET /api/states -> HTTP %d (freeHeap=%lu)\n",
                  code, static_cast<unsigned long>(ESP.getFreeHeap()));

    if (code != 200) {
        http.end();
        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::ERROR;
        if (code == 401 || code == 403) {
            lastError_ = HaError::AUTH_FAILED;
            setDetailLocked("Sai Token (HTTP %d)", code);
        } else if (code < 0) {
            lastError_ = HaError::UNREACHABLE;
            if (u.isHttps && tlsErrCode != 0) {
                setDetailLocked("TLS %d (ip=%s): %s", tlsErrCode, resolvedIp.toString().c_str(), tlsErr);
            } else {
                setDetailLocked("Connect %d (ip=%s): %s", code, resolvedIp.toString().c_str(), http.errorToString(code).c_str());
            }
        } else {
            lastError_ = HaError::HTTP_ERROR;
            setDetailLocked("HTTP %d từ /api/states", code);
        }
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
        return false;
    }

    String te = http.header("Transfer-Encoding");
    te.toLowerCase();
    bool isChunked = (te.indexOf("chunked") >= 0);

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
            vTaskDelay(1);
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
        setDetailLocked("Đã tải %d thiết bị (%d kích hoạt)", catalogCount_, entityCount_);
        xSemaphoreGive(mutex_);
        free(tempList);

        Serial.printf("[HA] Catalog=%d, Active=%d.\n", catalogCount_, entityCount_);
        saveCacheToNvs();
        dataChanged_ = true;
    }
    return true;
}

// Pure fire-and-forget REST service call (explicit turn_on/turn_off for reliable switch/light control)
bool HAManager::doRestToggleEntity(const ParsedUrl& u, int index) {
    HaEntity target;
    if (!getEntity(index, target)) return false;

    bool isActive = (target.domain == HaDomain::COVER)
                        ? (strcmp(target.state, "open") == 0 || strcmp(target.state, "opening") == 0)
                        : (strcmp(target.state, "on") == 0);

    const char* service = nullptr;
    if (target.domain == HaDomain::COVER) {
        service = isActive ? "close_cover" : "open_cover";
    } else if (target.domain == HaDomain::SCRIPT || target.domain == HaDomain::SCENE) {
        service = "turn_on";
    } else if (target.domain == HaDomain::BUTTON) {
        service = "press";
    } else {
        service = isActive ? "turn_off" : "turn_on";
    }

    const AppSettings& cfg = settings_.get();
    String fullUrl = String(cfg.haUrl) + "/api/services/" + domainName(target.domain) + "/" + service;
    String body = String("{\"entity_id\":\"") + target.entityId + "\"}";

    HTTPClient http;
    std::unique_ptr<WiFiClient> plainClient;
    std::unique_ptr<WiFiClientSecure> tlsClient;

    http.setTimeout(8000);
    http.setReuse(false);

    bool begun = false;
    if (u.isHttps) {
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

    if (!begun) return false;

    String authHeader = String("Bearer ") + cfg.haToken;
    http.addHeader("Authorization", authHeader);
    http.addHeader("User-Agent", "Mozilla/5.0");
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Connection", "close");

    uint32_t t0 = millis();
    int code = http.POST(body);
    http.end();

    Serial.printf("[HA] Fire %s/%s (%s) -> HTTP %d (%lums)\n",
                  domainName(target.domain), service, target.entityId, code,
                  static_cast<unsigned long>(millis() - t0));

    xSemaphoreTake(mutex_, portMAX_DELAY);
    if (code == 200 || code == 201) {
        if (target.domain != HaDomain::SCRIPT && target.domain != HaDomain::SCENE && target.domain != HaDomain::BUTTON) {
            const char* nextSt = (target.domain == HaDomain::COVER)
                                     ? (isActive ? "closed" : "open")
                                     : (isActive ? "off" : "on");
            if (index < entityCount_ && strcmp(entities_[index].entityId, target.entityId) == 0) {
                strncpy(entities_[index].state, nextSt, sizeof(entities_[index].state) - 1);
                entities_[index].state[sizeof(entities_[index].state) - 1] = '\0';
            }
        }
        state_ = HaState::READY;
        lastError_ = HaError::NONE;
        setDetailLocked("Đã gửi %s: %s (%lums)", service, target.friendlyName, static_cast<unsigned long>(millis() - t0));
    } else if (code == 401 || code == 403) {
        lastError_ = HaError::AUTH_FAILED;
        setDetailLocked("Sai Token (HTTP %d)", code);
    } else if (code < 0) {
        lastError_ = HaError::UNREACHABLE;
        setDetailLocked("Lỗi gửi lệnh (%d)", code);
    } else {
        lastError_ = HaError::HTTP_ERROR;
        setDetailLocked("Lỗi HTTP %d", code);
    }
    xSemaphoreGive(mutex_);
    dataChanged_ = true;
    return (code == 200 || code == 201);
}

void HAManager::taskLoop() {
    if (shuttingDown_) {
        return;
    }
    bool wifiOk = wifi_.isConnected();

    if (reqConfig_) {
        reqConfig_ = false;
        xSemaphoreTake(mutex_, portMAX_DELAY);
        lastError_ = HaError::NONE;
        state_ = HaState::IDLE;
        setDetailLocked("Đã lưu cấu hình HA");
        xSemaphoreGive(mutex_);
        if (wifiOk) {
            reqTest_ = true;
        }
    }

    if (!wifiOk) {
        if (wifi_.isNapping()) {
            if (prevWifiOk_) {
                xSemaphoreTake(mutex_, portMAX_DELAY);
                state_ = HaState::IDLE;
                lastError_ = HaError::NONE;
                setDetailLocked("Wi-Fi ngủ tiết kiệm pin");
                xSemaphoreGive(mutex_);
                dataChanged_ = true;
            }
            prevWifiOk_ = false;
            return;
        }

        if (wifi_.isWakingFromNap()) {
            // Keep pending HA commands queued while Wi-Fi reconnects from Nap (up to 8s)
            if (reqTest_ || reqReload_ || reqToggleIdx_ >= 0) {
                xSemaphoreTake(mutex_, portMAX_DELAY);
                state_ = HaState::CONNECTING;
                lastError_ = HaError::NONE;
                setDetailLocked("Đang kết nối lại Wi-Fi...");
                xSemaphoreGive(mutex_);
                dataChanged_ = true;
            }
            prevWifiOk_ = false;
            return;
        }

        if (prevWifiOk_) {
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::NO_WIFI;
            setDetailLocked("Mất kết nối Wi-Fi");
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
            setDetailLocked("Chưa kết nối Wi-Fi");
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
        }
        return;
    }

    // Wi-Fi is connected
    const AppSettings& cfg = settings_.get();
    bool hasConfig = (cfg.haUrl[0] != '\0' && cfg.haToken[0] != '\0');
    ParsedUrl u = parseUrl(cfg.haUrl);

    // Ready immediately using NVS-cached active devices — no slow /api/states fetch on boot!
    if (!prevWifiOk_) {
        prevWifiOk_ = true;
        xSemaphoreTake(mutex_, portMAX_DELAY);
        if (hasConfig && u.valid) {
            state_ = HaState::READY;
            lastError_ = HaError::NONE;
            setDetailLocked("Sẵn sàng · REST (%d thiết bị)", entityCount_);
        } else {
            state_ = HaState::IDLE;
            setDetailLocked("Chưa cấu hình HA URL/Token");
        }
        xSemaphoreGive(mutex_);
        dataChanged_ = true;
    }

    // Prioritize instant command execution first
    if (reqToggleIdx_ >= 0) {
        int idx = reqToggleIdx_;
        reqToggleIdx_ = -1;
        if (hasConfig && u.valid) {
            doRestToggleEntity(u, idx);
        }
    }

    // Explicit user-triggered Test or Reload (from Web UI / Menu / CLI)
    if (reqTest_ || reqReload_) {
        bool isTest = reqTest_;
        bool isReload = reqReload_;
        reqTest_ = false;
        reqReload_ = false;

        if (!hasConfig) {
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::NO_CONFIG;
            setDetailLocked("Thiếu HA URL hoặc Token");
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
            return;
        }
        if (!u.valid) {
            xSemaphoreTake(mutex_, portMAX_DELAY);
            state_ = HaState::ERROR;
            lastError_ = HaError::INVALID_URL;
            setDetailLocked("URL phải bắt đầu bằng http:// hoặc https://");
            xSemaphoreGive(mutex_);
            dataChanged_ = true;
            return;
        }

        xSemaphoreTake(mutex_, portMAX_DELAY);
        state_ = HaState::BUSY;
        setDetailLocked(isReload ? "Đang tải danh sách thiết bị..." : "Đang kiểm tra kết nối HA...");
        xSemaphoreGive(mutex_);
        dataChanged_ = true;

        bool ok = true;
        if (isTest) {
            ok = doRestAuthCheck(u);
        }
        if (ok && isReload) {
            doRestFetchEntities(u);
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

bool HAManager::isBusy() const {
    if (reqToggleIdx_ >= 0 || reqTest_ || reqReload_ || reqConfig_) return true;
    return state() == HaState::BUSY;
}

bool HAManager::isWsConnected() const {
    return false;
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
        case HaState::READY:      return "REST OK";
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
