#pragma once

#include <stdint.h>
#include <TFT_eSPI.h>
#include "AnimPlayer.h"
#include "PetModel.h"
#include "PetBrain.h"

enum class PetMenuAction : uint8_t {
    FEED = 0,
    PET,
    PLAY,
    SLEEP_WAKE,
    INFO,
    COUNT
};

// Stateless-canvas UI renderer: draws directly onto firmware_v1's existing 240x135 TFT_eSprite.
// Holds no pointer/reference to TFT_eSprite and never calls pushSprite() itself.
class PetUI {
public:
    void moveMenu(int8_t delta);
    PetMenuAction selectedAction() const { return selected_; }

    void setStatsOverlay(bool open) { showStatsOverlay_ = open; }
    bool isStatsOverlay() const { return showStatsOverlay_; }

    void showToast(const char* text, bool ok, uint32_t nowMs, uint32_t durationMs = 1800);
    bool isToastActive(uint32_t nowMs) const;

    void setAmbientTempC(float tempC) { ambientTempC_ = tempC; }
    void setBatteryInfo(float volts, int8_t pct) { batteryVolts_ = volts; batteryPct_ = pct; }
    void setNvsSaveCount(uint32_t count) { nvsSaveCount_ = count; }

    // Caller must ensure Smooth Font is unloaded (FontSlot::NONE) before calling
    // and pushCanvas() after calling.
    void render(TFT_eSprite& canvas, const PetModel& model, AnimPlayer& anim, const PetBrain& brain, uint32_t nowMs);

private:
    void drawBackdrop(TFT_eSprite& c, int catCenterX);
    void blitCachedSprite(TFT_eSprite& c, const uint8_t* idxPixels, int dstX, int dstY, bool flipX);
    void drawSleepZzz(TFT_eSprite& c, int catCenterX, int catTopY, uint32_t nowMs);
    void drawTopHud(TFT_eSprite& c, const PetModel& model);
    void drawToast(TFT_eSprite& c, uint32_t nowMs);
    void drawActionMenu(TFT_eSprite& c, const PetModel& model);
    void drawStatsOverlay(TFT_eSprite& c, const PetModel& model);
    void drawMiniBar(TFT_eSprite& c, int x, int y, int w, int h, uint8_t val, uint16_t fillCol);

    PetMenuAction selected_         = PetMenuAction::FEED;
    bool          showStatsOverlay_ = false;
    float         ambientTempC_     = NAN;
    float         batteryVolts_     = NAN;
    int8_t        batteryPct_       = -1;
    uint32_t      nvsSaveCount_     = 0;

    char          toastText_[28]    = {};
    bool          toastOk_          = true;
    uint32_t      toastUntilMs_     = 0;
};
