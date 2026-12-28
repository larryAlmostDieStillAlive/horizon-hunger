#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

#include "game/game_access.h"

namespace hunger {

constexpr int kMaxNativeMeats = 256;  // food items + every disease cure

// Structure offsets of the game (Decima engine, HFW PC). Facts from public
// reverse-engineering research, checked against game versions 1.0.37.0 and 1.5.80.0.
namespace hfw {
constexpr size_t kPlayerEntity = 0x48;              // Player::m_Entity
constexpr size_t kEntityComponentCount = 0xA0;      // EntityComponentContainer: Array { int len; int max; T* data; }
constexpr size_t kEntityComponentData = 0xA8;
constexpr size_t kEntityLock = 0x298;               // Entity::m_EntityAccessMutex (CRITICAL_SECTION)
constexpr size_t kRttiKind = 0x4;                   // RTTI::m_Type, 4 = compound
constexpr size_t kRttiCompoundName = 0x40;          // RTTICompound::m_TypeName
constexpr size_t kInventoryItems = 0x60;            // Inventory::m_Items HashMap { Assoc* data; int num; int cap; }
constexpr size_t kAssocSize = 32;                   // { GGUUID key; Item* value; int hash; }
constexpr size_t kAssocValue = 16;
constexpr size_t kAssocHash = 24;
constexpr size_t kItemRefCount = 0x18;              // RTTIRefObject::m_FlagsAndRefCount
constexpr size_t kItemResource = 0x48;              // InventoryItem::m_EntityResource (StreamingRef)
constexpr size_t kItemAmount = 0x50;                // InventoryItem::m_Amount (uint32)
constexpr size_t kLocatorUuid = 0x10;               // StreamingRef proxy -> LocatorData -> m_UUID
constexpr size_t kJobRefCount = 0x38;               // JobHeaderCPU::m_RefCount (int16)
}  // namespace hfw

// Game functions found by signature. Exposed so tests can supply fakes.
struct NativeFns {
    void* (*getLocalPlayer)(int index) = nullptr;
    float (*getHealth)(void* entity) = nullptr;
    float (*getMaxHealth)(void* entity) = nullptr;
    void (*setHealth)(void* entity, float value) = nullptr;
    // Inventory::RemoveItem(this, Ref<InventoryItem> by value, amount, EInventoryItemRemoveType, showMessage).
    // MSVC passes the Ref as a pointer to a temporary that the callee releases.
    uint32_t (*removeItem)(void* inventory, void** itemRef, uint32_t amount, uint8_t removeType,
                           bool showMessage) = nullptr;
    // JobHeaderCPU factory; returns the job in *out (which must start as nullptr).
    void** (*createJob)(void** out, void* a, void* b, void* userData, void (*callback)(void*)) = nullptr;
    void (*submitJob)(void* queue, void* job) = nullptr;
    void* jobQueue = nullptr;
    // Global holding the GameModule (optional): pause count +0x20, time scale +0x80.
    const void* gameModuleSlot = nullptr;
    // Entity::Kill(entity, instigator or nullptr, damage info or nullptr = the entity's default). Optional.
    void (*kill)(void* entity, void* instigator, void* damageInfo) = nullptr;
    bool (*isDead)(void* entity) = nullptr;  // optional
    // Crafting stance (optional). HumanoidComponent_sExportedSetStance(entity, EStance) and
    // HumanoidComponent_sExportedIsCrouching(entity). findComponent/humanoidRtti come from
    // IsCrouching's body and only confirm that match.
    void (*setStance)(void* entity, int stance) = nullptr;
    bool (*isCrouching)(void* entity) = nullptr;
    void* (*findComponent)(void* container, const void* rtti) = nullptr;
    const void* humanoidRtti = nullptr;
    // Concentration (BulletTimeComponent): found like the humanoid; max +0x58, current +0x5C.
    void* (*bulletTimeFind)(void* container, const void* rtti) = nullptr;
    const void* bulletTimeRtti = nullptr;
    // HitReactionComponent_sExportedFlinch(entity, float): Aloy's pain reaction (optional).
    void (*flinch)(void* entity, float strength) = nullptr;
    // ContextualReactionComponent_sExportedSayContextualSpeech(entity, line, nullptr, nullptr):
    // Aloy says a line of her own (optional).
    void (*sayContextualSpeech)(void* entity, const void* line, void*, void*) = nullptr;
    // HitReactionComponent_sExportedTriggerFullHitReactionSeries body (optional):
    // (victim, series (GGUUID at +8), source (non-null), double3* pos, vec4* dir, hitLocation, damageType).
    void (*triggerHitSeries)(void* victim, const void* series, void* source, const double* pos, const float* dir,
                             int hitLocation, const void* damageType) = nullptr;
    double (*clockSeconds)() = nullptr;  // not from the game: nullptr = QueryPerformanceCounter (tests inject one)
};

// Search methods, tried in this order for each function. Tests turn some off
// to prove the fallbacks find the same functions.
struct ResolveOptions {
    bool exact = true;    // byte patterns of the known game version
    bool byName = true;   // script export name registered next to the function
    bool relaxed = true;  // short patterns, accepted only if the function's shape matches
};

// Scans a mapped PE image (the running game, or the exe mapped as an image in
// tests). Every step is reported in `log`. Succeeds when the player and health
// functions are found; RemoveItem and the job system are optional (null when
// missing) and have slower fallbacks.
bool ResolveNativeFns(const uint8_t* imageBase, NativeFns* out, std::vector<std::wstring>* log,
                      const ResolveOptions& options = {});

struct JobRequest {
    uint64_t seq = 0;
    float lowerHealthTo = -1.0f;  // < 0: leave health alone
    bool kill = false;            // starvation: the game's own death (SetHealth stops at 1 HP)
    DebuffState debuffs;          // cap + drain against the live health (ApplyDebuffs)
    double floorFraction = 0.05;
    double maxHealthHint = 0;     // used when the game reports no max health
    double elapsed = 0;           // seconds since the previous job ran (drain time)
    int meatTypes = 0;
    uint8_t meatIds[kMaxNativeMeats][16] = {};
    uint32_t remove[kMaxNativeMeats] = {};
    bool showMessage = true;
    int stance = -1;              // EStance to set (0 standing, 1 crouching), -1 = leave it
    float flinch = -1.0f;         // pain flinch strength, < 0 = none
    const uint8_t* reactionSeries = nullptr;      // GGUUID of a hit reaction series to play
    const void* reactionDamageType = nullptr;     // the damage type resource that goes with it
    float concentrationCap = -1.0f; // Concentration held at or below this fraction of max, < 0 = none
    const void* speech = nullptr; // a contextual speech resource for Aloy to say
};

struct JobResult {
    uint64_t seq = 0;             // echoes JobRequest::seq
    bool ran = false;
    bool faulted = false;
    DWORD faultCode = 0;
    bool playerPresent = false;
    bool inventoryFound = false;
    bool dead = false;            // from the game's IsDead, when found
    bool killed = false;          // Kill was called by this job
    float health = 0, maxHealth = 0;
    bool stanceKnown = false;     // IsCrouching was read
    bool crouching = false;
    bool stanceSet = false;       // the requested stance was applied
    bool flinched = false;
    bool spoke = false;
    bool concentrationCapped = false;
    bool reacted = false;
    int counts[kMaxNativeMeats] = {};
    uint32_t removed[kMaxNativeMeats] = {};
};

// The work done on a game job thread: read the player, apply requests.
// Guarded with SEH: a bad pointer reports faulted=true instead of crashing.
void RunGameJob(const NativeFns& fns, const JobRequest& request, JobResult* result);

// A loaded game resource by its GGUUID: an object whose first field is a vtable inside
// the game image and whose next 16 bytes are the id. Scans the process's private
// read-write memory (seconds: call it off the game thread). nullptr if none.
// Whether game time is frozen (pause menu, inventory, map...), read from the global
// holding the GameModule: pause count > 0 and effective time scale 0. nullopt when
// it cannot be read (no GameModule yet, bad pointer). Safe from any thread.
std::optional<bool> GamePaused(const void* slot);

const void* FindGameResource(const uint8_t id[16], const uint8_t* image, size_t imageSize);
// Whether p still is that resource (it may be unloaded later).
bool IsGameResource(const void* p, const uint8_t id[16], const uint8_t* image, size_t imageSize);

struct NativeChannel;

class NativeGame : public GameAccess {
public:
    NativeGame(const NativeFns& fns, const Config& config);

    const wchar_t* Name() const override { return L"native"; }
    void SetConfig(const Config& config) override;
    void Poll(double dt) override;

    bool HealthSupported() const override { return true; }
    bool InGame() const override;
    std::optional<double> Health() override;
    std::optional<double> MaxHealth() override;
    bool LowerHealthTo(double value) override;
    void SetDebuffs(const DebuffState& debuffs, double floorFraction, double maxHealthHint) override {
        debuffs_ = debuffs;
        floor_ = floorFraction;
        maxHint_ = maxHealthHint;
    }

    bool MeatSupported() const override { return !cfg_.meatItems.empty(); }
    std::wstring MeatName(int index) const override { return cfg_.meatItems[index].name; }
    std::wstring Status() const override;

    std::optional<bool> Crouching() override;
    void RequestStance(int stance) override { queuedStance_ = stance; }
    bool FlinchSupported() const override;
    void RequestFlinch(float strength) override { queuedFlinch_ = strength; }
    bool SpeechSupported() const override;
    std::optional<bool> Paused() const override;
    void SetConcentrationCap(float fraction) override { concentrationCap_ = fraction; }
    bool ReactionSupported() const override;
    void RequestReaction(const uint8_t* series, const void* damageType) override {
        queuedSeries_ = series;
        queuedDamageType_ = damageType;
    }
    void RequestSpeech(const void* line) override { queuedSpeech_ = line; }

    int MeatTypes() const override { return (int)cfg_.meatItems.size(); }
    std::optional<int> Count(int index) override;
    bool SetCount(int index, int value) override;

private:
    void Submit();
    bool Fresh() const { return haveSnapshot_ && snapshotAge_ < 1.5; }

    Config cfg_;
    NativeChannel* channel_;  // shared with game job threads; never freed (jobs may outlive us)
    JobResult snapshot_;
    bool haveSnapshot_ = false;
    double snapshotAge_ = 0;
    double sinceSubmit_ = 0;
    double inFlightFor_ = 0;
    double submitBackoff_ = 0;     // after a failed submit
    double nextBackoff_ = 1.0;
    double killCooldown_ = 0;      // after asking the game to kill the player
    uint64_t seenCount_ = 0;       // results received
    uint64_t nextSeq_ = 0;
    uint64_t inFlightSeq_ = 0;     // job whose removals are in inFlightRemove_
    DebuffState debuffs_;
    double floor_ = 0.05, maxHint_ = 0;
    float queuedLowerHealth_ = -1.0f;
    int queuedStance_ = -1;
    float queuedFlinch_ = -1.0f;
    const void* queuedSpeech_ = nullptr;
    float concentrationCap_ = -1.0f;  // kept: sent with every job
    const uint8_t* queuedSeries_ = nullptr;
    const void* queuedDamageType_ = nullptr;
    bool loggedStance_ = false;
    uint32_t queuedRemove_[kMaxNativeMeats] = {};
    uint32_t inFlightRemove_[kMaxNativeMeats] = {};
    bool warnedStuck_ = false, warnedFault_ = false, warnedNoInventory_ = false, loggedPlayer_ = false;
};

}  // namespace hunger
