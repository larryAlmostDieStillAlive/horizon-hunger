#pragma once

#include "game/game_access.h"

namespace hunger {

// Game access through the Cheat Engine pointer paths of the ini.
class PointerGame : public GameAccess {
public:
    explicit PointerGame(const Config& config) : cfg_(config) {}

    const wchar_t* Name() const override { return L"pointers"; }
    void SetConfig(const Config& config) override { cfg_ = config; }
    void Poll(double dt) override;
    void SetDebuffs(const DebuffState& debuffs, double floorFraction, double maxHealthHint) override {
        debuffs_ = debuffs;
        floor_ = floorFraction;
        maxHint_ = maxHealthHint;
    }

    bool HealthSupported() const override { return cfg_.health.configured; }
    bool InGame() const override;
    std::optional<double> Health() override;
    std::optional<double> MaxHealth() override;
    bool LowerHealthTo(double value) override;

    bool MeatSupported() const override { return !cfg_.meats.empty(); }
    std::wstring MeatName(int index) const override { return cfg_.meats[index].name; }
    std::wstring Status() const override;

    int MeatTypes() const override { return (int)cfg_.meats.size(); }
    std::optional<int> Count(int index) override;
    bool SetCount(int index, int value) override;

private:
    Config cfg_;
    DebuffState debuffs_;
    double floor_ = 0.05, maxHint_ = 0;
};

}  // namespace hunger
