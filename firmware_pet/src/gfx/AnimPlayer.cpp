#include "AnimPlayer.h"
#include <Arduino.h>
#include <string.h>

namespace {
// Sequence tables referencing global frame indices in SpriteBank::FRAMES
static const uint8_t SEQ_IDLE[]  = { 0, 1, 2, 3 };
static const uint8_t SEQ_BLINK[] = { 4, 5, 4 };
static const uint8_t SEQ_HAPPY[] = { 6, 7, 8, 9 };
static const uint8_t SEQ_WALK[]  = { 10, 11, 12, 13 };
static const uint8_t SEQ_SLEEP[] = { 14, 15, 16, 17 };
} // namespace

AnimPlayer::AnimPlayer() {
    memset(decodedCache_, 0, sizeof(decodedCache_));
    play(AnimId::IDLE, true);
}

const AnimPlayer::AnimClip& AnimPlayer::clipFor(AnimId id) {
    static const AnimClip CLIPS[static_cast<uint8_t>(AnimId::COUNT)] = {
        { SEQ_IDLE,  sizeof(SEQ_IDLE),  250, true  }, // IDLE:  ~4.0 FPS
        { SEQ_BLINK, sizeof(SEQ_BLINK),  75, false }, // BLINK: quick natural blink (one-shot)
        { SEQ_HAPPY, sizeof(SEQ_HAPPY), 135, true  }, // HAPPY: lively bounce ~7.4 FPS
        { SEQ_WALK,  sizeof(SEQ_WALK),  145, true  }, // WALK:  smooth stride ~6.9 FPS
        { SEQ_SLEEP, sizeof(SEQ_SLEEP), 430, true  }, // SLEEP: slow calm breathing ~2.3 FPS
    };
    uint8_t idx = static_cast<uint8_t>(id);
    if (idx >= static_cast<uint8_t>(AnimId::COUNT)) idx = 0;
    return CLIPS[idx];
}

void AnimPlayer::play(AnimId anim, bool forceRestart) {
    if (!forceRestart && anim == currentAnim_ && !oneShotDone_) {
        return;
    }
    currentAnim_ = anim;
    stepIdx_     = 0;
    oneShotDone_ = false;
    lastStepMs_  = millis();
    const AnimClip& clip = clipFor(currentAnim_);
    currentGlobalFrame_ = clip.frames[0];
}

bool AnimPlayer::update(uint32_t nowMs) {
    const AnimClip& clip = clipFor(currentAnim_);
    if (oneShotDone_) {
        return false;
    }
    if ((nowMs - lastStepMs_) < clip.frameMs) {
        return false;
    }
    lastStepMs_ = nowMs;

    uint8_t nextStep = static_cast<uint8_t>(stepIdx_ + 1);
    if (nextStep >= clip.length) {
        if (clip.loop) {
            nextStep = 0;
        } else {
            oneShotDone_ = true;
            return false;
        }
    }

    stepIdx_ = nextStep;
    uint8_t newGlobal = clip.frames[stepIdx_];
    bool changed = (newGlobal != currentGlobalFrame_);
    currentGlobalFrame_ = newGlobal;
    return changed;
}

const uint8_t* AnimPlayer::decodedPixels() {
    if (cachedFrameId_ != static_cast<int16_t>(currentGlobalFrame_)) {
        decodeRleToCache(currentGlobalFrame_);
        cachedFrameId_ = static_cast<int16_t>(currentGlobalFrame_);
    }
    return decodedCache_;
}

void AnimPlayer::decodeRleToCache(uint8_t globalFrame) {
    if (globalFrame >= SpriteBank::TOTAL_FRAMES) {
        memset(decodedCache_, 0, sizeof(decodedCache_));
        return;
    }

    const uint32_t t0 = micros();
    const SpriteBank::RleFrame& rf = SpriteBank::FRAMES[globalFrame];
    const uint8_t* src = rf.data;
    const uint32_t len = rf.size;
    constexpr uint32_t totalPx = static_cast<uint32_t>(SpriteBank::SPRITE_W) * SpriteBank::SPRITE_H;

    uint32_t si = 0;
    uint32_t di = 0;
    while (si < len && di < totalPx) {
        const uint8_t ctrl = src[si++];
        if (ctrl & 0x80) {
            uint32_t count = static_cast<uint32_t>(ctrl & 0x7F) + 2U;
            if (si >= len) break;
            const uint8_t val = src[si++];
            if (di + count > totalPx) count = totalPx - di;
            memset(decodedCache_ + di, val, count);
            di += count;
        } else {
            uint32_t count = static_cast<uint32_t>(ctrl) + 1U;
            if (si + count > len) count = len - si;
            if (di + count > totalPx) count = totalPx - di;
            memcpy(decodedCache_ + di, src + si, count);
            si += count;
            di += count;
        }
    }
    if (di < totalPx) {
        memset(decodedCache_ + di, 0, totalPx - di);
    }

    lastDecodeUs_ = micros() - t0;
    decodeCount_++;
}
