#pragma once

#include <optional>
#include <vector>

#include "core/config.h"

namespace hunger {

// Abstract view of the game inventory so crafting logic is testable.
class MeatInventory {
public:
    virtual ~MeatInventory() = default;
    virtual int MeatTypes() const = 0;
    virtual std::optional<int> Count(int index) = 0;
    virtual bool SetCount(int index, int value) = 0;
};

enum class CraftResult { None, RecipeChanged, Crafted, NotEnoughMeat, Full, Cancelled, WriteFailed, NoRecipe };

struct CraftEvent {
    CraftResult result = CraftResult::None;
    int recipe = -1;               // index into Config::recipes
    double restore = 0.0;          // hunger to queue when Crafted
    std::vector<int> consumed;     // pieces removed per meat type when Crafted
};

int TotalMeat(MeatInventory& inventory);

// One key: tap = select next recipe, hold = craft the selected recipe
// (with a "hold to craft" progress ring like the game's own prompts).
class RationCrafter {
public:
    explicit RationCrafter(const Config& config);
    void SetConfig(const Config& config);

    // `hunger` = current value + queued food.
    CraftEvent Update(bool held, double hunger, double dt, MeatInventory& inventory);

    int Selected() const { return selected_; }  // index into Config::recipes, -1 if none
    double Progress() const;                    // 0..1 while crafting
    bool Crafting() const { return crafting_; }

private:
    void SelectFirstEnabled();
    void SelectNext();

    Config config_;
    int selected_ = -1;
    bool pressed_ = false;
    bool crafting_ = false;
    bool waitRelease_ = false;
    double pressSeconds_ = 0.0;
};

// Detects meat spent by the game itself (cooking, crafting) by watching counts.
// Decreases caused by the mod are announced with ExpectDecrease. Baselines are
// reset whenever a read fails and suppressed after a save load, so loading a
// save with less meat never feeds you.
class MeatUseDetector {
public:
    void Reset();
    void SuppressFor(double seconds) { suppress_ = seconds; Reset(); }
    void ExpectDecrease(int index, int amount);

    // Returns the number of pieces spent by the game for each index.
    std::vector<int> Update(const std::vector<std::optional<int>>& counts, double dt, int maxPerEvent);

private:
    std::vector<std::optional<int>> last_;
    std::vector<int> expected_;
    double suppress_ = 0.0;
};

}  // namespace hunger
