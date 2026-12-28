#include "game/reaction_spy.h"

#include <windows.h>

#include <MinHook.h>

#include <cstdio>
#include <cstring>

#include "game/native_game.h"

namespace hunger {
namespace {

constexpr int kDump = 48;       // bytes read behind each pointer argument
constexpr int kMaxRecords = 256; // pending records
constexpr int kMaxPerTarget = 300;

struct Record {
    int target;
    bool player;
    uint64_t args[6];
    float f;
    bool dumped[2];
    uint8_t dump[2][kDump];
};

CRITICAL_SECTION g_lock;
Record g_records[kMaxRecords];
int g_count = 0;
int g_dropped = 0;
volatile long g_seen[8] = {}, g_seenPlayer[8] = {};
void* (*g_getLocalPlayer)(int) = nullptr;

enum Target { kFlinch, kHitSeries, kStagger, kSay, kRequest, kHitSet, kSeriesStart, kTargets };
const char* const kNames[kTargets] = {"Flinch", "TriggerFullHitReactionSeries", "StaggerActivate",
                                       "SayContextualSpeech", "RequestContextualReaction", "ActivateHitReactionSet",
                                       "HitSeriesStart"};

// Plain C (SEH): copy a few bytes from a pointer the game passed, if readable.
bool SafeCopy(const void* p, uint8_t* out) {
    if (reinterpret_cast<uintptr_t>(p) < 0x10000) return false;
    __try {
        std::memcpy(out, p, kDump);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool IsPlayer(void* entity) {
    __try {
        void* player = g_getLocalPlayer ? g_getLocalPlayer(0) : nullptr;
        return player && *reinterpret_cast<void**>(static_cast<uint8_t*>(player) + hfw::kPlayerEntity) == entity;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void Note(int target, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5, float f,
          int dumpArg0, int dumpArg1) {
    bool player = IsPlayer(reinterpret_cast<void*>(a0));
    // Aloy's own calls are what we look for: keep many of those, few of the rest.
    if (InterlockedIncrement(player ? &g_seenPlayer[target] : &g_seen[target]) > (player ? kMaxPerTarget : 8)) return;
    Record r = {};
    r.target = target;
    r.player = player;
    uint64_t a[6] = {a0, a1, a2, a3, a4, a5};
    std::memcpy(r.args, a, sizeof a);
    r.f = f;
    if (dumpArg0 >= 0) r.dumped[0] = SafeCopy(reinterpret_cast<void*>(a[dumpArg0]), r.dump[0]);
    if (dumpArg1 >= 0) r.dumped[1] = SafeCopy(reinterpret_cast<void*>(a[dumpArg1]), r.dump[1]);
    EnterCriticalSection(&g_lock);
    if (g_count < kMaxRecords) g_records[g_count++] = r;
    else ++g_dropped;
    LeaveCriticalSection(&g_lock);
}

using U = uint64_t;
// Integer-argument functions: forward 4 register and 8 stack arguments unchanged.
using IntFn = U (*)(U, U, U, U, U, U, U, U, U, U, U, U);
IntFn o_hitSeries, o_say, o_request, o_hitSet;
U Hook_HitSeries(U a, U b, U c, U d, U e, U f, U g, U h, U i, U j, U k, U l) {
    Note(kHitSeries, a, b, c, d, e, f, 0, 1, 2);
    return o_hitSeries(a, b, c, d, e, f, g, h, i, j, k, l);
}
U Hook_Say(U a, U b, U c, U d, U e, U f, U g, U h, U i, U j, U k, U l) {
    Note(kSay, a, b, c, d, e, f, 0, 1, 2);
    return o_say(a, b, c, d, e, f, g, h, i, j, k, l);
}
U Hook_Request(U a, U b, U c, U d, U e, U f, U g, U h, U i, U j, U k, U l) {
    Note(kRequest, a, b, c, d, e, f, 0, 1, 2);
    return o_request(a, b, c, d, e, f, g, h, i, j, k, l);
}
U Hook_HitSet(U a, U b, U c, U d, U e, U f, U g, U h, U i, U j, U k, U l) {
    Note(kHitSet, a, b, c, d, e, f, 0, 1, 2);
    return o_hitSet(a, b, c, d, e, f, g, h, i, j, k, l);
}
// Float in the second slot (xmm1): typed so it is passed through.
using FlinchFn = U (*)(U, float);
FlinchFn o_flinch;
U Hook_Flinch(U a, float f) {
    Note(kFlinch, a, 0, 0, 0, 0, 0, f, -1, -1);
    return o_flinch(a, f);
}
using StaggerFn = U (*)(U, float, U, U, U, U, U, U, U, U);
StaggerFn o_stagger;
U Hook_Stagger(U a, float f, U c, U d, U e, U g, U h, U i, U j, U k) {
    Note(kStagger, a, 0, c, d, e, g, f, 3, 4);
    return o_stagger(a, f, c, d, e, g, h, i, j, k);
}

// Starts a hit reaction series (every reaction the game plays goes through here):
// (series instance, float severity, hit info, int). Logged args: entity, instance,
// series resource (+0x170, GGUUID at +8), hit info, its damage type, r9.
uint64_t SafeRead64(uint64_t p) {
    if (p < 0x10000) return 0;
    __try {
        return *reinterpret_cast<const uint64_t*>(p);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
StaggerFn o_seriesStart;
U Hook_SeriesStart(U a, float f, U c, U d, U e, U g, U h, U i, U j, U k) {
    Note(kSeriesStart, SafeRead64(a + 0x178), a, SafeRead64(a + 0x170), c, SafeRead64(c), d, f, 2, 4);
    return o_seriesStart(a, f, c, d, e, g, h, i, j, k);
}

struct Site {
    int target;
    uintptr_t rva;
    const char* prologue;  // first bytes on 1.5.80.0
    void* hook;
    void** original;
};

bool Matches(const uint8_t* p, const char* hex) {
    for (const char* s = hex; *s;) {
        unsigned v = 0;
        if (sscanf_s(s, "%2x", &v) != 1 || *p++ != (uint8_t)v) return false;
        s += 2;
        while (*s == ' ') ++s;
    }
    return true;
}

}  // namespace

bool InstallReactionSpy(const uint8_t* base, void* (*getLocalPlayer)(int), std::wstring* report) {
    InitializeCriticalSection(&g_lock);
    g_getLocalPlayer = getLocalPlayer;
    const Site sites[] = {
        {kFlinch, 0x10A54D0, "48 85 C9 0F 84 29 01 00 00 53 48 83 EC 60", (void*)&Hook_Flinch, (void**)&o_flinch},
        {kHitSeries, 0x10A56B0, "48 85 C9 0F 84 65 01 00 00 48 8B C4 48 89 58 10", (void*)&Hook_HitSeries,
         (void**)&o_hitSeries},
        {kStagger, 0xF9B780, "48 85 C9 0F 84 FC 02 00 00 55 41 56 41 57", (void*)&Hook_Stagger, (void**)&o_stagger},
        {kSay, 0x1008A60, "48 85 C9 0F 84 B8 05 00 00 48 8B C4 55 57 41 56", (void*)&Hook_Say, (void**)&o_say},
        {kRequest, 0x1009030, "48 85 C9 0F 84 AE 05 00 00 48 8B C4 55 57 41 56", (void*)&Hook_Request,
         (void**)&o_request},
        {kHitSet, 0x10B3F40, "48 85 C9 74 44 53 48 83 EC 20 48 8B DA 48 85 D2", (void*)&Hook_HitSet, (void**)&o_hitSet},
        {kSeriesStart, 0x10A91D0, "48 8B C4 55 48 81 EC A0 01 00 00 80 B9 91 01 00", (void*)&Hook_SeriesStart,
         (void**)&o_seriesStart},
    };
    MH_STATUS init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        *report = L"reaction spy: MinHook init failed";
        return false;
    }
    int hooked = 0;
    std::wstring missing;
    for (const Site& s : sites) {
        void* fn = const_cast<uint8_t*>(base + s.rva);
        if (!Matches(base + s.rva, s.prologue) || MH_CreateHook(fn, s.hook, s.original) != MH_OK ||
            MH_EnableHook(fn) != MH_OK) {
            missing += L" ";
            for (const char* c = kNames[s.target]; *c; ++c) missing += (wchar_t)*c;
            continue;
        }
        ++hooked;
    }
    *report = L"reaction spy: watching " + std::to_wstring(hooked) + L" game functions" +
              (missing.empty() ? L"" : L" (not this game build:" + missing + L")");
    return hooked > 0;
}

std::vector<std::wstring> DrainReactionSpy() {
    Record local[kMaxRecords];
    int n, dropped;
    EnterCriticalSection(&g_lock);
    n = g_count;
    dropped = g_dropped;
    std::memcpy(local, g_records, sizeof(Record) * n);
    g_count = 0;
    g_dropped = 0;
    LeaveCriticalSection(&g_lock);
    std::vector<std::wstring> out;
    for (int i = 0; i < n; ++i) {
        const Record& r = local[i];
        wchar_t buf[256];
        swprintf_s(buf, L"Spy %hs%s f=%.3f args %llX %llX %llX %llX %llX %llX", kNames[r.target],
                   r.player ? L" [PLAYER]" : L"", r.f, r.args[0], r.args[1], r.args[2], r.args[3], r.args[4],
                   r.args[5]);
        out.push_back(buf);
        for (int d = 0; d < 2; ++d) {
            if (!r.dumped[d]) continue;
            std::wstring line = L"    dump " + std::to_wstring(d) + L":";
            for (int b = 0; b < kDump; ++b) {
                wchar_t h[4];
                swprintf_s(h, L" %02X", r.dump[d][b]);
                line += h;
            }
            out.push_back(line);
        }
    }
    if (dropped) out.push_back(L"Spy: " + std::to_wstring(dropped) + L" records dropped");
    return out;
}

}  // namespace hunger
