#pragma once

#include "core/config.h"

#include <optional>

namespace hunger {

enum class Tier { Satiated, Hungry, VeryHungry, Starving, Empty };

const wchar_t* TierName(Tier tier);

struct DebuffState {
    Tier tier = Tier::Satiated;
    double maxHealthFraction = 1.0;
    double drainPerMinute = 0.0;
    bool vignette = false;
    double damageTaken = 1.0;    // multiplier on hits (1 = normal)
    double concentration = 1.0;  // Concentration cap, fraction of max (1 = no cap)
};

// Health after a hit when damage taken is raised: the drop from prevHp to hp, less
// the part the mod itself caused (ownDrop: drain, health cap), taken "multiplier" times.
// nullopt when there is nothing to add (no penalty, healing, noise, dead). Never below 1 HP.
std::optional<double> ExtraDamageHealth(double prevHp, double hp, double multiplier, double ownDrop);

Tier TierFor(double hunger, const Config& config);
DebuffState DebuffsFor(double hunger, const Config& config);
// Hunger held by one HUD block (100 / blocks): below it only the last block is left.
inline double LastBlockSize(const Config& c) { return 100.0 / (c.hud.blocks > 0 ? c.hud.blocks : 10); }

// Health for this frame while a bar is in its last block: it slides down to
// 1 HP, a full health bar taking `seconds` (0 = at once). Never raises health.
// Without a known max health the rate comes from the current health.
inline double LastBlockHealth(double health, double maxHealth, double dtSeconds, double seconds) {
    if (health <= 1.0) return health;
    if (seconds <= 0.0) return 1.0;
    double rate = (maxHealth > 0.0 ? maxHealth : health) / seconds;
    double next = health - rate * dtSeconds;
    return next < 1.0 ? 1.0 : next;
}

// Hunger lost per second of active play (100 points over SecondsToEmpty).
double DecayPerSecond(const Config& config);

// Hunger value with a "heal over time" style feeding queue.
// Hunger only decays after the player has been in game for `delay` seconds
// without a break: covers loading screens where the player already exists.
class DecayGate {
public:
    void Restart() { inGameFor_ = 0; }  // e.g. a save was loaded
    bool Update(bool inGame, double dt, double delay) {
        inGameFor_ = inGame ? inGameFor_ + dt : 0;
        return inGame && inGameFor_ >= delay;
    }
    double Waited() const { return inGameFor_; }

private:
    double inGameFor_ = 0;
};

class HungerModel {
public:
    explicit HungerModel(const Config& config);

    void SetConfig(const Config& config) { config_ = config; }

    double Value() const { return value_; }
    // Amount still queued to be added (shown as a light preview on the HUD).
    double Pending() const { return pending_; }
    void SetValue(double value);  // also clears the feeding queue

    // Advances time. `active` = gameplay is running, so hunger decays.
    void Tick(double seconds, bool active);

    // Queues `amount` points, added at FeedRatePerSecond (0 = instant).
    void Feed(double amount);
    bool CanCraft() const { return value_ + pending_ < config_.maxHungerToCraft; }
    bool IsEmpty() const { return value_ <= 0.0 && pending_ <= 0.0; }

private:
    Config config_;
    double value_ = 100.0;
    double pending_ = 0.0;
};

// Result of applying hunger debuffs to the current health value.
struct HealthAdjustment {
    bool write = false;
    double health = 0.0;
};

// Caps health to tier.maxHealthFraction * maxHealth and drains it over time,
// never below drainFloor * maxHealth (only an empty bar kills).
HealthAdjustment ApplyDebuffs(double health, double maxHealth, const DebuffState& debuffs,
                              double dtSeconds, double drainFloorFraction);

}  // namespace hunger
