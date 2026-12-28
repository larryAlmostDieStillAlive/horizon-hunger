#include "game/native_game.h"

#include <intrin.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

#include "core/signature.h"
#include "game/log.h"

namespace hunger {

// ---------------------------------------------------------------------------
// Signature resolution
// ---------------------------------------------------------------------------
namespace {

enum class Pick { Unique, First, AllSameRipTarget };

struct SigDef {
    const char* name;
    const char* pattern;
    Pick pick;
};

// Byte patterns of game functions (HFW PC 1.0.37.0). Wildcards cover
// relocations and displacements that differ between builds.
const SigDef kSigs[] = {
    {"Player::GetLocalPlayer", "40 57 48 83 EC 30 48 63 F9 48 8B 0D ? ? ? ? 48 85 C9", Pick::Unique},
    {"Entity_ExportedGetHealth",
     "48 85 C9 74 ? 48 8B 81 ? ? ? ? 48 85 C0 74 ? C5 FA 10 40 ? C3 C5 FA 10 05", Pick::Unique},
    {"Entity_ExportedGetMaxHealth",
     "48 85 C9 74 ? 48 8B 89 ? ? ? ? 48 85 C9 74 ? 48 8B 41 30 C5 FA 10 40 ? C5 FA 58 81 ? ? ? ? C3", Pick::Unique},
    {"Entity_ExportedSetHealth",
     "C5 F8 28 D9 48 85 C9 74 ? 48 8B 41 78 48 85 C0 74 ? 80 78 31 00 74 ? 48 8B 89 ? ? ? ? 48 85 C9 74 ? 48 8B 41 30",
     Pick::Unique},
    {"Inventory::RemoveItem", "44 88 4C 24 20 48 89 4C 24 08 55 53 56 57 41 54 41 57 48 8D 6C 24 D9", Pick::Unique},
    {"JobHeaderCPU::CreateCallableJob",
     "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 BA 10 00 00 00 48 8B F1 49 8B D9 8D 4A 50 E8 ? ? ? ? 48 8B F8 "
     "48 8D 05 ? ? ? ? 48 8D 4F 50",
     Pick::Unique},
    // Two identical copies of the submit function exist; either works.
    {"JobHeaderCPU::SubmitJob", "40 57 41 57 48 83 EC 28 48 8B FA 4C 8B F9 0F B6 52 3A", Pick::First},
    // Several call sites load the main job queue; they must all agree.
    {"MainJobQueue", "48 8D 0D ? ? ? ? C6 40 3B 02 48 8B 13 E8 ? ? ? ? 49 FF C6", Pick::AllSameRipTarget},
};

bool CodeSection(const uint8_t* base, const uint8_t** begin, size_t* size) {
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) return false;
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        if (std::memcmp(sec->Name, ".text", 5) == 0) {
            *begin = base + sec->VirtualAddress;
            *size = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
            return true;
        }
    }
    return false;
}

std::wstring Widen(const char* s) {
    std::wstring w;
    while (*s) w += (wchar_t)*s++;
    return w;
}

}  // namespace

bool ResolveNativeFns(const uint8_t* imageBase, NativeFns* out, std::vector<std::wstring>* log) {
    auto note = [&](const std::wstring& line) {
        if (log) log->push_back(line);
    };
    const uint8_t* code = nullptr;
    size_t codeSize = 0;
    if (!imageBase || !CodeSection(imageBase, &code, &codeSize)) {
        note(L"native: not a 64-bit PE image with a .text section");
        return false;
    }
    const void* found[sizeof(kSigs) / sizeof(kSigs[0])] = {};
    bool ok = true;
    for (size_t i = 0; i < sizeof(kSigs) / sizeof(kSigs[0]); ++i) {
        const SigDef& s = kSigs[i];
        std::vector<int> pat;
        ParsePattern(s.pattern, &pat);
        std::vector<size_t> hits = FindPattern(code, codeSize, pat, 16);
        wchar_t buf[200];
        if (hits.empty()) {
            swprintf_s(buf, L"native: %s NOT FOUND", Widen(s.name).c_str());
            note(buf);
            ok = false;
            continue;
        }
        const uint8_t* addr = code + hits[0];
        if (s.pick == Pick::Unique && hits.size() != 1) {
            swprintf_s(buf, L"native: %s is ambiguous (%zu matches)", Widen(s.name).c_str(), hits.size());
            note(buf);
            ok = false;
            continue;
        }
        if (s.pick == Pick::AllSameRipTarget) {
            const uint8_t* target = RipTarget(addr, 3, 7);
            for (size_t h : hits) {
                if (RipTarget(code + h, 3, 7) != target) {
                    swprintf_s(buf, L"native: %s matches disagree", Widen(s.name).c_str());
                    note(buf);
                    ok = false;
                    target = nullptr;
                    break;
                }
            }
            if (!target) continue;
            addr = target;
        }
        found[i] = addr;
        swprintf_s(buf, L"native: %s at +0x%llX (%zu match%s)", Widen(s.name).c_str(),
                   (unsigned long long)(addr - imageBase), hits.size(), hits.size() == 1 ? L"" : L"es");
        note(buf);
    }
    if (!ok) return false;
    NativeFns f;
    f.getLocalPlayer = reinterpret_cast<decltype(f.getLocalPlayer)>(const_cast<void*>(found[0]));
    f.getHealth = reinterpret_cast<decltype(f.getHealth)>(const_cast<void*>(found[1]));
    f.getMaxHealth = reinterpret_cast<decltype(f.getMaxHealth)>(const_cast<void*>(found[2]));
    f.setHealth = reinterpret_cast<decltype(f.setHealth)>(const_cast<void*>(found[3]));
    f.removeItem = reinterpret_cast<decltype(f.removeItem)>(const_cast<void*>(found[4]));
    f.createJob = reinterpret_cast<decltype(f.createJob)>(const_cast<void*>(found[5]));
    f.submitJob = reinterpret_cast<decltype(f.submitJob)>(const_cast<void*>(found[6]));
    f.jobQueue = const_cast<void*>(found[7]);
    *out = f;
    return true;
}

// ---------------------------------------------------------------------------
// Job body (game thread). Plain C only: SEH cannot unwind C++ objects.
// ---------------------------------------------------------------------------
namespace {

template <typename T>
T At(const void* base, size_t offset) {
    T v;
    std::memcpy(&v, static_cast<const uint8_t*>(base) + offset, sizeof(T));
    return v;
}

void* FindInventory(void* entity) {
    int count = At<int>(entity, hfw::kEntityComponentCount);
    void** comps = At<void**>(entity, hfw::kEntityComponentData);
    if (!comps || count <= 0 || count > 4096) return nullptr;
    for (int i = 0; i < count; ++i) {
        void* comp = comps[i];
        if (!comp) continue;
        void** vtable = *static_cast<void***>(comp);
        auto getRtti = reinterpret_cast<const uint8_t* (*)(void*)>(vtable[0]);
        const uint8_t* rtti = getRtti(comp);
        if (!rtti || rtti[hfw::kRttiKind] != 4) continue;
        const char* name = At<const char*>(rtti, hfw::kRttiCompoundName);
        if (name && std::strcmp(name, "Inventory") == 0) return comp;
    }
    return nullptr;
}

bool ItemMatches(const uint8_t* key, void* item, const uint8_t id[16]) {
    if (std::memcmp(key, id, 16) == 0) return true;
    void* proxy = At<void*>(item, hfw::kItemResource);
    if (!proxy) return false;
    void* locator = *static_cast<void**>(proxy);
    if (!locator) return false;
    return std::memcmp(static_cast<uint8_t*>(locator) + hfw::kLocatorUuid, id, 16) == 0;
}

void ReadAndApply(const NativeFns& fns, void* entity, const JobRequest& req, JobResult* res) {
    float hp = fns.getHealth(entity);
    float maxHp = fns.getMaxHealth(entity);
    res->maxHealth = maxHp;
    // Lowest of: explicit request (death) and the debuffs on the live health.
    double target = req.lowerHealthTo >= 0.0f ? req.lowerHealthTo : -1.0;
    HealthAdjustment adj =
        ApplyDebuffs(hp, maxHp > 0 ? maxHp : req.maxHealthHint, req.debuffs, req.elapsed, req.floorFraction);
    if (adj.write && (target < 0 || adj.health < target)) target = adj.health;
    if (target >= 0 && hp > target) {  // never raises health
        fns.setHealth(entity, (float)target);
        hp = fns.getHealth(entity);
    }
    res->health = hp;

    void* inventory = FindInventory(entity);
    if (!inventory) return;
    res->inventoryFound = true;
    const uint8_t* assoc = At<const uint8_t*>(inventory, hfw::kInventoryItems);
    int capacity = At<int>(inventory, hfw::kInventoryItems + 12);
    if (!assoc || capacity <= 0 || capacity > (1 << 20)) return;

    void* first[kMaxNativeMeats] = {};
    for (int i = 0; i < capacity; ++i) {
        const uint8_t* a = assoc + (size_t)i * hfw::kAssocSize;
        if (At<int>(a, hfw::kAssocHash) == 0) continue;
        void* item = At<void*>(a, hfw::kAssocValue);
        if (!item) continue;
        for (int m = 0; m < req.meatTypes; ++m) {
            if (!ItemMatches(a, item, req.meatIds[m])) continue;
            res->counts[m] += (int)At<uint32_t>(item, hfw::kItemAmount);
            if (!first[m]) first[m] = item;
            break;
        }
    }
    for (int m = 0; m < req.meatTypes; ++m) {
        if (req.remove[m] == 0 || !first[m]) continue;
        uint32_t have = At<uint32_t>(first[m], hfw::kItemAmount);
        uint32_t amount = std::min(req.remove[m], have);
        if (amount == 0) continue;
        // The by-value Ref argument is released by the callee: take a reference for it.
        _InterlockedIncrement(reinterpret_cast<volatile long*>(static_cast<uint8_t*>(first[m]) + hfw::kItemRefCount));
        void* ref = first[m];
        fns.removeItem(inventory, &ref, amount, 0 /* Destroy */, req.showMessage);
        // Do not touch the item afterwards: an emptied stack may already be freed.
        // The next job reads the real counts again.
        res->removed[m] = amount;
        res->counts[m] -= (int)amount;
    }
}

void RunLocked(const NativeFns& fns, void* entity, const JobRequest& req, JobResult* res) {
    auto* lock = reinterpret_cast<CRITICAL_SECTION*>(static_cast<uint8_t*>(entity) + hfw::kEntityLock);
    EnterCriticalSection(lock);
    __try {
        ReadAndApply(fns, entity, req, res);
    } __finally {
        LeaveCriticalSection(lock);
    }
}

}  // namespace

void RunGameJob(const NativeFns& fns, const JobRequest& req, JobResult* res) {
    *res = JobResult{};
    res->seq = req.seq;
    res->ran = true;
    __try {
        void* player = fns.getLocalPlayer(0);
        if (!player) return;
        void* entity = At<void*>(player, hfw::kPlayerEntity);
        if (!entity) return;
        res->playerPresent = true;
        RunLocked(fns, entity, req, res);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        res->faulted = true;
        res->faultCode = GetExceptionCode();
    }
}

// ---------------------------------------------------------------------------
// Channel between the mod thread and game job threads
// ---------------------------------------------------------------------------
// Everything below the mutex is shared with job threads.
struct NativeChannel {
    std::mutex mutex;
    NativeFns fns;
    JobResult result;           // newest result (highest seq)
    uint64_t resultCount = 0;   // bumped for every accepted result
    uint64_t waitingSeq = 0;    // job the mod thread waits for
    bool waiting = false;
    double lastRun = -1;        // when the previous job ran, seconds (drain time)
};

// One per submitted job: the job runs exactly the request it was given, even
// if it runs late, so two jobs never share (and repeat) the same removals.
struct JobTicket {
    NativeChannel* channel;
    JobRequest request;
};

namespace {

void JobEntry(void* userData) {
    auto* ticket = static_cast<JobTicket*>(userData);
    NativeChannel* ch = ticket->channel;
    double now;
    if (ch->fns.clockSeconds) {
        now = ch->fns.clockSeconds();
    } else {
        LARGE_INTEGER t, freq;
        QueryPerformanceCounter(&t);
        QueryPerformanceFrequency(&freq);
        now = (double)t.QuadPart / (double)freq.QuadPart;
    }
    {
        std::lock_guard<std::mutex> lock(ch->mutex);
        double elapsed = ch->lastRun >= 0 ? now - ch->lastRun : 0.0;
        ticket->request.elapsed = std::clamp(elapsed, 0.0, 1.0);  // no catch-up drain after pauses
        ch->lastRun = now;
    }
    JobResult res;
    RunGameJob(ch->fns, ticket->request, &res);
    {
        std::lock_guard<std::mutex> lock(ch->mutex);
        if (res.seq >= ch->result.seq) {
            ch->result = res;
            ++ch->resultCount;
        }
        if (res.seq == ch->waitingSeq) ch->waiting = false;
    }
    delete ticket;
}

bool SubmitGuarded(const NativeFns& fns, JobTicket* ticket, bool* maybeQueued, DWORD* code) {
    __try {
        void* job = nullptr;
        fns.createJob(&job, nullptr, nullptr, ticket, &JobEntry);
        if (!job) return false;
        *maybeQueued = true;
        fns.submitJob(fns.jobQueue, job);
        // Drop our reference (the queue holds its own).
        auto* refs = reinterpret_cast<volatile short*>(static_cast<uint8_t*>(job) + hfw::kJobRefCount);
        if (_InterlockedDecrement16(refs) == 0) {
            void** vtable = *static_cast<void***>(job);
            reinterpret_cast<void (*)(void*)>(vtable[2])(job);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *code = GetExceptionCode();
        return false;
    }
}

}  // namespace

NativeGame::NativeGame(const NativeFns& fns, const Config& config) : cfg_(config), channel_(new NativeChannel) {
    channel_->fns = fns;
}

void NativeGame::SetConfig(const Config& config) {
    bool sameMeat = config.meatItems.size() == cfg_.meatItems.size();
    for (size_t i = 0; sameMeat && i < config.meatItems.size(); ++i)
        sameMeat = std::memcmp(config.meatItems[i].guid, cfg_.meatItems[i].guid, 16) == 0;
    cfg_ = config;
    if (!sameMeat) {
        haveSnapshot_ = false;  // counts are per item list
        std::fill(std::begin(queuedRemove_), std::end(queuedRemove_), 0u);
    }
}

void NativeGame::Poll(double dt) {
    snapshotAge_ += dt;
    sinceSubmit_ += dt;
    submitBackoff_ = std::max(0.0, submitBackoff_ - dt);
    bool waiting;
    {
        std::lock_guard<std::mutex> lock(channel_->mutex);
        waiting = channel_->waiting;
        if (channel_->resultCount != seenCount_) {
            seenCount_ = channel_->resultCount;
            const JobResult& r = channel_->result;
            if (r.seq == inFlightSeq_) {  // only the job that carried the removals settles them
                for (int i = 0; i < kMaxNativeMeats; ++i) {
                    if (inFlightRemove_[i] && r.removed[i] < inFlightRemove_[i])
                        Log(L"Native: removed %u of %u %s", r.removed[i], inFlightRemove_[i],
                            i < (int)cfg_.meatItems.size() ? cfg_.meatItems[i].name.c_str() : L"?");
                    inFlightRemove_[i] = 0;
                }
            }
            if (r.faulted && !warnedFault_) {
                Log(L"Native: game job faulted (0x%08lX); data unavailable this tick", r.faultCode);
                warnedFault_ = true;
            }
            if (r.playerPresent && !r.faulted && !r.inventoryFound && !warnedNoInventory_) {
                Log(L"Native: player found but no Inventory component; meat unavailable");
                warnedNoInventory_ = true;
            }
            if (r.playerPresent && !r.faulted && !loggedPlayer_) {
                Log(L"Native: player found, health %.1f / %.1f", r.health, r.maxHealth);
                loggedPlayer_ = true;
            }
            if (r.faulted) {
                haveSnapshot_ = false;
            } else {
                snapshot_ = r;
                haveSnapshot_ = true;
                snapshotAge_ = 0;
            }
        }
    }
    if (waiting) {
        inFlightFor_ += dt;
        if (inFlightFor_ < 3.0) return;
        // The job was dropped or the game is stalled: stop waiting for it. If it
        // still runs later it applies only its own request; its removals were
        // already shown as spent, so they are not queued again.
        if (!warnedStuck_) Log(L"Native: game job not run for 3 s (loading or paused?); sending a new one");
        warnedStuck_ = true;
        {
            std::lock_guard<std::mutex> lock(channel_->mutex);
            channel_->waiting = false;
        }
        std::fill(std::begin(inFlightRemove_), std::end(inFlightRemove_), 0u);
        inFlightSeq_ = 0;
    }
    if (sinceSubmit_ >= 0.05 && submitBackoff_ <= 0) Submit();
}

void NativeGame::Submit() {
    auto* ticket = new JobTicket{channel_, {}};
    JobRequest& req = ticket->request;
    req.seq = ++nextSeq_;
    req.lowerHealthTo = queuedLowerHealth_;
    req.debuffs = debuffs_;
    req.floorFraction = floor_;
    req.maxHealthHint = maxHint_;
    req.meatTypes = std::min<int>((int)cfg_.meatItems.size(), kMaxNativeMeats);
    for (int i = 0; i < req.meatTypes; ++i) {
        std::memcpy(req.meatIds[i], cfg_.meatItems[i].guid, 16);
        req.remove[i] = queuedRemove_[i];
    }
    uint32_t sent[kMaxNativeMeats];
    std::copy(std::begin(queuedRemove_), std::end(queuedRemove_), sent);
    const uint64_t seq = req.seq;  // `req` may be freed by the job once submitted
    {
        std::lock_guard<std::mutex> lock(channel_->mutex);
        channel_->waitingSeq = seq;
        channel_->waiting = true;
    }
    DWORD code = 0;
    bool maybeQueued = false;
    // After this call the ticket belongs to the job (it frees it), unless no job was created.
    if (!SubmitGuarded(channel_->fns, ticket, &maybeQueued, &code)) {
        {
            std::lock_guard<std::mutex> lock(channel_->mutex);
            channel_->waiting = false;
        }
        if (!maybeQueued) delete ticket;  // otherwise it may still run: leak instead of a double free
        Log(L"Native: submitting a game job failed (0x%08lX); retrying in %.0f s", code, nextBackoff_);
        submitBackoff_ = nextBackoff_;
        nextBackoff_ = std::min(30.0, nextBackoff_ * 2);
        if (maybeQueued) {  // its removals may still happen: do not send them twice
            std::fill(std::begin(queuedRemove_), std::end(queuedRemove_), 0u);
            queuedLowerHealth_ = -1.0f;
        }
        return;
    }
    nextBackoff_ = 1.0;
    std::copy(std::begin(sent), std::end(sent), inFlightRemove_);
    std::fill(std::begin(queuedRemove_), std::end(queuedRemove_), 0u);
    inFlightSeq_ = seq;
    queuedLowerHealth_ = -1.0f;
    sinceSubmit_ = 0;
    inFlightFor_ = 0;
}

bool NativeGame::InGame() const { return Fresh() && snapshot_.playerPresent; }

std::optional<double> NativeGame::Health() {
    if (!InGame()) return std::nullopt;
    return snapshot_.health;
}

std::optional<double> NativeGame::MaxHealth() {
    if (!InGame() || snapshot_.maxHealth <= 0) return std::nullopt;
    return snapshot_.maxHealth;
}

bool NativeGame::LowerHealthTo(double value) {
    if (!InGame()) return false;
    float v = (float)std::max(0.0, value);
    if (queuedLowerHealth_ < 0 || v < queuedLowerHealth_) queuedLowerHealth_ = v;
    return true;
}

std::optional<int> NativeGame::Count(int index) {
    if (!InGame() || !snapshot_.inventoryFound || index >= kMaxNativeMeats) return std::nullopt;
    int c = snapshot_.counts[index] - (int)queuedRemove_[index] - (int)inFlightRemove_[index];
    return std::max(0, c);
}

bool NativeGame::SetCount(int index, int value) {
    auto cur = Count(index);
    if (!cur) return false;
    if (value < *cur) queuedRemove_[index] += (uint32_t)(*cur - value);
    return value <= *cur;  // the game only lets the mod remove meat
}

std::wstring NativeGame::Status() const {
    if (!haveSnapshot_) return L"Backend: native (waiting for the game)";
    if (!snapshot_.playerPresent) return L"Backend: native (no player loaded)";
    return std::wstring(L"Backend: native") + (snapshot_.inventoryFound ? L"" : L" (inventory not found)");
}

}  // namespace hunger
