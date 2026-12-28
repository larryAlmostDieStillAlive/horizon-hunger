// Native backend tests.
//  1. RunGameJob against fake engine structures laid out with the real offsets.
//  2. NativeGame request/response flow through a fake job system.
//  3. Signature resolution against the real game exe (skipped when absent).
#include <windows.h>

#include <cstring>
#include <thread>
#include <vector>

#include "core/config.h"
#include "core/crafting.h"
#include "game/native_game.h"
#include "test_main.h"

using namespace hunger;

namespace {

// ---------- fake engine ----------

template <size_t N>
struct alignas(8) Blob {
    uint8_t b[N] = {};
    template <typename T>
    void Put(size_t off, T v) { std::memcpy(b + off, &v, sizeof(T)); }
    template <typename T>
    T Get(size_t off) const { T v; std::memcpy(&v, b + off, sizeof(T)); return v; }
};

constexpr size_t kFakeRttiSlot = 0x20;  // where fake components keep their RTTI pointer

const uint8_t* FakeGetRtti(void* self) { return static_cast<Blob<0x80>*>(self)->Get<const uint8_t*>(kFakeRttiSlot); }
void* g_vtable[3] = {reinterpret_cast<void*>(&FakeGetRtti), nullptr, nullptr};

struct FakeItem {
    Blob<0xC0> item;
    Blob<0x30> locator;
    void* proxy = nullptr;  // StreamingRefProxy: first field points to the locator
};

struct FakeWorld {
    Blob<0x128> player;
    Blob<0x300> entity;
    Blob<0x80> otherComp, inventory;
    Blob<0x48> otherRtti, inventoryRtti;
    void* components[2] = {};
    Blob<32 * 4> assoc;
    FakeItem wild, bird, junk;

    float health = 80, maxHealth = 100;
    int setHealthCalls = 0;
    struct Removal { void* inventory; void* item; uint32_t amount; uint8_t type; bool show; };
    std::vector<Removal> removals;

    FakeWorld() {
        player.Put<void*>(hfw::kPlayerEntity, entity.b);
        InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(entity.b + hfw::kEntityLock));

        otherRtti.b[hfw::kRttiKind] = 4;
        otherRtti.Put<const char*>(hfw::kRttiCompoundName, "Mover");
        inventoryRtti.b[hfw::kRttiKind] = 4;
        inventoryRtti.Put<const char*>(hfw::kRttiCompoundName, "Inventory");
        for (auto* c : {&otherComp, &inventory}) c->Put<void*>(0, g_vtable);
        otherComp.Put<const uint8_t*>(kFakeRttiSlot, otherRtti.b);
        inventory.Put<const uint8_t*>(kFakeRttiSlot, inventoryRtti.b);
        components[0] = otherComp.b;
        components[1] = inventory.b;
        entity.Put<int>(hfw::kEntityComponentCount, 2);
        entity.Put<void**>(hfw::kEntityComponentData, components);

        uint8_t wildId[16], birdId[16], junkId[16];
        ParseGuid(L"F570080D-4FAA-D04C-BCA9-97BD25D51B60", wildId);
        ParseGuid(L"5A4CFD6B-DA47-724E-B368-85013707837B", birdId);
        ParseGuid(L"11111111-2222-3333-4444-555555555555", junkId);
        MakeItem(&wild, wildId, 7);
        MakeItem(&bird, birdId, 3);
        MakeItem(&junk, junkId, 40);
        // slot 0 empty; slot 1 wild (key = id); slot 2 junk; slot 3 bird (key differs, locator matches)
        uint8_t otherKey[16];
        std::memset(otherKey, 0xAB, 16);
        Slot(1, wildId, &wild);
        Slot(2, junkId, &junk);
        Slot(3, otherKey, &bird);
        inventory.Put<const uint8_t*>(hfw::kInventoryItems, assoc.b);
        inventory.Put<int>(hfw::kInventoryItems + 8, 3);
        inventory.Put<int>(hfw::kInventoryItems + 12, 4);
    }
    ~FakeWorld() { DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(entity.b + hfw::kEntityLock)); }

    void MakeItem(FakeItem* it, const uint8_t id[16], uint32_t amount) {
        std::memcpy(it->locator.b + hfw::kLocatorUuid, id, 16);
        it->proxy = it->locator.b;
        it->item.Put<void*>(hfw::kItemResource, &it->proxy);
        it->item.Put<uint32_t>(hfw::kItemAmount, amount);
        it->item.Put<uint32_t>(hfw::kItemRefCount, 1);
    }
    void Slot(int i, const uint8_t key[16], FakeItem* it) {
        std::memcpy(assoc.b + i * 32, key, 16);
        assoc.Put<void*>(i * 32 + hfw::kAssocValue, it->item.b);
        assoc.Put<int>(i * 32 + hfw::kAssocHash, 0x1234 + i);
    }
};

FakeWorld* g_world = nullptr;
void* g_playerOverride = nullptr;
bool g_noPlayer = false;

void* FakeGetLocalPlayer(int) {
    if (g_noPlayer) return nullptr;
    return g_playerOverride ? g_playerOverride : g_world->player.b;
}
float FakeGetHealth(void*) { return g_world->health; }
float FakeGetMaxHealth(void*) { return g_world->maxHealth; }
void FakeSetHealth(void* entity, float v) {
    CHECK(entity == g_world->entity.b);
    g_world->health = v;
    ++g_world->setHealthCalls;
}
uint32_t FakeRemoveItem(void* inventory, void** ref, uint32_t amount, uint8_t type, bool show) {
    auto* item = static_cast<uint8_t*>(*ref);
    g_world->removals.push_back({inventory, item, amount, type, show});
    uint32_t have;
    std::memcpy(&have, item + hfw::kItemAmount, 4);
    have -= amount;
    std::memcpy(item + hfw::kItemAmount, &have, 4);
    uint32_t refs;  // the callee releases the by-value Ref
    std::memcpy(&refs, item + hfw::kItemRefCount, 4);
    --refs;
    std::memcpy(item + hfw::kItemRefCount, &refs, 4);
    return amount;
}

// ---------- fake job system ----------

struct FakeJob {
    Blob<0x60> mem;
    void* userData = nullptr;
    void (*callback)(void*) = nullptr;
    bool destroyed = false;
};
std::vector<FakeJob*> g_jobs, g_queue;
int g_queueTag = 0;
void FakeDestroy(void* self) {
    for (FakeJob* j : g_jobs)
        if (j->mem.b == self) j->destroyed = true;
}
void* g_jobVtable[3] = {nullptr, nullptr, reinterpret_cast<void*>(&FakeDestroy)};

short Refs(FakeJob* j) { return j->mem.Get<short>(hfw::kJobRefCount); }

void** FakeCreateJob(void** out, void* a, void* b, void* userData, void (*cb)(void*)) {
    CHECK(*out == nullptr && a == nullptr && b == nullptr);
    auto* j = new FakeJob;
    j->mem.Put<void*>(0, g_jobVtable);
    j->mem.Put<short>(hfw::kJobRefCount, 1);
    j->userData = userData;
    j->callback = cb;
    g_jobs.push_back(j);
    *out = j->mem.b;
    return out;
}
void FakeSubmitJob(void* queue, void* job) {
    CHECK(queue == &g_queueTag);
    for (FakeJob* j : g_jobs)
        if (j->mem.b == job) {
            j->mem.Put<short>(hfw::kJobRefCount, (short)(Refs(j) + 1));
            g_queue.push_back(j);
        }
}
void RunQueuedJobs() {
    auto q = g_queue;
    g_queue.clear();
    for (FakeJob* j : q) {
        j->callback(j->userData);
        short r = (short)(Refs(j) - 1);
        j->mem.Put<short>(hfw::kJobRefCount, r);
        if (r == 0) FakeDestroy(j->mem.b);
    }
}

NativeFns FakeFns() {
    NativeFns f;
    f.getLocalPlayer = &FakeGetLocalPlayer;
    f.getHealth = &FakeGetHealth;
    f.getMaxHealth = &FakeGetMaxHealth;
    f.setHealth = &FakeSetHealth;
    f.removeItem = &FakeRemoveItem;
    f.createJob = &FakeCreateJob;
    f.submitJob = &FakeSubmitJob;
    f.jobQueue = &g_queueTag;
    return f;
}

JobRequest MeatRequest() {
    JobRequest r;
    Config c;
    r.meatTypes = (int)c.meatItems.size();
    for (int i = 0; i < r.meatTypes; ++i) std::memcpy(r.meatIds[i], c.meatItems[i].guid, 16);
    return r;
}

// Stance: the humanoid component is looked up in the entity's component
// container (entity + 0xA0) by its RTTI, like HumanoidComponent_sExportedIsCrouching does.
Blob<0x40> g_humanoidRtti, g_humanoid;
Blob<0x40> g_bulletRtti;
Blob<0x80> g_bullet;  // BulletTimeComponent (Concentration): max +0x58, current +0x5C
bool g_crouching = false;
std::vector<std::pair<void*, int>> g_stanceCalls;
void* FakeFindComponent(void* container, const void* rtti) {
    CHECK(container == g_world->entity.b + hfw::kEntityComponentCount);
    if (rtti == g_bulletRtti.b) return g_bullet.b;
    return rtti == g_humanoidRtti.b ? g_humanoid.b : nullptr;
}
// Regression (real game): SetStance takes and releases the entity lock itself;
// called while the mod held it, the lock was released once too often (0xC0000008, crash).
bool EntityLockHeldHere() {
    auto* cs = reinterpret_cast<CRITICAL_SECTION*>(g_world->entity.b + hfw::kEntityLock);
    return (DWORD)(uintptr_t)cs->OwningThread == GetCurrentThreadId() && cs->RecursionCount > 0;
}
void FakeSetStance(void* humanoid, int stance) {
    CHECK(!EntityLockHeldHere());
    g_stanceCalls.push_back({humanoid, stance});
}
bool FakeIsCrouching(void* entity) {
    CHECK(entity == g_world->entity.b);
    return g_crouching;
}
std::vector<std::pair<void*, float>> g_flinchCalls;
void FakeFlinch(void* entity, float strength) {
    CHECK(!EntityLockHeldHere());
    g_flinchCalls.push_back({entity, strength});
}
std::vector<std::pair<void*, const void*>> g_speech;
void FakeSay(void* entity, const void* line, void* a, void* b) {
    CHECK(!EntityLockHeldHere() && a == nullptr && b == nullptr);
    g_speech.push_back({entity, line});
}
struct ReactionCall {
    void* victim; uint8_t series[16]; void* source; double pos[3]; int hitLocation; const void* damageType;
};
std::vector<ReactionCall> g_reactions;
void FakeTriggerSeries(void* victim, const void* series, void* source, const double* pos, const float* dir,
                       int hitLocation, const void* damageType) {
    CHECK(!EntityLockHeldHere() && dir != nullptr);
    ReactionCall c{victim, {}, source, {pos[0], pos[1], pos[2]}, hitLocation, damageType};
    std::memcpy(c.series, static_cast<const uint8_t*>(series) + 8, 16);  // looked up by its GGUUID
    g_reactions.push_back(c);
}
NativeFns StanceFns() {
    NativeFns f = FakeFns();
    f.findComponent = &FakeFindComponent;
    f.humanoidRtti = g_humanoidRtti.b;
    f.setStance = &FakeSetStance;
    f.isCrouching = &FakeIsCrouching;
    f.flinch = &FakeFlinch;
    f.sayContextualSpeech = &FakeSay;
    f.bulletTimeFind = &FakeFindComponent;
    f.triggerHitSeries = &FakeTriggerSeries;
    f.bulletTimeRtti = g_bulletRtti.b;
    return f;
}

}  // namespace

// ---------- 1. job body ----------

// HitReactionComponent_sExportedFlinch(entity, float): the pain reaction, posted like SetStance.
TEST(job_plays_the_pain_flinch_on_the_player_entity_outside_the_lock) {
    FakeWorld w;
    g_world = &w;
    g_flinchCalls.clear();
    JobResult res;
    JobRequest req = MeatRequest();
    RunGameJob(StanceFns(), req, &res);  // nothing asked
    CHECK(g_flinchCalls.empty() && !res.flinched);
    req.flinch = 0.5f;
    RunGameJob(StanceFns(), req, &res);
    CHECK(!res.faulted && res.flinched && g_flinchCalls.size() == 1);
    CHECK(g_flinchCalls[0].first == w.entity.b && g_flinchCalls[0].second == 0.5f);
    RunGameJob(FakeFns(), req, &res);  // not found in this build
    CHECK(!res.faulted && !res.flinched && g_flinchCalls.size() == 1);
}

// SayContextualSpeech(entity, line, nullptr, nullptr): Aloy says a line of her own.
TEST(job_makes_aloy_say_the_requested_line_outside_the_lock) {
    FakeWorld w;
    g_world = &w;
    g_speech.clear();
    static int line;
    JobResult res;
    JobRequest req = MeatRequest();
    RunGameJob(StanceFns(), req, &res);
    CHECK(g_speech.empty() && !res.spoke);
    req.speech = &line;
    RunGameJob(StanceFns(), req, &res);
    CHECK(res.spoke && g_speech.size() == 1 && g_speech[0].first == w.entity.b && g_speech[0].second == &line);
    RunGameJob(FakeFns(), req, &res);  // not found in this build
    CHECK(!res.faulted && !res.spoke && g_speech.size() == 1);
}

// GameModule: int pause count at +0x20, float effective time scale at +0x80 (0 = frozen).
TEST(game_is_paused_when_game_time_is_frozen) {
    alignas(8) uint8_t gm[0x100] = {};
    void* slot = gm;
    auto set = [&](int count, float scale) {
        std::memcpy(gm + 0x20, &count, 4);
        std::memcpy(gm + 0x80, &scale, 4);
    };
    set(0, 1.0f);
    CHECK(GamePaused(&slot) == false);
    set(1, 0.0f);
    CHECK(GamePaused(&slot) == true);
    set(1, 1.0f);  // a pause that keeps time running
    CHECK(GamePaused(&slot) == false);
    set(0, 0.3f);  // slow motion is not a pause
    CHECK(GamePaused(&slot) == false);
    void* none = nullptr;
    CHECK(!GamePaused(&none).has_value() && !GamePaused(nullptr).has_value());
    void* bad = reinterpret_cast<void*>(0x10);
    CHECK(!GamePaused(&bad).has_value());
}

// TriggerFullHitReactionSeries(victim, series, source, pos, dir, -1, damageType): the
// series is found by its GGUUID (at +8), the source must be non-null: Aloy herself.
TEST(job_plays_a_hit_reaction_series_on_aloy_outside_the_lock) {
    FakeWorld w;
    g_world = &w;
    g_reactions.clear();
    static const uint8_t id[16] = {0x57, 0xA8, 0xE8, 0x1D, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    static int damageType;
    JobResult res;
    JobRequest req = MeatRequest();
    RunGameJob(StanceFns(), req, &res);
    CHECK(g_reactions.empty() && !res.reacted);
    req.reactionSeries = id;
    req.reactionDamageType = &damageType;
    RunGameJob(StanceFns(), req, &res);
    CHECK(res.reacted && g_reactions.size() == 1);
    const ReactionCall& c = g_reactions[0];
    CHECK(c.victim == w.entity.b && c.source == w.entity.b && std::memcmp(c.series, id, 16) == 0);
    CHECK(c.hitLocation == -1 && c.damageType == &damageType && c.pos[0] == 0 && c.pos[2] == 0);
    RunGameJob(FakeFns(), req, &res);  // not found in this build
    CHECK(!res.faulted && !res.reacted && g_reactions.size() == 1);
}

// Concentration cap: current (+0x5C) is held at or below cap x max (+0x58).
TEST(job_caps_concentration_below_its_max) {
    FakeWorld w;
    g_world = &w;
    auto set = [](float max, float cur) {
        std::memcpy(g_bullet.b + 0x58, &max, 4);
        std::memcpy(g_bullet.b + 0x5C, &cur, 4);
    };
    auto cur = [] { float v; std::memcpy(&v, g_bullet.b + 0x5C, 4); return v; };
    JobResult res;
    JobRequest req = MeatRequest();
    set(10.0f, 9.0f);
    RunGameJob(StanceFns(), req, &res);  // no cap requested
    CHECK(cur() == 9.0f && !res.concentrationCapped);
    req.concentrationCap = 0.5f;
    RunGameJob(StanceFns(), req, &res);
    CHECK(cur() == 5.0f && res.concentrationCapped);
    set(10.0f, 3.0f);
    RunGameJob(StanceFns(), req, &res);  // already below: untouched
    CHECK(cur() == 3.0f && !res.concentrationCapped);
    RunGameJob(FakeFns(), req, &res);    // not found in this build
    CHECK(!res.faulted && !res.concentrationCapped);
}

// A loaded game resource: vtable pointer (inside the game image) then its GGUUID.
TEST(game_resource_is_found_in_memory_by_its_id) {
    static uint8_t image[64];
    const uint8_t id[16] = {0x31, 0xEF, 0x9B, 0x95, 0xA0, 0x85, 0x48, 0x84, 0x88, 0xF0, 0x2F, 0xB5, 0x84, 0xCC, 0xA6, 0xC8};
    auto* fake = static_cast<uint8_t*>(VirtualAlloc(nullptr, 1 << 16, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    auto* decoy = fake + 0x100;  // same id, but no vtable in the image before it
    std::memcpy(decoy + 8, id, 16);
    auto* obj = fake + 0x2000;
    uint8_t* vt = image + 8;
    std::memcpy(obj, &vt, 8);
    std::memcpy(obj + 8, id, 16);
    CHECK(FindGameResource(id, image, sizeof image) == obj);
    CHECK(IsGameResource(obj, id, image, sizeof image) && !IsGameResource(decoy, id, image, sizeof image));
    obj[8] ^= 1;
    CHECK(FindGameResource(id, image, sizeof image) == nullptr);
    VirtualFree(fake, 0, MEM_RELEASE);
}

TEST(job_sets_the_stance_on_the_player_entity) {
    FakeWorld w;
    g_world = &w;
    g_stanceCalls.clear();
    g_crouching = false;
    JobResult res;
    JobRequest req = MeatRequest();
    RunGameJob(StanceFns(), req, &res);  // no request: only reads
    CHECK(res.stanceKnown && !res.crouching && g_stanceCalls.empty());
    req.stance = 1;  // EStance::CROUCHING
    g_crouching = true;
    RunGameJob(StanceFns(), req, &res);
    CHECK(!res.faulted && res.stanceSet && res.crouching);
    // Regression (real game): SetStance takes the Entity (its lock at +0x298, message queue at
    // +0x2C0), not the HumanoidComponent; given the component it faulted.
    CHECK(g_stanceCalls.size() == 1 && g_stanceCalls[0].first == w.entity.b && g_stanceCalls[0].second == 1);
    NativeFns missing = StanceFns();
    RunGameJob(FakeFns(), req, &res);  // functions not found in this game build
    CHECK(!res.faulted && !res.stanceSet && !res.stanceKnown && res.counts[0] == 7);
}

TEST(job_reads_health_and_meat_counts_from_player_inventory) {
    FakeWorld w;
    g_world = &w;
    JobResult res;
    RunGameJob(FakeFns(), MeatRequest(), &res);
    CHECK(res.ran && !res.faulted && res.playerPresent && res.inventoryFound);
    CHECK_NEAR(res.health, 80, 1e-6);
    CHECK_NEAR(res.maxHealth, 100, 1e-6);
    CHECK(res.counts[0] == 7);  // Wild Meat, matched by key
    CHECK(res.counts[1] == 3);  // Bird Meat, matched by resource locator UUID
    CHECK(res.counts[2] == 0 && res.counts[3] == 0);  // not owned
    CHECK(w.setHealthCalls == 0 && w.removals.empty());  // read-only request
}

TEST(job_reads_every_watched_item_food_and_cures) {
    FakeWorld w;
    g_world = &w;
    JobRequest req = MeatRequest();
    CHECK(req.meatTypes > 100);  // food + every disease cure
    // The last watched item (a cure) owned in slot 2.
    std::memcpy(w.junk.locator.b + hfw::kLocatorUuid, req.meatIds[req.meatTypes - 1], 16);
    JobResult res;
    RunGameJob(FakeFns(), req, &res);
    CHECK(res.ran && !res.faulted);
    CHECK(res.counts[0] == 7 && res.counts[1] == 3);
    CHECK(res.counts[req.meatTypes - 1] == 40);
    CHECK(res.counts[req.meatTypes - 2] == 0);
}

TEST(job_lowers_health_only_when_higher) {
    FakeWorld w;
    g_world = &w;
    JobRequest req = MeatRequest();
    req.lowerHealthTo = 30;
    JobResult res;
    RunGameJob(FakeFns(), req, &res);
    CHECK(w.setHealthCalls == 1);
    CHECK_NEAR(w.health, 30, 1e-6);
    CHECK_NEAR(res.health, 30, 1e-6);
    req.lowerHealthTo = 50;  // above current: never heals
    RunGameJob(FakeFns(), req, &res);
    CHECK(w.setHealthCalls == 1);
    CHECK_NEAR(w.health, 30, 1e-6);
    req.lowerHealthTo = 0;  // starvation death
    RunGameJob(FakeFns(), req, &res);
    CHECK(w.setHealthCalls == 2 && w.health == 0);
}

TEST(job_removes_meat_with_game_function_and_balanced_refcount) {
    FakeWorld w;
    g_world = &w;
    JobRequest req = MeatRequest();
    req.remove[0] = 2;
    req.remove[1] = 10;  // more than owned: capped to 3
    JobResult res;
    RunGameJob(FakeFns(), req, &res);
    CHECK(w.removals.size() == 2);
    if (w.removals.size() == 2) {
        CHECK(w.removals[0].inventory == w.inventory.b && w.removals[0].item == w.wild.item.b);
        CHECK(w.removals[0].amount == 2 && w.removals[0].type == 0 && w.removals[0].show);
        CHECK(w.removals[1].item == w.bird.item.b && w.removals[1].amount == 3);
    }
    CHECK(res.removed[0] == 2 && res.removed[1] == 3);
    CHECK(res.counts[0] == 5 && res.counts[1] == 0);
    CHECK(w.wild.item.Get<uint32_t>(hfw::kItemRefCount) == 1);  // AddRef'd for the callee, callee released
    CHECK(w.bird.item.Get<uint32_t>(hfw::kItemRefCount) == 1);
    CHECK(w.junk.item.Get<uint32_t>(hfw::kItemAmount) == 40);   // unrelated items untouched
}

TEST(job_reports_no_player_in_menus) {
    FakeWorld w;
    g_world = &w;
    g_noPlayer = true;
    JobResult res;
    RunGameJob(FakeFns(), MeatRequest(), &res);
    g_noPlayer = false;
    CHECK(res.ran && !res.faulted && !res.playerPresent && !res.inventoryFound);
}

TEST(job_survives_bad_pointers_and_releases_entity_lock) {
    FakeWorld w;
    g_world = &w;
    g_playerOverride = reinterpret_cast<void*>(0x10);  // reading +0x48 faults
    JobResult res;
    RunGameJob(FakeFns(), MeatRequest(), &res);
    g_playerOverride = nullptr;
    CHECK(res.faulted && res.faultCode == EXCEPTION_ACCESS_VIOLATION);

    // Fault while holding the entity lock: the lock must be released.
    w.entity.Put<void**>(hfw::kEntityComponentData, reinterpret_cast<void**>(0x20));
    RunGameJob(FakeFns(), MeatRequest(), &res);
    CHECK(res.faulted);
    // Critical sections are recursive, so probe from another thread.
    auto* lock = reinterpret_cast<CRITICAL_SECTION*>(w.entity.b + hfw::kEntityLock);
    bool free = false;
    std::thread probe([&] {
        free = TryEnterCriticalSection(lock) != 0;
        if (free) LeaveCriticalSection(lock);
    });
    probe.join();
    CHECK(free);
}

// ---------- 2. NativeGame through the job system ----------

TEST(native_game_snapshots_queues_and_applies_requests_on_job_thread) {
    FakeWorld w;
    g_world = &w;
    Config cfg;
    NativeGame game(FakeFns(), cfg);
    CHECK(game.HealthSupported() && game.MeatSupported() && game.MeatTypes() == (int)cfg.meatItems.size());

    game.Poll(0.1);  // submits the first job
    CHECK(!game.InGame() && !game.Health());
    CHECK(g_queue.size() == 1);
    game.Poll(0.1);  // still in flight: no second job
    CHECK(g_queue.size() == 1);
    RunQueuedJobs();
    game.Poll(0.1);
    CHECK(game.InGame());
    CHECK_NEAR(game.Health().value_or(-1), 80, 1e-6);
    CHECK_NEAR(game.MaxHealth().value_or(-1), 100, 1e-6);
    CHECK(game.Count(0).value_or(-1) == 7 && game.Count(1).value_or(-1) == 3 && game.Count(3).value_or(-1) == 0);

    // Crafting spends 3 Wild Meat; starving caps health.
    CHECK(game.SetCount(0, 4));
    CHECK(game.Count(0).value_or(-1) == 4);  // visible at once (for the crafter and the detector)
    CHECK(!game.SetCount(1, 9));             // the mod never adds meat
    CHECK(game.Count(1).value_or(-1) == 3);
    game.LowerHealthTo(60);
    game.LowerHealthTo(50);                  // lowest request wins
    game.LowerHealthTo(70);
    RunQueuedJobs();                         // job that was submitted by the last Poll (read only)
    game.Poll(0.1);
    RunQueuedJobs();                         // job carrying the requests
    game.Poll(0.1);
    CHECK(w.removals.size() == 1 && w.removals[0].amount == 3 && w.removals[0].item == w.wild.item.b);
    CHECK_NEAR(w.health, 50, 1e-6);
    CHECK(game.Count(0).value_or(-1) == 4);
    CHECK_NEAR(game.Health().value_or(-1), 50, 1e-6);

    // Requests are sent once.
    RunQueuedJobs();
    game.Poll(0.1);
    RunQueuedJobs();
    CHECK(w.removals.size() == 1 && w.setHealthCalls == 1);

    for (FakeJob* j : g_jobs) {
        CHECK(Refs(j) == 0 && j->destroyed);  // every job released exactly once
        delete j;
    }
    g_jobs.clear();
}

TEST(native_game_is_not_in_game_without_player_or_when_stale) {
    FakeWorld w;
    g_world = &w;
    Config cfg;
    NativeGame game(FakeFns(), cfg);
    g_noPlayer = true;
    game.Poll(0.1);
    RunQueuedJobs();
    game.Poll(0.1);
    g_noPlayer = false;
    CHECK(!game.InGame() && !game.Health() && !game.Count(0));
    CHECK(!game.LowerHealthTo(0));
    RunQueuedJobs();
    game.Poll(0.1);
    CHECK(game.InGame());
    game.Poll(2.0);  // job never runs again: data goes stale
    CHECK(!game.InGame());
    RunQueuedJobs();
    for (FakeJob* j : g_jobs) delete j;
    g_jobs.clear();
}

namespace {
double g_clock = 0;
double FakeClock() { return g_clock; }
}  // namespace

// Regression (verifier B1): drain used a stale snapshot and lost every other tick.
TEST(native_drain_matches_configured_rate_when_jobs_lag) {
    for (int lagTicks : {1, 2, 3}) {  // job runs 1..3 mod ticks after it is submitted
        FakeWorld w;
        g_world = &w;
        w.health = 100;
        g_clock = 0;
        NativeFns fns = FakeFns();
        fns.clockSeconds = &FakeClock;
        Config cfg;
        NativeGame game(fns, cfg);
        DebuffState starving;
        starving.drainPerMinute = 2.0;  // 2% of max per minute, no cap
        const double dt = 1.0 / 30.0;
        std::vector<std::pair<int, FakeJob*>> pending;
        int tick = 0;
        for (; tick < 30 * 60; ++tick) {
            g_clock += dt;
            game.Poll(dt);
            game.SetDebuffs(starving, 0.05, 0);
            for (FakeJob* j : g_queue) pending.push_back({tick + lagTicks, j});
            g_queue.clear();
            for (auto it = pending.begin(); it != pending.end();) {
                if (it->first <= tick) {
                    it->second->callback(it->second->userData);
                    it = pending.erase(it);
                } else {
                    ++it;
                }
            }
        }
        CHECK_NEAR(100.0 - w.health, 2.0, 0.2);  // within 10% of one minute of drain
        for (FakeJob* j : g_jobs) delete j;
        g_jobs.clear();
    }
}

// Regression (verifier N1/N3): a late result must not settle a newer job's
// removals, and a job that never runs must not block the backend.
TEST(native_late_or_lost_jobs_do_not_double_count_meat) {
    FakeWorld w;
    g_world = &w;
    Config cfg;
    NativeGame game(FakeFns(), cfg);
    MeatUseDetector detector;
    auto detect = [&] {
        std::vector<std::optional<int>> counts;
        for (int i = 0; i < game.MeatTypes(); ++i) counts.push_back(game.Count(i));
        int spent = 0;
        for (int s : detector.Update(counts, 0.1, 10)) spent += s;
        return spent;
    };
    game.Poll(0.1);
    RunQueuedJobs();
    game.Poll(0.1);  // snapshot (7 wild) and submits read-only job 2
    CHECK(game.Count(0).value_or(-1) == 7);
    CHECK(detect() == 0);
    FakeJob* late = g_queue.back();
    g_queue.clear();  // job 2 is stuck in the engine

    CHECK(game.SetCount(0, 4));  // craft spends 3
    detector.ExpectDecrease(0, 3);
    CHECK(detect() == 0);
    game.Poll(1.0);
    game.Poll(1.0);
    CHECK(g_queue.empty());      // still waiting for job 2
    game.Poll(1.5);              // > 3 s: give up, send job 3 with the removal
    CHECK(g_queue.size() == 1);
    RunQueuedJobs();
    game.Poll(0.1);
    CHECK(w.removals.size() == 1 && w.removals[0].amount == 3);
    CHECK(game.Count(0).value_or(-1) == 4);
    CHECK(detect() == 0);

    late->callback(late->userData);  // job 2 finally runs: older result, ignored
    game.Poll(0.1);
    CHECK(game.Count(0).value_or(-1) == 4);
    CHECK(detect() == 0);
    CHECK(w.removals.size() == 1);
    RunQueuedJobs();
    for (FakeJob* j : g_jobs) delete j;
    g_jobs.clear();
}

// ---------- 3. signatures ----------

TEST(signatures_do_not_match_a_foreign_exe) {
    NativeFns f;
    std::vector<std::wstring> log;
    CHECK(!ResolveNativeFns(reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr)), &f, &log));
    CHECK(!log.empty());
    CHECK(!ResolveNativeFns(nullptr, &f, &log));
}

namespace {
// Known addresses per game version. 1.0.37.0 was checked by hand with dumpbin;
// 1.5.80.0 (the final patch) by three independent searches agreeing: exact
// patterns, script export names and shape-checked short patterns.
struct KnownRvas {
    const wchar_t* version;
    uintptr_t player, maxHealth, health, setHealth, createJob, submitJob, removeItem, queue, kill, isDead;
    // Crafting stance (0 = not checked for this version).
    uintptr_t setStance, isCrouching, findComponent, humanoidRtti, flinch, say, gameModule, hitSeries;
};
const KnownRvas kKnown[] = {
    {L"1.0.37.0", 0x90DB30, 0x959030, 0x959070, 0x9590A0, 0x4F4A00, 0x218670, 0x11FC620, 0x26AE840, 0x94C0A0, 0x9598A0,
     0, 0, 0, 0, 0, 0, 0, 0},
    {L"1.5.80.0", 0x9164B0, 0x9619B0, 0x9619F0, 0x961A20, 0x4FC0A0, 0x21EBF0, 0x1205FE0, 0x26C4080, 0x954A20, 0x962220,
     0x11B2240, 0x11D4330, 0x8FA230, 0x21DD440, 0x10A54D0, 0x1008A60, 0x8983150, 0x10A56B0},
};

std::wstring ExeVersion(const wchar_t* path) {
    DWORD dummy = 0, size = GetFileVersionInfoSizeW(path, &dummy);
    if (!size) return {};
    std::vector<uint8_t> data(size);
    VS_FIXEDFILEINFO* fi = nullptr;
    UINT len = 0;
    if (!GetFileVersionInfoW(path, 0, size, data.data()) || !VerQueryValueW(data.data(), L"\\", (void**)&fi, &len))
        return {};
    wchar_t buf[64];
    swprintf_s(buf, L"%u.%u.%u.%u", HIWORD(fi->dwFileVersionMS), LOWORD(fi->dwFileVersionMS),
               HIWORD(fi->dwFileVersionLS), LOWORD(fi->dwFileVersionLS));
    return buf;
}

// The addresses for the exe under test, or nullptr for a version not in the table.
const KnownRvas* KnownFor(const wchar_t* path) {
    std::wstring v = ExeVersion(path);
    std::printf("    game exe version %ls\n", v.c_str());
    for (const auto& k : kKnown)
        if (v == k.version) return &k;
    return nullptr;
}
}  // namespace

TEST(signatures_resolve_on_the_real_game_exe) {
    HMODULE h = LoadLibraryExW(HFW_EXE_PATH, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!h) {
        std::printf("    SKIP: game exe not found at %ls\n", HFW_EXE_PATH);
        return;
    }
    auto* base = reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(h) & ~(uintptr_t)3);
    NativeFns f;
    std::vector<std::wstring> log;
    bool ok = ResolveNativeFns(base, &f, &log);
    for (auto& l : log) std::printf("    %ls\n", l.c_str());
    CHECK(ok);
    const KnownRvas* k = KnownFor(HFW_EXE_PATH);
    if (!k) std::printf("    note: no known addresses for this version, only resolution is checked\n");
    if (ok && k) {
        auto rva = [&](const void* p) { return (uintptr_t)p - (uintptr_t)base; };
        CHECK(rva((void*)f.getLocalPlayer) == k->player);
        CHECK(rva((void*)f.getMaxHealth) == k->maxHealth);
        CHECK(rva((void*)f.getHealth) == k->health);
        CHECK(rva((void*)f.setHealth) == k->setHealth);
        CHECK(rva((void*)f.createJob) == k->createJob);
        CHECK(rva((void*)f.submitJob) == k->submitJob);
        CHECK(rva((void*)f.removeItem) == k->removeItem);
        CHECK(rva(f.jobQueue) == k->queue);
        CHECK(rva((void*)f.kill) == k->kill);  // jmp target of Entity_ExportedKill
        CHECK(rva((void*)f.isDead) == k->isDead);
        if (k->setStance) {  // jmp target of HumanoidComponent_sExportedSetStance
            CHECK(rva((void*)f.setStance) == k->setStance);
            CHECK(rva((void*)f.isCrouching) == k->isCrouching);
            CHECK(rva((void*)f.findComponent) == k->findComponent);
            CHECK(rva(f.humanoidRtti) == k->humanoidRtti);
            CHECK(rva((void*)f.flinch) == k->flinch);  // jmp target of HitReactionComponent_sExportedFlinch
            CHECK(rva((void*)f.sayContextualSpeech) == k->say);  // jmp target of ..._sExportedSayContextualSpeech
            CHECK(rva((void*)f.gameModuleSlot) == k->gameModule);  // global holding the GameModule
            CHECK(rva((void*)f.triggerHitSeries) == k->hitSeries);  // ..._sExportedTriggerFullHitReactionSeries body
            CHECK(f.bulletTimeFind == f.findComponent && f.bulletTimeRtti != nullptr);  // Concentration
        }
    }
    FreeLibrary(h);
}

// The fallbacks for other game versions must find the very same functions when
// the exact patterns of this version are switched off.
TEST(fallback_searches_find_the_same_functions_on_the_real_exe) {
    HMODULE h = LoadLibraryExW(HFW_EXE_PATH, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!h) {
        std::printf("    SKIP: game exe not found at %ls\n", HFW_EXE_PATH);
        return;
    }
    auto* base = reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(h) & ~(uintptr_t)3);
    auto rva = [&](const void* p) { return p ? (uintptr_t)p - (uintptr_t)base : 0; };
    // Expected: what the exact patterns find (checked against the table above).
    NativeFns exact;
    std::vector<std::wstring> log;
    CHECK(ResolveNativeFns(base, &exact, &log));
    log.clear();

    // Export names only (health functions).
    NativeFns byName;
    ResolveNativeFns(base, &byName, &log, {false, true, false});
    for (auto& l : log) std::printf("    name: %ls\n", l.c_str());
    log.clear();
    CHECK(byName.getMaxHealth == exact.getMaxHealth);
    CHECK(byName.getHealth == exact.getHealth);
    CHECK(byName.setHealth == exact.setHealth);
    CHECK(byName.isDead == exact.isDead);

    // Short shape-checked patterns only.
    NativeFns relaxed;
    bool ok = ResolveNativeFns(base, &relaxed, &log, {false, false, true});
    for (auto& l : log) std::printf("    short: %ls\n", l.c_str());
    log.clear();
    CHECK(ok);
    CHECK(relaxed.getLocalPlayer == exact.getLocalPlayer);
    CHECK(relaxed.getMaxHealth == exact.getMaxHealth);
    CHECK(relaxed.getHealth == exact.getHealth);
    CHECK(relaxed.setHealth == exact.setHealth);
    CHECK(relaxed.jobQueue == nullptr || relaxed.jobQueue == exact.jobQueue);
    CHECK(relaxed.submitJob == nullptr || relaxed.submitJob == exact.submitJob);
    CHECK(relaxed.kill == nullptr || relaxed.kill == exact.kill);
    CHECK(rva((void*)relaxed.getHealth) != 0);
    // RemoveItem and CreateJob have no safe short pattern: optional, left empty.
    CHECK(relaxed.removeItem == nullptr && relaxed.createJob == nullptr);

    // Names and short patterns together (what a different game version gets).
    NativeFns other;
    CHECK(ResolveNativeFns(base, &other, &log, {false, true, true}));
    CHECK(other.getLocalPlayer == exact.getLocalPlayer && other.setHealth == exact.setHealth);
    CHECK(other.isDead == exact.isDead);
    FreeLibrary(h);
}

namespace {
int g_kills = 0;
bool g_dead = false;
void FakeKill(void* entity, void* instigator, void* info) {
    CHECK(entity == g_world->entity.b && instigator == nullptr && info == nullptr);
    ++g_kills;
    g_dead = true;
    g_world->health = 0;
}
bool FakeIsDead(void*) { return g_dead; }
float FakeGetHealthFloorOne(void*) { return std::max(1.0f, g_world->health); }  // like the game: SetHealth stops at 1
}  // namespace

// Regression (real game): SetHealth(0) leaves Aloy at 1 HP; starvation must use Kill.
TEST(starvation_kills_with_the_games_kill_once) {
    FakeWorld w;
    g_world = &w;
    g_kills = 0;
    g_dead = false;
    NativeFns fns = FakeFns();
    fns.getHealth = &FakeGetHealthFloorOne;
    fns.kill = &FakeKill;
    fns.isDead = &FakeIsDead;
    JobRequest req = MeatRequest();
    req.lowerHealthTo = 0;
    req.kill = true;
    JobResult res;
    RunGameJob(fns, req, &res);
    CHECK(g_kills == 1 && res.killed && res.dead);
    RunGameJob(fns, req, &res);  // already dead: no second Kill
    CHECK(g_kills == 1 && !res.killed && res.dead);

    // Through NativeGame: repeated death requests during the hold kill once per 10 s.
    g_kills = 0;
    g_dead = false;
    w.health = 80;
    Config cfg;
    NativeGame game(fns, cfg);
    game.Poll(0.1);
    RunQueuedJobs();
    for (int i = 0; i < 30; ++i) {  // 3 s of the mod asking for health 0
        game.LowerHealthTo(0);
        game.Poll(0.1);
        RunQueuedJobs();
        g_dead = false;  // even if the game says alive again (respawn), no rapid re-kill
    }
    CHECK(g_kills == 1);
    for (FakeJob* j : g_jobs) delete j;
    g_jobs.clear();
}

// Game builds without RemoveItem / the job system still work natively.
TEST(native_game_works_without_job_system_and_remove_item) {
    FakeWorld w;
    g_world = &w;
    NativeFns fns = FakeFns();
    fns.createJob = nullptr;
    fns.submitJob = nullptr;
    fns.jobQueue = nullptr;
    fns.removeItem = nullptr;
    Config cfg;
    NativeGame game(fns, cfg);
    game.Poll(0.1);  // runs at once on this thread
    CHECK(g_queue.empty());
    CHECK(game.InGame());
    CHECK(game.Count(0).value_or(-1) == 7);
    CHECK(game.Status().find(L"[mod thread]") != std::wstring::npos);
    CHECK(game.SetCount(0, 5));
    game.Poll(0.1);
    CHECK(w.removals.empty());                                   // no game function to call
    CHECK(w.wild.item.Get<uint32_t>(hfw::kItemAmount) == 5);     // stack lowered in place
    CHECK(w.wild.item.Get<uint32_t>(hfw::kItemRefCount) == 1);   // no reference taken
    CHECK(game.LowerHealthTo(0));
    game.Poll(0.1);
    CHECK(w.health == 0);
}

int main() {
    int failedCases = 0;
    for (auto& c : t::Registry()) {
        int before = t::Failures();
        c.fn();
        bool ok = t::Failures() == before;
        if (!ok) ++failedCases;
        std::printf("%s %s\n", ok ? "[ OK ]" : "[FAIL]", c.name);
    }
    std::printf("\n%zu tests, %d failed\n", t::Registry().size(), failedCases);
    return failedCases == 0 ? 0 : 1;
}
