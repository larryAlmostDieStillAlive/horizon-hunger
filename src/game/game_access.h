#pragma once

#include <optional>
#include <string>

#include "core/config.h"
#include "core/crafting.h"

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
    // Sets health to `value` only if it is currently higher (cap, drain, death).
    virtual bool LowerHealthTo(double value) = 0;

    virtual bool MeatSupported() const = 0;
    virtual std::wstring MeatName(int index) const = 0;
    virtual std::wstring Status() const = 0;   // one line for the debug panel
};

}  // namespace hunger
