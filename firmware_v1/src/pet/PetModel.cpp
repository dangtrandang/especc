#include "PetModel.h"

float PetModel::clampF(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 100.0f) return 100.0f;
    return v;
}

uint8_t PetModel::toU8(float v) {
    if (v <= 0.0f) return 0;
    if (v >= 100.0f) return 100;
    return static_cast<uint8_t>(v + 0.5f);
}

const char* PetModel::activityName() const {
    switch (activity_) {
        case PetActivity::NONE:     return "NONE";
        case PetActivity::EATING:   return "EATING";
        case PetActivity::PETTING:  return "PETTING";
        case PetActivity::PLAYING:  return "PLAYING";
        case PetActivity::SLEEPING: return "SLEEPING";
        case PetActivity::STARTLED: return "STARTLED";
        default:                    return "?";
    }
}

void PetModel::begin(const PetSimConfig& cfg) {
    cfg_         = cfg;
    hunger_      = 80.0f;
    happiness_   = 78.0f;
    energy_      = 85.0f;
    cleanliness_ = 90.0f;
    affection_   = 35.0f;
    sleeping_    = false;
    activity_    = PetActivity::NONE;
    activityUntilMs_ = 0;

    lastFeedMs_ = 0;
    lastPetMs_ = 0;
    lastPlayMs_ = 0;
    lastShakeMs_ = 0;
    lastShakeRewardMs_ = 0;
}

void PetModel::startTemporaryActivity(PetActivity act, uint32_t durationMs, uint32_t nowMs) {
    activity_ = act;
    activityUntilMs_ = nowMs + durationMs;
}

bool PetModel::tick(float dtSec, uint32_t nowMs) {
    if (dtSec < 0.0f) dtSec = 0.0f;
    if (dtSec > 5.0f) dtSec = 5.0f;

    const uint8_t prevH = hunger();
    const uint8_t prevP = happiness();
    const uint8_t prevE = energy();
    const uint8_t prevC = cleanliness();
    const uint8_t prevA = affection();
    const PetActivity prevAct = activity_;

    if (!sleeping_ && activity_ != PetActivity::NONE &&
        static_cast<int32_t>(nowMs - activityUntilMs_) >= 0) {
        activity_ = PetActivity::NONE;
    }

    const float dtMin = dtSec / 60.0f;
    if (sleeping_) {
        activity_  = PetActivity::SLEEPING;
        energy_    = clampF(energy_ + cfg_.energyRecoverSleepPerMin * dtMin);
        hunger_    = clampF(hunger_ - cfg_.hungerDecaySleepPerMin * dtMin);
        happiness_ = clampF(happiness_ - cfg_.happinessDecaySleepPerMin * dtMin);

        if (energy_ >= 99.0f) {
            sleeping_ = false;
            activity_ = PetActivity::NONE;
        }
    } else {
        hunger_      = clampF(hunger_ - cfg_.hungerDecayPerMin * dtMin);
        energy_      = clampF(energy_ - cfg_.energyDecayPerMin * dtMin);
        cleanliness_ = clampF(cleanliness_ - cfg_.cleanlinessDecayPerMin * dtMin);

        float hapMult = 1.0f;
        if (hunger_ < 20.0f) hapMult += 0.6f;
        if (cleanliness_ < 25.0f) hapMult += 0.4f;
        happiness_ = clampF(happiness_ - cfg_.happinessDecayPerMin * hapMult * dtMin);

        float affMult = (happiness_ < 25.0f || hunger_ < 15.0f) ? 2.0f : 1.0f;
        affection_ = clampF(affection_ - cfg_.affectionDecayPerMin * affMult * dtMin);

        if (energy_ <= 8.0f && activity_ == PetActivity::NONE) {
            sleeping_ = true;
            activity_ = PetActivity::SLEEPING;
        }
    }

    return (hunger() != prevH) || (happiness() != prevP) || (energy() != prevE) ||
           (cleanliness() != prevC) || (affection() != prevA) || (activity_ != prevAct);
}

PetModel::PersistedState PetModel::exportState() const {
    return { hunger(), happiness(), energy(), cleanliness(), affection(), sleeping_ };
}

void PetModel::importState(const PersistedState& st) {
    hunger_      = clampF(static_cast<float>(st.hunger));
    happiness_   = clampF(static_cast<float>(st.happiness));
    energy_      = clampF(static_cast<float>(st.energy));
    cleanliness_ = clampF(static_cast<float>(st.cleanliness));
    affection_   = clampF(static_cast<float>(st.affection));
    sleeping_    = st.sleeping;
    activity_    = sleeping_ ? PetActivity::SLEEPING : PetActivity::NONE;
    activityUntilMs_ = 0;
}

void PetModel::simulateOffline(uint32_t elapsedSec) {
    if (elapsedSec == 0) return;
    if (!sleeping_) {
        activity_ = PetActivity::NONE;
    }

    uint32_t rem = elapsedSec;
    while (rem > 0) {
        const uint32_t stepSec = (rem > 60U) ? 60U : rem;
        const float dtMin = static_cast<float>(stepSec) / 60.0f;

        if (sleeping_) {
            energy_    = clampF(energy_ + cfg_.energyRecoverSleepPerMin * dtMin);
            hunger_    = clampF(hunger_ - cfg_.hungerDecaySleepPerMin * dtMin);
            happiness_ = clampF(happiness_ - cfg_.happinessDecaySleepPerMin * dtMin);
            if (energy_ >= 99.0f) {
                sleeping_ = false;
                activity_ = PetActivity::NONE;
            }
        } else {
            hunger_      = clampF(hunger_ - cfg_.hungerDecayPerMin * dtMin);
            energy_      = clampF(energy_ - cfg_.energyDecayPerMin * dtMin);
            cleanliness_ = clampF(cleanliness_ - cfg_.cleanlinessDecayPerMin * dtMin);

            float hapMult = 1.0f;
            if (hunger_ < 20.0f) hapMult += 0.6f;
            if (cleanliness_ < 25.0f) hapMult += 0.4f;
            happiness_ = clampF(happiness_ - cfg_.happinessDecayPerMin * hapMult * dtMin);

            float affMult = (happiness_ < 25.0f || hunger_ < 15.0f) ? 2.0f : 1.0f;
            affection_ = clampF(affection_ - cfg_.affectionDecayPerMin * affMult * dtMin);

            if (energy_ <= 8.0f) {
                sleeping_ = true;
                activity_ = PetActivity::SLEEPING;
            }
        }
        rem -= stepSec;
    }
}

ActionResult PetModel::feed(uint32_t nowMs) {
    if (sleeping_) {
        return { false, "Đang ngủ..." };
    }
    if (hunger() >= 95) {
        return { false, "No rồi nè!" };
    }
    if (lastFeedMs_ != 0 && (nowMs - lastFeedMs_) < cfg_.feedCooldownMs) {
        return { false, "Đang nhai..." };
    }

    lastFeedMs_  = nowMs;
    hunger_      = clampF(hunger_ + 25.0f);
    happiness_   = clampF(happiness_ + 4.0f);
    cleanliness_ = clampF(cleanliness_ - 3.0f);
    affection_   = clampF(affection_ + 2.0f);
    startTemporaryActivity(PetActivity::EATING, cfg_.eatDurationMs, nowMs);
    return { true, "Ngon quá! +No" };
}

ActionResult PetModel::pet(uint32_t nowMs) {
    if (sleeping_) {
        return { false, "Suỵt, đang ngủ" };
    }
    if (lastPetMs_ != 0 && (nowMs - lastPetMs_) < cfg_.petCooldownMs) {
        return { false, "Từ từ thôi~" };
    }

    lastPetMs_ = nowMs;
    const float affGain = (happiness() >= 95) ? 1.0f : 4.0f;
    happiness_ = clampF(happiness_ + 12.0f);
    affection_ = clampF(affection_ + affGain);
    startTemporaryActivity(PetActivity::PETTING, cfg_.petDurationMs, nowMs);
    return { true, "Gừ gừ~ +Vui" };
}

ActionResult PetModel::play(uint32_t nowMs) {
    if (sleeping_) {
        return { false, "Gọi dậy trước" };
    }
    if (energy() < 20) {
        return { false, "Mệt quá rồi!" };
    }
    if (hunger() < 15) {
        return { false, "Đói quá rồi!" };
    }
    if (lastPlayMs_ != 0 && (nowMs - lastPlayMs_) < cfg_.playCooldownMs) {
        return { false, "Nghỉ xíu đã~" };
    }

    lastPlayMs_  = nowMs;
    happiness_   = clampF(happiness_ + 20.0f);
    affection_   = clampF(affection_ + 5.0f);
    energy_      = clampF(energy_ - 15.0f);
    hunger_      = clampF(hunger_ - 8.0f);
    cleanliness_ = clampF(cleanliness_ - 6.0f);
    startTemporaryActivity(PetActivity::PLAYING, cfg_.playDurationMs, nowMs);
    return { true, "Vui quá! +Chơi" };
}

ActionResult PetModel::sleep(uint32_t nowMs) {
    (void)nowMs;
    if (sleeping_) {
        return { false, "Đang ngủ rồi" };
    }
    if (energy() >= 90) {
        return { false, "Chưa buồn ngủ!" };
    }
    sleeping_ = true;
    activity_ = PetActivity::SLEEPING;
    return { true, "Ngủ ngon nha~" };
}

ActionResult PetModel::wakeUp(uint32_t nowMs) {
    (void)nowMs;
    if (!sleeping_) {
        return { false, "Đang thức rồi" };
    }
    sleeping_ = false;
    activity_ = PetActivity::NONE;
    if (energy() < 25) {
        happiness_ = clampF(happiness_ - 5.0f);
        return { true, "Còn buồn ngủ.." };
    }
    return { true, "Chào buổi sáng!" };
}

ActionResult PetModel::onShake(uint32_t nowMs) {
    if (lastShakeMs_ != 0 && (nowMs - lastShakeMs_) < cfg_.shakeCooldownMs) {
        return { false, nullptr };
    }
    lastShakeMs_ = nowMs;

    if (sleeping_) {
        sleeping_ = false;
        happiness_ = clampF(happiness_ - 3.0f);
        startTemporaryActivity(PetActivity::STARTLED, cfg_.startleDurationMs, nowMs);
        return { true, "Giật mình dậy!" };
    }

    startTemporaryActivity(PetActivity::STARTLED, cfg_.startleDurationMs, nowMs);
    if (lastShakeRewardMs_ == 0 || (nowMs - lastShakeRewardMs_) >= cfg_.shakeRewardWindowMs) {
        lastShakeRewardMs_ = nowMs;
        happiness_ = clampF(happiness_ + 2.0f);
        return { true, "Ối! Giật mình" };
    }
    return { false, "Chóng mặt quá~" };
}
