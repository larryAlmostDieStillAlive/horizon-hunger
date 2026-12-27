#include "core/crafting.h"

#include <algorithm>

namespace hunger {

int TotalMeat(MeatInventory& inv) {
    int total = 0;
    for (int i = 0; i < inv.MeatTypes(); ++i) {
        auto c = inv.Count(i);
        if (c && *c > 0) total += *c;
    }
    return total;
}

RationCrafter::RationCrafter(const Config& config) : config_(config) { SelectFirstEnabled(); }

void RationCrafter::SetConfig(const Config& config) {
    config_ = config;
    if (selected_ < 0 || selected_ >= (int)config_.recipes.size() || !config_.recipes[selected_].enabled)
        SelectFirstEnabled();
}

void RationCrafter::SelectFirstEnabled() {
    selected_ = -1;
    for (int i = 0; i < (int)config_.recipes.size(); ++i)
        if (config_.recipes[i].enabled) { selected_ = i; return; }
}

void RationCrafter::SelectNext() {
    int n = (int)config_.recipes.size();
    if (n == 0) { selected_ = -1; return; }
    int start = selected_ < 0 ? -1 : selected_;
    for (int step = 1; step <= n; ++step) {
        int i = ((start + step) % n + n) % n;
        if (config_.recipes[i].enabled) { selected_ = i; return; }
    }
    selected_ = -1;
}

double RationCrafter::Progress() const {
    if (!crafting_) return 0.0;
    if (config_.craftHoldSeconds <= 0.0) return 1.0;
    return std::clamp((pressSeconds_ - config_.tapMaxSeconds) / config_.craftHoldSeconds, 0.0, 1.0);
}

CraftEvent RationCrafter::Update(bool held, double hunger, double dt, MeatInventory& inv) {
    CraftEvent ev;
    ev.recipe = selected_;
    if (!config_.craftEnabled) { pressed_ = crafting_ = waitRelease_ = false; return ev; }

    if (!held) {
        bool wasPressed = pressed_;
        bool wasCrafting = crafting_;
        bool tap = wasPressed && !waitRelease_ && !crafting_ && pressSeconds_ <= config_.tapMaxSeconds;
        pressed_ = crafting_ = waitRelease_ = false;
        pressSeconds_ = 0.0;
        if (wasCrafting) { ev.result = CraftResult::Cancelled; return ev; }
        if (tap) {
            SelectNext();
            ev.recipe = selected_;
            ev.result = selected_ < 0 ? CraftResult::NoRecipe : CraftResult::RecipeChanged;
        }
        return ev;
    }

    pressed_ = true;
    if (waitRelease_) return ev;  // one action per key press
    pressSeconds_ += dt;
    if (pressSeconds_ <= config_.tapMaxSeconds) return ev;  // could still be a tap

    if (selected_ < 0) { waitRelease_ = true; ev.result = CraftResult::NoRecipe; return ev; }
    const RecipeConfig& recipe = config_.recipes[selected_];

    if (!crafting_) {
        // Validate when the hold starts so the player gets feedback right away.
        if (hunger >= config_.maxHungerToCraft) { waitRelease_ = true; ev.result = CraftResult::Full; return ev; }
        if (TotalMeat(inv) < recipe.meatCost) { waitRelease_ = true; ev.result = CraftResult::NotEnoughMeat; return ev; }
        crafting_ = true;
    }
    if (Progress() < 1.0) return ev;

    crafting_ = false;
    waitRelease_ = true;

    // Take the recipe cost from the meat types in ini order; roll back on failure.
    std::vector<int> before(inv.MeatTypes(), 0);
    for (int i = 0; i < inv.MeatTypes(); ++i) before[i] = std::max(0, inv.Count(i).value_or(0));
    int total = 0;
    for (int v : before) total += v;
    if (total < recipe.meatCost) { ev.result = CraftResult::NotEnoughMeat; return ev; }

    ev.consumed.assign(inv.MeatTypes(), 0);
    int remaining = recipe.meatCost;
    for (int i = 0; i < inv.MeatTypes() && remaining > 0; ++i) {
        int take = std::min(before[i], remaining);
        if (take == 0) continue;
        if (!inv.SetCount(i, before[i] - take)) {
            for (int j = 0; j < i; ++j)
                if (ev.consumed[j] > 0) inv.SetCount(j, before[j]);
            ev.consumed.clear();
            ev.result = CraftResult::WriteFailed;
            return ev;
        }
        ev.consumed[i] = take;
        remaining -= take;
    }
    ev.result = CraftResult::Crafted;
    ev.restore = recipe.restore;
    return ev;
}

void MeatUseDetector::Reset() {
    last_.clear();
    expected_.clear();
}

void MeatUseDetector::ExpectDecrease(int index, int amount) {
    if (index < 0 || amount <= 0) return;
    if ((int)expected_.size() <= index) expected_.resize(index + 1, 0);
    expected_[index] += amount;
}

std::vector<int> MeatUseDetector::Update(const std::vector<std::optional<int>>& counts, double dt,
                                         int maxPerEvent) {
    std::vector<int> spent(counts.size(), 0);
    if (suppress_ > 0.0) {
        suppress_ -= dt;
        last_ = counts;
        expected_.assign(counts.size(), 0);
        return spent;
    }
    if (last_.size() != counts.size()) {
        last_ = counts;
        expected_.resize(counts.size(), 0);
        return spent;
    }
    if (expected_.size() < counts.size()) expected_.resize(counts.size(), 0);
    for (size_t i = 0; i < counts.size(); ++i) {
        const auto& now = counts[i];
        const auto& before = last_[i];
        if (now && before && *now < *before) {
            int diff = *before - *now;
            int own = std::min(diff, expected_[i]);
            expected_[i] -= own;
            diff -= own;
            // Large jumps are save loads or pointer glitches, not cooking.
            if (diff > 0 && diff <= maxPerEvent) spent[i] = diff;
        }
        last_[i] = now;
    }
    return spent;
}

}  // namespace hunger
