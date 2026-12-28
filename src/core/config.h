#pragma once

#include <array>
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
    // Food rank this recipe always asks for, whatever the hunger bar says:
    // 0 none, 1 green, 2 blue, 3 purple. Added once per craft (x AlwaysAskCount)
    // when the bar's portion does not already include it.
    int alwaysAsk = 0;
    int alwaysAskCount = 1;
    double PerMeat() const { return meatCost > 0 ? restore / meatCost : 0.0; }
};

struct TierConfig {
    double threshold = 0.0;         // tier applies while hunger < threshold
    double maxHealthFraction = 1.0; // cap on current health (fraction of max)
    double drainPerMinute = 0.0;    // % of max health lost per minute
    bool vignette = false;
    double damageTaken = 1.0;       // hits take this many times the health (>= 1)
    double concentration = 1.0;     // Concentration (slow-mo bar) capped at this fraction of max
};

struct Rgba {
    float r = 1, g = 1, b = 1, a = 1;
};

// [Food]: what one portion of a ration costs depends on how full the bar is.
//   hunger <  whiteOnlyBelow : 1 white
//   hunger <  greenBelow     : 1 white + 1 green
//   hunger <  blueBelow      : 1 white + 1 green + 1 blue
//   otherwise                : 1 purple
// Within a list the first item you have is used.
struct FoodConfig {
    std::vector<ItemId> white, green, blue, purple;
    double whiteOnlyBelow = 30.0, greenBelow = 60.0, blueBelow = 90.0;
};
FoodConfig DefaultFood();
// Food + every disease cure, each once (sickness.cpp).
std::vector<ItemId> WatchedItems(const FoodConfig& food);

// One medicine dose: `count` cure items lower sickness by `cure` points.
// Extra better part each bigger dose always asks for (0 = off): Strong Dose a blue
// part (a tier 3 cure), Full Cure a purple one (a tier 4 cure).
struct DoseExtras {
    int midBlue = 1;
    int highPurple = 1;
};

struct DoseConfig {
    int count = 1;
    double cure = 20.0;
};

// [Sickness]. Tiers 1..4 are stored at index 0..3.
struct SicknessConfig {
    bool enabled = true;
    double rollEveryMinutes = 5.0;
    double chance[4] = {5.0, 3.0, 2.0, 1.0};      // % per roll with hunger full
    double hungerCoefficient = 1.05;               // chance x this per missing hunger block
    double startSickness = 10.0;
    double secondsToFull[4] = {7200.0, 10800.0, 14400.0, 21600.0};
    double respawnSickness = 50.0;                 // after dying of sickness (same disease)
    bool killAtFull = true;
    // Debuffs while sickness >= threshold (same fields as the hunger tiers).
    TierConfig mild{30.0, 0.85, 0.0, false, 1.10, 0.85};
    TierConfig severe{60.0, 0.65, 0.0, false, 1.25, 0.65};
    TierConfig critical{90.0, 0.40, 2.0, true, 1.5, 0.40};
    std::wstring doseNames[3] = {L"Light Dose", L"Strong Dose", L"Full Cure"};
    DoseExtras extras;
    DoseConfig doses[4][3] = {
        {{50, 20.0}, {100, 45.0}, {200, 100.0}},  // tier 1: Metal Shards
        {{1, 20.0}, {2, 45.0}, {4, 100.0}},
        {{1, 20.0}, {2, 45.0}, {4, 100.0}},
        {{1, 30.0}, {2, 65.0}, {3, 100.0}},  // bigger doses give more per item
    };
};

// [Cramps]: Aloy's pain flinch from sickness and from the last hunger blocks.
struct CrampConfig {
    bool enabled = true;
    // The cramp animation: a hit reaction series of Aloy's own (the head grab she does
    // when a machine screams), played by its id. Experimental: off, the game rejected it
    // when replayed this way (1.5.80.0). Off = the pain flinch.
    bool reaction = false;
    std::array<uint8_t, 16> reactionSeries = {0x57, 0xA8, 0xE8, 0x1D, 0xD4, 0x97, 0x40, 0x9A,
                                              0x9B, 0x86, 0x20, 0x83, 0x0F, 0x97, 0xC9, 0x5A};
    std::array<uint8_t, 16> reactionDamageType = {0x0F, 0x21, 0x3D, 0x75, 0x6F, 0xFA, 0x4E, 0x65,
                                                  0x94, 0xCA, 0xC5, 0x38, 0xB6, 0x6F, 0xF6, 0xB8};
    bool voice = true;  // Aloy's own pain line (a game resource, found in memory by its id)
    std::array<uint8_t, 16> voiceLine = {0x31, 0xEF, 0x9B, 0x95, 0xA0, 0x85, 0x48, 0x84,
                                         0x88, 0xF0, 0x2F, 0xB5, 0x84, 0xCC, 0xA6, 0xC8};
    double strength = 1.0;              // the game's flinch value
    bool cancelCrouch = true;           // a cramp stands Aloy up (ends stealth)
    double minGapSeconds = 60.0;        // between periodic cramps
    bool sickness = true;
    bool sicknessOnColorChange = true;  // catching it, yellow -> purple, purple -> red
    double sickEveryMinutes[3] = {15.0, 6.0, 3.0};  // yellow, purple, red
    bool hunger = true;
    int hungerLastBlocks = 3;
    double hungerEveryMinutesFirst = 8.0;  // in the first of those blocks
    double hungerEveryMinutesLast = 3.0;   // in the very last block
    // Seconds between hunger cramps in block romEnd (0 = last), linear in between.
    double HungerEverySeconds(int fromEnd) const {
        int span = hungerLastBlocks > 1 ? hungerLastBlocks - 1 : 1;
        double t = fromEnd >= span ? 1.0 : (double)fromEnd / span;
        return 60.0 * (hungerEveryMinutesLast + (hungerEveryMinutesFirst - hungerEveryMinutesLast) * t);
    }
};

struct HudStyle {
    double posX = 0.024;            // fraction of the game client width (blocks start under the health bar)
    double posY = 0.070;            // fraction of the game client height (just below the health bar)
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
    // Sickness bar: first blocks yellow, then purple, last blocks red.
    std::wstring sicknessLabel = L"SICKNESS";
    Rgba sickLow{0.93f, 0.80f, 0.28f, 1.0f};
    Rgba sickMid{0.62f, 0.38f, 0.86f, 1.0f};
    Rgba sickHigh{0.88f, 0.22f, 0.18f, 1.0f};
    int sickLowBlocks = 3;                 // blocks 1..3 yellow
    int sickMidBlocks = 4;                 // blocks 4..7 purple, the rest red
};

struct Config {
    // [Hunger]
    double secondsToEmpty = 24000.0; // 6 h 40 min: one of 10 blocks every 40 min (legacy key: HoursToEmpty)
    double startHunger = 20.0;      // new game / save without a record: starts hungry
    double respawnHunger = 35.0;    // minimum after dying of starvation
    bool decayOnlyWhenFocused = true;
    double startDelaySeconds = 15.0; // in game this long (after loading) before hunger decays
    bool killAtZero = true;
    double deathHoldSeconds = 8.0;

    // [Crafting]
    bool craftEnabled = true;
    int craftKey = 0x76;            // F7: tap = next recipe, hold = craft
    int craftPadButtons = 0x0100 | 0x4000;  // XInput button mask, all held together (default LB+X); 0 = no gamepad
    double tapMaxSeconds = 0.30;    // shorter presses count as a tap
    double craftHoldSeconds = 2.5;  // hold time after the tap window
    double feedRatePerSecond = 5.0; // queued food fills the bar at this speed, like healing
    double maxHungerToCraft = 98.0;
    bool feedOnGameMeatUse = true;  // meat spent by the game itself feeds you
    double gameMeatUseRestorePerMeat = 15.0;
    double gameMeatUseFeedsBelow = 30.0;  // cooking only feeds a bar below this, and never past it
    int maxDetectedMeatPerEvent = 10;
    double costCoefficient = 1.0;   // every food and medicine cost x this, rounded, at least 1
    bool crouchWhileCrafting = true; // crafting animation: Aloy crouches while the key is held
    // [RecipeLow] [RecipeMid] [RecipeHigh]
    std::vector<RecipeConfig> recipes = {
        {L"Small Ration", true, 1, 15.0},
        {L"Hearty Ration", true, 3, 55.0, 2},
        {L"Feast", true, 5, 100.0, 3},
    };

    // [Food], [Sickness]
    FoodConfig food = DefaultFood();
    SicknessConfig sickness;

    // [Game]
    GameMode gameMode = GameMode::Auto;
    // Inventory items the native backend reads: every food item and every
    // disease cure (built by ParseConfig, see WatchedItems).
    std::vector<ItemId> meatItems = WatchedItems(food);
    PointerChain health;
    ValueType healthType = ValueType::Float;
    PointerChain maxHealth;
    ValueType maxHealthType = ValueType::Float;
    std::wstring saveDirectory;     // empty = auto-detect

    // [Debuffs]
    bool debuffsEnabled = true;
    TierConfig hungry{50.0, 0.85, 0.0, false, 1.10, 0.85};
    TierConfig veryHungry{25.0, 0.65, 0.0, false, 1.25, 0.65};
    TierConfig starving{10.0, 0.40, 2.0, true, 1.5, 0.40};
    double drainFloorFraction = 0.05;
    double lastBlockSeconds = 10.0;  // last block: seconds to slide from full health to 1 HP (0 = at once)

    // [Meat1..Meat8]
    std::vector<MeatConfig> meats;

    // [Cramps]
    CrampConfig cramps;

    // [Hud]
    HudStyle hud;

    // [Keys]
    int reloadKey = 0x77;           // F8
    int debugKey = 0;               // debug panel key (off in release; F9 suggested)
    int toggleHudKey = 0;
    bool spyReactions = false;      // diagnostic: log the game's hit reaction / speech calls
    int spyMarkKey = 0;             // writes a MARK line in the log while spying (off; F11 suggested)
    int flinchTestKey = 0;          // test only: plays Aloy's pain flinch (0 = off)
    double flinchTestStrength = 1.0;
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

// Food items plus every disease cure, without duplicates (food first).
std::vector<ItemId> WatchedItems(const FoodConfig& food);
// Index of `guid` in `items`, -1 when absent.
int IndexOfItem(const std::vector<ItemId>& items, const uint8_t guid[16]);

std::wstring ReadTextFileUtf8(const std::wstring& path, bool* ok);

}  // namespace hunger
