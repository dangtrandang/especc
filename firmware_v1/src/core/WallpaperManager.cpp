#include "WallpaperManager.h"
#include <FS.h>
using fs::File;
#include <LittleFS.h>
#include <AnimatedGIF.h>
#include <string.h>

namespace {
    constexpr const char* PATH_RGB = "/wall.rgb";
    constexpr const char* PATH_GIF = "/wall.gif";
    constexpr const char* PATH_TMP = "/wall.tmp";

    AnimatedGIF       gGif;
    WallpaperManager* gWallMgr = nullptr;
    File              gUploadFile;

    void* allocBuf(size_t sz) {
        if (psramFound()) {
            void* p = ps_malloc(sz);
            if (p) return p;
        }
        return malloc(sz);
    }

    void gifDrawCallback(GIFDRAW* pDraw) {
        if (!gWallMgr || !pDraw) return;
        int y = pDraw->iY + pDraw->y;
        int xOff = pDraw->iX;
        int w = pDraw->iWidth;
        if (w <= 0) return;

        uint8_t* s = pDraw->pPixels;
        uint16_t* pal = pDraw->pPalette;
        bool hasTrans = (pDraw->ucHasTransparency != 0);
        uint8_t transIdx = pDraw->ucTransparent;
        bool restoreBg = (pDraw->ucDisposalMethod == 2);
        uint16_t bgCol = pal[pDraw->ucBackground];

        for (int i = 0; i < w; ++i) {
            uint8_t idx = s[i];
            if (hasTrans && idx == transIdx) {
                if (restoreBg) {
                    gWallMgr->drawGifPixel(xOff + i, y, bgCol);
                }
                continue;
            }
            gWallMgr->drawGifPixel(xOff + i, y, pal[idx]);
        }
    }
}

bool WallpaperManager::begin() {
    gWallMgr = this;
    fsMounted_ = LittleFS.begin(true);
    if (!fsMounted_) {
        Serial.println("[WALL] LittleFS mount failed!");
        return false;
    }
    Serial.printf("[WALL] LittleFS ready: %u / %u bytes used\n",
                  static_cast<unsigned>(LittleFS.usedBytes()),
                  static_cast<unsigned>(LittleFS.totalBytes()));
    loadFromFs();
    return true;
}

const char* WallpaperManager::typeShort() const {
    switch (mode_) {
        case Mode::STATIC_RGB: return "img";
        case Mode::GIF:        return "gif";
        default:               return "none";
    }
}

size_t WallpaperManager::fsTotal() const {
    return fsMounted_ ? LittleFS.totalBytes() : 0;
}

size_t WallpaperManager::fsUsed() const {
    return fsMounted_ ? LittleFS.usedBytes() : 0;
}

void WallpaperManager::unloadRam() {
    if (gifOpened_) {
        gGif.close();
        gifOpened_ = false;
    }
    if (gifData_) {
        free(gifData_);
        gifData_ = nullptr;
        gifDataLen_ = 0;
    }
    if (gifCanvas_) {
        free(gifCanvas_);
        gifCanvas_ = nullptr;
    }
    gifW_ = 0;
    gifH_ = 0;
    gifNeedsScale_ = false;
    if (frameBuf_) {
        free(frameBuf_);
        frameBuf_ = nullptr;
    }
    mode_ = Mode::NONE;
    fileSize_ = 0;
}

bool WallpaperManager::loadFromFs() {
    unloadRam();
    if (!fsMounted_) return false;

    // 1. Check GIF first
    if (LittleFS.exists(PATH_GIF)) {
        File f = LittleFS.open(PATH_GIF, "r");
        if (f && f.size() > 0 && f.size() <= MAX_GIF_BYTES) {
            size_t sz = f.size();
            gifData_ = static_cast<uint8_t*>(allocBuf(sz));
            frameBuf_ = static_cast<uint16_t*>(allocBuf(RGB565_BYTES));
            if (gifData_ && frameBuf_) {
                size_t rd = f.read(gifData_, sz);
                f.close();
                if (rd == sz) {
                    memset(frameBuf_, 0, RGB565_BYTES);
                    gGif.begin(LITTLE_ENDIAN_PIXELS);
                    if (gGif.open(gifData_, static_cast<int>(sz), gifDrawCallback)) {
                        gifOpened_ = true;
                        gifW_ = gGif.getCanvasWidth();
                        gifH_ = gGif.getCanvasHeight();
                        gifNeedsScale_ = (gifW_ != WIDTH || gifH_ != HEIGHT);

                        if (gifNeedsScale_) {
                            if (gifW_ <= 0 || gifH_ <= 0 ||
                                static_cast<size_t>(gifW_) * static_cast<size_t>(gifH_) > 640U * 480U) {
                                unloadRam();
                                return false;
                            }
                            size_t cBytes = static_cast<size_t>(gifW_) * static_cast<size_t>(gifH_) * 2U;
                            gifCanvas_ = static_cast<uint16_t*>(allocBuf(cBytes));
                            if (!gifCanvas_) {
                                unloadRam();
                                return false;
                            }
                            memset(gifCanvas_, 0, cBytes);
                            buildCoverLut();
                        }

                        mode_ = Mode::GIF;
                        fileSize_ = sz;
                        nextFrameMs_ = 0;
                        // Decode first frame immediately
                        int delayMs = 0;
                        gGif.playFrame(false, &delayMs);
                        if (gifNeedsScale_) blitGifToFrame();
                        nextFrameMs_ = millis() + (delayMs < 40 ? 40 : (delayMs > 500 ? 500 : delayMs));
                        Serial.printf("[WALL] Loaded GIF (%u bytes, %dx%d%s)\n",
                                      static_cast<unsigned>(sz), gifW_, gifH_,
                                      gifNeedsScale_ ? " -> cover 240x135" : "");
                        return true;
                    }
                }
            } else {
                f.close();
            }
            unloadRam();
        } else if (f) {
            f.close();
        }
    }

    // 2. Check static RGB565 image
    if (LittleFS.exists(PATH_RGB)) {
        File f = LittleFS.open(PATH_RGB, "r");
        if (f && f.size() == RGB565_BYTES) {
            frameBuf_ = static_cast<uint16_t*>(allocBuf(RGB565_BYTES));
            if (frameBuf_) {
                size_t rd = f.read(reinterpret_cast<uint8_t*>(frameBuf_), RGB565_BYTES);
                f.close();
                if (rd == RGB565_BYTES) {
                    mode_ = Mode::STATIC_RGB;
                    fileSize_ = RGB565_BYTES;
                    Serial.printf("[WALL] Loaded static RGB565 wallpaper (%u bytes)\n",
                                  static_cast<unsigned>(RGB565_BYTES));
                    return true;
                }
            } else {
                f.close();
            }
            unloadRam();
        } else if (f) {
            f.close();
        }
    }

    return false;
}

void WallpaperManager::buildCoverLut() {
    if (gifW_ <= 0 || gifH_ <= 0) return;

    int srcVisW = gifW_;
    int srcVisH = gifH_;
    int srcOffX = 0;
    int srcOffY = 0;

    if (static_cast<int64_t>(gifW_) * HEIGHT >= static_cast<int64_t>(gifH_) * WIDTH) {
        // GIF is wider than or equal to 16:9 -> fit height, center-crop width
        srcVisW = (gifH_ * WIDTH) / HEIGHT;
        if (srcVisW < 1) srcVisW = 1;
        if (srcVisW > gifW_) srcVisW = gifW_;
        srcOffX = (gifW_ - srcVisW) / 2;
    } else {
        // GIF is taller than 16:9 (e.g. square/vertical) -> fit width, center-crop height
        srcVisH = (gifW_ * HEIGHT) / WIDTH;
        if (srcVisH < 1) srcVisH = 1;
        if (srcVisH > gifH_) srcVisH = gifH_;
        srcOffY = (gifH_ - srcVisH) / 2;
    }

    for (int x = 0; x < WIDTH; ++x) {
        int sx = srcOffX + (x * srcVisW) / WIDTH;
        if (sx < 0) sx = 0;
        if (sx >= gifW_) sx = gifW_ - 1;
        mapX_[x] = static_cast<uint16_t>(sx);
    }
    for (int y = 0; y < HEIGHT; ++y) {
        int sy = srcOffY + (y * srcVisH) / HEIGHT;
        if (sy < 0) sy = 0;
        if (sy >= gifH_) sy = gifH_ - 1;
        mapY_[y] = static_cast<uint16_t>(sy);
    }
}

void WallpaperManager::blitGifToFrame() {
    if (!gifCanvas_ || !frameBuf_ || gifW_ <= 0 || gifH_ <= 0) return;
    for (int y = 0; y < HEIGHT; ++y) {
        const uint16_t* srcRow = gifCanvas_ + static_cast<size_t>(mapY_[y]) * static_cast<size_t>(gifW_);
        uint16_t* dstRow = frameBuf_ + static_cast<size_t>(y) * static_cast<size_t>(WIDTH);
        for (int x = 0; x < WIDTH; ++x) {
            dstRow[x] = srcRow[mapX_[x]];
        }
    }
}

void WallpaperManager::drawGifPixel(int x, int y, uint16_t color) {
    if (gifNeedsScale_) {
        if (!gifCanvas_) return;
        if (x < 0 || x >= gifW_ || y < 0 || y >= gifH_) return;
        gifCanvas_[static_cast<size_t>(y) * static_cast<size_t>(gifW_) + static_cast<size_t>(x)] = color;
    } else {
        if (!frameBuf_) return;
        if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) return;
        frameBuf_[static_cast<size_t>(y) * static_cast<size_t>(WIDTH) + static_cast<size_t>(x)] = color;
    }
}

bool WallpaperManager::tickAnimation() {
    if (mode_ != Mode::GIF || !gifOpened_ || uploading_) return false;
    uint32_t now = millis();
    if (static_cast<int32_t>(now - nextFrameMs_) < 0) return false;

    int delayMs = 0;
    int res = gGif.playFrame(false, &delayMs);
    if (res == 0) {
        // Loop back to frame 0
        gGif.reset();
        gGif.playFrame(false, &delayMs);
    }
    if (gifNeedsScale_) {
        blitGifToFrame();
    }
    if (delayMs < 40) delayMs = 40;
    if (delayMs > 500) delayMs = 500;
    nextFrameMs_ = now + static_cast<uint32_t>(delayMs);
    return true;
}

bool WallpaperManager::drawTo(TFT_eSprite& s) {
    if (mode_ == Mode::NONE || !frameBuf_ || uploading_) return false;
    bool prevSwap = s.getSwapBytes();
    s.setSwapBytes(true);
    s.pushImage(0, 0, WIDTH, HEIGHT, frameBuf_);
    s.setSwapBytes(prevSwap);
    return true;
}

bool WallpaperManager::beginUpload(bool isGif) {
    if (!fsMounted_) return false;
    uploading_ = true;
    uploadIsGif_ = isGif;
    uploadBytes_ = 0;
    uploadError_ = false;

    unloadRam();
    // Free space before writing new file so 192KB LittleFS never fills up
    LittleFS.remove(PATH_RGB);
    LittleFS.remove(PATH_GIF);
    LittleFS.remove(PATH_TMP);

    gUploadFile = LittleFS.open(PATH_TMP, "w");
    if (!gUploadFile) {
        uploadError_ = true;
        uploading_ = false;
        return false;
    }
    return true;
}

bool WallpaperManager::writeUpload(const uint8_t* data, size_t len) {
    if (!uploading_ || uploadError_ || !gUploadFile) return false;
    size_t maxAllowed = uploadIsGif_ ? MAX_GIF_BYTES : RGB565_BYTES;
    if (uploadBytes_ + len > maxAllowed) {
        uploadError_ = true;
        return false;
    }
    size_t w = gUploadFile.write(data, len);
    if (w != len) {
        uploadError_ = true;
        return false;
    }
    uploadBytes_ += w;
    return true;
}

bool WallpaperManager::endUpload(bool ok) {
    if (gUploadFile) {
        gUploadFile.close();
    }
    uploading_ = false;
    if (!ok || uploadError_ || uploadBytes_ == 0) {
        LittleFS.remove(PATH_TMP);
        return false;
    }
    if (!uploadIsGif_ && uploadBytes_ != RGB565_BYTES) {
        LittleFS.remove(PATH_TMP);
        return false;
    }
    const char* dest = uploadIsGif_ ? PATH_GIF : PATH_RGB;
    if (!LittleFS.rename(PATH_TMP, dest)) {
        LittleFS.remove(PATH_TMP);
        return false;
    }
    return loadFromFs();
}

void WallpaperManager::clearCustom() {
    unloadRam();
    if (fsMounted_) {
        LittleFS.remove(PATH_RGB);
        LittleFS.remove(PATH_GIF);
        LittleFS.remove(PATH_TMP);
    }
}
