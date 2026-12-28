#pragma once
// Decides which full save read is a real load.
//
// Game 1.5 reads a whole save every time it is highlighted in the load menu
// (for the preview), also while you are playing. Such a read is only a
// candidate: it is applied when the player disappears (loading screen) and
// comes back. A read while no player is loaded (main menu, loading screen) is
// armed at once. The latest candidate wins: the highlighted save is the one
// you load.

#include <optional>
#include <utility>

namespace hunger {

template <typename Load>
class LoadGate {
public:
    // A candidate read this long before the player disappears still counts
    // (confirm dialog, fade out).
    static constexpr double kArmWindowSeconds = 30.0;

    // `canTell` = the backend can tell the game from menus and loading
    // screens. Without it every full read is applied at once (old behavior).
    void OnFullRead(Load load, double now, bool playerPresent, bool canTell) {
        if (!canTell) {
            ready_ = std::move(load);
            return;
        }
        if (!playerPresent) {
            armed_ = std::move(load);
            candidate_.reset();
        } else {
            candidate_ = std::move(load);
            candidateTime_ = now;
        }
    }

    // Call every tick. Returns the load to apply, once.
    std::optional<Load> Update(double now, bool playerPresent) {
        if (wasPresent_ && !playerPresent) {  // loading screen started
            if (candidate_ && now - candidateTime_ <= kArmWindowSeconds) armed_ = std::move(candidate_);
            candidate_.reset();
        }
        if (!wasPresent_ && playerPresent && armed_) {  // back in the game
            ready_ = std::move(armed_);
            armed_.reset();
        }
        wasPresent_ = playerPresent;
        std::optional<Load> out = std::move(ready_);
        ready_.reset();
        return out;
    }

    bool Pending() const { return armed_.has_value() || candidate_.has_value(); }

private:
    std::optional<Load> candidate_, armed_, ready_;
    double candidateTime_ = 0;
    bool wasPresent_ = false;
};

}  // namespace hunger
