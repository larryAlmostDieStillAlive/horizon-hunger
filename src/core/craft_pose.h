#pragma once

#include <optional>

namespace hunger {

// The game's EStance values (RTTI enum: -1 INVALID, 0 STANDING, 1 CROUCHING).
constexpr int kStanceNone = -1;  // nothing to request
constexpr int kStanceStand = 0;
constexpr int kStanceCrouch = 1;

// Crafting animation: Aloy crouches while a craft is held and stands up when
// it is crafted or cancelled. If she was already crouching when it started,
// she is left as she was. Without a readable stance nothing is requested.
class CraftPose {
public:
    // Returns the stance to request this tick, or kStanceNone.
    int Update(bool crafting, bool enabled, std::optional<bool> crouchingNow) {
        if (crafting && !active_) {
            active_ = true;
            if (enabled && crouchingNow.has_value() && !*crouchingNow) {
                crouchedByUs_ = true;
                return kStanceCrouch;
            }
            return kStanceNone;
        }
        if (!crafting && active_) {
            active_ = false;
            if (crouchedByUs_) {
                crouchedByUs_ = false;
                return kStanceStand;
            }
        }
        return kStanceNone;
    }

private:
    bool active_ = false;
    bool crouchedByUs_ = false;
};

}  // namespace hunger
