#pragma once

#include <stdint.h>

enum class PetActivity : uint8_t {
    NONE = 0,
    EATING,
    PETTING,
    PLAYING,
    SLEEPING,
    STARTLED
};

struct ActionResult {
    bool ok;
    const char* message;
};

// Centralized tuning parameters (points per minute) for easy balancing
struct PetSimConfig {
    // Awake decay rates (points per minute)
    float hungerDecayPerMin      = 1.20f;
    float happinessDecayPerMin   = 0.80f;
    float energyDecayPerMin      = 0.90f;
    float cleanlinessDecayPerMin = 0.40f;
    float affectionDecayPerMin   = 0.15f;

    // Sleep rates (points per minute)
    float energyRecoverSleepPerMin = 4.50f;
    float hungerDecaySleepPerMin   = 0.40f;
    float happinessDecaySleepPerMin = 0.20f;

    // Action cooldowns (ms) to prevent spam
    uint32_t feedCooldownMs  = 4000;
    uint32_t petCooldownMs   = 3000;
    uint32_t playCooldownMs  = 5000;
    uint32_t shakeCooldownMs = 6000;
    uint32_t shakeRewardWindowMs = 15000; // No stat bonus if shaken repeatedly within 15s

    // Activity durations (ms)
    uint32_t eatDurationMs     = 2200;
    uint32_t petDurationMs     = 2200;
    uint32_t playDurationMs    = 2800;
    uint32_t startleDurationMs = 1600;
};

class PetModel {
public:
    void begin(const PetSimConfig& cfg = PetSimConfig());

    // Advance simulation by real elapsed time dtSec (FPS-independent).
    // Returns true if any displayed uint8_t stat or activity changed.
    bool tick(float dtSec, uint32_t nowMs);

    // Offline catch-up simulation (e.g. after waking from Deep Sleep).
    // Steps in 60s chunks so auto-sleep / auto-wake transitions remain accurate.
    void simulateOffline(uint32_t elapsedSec);

    // Persistence state import/export
    struct PersistedState {
        uint8_t hunger;
        uint8_t happiness;
        uint8_t energy;
        uint8_t cleanliness;
        uint8_t affection;
        bool    sleeping;
    };
    PersistedState exportState() const;
    void importState(const PersistedState& st);

    // Player actions with validity checks & anti-spam cooldowns
    ActionResult feed(uint32_t nowMs);
    ActionResult pet(uint32_t nowMs);
    ActionResult play(uint32_t nowMs);
    ActionResult sleep(uint32_t nowMs);
    ActionResult wakeUp(uint32_t nowMs);

    // Hardware motion event (anti-spam protected)
    ActionResult onShake(uint32_t nowMs);

    // Stat getters (clamped 0..100)
    uint8_t hunger() const      { return toU8(hunger_); }
    uint8_t happiness() const   { return toU8(happiness_); }
    uint8_t energy() const      { return toU8(energy_); }
    uint8_t cleanliness() const { return toU8(cleanliness_); }
    uint8_t affection() const   { return toU8(affection_); }

    PetActivity activity() const { return activity_; }
    bool isSleeping() const      { return sleeping_; }
    const char* activityName() const;

    const PetSimConfig& config() const { return cfg_; }

private:
    static float clampF(float v);
    static uint8_t toU8(float v);
    void startTemporaryActivity(PetActivity act, uint32_t durationMs, uint32_t nowMs);

    PetSimConfig cfg_;

    // Internal float accumulators so sub-second dtSec updates stay accurate
    float hunger_      = 80.0f;
    float happiness_   = 78.0f;
    float energy_      = 85.0f;
    float cleanliness_ = 90.0f;
    float affection_   = 35.0f;

    bool        sleeping_         = false;
    PetActivity activity_         = PetActivity::NONE;
    uint32_t    activityUntilMs_  = 0;

    // Anti-spam timestamps
    uint32_t lastFeedMs_        = 0;
    uint32_t lastPetMs_         = 0;
    uint32_t lastPlayMs_        = 0;
    uint32_t lastShakeMs_       = 0;
    uint32_t lastShakeRewardMs_ = 0;
};
