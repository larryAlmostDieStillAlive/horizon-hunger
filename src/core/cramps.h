#pragma once

#include <algorithm>
#include <cmath>

#include "core/config.h"

namespace hunger {

// Sickness bar color of the block that holds `sickness`: 0 yellow, 1 purple, 2 red
// (same split as the HUD: SickLowBlocks yellow, SickMidBlocks purple, the rest red).
inline int SicknessColorBand(double sickness, const HudStyle& h) {
    int n = std::max(1, h.blocks);
    double per = 100.0 / n;
    int block = std::clamp((int)std::ceil(std::clamp(sickness, 0.0, 100.0) / per) - 1, 0, n - 1);
    if (block < h.sickLowBlocks) return 0;
    if (block < h.sickLowBlocks + h.sickMidBlocks) return 1;
    return 2;
}

// Hunger block counted from the empty end: 0 = the last block.
inline int HungerBlockFromEnd(double hunger, int blocks) {
    int n = std::max(1, blocks);
    return std::clamp((int)(std::clamp(hunger, 0.0, 100.0) / (100.0 / n)), 0, n - 1);
}

// When Aloy gets a pain cramp. Sickness: always on catching it and on every color
// change upwards, plus every few minutes by color. Hunger: always on entering the last
// blocks, then every few minutes, more often near empty. Periodic cramps keep a gap between them.
class CrampScheduler {
public:
    // dt: seconds of active play. hungerFromEnd: HungerBlockFromEnd, or -1 for none.
    bool Update(double dt, bool sick, double sickness, int hungerFromEnd, const CrampConfig& c) {
        sinceLast_ += dt;
        if (!c.enabled) {
            band_ = -1;
            inHunger_ = false;
            sickTimer_ = hungerTimer_ = 0;
            return false;
        }
        bool fire = false;
        int band = sick && c.sickness ? SicknessColorBand(sickness, hud_) : -1;
        if (band > band_ && c.sicknessOnColorChange) fire = true;  // onset or worse color: always
        band_ = band;
        bool periodic = false;
        if (band >= 0) {
            sickTimer_ += dt;
            if (sickTimer_ >= c.sickEveryMinutes[band] * 60.0) periodic = true;
        } else {
            sickTimer_ = 0;
        }
        bool inHunger = c.hunger && hungerFromEnd >= 0 && hungerFromEnd < c.hungerLastBlocks;
        if (inHunger && !inHunger_) fire = true;  // entered the last blocks: always
        inHunger_ = inHunger;
        if (inHunger) {
            hungerTimer_ += dt;
            if (hungerTimer_ >= c.HungerEverySeconds(hungerFromEnd)) periodic = true;
        } else {
            hungerTimer_ = 0;
        }
        if (periodic && sinceLast_ >= c.minGapSeconds) fire = true;
        if (fire) {
            sinceLast_ = 0;
            if (band >= 0) sickTimer_ = 0;
            hungerTimer_ = 0;
        }
        return fire;
    }
    // Outside active play (menus, loading a save): take the current color without a cramp.
    void Sync(bool sick, double sickness, int hungerFromEnd, const CrampConfig& c) {
        band_ = c.enabled && sick && c.sickness ? SicknessColorBand(sickness, hud_) : -1;
        inHunger_ = c.enabled && c.hunger && hungerFromEnd >= 0 && hungerFromEnd < c.hungerLastBlocks;
    }
    void SetHud(const HudStyle& h) { hud_ = h; }

private:
    HudStyle hud_;
    int band_ = -1;
    bool inHunger_ = false;
    double sickTimer_ = 0, hungerTimer_ = 0;
    double sinceLast_ = 1e9;
};

}  // namespace hunger
