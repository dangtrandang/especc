#include "PetApp.h"
#include <Arduino.h>

PetApp::PetApp(SensorManager& sensors, HapticManager& haptic, PowerManager& power)
    : sensors_(sensors), haptic_(haptic), power_(power) {}

PetRestoreInfo PetApp::begin(const DeepSleepBootInfo& boot) {
    uint32_t now = millis();
    lastBgTickMs_ = now;
    active_ = false;
    imuHeld_ = false;

    model_.begin();
    PetRestoreInfo ri = storage_.beginAndRestore(model_, boot);
    brain_.begin(anim_, now);
    ui_.setNvsSaveCount(storage_.nvsSaveCount());

    if (ri.restoredFromRtc && ri.offlineSecUsed >= 60) {
        char buf[32];
        if (ri.offlineSecUsed >= 3600) {
            snprintf(buf, sizeof(buf), "Vắng %lu giờ!", static_cast<unsigned long>(ri.offlineSecUsed / 3600));
        } else {
            snprintf(buf, sizeof(buf), "Vắng %lu phút!", static_cast<unsigned long>(ri.offlineSecUsed / 60));
        }
        ui_.showToast(buf, true, now, 2500);
    }

    return ri;
}

void PetApp::setImuEnabled(bool enable) {
    if (enable == imuHeld_) return;
    if (enable) {
        if (sensors_.isQmiReady()) {
            sensors_.acquire(SensorManager::CLIENT_PET, SensorManager::SENSOR_QMI8658);
            imuFilter_.reset();
            imuHeld_ = true;
        }
    } else {
        sensors_.release(SensorManager::CLIENT_PET, SensorManager::SENSOR_QMI8658);
        imuHeld_ = false;
    }
}

void PetApp::hapticPulseSafe(uint8_t intensity, uint16_t durationMs, uint16_t cooldownMs) {
    const uint32_t now = millis();
    if (static_cast<int32_t>(now - hapticCooldownEnd_) < 0) {
        return;
    }
    if (intensity == 0 && durationMs == 0) {
        haptic_.confirm();
    } else {
        haptic_.pulse(intensity, durationMs);
    }
    hapticCooldownEnd_ = now + cooldownMs;
}

void PetApp::updateBackground(uint32_t nowMs) {
    // Unsigned subtraction handles 32-bit millis() wrap-around safely (~49.7 days)
    const uint32_t elapsedMs = nowMs - lastBgTickMs_;
    lastBgTickMs_ = nowMs;

    if (elapsedMs > 0) {
        if (elapsedMs > 5000UL) {
            // Long gap (e.g. heavy blocking operation): catch up cleanly in offline steps
            model_.simulateOffline(elapsedMs / 1000UL);
            storage_.markDirty(nowMs);
        } else {
            const float dtSec = static_cast<float>(elapsedMs) / 1000.0f;
            if (model_.tick(dtSec, nowMs)) {
                storage_.markDirty(nowMs);
            }
        }
    }

    // Debounced NVS save (60s after interaction or 15m checkpoint, skips unchanged states)
    if (storage_.update(model_, nowMs)) {
        ui_.setNvsSaveCount(storage_.nvsSaveCount());
    }
}

void PetApp::enter(uint32_t nowMs) {
    // Catch up elapsed time immediately on entry
    updateBackground(nowMs);
    brain_.syncClock(nowMs);
    active_ = true;
    ui_.setStatsOverlay(false);
    ui_.setNvsSaveCount(storage_.nvsSaveCount());
    setImuEnabled(true);
}

void PetApp::exit() {
    ui_.setStatsOverlay(false);
    setImuEnabled(false);
    active_ = false;
}

void PetApp::onPowerStateChanged(bool screenAsleep, bool screenDimmed, uint32_t nowMs) {
    if (!active_) {
        if (imuHeld_) setImuEnabled(false);
        return;
    }
    if (screenAsleep || screenDimmed) {
        // Never leave QMI running at 25 Hz during DIM or SCREEN_OFF
        setImuEnabled(false);
    } else {
        // Screen woke while still inside Pet -> re-acquire QMI 25 Hz
        brain_.syncClock(nowMs);
        setImuEnabled(true);
    }
}

void PetApp::applyActionResult(const ActionResult& res, uint32_t nowMs) {
    if (res.message) {
        ui_.showToast(res.message, res.ok, nowMs);
    }
    if (res.ok) {
        haptic_.confirm();
        storage_.markDirty(nowMs);
    } else if (res.message) {
        haptic_.confirm();
    }
}

void PetApp::executeSelectedAction(uint32_t nowMs) {
    ActionResult res = { false, nullptr };
    switch (ui_.selectedAction()) {
        case PetMenuAction::FEED:
            res = model_.feed(nowMs);
            applyActionResult(res, nowMs);
            break;
        case PetMenuAction::PET:
            res = model_.pet(nowMs);
            applyActionResult(res, nowMs);
            break;
        case PetMenuAction::PLAY:
            res = model_.play(nowMs);
            applyActionResult(res, nowMs);
            break;
        case PetMenuAction::SLEEP_WAKE:
            res = model_.isSleeping() ? model_.wakeUp(nowMs) : model_.sleep(nowMs);
            applyActionResult(res, nowMs);
            break;
        case PetMenuAction::INFO: {
            ui_.setStatsOverlay(true);
            ui_.setNvsSaveCount(storage_.nvsSaveCount());
            PowerStatus ps = power_.readStatus();
            ui_.setBatteryInfo(ps.batteryVoltage, ps.batteryPercent);
            if (sensors_.isBmpReady()) {
                lastOverlayTempC_ = sensors_.data().temperatureC;
                ui_.setAmbientTempC(lastOverlayTempC_);
                sensors_.requestTemporary(SensorManager::SENSOR_BMP280, 1500);
            } else {
                lastOverlayTempC_ = NAN;
            }
            haptic_.pulse(100, 100);
            break;
        }
        default:
            break;
    }
}

bool PetApp::handleInput(InputEvent ev, uint32_t nowMs) {
    if (!active_ || ev == InputEvent::NONE) return false;

    if (ui_.isStatsOverlay()) {
        if (ev == InputEvent::PRESS || ev == InputEvent::LONG_PRESS) {
            ui_.setStatsOverlay(false);
            haptic_.pulse(100, 100);
        }
        return true;
    }

    switch (ev) {
        case InputEvent::ROTATE_RIGHT:
            ui_.moveMenu(+1);
            haptic_.pulse(100, 100);
            return true;
        case InputEvent::ROTATE_LEFT:
            ui_.moveMenu(-1);
            haptic_.pulse(100, 100);
            return true;
        case InputEvent::PRESS:
            executeSelectedAction(nowMs);
            return true;
        case InputEvent::LONG_PRESS:
            // Consistent with firmware_v1 inner-tier apps: LONG_PRESS exits to Carousel
            return false;
        default:
            return false;
    }
}

bool PetApp::updateActive(uint32_t nowMs) {
    if (!active_) return false;

    bool needRedraw = false;

    if (ui_.isStatsOverlay()) {
        if (sensors_.isBmpReady()) {
            const float t = sensors_.data().temperatureC;
            if (!isnan(t) && (isnan(lastOverlayTempC_) || fabsf(t - lastOverlayTempC_) >= 0.1f)) {
                lastOverlayTempC_ = t;
                ui_.setAmbientTempC(t);
                return true;
            }
        }
        return false;
    }

    // 1. QMI8658C motion reactions (25 Hz via CLIENT_PET)
    if (imuHeld_ && sensors_.consumeQmiUpdated()) {
        const SensorData& sd = sensors_.data();
        PetImuFilter::Event mev = imuFilter_.update(sd.ax, sd.ay, sd.az, nowMs);
        if (mev.shaken) {
            ActionResult res = model_.onShake(nowMs);
            if (res.message) {
                brain_.onShakeImpulse(anim_);
                ui_.showToast(res.message, res.ok, nowMs);
                hapticPulseSafe(100, 180, 300); // 180ms pulse with 300ms anti-spam cooldown for IMU shake
                if (res.ok) storage_.markDirty(nowMs);
                needRedraw = true;
            }
        } else if (mev.tiltDir != 0) {
            if (brain_.onTilt(mev.tiltDir, model_, anim_, nowMs)) {
                needRedraw = true;
            }
        }
    }

    // 2. PetBrain & AnimPlayer update
    if (brain_.update(model_, anim_, nowMs)) {
        needRedraw = true;
    }

    // 3. Toast expiry cleanup
    const bool curToast = ui_.isToastActive(nowMs);
    if (prevToastActive_ && !curToast) {
        needRedraw = true;
    }
    prevToastActive_ = curToast;

    // 4. Gentle Zzz phase refresh during Sleep
    if (brain_.isSleeping()) {
        const uint32_t phase = nowMs / 450;
        if (phase != lastZzzPhase_) {
            lastZzzPhase_ = phase;
            needRedraw = true;
        }
    }

    return needRedraw;
}

void PetApp::render(TFT_eSprite& canvas, uint32_t nowMs) {
    ui_.render(canvas, model_, anim_, brain_, nowMs);
}

void PetApp::prepareForDeepSleep() {
    setImuEnabled(false);
    storage_.saveBeforeDeepSleep(model_);
}
