#include "mod.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "core/config.h"
#include "core/crafting.h"
#include "core/hunger.h"
#include "core/save_registry.h"
#include "core/craft_pose.h"
#include "core/cramps.h"
#include "game/reaction_spy.h"
#include "core/load_gate.h"
#include "core/sickness.h"
#include <memory>
#include <thread>

#include "game/game_access.h"
#include "game/log.h"
#include "game/native_game.h"
#include "game/pointer_game.h"
#include "game/save_monitor.h"
#include "ui/overlay.h"

namespace hunger {
namespace {

constexpr wchar_t kVersion[] = L"2.0.1";
constexpr wchar_t kModName[] = L"Horizon Hunger";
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

// Native access when this game build matches the known signatures, otherwise
// the Cheat Engine pointer paths of the ini.
bool g_spy = false;  // [Debug] SpyReactions installed

std::unique_ptr<GameAccess> CreateGameAccess(const Config& cfg) {
    if (cfg.gameMode == GameMode::Auto) {
        std::vector<std::wstring> lines;
        NativeFns fns;
        bool ok = ResolveNativeFns(reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr)), &fns, &lines);
        for (const auto& l : lines) Log(L"%s", l.c_str());
        if (ok) {
            Log(L"Game access: native (health and meat found automatically, no Cheat Engine needed)");
            if (cfg.spyReactions) {
                std::wstring report;
                g_spy = InstallReactionSpy(reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr)),
                                           fns.getLocalPlayer, &report);
                Log(L"%s", report.c_str());
            }
            return std::make_unique<NativeGame>(fns, cfg);
        }
        Log(L"Game access: this game version does not match; falling back to the ini pointer paths");
    } else {
        Log(L"Game access: pointer paths ([Game] Mode = pointers)");
    }
    return std::make_unique<PointerGame>(cfg);
}

// Buttons held on any connected XInput pad (Xbox pads, and PlayStation pads
// through Steam Input). Triggers count as pressed past ~30%.
int PadButtonsHeld() {
    struct PadState {
        DWORD packet;
        WORD buttons;
        BYTE leftTrigger, rightTrigger;
        SHORT lx, ly, rx, ry;
    };
    using GetStateFn = DWORD(WINAPI*)(DWORD, PadState*);
    static GetStateFn getState = [] {
        for (const wchar_t* dll : {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"})
            if (HMODULE m = LoadLibraryW(dll))
                if (auto fn = reinterpret_cast<GetStateFn>(GetProcAddress(m, "XInputGetState"))) return fn;
        return GetStateFn(nullptr);
    }();
    if (!getState) return 0;
    int held = 0;
    for (DWORD i = 0; i < 4; ++i) {
        PadState s{};
        if (getState(i, &s) != ERROR_SUCCESS) continue;
        held |= s.buttons;
        if (s.leftTrigger > 77) held |= kPadLeftTrigger;
        if (s.rightTrigger > 77) held |= kPadRightTrigger;
    }
    return held;
}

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
          sickness_(cfg_),
          crafter_(cfg_) {}

    void Run() {
        LogOpen(dir_ + L"\\HungerMod.log");
        Log(L"%s %s starting (folder %s)", kModName, kVersion, dir_.c_str());
        LoadConfig();
        access_ = CreateGameAccess(cfg_);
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
        Log(L"%s stopped", kModName);
    }

private:
    void LoadConfig() {
        std::vector<std::wstring> warnings;
        cfg_ = LoadConfigFile(dir_ + L"\\HungerMod.ini", &warnings);
        for (const auto& w : warnings) Log(L"Config: %s", w.c_str());
        configWarnings_ = warnings.size();
        model_.SetConfig(cfg_);
        sickness_.SetConfig(cfg_);
        crafter_.SetConfig(cfg_);
        detector_.Reset();
        if (access_) access_->SetConfig(cfg_);
        Log(L"Config: %.0f s to empty, mode %s, %zu native meat item(s), health pointer %s, %zu meat pointer(s), "
            L"craft controls %s",
            cfg_.secondsToEmpty, cfg_.gameMode == GameMode::Auto ? L"auto" : L"pointers", cfg_.meatItems.size(),
            cfg_.health.configured ? L"set" : L"not set", cfg_.meats.size(),
            cfg_.craftKey || cfg_.craftPadButtons ? ControlsName(cfg_).c_str() : L"none");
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
        // Test only: play Aloy's pain flinch to see how each strength looks.
        if (cfg_.flinchTestKey && flinchKey_.Pressed(cfg_.flinchTestKey, focused)) {
            if (access_->FlinchSupported()) {
                PlayCramp((float)cfg_.flinchTestStrength);
                Log(L"Flinch test: strength %.2f", cfg_.flinchTestStrength);
            } else {
                Log(L"Flinch test: the flinch function was not found in this game build");
            }
        }
        if (toggleKey_.Pressed(cfg_.toggleHudKey, focused)) hudHidden_ = !hudHidden_;

        if (g_spy) {
            for (const std::wstring& line : DrainReactionSpy()) Log(L"%s", line.c_str());
            if (markKey_.Pressed(cfg_.spyMarkKey, focused)) Log(L"Spy MARK ----------------------------------");
        }

        // ---- health ----
        access_->Poll(dt);
        std::optional<double> hp = access_->Health();
        double maxHp = access_->MaxHealth().value_or(0.0);
        if (hp && maxHp <= 0) {
            // No max-health source: learn it from the highest health seen while uncapped.
            if (DebuffsFor(model_.Value(), cfg_).maxHealthFraction >= 1.0 && !awaitingRespawn_)
                registry_.UpdateObservedMaxHealth(*hp);
            maxHp = registry_.ObservedMaxHealth();
        }
        bool inGame = access_->InGame();
        if (inGame != lastInGame_) {
            Log(inGame ? L"Player present" : L"Player gone (menu or loading screen)");
            lastInGame_ = inGame;
        }

        HandleSaveEvents(inGame);

        bool settled = decayGate_.Update(inGame, dt, cfg_.startDelaySeconds);
        // Pause menu, map, inventory: game time is frozen, so are the bars.
        bool paused = access_->Paused().value_or(false);
        if (paused != lastPaused_) {
            Log(paused ? L"Game paused: bars frozen" : L"Game resumed");
            lastPaused_ = paused;
        }
        bool active = settled && (focused || !cfg_.decayOnlyWhenFocused) && !awaitingRespawn_ && !paused;
        model_.Tick(dt, active);
        HandleSickness(dt, active);

        HandleCrafting(dt, focused);
        HandleGameMeatUse(dt);
        HandleCramps(dt, active);

        // ---- debuffs + death ----
        DebuffState debuffs = WorstDebuffs(DebuffsFor(model_.Value(), cfg_),
                                           SicknessDebuffs(sickness_.Value(), sickness_.Sick(), cfg_));
        // Applied by the backend against the live health and real elapsed time
        // (native mode applies them on the game thread, between our reads).
        if (paused) debuffs.drainPerMinute = 0.0;  // no health drain while time is frozen
        access_->SetDebuffs(awaitingRespawn_ ? DebuffState{} : debuffs, cfg_.drainFloorFraction, maxHp);
        // Last block of either bar: Aloy's health slides quickly down to 1 HP and is held
        // there (the game's SetHealth(0) stops at 1); an empty hunger bar or a full sickness bar kills.
        bool lastHunger = !model_.IsEmpty() && model_.Value() < LastBlockSize(cfg_);
        bool lastSick = sickness_.Sick() && !sickness_.IsFull() && sickness_.Value() > 100.0 - LastBlockSize(cfg_);
        if ((lastHunger || lastSick) && !awaitingRespawn_ && !paused && hp && *hp > 1.0)
            access_->LowerHealthTo(LastBlockHealth(*hp, maxHp, dt, cfg_.lastBlockSeconds));
        HandleExtraDamage(hp, maxHp, debuffs, dt, paused || lastHunger || lastSick);
        access_->SetConcentrationCap(!paused && !awaitingRespawn_ && debuffs.concentration < 1.0
                                         ? (float)debuffs.concentration : -1.0f);
        HandleDeath(hp, maxHp);

        // ---- timers ----
        flash_ = std::max(0.0, flash_ - dt * 1.5);
        recipeTimer_ = std::max(0.0, recipeTimer_ - dt);
        toastTimer_ = std::max(0.0, toastTimer_ - dt);
        double wantVisible = 1.0;
        if (cfg_.hud.autoHide && !sickness_.Sick() && model_.Value() >= cfg_.hud.autoHideAbove && model_.Pending() <= 0 &&
            !crafter_.Crafting() && recipeTimer_ <= 0 && toastTimer_ <= 0)
            wantVisible = 0.0;
        visibility_ += std::clamp(wantVisible - visibility_, -dt * 2.0, dt * 4.0);

        Publish(focused, inGame, hp, maxHp, debuffs);
    }

    // Pain cramps: Aloy's flinch; a cramp also stands her up, which breaks stealth.
    // Hunger / sickness make hits hurt more: each drop in health that the mod did not
    // cause itself (drain, health cap) is taken again (damageTaken - 1) times.
    void HandleExtraDamage(std::optional<double> hp, double maxHp, const DebuffState& d, double dt, bool skip) {
        std::optional<double> prev = lastHp_;
        lastHp_ = hp;
        // Our own write reaches the health read a job later: do not take it for a hit.
        extraSettle_ = std::max(0.0, extraSettle_ - dt);
        if (extraSettle_ > 0.0 || skip || awaitingRespawn_ || !hp || !prev || maxHp <= 0.0 || maxHp != lastMaxHp_) {
            lastMaxHp_ = maxHp;
            return;
        }
        double ownDrop = std::max(0.0, *prev - d.maxHealthFraction * maxHp) +
                         2.0 * maxHp * d.drainPerMinute / 100.0 * dt / 60.0;
        if (auto target = ExtraDamageHealth(*prev, *hp, d.damageTaken, ownDrop)) {
            access_->LowerHealthTo(*target);
            extraSettle_ = 0.5;
        }
    }

    void HandleCramps(double dt, bool active) {
        cramps_.SetHud(cfg_.hud);
        int fromEnd = model_.IsEmpty() ? -1 : HungerBlockFromEnd(model_.Value(), cfg_.hud.blocks);
        if (!active) {
            cramps_.Sync(sickness_.Sick(), sickness_.Value(), fromEnd, cfg_.cramps);
            return;
        }
        if (!cramps_.Update(dt, sickness_.Sick(), sickness_.Value(), fromEnd, cfg_.cramps)) return;
        if (!access_->FlinchSupported()) return;
        PlayCramp((float)cfg_.cramps.strength);
        Log(L"Cramp: Aloy flinches in pain (sickness %.0f, hunger %.0f)", sickness_.Sick() ? sickness_.Value() : 0.0,
            model_.Value());
    }

    // One cramp: the flinch, and Aloy stands up (crouching or not), which ends stealth.
    void PlayCramp(float strength) {
        // The head grab (a hit reaction series of Aloy's own) when its damage type is
        // loaded; otherwise the pain flinch.
        const void* damageType = cfg_.cramps.reaction && access_->ReactionSupported()
                                     ? Resolve(reactionType_, cfg_.cramps.reactionDamageType, L"head grab")
                                     : nullptr;
        if (damageType) access_->RequestReaction(cfg_.cramps.reactionSeries.data(), damageType);
        else access_->RequestFlinch(strength);
        if (cfg_.cramps.cancelCrouch) access_->RequestStance(kStanceStand);
        if (cfg_.cramps.voice && access_->SpeechSupported()) {
            if (const void* line = Resolve(painLine_, cfg_.cramps.voiceLine, L"pain line")) access_->RequestSpeech(line);
        }
    }

    // A game resource found in memory by its id. The search takes a few seconds, so it
    // runs on its own thread; until it is done the caller goes without it.
    struct ResourceSlot {
        std::shared_ptr<std::atomic<const void*>> ptr = std::make_shared<std::atomic<const void*>>(nullptr);
        std::shared_ptr<std::atomic<bool>> busy = std::make_shared<std::atomic<bool>>(false);
        double lastSearch = -1e9;
    };
    const void* Resolve(ResourceSlot& slot, const std::array<uint8_t, 16>& id, const wchar_t* what) {
        const uint8_t* image = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
        auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(image + reinterpret_cast<const IMAGE_DOS_HEADER*>(image)->e_lfanew);
        size_t size = nt->OptionalHeader.SizeOfImage;
        const void* p = slot.ptr->load();
        if (p && IsGameResource(p, id.data(), image, size)) return p;
        if (p) Log(L"Cramp: the %s was unloaded, searching again", what);
        slot.ptr->store(nullptr);
        if (!slot.busy->load() && time_ - slot.lastSearch > 30.0) {
            slot.busy->store(true);
            slot.lastSearch = time_;
            std::wstring name = what;
            auto found = slot.ptr;
            auto busy = slot.busy;
            std::thread([=] {
                const void* r = FindGameResource(id.data(), image, size);
                found->store(r);
                Log(r ? L"Cramp: %s found" : L"Cramp: %s not loaded yet", name.c_str());
                busy->store(false);
            }).detach();
        }
        return nullptr;
    }
    void HandleSaveEvents(bool inGame) {
        // Without health access nothing tells menus from gameplay (pointer mode, not set up).
        bool canTell = access_->HealthSupported();
        for (const SaveEvent& ev : monitor_.Drain()) {
            if (ev.kind == SaveEvent::Kind::Loaded) {
                loadGate_.OnFullRead(ev, time_, inGame, canTell);
                if (canTell && inGame) Log(L"Save %s read while playing: load menu preview, applied only if a loading screen follows", ev.name.c_str());
            } else {
                double value = std::min(100.0, model_.Value() + model_.Pending());  // queued food counts as eaten
                SaveRegistry::State state;
                state.hunger = value;
                if (const Disease* d = sickness_.Current()) {
                    state.disease = d->name;
                    state.sickness = std::max(0.1, sickness_.Value() - sickness_.PendingCure());  // queued medicine counts as taken
                }
                registry_.Record(ev.name, state, ev.fileTime);
                registry_.Store();
                lastSaveInfo_ = L"saved " + ev.name + L" <- " + std::to_wstring((int)std::lround(value));
                Log(L"Game saved %s: hunger %.1f, sickness %s %.1f stored", ev.name.c_str(), value,
                    state.disease.empty() ? L"none" : state.disease.c_str(), state.sickness);
            }
        }
        if (auto load = loadGate_.Update(time_, inGame)) ApplyLoad(*load);
    }

    // A save that really was loaded: bring back its hunger and sickness.
    void ApplyLoad(const SaveEvent& ev) {
        auto stored = registry_.LookupState(ev.name, ev.fileTime);
        double value = stored ? stored->hunger : cfg_.startHunger;
        if (awaitingRespawn_ && !diedOfSickness_) value = std::max(value, cfg_.respawnHunger);
        model_.SetValue(value);
        if (stored) sickness_.Set(stored->disease, stored->sickness);
        else sickness_.Clear();
        if (awaitingRespawn_ && diedOfSickness_ && sickness_.Sick())
            sickness_.Start(sickness_.DiseaseIndex(), std::min(sickness_.Value(), cfg_.sickness.respawnSickness));
        diedOfSickness_ = false;
        awaitingRespawn_ = false;
        deathTimer_ = 0;
        detector_.SuppressFor(10.0);  // inventory changes during loading are not cooking
        decayGate_.Restart();         // the loading screen may already have a player
        lastSaveInfo_ = L"loaded " + ev.name + L" -> " + std::to_wstring((int)std::lround(value)) +
                        (stored ? L"" : L" (no record)");
        Log(L"Game loaded %s: hunger %.1f %s", ev.name.c_str(), value,
            stored ? L"(restored)" : L"(no record for this save, using StartHunger)");
    }

    void HandleCrafting(double dt, bool focused) {
        bool keyHeld = cfg_.craftKey && (GetAsyncKeyState(cfg_.craftKey) & 0x8000);
        int pad = cfg_.craftPadButtons;
        bool padHeld = pad && (PadButtonsHeld() & pad) == pad;
        bool held = focused && (keyHeld || padHeld);
        if (!access_->MeatSupported() && held && !warnedNoMeat_) {
            Log(L"Crafting: no meat source (native mode unavailable and no [Meat1] Count pointer)");
            warnedNoMeat_ = true;
        }
        double hunger = model_.Value() + model_.Pending();
        options_ = FoodOptions(cfg_, hunger, *access_);
        if (const Disease* d = sickness_.Current()) {
            int cure = NativeItems() ? IndexOfItem(cfg_.meatItems, d->cure.guid) : -1;
            for (CraftOption& o : MedicineOptions(cfg_, d->tier, cure, d->cure.name)) options_.push_back(o);
        }
        CraftEvent ev = crafter_.Update(held, options_, hunger, dt, *access_);
        switch (ev.result) {
            case CraftResult::Crafted: {
                for (size_t i = 0; i < ev.consumed.size(); ++i) detector_.ExpectDecrease((int)i, ev.consumed[i]);
                const CraftOption& o = options_[ev.option];
                if (ev.medicine) {
                    sickness_.Treat(ev.amount);
                    Log(L"Took %s for %s: -%.0f sickness", o.name.c_str(),
                        sickness_.Current() ? sickness_.Current()->name.c_str() : L"?", ev.amount);
                } else {
                    model_.Feed(ev.amount);
                    Log(L"Crafted %s: +%.0f hunger", o.name.c_str(), ev.amount);
                }
                flash_ = 1.0;
                recipeTimer_ = 3.0;
                break;
            }
            case CraftResult::RecipeChanged: recipeTimer_ = 3.0; break;
            case CraftResult::NotEnoughMeat: {
                bool med = crafter_.Selected() >= 0 && options_[crafter_.Selected()].medicine;
                if (!access_->MeatSupported()) Toast(L"MEAT NOT CONFIGURED (SEE INI)", true);
                else if (med && !NativeItems()) Toast(L"MEDICINE NEEDS NATIVE GAME ACCESS", true);
                else Toast(med ? L"NOT ENOUGH CURE ITEMS" : L"NOT ENOUGH FOOD", true);
                break;
            }
            case CraftResult::Full: Toast(L"NOT HUNGRY", true); break;
            case CraftResult::WriteFailed: Toast(L"CRAFTING FAILED", true); Log(L"Crafting: writing meat count failed"); break;
            case CraftResult::NoRecipe: Toast(L"NO RECIPES ENABLED", true); break;
            case CraftResult::Cancelled:
            case CraftResult::None: break;
        }
        if (crafter_.Crafting()) recipeTimer_ = std::max(recipeTimer_, 1.0);
        // Crafting animation: crouch while the craft is held, stand up after.
        int stance = pose_.Update(crafter_.Crafting(), cfg_.crouchWhileCrafting, access_->Crouching());
        if (stance != kStanceNone) {
            access_->RequestStance(stance);
            Log(stance == kStanceCrouch ? L"Crafting: Aloy crouches" : L"Crafting: Aloy stands up");
        }
    }

    // Native backend reading the full item list (food + cures).
    bool NativeItems() const { return access_->MeatTypes() == (int)cfg_.meatItems.size() && !cfg_.meatItems.empty(); }

    // Meat items only (the game spending machine parts must not feed you).
    bool IsMeat(int index) const {
        if (!NativeItems()) return true;
        const uint8_t* g = cfg_.meatItems[index].guid;
        for (const auto* list : {&cfg_.food.white, &cfg_.food.green, &cfg_.food.blue})
            if (IndexOfItem(*list, g) >= 0) return true;
        return false;
    }

    void HandleSickness(double dt, bool active) {
        int started = sickness_.Tick(dt, active, model_.Value());
        if (started >= 0) {
            const Disease& d = Diseases()[started];
            std::wstring name = d.name;
            std::transform(name.begin(), name.end(), name.begin(), ::towupper);
            Toast(L"YOU CAUGHT " + name, true);
            Log(L"Sickness: caught %s (tier %d), cure: %s from %s", d.name.c_str(), d.tier, d.cure.name.c_str(),
                d.source.c_str());
        }
        if (sickness_.JustRolled())
            Log(L"Sickness roll: no disease (chance T1 %.1f%% .. T4 %.1f%%), next in %.0f min of play",
                DiseaseChance(cfg_, 1, model_.Value()) * 100, DiseaseChance(cfg_, 4, model_.Value()) * 100,
                cfg_.sickness.rollEveryMinutes);
        if (sickness_.JustCured()) {
            Toast(L"CURED", false);
            Log(L"Sickness: cured");
        }
    }

    void HandleGameMeatUse(double dt) {
        if (!access_->MeatSupported()) return;
        std::vector<std::optional<int>> counts(access_->MeatTypes());
        for (int i = 0; i < (int)counts.size(); ++i) counts[i] = IsMeat(i) ? access_->Count(i) : std::nullopt;
        totalMeat_ = 0;
        bool known = false;
        for (auto& c : counts)
            if (c) { totalMeat_ += *c; known = true; }
        if (!known) totalMeat_ = -1;
        std::vector<int> spent = detector_.Update(counts, dt, cfg_.maxDetectedMeatPerEvent);
        int total = 0;
        for (int s : spent) total += s;
        if (total > 0 && cfg_.feedOnGameMeatUse) {
            // Cooking only rescues a nearly empty bar: it never fills it past the last blocks.
            double feed = GameMeatFeed(model_.Value() + model_.Pending(), total, cfg_.gameMeatUseRestorePerMeat,
                                       cfg_.gameMeatUseFeedsBelow);
            if (feed > 0) {
                model_.Feed(feed);
                flash_ = 1.0;
            }
            Log(L"Game used %d meat (cooking/crafting): +%.0f hunger", total, feed);
        }
    }

    void HandleDeath(const std::optional<double>& hp, double maxHp) {
        bool starved = cfg_.killAtZero && model_.IsEmpty();
        bool sick = cfg_.sickness.killAtFull && sickness_.IsFull();
        if (!starved && !sick && !awaitingRespawn_) return;
        if (awaitingRespawn_ && !starved && !sick && !diedOfSickness_) {  // fed after starving
            awaitingRespawn_ = false;
            return;
        }
        if (!awaitingRespawn_) diedOfSickness_ = !starved;
        if (!access_->HealthSupported()) {
            if (!warnedNoHealth_) Log(L"Hunger reached 0 but health is unavailable (no native access, no [Game] Health)");
            warnedNoHealth_ = true;
            return;
        }
        if (!awaitingRespawn_) {
            if (!hp) return;
            awaitingRespawn_ = true;
            deathTimer_ = 0;
            Log(diedOfSickness_ ? L"Died of sickness: setting health to 0" : L"Starved: setting health to 0");
        }
        if (deathTimer_ < cfg_.deathHoldSeconds) {
            deathTimer_ += 1.0 / 30.0;
            if (hp && *hp > 0) access_->LowerHealthTo(0.0);
            return;
        }
        // Respawned without a detected save load (e.g. checkpoint in memory).
        if (hp && maxHp > 0 && *hp > 0.5 * maxHp) {
            if (diedOfSickness_ && sickness_.Sick()) {
                sickness_.Start(sickness_.DiseaseIndex(), cfg_.sickness.respawnSickness);
                Log(L"Respawn detected: sickness set to %.1f", cfg_.sickness.respawnSickness);
            } else {
                model_.SetValue(cfg_.respawnHunger);
                Log(L"Respawn detected: hunger set to %.1f", cfg_.respawnHunger);
            }
            awaitingRespawn_ = false;
            diedOfSickness_ = false;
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
        if (sel >= 0 && sel < (int)options_.size()) {
            const CraftOption& o = options_[sel];
            h.recipeName = o.name;
            h.recipeMedicine = o.medicine;
            h.recipeAlpha = std::min(1.0, recipeTimer_ / 0.4);
            // "3 WILD MEAT + 3 GREEN MEAT  ->  +55     HAVE 4"
            std::wstring line;
            for (const Ingredient& part : o.parts) {
                if (!line.empty()) line += L" + ";
                line += std::to_wstring(part.count) + L" " + part.label;
            }
            int have = 0;
            h.recipeAfford = PlanCost(o, *access_, nullptr, &have);
            wchar_t buf[64];
            swprintf_s(buf, L"  \u2192  %s%d     HAVE %d", o.medicine ? L"-" : L"+", (int)std::lround(o.amount), have);
            line += buf;
            std::transform(line.begin(), line.end(), line.begin(), ::towupper);
            h.recipeDetail = line;
        }
        if (const Disease* d = sickness_.Current()) {
            h.sick = true;
            h.sickness = sickness_.Value();
            h.sickPending = sickness_.PendingCure();
            h.diseaseName = d->name;
            std::wstring hint = L"CURE: " + d->cure.name + L"  (" + d->source + L")";
            std::transform(hint.begin(), hint.end(), hint.begin(), ::towupper);
            h.cureHint = hint;
        }
        h.totalMeat = totalMeat_;
        h.showControls = cfg_.hud.showControls && cfg_.craftEnabled;
        h.controlKey = KeyName(cfg_.craftKey);
        h.controlPad = cfg_.craftPadButtons;
        h.toast = toast_;
        h.toastAlpha = std::min(1.0, toastTimer_ / 0.4);
        if (debuffs.vignette) f.vignetteAlpha = (float)(0.55 + 0.45 * std::sin(time_ * 2.2));
        if (debug_) {
            wchar_t buf[256];
            h.debugLines.push_back(access_->Status());
            if (access_->HealthSupported())
                swprintf_s(buf, L"Health: %s / %.1f   cap %d%%   %s", hp ? std::to_wstring(*hp).substr(0, 8).c_str() : L"(unreadable)",
                           maxHp, (int)std::lround(debuffs.maxHealthFraction * 100), awaitingRespawn_ ? L"DEAD" : L"");
            else
                swprintf_s(buf, L"Health: unavailable (no native access, [Game] Health not set)");
            h.debugLines.push_back(buf);
            if (!access_->MeatSupported()) h.debugLines.push_back(L"Meat: no source");
            // Food items you have, plus the current cure (the full list has ~170 items).
            int cure = sickness_.Current() && NativeItems() ? IndexOfItem(cfg_.meatItems, sickness_.Current()->cure.guid) : -1;
            std::wstring food;
            for (int i = 0; i < access_->MeatTypes(); ++i) {
                bool isFood = !NativeItems() || i < (int)(cfg_.food.white.size() + cfg_.food.green.size() +
                                                          cfg_.food.blue.size() + cfg_.food.purple.size());
                if (!isFood && i != cure) continue;
                auto c = access_->Count(i);
                if (i == cure) {
                    swprintf_s(buf, L"Cure '%s': %s", access_->MeatName(i).c_str(), c ? std::to_wstring(*c).c_str() : L"(unreadable)");
                    h.debugLines.push_back(buf);
                } else if (!c || *c > 0) {
                    food += (food.empty() ? L"" : L", ") + access_->MeatName(i) + L" " + (c ? std::to_wstring(*c) : L"?");
                }
            }
            h.debugLines.push_back(L"Food: " + (food.empty() ? std::wstring(L"none") : food));
            if (const Disease* d = sickness_.Current())
                swprintf_s(buf, L"Sickness %.2f (-%.1f queued)  %s (tier %d)", sickness_.Value(), sickness_.PendingCure(),
                           d->name.c_str(), d->tier);
            else
                swprintf_s(buf, L"Sickness: healthy   next roll in %.0f s of play: chance T1 %.1f%% .. T4 %.1f%%",
                           sickness_.SecondsToNextRoll(), DiseaseChance(cfg_, 1, model_.Value()) * 100,
                           DiseaseChance(cfg_, 4, model_.Value()) * 100);
            h.debugLines.push_back(buf);
            swprintf_s(buf, L"Hunger %.2f (+%.1f queued)  %s  decay %s", model_.Value(), model_.Pending(),
                       TierName(h.tier),
                       !(inGame && focused) ? L"paused"
                       : decayGate_.Waited() < cfg_.startDelaySeconds ? L"starting" : L"active");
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
    SicknessModel sickness_;
    LoadGate<SaveEvent> loadGate_;  // which full save read is a real load (see load_gate.h)
    bool lastInGame_ = false;
    bool lastPaused_ = false;
    std::optional<double> lastHp_;
    double lastMaxHp_ = 0.0;
    double extraSettle_ = 0.0;
    RationCrafter crafter_;
    std::vector<CraftOption> options_;   // what the craft key can make right now
    bool diedOfSickness_ = false;
    MeatUseDetector detector_;
    DecayGate decayGate_;
    CraftPose pose_;
    CrampScheduler cramps_;
    ResourceSlot painLine_, reactionType_;
    std::unique_ptr<GameAccess> access_;
    SaveMonitor monitor_;
    Overlay overlay_;
    KeyEdge reloadKey_, debugKey_, toggleKey_, flinchKey_, markKey_;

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
