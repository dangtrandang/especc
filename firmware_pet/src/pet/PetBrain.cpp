#include "PetBrain.h"
#include <Arduino.h>
#include <math.h>

uint32_t PetBrain::randRange(uint32_t lo, uint32_t hi) {
    if (hi <= lo) return lo;
    return lo + (esp_random() % (hi - lo + 1));
}

void PetBrain::begin(AnimPlayer& anim, uint32_t nowMs) {
    posX_ = CENTER_X;
    targetX_ = CENTER_X;
    lastUpdateMs_ = nowMs;
    lastTiltMs_ = 0;
    inBlinkOverlay_ = false;
    setBehaviorState(AnimId::IDLE, anim, nowMs, 4500);
}

void PetBrain::setBehaviorState(AnimId next, AnimPlayer& anim, uint32_t nowMs, uint32_t minHoldMs) {
    if (activeState_ == next && !inBlinkOverlay_) {
        return;
    }
    activeState_ = next;
    inBlinkOverlay_ = false;
    anim.play(next, true);
    stateUntilMs_ = nowMs + minHoldMs;
    if (next == AnimId::IDLE) {
        nextBlinkMs_ = nowMs + randRange(2400, 4800);
    }
}

void PetBrain::onShakeImpulse(AnimPlayer& anim) {
    // Flip facing direction once for a clear startled visual cue
    anim.setFlipX(!anim.isFlipX());
}

bool PetBrain::onTilt(int8_t dir, const PetModel& model, AnimPlayer& anim, uint32_t nowMs) {
    if (dir == 0 || model.isSleeping() || model.activity() != PetActivity::NONE) {
        return false;
    }
    if (lastTiltMs_ != 0 && (nowMs - lastTiltMs_) < 1600) {
        return false; // Cooldown prevents jittery flip-flopping
    }
    lastTiltMs_ = nowMs;

    // Base cat faces right -> flipX = true when looking/moving left
    const bool wantFlipLeft = (dir < 0);
    anim.setFlipX(wantFlipLeft);

    // If healthy enough, take a playful short stroll toward the tilted side
    if (model.energy() >= 25) {
        float dest = posX_ + (dir < 0 ? -34.0f : 34.0f);
        if (dest < MIN_X) dest = MIN_X;
        if (dest > MAX_X) dest = MAX_X;
        if (fabsf(dest - posX_) >= 8.0f) {
            targetX_ = dest;
            activeState_ = AnimId::WALK;
            inBlinkOverlay_ = false;
            anim.play(AnimId::WALK, false);
            stateUntilMs_ = nowMs + 2800;
        }
    }
    return true;
}

bool PetBrain::update(const PetModel& model, AnimPlayer& anim, uint32_t nowMs) {
    const float dtSec = (nowMs >= lastUpdateMs_) ? ((nowMs - lastUpdateMs_) / 1000.0f) : 0.0f;
    lastUpdateMs_ = nowMs;

    bool needRedraw = anim.update(nowMs);
    const int prevX = posX();

    // Priority 1: SLEEP when model is sleeping or energy critically low
    if (model.isSleeping() || model.energy() <= 10) {
        if (activeState_ != AnimId::SLEEP) {
            setBehaviorState(AnimId::SLEEP, anim, nowMs, 2000);
            needRedraw = true;
        }
        return needRedraw;
    }

    // Priority 2: Active player/hardware interaction (EATING, PETTING, PLAYING, STARTLED)
    const PetActivity act = model.activity();
    if (act == PetActivity::PETTING || act == PetActivity::PLAYING ||
        act == PetActivity::EATING  || act == PetActivity::STARTLED) {
        if (activeState_ != AnimId::HAPPY) {
            setBehaviorState(AnimId::HAPPY, anim, nowMs, 1200);
            needRedraw = true;
        }
        return needRedraw;
    }

    // Exiting SLEEP or HAPPY back to IDLE smoothly once activity completes
    if (activeState_ == AnimId::SLEEP || activeState_ == AnimId::HAPPY) {
        setBehaviorState(AnimId::IDLE, anim, nowMs, randRange(3500, 6000));
        return true;
    }

    // Priority 3: WALK motion when strolling
    if (activeState_ == AnimId::WALK) {
        constexpr float WALK_SPEED_PX_S = 34.0f;
        const float diff = targetX_ - posX_;
        const float step = WALK_SPEED_PX_S * dtSec;
        if (fabsf(diff) <= step || static_cast<int32_t>(nowMs - stateUntilMs_) >= 0) {
            posX_ = targetX_;
            setBehaviorState(AnimId::IDLE, anim, nowMs, randRange(4000, 7000));
            needRedraw = true;
        } else {
            posX_ += (diff > 0.0f ? step : -step);
            if (posX() != prevX) needRedraw = true;
        }
        return needRedraw;
    }

    // Priority 4: IDLE default + natural random BLINK + occasional WALK when energetic
    if (inBlinkOverlay_) {
        if (anim.isOneShotFinished()) {
            inBlinkOverlay_ = false;
            anim.play(AnimId::IDLE, true);
            nextBlinkMs_ = nowMs + randRange(2800, 5200);
            needRedraw = true;
        }
        return needRedraw;
    }

    if (static_cast<int32_t>(nowMs - nextBlinkMs_) >= 0) {
        inBlinkOverlay_ = true;
        anim.play(AnimId::BLINK, true);
        return true;
    }

    if (static_cast<int32_t>(nowMs - stateUntilMs_) >= 0) {
        // Walk only when healthy & rested enough; otherwise stay calmly in IDLE
        if (model.energy() >= 30 && model.hunger() >= 20 && (esp_random() % 100) < 65) {
            float cand = CENTER_X;
            for (int tries = 0; tries < 6; ++tries) {
                cand = static_cast<float>(randRange(static_cast<uint32_t>(MIN_X), static_cast<uint32_t>(MAX_X)));
                if (fabsf(cand - posX_) >= 34.0f) break;
            }
            targetX_ = cand;
            anim.setFlipX(targetX_ < posX_);
            setBehaviorState(AnimId::WALK, anim, nowMs, 5500);
            needRedraw = true;
        } else {
            // Stay in IDLE with hysteresis (avoid rapid animation switching)
            stateUntilMs_ = nowMs + randRange(4000, 6500);
        }
    }

    return needRedraw;
}
