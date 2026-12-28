#include "game/pointer_game.h"

#include <cmath>

#include "game/memory.h"

namespace hunger {

void PointerGame::Poll(double dt) {
    auto hp = Health();
    if (!hp) return;
    double maxHp = MaxHealth().value_or(maxHint_);
    HealthAdjustment adj = ApplyDebuffs(*hp, maxHp, debuffs_, dt, floor_);
    if (adj.write) WriteValue(cfg_.health, cfg_.healthType, adj.health);
}

bool PointerGame::InGame() const {
    if (!cfg_.health.configured) return true;  // nothing to tell menus from gameplay
    auto hp = ReadValue(cfg_.health, cfg_.healthType);
    return hp && *hp >= 0 && *hp <= 1e6;
}

std::optional<double> PointerGame::Health() {
    if (!cfg_.health.configured) return std::nullopt;
    auto hp = ReadValue(cfg_.health, cfg_.healthType);
    if (!hp || *hp < 0 || *hp > 1e6) return std::nullopt;
    return hp;
}

std::optional<double> PointerGame::MaxHealth() {
    if (!cfg_.maxHealth.configured) return std::nullopt;
    auto m = ReadValue(cfg_.maxHealth, cfg_.maxHealthType);
    if (!m || *m <= 0 || *m >= 1e6) return std::nullopt;
    return m;
}

bool PointerGame::LowerHealthTo(double value) {
    auto hp = Health();
    if (!hp) return false;
    if (*hp <= value) return true;
    return WriteValue(cfg_.health, cfg_.healthType, value);
}

std::wstring PointerGame::Status() const {
    return std::wstring(L"Backend: pointers (health ") + (cfg_.health.configured ? L"set" : L"NOT SET") +
           L", " + std::to_wstring(cfg_.meats.size()) + L" meat pointer(s))";
}

std::optional<int> PointerGame::Count(int index) {
    auto v = ReadValue(cfg_.meats[index].count, cfg_.meats[index].type);
    if (!v || *v < 0 || *v > 100000) return std::nullopt;  // garbage = pointer not valid right now
    return (int)std::lround(*v);
}

bool PointerGame::SetCount(int index, int value) {
    return WriteValue(cfg_.meats[index].count, cfg_.meats[index].type, value);
}

}  // namespace hunger
