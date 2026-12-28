#include "core/config.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <map>
#include <sstream>

namespace hunger {
namespace {

std::wstring Trim(const std::wstring& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::iswspace(s[b])) ++b;
    while (e > b && std::iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
    return s;
}

bool ParseHexNumber(std::wstring s, int64_t* out) {
    s = Trim(s);
    bool neg = false;
    if (!s.empty() && (s[0] == L'-' || s[0] == L'+')) {
        neg = s[0] == L'-';
        s = Trim(s.substr(1));
    }
    if (s.size() > 2 && s[0] == L'0' && (s[1] == L'x' || s[1] == L'X')) s = s.substr(2);
    if (s.empty() || s.size() > 16) return false;
    uint64_t v = 0;
    for (wchar_t c : s) {
        int d;
        if (c >= L'0' && c <= L'9') d = c - L'0';
        else if (c >= L'a' && c <= L'f') d = c - L'a' + 10;
        else if (c >= L'A' && c <= L'F') d = c - L'A' + 10;
        else return false;
        v = (v << 4) | (uint64_t)d;
    }
    *out = neg ? -(int64_t)v : (int64_t)v;
    return true;
}

bool ParseDouble(const std::wstring& s, double* out) {
    std::wstring t = Trim(s);
    if (t.empty()) return false;
    wchar_t* end = nullptr;
    double v = wcstod(t.c_str(), &end);
    if (end == t.c_str() || *end != 0) return false;
    *out = v;
    return true;
}

bool ParseInt(const std::wstring& s, int* out) {
    double d;
    if (!ParseDouble(s, &d) || d != (double)(int)d) return false;
    *out = (int)d;
    return true;
}

bool ParseBool(const std::wstring& s, bool* out) {
    std::wstring t = Lower(Trim(s));
    if (t == L"1" || t == L"true" || t == L"yes" || t == L"on") { *out = true; return true; }
    if (t == L"0" || t == L"false" || t == L"no" || t == L"off") { *out = false; return true; }
    return false;
}

using Section = std::map<std::wstring, std::wstring>;  // lower-case key -> raw value

std::map<std::wstring, Section> ParseIni(const std::wstring& text) {
    std::map<std::wstring, Section> sections;
    std::wstring current;
    std::wistringstream in(text);
    std::wstring line;
    while (std::getline(in, line)) {
        std::wstring t = Trim(line);
        if (t.empty() || t[0] == L';' || t[0] == L'#') continue;
        if (t.front() == L'[' && t.back() == L']') {
            current = Lower(Trim(t.substr(1, t.size() - 2)));
            sections[current];
            continue;
        }
        size_t eq = t.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = Lower(Trim(t.substr(0, eq)));
        std::wstring value = Trim(t.substr(eq + 1));
        // Inline comments: " ; comment" (a ';' preceded by whitespace).
        for (size_t i = 1; i < value.size(); ++i) {
            if ((value[i] == L';' || value[i] == L'#') && std::iswspace(value[i - 1])) {
                value = Trim(value.substr(0, i));
                break;
            }
        }
        sections[current][key] = value;
    }
    return sections;
}

class Reader {
public:
    Reader(const std::map<std::wstring, Section>& ini, std::vector<std::wstring>* warnings)
        : ini_(ini), warnings_(warnings) {}

    const std::wstring* Raw(const wchar_t* section, const wchar_t* key) {
        auto s = ini_.find(section);
        if (s == ini_.end()) return nullptr;
        auto k = s->second.find(key);
        if (k == s->second.end()) return nullptr;
        return &k->second;
    }

    template <typename T, typename F>
    void Get(const wchar_t* section, const wchar_t* key, T* target, F parse) {
        const std::wstring* raw = Raw(section, key);
        if (!raw) return;
        T value{};
        if (parse(*raw, &value)) *target = value;
        else Warn(std::wstring(L"[") + section + L"] " + key + L": invalid value '" + *raw + L"'");
    }

    void Number(const wchar_t* s, const wchar_t* k, double* t) { Get(s, k, t, ParseDouble); }
    void Integer(const wchar_t* s, const wchar_t* k, int* t) { Get(s, k, t, ParseInt); }
    void Boolean(const wchar_t* s, const wchar_t* k, bool* t) { Get(s, k, t, ParseBool); }
    void Key(const wchar_t* s, const wchar_t* k, int* t) { Get(s, k, t, ParseKey); }
    void Color(const wchar_t* s, const wchar_t* k, Rgba* t) { Get(s, k, t, ParseColor); }
    void Type(const wchar_t* s, const wchar_t* k, ValueType* t) { Get(s, k, t, ParseValueType); }
    void Text(const wchar_t* s, const wchar_t* k, std::wstring* t) {
        if (const std::wstring* raw = Raw(s, k)) *t = Unquote(*raw);
    }
    void Pointer(const wchar_t* s, const wchar_t* k, PointerChain* t) {
        const std::wstring* raw = Raw(s, k);
        if (!raw || raw->empty()) return;
        PointerChain chain;
        if (ParsePointerChain(*raw, &chain)) *t = chain;
        else Warn(std::wstring(L"[") + s + L"] " + k + L": invalid pointer '" + *raw + L"'");
    }

    void Warn(const std::wstring& w) {
        if (warnings_) warnings_->push_back(w);
    }

private:
    static std::wstring Unquote(const std::wstring& v) {
        if (v.size() >= 2 && v.front() == L'"' && v.back() == L'"') return v.substr(1, v.size() - 2);
        return v;
    }

    const std::map<std::wstring, Section>& ini_;
    std::vector<std::wstring>* warnings_;
};

void ReadTier(Reader& r, const wchar_t* prefix, TierConfig* tier) {
    std::wstring p(prefix);
    r.Number(L"debuffs", (p + L"threshold").c_str(), &tier->threshold);
    r.Number(L"debuffs", (p + L"maxhealth").c_str(), &tier->maxHealthFraction);
    r.Number(L"debuffs", (p + L"healthdrainperminute").c_str(), &tier->drainPerMinute);
    r.Boolean(L"debuffs", (p + L"vignette").c_str(), &tier->vignette);
    r.Number(L"debuffs", (p + L"damagetaken").c_str(), &tier->damageTaken);
    r.Number(L"debuffs", (p + L"concentration").c_str(), &tier->concentration);
    tier->damageTaken = std::clamp(tier->damageTaken, 1.0, 10.0);
    tier->concentration = std::clamp(tier->concentration, 0.0, 1.0);
    tier->maxHealthFraction = std::clamp(tier->maxHealthFraction, 0.05, 1.0);
    tier->drainPerMinute = std::max(0.0, tier->drainPerMinute);
}

}  // namespace

bool ParsePointerChain(const std::wstring& text, PointerChain* out) {
    // Accepted: "Game.exe+812ABC0 -> 10 -> 88", "Game.exe+0x812ABC0, 0x10, 0x88",
    // or an absolute address "7FF61234ABCD". All numbers are hexadecimal.
    std::wstring t = Trim(text);
    if (t.empty()) return false;
    std::vector<std::wstring> parts;
    std::wstring cur;
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == L',' ) { parts.push_back(Trim(cur)); cur.clear(); continue; }
        if (t[i] == L'-' && i + 1 < t.size() && t[i + 1] == L'>') { parts.push_back(Trim(cur)); cur.clear(); ++i; continue; }
        cur += t[i];
    }
    parts.push_back(Trim(cur));

    PointerChain chain;
    const std::wstring& head = parts[0];
    if (head.empty()) return false;
    size_t plus = head.rfind(L'+');
    if (plus != std::wstring::npos) {
        chain.module = Trim(head.substr(0, plus));
        int64_t base;
        if (chain.module.empty() || !ParseHexNumber(head.substr(plus + 1), &base) || base < 0) return false;
        chain.base = (uint64_t)base;
    } else {
        int64_t base;
        if (!ParseHexNumber(head, &base) || base <= 0) return false;
        chain.base = (uint64_t)base;
    }
    for (size_t i = 1; i < parts.size(); ++i) {
        int64_t off;
        if (!ParseHexNumber(parts[i], &off)) return false;
        chain.offsets.push_back(off);
    }
    chain.configured = true;
    *out = chain;
    return true;
}

bool ParseKey(const std::wstring& text, int* vk) {
    std::wstring t = Lower(Trim(text));
    if (t.empty() || t == L"none" || t == L"0") { *vk = 0; return true; }
    if (t.size() > 2 && t[0] == L'0' && t[1] == L'x') {
        int64_t v;
        if (!ParseHexNumber(t, &v) || v <= 0 || v > 0xFE) return false;
        *vk = (int)v;
        return true;
    }
    if (t.size() == 1) {
        wchar_t c = t[0];
        if (c >= L'a' && c <= L'z') { *vk = 'A' + (c - L'a'); return true; }
        if (c >= L'0' && c <= L'9') { *vk = '0' + (c - L'0'); return true; }
        return false;
    }
    if (t[0] == L'f' && t.size() <= 3) {
        int n;
        if (ParseInt(t.substr(1), &n) && n >= 1 && n <= 24) { *vk = VK_F1 + n - 1; return true; }
    }
    if (t.rfind(L"numpad", 0) == 0 && t.size() == 7 && t[6] >= L'0' && t[6] <= L'9') {
        *vk = VK_NUMPAD0 + (t[6] - L'0');
        return true;
    }
    static const std::map<std::wstring, int> named = {
        {L"insert", VK_INSERT}, {L"delete", VK_DELETE}, {L"home", VK_HOME}, {L"end", VK_END},
        {L"pageup", VK_PRIOR}, {L"pagedown", VK_NEXT}, {L"tab", VK_TAB}, {L"space", VK_SPACE},
        {L"capslock", VK_CAPITAL}, {L"lalt", VK_LMENU}, {L"ralt", VK_RMENU}, {L"lctrl", VK_LCONTROL},
        {L"rctrl", VK_RCONTROL}, {L"lshift", VK_LSHIFT}, {L"rshift", VK_RSHIFT},
        {L"mouse4", VK_XBUTTON1}, {L"mouse5", VK_XBUTTON2}, {L"mousemiddle", VK_MBUTTON},
    };
    auto it = named.find(t);
    if (it == named.end()) return false;
    *vk = it->second;
    return true;
}

std::wstring KeyName(int vk) {
    if (vk <= 0) return L"";
    if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::wstring(1, (wchar_t)vk);
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return L"NUM" + std::to_wstring(vk - VK_NUMPAD0);
    static const std::map<int, std::wstring> named = {
        {VK_INSERT, L"INS"}, {VK_DELETE, L"DEL"}, {VK_HOME, L"HOME"}, {VK_END, L"END"},
        {VK_PRIOR, L"PGUP"}, {VK_NEXT, L"PGDN"}, {VK_TAB, L"TAB"}, {VK_SPACE, L"SPACE"},
        {VK_CAPITAL, L"CAPS"}, {VK_LMENU, L"LALT"}, {VK_RMENU, L"RALT"}, {VK_LCONTROL, L"LCTRL"},
        {VK_RCONTROL, L"RCTRL"}, {VK_LSHIFT, L"LSHIFT"}, {VK_RSHIFT, L"RSHIFT"},
        {VK_XBUTTON1, L"MOUSE4"}, {VK_XBUTTON2, L"MOUSE5"}, {VK_MBUTTON, L"MMB"},
    };
    auto it = named.find(vk);
    if (it != named.end()) return it->second;
    wchar_t buf[8];
    swprintf_s(buf, L"0x%02X", vk);
    return buf;
}

namespace {
struct PadButton {
    int bit;
    const wchar_t* display;
    std::vector<const wchar_t*> names;  // accepted ini names, lower case
};
const std::vector<PadButton>& PadButtons() {
    static const std::vector<PadButton> buttons = {
        {0x0100, L"LB", {L"lb", L"l1"}},
        {0x0200, L"RB", {L"rb", L"r1"}},
        {kPadLeftTrigger, L"LT", {L"lt", L"l2"}},
        {kPadRightTrigger, L"RT", {L"rt", L"r2"}},
        {0x0040, L"LS", {L"ls", L"l3", L"leftstick"}},
        {0x0080, L"RS", {L"rs", L"r3", L"rightstick"}},
        {0x0020, L"VIEW", {L"back", L"view", L"select", L"share", L"create"}},
        {0x0010, L"MENU", {L"start", L"menu", L"options"}},
        {0x1000, L"A", {L"a", L"cross"}},
        {0x2000, L"B", {L"b", L"circle"}},
        {0x4000, L"X", {L"x", L"square"}},
        {0x8000, L"Y", {L"y", L"triangle"}},
        {0x0001, L"UP", {L"dpadup", L"up"}},
        {0x0002, L"DOWN", {L"dpaddown", L"down"}},
        {0x0004, L"LEFT", {L"dpadleft", L"left"}},
        {0x0008, L"RIGHT", {L"dpadright", L"right"}},
    };
    return buttons;
}
}  // namespace

bool ParsePadButtons(const std::wstring& text, int* mask) {
    std::wstring t = Lower(Trim(text));
    if (t.empty() || t == L"none" || t == L"0") { *mask = 0; return true; }
    int m = 0;
    size_t start = 0;
    while (true) {
        size_t plus = t.find(L'+', start);
        std::wstring name = Trim(t.substr(start, plus == std::wstring::npos ? std::wstring::npos : plus - start));
        name.erase(std::remove(name.begin(), name.end(), L' '), name.end());
        bool found = false;
        for (const PadButton& b : PadButtons())
            for (const wchar_t* n : b.names)
                if (name == n) { m |= b.bit; found = true; }
        if (!found) return false;
        if (plus == std::wstring::npos) break;
        start = plus + 1;
    }
    *mask = m;
    return true;
}

std::wstring PadButtonsName(int mask) {
    std::wstring out;
    for (const PadButton& b : PadButtons())
        if (mask & b.bit) out += (out.empty() ? L"" : L"+") + std::wstring(b.display);
    return out;
}

std::wstring ControlsName(const Config& c) {
    std::wstring key = KeyName(c.craftKey);
    std::wstring pad = c.craftPadButtons ? PadButtonsName(c.craftPadButtons) : L"";
    if (!key.empty() && !pad.empty()) return key + L" / " + pad;
    return key.empty() ? pad : key;
}

bool ParseColor(const std::wstring& text, Rgba* out) {
    std::wstring t = Trim(text);
    if (!t.empty() && t[0] == L'#') t = t.substr(1);
    if (t.size() != 6 && t.size() != 8) return false;
    int64_t v;
    if (!ParseHexNumber(t, &v)) return false;
    uint32_t u = (uint32_t)v;
    if (t.size() == 6) u = (u << 8) | 0xFF;
    out->r = ((u >> 24) & 0xFF) / 255.0f;
    out->g = ((u >> 16) & 0xFF) / 255.0f;
    out->b = ((u >> 8) & 0xFF) / 255.0f;
    out->a = (u & 0xFF) / 255.0f;
    return true;
}

bool ParseValueType(const std::wstring& text, ValueType* out) {
    std::wstring t = Lower(Trim(text));
    if (t == L"float") { *out = ValueType::Float; return true; }
    if (t == L"double") { *out = ValueType::Double; return true; }
    if (t == L"int" || t == L"int32" || t == L"4 bytes") { *out = ValueType::Int32; return true; }
    if (t == L"int16" || t == L"short" || t == L"2 bytes") { *out = ValueType::Int16; return true; }
    return false;
}

bool ParseGameMode(const std::wstring& text, GameMode* out) {
    std::wstring t = Lower(Trim(text));
    if (t == L"auto" || t == L"native") { *out = GameMode::Auto; return true; }
    if (t == L"pointers" || t == L"pointer") { *out = GameMode::Pointers; return true; }
    return false;
}

bool ParseGuid(const std::wstring& text, uint8_t out[16]) {
    std::wstring t = Trim(text);
    if (t.size() == 38 && t.front() == L'{' && t.back() == L'}') t = t.substr(1, 36);
    if (t.size() != 36 || t[8] != L'-' || t[13] != L'-' || t[18] != L'-' || t[23] != L'-') return false;
    std::wstring hex;
    for (wchar_t c : t)
        if (c != L'-') hex += c;
    if (hex.size() != 32) return false;
    uint8_t text_order[16];
    for (int i = 0; i < 16; ++i) {
        unsigned v = 0;
        for (int k = 0; k < 2; ++k) {
            wchar_t c = hex[i * 2 + k];
            unsigned d;
            if (c >= L'0' && c <= L'9') d = c - L'0';
            else if (c >= L'a' && c <= L'f') d = c - L'a' + 10;
            else if (c >= L'A' && c <= L'F') d = c - L'A' + 10;
            else return false;
            v = v * 16 + d;
        }
        text_order[i] = (uint8_t)v;
    }
    // Windows GUID layout: the first three groups are little-endian.
    static const int order[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
    for (int i = 0; i < 16; ++i) out[i] = text_order[order[i]];
    return true;
}

bool ParseItemList(const std::wstring& text, std::vector<ItemId>* out) {
    std::vector<ItemId> items;
    std::wstring rest = text;
    while (true) {
        size_t comma = rest.find(L',');
        std::wstring entry = Trim(rest.substr(0, comma));
        if (!entry.empty()) {
            ItemId id;
            size_t colon = entry.find(L':');
            std::wstring guid = Trim(entry.substr(0, colon));
            id.name = colon == std::wstring::npos ? guid : Trim(entry.substr(colon + 1));
            if (!ParseGuid(guid, id.guid)) return false;
            items.push_back(id);
        }
        if (comma == std::wstring::npos) break;
        rest = rest.substr(comma + 1);
    }
    *out = std::move(items);
    return true;
}

std::vector<ItemId> DefaultMeatItems() {
    // Cheapest first: Rich Meat is spent last.
    std::vector<ItemId> items;
    ParseItemList(L"F570080D-4FAA-D04C-BCA9-97BD25D51B60:Wild Meat,"
                  L"5A4CFD6B-DA47-724E-B368-85013707837B:Bird Meat,"
                  L"252A48F6-5DE5-354D-8E72-58BF2A01DFB0:Desert Reptile Meat,"
                  L"A54BDFD1-0866-9A4B-AA08-0AF11E1A6C96:Rich Meat",
                  &items);
    return items;
}

std::vector<std::wstring> ValidateRecipes(const std::vector<RecipeConfig>& recipes) {
    std::vector<std::wstring> out;
    const RecipeConfig* prev = nullptr;
    for (const auto& rc : recipes) {
        if (!rc.enabled) continue;
        if (prev) {
            if (rc.meatCost <= prev->meatCost)
                out.push_back(L"Recipe '" + rc.name + L"' should cost more meat than '" + prev->name + L"'");
            if (rc.PerMeat() <= prev->PerMeat())
                out.push_back(L"Recipe '" + rc.name + L"' gives " + std::to_wstring(rc.PerMeat()) +
                              L" per meat, not better than '" + prev->name + L"' (" +
                              std::to_wstring(prev->PerMeat()) + L")");
        }
        prev = &rc;
    }
    return out;
}

Config ParseConfig(const std::wstring& text, std::vector<std::wstring>* warnings) {
    Config c;
    auto ini = ParseIni(text);
    Reader r(ini, warnings);

    if (r.Raw(L"hunger", L"secondstoempty")) {
        r.Number(L"hunger", L"secondstoempty", &c.secondsToEmpty);
    } else if (r.Raw(L"hunger", L"hourstoempty")) {  // ini files from 1.0/1.1
        double hours = c.secondsToEmpty / 3600.0;
        r.Number(L"hunger", L"hourstoempty", &hours);
        c.secondsToEmpty = hours * 3600.0;
    }
    r.Number(L"hunger", L"starthunger", &c.startHunger);
    r.Number(L"hunger", L"respawnhunger", &c.respawnHunger);
    r.Boolean(L"hunger", L"decayonlywhenfocused", &c.decayOnlyWhenFocused);
    r.Number(L"hunger", L"startdelayseconds", &c.startDelaySeconds);
    c.startDelaySeconds = std::clamp(c.startDelaySeconds, 0.0, 600.0);
    r.Boolean(L"hunger", L"killatzero", &c.killAtZero);
    r.Number(L"hunger", L"deathholdseconds", &c.deathHoldSeconds);
    if (c.secondsToEmpty < 1.0) { r.Warn(L"[Hunger] SecondsToEmpty too small, using 1"); c.secondsToEmpty = 1.0; }
    c.startHunger = std::clamp(c.startHunger, 0.0, 100.0);
    c.respawnHunger = std::clamp(c.respawnHunger, 1.0, 100.0);

    r.Boolean(L"crafting", L"enabled", &c.craftEnabled);
    r.Key(L"crafting", L"key", &c.craftKey);
    r.Get(L"crafting", L"gamepad", &c.craftPadButtons, ParsePadButtons);
    r.Number(L"crafting", L"tapmaxseconds", &c.tapMaxSeconds);
    r.Number(L"crafting", L"holdseconds", &c.craftHoldSeconds);
    r.Number(L"crafting", L"feedratepersecond", &c.feedRatePerSecond);
    r.Number(L"crafting", L"maxhungertocraft", &c.maxHungerToCraft);
    r.Boolean(L"crafting", L"feedongamemeatuse", &c.feedOnGameMeatUse);
    r.Number(L"crafting", L"gamemeatuserestorepermeat", &c.gameMeatUseRestorePerMeat);
    r.Number(L"crafting", L"gamemeatusefeedsbelow", &c.gameMeatUseFeedsBelow);
    c.gameMeatUseFeedsBelow = std::clamp(c.gameMeatUseFeedsBelow, 0.0, 100.0);
    r.Integer(L"crafting", L"maxdetectedmeatperevent", &c.maxDetectedMeatPerEvent);
    r.Number(L"crafting", L"costcoefficient", &c.costCoefficient);
    r.Boolean(L"crafting", L"crouchwhilecrafting", &c.crouchWhileCrafting);
    c.tapMaxSeconds = std::clamp(c.tapMaxSeconds, 0.05, 2.0);
    c.craftHoldSeconds = std::max(0.0, c.craftHoldSeconds);
    c.feedRatePerSecond = std::max(0.0, c.feedRatePerSecond);

    const wchar_t* recipeSections[3] = {L"recipelow", L"recipemid", L"recipehigh"};
    for (int i = 0; i < 3; ++i) {
        RecipeConfig& rc = c.recipes[i];
        r.Text(recipeSections[i], L"name", &rc.name);
        r.Boolean(recipeSections[i], L"enabled", &rc.enabled);
        r.Integer(recipeSections[i], L"meatcost", &rc.meatCost);
        r.Number(recipeSections[i], L"restore", &rc.restore);
        r.Get(recipeSections[i], L"alwaysask", &rc.alwaysAsk, [](const std::wstring& t, int* out) {
            const wchar_t* names[] = {L"none", L"green", L"blue", L"purple"};
            for (int k = 0; k < 4; ++k)
                if (_wcsicmp(Trim(t).c_str(), names[k]) == 0) { *out = k; return true; }
            return false;
        });
        r.Integer(recipeSections[i], L"alwaysaskcount", &rc.alwaysAskCount);
        rc.alwaysAskCount = std::clamp(rc.alwaysAskCount, 1, 99);
        rc.meatCost = std::clamp(rc.meatCost, 1, 99);
        rc.restore = std::clamp(rc.restore, 0.0, 100.0);
    }
    for (const auto& w : ValidateRecipes(c.recipes)) r.Warn(w);
    bool anyRecipe = std::any_of(c.recipes.begin(), c.recipes.end(), [](const RecipeConfig& x) { return x.enabled; });
    if (!anyRecipe) r.Warn(L"[Recipe*] all recipes are disabled: crafting is off");

    // [Food]: item lists and the hunger levels that pick the ingredients.
    auto readList = [&](const wchar_t* key, std::vector<ItemId>* list) {
        const std::wstring* raw = r.Raw(L"food", key);
        if (!raw || raw->empty()) return;
        std::vector<ItemId> items;
        if (!ParseItemList(*raw, &items) || items.empty()) r.Warn(std::wstring(L"[Food] ") + key + L": invalid list");
        else *list = items;
    };
    readList(L"white", &c.food.white);
    readList(L"green", &c.food.green);
    readList(L"blue", &c.food.blue);
    readList(L"purple", &c.food.purple);
    r.Number(L"food", L"whiteonlybelow", &c.food.whiteOnlyBelow);
    r.Number(L"food", L"greenbelow", &c.food.greenBelow);
    r.Number(L"food", L"bluebelow", &c.food.blueBelow);
    c.food.whiteOnlyBelow = std::clamp(c.food.whiteOnlyBelow, 0.0, 100.0);
    c.food.greenBelow = std::clamp(c.food.greenBelow, c.food.whiteOnlyBelow, 100.0);
    c.food.blueBelow = std::clamp(c.food.blueBelow, c.food.greenBelow, 100.0);

    // [Sickness]
    SicknessConfig& sk = c.sickness;
    r.Boolean(L"sickness", L"enabled", &sk.enabled);
    r.Number(L"sickness", L"rolleveryminutes", &sk.rollEveryMinutes);
    r.Number(L"sickness", L"hungercoefficient", &sk.hungerCoefficient);
    r.Number(L"sickness", L"startsickness", &sk.startSickness);
    r.Number(L"sickness", L"respawnsickness", &sk.respawnSickness);
    r.Boolean(L"sickness", L"killatfull", &sk.killAtFull);
    for (int t = 0; t < 4; ++t) {
        std::wstring n = std::to_wstring(t + 1);
        r.Number(L"sickness", (L"chancetier" + n).c_str(), &sk.chance[t]);
        r.Number(L"sickness", (L"secondstofulltier" + n).c_str(), &sk.secondsToFull[t]);
        sk.chance[t] = std::clamp(sk.chance[t], 0.0, 100.0);
        sk.secondsToFull[t] = std::max(1.0, sk.secondsToFull[t]);
        const wchar_t* doseKeys[3] = {L"low", L"mid", L"high"};
        for (int d = 0; d < 3; ++d) {
            std::wstring key = std::wstring(L"tier") + n + doseKeys[d];
            r.Integer(L"medicine", (key + L"count").c_str(), &sk.doses[t][d].count);
            r.Number(L"medicine", (key + L"cure").c_str(), &sk.doses[t][d].cure);
            sk.doses[t][d].count = std::clamp(sk.doses[t][d].count, 1, 9999);
            sk.doses[t][d].cure = std::clamp(sk.doses[t][d].cure, 0.0, 100.0);
        }
    }
    r.Text(L"medicine", L"lowname", &sk.doseNames[0]);
    r.Text(L"medicine", L"midname", &sk.doseNames[1]);
    r.Text(L"medicine", L"highname", &sk.doseNames[2]);
    r.Integer(L"medicine", L"midasksblue", &sk.extras.midBlue);
    r.Integer(L"medicine", L"highaskspurple", &sk.extras.highPurple);
    sk.extras.midBlue = std::clamp(sk.extras.midBlue, 0, 99);
    sk.extras.highPurple = std::clamp(sk.extras.highPurple, 0, 99);
    sk.rollEveryMinutes = std::clamp(sk.rollEveryMinutes, 0.1, 1440.0);
    sk.hungerCoefficient = std::clamp(sk.hungerCoefficient, 1.0, 10.0);
    sk.startSickness = std::clamp(sk.startSickness, 1.0, 99.0);
    sk.respawnSickness = std::clamp(sk.respawnSickness, 1.0, 99.0);
    auto readSickTier = [&](const wchar_t* prefix, TierConfig* t) {
        std::wstring p(prefix);
        r.Number(L"sickness", (p + L"threshold").c_str(), &t->threshold);
        r.Number(L"sickness", (p + L"maxhealth").c_str(), &t->maxHealthFraction);
        r.Number(L"sickness", (p + L"healthdrainperminute").c_str(), &t->drainPerMinute);
        r.Boolean(L"sickness", (p + L"vignette").c_str(), &t->vignette);
    r.Number(L"sickness", (p + L"damagetaken").c_str(), &t->damageTaken);
    r.Number(L"sickness", (p + L"concentration").c_str(), &t->concentration);
    t->damageTaken = std::clamp(t->damageTaken, 1.0, 10.0);
    t->concentration = std::clamp(t->concentration, 0.0, 1.0);
        t->maxHealthFraction = std::clamp(t->maxHealthFraction, 0.05, 1.0);
        t->drainPerMinute = std::max(0.0, t->drainPerMinute);
    };
    readSickTier(L"mild", &sk.mild);
    readSickTier(L"severe", &sk.severe);
    readSickTier(L"critical", &sk.critical);

    r.Get(L"game", L"mode", &c.gameMode, ParseGameMode);
    if (r.Raw(L"game", L"meatitems"))
        r.Warn(L"[Game] MeatItems is no longer used: food items are set in [Food] White/Green/Blue/Purple");
    c.meatItems = WatchedItems(c.food);
    r.Pointer(L"game", L"health", &c.health);
    r.Type(L"game", L"healthtype", &c.healthType);
    r.Pointer(L"game", L"maxhealth", &c.maxHealth);
    r.Type(L"game", L"maxhealthtype", &c.maxHealthType);
    r.Text(L"game", L"savedirectory", &c.saveDirectory);

    r.Boolean(L"debuffs", L"enabled", &c.debuffsEnabled);
    ReadTier(r, L"hungry", &c.hungry);
    ReadTier(r, L"veryhungry", &c.veryHungry);
    ReadTier(r, L"starving", &c.starving);
    r.Number(L"debuffs", L"drainfloor", &c.drainFloorFraction);
    c.drainFloorFraction = std::clamp(c.drainFloorFraction, 0.01, 1.0);
    r.Number(L"debuffs", L"lastblockseconds", &c.lastBlockSeconds);
    c.lastBlockSeconds = std::clamp(c.lastBlockSeconds, 0.0, 600.0);

    for (int i = 1; i <= 8; ++i) {
        std::wstring sec = L"meat" + std::to_wstring(i);
        if (!ini.count(sec)) continue;
        MeatConfig m;
        m.name = L"Meat " + std::to_wstring(i);
        r.Text(sec.c_str(), L"name", &m.name);
        r.Pointer(sec.c_str(), L"count", &m.count);
        r.Type(sec.c_str(), L"type", &m.type);
        if (m.count.configured) c.meats.push_back(m);
    }

    HudStyle& h = c.hud;
    r.Number(L"hud", L"positionx", &h.posX);
    r.Number(L"hud", L"positiony", &h.posY);
    r.Number(L"hud", L"scale", &h.scale);
    r.Integer(L"hud", L"blocks", &h.blocks);
    r.Boolean(L"hud", L"showlabel", &h.showLabel);
    r.Boolean(L"hud", L"showpercent", &h.showPercent);
    r.Boolean(L"hud", L"autohide", &h.autoHide);
    r.Number(L"hud", L"autohideabove", &h.autoHideAbove);
    r.Boolean(L"hud", L"showcontrols", &h.showControls);
    r.Text(L"hud", L"label", &h.label);
    r.Text(L"hud", L"font", &h.fontFamily);
    r.Color(L"hud", L"colorfull", &h.fill);
    r.Color(L"hud", L"colorhungry", &h.fillHungry);
    r.Color(L"hud", L"colorveryhungry", &h.fillVeryHungry);
    r.Color(L"hud", L"colorstarving", &h.fillStarving);
    r.Color(L"hud", L"colorempty", &h.empty);
    r.Color(L"hud", L"coloroutline", &h.outline);
    r.Color(L"hud", L"colorvignette", &h.vignette);
    r.Text(L"hud", L"sicknesslabel", &h.sicknessLabel);
    r.Color(L"hud", L"colorsicklow", &h.sickLow);
    r.Color(L"hud", L"colorsickmid", &h.sickMid);
    r.Color(L"hud", L"colorsickhigh", &h.sickHigh);
    r.Integer(L"hud", L"sicklowblocks", &h.sickLowBlocks);
    r.Integer(L"hud", L"sickmidblocks", &h.sickMidBlocks);
    h.sickLowBlocks = std::max(0, h.sickLowBlocks);
    h.sickMidBlocks = std::max(0, h.sickMidBlocks);
    h.blocks = std::clamp(h.blocks, 3, 30);
    h.scale = std::clamp(h.scale, 0.3, 4.0);

    CrampConfig& cr = c.cramps;
    r.Boolean(L"cramps", L"enabled", &cr.enabled);
    r.Number(L"cramps", L"strength", &cr.strength);
    r.Boolean(L"cramps", L"cancelcrouch", &cr.cancelCrouch);
    r.Boolean(L"cramps", L"voice", &cr.voice);
    r.Boolean(L"cramps", L"reaction", &cr.reaction);
    auto guid = [](const std::wstring& t, std::array<uint8_t, 16>* out) { return ParseGuid(t, out->data()); };
    r.Get(L"cramps", L"reactionseries", &cr.reactionSeries, guid);
    r.Get(L"cramps", L"reactiondamagetype", &cr.reactionDamageType, guid);
    r.Get(L"cramps", L"voiceline", &cr.voiceLine,
          [](const std::wstring& t, std::array<uint8_t, 16>* out) { return ParseGuid(t, out->data()); });
    r.Number(L"cramps", L"mingapseconds", &cr.minGapSeconds);
    r.Boolean(L"cramps", L"sickness", &cr.sickness);
    r.Boolean(L"cramps", L"sicknessoncolorchange", &cr.sicknessOnColorChange);
    r.Number(L"cramps", L"sicknesseveryminutesyellow", &cr.sickEveryMinutes[0]);
    r.Number(L"cramps", L"sicknesseveryminutespurple", &cr.sickEveryMinutes[1]);
    r.Number(L"cramps", L"sicknesseveryminutesred", &cr.sickEveryMinutes[2]);
    r.Boolean(L"cramps", L"hunger", &cr.hunger);
    r.Integer(L"cramps", L"hungerlastblocks", &cr.hungerLastBlocks);
    r.Number(L"cramps", L"hungereveryminutesfirst", &cr.hungerEveryMinutesFirst);
    r.Number(L"cramps", L"hungereveryminuteslast", &cr.hungerEveryMinutesLast);
    cr.strength = std::clamp(cr.strength, 0.0, 100.0);
    cr.minGapSeconds = std::max(0.0, cr.minGapSeconds);
    for (double& m : cr.sickEveryMinutes) m = std::max(0.1, m);
    cr.hungerLastBlocks = std::clamp(cr.hungerLastBlocks, 0, 30);
    cr.hungerEveryMinutesFirst = std::max(0.1, cr.hungerEveryMinutesFirst);
    cr.hungerEveryMinutesLast = std::max(0.1, cr.hungerEveryMinutesLast);

    r.Key(L"keys", L"reloadconfig", &c.reloadKey);
    r.Key(L"keys", L"debug", &c.debugKey);
    r.Key(L"keys", L"togglehud", &c.toggleHudKey);
    r.Key(L"keys", L"flinchtest", &c.flinchTestKey);
    r.Boolean(L"debug", L"spyreactions", &c.spyReactions);
    r.Key(L"debug", L"spymark", &c.spyMarkKey);
    r.Number(L"keys", L"flinchteststrength", &c.flinchTestStrength);
    return c;
}

std::wstring ReadTextFileUtf8(const std::wstring& path, bool* ok) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { if (ok) *ok = false; return {}; }
    std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB && (unsigned char)bytes[2] == 0xBF)
        bytes.erase(0, 3);
    std::wstring out;
    if (!bytes.empty()) {
        int n = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
        out.resize(n);
        MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), out.data(), n);
    }
    // Normalise CRLF so getline-based parsing works.
    out.erase(std::remove(out.begin(), out.end(), L'\r'), out.end());
    if (ok) *ok = true;
    return out;
}

Config LoadConfigFile(const std::wstring& path, std::vector<std::wstring>* warnings) {
    bool ok = false;
    std::wstring text = ReadTextFileUtf8(path, &ok);
    if (!ok) {
        if (warnings) warnings->push_back(L"Config file not found: " + path + L" (using defaults)");
        return Config{};
    }
    return ParseConfig(text, warnings);
}

}  // namespace hunger
