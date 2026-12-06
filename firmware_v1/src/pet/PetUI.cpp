#include "PetUI.h"
#include "SpriteBank.h"
#include <Arduino.h>
#include <math.h>
#include <string.h>

void PetUI::moveMenu(int8_t delta) {
    constexpr int count = static_cast<int>(PetMenuAction::COUNT);
    int nxt = (static_cast<int>(selected_) + delta) % count;
    if (nxt < 0) nxt += count;
    selected_ = static_cast<PetMenuAction>(nxt);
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
    const int innerW = w - 2;
    const int fillW  = (innerW * static_cast<int>(val)) / 100;
    if (fillW > 0) {
        const uint16_t col = (val < 20) ? c.color565(235, 78, 78) : fillCol;
        c.fillRect(x + 1, y + 1, fillW, h - 2, col);
    }
}

void PetUI::drawBackdrop(TFT_eSprite& c, int catCenterX) {
    const int w = c.width();
    const uint16_t wallCol  = c.color565(26, 30, 44);
    const uint16_t trimCol  = c.color565(64, 52, 46);
    const uint16_t floorCol = c.color565(88, 64, 48);
    const uint16_t shadCol  = c.color565(58, 42, 34);

    c.fillSprite(wallCol);
    c.fillRect(0, 104, w, 2, trimCol);
    c.fillRect(0, 106, w, 10, floorCol);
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
    const uint16_t wallCol = c.color565(26, 30, 44);
    c.setTextDatum(MC_DATUM);
    const int baseX = catCenterX + 28;
    const int baseY = catTopY + 14;
    if (phase >= 1) {
        c.setTextColor(c.color565(180, 210, 255), wallCol, false);
        c.drawString("z", baseX, baseY - static_cast<int>(phase * 2));
    }
    if (phase >= 2) {
        c.setTextColor(c.color565(120, 150, 210), wallCol, false);
        c.drawString("Z", baseX + 10, baseY - 12 - static_cast<int>((phase - 1) * 2));
    }
}

void PetUI::drawTopHud(TFT_eSprite& c, const PetModel& model) {
    const uint16_t barBg = c.color565(18, 20, 32);
    c.fillRect(0, 0, c.width(), 18, barBg);
    c.setTextDatum(ML_DATUM);

    c.setTextColor(c.color565(255, 184, 92), barBg, false);
    c.drawString("No", 4, 9);
    drawMiniBar(c, 24, 5, 50, 8, model.hunger(), c.color565(255, 168, 72));

    c.setTextColor(c.color565(255, 138, 178), barBg, false);
    c.drawString("Vui", 80, 9);
    drawMiniBar(c, 104, 5, 50, 8, model.happiness(), c.color565(255, 118, 168));

    c.setTextColor(c.color565(124, 224, 152), barBg, false);
    c.drawString("NL", 160, 9);
    drawMiniBar(c, 182, 5, 52, 8, model.energy(), c.color565(98, 214, 132));
}

void PetUI::drawToast(TFT_eSprite& c, uint32_t nowMs) {
    if (!isToastActive(nowMs)) return;

    const int tw   = c.textWidth(toastText_);
    const int boxW = tw + 14;
    const int boxX = (c.width() - boxW) / 2;
    const int boxY = 20;

    const uint16_t bgCol  = toastOk_ ? c.color565(32, 68, 52)    : c.color565(88, 34, 34);
    const uint16_t bdrCol = toastOk_ ? c.color565(110, 220, 155) : c.color565(245, 115, 95);
    const uint16_t txtCol = toastOk_ ? c.color565(235, 255, 240) : c.color565(255, 225, 220);

    c.fillRoundRect(boxX, boxY, boxW, 17, 4, bgCol);
    c.drawRoundRect(boxX, boxY, boxW, 17, 4, bdrCol);
    c.setTextDatum(MC_DATUM);
    c.setTextColor(txtCol, bgCol, false);
    c.drawString(toastText_, c.width() / 2, boxY + 9);
}

void PetUI::drawActionMenu(TFT_eSprite& c, const PetModel& model) {
    // 5 equal slots (48px each = 240px total): Ăn | Vuốt | Chơi | Ngủ/Dậy | Xem
    const int y = 115;
    const int h = 20;
    const uint16_t barBg  = c.color565(18, 20, 32);
    const uint16_t selBg  = c.color565(235, 148, 56);
    const uint16_t selTxt = c.color565(20, 16, 14);
    const uint16_t dimTxt = c.color565(185, 192, 212);

    c.fillRect(0, y, c.width(), h, barBg);
    c.drawFastHLine(0, y, c.width(), c.color565(56, 62, 86));

    const char* labels[5] = {
        "Ăn",
        "Vuốt",
        "Chơi",
        model.isSleeping() ? "Dậy" : "Ngủ",
        "Xem"
    };

    c.setTextDatum(MC_DATUM);
    constexpr int slotW = 48;
    for (int i = 0; i < 5; ++i) {
        const int sx = i * slotW;
        const bool isSel = (static_cast<int>(selected_) == i);
        if (isSel) {
            c.fillRoundRect(sx + 2, y + 2, slotW - 4, 16, 3, selBg);
            c.setTextColor(selTxt, selBg, false);
        } else {
            c.setTextColor(dimTxt, barBg, false);
        }
        c.drawString(labels[i], sx + slotW / 2, y + 11);
    }
}

void PetUI::drawStatsOverlay(TFT_eSprite& c, const PetModel& model) {
    const uint16_t bg   = c.color565(18, 22, 34);
    const uint16_t card = c.color565(28, 33, 50);
    const uint16_t bdr  = c.color565(78, 88, 120);

    c.fillSprite(bg);
    c.fillRoundRect(6, 4, 228, 127, 6, card);
    c.drawRoundRect(6, 4, 228, 127, 6, bdr);

    c.setTextDatum(ML_DATUM);
    c.setTextColor(c.color565(255, 204, 102), card, false);
    c.drawString("Mèo Cam", 14, 14);

    char rightInfo[32] = {};
    if (batteryPct_ >= 0) {
        if (!isnan(ambientTempC_)) {
            snprintf(rightInfo, sizeof(rightInfo), "%d%% %.0f°C #%lu",
                     static_cast<int>(batteryPct_), ambientTempC_, static_cast<unsigned long>(nvsSaveCount_));
        } else {
            snprintf(rightInfo, sizeof(rightInfo), "%d%% #%lu",
                     static_cast<int>(batteryPct_), static_cast<unsigned long>(nvsSaveCount_));
        }
    } else if (!isnan(ambientTempC_)) {
        snprintf(rightInfo, sizeof(rightInfo), "USB %.0f°C #%lu",
                 ambientTempC_, static_cast<unsigned long>(nvsSaveCount_));
    } else {
        snprintf(rightInfo, sizeof(rightInfo), "NVS #%lu", static_cast<unsigned long>(nvsSaveCount_));
    }
    c.setTextDatum(MR_DATUM);
    c.setTextColor(c.color565(160, 210, 255), card, false);
    c.drawString(rightInfo, 226, 14);

    struct Row { const char* name; uint8_t val; uint16_t col; };
    const Row rows[5] = {
        { "Độ no",      model.hunger(),      c.color565(255, 168, 72)  },
        { "Vui vẻ",     model.happiness(),   c.color565(255, 118, 168) },
        { "Năng lượng", model.energy(),      c.color565(98, 214, 132)  },
        { "Sạch sẽ",    model.cleanliness(), c.color565(96, 196, 245)  },
        { "Thân thiết", model.affection(),   c.color565(255, 132, 132) },
    };

    for (int i = 0; i < 5; ++i) {
        const int ry = 31 + i * 17;
        c.setTextDatum(ML_DATUM);
        c.setTextColor(TFT_WHITE, card, false);
        c.drawString(rows[i].name, 14, ry);
        drawMiniBar(c, 96, ry - 4, 96, 9, rows[i].val, rows[i].col);

        char vbuf[8];
        snprintf(vbuf, sizeof(vbuf), "%u%%", rows[i].val);
        c.setTextDatum(MR_DATUM);
        c.setTextColor(c.color565(210, 215, 230), card, false);
        c.drawString(vbuf, 226, ry);
    }

    c.setTextDatum(MC_DATUM);
    c.setTextColor(c.color565(150, 160, 185), card, false);
    c.drawString("Nhấn hoặc giữ để quay lại", 120, 121);
}

void PetUI::render(TFT_eSprite& canvas, const PetModel& model, AnimPlayer& anim, const PetBrain& brain, uint32_t nowMs) {
    if (showStatsOverlay_) {
        drawStatsOverlay(canvas, model);
        return;
    }

    const int dispW = SpriteBank::SPRITE_W * SpriteBank::SPRITE_SCALE;
    const int dispH = SpriteBank::SPRITE_H * SpriteBank::SPRITE_SCALE;
    const int catCenterX = brain.posX();
    const int dstX = catCenterX - dispW / 2;
    const int dstY = 113 - dispH; // 72x72 occupies y=41..113 (clear of top HUD 0..17 & menu 116..135)

    drawBackdrop(canvas, catCenterX);

    const uint8_t* pixels = anim.decodedPixels();
    blitCachedSprite(canvas, pixels, dstX, dstY, anim.isFlipX());
    if (brain.isSleeping()) {
        drawSleepZzz(canvas, catCenterX, dstY, nowMs);
    }

    drawTopHud(canvas, model);
    drawToast(canvas, nowMs);
    drawActionMenu(canvas, model);
}
