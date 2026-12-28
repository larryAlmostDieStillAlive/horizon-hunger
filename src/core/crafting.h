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

// `count` pieces taken from the first items of `anyOf` (inventory indices) you have.
struct Ingredient {
    std::vector<int> anyOf;
    int count = 1;
    std::wstring label;            // e.g. "Wild Meat", "green meat"
};

// Something the craft key can make: a food ration or a medicine dose.
struct CraftOption {
    std::wstring name;
    bool medicine = false;
    int recipe = -1;               // index into Config::recipes (food) or dose 0..2 (medicine)
    double amount = 0.0;           // hunger added or sickness removed
    std::vector<Ingredient> parts;
};

struct CraftEvent {
    CraftResult result = CraftResult::None;
    int option = -1;               // index into the options passed to Update
    bool medicine = false;
    double amount = 0.0;           // hunger to queue / sickness to cure when Crafted
    std::vector<int> consumed;     // pieces removed per inventory index when Crafted
};

int TotalMeat(MeatInventory& inventory);

// Items one craft asks for: count x [Crafting] CostCoefficient, rounded to a
// whole number and never below 1 (a coefficient of 0 does not make crafts free).
int ScaledCount(int count, double coefficient);

// Pieces to take per inventory index to pay for `option`; false when short.
// `have` (optional) receives how many portions of the option you could pay for.
bool PlanCost(const CraftOption& option, MeatInventory& inventory, std::vector<int>* take, int* have = nullptr);

// The food rations (Low/Mid/High) with their ingredients for the current hunger:
// see FoodConfig. When the backend has no item list (pointer mode), any meat counts.
std::vector<CraftOption> FoodOptions(const Config& config, double hunger, MeatInventory& inventory);
// Medicine doses for a disease (tier 1..4) whose cure is inventory index `cure`.
std::vector<CraftOption> MedicineOptions(const Config& config, int tier, int cure, const std::wstring& cureName);

// One key: tap = select next option, hold = craft the selected one
// (with a "hold to craft" progress ring like the game's own prompts).
class RationCrafter {
public:
    explicit RationCrafter(const Config& config);
    void SetConfig(const Config& config);

    // `hunger` = current value + queued food. `options` may change between
    // calls (medicine appears while sick); the selection is kept by position.
    CraftEvent Update(bool held, const std::vector<CraftOption>& options, double hunger, double dt,
                      MeatInventory& inventory);

    int Selected() const { return selected_; }  // index into the last options, -1 if none
    double Progress() const;                    // 0..1 while crafting
    bool Crafting() const { return crafting_; }
    const Config& GetConfig() const { return config_; }

private:
    Config config_;
    int selected_ = 0;
    bool pressed_ = false;
    bool crafting_ = false;
    bool waitRelease_ = false;
    double pressSeconds_ = 0.0;
};

// Hunger that pieces of meat spent by the game itself (cooking) give: only while the
// bar is below elow (its last blocks), and never past it.
double GameMeatFeed(double hunger, int pieces, double perPiece, double below);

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
