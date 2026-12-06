#pragma once

#include <stdint.h>
#include "drivers/DisplayDriver.h"
#include "gfx/AnimPlayer.h"
#include "pet/PetModel.h"
#include "pet/PetBrain.h"

enum class MenuAction : uint8_t {
    FEED = 0,
    PET,
    PLAY,
    SLEEP_WAKE,
    COUNT
};

struct RenderStats {
    uint32_t bgUs;
    uint32_t blitUs;
    uint32_t hudUs;
    uint32_t pushUs;
    uint32_t totalUs;
};

class PetUI {
public:
    explicit PetUI(DisplayDriver& display) : display_(display) {}

    // Menu selection helpers
    void moveMenu(int8_t delta);
    MenuAction selectedAction() const { return selected_; }

    // Stats detail overlay (toggled via Encoder long-press)
    void setStatsOverlay(bool open) { showStatsOverlay_ = open; }
    bool isStatsOverlay() const { return showStatsOverlay_; }

    // Visual toast banner for action feedback (ok = positive color, !ok = warning color)
    void showToast(const char* text, bool ok, uint32_t nowMs, uint32_t durationMs = 1800);
    bool isToastActive(uint32_t nowMs) const;

    // Optional ambient temperature & battery/NVS summary inside Stats overlay
    void setAmbientTempC(float tempC) { ambientTempC_ = tempC; }
    void setBatteryVolts(float volts) { batteryVolts_ = volts; }
    void setNvsSaveCount(uint32_t count) { nvsSaveCount_ = count; }

    RenderStats render(const PetModel& model, AnimPlayer& anim, const PetBrain& brain, uint32_t nowMs);

private:
    void drawBackdrop(TFT_eSprite& c, int catCenterX);
    void blitCachedSprite(TFT_eSprite& c, const uint8_t* idxPixels, int dstX, int dstY, bool flipX);
    void drawSleepZzz(TFT_eSprite& c, int catCenterX, int catTopY, uint32_t nowMs);
    void drawTopHud(TFT_eSprite& c, const PetModel& model);
    void drawToast(TFT_eSprite& c, uint32_t nowMs);
    void drawActionMenu(TFT_eSprite& c, const PetModel& model);
    void drawStatsOverlay(TFT_eSprite& c, const PetModel& model);
    void drawMiniBar(TFT_eSprite& c, int x, int y, int w, int h, uint8_t val, uint16_t fillCol);

    DisplayDriver& display_;
    MenuAction     selected_         = MenuAction::FEED;
    bool           showStatsOverlay_ = false;
    float          ambientTempC_     = NAN;
    float          batteryVolts_     = NAN;
    uint32_t       nvsSaveCount_     = 0;

    char           toastText_[28]    = {};
    bool           toastOk_          = true;
    uint32_t       toastUntilMs_     = 0;
};
