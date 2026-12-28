#include "core/crafting.h"
#include "core/sickness.h"

#include <algorithm>
#include <cmath>
#include <climits>

namespace hunger {

int TotalMeat(MeatInventory& inv) {
    int total = 0;
    for (int i = 0; i < inv.MeatTypes(); ++i) {
        auto c = inv.Count(i);
        if (c && *c > 0) total += *c;
    }
    return total;
}

namespace {

std::vector<int> IndicesOf(const Config& c, const std::vector<ItemId>& list) {
    std::vector<int> out;
    for (const ItemId& id : list) {
        int i = IndexOfItem(c.meatItems, id.guid);
        if (i >= 0) out.push_back(i);
    }
    return out;
}

}  // namespace

int ScaledCount(int count, double coefficient) {
    double scaled = std::round(count * coefficient);
    return scaled < 1.0 ? 1 : (int)std::min(scaled, 1e6);
}

bool PlanCost(const CraftOption& option, MeatInventory& inv, std::vector<int>* take, int* have) {
    int n = inv.MeatTypes();
    std::vector<int> left(n, 0);
    for (int i = 0; i < n; ++i) left[i] = std::max(0, inv.Count(i).value_or(0));
    if (have) {
        // Portions affordable = min over parts of (pieces available / pieces per portion).
        int best = INT_MAX;
        for (const Ingredient& part : option.parts) {
            int pieces = 0;
            for (int i : part.anyOf)
                if (i >= 0 && i < n) pieces += left[i];
            best = std::min(best, part.count > 0 ? pieces / part.count : INT_MAX);
        }
        *have = option.parts.empty() ? 0 : best;
    }
    std::vector<int> plan(n, 0);
    for (const Ingredient& part : option.parts) {
        int need = part.count;
        for (int i : part.anyOf) {
            if (need <= 0) break;
            if (i < 0 || i >= n) continue;
            int t = std::min(left[i], need);
            left[i] -= t;
            plan[i] += t;
            need -= t;
        }
        if (need > 0) return false;
    }
    if (take) *take = std::move(plan);
    return !option.parts.empty();
}

std::vector<CraftOption> FoodOptions(const Config& c, double hunger, MeatInventory& inv) {
    bool native = inv.MeatTypes() == (int)c.meatItems.size() && !c.meatItems.empty();
    std::vector<Ingredient> portion;
    const std::vector<ItemId>* ranks[4] = {nullptr, &c.food.green, &c.food.blue, &c.food.purple};
    const wchar_t* rankLabels[4] = {L"", L"green meat", L"blue meat", L"purple food"};
    std::vector<int> portionRanks;  // which ranks the bar's portion already has
    if (native) {
        const FoodConfig& f = c.food;
        auto add = [&](const std::vector<ItemId>& list, const wchar_t* label) {
            Ingredient g;
            g.anyOf = IndicesOf(c, list);
            g.label = list.size() == 1 ? list[0].name : label;
            portion.push_back(g);
            for (int k = 1; k < 4; ++k)
                if (&list == ranks[k]) portionRanks.push_back(k);
        };
        if (hunger < f.whiteOnlyBelow) add(f.white, L"white meat");
        else if (hunger < f.greenBelow) { add(f.white, L"white meat"); add(f.green, L"green meat"); }
        else if (hunger < f.blueBelow) { add(f.white, L"white meat"); add(f.green, L"green meat"); add(f.blue, L"blue meat"); }
        else add(f.purple, L"purple food");
    } else {
        Ingredient any;
        for (int i = 0; i < inv.MeatTypes(); ++i) any.anyOf.push_back(i);
        any.label = L"meat";
        portion.push_back(any);
    }
    std::vector<CraftOption> out;
    for (int r = 0; r < (int)c.recipes.size(); ++r) {
        const RecipeConfig& rc = c.recipes[r];
        if (!rc.enabled) continue;
        CraftOption o;
        o.name = rc.name;
        o.recipe = r;
        o.amount = rc.restore;
        for (Ingredient g : portion) {
            g.count = ScaledCount(g.count * rc.meatCost, c.costCoefficient);  // MeatCost = portions
            o.parts.push_back(g);
        }
        int rank = rc.alwaysAsk;
        if (native && rank >= 1 && rank <= 3 && !ranks[rank]->empty() &&
            std::find(portionRanks.begin(), portionRanks.end(), rank) == portionRanks.end()) {
            Ingredient g;
            g.anyOf = IndicesOf(c, *ranks[rank]);
            g.label = ranks[rank]->size() == 1 ? (*ranks[rank])[0].name : rankLabels[rank];
            g.count = ScaledCount(rc.alwaysAskCount, c.costCoefficient);
            o.parts.push_back(g);
        }
        out.push_back(o);
    }
    return out;
}

std::vector<CraftOption> MedicineOptions(const Config& c, int tier, int cure, const std::wstring& cureName) {
    std::vector<CraftOption> out;
    if (tier < 1 || tier > 4 || cure < 0) return out;
    for (int d = 0; d < 3; ++d) {
        const DoseConfig& dose = c.sickness.doses[tier - 1][d];
        CraftOption o;
        o.name = c.sickness.doseNames[d];
        o.medicine = true;
        o.recipe = d;
        o.amount = dose.cure;
        Ingredient g;
        g.anyOf = {cure};
        g.count = ScaledCount(dose.count, c.costCoefficient);
        g.label = cureName;
        o.parts.push_back(g);
        // Bigger doses also ask for one better part (any cure of that tier you have).
        int rank = d == 1 ? 3 : d == 2 ? 4 : 0;
        int extra = d == 1 ? c.sickness.extras.midBlue : d == 2 ? c.sickness.extras.highPurple : 0;
        if (rank && extra > 0 && tier < rank) {
            Ingredient better;
            for (const Disease& dz : Diseases()) {
                int i = IndexOfItem(c.meatItems, dz.cure.guid);
                if (dz.tier == rank && i >= 0 && i != cure &&
                    std::find(better.anyOf.begin(), better.anyOf.end(), i) == better.anyOf.end())
                    better.anyOf.push_back(i);
            }
            better.count = ScaledCount(extra, c.costCoefficient);
            better.label = rank == 3 ? L"blue part" : L"purple part";
            if (!better.anyOf.empty()) o.parts.push_back(better);
        }
        out.push_back(o);
    }
    return out;
}

RationCrafter::RationCrafter(const Config& config) : config_(config) {}

void RationCrafter::SetConfig(const Config& config) { config_ = config; }

double RationCrafter::Progress() const {
    if (!crafting_) return 0.0;
    if (config_.craftHoldSeconds <= 0.0) return 1.0;
    return std::clamp((pressSeconds_ - config_.tapMaxSeconds) / config_.craftHoldSeconds, 0.0, 1.0);
}

CraftEvent RationCrafter::Update(bool held, const std::vector<CraftOption>& options, double hunger, double dt,
                                 MeatInventory& inv) {
    CraftEvent ev;
    int n = (int)options.size();
    if (n == 0) selected_ = -1;
    else if (selected_ < 0 || selected_ >= n) selected_ = 0;
    ev.option = selected_;
    if (!config_.craftEnabled) { pressed_ = crafting_ = waitRelease_ = false; return ev; }

    if (!held) {
        bool wasPressed = pressed_;
        bool wasCrafting = crafting_;
        bool tap = wasPressed && !waitRelease_ && !crafting_ && pressSeconds_ <= config_.tapMaxSeconds;
        pressed_ = crafting_ = waitRelease_ = false;
        pressSeconds_ = 0.0;
        if (wasCrafting) { ev.result = CraftResult::Cancelled; return ev; }
        if (tap) {
            if (n > 0) selected_ = (selected_ + 1) % n;
            ev.option = selected_;
            ev.result = selected_ < 0 ? CraftResult::NoRecipe : CraftResult::RecipeChanged;
        }
        return ev;
    }

    pressed_ = true;
    if (waitRelease_) return ev;  // one action per key press
    pressSeconds_ += dt;
    if (pressSeconds_ <= config_.tapMaxSeconds) return ev;  // could still be a tap

    if (selected_ < 0) { waitRelease_ = true; ev.result = CraftResult::NoRecipe; return ev; }
    const CraftOption& option = options[selected_];
    ev.medicine = option.medicine;

    if (!crafting_) {
        // Validate when the hold starts so the player gets feedback right away.
        if (!option.medicine && hunger >= config_.maxHungerToCraft) { waitRelease_ = true; ev.result = CraftResult::Full; return ev; }
        if (!PlanCost(option, inv, nullptr)) { waitRelease_ = true; ev.result = CraftResult::NotEnoughMeat; return ev; }
        crafting_ = true;
    }
    if (Progress() < 1.0) return ev;

    crafting_ = false;
    waitRelease_ = true;

    std::vector<int> plan;
    if (!PlanCost(option, inv, &plan)) { ev.result = CraftResult::NotEnoughMeat; return ev; }
    std::vector<int> before(inv.MeatTypes(), 0);
    for (int i = 0; i < inv.MeatTypes(); ++i) before[i] = std::max(0, inv.Count(i).value_or(0));
    ev.consumed.assign(inv.MeatTypes(), 0);
    for (int i = 0; i < (int)plan.size(); ++i) {
        if (plan[i] == 0) continue;
        if (!inv.SetCount(i, before[i] - plan[i])) {
            for (int j = 0; j < i; ++j)
                if (ev.consumed[j] > 0) inv.SetCount(j, before[j]);
            ev.consumed.clear();
            ev.result = CraftResult::WriteFailed;
            return ev;
        }
        ev.consumed[i] = plan[i];
    }
    ev.result = CraftResult::Crafted;
    ev.amount = option.amount;
    return ev;
}
double GameMeatFeed(double hunger, int pieces, double perPiece, double below) {
    if (pieces <= 0 || hunger >= below) return 0.0;
    return std::min(pieces * perPiece, below - hunger);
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
