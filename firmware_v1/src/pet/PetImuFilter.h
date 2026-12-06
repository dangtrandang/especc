#pragma once

#include <stdint.h>
#include <math.h>

// Lightweight QMI8658C motion filter (tilt left/right + shake with hysteresis & cooldown).
// Separated from SensorManager so driver stays generic.
struct PetImuFilter {
    struct Event {
        bool   shaken  = false;
        int8_t tiltDir = 0; // -1 left, +1 right, 0 none
    };

    static constexpr float    TILT_ON_G         = 0.45f;
    static constexpr float    TILT_OFF_G        = 0.22f;
    static constexpr uint32_t TILT_HOLD_MS      = 180;
    static constexpr uint32_t TILT_COOLDOWN_MS  = 1800;

    static constexpr float    SHAKE_DYN_G       = 0.78f;
    static constexpr uint32_t SHAKE_WINDOW_MS   = 320;
    static constexpr uint32_t SHAKE_COOLDOWN_MS = 2500;

    void reset() {
        initialized_    = false;
        activeTiltDir_  = 0;
        candidateDir_   = 0;
        shakeHits_      = 0;
    }

    Event update(float ax, float ay, float az, uint32_t nowMs) {
        Event ev;
        if (isnan(ax) || isnan(ay) || isnan(az)) return ev;

        // 1. Shake detection: dynamic acceleration magnitude | |a| - 1g |
        const float mag = sqrtf(ax * ax + ay * ay + az * az);
        const float dyn = fabsf(mag - 1.0f);
        if (dyn >= SHAKE_DYN_G) {
            if (shakeHits_ == 0 || (nowMs - shakeWindowStartMs_) > SHAKE_WINDOW_MS) {
                shakeWindowStartMs_ = nowMs;
                shakeHits_ = 1;
            } else {
                shakeHits_++;
            }
            if (shakeHits_ >= 2 && (lastShakeFireMs_ == 0 || (nowMs - lastShakeFireMs_) >= SHAKE_COOLDOWN_MS)) {
                lastShakeFireMs_ = nowMs;
                shakeHits_ = 0;
                ev.shaken = true;
                return ev;
            }
        } else if (shakeHits_ > 0 && (nowMs - shakeWindowStartMs_) > SHAKE_WINDOW_MS) {
            shakeHits_ = 0;
        }

        // 2. Low-pass filtered tilt detection (ay verified on TS-ESP32-S3 landscape rotation=1)
        if (!initialized_) {
            tiltLp_ = ay;
            initialized_ = true;
            return ev;
        }
        tiltLp_ = 0.75f * tiltLp_ + 0.25f * ay;

        if (activeTiltDir_ != 0) {
            if (fabsf(tiltLp_) < TILT_OFF_G) {
                activeTiltDir_ = 0;
            }
            return ev;
        }

        int8_t dir = 0;
        if (tiltLp_ > TILT_ON_G)       dir = +1;
        else if (tiltLp_ < -TILT_ON_G) dir = -1;

        if (dir == 0) {
            candidateDir_ = 0;
        } else if (dir != candidateDir_) {
            candidateDir_ = dir;
            candidateSinceMs_ = nowMs;
        } else if ((nowMs - candidateSinceMs_) >= TILT_HOLD_MS &&
                   (lastTiltFireMs_ == 0 || (nowMs - lastTiltFireMs_) >= TILT_COOLDOWN_MS)) {
            activeTiltDir_ = dir;
            lastTiltFireMs_ = nowMs;
            ev.tiltDir = dir;
        }
        return ev;
    }

private:
    bool     initialized_        = false;
    float    tiltLp_             = 0.0f;
    int8_t   activeTiltDir_      = 0;
    int8_t   candidateDir_       = 0;
    uint32_t candidateSinceMs_   = 0;
    uint32_t lastTiltFireMs_     = 0;
    uint8_t  shakeHits_          = 0;
    uint32_t shakeWindowStartMs_ = 0;
    uint32_t lastShakeFireMs_    = 0;
};
