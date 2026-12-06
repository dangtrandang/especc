#include <Arduino.h>
#include <math.h>
#include "board_pins.h"
#include "core/DeepSleepManager.h"
#include "drivers/DisplayDriver.h"
#include "drivers/InputManager.h"
#include "drivers/HapticManager.h"
#include "drivers/SensorManager.h"
#include "gfx/SpriteBank.h"
#include "gfx/AnimPlayer.h"
#include "pet/PetModel.h"
#include "pet/PetBrain.h"
#include "pet/PetUI.h"
#include "pet/PetStorage.h"

static DisplayDriver display;
static InputManager  input;
static HapticManager haptic;
static SensorManager sensors;

static AnimPlayer    animPlayer;
static PetModel      petModel;
static PetBrain      petBrain;
static PetUI         petUI(display);
static PetStorage    petStorage;

static RenderStats   gLastStats = {};
static uint32_t      gLastTickMs = 0;

// 2-tier Power Saving policy for 450mAh LiPo
enum class PowerTier : uint8_t {
    ACTIVE = 0,
    DIM,
    SCREEN_OFF
};

static constexpr uint32_t DIM_TIMEOUT_MS        = 25000UL;   // 25s -> dim backlight to 20%
static constexpr uint32_t SCREEN_OFF_TIMEOUT_MS = 45000UL;   // 45s -> ST7789 SLPIN + QMI sleep + 80MHz
static constexpr uint32_t AUTO_DEEPSLEEP_MS     = 300000UL;  // 5 min after SCREEN_OFF -> Deep Sleep

static PowerTier gPowerTier       = PowerTier::ACTIVE;
static uint32_t  gLastActivityMs  = 0;
static uint32_t  gScreenOffSinceMs = 0;

// Lightweight IMU filter for QMI8658C (tilt left/right + shake with hysteresis & cooldown)
struct ImuFilter {
    bool     initialized     = false;
    float    tiltLp          = 0.0f;
    int8_t   activeTiltDir   = 0;
    int8_t   candidateDir    = 0;
    uint32_t candidateSinceMs = 0;
    uint32_t lastTiltFireMs  = 0;

    uint8_t  shakeHits       = 0;
    uint32_t shakeWindowStartMs = 0;
    uint32_t lastShakeFireMs = 0;

    static constexpr float    TILT_ON_G        = 0.45f;
    static constexpr float    TILT_OFF_G       = 0.22f;
    static constexpr uint32_t TILT_HOLD_MS     = 180;
    static constexpr uint32_t TILT_COOLDOWN_MS = 1800;

    static constexpr float    SHAKE_DYN_G       = 0.78f;
    static constexpr uint32_t SHAKE_WINDOW_MS   = 320;
    static constexpr uint32_t SHAKE_COOLDOWN_MS = 2500;

    struct Event {
        bool   shaken  = false;
        int8_t tiltDir = 0;
    };

    void reset() {
        initialized = false;
        activeTiltDir = 0;
        candidateDir = 0;
        shakeHits = 0;
    }

    Event update(float ax, float ay, float az, uint32_t nowMs) {
        Event ev;
        if (isnan(ax) || isnan(ay) || isnan(az)) return ev;

        const float mag = sqrtf(ax * ax + ay * ay + az * az);
        const float dyn = fabsf(mag - 1.0f);
        if (dyn >= SHAKE_DYN_G) {
            if (shakeHits == 0 || (nowMs - shakeWindowStartMs) > SHAKE_WINDOW_MS) {
                shakeWindowStartMs = nowMs;
                shakeHits = 1;
            } else {
                shakeHits++;
            }
            if (shakeHits >= 2 && (lastShakeFireMs == 0 || (nowMs - lastShakeFireMs) >= SHAKE_COOLDOWN_MS)) {
                lastShakeFireMs = nowMs;
                shakeHits = 0;
                ev.shaken = true;
                return ev;
            }
        } else if (shakeHits > 0 && (nowMs - shakeWindowStartMs) > SHAKE_WINDOW_MS) {
            shakeHits = 0;
        }

        if (!initialized) {
            tiltLp = ay;
            initialized = true;
            return ev;
        }
        tiltLp = 0.75f * tiltLp + 0.25f * ay;

        if (activeTiltDir != 0) {
            if (fabsf(tiltLp) < TILT_OFF_G) {
                activeTiltDir = 0;
            }
            return ev;
        }

        int8_t dir = 0;
        if (tiltLp > TILT_ON_G)       dir = +1;
        else if (tiltLp < -TILT_ON_G) dir = -1;

        if (dir == 0) {
            candidateDir = 0;
        } else if (dir != candidateDir) {
            candidateDir = dir;
            candidateSinceMs = nowMs;
        } else if ((nowMs - candidateSinceMs) >= TILT_HOLD_MS &&
                   (lastTiltFireMs == 0 || (nowMs - lastTiltFireMs) >= TILT_COOLDOWN_MS)) {
            activeTiltDir = dir;
            lastTiltFireMs = nowMs;
            ev.tiltDir = dir;
        }
        return ev;
    }
};

static ImuFilter gImuFilter;

static float sampleBatteryVolts() {
    uint32_t sumMv = 0;
    for (int i = 0; i < 4; ++i) {
        sumMv += analogReadMilliVolts(BoardPins::PIN_BAT_ADC);
    }
    float v = (static_cast<float>(sumMv) / 4000.0f) * BoardPins::BAT_DIVIDER_RATIO;
    // Filter floating ADC noise when no LiPo is attached
    return (v >= 2.8f && v <= 4.5f) ? v : NAN;
}

static const char* powerTierLabel(PowerTier t) {
    switch (t) {
        case PowerTier::ACTIVE:     return "ACTIVE";
        case PowerTier::DIM:        return "DIM";
        case PowerTier::SCREEN_OFF: return "SCREEN_OFF";
        default:                    return "?";
    }
}

static void executeDeepSleep(PowerOffReason reason) {
    Serial.printf("[POWER] Preparing Deep Sleep (reason=%s, epoch=%lld)...\n",
                  DeepSleepManager::reasonLabel(reason),
                  static_cast<long long>(PetStorage::currentEpochSec()));

    // 1. Save RTC snapshot (always) and NVS (only if stats changed since last Flash write)
    bool nvsWritten = petStorage.saveBeforeDeepSleep(petModel);
    Serial.printf("[STORAGE] Pre-sleep flush: RTC=OK, NVS=%s (totalWrites=%lu)\n",
                  nvsWritten ? "WRITTEN" : "SKIPPED_UNCHANGED",
                  static_cast<unsigned long>(petStorage.nvsSaveCount()));
    Serial.flush();

    // 2. Shut down peripherals & park SPI/I2C/Haptic pins cleanly before cutting GPIO21 rail
    sensors.prepareForDeepSleep();
    haptic.prepareForDeepSleep();
    display.prepareForDeepSleep();
    input.prepareForDeepSleep();

    // 3. Hold GPIO21/15 LOW, arm EXT1 ANY_LOW on GPIO16, enter Deep Sleep
    DeepSleepManager::enterDeepSleep(reason);
}

static void wakeToActive(uint32_t nowMs) {
    gLastActivityMs = nowMs;
    gScreenOffSinceMs = 0;

    if (gPowerTier == PowerTier::SCREEN_OFF) {
        setCpuFrequencyMhz(160);
        display.wake();
        if (sensors.isQmiReady()) {
            sensors.acquire(SensorManager::CLIENT_PET_IMU, SensorManager::SENSOR_QMI8658);
            gImuFilter.reset();
        }
        Serial.println("[POWER] Wake SCREEN_OFF -> ACTIVE (160MHz, QMI ON)");
    } else if (gPowerTier == PowerTier::DIM) {
        display.undim();
    }
    gPowerTier = PowerTier::ACTIVE;
}

static void updatePowerTier(uint32_t nowMs) {
    const uint32_t idleMs = nowMs - gLastActivityMs;

    if (gPowerTier == PowerTier::ACTIVE && idleMs >= DIM_TIMEOUT_MS) {
        gPowerTier = PowerTier::DIM;
        display.dim(20);
        Serial.println("[POWER] ACTIVE -> DIM (BL=20%)");
    } else if (gPowerTier == PowerTier::DIM && idleMs >= SCREEN_OFF_TIMEOUT_MS) {
        gPowerTier = PowerTier::SCREEN_OFF;
        gScreenOffSinceMs = nowMs;
        display.sleep();
        sensors.release(SensorManager::CLIENT_PET_IMU, SensorManager::SENSOR_QMI8658);
        setCpuFrequencyMhz(80);
        Serial.println("[POWER] DIM -> SCREEN_OFF (BL=0%, QMI SLEEP, CPU=80MHz)");
    } else if (gPowerTier == PowerTier::SCREEN_OFF &&
               (nowMs - gScreenOffSinceMs) >= AUTO_DEEPSLEEP_MS) {
        executeDeepSleep(PowerOffReason::AUTO_IDLE);
    }
}

static void printStatus() {
    const SensorData& sd = sensors.data();
    const PetRestoreInfo& ri = petStorage.lastRestore();
    float capFps = (gLastStats.totalUs > 0) ? (1000000.0f / static_cast<float>(gLastStats.totalUs)) : 0.0f;
    Serial.println("\n--- ESP32-S3 Tamagotchi Milestone 4 (NVS + Deep Sleep) ---");
    Serial.printf("Stats:   Food=%u Hap=%u Eng=%u Clean=%u Aff=%u | Sleep=%d Act=%s\n",
                  petModel.hunger(), petModel.happiness(), petModel.energy(),
                  petModel.cleanliness(), petModel.affection(),
                  petModel.isSleeping() ? 1 : 0, petModel.activityName());
    Serial.printf("Storage: Restore=%s | Offline=%lus(used=%lus) | NvsWrites=%lu | Epoch=%lld\n",
                  ri.restoredFromRtc ? "RTC" : (ri.restoredFromNvs ? "NVS" : "DEFAULT"),
                  static_cast<unsigned long>(ri.offlineSecRaw),
                  static_cast<unsigned long>(ri.offlineSecUsed),
                  static_cast<unsigned long>(petStorage.nvsSaveCount()),
                  static_cast<long long>(PetStorage::currentEpochSec()));
    Serial.printf("Power:   Tier=%s | CPU=%luMHz | QMI=%s(act=%d) BMP=%s(act=%d, %.1fC)\n",
                  powerTierLabel(gPowerTier),
                  static_cast<unsigned long>(getCpuFrequencyMhz()),
                  sd.qmiReady ? "OK" : "NO", sensors.isQmiActive() ? 1 : 0,
                  sd.bmpReady ? "OK" : "NO", sensors.isBmpActive() ? 1 : 0,
                  isnan(sd.temperatureC) ? 0.0f : sd.temperatureC);
    Serial.printf("Render:  Total=%luus (Blit=%luus Push=%luus, Cap %.1f FPS) | Heap=%luB PSRAM=%luB\n",
                  static_cast<unsigned long>(gLastStats.totalUs),
                  static_cast<unsigned long>(gLastStats.blitUs),
                  static_cast<unsigned long>(gLastStats.pushUs),
                  capFps,
                  static_cast<unsigned long>(ESP.getFreeHeap()),
                  static_cast<unsigned long>(ESP.getFreePsram()));
    Serial.println("Encoder: Rotate=Menu | Click=Action | Hold=Stats (Hold in Stats=DeepSleep)");
    Serial.println("Serial:  s=Status f=Feed p=Pet l=Play z=Sleep w=Wake k=Shake t=+10m n=Save d=DeepSleep r=ResetNVS\n");
}

static void applyActionResult(const ActionResult& res, uint32_t nowMs) {
    if (res.message) {
        petUI.showToast(res.message, res.ok, nowMs);
        Serial.printf("[ACTION] %s -> %s\n", res.ok ? "OK" : "DENY", res.message);
    }
    if (res.ok) {
        haptic.positive();
        petStorage.markDirty(nowMs);
    } else if (res.message) {
        haptic.warn();
    }
}

static bool executeSelectedAction(uint32_t nowMs) {
    ActionResult res = { false, nullptr };
    switch (petUI.selectedAction()) {
        case MenuAction::FEED:       res = petModel.feed(nowMs); break;
        case MenuAction::PET:        res = petModel.pet(nowMs); break;
        case MenuAction::PLAY:       res = petModel.play(nowMs); break;
        case MenuAction::SLEEP_WAKE: res = petModel.isSleeping() ? petModel.wakeUp(nowMs) : petModel.sleep(nowMs); break;
        default: break;
    }
    applyActionResult(res, nowMs);
    return true;
}

static bool handleSerial(uint32_t nowMs) {
    bool redraw = false;
    while (Serial.available()) {
        int ch = Serial.read();
        if (ch == '\r' || ch == '\n') continue;
        wakeToActive(nowMs);
        switch (ch) {
            case 's': case 'S': printStatus(); break;
            case 'f': case 'F': applyActionResult(petModel.feed(nowMs), nowMs); redraw = true; break;
            case 'p': case 'P': applyActionResult(petModel.pet(nowMs), nowMs); redraw = true; break;
            case 'l': case 'L': applyActionResult(petModel.play(nowMs), nowMs); redraw = true; break;
            case 'z': case 'Z': applyActionResult(petModel.sleep(nowMs), nowMs); redraw = true; break;
            case 'w': case 'W': applyActionResult(petModel.wakeUp(nowMs), nowMs); redraw = true; break;
            case 'k': case 'K': {
                ActionResult r = petModel.onShake(nowMs);
                if (r.message) {
                    petBrain.onShakeImpulse(animPlayer);
                    petUI.showToast(r.message, r.ok, nowMs);
                    haptic.warn();
                    if (r.ok) petStorage.markDirty(nowMs);
                    redraw = true;
                }
                break;
            }
            case 't': case 'T': {
                petModel.simulateOffline(600);
                petStorage.markDirty(nowMs);
                petUI.showToast("Sim +10 min", true, nowMs);
                printStatus();
                redraw = true;
                break;
            }
            case 'n': case 'N': {
                bool ok = petStorage.forceSaveNvs(petModel);
                petUI.setNvsSaveCount(petStorage.nvsSaveCount());
                petUI.showToast(ok ? "Saved to NVS!" : "Save failed", ok, nowMs);
                Serial.printf("[STORAGE] Force NVS save: %s (#%lu)\n",
                              ok ? "OK" : "FAIL", static_cast<unsigned long>(petStorage.nvsSaveCount()));
                redraw = true;
                break;
            }
            case 'd': case 'D': {
                executeDeepSleep(PowerOffReason::SERIAL_CLI);
                break;
            }
            case 'r': case 'R': {
                petStorage.clearAll();
                petModel.begin();
                petUI.setNvsSaveCount(0);
                petUI.showToast("Pet Reset!", true, nowMs);
                Serial.println("[STORAGE] Cleared NVS + RTC snapshot, pet reset to defaults.");
                redraw = true;
                break;
            }
            default: break;
        }
    }
    return redraw;
}

void setup() {
    // 1. MUST run before any peripheral init (releases RTC pad holds & classifies wake cause)
    DeepSleepBootInfo boot = DeepSleepManager::earlyBootRecovery();

    // Run active mode at 160MHz (smooth ~45 FPS with lower battery draw than 240MHz)
    setCpuFrequencyMhz(160);

    Serial.begin(115200);
    uint32_t t0 = millis();
    while (!Serial && (millis() - t0 < 1500)) {
        delay(20);
    }

    Serial.printf("\n[BOOT] Wake=%s | Journal=%s | OffCount=%lu | HoldsRel=%d | BtnWait=%d\n",
                  DeepSleepManager::wakeKindLabel(boot.wakeKind),
                  boot.journalValid ? "OK" : "NONE",
                  static_cast<unsigned long>(boot.powerOffCount),
                  boot.holdsReleased ? 1 : 0,
                  boot.waitedBtnRel ? 1 : 0);

    analogReadResolution(12);
    pinMode(BoardPins::PIN_BAT_ADC, INPUT);

    display.begin(85);
    input.begin();
    haptic.begin();
    sensors.begin();

    sensors.setQmiReadIntervalMs(40);
    if (sensors.isQmiReady()) {
        sensors.acquire(SensorManager::CLIENT_PET_IMU, SensorManager::SENSOR_QMI8658);
    }
    if (sensors.isBmpReady()) {
        petUI.setAmbientTempC(sensors.data().temperatureC);
    }

    uint32_t now = millis();
    gLastTickMs = now;
    gLastActivityMs = now;
    gPowerTier = PowerTier::ACTIVE;

    // 2. Initialize PetModel & restore from RTC/NVS with bounded offline time delta
    petModel.begin();
    PetRestoreInfo ri = petStorage.beginAndRestore(petModel, boot);
    petUI.setNvsSaveCount(petStorage.nvsSaveCount());
    petUI.setBatteryVolts(sampleBatteryVolts());

    petBrain.begin(animPlayer, now);

    // Friendly wake toast showing how long the pet slept offline
    if (ri.restoredFromRtc && ri.offlineSecUsed >= 60) {
        char buf[24];
        if (ri.offlineSecUsed >= 3600) {
            snprintf(buf, sizeof(buf), "Away %luh!", static_cast<unsigned long>(ri.offlineSecUsed / 3600));
        } else {
            snprintf(buf, sizeof(buf), "Away %lum!", static_cast<unsigned long>(ri.offlineSecUsed / 60));
        }
        petUI.showToast(buf, true, now, 2200);
    } else if (ri.restoredFromNvs) {
        petUI.showToast("Loaded from NVS", true, now, 1800);
    }

    gLastStats = petUI.render(petModel, animPlayer, petBrain, now);
    haptic.positive();
    printStatus();
}

void loop() {
    uint32_t now = millis();
    haptic.update();
    sensors.update();

    bool needRedraw = handleSerial(now);

    // 1. Real-time FPS-independent simulation tick (continues even during SCREEN_OFF)
    float dtSec = (now >= gLastTickMs) ? ((now - gLastTickMs) / 1000.0f) : 0.0f;
    gLastTickMs = now;
    if (petModel.tick(dtSec, now)) {
        petStorage.markDirty(now);
        if (gPowerTier != PowerTier::SCREEN_OFF) {
            needRedraw = true;
        }
    }

    // 2. Debounced NVS persistence check (60s after interaction or 15m checkpoint)
    if (petStorage.update(petModel, now)) {
        petUI.setNvsSaveCount(petStorage.nvsSaveCount());
        Serial.printf("[STORAGE] Auto-saved to NVS (#%lu)\n",
                      static_cast<unsigned long>(petStorage.nvsSaveCount()));
    }

    // 3. Encoder input
    InputEvent ev = input.poll();
    if (ev != InputEvent::NONE) {
        const bool wasScreenOff = (gPowerTier == PowerTier::SCREEN_OFF);
        wakeToActive(now);

        if (wasScreenOff) {
            // Swallow first wake event so user doesn't accidentally trigger an action
            haptic.click();
            needRedraw = true;
        } else if (petUI.isStatsOverlay()) {
            if (ev == InputEvent::PRESS) {
                petUI.setStatsOverlay(false);
                haptic.click();
                needRedraw = true;
            } else if (ev == InputEvent::LONG_PRESS) {
                // Intentional 2-step manual Deep Sleep (Hold to open Stats -> Hold again to Sleep)
                executeDeepSleep(PowerOffReason::USER_MENU);
            }
        } else {
            if (ev == InputEvent::ROTATE_RIGHT) {
                petUI.moveMenu(+1);
                haptic.click();
                needRedraw = true;
            } else if (ev == InputEvent::ROTATE_LEFT) {
                petUI.moveMenu(-1);
                haptic.click();
                needRedraw = true;
            } else if (ev == InputEvent::PRESS) {
                needRedraw |= executeSelectedAction(now);
            } else if (ev == InputEvent::LONG_PRESS) {
                petUI.setStatsOverlay(true);
                petUI.setBatteryVolts(sampleBatteryVolts());
                petUI.setNvsSaveCount(petStorage.nvsSaveCount());
                haptic.click();
                if (sensors.isBmpReady()) {
                    sensors.requestTemporary(SensorManager::SENSOR_BMP280, 1500);
                }
                needRedraw = true;
            }
        }
    }

    // 4. Power tier transitions (ACTIVE -> DIM -> SCREEN_OFF -> AUTO DEEP SLEEP)
    updatePowerTier(now);

    // When screen is off, skip IMU/UI rendering and sleep loopTask at 4Hz (instant ISR wake)
    if (gPowerTier == PowerTier::SCREEN_OFF) {
        uint32_t waitMs = haptic.isActive() ? 10 : 250;
        input.waitForEvent(waitMs);
        return;
    }

    // Refresh ambient temp while Stats overlay is open
    if (petUI.isStatsOverlay() && sensors.isBmpReady()) {
        petUI.setAmbientTempC(sensors.data().temperatureC);
    }

    // 5. QMI8658C IMU motion reactions (only while screen is ON and on main pet view)
    if (sensors.consumeQmiUpdated() && !petUI.isStatsOverlay()) {
        const SensorData& sd = sensors.data();
        ImuFilter::Event mev = gImuFilter.update(sd.ax, sd.ay, sd.az, now);
        if (mev.shaken) {
            wakeToActive(now);
            ActionResult res = petModel.onShake(now);
            if (res.message) {
                petBrain.onShakeImpulse(animPlayer);
                petUI.showToast(res.message, res.ok, now);
                haptic.warn();
                if (res.ok) petStorage.markDirty(now);
                Serial.printf("[IMU] SHAKE -> %s\n", res.message);
                needRedraw = true;
            }
        } else if (mev.tiltDir != 0) {
            if (petBrain.onTilt(mev.tiltDir, petModel, animPlayer, now)) {
                gLastActivityMs = now;
                if (gPowerTier == PowerTier::DIM) wakeToActive(now);
                Serial.printf("[IMU] TILT %s\n", mev.tiltDir < 0 ? "LEFT" : "RIGHT");
                needRedraw = true;
            }
        }
    }

    // 6. PetBrain & UI render
    if (petBrain.update(petModel, animPlayer, now)) {
        needRedraw = true;
    }

    static bool prevToastActive = false;
    bool curToastActive = petUI.isToastActive(now);
    if (prevToastActive && !curToastActive) {
        needRedraw = true;
    }
    prevToastActive = curToastActive;

    static uint32_t lastZzzPhase = 0;
    if (petBrain.isSleeping() && !petUI.isStatsOverlay()) {
        uint32_t phase = now / 450;
        if (phase != lastZzzPhase) {
            lastZzzPhase = phase;
            needRedraw = true;
        }
    }

    if (needRedraw) {
        gLastStats = petUI.render(petModel, animPlayer, petBrain, now);
    }

    uint32_t waitMs = petBrain.isWalking() ? 20 : 25;
    if (haptic.isActive() && waitMs > 10) {
        waitMs = 10;
    }
    input.waitForEvent(waitMs);
}
