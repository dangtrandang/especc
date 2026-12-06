#pragma once

#include <stdint.h>
#include "AnimPlayer.h"
#include "PetModel.h"

class PetBrain {
public:
    static constexpr float MIN_X    = 46.0f;
    static constexpr float MAX_X    = 194.0f;
    static constexpr float CENTER_X = 120.0f;

    void begin(AnimPlayer& anim, uint32_t nowMs);
    void syncClock(uint32_t nowMs) { lastUpdateMs_ = nowMs; }

    bool update(const PetModel& model, AnimPlayer& anim, uint32_t nowMs);
    bool onTilt(int8_t dir, const PetModel& model, AnimPlayer& anim, uint32_t nowMs);
    void onShakeImpulse(AnimPlayer& anim);

    int  posX() const { return static_cast<int>(posX_ + 0.5f); }
    bool isWalking() const { return activeState_ == AnimId::WALK; }
    bool isSleeping() const { return activeState_ == AnimId::SLEEP; }

private:
    void setBehaviorState(AnimId next, AnimPlayer& anim, uint32_t nowMs, uint32_t minHoldMs);
    uint32_t randRange(uint32_t lo, uint32_t hi);

    AnimId   activeState_    = AnimId::IDLE;
    float    posX_           = CENTER_X;
    float    targetX_        = CENTER_X;
    uint32_t lastUpdateMs_   = 0;

    uint32_t stateUntilMs_   = 0;
    uint32_t nextBlinkMs_    = 0;
    uint32_t lastTiltMs_     = 0;
    bool     inBlinkOverlay_ = false;
};
