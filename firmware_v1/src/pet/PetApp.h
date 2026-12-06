#pragma once

#include <stdint.h>
#include <TFT_eSPI.h>
#include "core/DeepSleepManager.h"
#include "drivers/InputManager.h"
#include "drivers/SensorManager.h"
#include "drivers/HapticManager.h"
#include "drivers/PowerManager.h"
#include "AnimPlayer.h"
#include "PetModel.h"
#include "PetBrain.h"
#include "PetStorage.h"
#include "PetUI.h"
#include "PetImuFilter.h"

// Facade encapsulating the Orange Cat Virtual Pet plugin for firmware_v1.
// Reuses firmware_v1's existing Display canvas, InputManager, SensorManager,
// HapticManager, PowerManager, and DeepSleepManager without duplicating drivers.
class PetApp {
public:
    PetApp(SensorManager& sensors, HapticManager& haptic, PowerManager& power);

    // Must be called BEFORE ClockManager::begin() in setup() so Deep Sleep RTC
    // elapsed time can be captured accurately without modifying system time.
    PetRestoreInfo begin(const DeepSleepBootInfo& boot);

    // Lightweight background tick: updates dt-based stat decay & debounced NVS save only.
    // Zero animation, zero IMU polling, zero rendering when Pet is not active.
    void updateBackground(uint32_t nowMs);

    // App screen lifecycle (called by UIManager when entering/exiting PET_GAME)
    void enter(uint32_t nowMs);
    void exit();

    // Power-state lifecycle for QMI8658C (releases QMI on DIM/SCREEN_OFF, re-acquires on wake if active)
    void onPowerStateChanged(bool screenAsleep, bool screenDimmed, uint32_t nowMs);

    // Handles Encoder input while Pet is active.
    // Returns true if consumed; returns false when LONG_PRESS requests exit back to Carousel.
    bool handleInput(InputEvent ev, uint32_t nowMs);

    // Active-mode update (IMU tilt/shake, PetBrain, AnimPlayer, toast/Zzz expiry).
    // Returns true if UI canvas needs redraw.
    bool updateActive(uint32_t nowMs);

    // Renders Pet scene onto firmware_v1's existing 240x135 TFT_eSprite (caller handles pushCanvas).
    void render(TFT_eSprite& canvas, uint32_t nowMs);

    // Flushes RTC/NVS snapshot & releases QMI before firmware_v1 enters Deep Sleep.
    void prepareForDeepSleep();

    bool isActive() const  { return active_; }
    bool isWalking() const { return active_ && brain_.isWalking(); }
    bool isImuHeld() const { return imuHeld_; }

    const PetModel&   model() const   { return model_; }
    const PetStorage& storage() const { return storage_; }

private:
    void setImuEnabled(bool enable);
    void hapticPulseSafe(uint8_t intensity, uint16_t durationMs, uint16_t cooldownMs);
    void applyActionResult(const ActionResult& res, uint32_t nowMs);
    void executeSelectedAction(uint32_t nowMs);

    SensorManager& sensors_;
    HapticManager& haptic_;
    PowerManager&  power_;

    AnimPlayer     anim_;
    PetModel       model_;
    PetBrain       brain_;
    PetStorage     storage_;
    PetUI          ui_;
    PetImuFilter   imuFilter_;

    bool           active_            = false;
    bool           imuHeld_           = false;
    uint32_t       lastBgTickMs_      = 0;
    uint32_t       hapticCooldownEnd_ = 0;
    bool           prevToastActive_   = false;
    uint32_t       lastZzzPhase_      = 0;
    float          lastOverlayTempC_  = NAN;
};
