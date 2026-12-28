#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/hunger.h"

namespace hunger {

// One disease of the approved table (docs/SICKNESS-TABLE.md).
struct Disease {
    int tier = 1;              // 1 = Metal Shards ... 4 = purple
    std::wstring name;
    ItemId cure;               // the only item that lowers it
    std::wstring source;       // where to get the cure (shown on the HUD)
};

const std::vector<Disease>& Diseases();
int FindDisease(const std::wstring& name);  // -1 when unknown

// Chance (0..1) that a roll starts a disease of `tier` (1..4):
// chance[tier] % x coefficient ^ missing hunger blocks.
double DiseaseChance(const Config& config, int tier, double hunger);

// Debuffs of the current sickness level (DebuffState{} when not sick).
DebuffState SicknessDebuffs(double sickness, bool sick, const Config& config);
// The harsher of two debuff states (lower cap, faster drain, any vignette).
DebuffState WorstDebuffs(const DebuffState& a, const DebuffState& b);

// The sickness bar. Rises while a disease is active and the game is running,
// medicine lowers it gradually (like food), 0 cures, 100 kills.
class SicknessModel {
public:
    // `random` returns uniform values in [0, 1); tests inject their own.
    explicit SicknessModel(const Config& config, std::function<double()> random = {});
    void SetConfig(const Config& config) { config_ = config; }

    bool Sick() const { return disease_ >= 0; }
    int DiseaseIndex() const { return disease_; }
    const Disease* Current() const;
    double Value() const { return value_; }
    double PendingCure() const { return pendingCure_; }
    bool IsFull() const { return Sick() && value_ >= 100.0; }

    // Advances time while `active` (gameplay running). Rolls for a new disease
    // every RollEveryMinutes of active play while healthy. Returns the index of
    // a disease that just started, or -1.
    int Tick(double seconds, bool active, double hunger);
    void Treat(double amount);  // queued, applied at FeedRatePerSecond
    // Restores a stored state (save load). An unknown name means healthy.
    void Set(const std::wstring& diseaseName, double value);
    void Start(int diseaseIndex, double value);
    void Clear();
    bool JustCured() { bool c = cured_; cured_ = false; return c; }
    // True once after a roll that found no disease (for the log).
    bool JustRolled() { bool r = rolled_; rolled_ = false; return r; }
    // Seconds of active play until the next roll (while healthy).
    double SecondsToNextRoll() const { double s = config_.sickness.rollEveryMinutes * 60.0 - sinceRoll_; return s > 0 ? s : 0; }

private:
    Config config_;
    std::function<double()> random_;
    int disease_ = -1;
    double value_ = 0.0;
    double pendingCure_ = 0.0;
    double sinceRoll_ = 0.0;
    bool cured_ = false;
    bool rolled_ = false;
};

}  // namespace hunger
