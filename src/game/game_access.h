#pragma once

#include <optional>
#include <string>

#include "core/config.h"
#include "core/crafting.h"
#include "core/hunger.h"

namespace hunger {

// Everything the mod needs from the running game. Two implementations:
// NativeGame (code signatures, no setup) and PointerGame (Cheat Engine paths).
class GameAccess : public MeatInventory {
public:
    virtual const wchar_t* Name() const = 0;
    virtual void SetConfig(const Config& config) = 0;
    virtual void Poll(double dt) = 0;          // once per mod tick

    virtual bool HealthSupported() const = 0;  // health can be read and lowered at all
    virtual bool InGame() const = 0;           // a player is loaded (decay runs only then)
    virtual std::optional<double> Health() = 0;
    virtual std::optional<double> MaxHealth() = 0;  // nullopt: unknown, learn it
    // Sets health to `value` only if it is currently higher (death).
    virtual bool LowerHealthTo(double value) = 0;
    // Debuffs to keep applying (cap + drain, see ApplyDebuffs) against the live
    // health and the real elapsed time. `maxHealthHint` is used when the backend
    // cannot read max health itself. DebuffState{} turns them off.
    virtual void SetDebuffs(const DebuffState& debuffs, double floorFraction, double maxHealthHint) = 0;

    virtual bool MeatSupported() const = 0;
    virtual std::wstring MeatName(int index) const = 0;
    virtual std::wstring Status() const = 0;   // one line for the debug panel

    // Crafting animation. nullopt: the stance cannot be read in this backend or build.
    virtual std::optional<bool> Crouching() { return std::nullopt; }
    virtual void RequestStance(int /*stance: 0 standing, 1 crouching*/) {}
    virtual bool FlinchSupported() const { return false; }
    virtual void RequestFlinch(float /*strength*/) {}
    virtual bool SpeechSupported() const { return false; }
    // A hit reaction series on Aloy, by its GGUUID (16 bytes, kept alive by the caller).
    virtual bool ReactionSupported() const { return false; }
    virtual void RequestReaction(const uint8_t* /*series*/, const void* /*damageType*/) {}
    // Concentration (slow-mo bar) held at or below this fraction of its max; < 0 = no cap.
    virtual void SetConcentrationCap(float /*fraction*/) {}
    // Whether game time is frozen (pause menu, map, inventory). nullopt = unknown.
    virtual std::optional<bool> Paused() const { return std::nullopt; }
    virtual void RequestSpeech(const void* /*line*/) {}
};

}  // namespace hunger
