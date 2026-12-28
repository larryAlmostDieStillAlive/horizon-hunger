#include "mod.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/crafting.h"
#include "core/hunger.h"
#include "core/save_registry.h"
#include "game/log.h"
#include "game/memory.h"
#include "game/save_monitor.h"
#include "ui/overlay.h"

namespace hunger {
namespace {

constexpr wchar_t kVersion[] = L"1.0.0";
std::atomic<bool> g_stop{false};

std::wstring ModuleDir(HMODULE self) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(self, path, MAX_PATH);
    std::wstring p(path, n);
    size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : p.substr(0, slash);
}

struct FindCtx {
    DWORD pid;
    HWND best;
    long bestArea;
};

BOOL CALLBACK EnumProc(HWND h, LPARAM lp) {
    auto* ctx = reinterpret_cast<FindCtx*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != ctx->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    wchar_t cls[64];
    GetClassNameW(h, cls, 64);
    if (wcscmp(cls, L"HungerModOverlay") == 0) return TRUE;
    RECT r;
    if (!GetClientRect(h, &r)) return TRUE;
    long area = (r.right - r.left) * (r.bottom - r.top);
    if (area > ctx->bestArea) { ctx->best = h; ctx->bestArea = area; }
    return TRUE;
}

HWND FindGameWindow() {
    FindCtx ctx{GetCurrentProcessId(), nullptr, 0};
    EnumWindows(EnumProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.best;
}

// Inventory view over the meat pointers configured in the ini.
class GameInventory : public MeatInventory {
public:
    explicit GameInventory(const Config* cfg) : cfg_(cfg) {}
    int MeatTypes() const override { return (int)cfg_->meats.size(); }
    std::optional<int> Count(int i) override {
        auto v = ReadValue(cfg_->meats[i].count, cfg_->meats[i].type);
        if (!v || *v < 0 || *v > 100000) return std::nullopt;  // garbage = pointer not valid right now
        return (int)std::lround(*v);
    }
    bool SetCount(int i, int value) override {
        return WriteValue(cfg_->meats[i].count, cfg_->meats[i].type, value);
    }

private:
    const Config* cfg_;
};

class KeyEdge {
public:
    bool Pressed(int vk, bool focused) {
        bool down = vk && focused && (GetAsyncKeyState(vk) & 0x8000);
        bool edge = down && !was_;
        was_ = down;
        return edge;
    }

private:
    bool was_ = false;
};

class Mod {
public:
    explicit Mod(HMODULE self)
        : dir_(ModuleDir(self)),
          registry_(dir_ + L"\\HungerMod_state.ini"),
          model_(cfg_),
          crafter_(cfg_),
          inventory_(&cfg_) {}

    void Run() {
        LogOpen(dir_ + L"\\HungerMod.log");
        Log(L"HungerMod %s starting (folder %s)", kVersion, dir_.c_str());
        LoadConfig();
        model_.SetValue(cfg_.startHunger);
        if (registry_.Load()) Log(L"State loaded from HungerMod_state.ini");

        std::wstring saveDir = cfg_.saveDirectory.empty() ? DetectSaveDirectory() : cfg_.saveDirectory;
        if (saveDir.empty()) {
            Log(L"WARNING: save folder not found; hunger will not follow saves. Set [Game] SaveDirectory.");
        } else {
            std::wstring err;
            if (monitor_.Start(saveDir, true, &err)) Log(L"Watching saves in %s", saveDir.c_str());
            else Log(L"WARNING: save monitor: %s", err.c_str());
        }
        overlay_.Start();

        LARGE_INTEGER freq, last;
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&last);
        while (!g_stop) {
            Sleep(33);
            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            double dt = std::min(0.5, (double)(now.QuadPart - last.QuadPart) / freq.QuadPart);
            last = now;
            time_ += dt;
            Tick(dt);
        }
        overlay_.Stop();
        monitor_.Stop();
        registry_.Store();
        Log(L"HungerMod stopped");
    }

private:
    void LoadConfig() {
        std::vector<std::wstring> warnings;
        cfg_ = LoadConfigFile(dir_ + L"\\HungerMod.ini", &warnings);
        for (const auto& w : warnings) Log(L"Config: %s", w.c_str());
        configWarnings_ = warnings.size();
        model_.SetConfig(cfg_);
        crafter_.SetConfig(cfg_);
        detector_.Reset();
        Log(L"Config: %.2f h to empty, health pointer %s, %zu meat pointer(s), craft key 0x%02X",
            cfg_.hoursToEmpty, cfg_.health.configured ? L"set" : L"NOT SET", cfg_.meats.size(), cfg_.craftKey);
    }

    void Tick(double dt) {
        if (!game_ || !IsWindow(game_) || (windowSearch_ -= dt) <= 0) {
            game_ = FindGameWindow();
            windowSearch_ = 2.0;
        }
        bool focused = game_ && GetForegroundWindow() == game_;

        if (reloadKey_.Pressed(cfg_.reloadKey, focused)) {
            LoadConfig();
            Toast(L"HUNGER CONFIG RELOADED", false);
        }
        if (debugKey_.Pressed(cfg_.debugKey, focused)) debug_ = !debug_;
        if (toggleKey_.Pressed(cfg_.toggleHudKey, focused)) hudHidden_ = !hudHidden_;

        // ---- health ----
        std::optional<double> hp;
        if (cfg_.health.configured) hp = ReadValue(cfg_.health, cfg_.healthType);
        if (hp && (*hp < 0 || *hp > 1e6)) hp.reset();
        double maxHp = 0;
        if (cfg_.maxHealth.configured) {
            auto m = ReadValue(cfg_.maxHealth, cfg_.maxHealthType);
            if (m && *m > 0 && *m < 1e6) maxHp = *m;
        }
        if (hp && maxHp <= 0) {
            // No max-health pointer: learn it from the highest health seen while uncapped.
            if (DebuffsFor(model_.Value(), cfg_).maxHealthFraction >= 1.0 && !awaitingRespawn_)
                registry_.UpdateObservedMaxHealth(*hp);
            maxHp = registry_.ObservedMaxHealth();
        }
        bool inGame = cfg_.health.configured ? hp.has_value() : true;

        HandleSaveEvents();

        bool active = inGame && (focused || !cfg_.decayOnlyWhenFocused) && !awaitingRespawn_;
        model_.Tick(dt, active);

        HandleCrafting(dt, focused);
        HandleGameMeatUse(dt);

        // ---- debuffs + death ----
        DebuffState debuffs = DebuffsFor(model_.Value(), cfg_);
        if (hp && maxHp > 0 && !awaitingRespawn_) {
            HealthAdjustment adj = ApplyDebuffs(*hp, maxHp, debuffs, dt, cfg_.drainFloorFraction);
            if (adj.write) WriteValue(cfg_.health, cfg_.healthType, adj.health);
        }
        HandleDeath(hp, maxHp);

        // ---- timers ----
        flash_ = std::max(0.0, flash_ - dt * 1.5);
        recipeTimer_ = std::max(0.0, recipeTimer_ - dt);
        toastTimer_ = std::max(0.0, toastTimer_ - dt);
        double wantVisible = 1.0;
        if (cfg_.hud.autoHide && model_.Value() >= cfg_.hud.autoHideAbove && model_.Pending() <= 0 &&
            !crafter_.Crafting() && recipeTimer_ <= 0 && toastTimer_ <= 0)
            wantVisible = 0.0;
        visibility_ += std::clamp(wantVisible - visibility_, -dt * 2.0, dt * 4.0);

        Publish(focused, inGame, hp, maxHp, debuffs);
    }

    void HandleSaveEvents() {
        for (const SaveEvent& ev : monitor_.Drain()) {
            if (ev.kind == SaveEvent::Kind::Written) {
                double value = std::min(100.0, model_.Value() + model_.Pending());  // queued food counts as eaten
                registry_.Record(ev.name, value, ev.fileTime);
                registry_.Store();
                lastSaveInfo_ = L"saved " + ev.name + L" <- " + std::to_wstring((int)std::lround(value));
                Log(L"Game saved %s: hunger %.1f stored", ev.name.c_str(), value);
            } else {
                auto stored = registry_.Lookup(ev.name, ev.fileTime);
                double value = stored.value_or(cfg_.startHunger);
                if (awaitingRespawn_) value = std::max(value, cfg_.respawnHunger);
                model_.SetValue(value);
                awaitingRespawn_ = false;
                deathTimer_ = 0;
                detector_.SuppressFor(10.0);  // inventory changes during loading are not cooking
                lastSaveInfo_ = L"loaded " + ev.name + L" -> " + std::to_wstring((int)std::lround(value)) +
                                (stored ? L"" : L" (no record)");
                Log(L"Game loaded %s: hunger %.1f %s", ev.name.c_str(), value,
                    stored ? L"(restored)" : L"(no record for this save, using StartHunger)");
            }
        }
    }

    void HandleCrafting(double dt, bool focused) {
        bool held = focused && cfg_.craftKey && (GetAsyncKeyState(cfg_.craftKey) & 0x8000);
        if (cfg_.meats.empty() && held && !warnedNoMeat_) {
            Log(L"Crafting: no [Meat1] Count pointer configured; see README to find it with Cheat Engine");
            warnedNoMeat_ = true;
        }
        CraftEvent ev = crafter_.Update(held, model_.Value() + model_.Pending(), dt, inventory_);
        switch (ev.result) {
            case CraftResult::Crafted: {
                for (size_t i = 0; i < ev.consumed.size(); ++i) detector_.ExpectDecrease((int)i, ev.consumed[i]);
                model_.Feed(ev.restore);
                flash_ = 1.0;
                recipeTimer_ = 3.0;
                Log(L"Crafted %s: +%.0f hunger", cfg_.recipes[ev.recipe].name.c_str(), ev.restore);
                break;
            }
            case CraftResult::RecipeChanged: recipeTimer_ = 3.0; break;
            case CraftResult::NotEnoughMeat:
                Toast(cfg_.meats.empty() ? L"MEAT NOT CONFIGURED (SEE INI)" : L"NOT ENOUGH MEAT", true);
                break;
            case CraftResult::Full: Toast(L"NOT HUNGRY", true); break;
            case CraftResult::WriteFailed: Toast(L"CRAFTING FAILED", true); Log(L"Crafting: writing meat count failed"); break;
            case CraftResult::NoRecipe: Toast(L"NO RECIPES ENABLED", true); break;
            case CraftResult::Cancelled:
            case CraftResult::None: break;
        }
        if (crafter_.Crafting()) recipeTimer_ = std::max(recipeTimer_, 1.0);
    }

    void HandleGameMeatUse(double dt) {
        if (cfg_.meats.empty()) return;
        std::vector<std::optional<int>> counts(cfg_.meats.size());
        for (int i = 0; i < (int)counts.size(); ++i) counts[i] = inventory_.Count(i);
        totalMeat_ = 0;
        bool known = false;
        for (auto& c : counts)
            if (c) { totalMeat_ += *c; known = true; }
        if (!known) totalMeat_ = -1;
        std::vector<int> spent = detector_.Update(counts, dt, cfg_.maxDetectedMeatPerEvent);
        int total = 0;
        for (int s : spent) total += s;
        if (total > 0 && cfg_.feedOnGameMeatUse) {
            model_.Feed(total * cfg_.gameMeatUseRestorePerMeat);
            flash_ = 1.0;
            Log(L"Game used %d meat (cooking/crafting): +%.0f hunger", total, total * cfg_.gameMeatUseRestorePerMeat);
        }
    }

    void HandleDeath(const std::optional<double>& hp, double maxHp) {
        if (!cfg_.killAtZero || !model_.IsEmpty()) {
            if (awaitingRespawn_ && !model_.IsEmpty()) awaitingRespawn_ = false;
            return;
        }
        if (!cfg_.health.configured) {
            if (!warnedNoHealth_) Log(L"Hunger reached 0 but [Game] Health is not set: cannot kill Aloy");
            warnedNoHealth_ = true;
            return;
        }
        if (!awaitingRespawn_) {
            if (!hp) return;
            awaitingRespawn_ = true;
            deathTimer_ = 0;
            Log(L"Starved: setting health to 0");
        }
        if (deathTimer_ < cfg_.deathHoldSeconds) {
            deathTimer_ += 1.0 / 30.0;
            if (hp && *hp > 0) WriteValue(cfg_.health, cfg_.healthType, 0.0);
            return;
        }
        // Respawned without a detected save load (e.g. checkpoint in memory).
        if (hp && maxHp > 0 && *hp > 0.5 * maxHp) {
            model_.SetValue(cfg_.respawnHunger);
            awaitingRespawn_ = false;
            Log(L"Respawn detected: hunger set to %.1f", cfg_.respawnHunger);
        }
    }

    void Toast(const std::wstring& text, bool error) {
        toast_ = text;
        toastTimer_ = 2.5;
        (void)error;
    }

    void Publish(bool focused, bool inGame, const std::optional<double>& hp, double maxHp, const DebuffState& debuffs) {
        OverlayFrame f;
        f.game = game_;
        f.show = !hudHidden_ && (inGame || debug_);
        f.style = cfg_.hud;
        HudState& h = f.hud;
        h.hunger = model_.Value();
        h.pending = model_.Pending();
        h.tier = TierFor(model_.Value(), cfg_);
        h.time = time_;
        h.flash = flash_;
        h.visibility = visibility_;
        h.crafting = crafter_.Crafting();
        h.craftProgress = crafter_.Progress();
        int sel = crafter_.Selected();
        if (sel >= 0) {
            const RecipeConfig& r = cfg_.recipes[sel];
            h.recipeName = r.name;
            h.recipeCost = r.meatCost;
            h.recipeRestore = r.restore;
            h.recipeAlpha = std::min(1.0, recipeTimer_ / 0.4);
        }
        h.totalMeat = totalMeat_;
        h.toast = toast_;
        h.toastAlpha = std::min(1.0, toastTimer_ / 0.4);
        if (debuffs.vignette) f.vignetteAlpha = (float)(0.55 + 0.45 * std::sin(time_ * 2.2));
        if (debug_) {
            wchar_t buf[256];
            if (cfg_.health.configured)
                swprintf_s(buf, L"Health: %s / %.1f   cap %d%%   %s", hp ? std::to_wstring(*hp).substr(0, 8).c_str() : L"(unreadable)",
                           maxHp, (int)std::lround(debuffs.maxHealthFraction * 100), awaitingRespawn_ ? L"DEAD" : L"");
            else
                swprintf_s(buf, L"Health: pointer not set ([Game] Health)");
            h.debugLines.push_back(buf);
            if (cfg_.meats.empty()) h.debugLines.push_back(L"Meat: no pointers ([Meat1] Count)");
            for (int i = 0; i < (int)cfg_.meats.size(); ++i) {
                auto c = inventory_.Count(i);
                swprintf_s(buf, L"Meat%d '%s': %s", i + 1, cfg_.meats[i].name.c_str(),
                           c ? std::to_wstring(*c).c_str() : L"(unreadable)");
                h.debugLines.push_back(buf);
            }
            swprintf_s(buf, L"Hunger %.2f (+%.1f queued)  %s  decay %s", model_.Value(), model_.Pending(),
                       TierName(h.tier), inGame && focused ? L"active" : L"paused");
            h.debugLines.push_back(buf);
            h.debugLines.push_back(L"Save: " + (lastSaveInfo_.empty() ? std::wstring(L"-") : lastSaveInfo_));
            if (configWarnings_) {
                swprintf_s(buf, L"%zu config warning(s): see HungerMod.log", configWarnings_);
                h.debugLines.push_back(buf);
            }
        }
        overlay_.Submit(f);
    }

    std::wstring dir_;
    Config cfg_;
    SaveRegistry registry_;
    HungerModel model_;
    RationCrafter crafter_;
    MeatUseDetector detector_;
    GameInventory inventory_;
    SaveMonitor monitor_;
    Overlay overlay_;
    KeyEdge reloadKey_, debugKey_, toggleKey_;

    HWND game_ = nullptr;
    double windowSearch_ = 0;
    double time_ = 0;
    double flash_ = 0, recipeTimer_ = 0, toastTimer_ = 0, visibility_ = 1.0;
    std::wstring toast_, lastSaveInfo_;
    int totalMeat_ = -1;
    bool debug_ = false, hudHidden_ = false;
    bool awaitingRespawn_ = false;
    double deathTimer_ = 0;
    bool warnedNoMeat_ = false, warnedNoHealth_ = false;
    size_t configWarnings_ = 0;
};

}  // namespace

void RunMod(HMODULE self) {
    Mod mod(self);
    mod.Run();
}

void RequestStop() { g_stop = true; }

}  // namespace hunger
