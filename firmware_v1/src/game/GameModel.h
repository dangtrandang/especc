#pragma once

#include <Arduino.h>

enum class GameAlertPriority : uint8_t {
    NONE = 0,
    RECRUIT,
    CLAIM,
    EVENT,
    CRISIS
};

enum class GameHapticType : uint8_t {
    NONE = 0,
    CONFIRM,
    ALERT,
    DANGER
};

struct GameEventChoice {
    char id[24]    = "";
    char label[32] = "";
};

struct GameActionItem {
    char cmd[24]         = "";
    char label[36]       = "";
    bool onlineOnly      = false;
    char payloadJson[76] = "{}";
};

struct GameGearItem {
    char    id[40]    = "";
    char    name[32]  = "";
    char    slot[12]  = "";
    int16_t dur       = 0;
    int16_t maxDur    = 0;
    bool    eq        = false;
    char    stats[32] = "";
};

struct GameSnapshot {
    static constexpr uint32_t MAGIC   = 0x52433039UL; // 'RC09'
    static constexpr uint16_t VERSION = 1;

    uint32_t magic   = MAGIC;
    uint16_t version = VERSION;
    bool     valid   = false;

    uint32_t          rev           = 0;
    char              syncHm[8]     = "--:--";
    GameAlertPriority alertPriority = GameAlertPriority::NONE;
    GameHapticType    haptic        = GameHapticType::NONE;
    char              bulletin[84]  = "";

    int16_t water       = 0;
    int16_t food        = 0;
    int16_t power       = 0;
    int16_t defense     = 0;
    bool    hibernating = false;

    bool    hasScav        = false;
    char    scavName[28]   = "";
    char    scavBg[24]     = "";
    char    scavStatus[16] = "";
    int16_t hp             = 0;
    int16_t stam           = 0;
    int16_t rad            = 0;
    int16_t mor            = 0;

    bool    hasExp        = false;
    char    expId[40]     = "";
    char    zoneId[24]    = "";
    char    zoneName[32]  = "";
    char    phase[24]     = "";
    int32_t etaSec        = 0;
    uint8_t pct           = 0;

    bool            hasEvent    = false;
    char            evId[40]    = "";
    char            evTitle[44] = "";
    uint8_t         pageCount   = 0;
    char            pages[4][112] = {};
    uint8_t         choiceCount = 0;
    GameEventChoice choices[3]  = {};

    uint8_t inboxCount     = 0;
    char    inbox[5][80]   = {};

    uint8_t        actionCount = 0;
    GameActionItem actions[8]  = {};

    uint8_t      gearCount = 0;
    GameGearItem gear[6]   = {};
};

struct GameOutboxEntry {
    char     idempotencyKey[48] = "";
    uint32_t clientSeq          = 0;
    char     commandType[24]    = "";
    char     payloadJson[96]    = "{}";
    char     label[32]          = "";
};

struct GameOutboxStore {
    static constexpr uint32_t MAGIC   = 0x52434F42UL; // 'RCOB'
    static constexpr uint16_t VERSION = 1;
    static constexpr uint8_t  MAX_ITEMS = 6;

    uint32_t        magic   = MAGIC;
    uint16_t        version = VERSION;
    uint32_t        nextSeq = 1;
    uint8_t         count   = 0;
    GameOutboxEntry items[MAX_ITEMS] = {};
};
