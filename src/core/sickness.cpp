#include "core/sickness.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <random>

namespace hunger {
namespace {

struct RawDisease {
    int tier;
    const wchar_t* name;
    const wchar_t* cure;
    const char* uuid;
    const wchar_t* source;
};

const RawDisease kTable[] = {
#include "core/disease_table.inc"
};

std::wstring Widen(const char* s) { return std::wstring(s, s + std::strlen(s)); }

}  // namespace

const std::vector<Disease>& Diseases() {
    static const std::vector<Disease> list = [] {
        std::vector<Disease> out;
        for (const RawDisease& r : kTable) {
            Disease d;
            d.tier = r.tier;
            d.name = r.name;
            d.cure.name = r.cure;
            ParseGuid(Widen(r.uuid), d.cure.guid);
            d.source = r.source;
            out.push_back(d);
        }
        return out;
    }();
    return list;
}

int FindDisease(const std::wstring& name) {
    const auto& list = Diseases();
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].name == name) return (int)i;
    return -1;
}

FoodConfig DefaultFood() {
    FoodConfig f;
    ParseItemList(L"F570080D-4FAA-D04C-BCA9-97BD25D51B60:Wild Meat", &f.white);
    ParseItemList(L"5A4CFD6B-DA47-724E-B368-85013707837B:Bird Meat,"
                  L"B84D9314-C057-8F4F-9BE0-5B81164B5708:Mountain Mutton,"
                  L"4642889A-F41F-A747-BC7C-30332D605EEF:Eastern Beast Rib,"
                  L"64500B6F-D63D-524F-B983-32570F2812A8:Southern Beast Haunch,"
                  L"252A48F6-5DE5-354D-8E72-58BF2A01DFB0:Desert Reptile Meat,"
                  L"CFE0180A-8F27-194F-A6F7-1A966AE2EE68:Jungle Bird Wing,"
                  L"10614D04-E519-034F-9198-CF1170E24D62:Desert Bird Wing,"
                  L"85953F2C-8CF3-6C4B-B5D9-C32983878EA7:Eastern Bird Wing,"
                  L"5B6C6B84-B1EC-104D-A647-825A61DB7960:Whole Snowbird,"
                  L"ADCFA2DD-F3AB-4E4D-A9DE-2EE1819D04FB:Freshwater Fish,"
                  L"0B824BF9-5D5B-8E49-98C1-C8370344CD6E:Coldwater Fish,"
                  L"F5F08A34-C4FC-7F48-A256-4144FBA289D7:Saltwater Fish,"
                  L"F646298B-1D91-A84B-94AA-67D90F5966F8:Crunchy Scorpion",
                  &f.green);
    ParseItemList(L"A54BDFD1-0866-9A4B-AA08-0AF11E1A6C96:Rich Meat", &f.blue);
    ParseItemList(L"F0C4C505-D760-2C46-8278-5E7AB89927A5:Fiberzest", &f.purple);
    return f;
}

int IndexOfItem(const std::vector<ItemId>& items, const uint8_t guid[16]) {
    for (size_t i = 0; i < items.size(); ++i)
        if (std::memcmp(items[i].guid, guid, 16) == 0) return (int)i;
    return -1;
}

std::vector<ItemId> WatchedItems(const FoodConfig& food) {
    std::vector<ItemId> out;
    auto add = [&](const ItemId& id) {
        if (IndexOfItem(out, id.guid) < 0) out.push_back(id);
    };
    for (const auto* list : {&food.white, &food.green, &food.blue, &food.purple})
        for (const ItemId& id : *list) add(id);
    for (const Disease& d : Diseases()) add(d.cure);
    return out;
}

double DiseaseChance(const Config& c, int tier, double hunger) {
    if (tier < 1 || tier > 4) return 0.0;
    double per = LastBlockSize(c);
    int missing = (int)std::floor((100.0 - std::clamp(hunger, 0.0, 100.0)) / per + 1e-9);
    missing = std::clamp(missing, 0, c.hud.blocks);
    double chance = c.sickness.chance[tier - 1] / 100.0 * std::pow(c.sickness.hungerCoefficient, missing);
    return std::clamp(chance, 0.0, 1.0);
}

DebuffState SicknessDebuffs(double sickness, bool sick, const Config& c) {
    DebuffState d;
    if (!sick || !c.debuffsEnabled) return d;
    const TierConfig* t = nullptr;
    if (sickness >= c.sickness.critical.threshold) t = &c.sickness.critical;
    else if (sickness >= c.sickness.severe.threshold) t = &c.sickness.severe;
    else if (sickness >= c.sickness.mild.threshold) t = &c.sickness.mild;
    if (!t) return d;
    d.maxHealthFraction = t->maxHealthFraction;
    d.drainPerMinute = t->drainPerMinute;
    d.vignette = t->vignette;
    d.damageTaken = t->damageTaken;
    d.concentration = t->concentration;
    return d;
}

DebuffState WorstDebuffs(const DebuffState& a, const DebuffState& b) {
    DebuffState d = a;
    d.maxHealthFraction = std::min(a.maxHealthFraction, b.maxHealthFraction);
    d.drainPerMinute = std::max(a.drainPerMinute, b.drainPerMinute);
    d.vignette = a.vignette || b.vignette;
    d.damageTaken = std::max(a.damageTaken, b.damageTaken);
    d.concentration = std::min(a.concentration, b.concentration);
    return d;
}

SicknessModel::SicknessModel(const Config& config, std::function<double()> random)
    : config_(config), random_(std::move(random)) {
    if (!random_) {
        auto engine = std::make_shared<std::mt19937_64>(
            (uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count());
        random_ = [engine] { return std::uniform_real_distribution<double>(0.0, 1.0)(*engine); };
    }
}

const Disease* SicknessModel::Current() const {
    return disease_ >= 0 && disease_ < (int)Diseases().size() ? &Diseases()[disease_] : nullptr;
}

int SicknessModel::Tick(double dt, bool active, double hunger) {
    if (Sick()) {
        // While medicine is still lowering the bar the disease does not rise, so a full
        // cure really cures.
        bool curing = pendingCure_ > 0;
        if (curing) {
            double rate = config_.feedRatePerSecond;
            double step = rate > 0 ? std::min(pendingCure_, rate * dt) : pendingCure_;
            pendingCure_ -= step;
            value_ -= step;
            if (value_ <= 0.0) {
                Clear();
                cured_ = true;
                return -1;
            }
        }
        if (active && !curing) {
            double full = config_.sickness.secondsToFull[std::clamp(Current()->tier, 1, 4) - 1];
            value_ = std::min(100.0, value_ + 100.0 / std::max(1.0, full) * dt);
        }
        return -1;
    }
    if (!active || !config_.sickness.enabled) return -1;
    sinceRoll_ += dt;
    if (sinceRoll_ < config_.sickness.rollEveryMinutes * 60.0) return -1;
    sinceRoll_ = 0;
    for (int tier = 4; tier >= 1; --tier) {
        if (random_() >= DiseaseChance(config_, tier, hunger)) continue;
        std::vector<int> pool;
        const auto& list = Diseases();
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].tier == tier) pool.push_back((int)i);
        if (pool.empty()) continue;
        int pick = pool[std::min((size_t)(random_() * pool.size()), pool.size() - 1)];
        Start(pick, config_.sickness.startSickness);
        return pick;
    }
    rolled_ = true;
    return -1;
}

void SicknessModel::Treat(double amount) {
    if (Sick() && amount > 0) pendingCure_ += amount;
}

void SicknessModel::Set(const std::wstring& name, double value) {
    int i = name.empty() ? -1 : FindDisease(name);
    if (i < 0 || value <= 0.0) Clear();
    else Start(i, value);
}

void SicknessModel::Start(int index, double value) {
    disease_ = index;
    value_ = std::clamp(value, 0.1, 100.0);
    pendingCure_ = 0;
    sinceRoll_ = 0;
}

void SicknessModel::Clear() {
    disease_ = -1;
    value_ = 0;
    pendingCure_ = 0;
    sinceRoll_ = 0;
}

}  // namespace hunger
