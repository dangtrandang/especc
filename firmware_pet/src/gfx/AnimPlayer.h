#pragma once

#include <stdint.h>
#include "SpriteBank.h"

class AnimPlayer {
public:
    AnimPlayer();

    void play(AnimId anim, bool forceRestart = false);
    // Returns true if the active sprite frame changed on this tick.
    bool update(uint32_t nowMs);

    void setFlipX(bool flip) { flipX_ = flip; }
    bool isFlipX() const { return flipX_; }

    AnimId   currentAnim() const { return currentAnim_; }
    uint8_t  currentGlobalFrame() const { return currentGlobalFrame_; }
    bool     isOneShotFinished() const { return oneShotDone_; }

    // Returns pointer to cached decoded Indexed-8bit pixels (SPRITE_W * SPRITE_H).
    // Automatically decodes PackBits RLE from Flash ONLY when frame changes.
    const uint8_t* decodedPixels();
    uint32_t lastDecodeUs() const { return lastDecodeUs_; }
    uint32_t decodeCount() const { return decodeCount_; }

private:
    struct AnimClip {
        const uint8_t* frames;
        uint8_t        length;
        uint16_t       frameMs;
        bool           loop;
    };

    static const AnimClip& clipFor(AnimId id);
    void decodeRleToCache(uint8_t globalFrame);

    AnimId   currentAnim_        = AnimId::IDLE;
    uint8_t  stepIdx_            = 0;
    uint8_t  currentGlobalFrame_ = 0;
    uint32_t lastStepMs_         = 0;
    bool     flipX_              = false;
    bool     oneShotDone_        = false;

    // Single-frame decoded cache in SRAM (~5.1 KB for 72x72) to avoid
    // repeatedly decoding RLE from Flash on every render pass.
    int16_t  cachedFrameId_      = -1;
    uint32_t lastDecodeUs_       = 0;
    uint32_t decodeCount_        = 0;
    uint8_t  decodedCache_[SpriteBank::SPRITE_W * SpriteBank::SPRITE_H];
};
