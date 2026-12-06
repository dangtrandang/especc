#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

class WallpaperManager {
public:
    static constexpr int WIDTH  = 240;
    static constexpr int HEIGHT = 135;
    static constexpr size_t RGB565_BYTES = WIDTH * HEIGHT * 2; // 64,800 bytes
    static constexpr size_t MAX_GIF_BYTES = 115 * 1024;        // Fits inside 128KB LittleFS

    bool begin();

    bool   hasCustom() const { return mode_ != Mode::NONE; }
    bool   isGif() const { return mode_ == Mode::GIF; }
    const char* typeShort() const;
    size_t fileSize() const { return fileSize_; }
    size_t fsTotal() const;
    size_t fsUsed() const;

    // Upload streaming hooks (called from WebManager)
    bool beginUpload(bool isGif);
    bool writeUpload(const uint8_t* data, size_t len);
    bool endUpload(bool ok);
    void clearCustom();

    // Playback & rendering
    bool tickAnimation();
    bool drawTo(TFT_eSprite& s);

    // Internal AnimatedGIF line callback target
    void drawGifPixel(int x, int y, uint16_t color);

private:
    enum class Mode : uint8_t { NONE = 0, STATIC_RGB, GIF };

    bool loadFromFs();
    void unloadRam();
    void buildCoverLut();
    void blitGifToFrame();

    bool      fsMounted_   = false;
    Mode      mode_        = Mode::NONE;
    size_t    fileSize_    = 0;

    // Frame buffer (240x135 RGB565, allocated in PSRAM when available)
    uint16_t* frameBuf_    = nullptr;
    // Native-resolution GIF canvas for accurate delta/transparency before cover-scaling
    uint16_t* gifCanvas_   = nullptr;
    int       gifW_        = 0;
    int       gifH_        = 0;
    bool      gifNeedsScale_ = false;
    uint16_t  mapX_[WIDTH]   = {};
    uint16_t  mapY_[HEIGHT]  = {};

    // Raw GIF file buffer in RAM for zero-stutter playback
    uint8_t*  gifData_     = nullptr;
    size_t    gifDataLen_  = 0;
    bool      gifOpened_   = false;
    uint32_t  nextFrameMs_ = 0;

    // Upload state
    bool      uploading_   = false;
    bool      uploadIsGif_ = false;
    size_t    uploadBytes_ = 0;
    bool      uploadError_ = false;
};
