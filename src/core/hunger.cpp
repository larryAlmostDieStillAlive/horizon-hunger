#include "core/hunger.h"

#include <algorithm>

namespace hunger {

const wchar_t* TierName(Tier tier) {
    switch (tier) {
        case Tier::Satiated: return L"SATIATED";
        case Tier::Hungry: return L"HUNGRY";
        case Tier::VeryHungry: return L"VERY HUNGRY";
        case Tier::Starving: return L"STARVING";
        case Tier::Empty: return L"STARVED";
    }
    return L"";
}

Tier TierFor(double hunger, const Config& c) {
    if (hunger <= 0.0) return Tier::Empty;
    if (hunger < c.starving.threshold) return Tier::Starving;
    if (hunger < c.veryHungry.threshold) return Tier::VeryHungry;
    if (hunger < c.hungry.threshold) return Tier::Hungry;
    return Tier::Satiated;
}

DebuffState DebuffsFor(double hunger, const Config& c) {
    DebuffState d;
    d.tier = TierFor(hunger, c);
    if (!c.debuffsEnabled) return d;
    const TierConfig* t = nullptr;
    switch (d.tier) {
        case Tier::Hungry: t = &c.hungry; break;
        case Tier::VeryHungry: t = &c.veryHungry; break;
        case Tier::Starving:
        case Tier::Empty: t = &c.starving; break;
        default: break;
    }
    if (t) {
        d.maxHealthFraction = t->maxHealthFraction;
        d.drainPerMinute = t->drainPerMinute;
        d.vignette = t->vignette;
        d.damageTaken = t->damageTaken;
        d.concentration = t->concentration;
    }
    return d;
}

std::optional<double> ExtraDamageHealth(double prevHp, double hp, double multiplier, double ownDrop) {
    if (multiplier <= 1.0 || hp <= 0.0) return std::nullopt;
    double hit = prevHp - hp - std::max(0.0, ownDrop);
    if (hit < 0.5) return std::nullopt;  // healing, the mod's own drop, or float noise
    return std::max(1.0, hp - hit * (multiplier - 1.0));
}

double DecayPerSecond(const Config& c) { return 100.0 / (c.secondsToEmpty); }

HungerModel::HungerModel(const Config& config) : config_(config), value_(config.startHunger) {}

void HungerModel::SetValue(double value) {
    value_ = std::clamp(value, 0.0, 100.0);
    pending_ = 0.0;
}

void HungerModel::Tick(double seconds, bool active) {
    if (seconds <= 0.0) return;
    // While food is still filling the bar, the bar does not drop (it would eat the food).
    bool feeding = pending_ > 0.0;
    if (feeding) {
        // Feeding keeps going while paused too, like a heal that was already started.
        double add = std::min(pending_, config_.feedRatePerSecond * seconds);
        value_ = std::min(100.0, value_ + add);
        pending_ -= add;
        if (value_ >= 100.0 || pending_ < 1e-9) pending_ = 0.0;
    }
    if (active && !feeding) value_ = std::max(0.0, value_ - DecayPerSecond(config_) * seconds);
}

void HungerModel::Feed(double amount) {
    if (amount <= 0.0) return;
    pending_ = std::min(pending_ + amount, 100.0 - value_);
    if (pending_ <= 0.0) { pending_ = 0.0; return; }
    if (config_.feedRatePerSecond <= 0.0) {  // 0 = instant
        value_ = std::min(100.0, value_ + pending_);
        pending_ = 0.0;
    }
}

HealthAdjustment ApplyDebuffs(double health, double maxHealth, const DebuffState& d, double dt,
                              double floorFraction) {
    HealthAdjustment out;
    if (maxHealth <= 0.0 || health <= 0.0) return out;
    double target = health;
    double cap = d.maxHealthFraction * maxHealth;
    if (target > cap) target = cap;
    if (d.drainPerMinute > 0.0 && dt > 0.0) {
        double floor = floorFraction * maxHealth;
        if (target > floor) target = std::max(floor, target - maxHealth * d.drainPerMinute / 100.0 * dt / 60.0);
    }
    if (target < health - 1e-6) {
        out.write = true;
        out.health = target;
    }
    return out;
}

}  // namespace hunger
