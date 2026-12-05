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

        static uint16_t lineBuf[WallpaperManager::WIDTH];
        uint8_t* s = pDraw->pPixels;
        uint16_t* pal = pDraw->pPalette;

        int drawW = w;
        if (drawW > WallpaperManager::WIDTH) drawW = WallpaperManager::WIDTH;

        if (pDraw->ucHasTransparency) {
            // Only overwrite non-transparent pixels in frameBuf_
            for (int i = 0; i < drawW; ++i) {
                uint8_t idx = s[i];
                if (idx == pDraw->ucTransparent) {
                    lineBuf[i] = 0xFFFF; // sentinel handled below? No, better draw directly
                } else {
                    lineBuf[i] = pal[idx];
                }
            }
        }
        // Handle transparency cleanly by passing raw palette + transparent index directly
        // Actually do per-pixel direct write inside WallpaperManager:
        for (int i = 0; i < drawW; ++i) {
            uint8_t idx = s[i];
            if (pDraw->ucHasTransparency && idx == pDraw->ucTransparent) continue;
            uint16_t c = pal[idx];
            gWallMgr->drawGifLine(y, xOff + i, 1, &c);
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
                        gifOffX_ = (WIDTH - gGif.getCanvasWidth()) / 2;
                        gifOffY_ = (HEIGHT - gGif.getCanvasHeight()) / 2;
                        mode_ = Mode::GIF;
                        fileSize_ = sz;
                        nextFrameMs_ = 0;
                        // Decode first frame immediately
                        int delayMs = 0;
                        gGif.playFrame(false, &delayMs);
                        nextFrameMs_ = millis() + (delayMs < 40 ? 40 : (delayMs > 500 ? 500 : delayMs));
                        Serial.printf("[WALL] Loaded GIF (%u bytes, %dx%d)\n",
                                      static_cast<unsigned>(sz), gGif.getCanvasWidth(), gGif.getCanvasHeight());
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

void WallpaperManager::drawGifLine(int y, int xOff, int width, const uint16_t* pixels) {
    if (!frameBuf_ || !pixels) return;
    int dy = y + gifOffY_;
    if (dy < 0 || dy >= HEIGHT) return;
    int dx = xOff + gifOffX_;
    for (int i = 0; i < width; ++i) {
        int px = dx + i;
        if (px >= 0 && px < WIDTH) {
            frameBuf_[dy * WIDTH + px] = pixels[i];
        }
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
