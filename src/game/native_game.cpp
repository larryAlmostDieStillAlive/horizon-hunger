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

// How a candidate address is derived from a pattern hit.
enum class Start {
    AtHit,         // the pattern starts at the function entry
    WalkBack,      // the pattern is inside the function: walk back to its entry
    RipTarget,     // the hit is "lea reg,[rip+X]" (7 bytes): X is the result
};

struct PatternDef {
    const char* pattern;
    Pick pick;
    Start start;
};

// Shape checks: a candidate is accepted only if its first bytes look like the
// expected function. They let the fallback searches use short patterns safely.
bool Contains(const uint8_t* p, size_t window, const char* bytes, size_t n) {
    for (size_t i = 0; i + n <= window; ++i)
        if (std::memcmp(p + i, bytes, n) == 0) return true;
    return false;
}
bool LooksLikeGetHealth(const uint8_t* p) {  // test rcx,rcx; je; mov rax,[rcx+X]; ... movss xmm0,[rax+Y]
    return std::memcmp(p, "\x48\x85\xC9\x74", 4) == 0 && std::memcmp(p + 5, "\x48\x8B\x81", 3) == 0 &&
           Contains(p, 32, "\xC5\xFA\x10\x40", 4);
}
bool LooksLikeGetMaxHealth(const uint8_t* p) {  // test rcx,rcx; je; mov rcx,[rcx+X]; ... addss
    return std::memcmp(p, "\x48\x85\xC9\x74", 4) == 0 && std::memcmp(p + 5, "\x48\x8B\x89", 3) == 0 &&
           Contains(p, 48, "\xC5\xFA\x58", 3);
}
bool LooksLikeSetHealth(const uint8_t* p) {  // value in xmm1; test rcx,rcx; mov rax,[rcx+78h]
    return Contains(p, 12, "\x48\x85\xC9\x74", 4) && Contains(p, 24, "\x48\x8B\x41\x78", 4);
}
bool LooksLikeGetLocalPlayer(const uint8_t* p) {  // movsxd rdi,ecx; mov rcx,[rip+players]
    return Contains(p, 16, "\x48\x63\xF9\x48\x8B\x0D", 6);
}
bool LooksLikeSubmitJob(const uint8_t* p) {  // mov rdi,rdx; mov r15,rcx; movzx edx,byte [rdx+3Ah]
    return Contains(p, 32, "\x48\x8B\xFA\x4C\x8B\xF9\x0F\xB6\x52\x3A", 10);
}
bool LooksLikeKill(const uint8_t* p) {  // test rcx,rcx; je far; ... mov rax,[rcx+78h]
    return std::memcmp(p, "\x48\x85\xC9\x0F\x84", 5) == 0 && Contains(p, 48, "\x48\x8B\x41\x78", 4);
}
bool LooksLikeIsDead(const uint8_t* p) {  // test rcx,rcx; je; mov eax,[rcx+X]; shr eax,N; and al,1; ret
    return std::memcmp(p, "\x48\x85\xC9\x74", 4) == 0 && std::memcmp(p + 5, "\x8B\x81", 2) == 0 &&
           Contains(p, 20, "\x24\x01\xC3", 3);
}
bool AnyShape(const uint8_t*) { return true; }

struct TargetDef {
    const char* name;
    bool (*shape)(const uint8_t*);
    const char* exportName;           // script export registered next to the function, or nullptr
    std::vector<PatternDef> exact;    // tried first (this game version)
    std::vector<PatternDef> relaxed;  // tried last (other versions): short, shape-checked
};

// Game functions (HFW PC; exact patterns verified on 1.0.37.0 and 1.5.80.0). Wildcards
// cover relocations and displacements that differ between builds.
const std::vector<TargetDef>& Targets() {
    static const std::vector<TargetDef> targets = {
        {"Player::GetLocalPlayer", &LooksLikeGetLocalPlayer, nullptr,
         {{"40 57 48 83 EC 30 48 63 F9 48 8B 0D ? ? ? ? 48 85 C9", Pick::Unique, Start::AtHit}},
         {{"48 63 F9 48 8B 0D ? ? ? ? 48 85 C9 75 ? 33 C0", Pick::Unique, Start::WalkBack}}},
        {"Entity_ExportedGetHealth", &LooksLikeGetHealth, "Entity_ExportedGetHealth",
         {{"48 85 C9 74 ? 48 8B 81 ? ? ? ? 48 85 C0 74 ? C5 FA 10 40 ? C3 C5 FA 10 05", Pick::Unique, Start::AtHit}},
         {{"48 85 C9 74 ? 48 8B 81 ? ? ? ? 48 85 C0 74 ? C5 FA 10 40", Pick::Unique, Start::AtHit}}},
        {"Entity_ExportedGetMaxHealth", &LooksLikeGetMaxHealth, "Entity_ExportedGetMaxHealth",
         {{"48 85 C9 74 ? 48 8B 89 ? ? ? ? 48 85 C9 74 ? 48 8B 41 30 C5 FA 10 40 ? C5 FA 58 81 ? ? ? ? C3",
           Pick::Unique, Start::AtHit}},
         {{"48 85 C9 74 ? 48 8B 89 ? ? ? ? 48 85 C9 74 ? 48 8B 41 30", Pick::Unique, Start::AtHit}}},
        {"Entity_ExportedSetHealth", &LooksLikeSetHealth, "Entity_ExportedSetHealth",
         {{"C5 F8 28 D9 48 85 C9 74 ? 48 8B 41 78 48 85 C0 74 ? 80 78 31 00 74 ? 48 8B 89 ? ? ? ? 48 85 C9 74 ? "
           "48 8B 41 30",
           Pick::Unique, Start::AtHit}},
         {{"48 85 C9 74 ? 48 8B 41 78 48 85 C0 74 ? 80 78 31 00", Pick::Unique, Start::WalkBack}}},
        {"Inventory::RemoveItem", &AnyShape, nullptr,
         {{"44 88 4C 24 20 48 89 4C 24 08 55 53 56 57 41 54 41 57 48 8D 6C 24 D9", Pick::Unique, Start::AtHit}},
         {}},
        {"JobHeaderCPU::CreateCallableJob", &AnyShape, nullptr,
         {{"48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 BA 10 00 00 00 48 8B F1 49 8B D9 8D 4A 50 E8 ? ? ? ? "
           "48 8B F8 48 8D 05 ? ? ? ? 48 8D 4F 50",
           Pick::Unique, Start::AtHit}},
         {}},
        // Two identical copies of the submit function exist; either works.
        {"JobHeaderCPU::SubmitJob", &LooksLikeSubmitJob, nullptr,
         {{"40 57 41 57 48 83 EC 28 48 8B FA 4C 8B F9 0F B6 52 3A", Pick::First, Start::AtHit}},
         {{"48 8B FA 4C 8B F9 0F B6 52 3A", Pick::First, Start::WalkBack}}},
        // Several call sites load the main job queue; they must all agree.
        {"MainJobQueue", &AnyShape, nullptr,
         {{"48 8D 0D ? ? ? ? C6 40 3B 02 48 8B 13 E8 ? ? ? ? 49 FF C6", Pick::AllSameRipTarget, Start::RipTarget}},
         {{"48 8D 0D ? ? ? ? C6 40 3B 02", Pick::AllSameRipTarget, Start::RipTarget}}},
        // Entity::Kill(entity, instigator, damageInfo): the game's own death.
        // SetHealth(0) stops at 1 HP, so starvation needs this to kill.
        {"Entity::Kill", &LooksLikeKill, nullptr,
         {{"48 85 C9 0F 84 ? ? ? ? 55 53 57 41 54 41 57 48 8D AC 24 70 FF FF FF 48 81 EC 90 01 00 00 48 8B 41 78",
           Pick::Unique, Start::AtHit}},
         {{"48 85 C9 0F 84 ? ? ? ? 55 53 57 41 54 41 57 48 8D AC 24 ? ? ? ? 48 81 EC ? ? ? ? 48 8B 41 78",
           Pick::Unique, Start::AtHit}}},
        {"Entity_ExportedIsDead", &LooksLikeIsDead, "Entity_ExportedIsDead",
         {{"48 85 C9 74 0C 8B 81 ? ? ? ? C1 E8 08 24 01 C3 B0 01 C3", Pick::Unique, Start::AtHit}},
         {}},
        // Crafting stance (verified on 1.5.80.0). SetStance(humanoid, EStance) posts the
        // stance change to the entity; IsCrouching(entity) also gives the component lookup.
        {"HumanoidComponent_sExportedSetStance", &AnyShape, nullptr,
         {{"48 85 C9 0F 84 ? ? ? ? 53 48 83 EC 40 48 8B D9 C6 44 24 28 00 48 8B 49 70 48 8D 05 ? ? ? ? "
           "48 89 44 24 20 89 54 24 30 C6 44 24 34 00",
           Pick::Unique, Start::AtHit}},
         {}},
        {"HumanoidComponent_sExportedIsCrouching", &AnyShape, nullptr,
         {{"48 83 EC 28 48 85 C9 74 ? 48 81 C1 A0 00 00 00 48 8D 15 ? ? ? ? E8 ? ? ? ? 48 85 C0 74 ? "
           "48 8B 88 A8 01 00 00 48 85 C9 74 ? 48 8B 01 FF 90 C8 01 00 00",
           Pick::Unique, Start::AtHit}},
         {}},
        // Contextual speech (verified on 1.5.80.0): SayContextualSpeech(entity, line, 0, 0).
        {"ContextualReactionComponent_sExportedSayContextualSpeech", &AnyShape, nullptr,
         {{"48 85 C9 0F 84 ? ? ? ? 48 8B C4 55 57 41 56 48 8D 68 D8 48 81 EC 10 01 00 00 "
           "49 8B F9 4C 8B F1 48 85 D2",
           Pick::Unique, Start::AtHit}},
         {}},
        // TriggerFullHitReactionSeries body (verified on 1.5.80.0).
        {"HitReactionComponent_sExportedTriggerFullHitReactionSeries", &AnyShape, nullptr,
         {{"48 85 C9 0F 84 ? ? ? ? 48 8B C4 48 89 58 10 48 89 68 18 48 89 78 20 41 56 48 81 EC 20 01 00 00 "
           "4D 8B F1 49 8B E8 48 8B FA 48 8B D9 48 85 D2",
           Pick::Unique, Start::AtHit}},
         {}},
        // GetMaxBulletTimeDuration(entity) (verified on 1.5.80.0): FindComponent(entity+0A0h,
        // BulletTimeComponent RTTI) at +19h/+20h. Gives the Concentration component.
        {"GetMaxBulletTimeDuration", &AnyShape, nullptr,
         {{"48 83 EC 28 48 85 C9 75 09 C5 F8 57 C0 48 83 C4 28 C3 48 81 C1 A0 00 00 00 48 8D 15 ? ? ? ? E8",
           Pick::Unique, Start::AtHit}},
         {}},
        // The global holding the GameModule: the game's own pause check (verified on 1.5.80.0)
        // mov rax,[rip+GM]; add rcx,-20h; cmp dword [rax+20h],0; jle.
        {"GameModule", &AnyShape, nullptr,
         {{"48 8B 05 ? ? ? ? 48 83 C1 E0 83 78 20 00 7E", Pick::Unique, Start::RipTarget}},
         {}},
        // Pain flinch (verified on 1.5.80.0): Flinch(entity, float), posted like SetStance.
        {"HitReactionComponent_sExportedFlinch", &AnyShape, nullptr,
         {{"48 85 C9 0F 84 ? ? ? ? 53 48 83 EC 60 C5 F8 29 74 24 50 48 8D 15 ? ? ? ? 48 8B D9 "
           "48 89 BC 24 80 00 00 00 48 81 C1 A0 00 00 00 C5 F8 28",
           Pick::Unique, Start::AtHit}},
         {}},
    };
    return targets;
}
enum TargetIndex {
    kGetLocalPlayer, kGetHealth, kGetMaxHealth, kSetHealth, kRemoveItem, kCreateJob, kSubmitJob, kJobQueue, kKill, kIsDead,
    kSetStance, kIsCrouching, kSay, kHitSeries, kBulletTime, kGameModule, kFlinch
};

struct Image {
    const uint8_t* base = nullptr;
    const uint8_t* code = nullptr;
    size_t codeSize = 0;
    struct Data { const uint8_t* begin; size_t size; };
    std::vector<Data> data;  // initialised non-code sections (strings live here)
    bool InCode(const uint8_t* p) const { return p >= code && p + 64 <= code + codeSize; }  // room for shape checks
};

bool MapImage(const uint8_t* base, Image* img) {
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64) return false;
    img->base = base;
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
        size_t size = sec->Misc.VirtualSize ? sec->Misc.VirtualSize : sec->SizeOfRawData;
        if (std::memcmp(sec->Name, ".text", 5) == 0) {
            img->code = base + sec->VirtualAddress;
            img->codeSize = size;
        } else if ((sec->Characteristics & IMAGE_SCN_CNT_INITIALIZED_DATA) && sec->SizeOfRawData) {
            img->data.push_back({base + sec->VirtualAddress, std::min<size_t>(size, sec->SizeOfRawData)});
        }
    }
    return img->code != nullptr;
}

// Function entry containing `p`: MSVC pads functions with int3 to 16 bytes.
const uint8_t* FunctionStart(const Image& img, const uint8_t* p) {
    for (const uint8_t* q = p; q > img.code && p - q <= 0x80; --q)
        if (((q - img.base) & 15) == 0 && q[-1] == 0xCC) return q;
    return nullptr;
}

std::wstring Widen(const char* s) {
    std::wstring w;
    while (*s) w += (wchar_t)*s++;
    return w;
}

// Candidates from one pattern, after shape checks. `why` explains a failure.
std::vector<const uint8_t*> FromPattern(const Image& img, const TargetDef& t, const PatternDef& def, std::wstring* why) {
    std::vector<int> pat;
    ParsePattern(def.pattern, &pat);
    std::vector<size_t> hits = FindPattern(img.code, img.codeSize, pat, 32);
    std::vector<const uint8_t*> out;
    for (size_t h : hits) {
        const uint8_t* p = img.code + h;
        if (def.start == Start::WalkBack) p = FunctionStart(img, p);
        else if (def.start == Start::RipTarget) p = RipTarget(p, 3, 7);
        if (!p || (def.start != Start::RipTarget && (!img.InCode(p) || !t.shape(p)))) continue;
        if (std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    }
    if (out.empty()) { *why = L"not found"; return {}; }
    if (def.pick == Pick::First) return {out[0]};
    if (out.size() != 1) {
        *why = def.pick == Pick::AllSameRipTarget ? L"matches disagree" : L"ambiguous (" + std::to_wstring(out.size()) + L" matches)";
        return {};
    }
    return out;
}

// The game registers script functions with their name; the registration code
// loads the function's address a few instructions away from the name. Names
// survive recompiles that change the function's bytes.
const uint8_t* FromExportName(const Image& img, const TargetDef& t, std::wstring* why) {
    const size_t n = std::strlen(t.exportName) + 1;  // with the terminating NUL
    std::vector<const uint8_t*> names;
    for (const Image::Data& d : img.data)
        for (size_t i = 0; i + n <= d.size; ++i)
            if (d.begin[i] == (uint8_t)t.exportName[0] && std::memcmp(d.begin + i, t.exportName, n) == 0)
                names.push_back(d.begin + i);
    if (names.empty()) { *why = L"name not in this build"; return nullptr; }
    std::vector<const uint8_t*> found;
    // lea r64,[rip+disp32]: REX.W(+R) 8D modrm(mod=00, rm=101)
    for (size_t i = 0; i + 7 <= img.codeSize; ++i) {
        const uint8_t* c = img.code + i;
        if ((c[0] != 0x48 && c[0] != 0x4C) || c[1] != 0x8D || (c[2] & 0xC7) != 0x05) continue;
        const uint8_t* target = RipTarget(c, 3, 7);
        if (std::find(names.begin(), names.end(), target) == names.end()) continue;
        for (const uint8_t* w = std::max(img.code, c - 0x40); w + 7 <= std::min(img.code + img.codeSize, c + 0x48); ++w) {
            if ((w[0] != 0x48 && w[0] != 0x4C) || w[1] != 0x8D || (w[2] & 0xC7) != 0x05 || w == c) continue;
            const uint8_t* fn = RipTarget(w, 3, 7);
            if (img.InCode(fn) && t.shape(fn) && std::find(found.begin(), found.end(), fn) == found.end())
                found.push_back(fn);
        }
    }
    if (found.size() == 1) return found[0];
    *why = found.empty() ? L"no function next to the name" : L"ambiguous (" + std::to_wstring(found.size()) + L" functions)";
    return nullptr;
}

}  // namespace

bool ResolveNativeFns(const uint8_t* imageBase, NativeFns* out, std::vector<std::wstring>* log,
                      const ResolveOptions& options) {
    auto note = [&](const std::wstring& line) {
        if (log) log->push_back(line);
    };
    Image img;
    if (!imageBase || !MapImage(imageBase, &img)) {
        note(L"native: not a 64-bit PE image with a .text section");
        return false;
    }
    const auto& targets = Targets();
    std::vector<const uint8_t*> found(targets.size(), nullptr);
    for (size_t i = 0; i < targets.size(); ++i) {
        const TargetDef& t = targets[i];
        std::wstring how, why, tried;
        auto attempt = [&](const wchar_t* label, const std::vector<PatternDef>& defs) {
            for (const PatternDef& def : defs) {
                if (found[i]) return;
                std::vector<const uint8_t*> c = FromPattern(img, t, def, &why);
                if (!c.empty()) { found[i] = c[0]; how = label; }
                else tried += std::wstring(tried.empty() ? L"" : L", ") + label + L": " + why;
            }
        };
        if (options.exact) attempt(L"pattern", t.exact);
        if (!found[i] && options.byName && t.exportName) {
            found[i] = FromExportName(img, t, &why);
            if (found[i]) how = L"export name";
            else tried += std::wstring(tried.empty() ? L"" : L", ") + L"export name: " + why;
        }
        if (options.relaxed) attempt(L"short pattern", t.relaxed);
        wchar_t buf[400];
        if (found[i])
            swprintf_s(buf, L"native: %s at +0x%llX (%s)", Widen(t.name).c_str(),
                       (unsigned long long)(found[i] - imageBase), how.c_str());
        else
            swprintf_s(buf, L"native: %s NOT FOUND (%s)", Widen(t.name).c_str(), tried.empty() ? L"no method" : tried.c_str());
        note(buf);
    }
    NativeFns f;
    auto fn = [&](int i) { return const_cast<uint8_t*>(found[i]); };
    f.getLocalPlayer = reinterpret_cast<decltype(f.getLocalPlayer)>(fn(kGetLocalPlayer));
    f.getHealth = reinterpret_cast<decltype(f.getHealth)>(fn(kGetHealth));
    f.getMaxHealth = reinterpret_cast<decltype(f.getMaxHealth)>(fn(kGetMaxHealth));
    f.setHealth = reinterpret_cast<decltype(f.setHealth)>(fn(kSetHealth));
    f.removeItem = reinterpret_cast<decltype(f.removeItem)>(fn(kRemoveItem));
    f.kill = reinterpret_cast<decltype(f.kill)>(fn(kKill));
    f.isDead = reinterpret_cast<decltype(f.isDead)>(fn(kIsDead));
    f.flinch = reinterpret_cast<decltype(f.flinch)>(fn(kFlinch));
    f.sayContextualSpeech = reinterpret_cast<decltype(f.sayContextualSpeech)>(fn(kSay));
    f.gameModuleSlot = fn(kGameModule);
    f.triggerHitSeries = reinterpret_cast<decltype(f.triggerHitSeries)>(fn(kHitSeries));
    if (const uint8_t* bt = found[kBulletTime]) {
        const uint8_t* find = RipTarget(bt + 0x20, 1, 5);
        if (img.InCode(find)) {
            f.bulletTimeFind = reinterpret_cast<decltype(f.bulletTimeFind)>(const_cast<uint8_t*>(find));
            f.bulletTimeRtti = RipTarget(bt + 0x19, 3, 7);
        }
    }
    // IsCrouching: "add rcx,0A0h; lea rdx,[rip+HumanoidComponent RTTI]; call FindComponent" at +9.
    if (const uint8_t* ic = found[kIsCrouching]; ic && found[kSetStance] &&
        std::memcmp(ic + 0x10, "\x48\x8D\x15", 3) == 0 && ic[0x17] == 0xE8) {
        const uint8_t* rtti = RipTarget(ic + 0x10, 3, 7);
        const uint8_t* find = RipTarget(ic + 0x17, 1, 5);
        if (img.InCode(find)) {
            f.setStance = reinterpret_cast<decltype(f.setStance)>(fn(kSetStance));
            f.isCrouching = reinterpret_cast<decltype(f.isCrouching)>(fn(kIsCrouching));
            f.findComponent = reinterpret_cast<decltype(f.findComponent)>(const_cast<uint8_t*>(find));
            f.humanoidRtti = rtti;
        }
    }
    // The job system is used only as a whole.
    if (found[kCreateJob] && found[kSubmitJob] && found[kJobQueue]) {
        f.createJob = reinterpret_cast<decltype(f.createJob)>(fn(kCreateJob));
        f.submitJob = reinterpret_cast<decltype(f.submitJob)>(fn(kSubmitJob));
        f.jobQueue = fn(kJobQueue);
    }
    *out = f;  // what was found, even when incomplete
    bool core = f.getLocalPlayer && f.getHealth && f.getMaxHealth && f.setHealth;
    if (!core) {
        note(L"native: player or health functions missing: native access unavailable");
        return false;
    }
    if (!f.createJob) note(L"native: game job system not found: running on the mod thread under the entity lock");
    if (!f.removeItem) note(L"native: RemoveItem not found: crafting lowers the item amount directly");
    if (!f.kill) note(L"native: Entity::Kill not found: starvation can only lower health (the game may keep 1 HP)");
    if (!f.setStance) note(L"native: stance functions not found: Aloy does not crouch while crafting");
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
    bool dead = fns.isDead ? fns.isDead(entity) : hp <= 0.0f;
    if (req.kill && fns.kill && !dead) {
        fns.kill(entity, nullptr, nullptr);
        res->killed = true;
        hp = fns.getHealth(entity);
        dead = fns.isDead ? fns.isDead(entity) : hp <= 0.0f;
    }
    res->dead = dead;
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
        // The entry key, then the item's resource UUID: compared against every watched item.
        const uint8_t* resource = nullptr;
        if (void* proxy = At<void*>(item, hfw::kItemResource))
            if (void* locator = *static_cast<void**>(proxy)) resource = static_cast<uint8_t*>(locator) + hfw::kLocatorUuid;
        for (int m = 0; m < req.meatTypes; ++m) {
            if (std::memcmp(a, req.meatIds[m], 16) != 0 && !(resource && std::memcmp(resource, req.meatIds[m], 16) == 0))
                continue;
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
        if (!fns.removeItem) {  // RemoveItem not found in this build: lower the stack in place
            *reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(first[m]) + hfw::kItemAmount) = have - amount;
            res->removed[m] = amount;
            res->counts[m] -= (int)amount;
            continue;
        }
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

// Crafting stance. SetStance takes the player's Entity (it uses the entity lock at
// +0x298 and posts to the entity's message queue at +0x2C0) and takes that lock
// itself, so it runs after the locked read, not inside it.
void ApplyStance(const NativeFns& fns, void* entity, const JobRequest& req, JobResult* res) {
    if (!fns.isCrouching || !fns.setStance) return;
    if (req.stance >= 0) {
        fns.setStance(entity, req.stance);
        res->stanceSet = true;
    }
    res->crouching = fns.isCrouching(entity);
    res->stanceKnown = true;
}

// Pain flinch: same message path as SetStance, so also outside the entity lock.
void ApplyFlinch(const NativeFns& fns, void* entity, const JobRequest& req, JobResult* res) {
    if (!fns.flinch || req.flinch < 0.0f) return;
    fns.flinch(entity, req.flinch);
    res->flinched = true;
}

// Aloy's own line, through the same entity message path: outside the lock too.
void ApplySpeech(const NativeFns& fns, void* entity, const JobRequest& req, JobResult* res) {
    if (!fns.sayContextualSpeech || !req.speech) return;
    fns.sayContextualSpeech(entity, req.speech, nullptr, nullptr);
    res->spoke = true;
}

// A hit reaction series on Aloy: the game looks the series up by the GGUUID at +8 in
// her HitReactionComponent; she is her own source. Message path: outside the lock.
void ApplyReaction(const NativeFns& fns, void* entity, const JobRequest& req, JobResult* res) {
    if (!fns.triggerHitSeries || !req.reactionSeries) return;
    uint8_t series[24] = {};
    std::memcpy(series + 8, req.reactionSeries, 16);
    double pos[3] = {0.0, 0.0, 0.0};
    float dir[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    fns.triggerHitSeries(entity, series, entity, pos, dir, -1, req.reactionDamageType);
    res->reacted = true;
}

// Concentration cap: plain field writes on the component (max +0x58, current +0x5C).
void ApplyConcentrationCap(const NativeFns& fns, void* entity, const JobRequest& req, JobResult* res) {
    if (!fns.bulletTimeFind || !fns.bulletTimeRtti || req.concentrationCap < 0.0f) return;
    auto* comp = static_cast<uint8_t*>(
        fns.bulletTimeFind(static_cast<uint8_t*>(entity) + hfw::kEntityComponentCount, fns.bulletTimeRtti));
    if (!comp) return;
    float max = *reinterpret_cast<float*>(comp + 0x58);
    float* cur = reinterpret_cast<float*>(comp + 0x5C);
    float cap = max * req.concentrationCap;
    if (max > 0.0f && *cur > cap) {
        *cur = cap;
        res->concentrationCapped = true;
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
        ApplyStance(fns, entity, req, res);
        ApplyFlinch(fns, entity, req, res);
        ApplySpeech(fns, entity, req, res);
        ApplyConcentrationCap(fns, entity, req, res);
        ApplyReaction(fns, entity, req, res);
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
    killCooldown_ = std::max(0.0, killCooldown_ - dt);
    if (!channel_->fns.createJob && sinceSubmit_ >= 0.05) Submit();  // no job system: run now, read below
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
            if (r.flinched) Log(L"Native: pain flinch played");
            if (r.stanceSet && !loggedStance_) {
                Log(L"Native: crafting stance applied (Aloy is %s)", r.crouching ? L"crouching" : L"standing");
                loggedStance_ = true;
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
    req.stance = queuedStance_;
    req.flinch = queuedFlinch_;
    req.speech = queuedSpeech_;
    req.concentrationCap = concentrationCap_;
    req.reactionSeries = queuedSeries_;
    req.reactionDamageType = queuedDamageType_;
    // Death by starvation: the game's Kill, at most once per 10 s (the mod keeps asking during the hold).
    if (queuedLowerHealth_ == 0.0f && killCooldown_ <= 0) {
        req.kill = true;
        killCooldown_ = 10.0;
    }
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
    if (!channel_->fns.createJob) {
        // No job system in this build: run now on this thread. RunGameJob holds
        // the entity lock, which the game also takes to change the entity.
        JobEntry(ticket);  // frees the ticket
        nextBackoff_ = 1.0;
        std::copy(std::begin(sent), std::end(sent), inFlightRemove_);
        std::fill(std::begin(queuedRemove_), std::end(queuedRemove_), 0u);
        inFlightSeq_ = seq;
        queuedLowerHealth_ = -1.0f;
        queuedStance_ = -1;
        queuedFlinch_ = -1.0f;
        queuedSpeech_ = nullptr;
        queuedSeries_ = nullptr;
        queuedDamageType_ = nullptr;
        sinceSubmit_ = 0;
        inFlightFor_ = 0;
        return;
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
            queuedStance_ = -1;
        queuedFlinch_ = -1.0f;
        queuedSpeech_ = nullptr;
        queuedSeries_ = nullptr;
        queuedDamageType_ = nullptr;
        }
        return;
    }
    nextBackoff_ = 1.0;
    std::copy(std::begin(sent), std::end(sent), inFlightRemove_);
    std::fill(std::begin(queuedRemove_), std::end(queuedRemove_), 0u);
    inFlightSeq_ = seq;
    queuedLowerHealth_ = -1.0f;
    queuedStance_ = -1;
        queuedFlinch_ = -1.0f;
        queuedSpeech_ = nullptr;
        queuedSeries_ = nullptr;
        queuedDamageType_ = nullptr;
    sinceSubmit_ = 0;
    inFlightFor_ = 0;
}

bool NativeGame::FlinchSupported() const { return channel_->fns.flinch != nullptr; }
bool NativeGame::ReactionSupported() const { return channel_->fns.triggerHitSeries != nullptr; }
std::optional<bool> NativeGame::Paused() const { return GamePaused(channel_->fns.gameModuleSlot); }
bool NativeGame::SpeechSupported() const { return channel_->fns.sayContextualSpeech != nullptr; }

bool NativeGame::InGame() const { return Fresh() && snapshot_.playerPresent; }

std::optional<bool> NativeGame::Crouching() {
    if (!InGame() || !snapshot_.stanceKnown) return std::nullopt;
    return snapshot_.crouching;
}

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
    std::wstring name = L"Backend: native";
    if (!channel_->fns.createJob) name += L" [mod thread]";
    if (!channel_->fns.removeItem) name += L" [direct meat]";
    if (!haveSnapshot_) return name + L" (waiting for the game)";
    if (!snapshot_.playerPresent) return name + L" (no player loaded)";
    return name + (snapshot_.inventoryFound ? L"" : L" (inventory not found)");
}

namespace {
// Plain C (SEH): look for the resource in one readable region.
const void* ScanRegion(const uint8_t* p, size_t size, const uint8_t id[16], const uint8_t* image, size_t imageSize) {
    uint64_t head;
    std::memcpy(&head, id, 8);
    __try {
        for (size_t off = 8; off + 16 <= size; off += 8) {
            if (*reinterpret_cast<const uint64_t*>(p + off) != head) continue;
            if (std::memcmp(p + off, id, 16) != 0) continue;
            uintptr_t vt = *reinterpret_cast<const uintptr_t*>(p + off - 8);
            if (vt >= (uintptr_t)image && vt < (uintptr_t)image + imageSize) return p + off - 8;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return nullptr;
}
}  // namespace

std::optional<bool> GamePaused(const void* slot) {
    if (!slot) return std::nullopt;
    __try {
        auto* gm = *static_cast<const uint8_t* const*>(slot);
        if (reinterpret_cast<uintptr_t>(gm) < 0x10000) return std::nullopt;
        int count = *reinterpret_cast<const int*>(gm + 0x20);
        float scale = *reinterpret_cast<const float*>(gm + 0x80);
        return count > 0 && scale == 0.0f;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return std::nullopt;
    }
}
const void* FindGameResource(const uint8_t id[16], const uint8_t* image, size_t imageSize) {
    MEMORY_BASIC_INFORMATION mbi;
    for (const uint8_t* a = nullptr; VirtualQuery(a, &mbi, sizeof mbi) == sizeof mbi;
         a = static_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize) {
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && mbi.Protect == PAGE_READWRITE)
            if (const void* hit = ScanRegion(static_cast<const uint8_t*>(mbi.BaseAddress), mbi.RegionSize, id, image,
                                             imageSize))
                return hit;
        if ((uintptr_t)a > (uintptr_t)mbi.BaseAddress + mbi.RegionSize) break;  // wrapped
    }
    return nullptr;
}

bool IsGameResource(const void* p, const uint8_t id[16], const uint8_t* image, size_t imageSize) {
    if (!p) return false;
    __try {
        auto* b = static_cast<const uint8_t*>(p);
        uintptr_t vt = *reinterpret_cast<const uintptr_t*>(b);
        return vt >= (uintptr_t)image && vt < (uintptr_t)image + imageSize && std::memcmp(b + 8, id, 16) == 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}  // namespace hunger
