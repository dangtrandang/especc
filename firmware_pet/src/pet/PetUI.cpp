#include "PetUI.h"
#include "gfx/SpriteBank.h"
#include <Arduino.h>
#include <math.h>
#include <string.h>

void PetUI::moveMenu(int8_t delta) {
    constexpr int count = static_cast<int>(MenuAction::COUNT);
    int nxt = (static_cast<int>(selected_) + delta) % count;
    if (nxt < 0) nxt += count;
    selected_ = static_cast<MenuAction>(nxt);
}

void PetUI::showToast(const char* text, bool ok, uint32_t nowMs, uint32_t durationMs) {
    if (!text || text[0] == '\0') return;
    strncpy(toastText_, text, sizeof(toastText_) - 1);
    toastText_[sizeof(toastText_) - 1] = '\0';
    toastOk_ = ok;
    toastUntilMs_ = nowMs + durationMs;
}

bool PetUI::isToastActive(uint32_t nowMs) const {
    return toastText_[0] != '\0' && static_cast<int32_t>(nowMs - toastUntilMs_) < 0;
}

void PetUI::drawMiniBar(TFT_eSprite& c, int x, int y, int w, int h, uint8_t val, uint16_t fillCol) {
    const uint16_t bg  = c.color565(36, 40, 56);
    const uint16_t bdr = c.color565(72, 80, 108);
    c.fillRect(x, y, w, h, bg);
    c.drawRect(x, y, w, h, bdr);
    int innerW = w - 2;
    int fillW  = (innerW * static_cast<int>(val)) / 100;
    if (fillW > 0) {
        uint16_t col = (val < 20) ? c.color565(235, 78, 78) : fillCol;
        c.fillRect(x + 1, y + 1, fillW, h - 2, col);
    }
}

void PetUI::drawBackdrop(TFT_eSprite& c, int catCenterX) {
    const uint16_t wallCol  = c.color565(26, 30, 44);
    const uint16_t trimCol  = c.color565(64, 52, 46);
    const uint16_t floorCol = c.color565(88, 64, 48);
    const uint16_t shadCol  = c.color565(58, 42, 34);

    c.fillSprite(wallCol);
    // Floor strip positioned above bottom menu bar (y=106..115)
    c.fillRect(0, 104, DisplayDriver::WIDTH, 2, trimCol);
    c.fillRect(0, 106, DisplayDriver::WIDTH, 10, floorCol);
    c.fillEllipse(catCenterX, 111, 27, 4, shadCol);
}

void PetUI::blitCachedSprite(TFT_eSprite& c, const uint8_t* idxPixels, int dstX, int dstY, bool flipX) {
    uint16_t* fb = static_cast<uint16_t*>(c.getPointer());
    if (!fb || !idxPixels) return;

    const int fbW = c.width();
    const int fbH = c.height();
    constexpr int srcW = SpriteBank::SPRITE_W;
    constexpr int srcH = SpriteBank::SPRITE_H;
    const uint16_t* pal = SpriteBank::PALETTE;

    for (int sy = 0; sy < srcH; ++sy) {
        const int py = dstY + sy;
        if (py < 0 || py >= fbH) continue;
        const uint8_t* srcRow = idxPixels + sy * srcW;
        uint16_t* dstRow = fb + py * fbW;

        if (!flipX) {
            for (int sx = 0; sx < srcW; ++sx) {
                const uint8_t idx = srcRow[sx];
                if (idx == 0) continue;
                const int px = dstX + sx;
                if (px >= 0 && px < fbW) {
                    dstRow[px] = pal[idx];
                }
            }
        } else {
            for (int sx = 0; sx < srcW; ++sx) {
                const uint8_t idx = srcRow[srcW - 1 - sx];
                if (idx == 0) continue;
                const int px = dstX + sx;
                if (px >= 0 && px < fbW) {
                    dstRow[px] = pal[idx];
                }
            }
        }
    }
}

void PetUI::drawSleepZzz(TFT_eSprite& c, int catCenterX, int catTopY, uint32_t nowMs) {
    const uint32_t phase = (nowMs / 450) % 4;
    c.setTextFont(1);
    c.setTextSize(1);
    const int baseX = catCenterX + 24;
    const int baseY = catTopY + 12;
    if (phase >= 1) {
        c.setTextColor(c.color565(180, 210, 255));
        c.drawString("z", baseX, baseY - static_cast<int>(phase * 2));
    }
    if (phase >= 2) {
        c.setTextColor(c.color565(120, 150, 210));
        c.drawString("Z", baseX + 8, baseY - 10 - static_cast<int>((phase - 1) * 2));
    }
}

void PetUI::drawTopHud(TFT_eSprite& c, const PetModel& model) {
    // Compact 17px top bar with 3 core bars: Food, Happy, Energy (never covers 72x72 cat)
    const uint16_t barBg = c.color565(18, 20, 32);
    c.fillRect(0, 0, DisplayDriver::WIDTH, 17, barBg);
    c.setTextFont(1);
    c.setTextSize(1);

    // Food (Hunger)
    c.setTextColor(c.color565(255, 184, 92), barBg);
    c.drawString("F", 5, 5);
    drawMiniBar(c, 15, 5, 60, 7, model.hunger(), c.color565(255, 168, 72));

    // Happiness
    c.setTextColor(c.color565(255, 138, 178), barBg);
    c.drawString("H", 84, 5);
    drawMiniBar(c, 94, 5, 60, 7, model.happiness(), c.color565(255, 118, 168));

    // Energy
    c.setTextColor(c.color565(124, 224, 152), barBg);
    c.drawString("E", 163, 5);
    drawMiniBar(c, 173, 5, 60, 7, model.energy(), c.color565(98, 214, 132));
}

void PetUI::drawToast(TFT_eSprite& c, uint32_t nowMs) {
    if (!isToastActive(nowMs)) return;

    c.setTextFont(1);
    c.setTextSize(1);
    const int tw = c.textWidth(toastText_);
    const int boxW = tw + 12;
    const int boxX = (DisplayDriver::WIDTH - boxW) / 2;
    const int boxY = 20;

    const uint16_t bgCol  = toastOk_ ? c.color565(32, 68, 52)   : c.color565(88, 34, 34);
    const uint16_t bdrCol = toastOk_ ? c.color565(110, 220, 155) : c.color565(245, 115, 95);
    const uint16_t txtCol = toastOk_ ? c.color565(235, 255, 240) : c.color565(255, 225, 220);

    c.fillRoundRect(boxX, boxY, boxW, 13, 3, bgCol);
    c.drawRoundRect(boxX, boxY, boxW, 13, 3, bdrCol);
    c.setTextColor(txtCol, bgCol);
    c.drawString(toastText_, boxX + 6, boxY + 3);
}

void PetUI::drawActionMenu(TFT_eSprite& c, const PetModel& model) {
    // Clean 19px bottom menu bar: 4 equal slots (60px each = 240px total)
    const int y = 116;
    const int h = 19;
    const uint16_t barBg  = c.color565(18, 20, 32);
    const uint16_t selBg  = c.color565(235, 148, 56);
    const uint16_t selTxt = c.color565(20, 16, 14);
    const uint16_t dimTxt = c.color565(175, 182, 204);

    c.fillRect(0, y, DisplayDriver::WIDTH, h, barBg);
    c.drawFastHLine(0, y, DisplayDriver::WIDTH, c.color565(56, 62, 86));

    const char* labels[4] = {
        "FEED",
        "PET",
        "PLAY",
        model.isSleeping() ? "WAKE" : "SLEEP"
    };

    c.setTextFont(1);
    c.setTextSize(1);
    for (int i = 0; i < 4; ++i) {
        const int sx = i * 60;
        const bool isSel = (static_cast<int>(selected_) == i);
        if (isSel) {
            c.fillRoundRect(sx + 3, y + 3, 54, 14, 3, selBg);
            c.setTextColor(selTxt, selBg);
        } else {
            c.setTextColor(dimTxt, barBg);
        }
        const int tw = c.textWidth(labels[i]);
        c.drawString(labels[i], sx + (60 - tw) / 2, y + 6);
    }
}

void PetUI::drawStatsOverlay(TFT_eSprite& c, const PetModel& model) {
    const uint16_t bg   = c.color565(18, 22, 34);
    const uint16_t card = c.color565(28, 33, 50);
    const uint16_t bdr  = c.color565(78, 88, 120);

    c.fillSprite(bg);
    c.fillRoundRect(8, 6, 224, 123, 6, card);
    c.drawRoundRect(8, 6, 224, 123, 6, bdr);

    c.setTextFont(1);
    c.setTextSize(1);
    c.setTextColor(c.color565(255, 204, 102), card);
    c.drawString("ORANGE CAT", 18, 13);

    char rightInfo[28] = {};
    if (!isnan(batteryVolts_) && batteryVolts_ > 2.8f) {
        if (!isnan(ambientTempC_)) {
            snprintf(rightInfo, sizeof(rightInfo), "%.2fV %.0fC #%lu",
                     batteryVolts_, ambientTempC_, static_cast<unsigned long>(nvsSaveCount_));
        } else {
            snprintf(rightInfo, sizeof(rightInfo), "%.2fV #%lu",
                     batteryVolts_, static_cast<unsigned long>(nvsSaveCount_));
        }
    } else if (!isnan(ambientTempC_)) {
        snprintf(rightInfo, sizeof(rightInfo), "USB %.0fC #%lu",
                 ambientTempC_, static_cast<unsigned long>(nvsSaveCount_));
    } else {
        snprintf(rightInfo, sizeof(rightInfo), "NVS #%lu", static_cast<unsigned long>(nvsSaveCount_));
    }
    c.setTextColor(c.color565(160, 210, 255), card);
    int tw = c.textWidth(rightInfo);
    c.drawString(rightInfo, 222 - tw, 13);

    struct Row { const char* name; uint8_t val; uint16_t col; };
    const Row rows[5] = {
        { "Hunger",      model.hunger(),      c.color565(255, 168, 72)  },
        { "Happiness",   model.happiness(),   c.color565(255, 118, 168) },
        { "Energy",      model.energy(),      c.color565(98, 214, 132)  },
        { "Cleanliness", model.cleanliness(), c.color565(96, 196, 245)  },
        { "Affection",   model.affection(),   c.color565(255, 132, 132) },
    };

    for (int i = 0; i < 5; ++i) {
        const int ry = 30 + i * 17;
        c.setTextColor(TFT_WHITE, card);
        c.drawString(rows[i].name, 18, ry + 1);
        drawMiniBar(c, 92, ry + 1, 102, 9, rows[i].val, rows[i].col);

        char vbuf[8];
        snprintf(vbuf, sizeof(vbuf), "%3u", rows[i].val);
        c.setTextColor(c.color565(210, 215, 230), card);
        c.drawString(vbuf, 200, ry + 1);
    }

    c.setTextColor(c.color565(145, 155, 180), card);
    c.drawString("Click:Back   Hold:DeepSleep", 36, 117);
}

RenderStats PetUI::render(const PetModel& model, AnimPlayer& anim, const PetBrain& brain, uint32_t nowMs) {
    TFT_eSprite& c = display_.canvas();

    const uint32_t t0 = micros();
    if (showStatsOverlay_) {
        drawStatsOverlay(c, model);
        const uint32_t t3 = micros();
        display_.pushCanvas();
        const uint32_t t4 = micros();
        return { t3 - t0, 0, 0, t4 - t3, t4 - t0 };
    }

    const int dispW = SpriteBank::SPRITE_W * SpriteBank::SPRITE_SCALE;
    const int dispH = SpriteBank::SPRITE_H * SpriteBank::SPRITE_SCALE;
    const int catCenterX = brain.posX();
    const int dstX = catCenterX - dispW / 2;
    const int dstY = 113 - dispH; // 72x72 occupies y=41..113 (clear of top HUD 0..17 & menu 116..135)

    drawBackdrop(c, catCenterX);
    const uint32_t t1 = micros();

    const uint8_t* pixels = anim.decodedPixels();
    blitCachedSprite(c, pixels, dstX, dstY, anim.isFlipX());
    if (brain.isSleeping()) {
        drawSleepZzz(c, catCenterX, dstY, nowMs);
    }
    const uint32_t t2 = micros();

    drawTopHud(c, model);
    drawToast(c, nowMs);
    drawActionMenu(c, model);
    const uint32_t t3 = micros();

    display_.pushCanvas();
    const uint32_t t4 = micros();

    return { t1 - t0, t2 - t1, t3 - t2, t4 - t3, t4 - t0 };
}
