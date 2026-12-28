#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hunger {

enum class ValueType { Float, Double, Int32, Int16 };

// A Cheat Engine style pointer path: [[module+base]+off1]+off2 ...
// With no offsets the value lives directly at module+base.
struct PointerChain {
    std::wstring module;            // empty means `base` is an absolute address
    uint64_t base = 0;
    std::vector<int64_t> offsets;
    bool configured = false;        // false when the ini value was empty
};

// How the mod talks to the game.
//   Auto     = find the game's own functions by code signature (no Cheat Engine);
//              fall back to Pointers when this game version does not match.
//   Pointers = Cheat Engine pointer paths from the ini.
enum class GameMode { Auto, Pointers };

// An inventory item resource identified by its UUID (native mode).
struct ItemId {
    std::wstring name;
    uint8_t guid[16] = {};  // in-memory GUID byte order
};

std::vector<ItemId> DefaultMeatItems();

struct MeatConfig {
    std::wstring name;
    PointerChain count;
    ValueType type = ValueType::Int32;
};

// A ration recipe. Bigger recipes cost more meat but give more hunger per meat.
struct RecipeConfig {
    std::wstring name;
    bool enabled = true;
    int meatCost = 1;
    double restore = 15.0;
    double PerMeat() const { return meatCost > 0 ? restore / meatCost : 0.0; }
};

struct TierConfig {
    double threshold = 0.0;         // tier applies while hunger < threshold
    double maxHealthFraction = 1.0; // cap on current health (fraction of max)
    double drainPerMinute = 0.0;    // % of max health lost per minute
    bool vignette = false;
};

struct Rgba {
    float r = 1, g = 1, b = 1, a = 1;
};

struct HudStyle {
    double posX = 0.028;            // fraction of the game client width
    double posY = 0.118;            // fraction of the game client height
    double scale = 1.0;             // multiplied by (client height / 1080)
    int blocks = 10;
    bool showLabel = true;
    bool showPercent = false;
    bool autoHide = false;
    double autoHideAbove = 95.0;
    bool showControls = true;       // dim "tap/hold" hint under the bar
    std::wstring label = L"HUNGER";
    std::wstring fontFamily = L"Bahnschrift";
    Rgba fill{0.93f, 0.89f, 0.80f, 1.0f};
    Rgba fillHungry{0.91f, 0.70f, 0.35f, 1.0f};
    Rgba fillVeryHungry{0.91f, 0.52f, 0.23f, 1.0f};
    Rgba fillStarving{0.85f, 0.27f, 0.19f, 1.0f};
    Rgba empty{0.04f, 0.06f, 0.08f, 0.55f};
    Rgba outline{1.0f, 1.0f, 1.0f, 0.22f};
    Rgba vignette{0.35f, 0.02f, 0.0f, 0.55f};
};

struct Config {
    // [Hunger]
    double secondsToEmpty = 18000.0; // 5 h (legacy key: HoursToEmpty)
    double startHunger = 100.0;     // new game / save without a record
    double respawnHunger = 35.0;    // minimum after dying of starvation
    bool decayOnlyWhenFocused = true;
    double startDelaySeconds = 15.0; // in game this long (after loading) before hunger decays
    bool killAtZero = true;
    double deathHoldSeconds = 8.0;

    // [Crafting]
    bool craftEnabled = true;
    int craftKey = 0x76;            // F7: tap = next recipe, hold = craft
    int craftPadButtons = 0;        // XInput button mask, all held together; 0 = no gamepad
    double tapMaxSeconds = 0.30;    // shorter presses count as a tap
    double craftHoldSeconds = 2.5;  // hold time after the tap window
    double feedRatePerSecond = 5.0; // queued food fills the bar at this speed, like healing
    double maxHungerToCraft = 98.0;
    bool feedOnGameMeatUse = true;  // meat spent by the game itself feeds you
    double gameMeatUseRestorePerMeat = 15.0;
    int maxDetectedMeatPerEvent = 10;
    // [RecipeLow] [RecipeMid] [RecipeHigh]
    std::vector<RecipeConfig> recipes = {
        {L"Small Ration", true, 1, 15.0},
        {L"Hearty Ration", true, 3, 55.0},
        {L"Feast", true, 5, 100.0},
    };

    // [Game]
    GameMode gameMode = GameMode::Auto;
    std::vector<ItemId> meatItems = DefaultMeatItems();  // native mode, spent in this order
    PointerChain health;
    ValueType healthType = ValueType::Float;
    PointerChain maxHealth;
    ValueType maxHealthType = ValueType::Float;
    std::wstring saveDirectory;     // empty = auto-detect

    // [Debuffs]
    bool debuffsEnabled = true;
    TierConfig hungry{50.0, 0.85, 0.0, false};
    TierConfig veryHungry{25.0, 0.65, 0.0, false};
    TierConfig starving{10.0, 0.40, 2.0, true};
    double drainFloorFraction = 0.05;

    // [Meat1..Meat8]
    std::vector<MeatConfig> meats;

    // [Hud]
    HudStyle hud;

    // [Keys]
    int reloadKey = 0x77;           // F8
    int debugKey = 0x78;            // F9
    int toggleHudKey = 0;
};

// Parses ini text. Unknown keys and malformed values are reported in
// `warnings` and the default value is kept.
Config ParseConfig(const std::wstring& text, std::vector<std::wstring>* warnings);
Config LoadConfigFile(const std::wstring& path, std::vector<std::wstring>* warnings);

// Warns when a bigger recipe gives less hunger per meat than a smaller one.
std::vector<std::wstring> ValidateRecipes(const std::vector<RecipeConfig>& recipes);

// Exposed for tests.
bool ParsePointerChain(const std::wstring& text, PointerChain* out);
bool ParseKey(const std::wstring& text, int* vk);
// Display name of a key, e.g. "F7" ("" for none).
std::wstring KeyName(int vk);
// Gamepad buttons to hold together: "LB+DPadDown", Xbox or PlayStation names.
// LT/RT (L2/R2) use bits above the XInput button word.
constexpr int kPadLeftTrigger = 0x10000;
constexpr int kPadRightTrigger = 0x20000;
bool ParsePadButtons(const std::wstring& text, int* mask);
std::wstring PadButtonsName(int mask);  // "LB+DOWN"
// Craft controls for the HUD hint: "F7", "F7 / LB+DOWN" or "LB+DOWN".
std::wstring ControlsName(const Config& c);
bool ParseColor(const std::wstring& text, Rgba* out);
bool ParseValueType(const std::wstring& text, ValueType* out);
bool ParseGameMode(const std::wstring& text, GameMode* out);
// "F570080D-4FAA-D04C-BCA9-97BD25D51B60" -> in-memory GUID bytes.
bool ParseGuid(const std::wstring& text, uint8_t out[16]);
// "UUID:Name, UUID:Name" (name optional). Empty text = empty list.
bool ParseItemList(const std::wstring& text, std::vector<ItemId>* out);

std::wstring ReadTextFileUtf8(const std::wstring& path, bool* ok);

}  // namespace hunger
