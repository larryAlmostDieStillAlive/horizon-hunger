#include <windows.h>

#include <filesystem>
#include <map>

#include "core/config.h"
#include "core/craft_pose.h"
#include "core/cramps.h"
#include "core/crafting.h"
#include "core/hunger.h"
#include "core/load_gate.h"
#include "core/save_registry.h"
#include "core/sickness.h"
#include "core/signature.h"
#include "test_main.h"

#include <cmath>
#include <cstring>

using namespace hunger;

// ---------- config ----------

TEST(config_defaults_drain_one_block_every_40_minutes) {
    Config c = ParseConfig(L"", nullptr);
    CHECK_NEAR(c.secondsToEmpty, 24000.0, 1e-9);
    CHECK(c.hud.blocks == 10);
    CHECK_NEAR(DecayPerSecond(c) * 40 * 60, 100.0 / c.hud.blocks, 1e-6);  // one block per 40 min
}

TEST(config_seconds_to_empty_and_legacy_hours) {
    CHECK_NEAR(ParseConfig(L"[Hunger]\nSecondsToEmpty=600\n", nullptr).secondsToEmpty, 600.0, 1e-9);
    CHECK_NEAR(ParseConfig(L"[Hunger]\nHoursToEmpty=2\n", nullptr).secondsToEmpty, 7200.0, 1e-9);  // old ini
    CHECK_NEAR(ParseConfig(L"[Hunger]\nHoursToEmpty=2\nSecondsToEmpty=60\n", nullptr).secondsToEmpty, 60.0, 1e-9);
    std::vector<std::wstring> w;
    CHECK_NEAR(ParseConfig(L"[Hunger]\nSecondsToEmpty=0\n", &w).secondsToEmpty, 1.0, 1e-9);
    CHECK(w.size() == 1);
}

// In the last block the drain reaches 1 HP (floor 1/maxHp) but never 0.
TEST(last_block_drains_health_to_one) {
    Config c = ParseConfig(L"", nullptr);
    CHECK_NEAR(LastBlockSize(c), 10.0, 1e-9);
    DebuffState d = DebuffsFor(5.0, c);
    double hp = 40.0;
    for (int i = 0; i < 100000; ++i) {
        HealthAdjustment a = ApplyDebuffs(hp, 800.0, d, 1.0, 1.0 / 800.0);
        if (a.write) hp = a.health;
    }
    CHECK_NEAR(hp, 1.0, 1e-6);
}

TEST(last_block_slides_health_down_to_one_instead_of_at_once) {
    Config c = ParseConfig(L"", nullptr);
    CHECK_NEAR(c.lastBlockSeconds, 10.0, 1e-9);
    CHECK_NEAR(ParseConfig(L"[Debuffs]\nLastBlockSeconds=4\n", nullptr).lastBlockSeconds, 4.0, 1e-9);
    double hp = 800.0;
    hp = LastBlockHealth(hp, 800.0, 1.0 / 30.0, c.lastBlockSeconds);
    CHECK(hp > 700.0);                      // one frame: a small step, not 1 HP
    for (int i = 0; i < 30 * 5 - 1; ++i) hp = LastBlockHealth(hp, 800.0, 1.0 / 30.0, c.lastBlockSeconds);
    CHECK_NEAR(hp, 400.0, 1e-6);            // halfway after 5 s
    for (int i = 0; i < 30 * 6; ++i) hp = LastBlockHealth(hp, 800.0, 1.0 / 30.0, c.lastBlockSeconds);
    CHECK_NEAR(hp, 1.0, 1e-9);              // reaches 1 HP and stays there
    CHECK_NEAR(LastBlockHealth(0.5, 800.0, 1.0, 10.0), 0.5, 1e-9);   // never raises health
    CHECK_NEAR(LastBlockHealth(300.0, 0.0, 1.0, 10.0), 270.0, 1e-9); // unknown max: rate from current health
    CHECK_NEAR(LastBlockHealth(300.0, 800.0, 1.0, 0.0), 1.0, 1e-9);  // 0 = at once, as before
}

TEST(decay_waits_for_start_delay_after_loading) {
    Config c = ParseConfig(L"", nullptr);
    CHECK_NEAR(c.startDelaySeconds, 15.0, 1e-9);
    CHECK_NEAR(ParseConfig(L"[Hunger]\nStartDelaySeconds=0\n", nullptr).startDelaySeconds, 0.0, 1e-9);
    DecayGate gate;
    bool open = false;
    for (int i = 0; i < 14; ++i) open = gate.Update(true, 1.0, 15.0);
    CHECK(!open);                          // 14 s in game: still waiting
    CHECK(gate.Update(true, 1.0, 15.0));   // 15 s: hunger drops
    CHECK(!gate.Update(false, 1.0, 15.0)); // loading screen / menu
    CHECK(!gate.Update(true, 1.0, 15.0));  // waits again from 0
    for (int i = 0; i < 20; ++i) gate.Update(true, 1.0, 15.0);
    gate.Restart();                        // a save was loaded with the player still present
    CHECK(!gate.Update(true, 1.0, 15.0));
    CHECK(DecayGate{}.Update(true, 0.03, 0.0));  // 0 = immediately
}

TEST(gamepad_buttons_xbox_and_playstation_names) {
    int m = -1;
    CHECK(ParsePadButtons(L"LB+DPadDown", &m) && m == (0x0100 | 0x0002));
    CHECK(ParsePadButtons(L"l1 + dpaddown", &m) && m == (0x0100 | 0x0002));
    CHECK(ParsePadButtons(L"Cross", &m) && m == 0x1000);
    CHECK(ParsePadButtons(L"L2+R3", &m) && m == (kPadLeftTrigger | 0x0080));
    CHECK(ParsePadButtons(L"none", &m) && m == 0);
    CHECK(!ParsePadButtons(L"LB+Jump", &m));
    CHECK(!ParsePadButtons(L"LB+", &m));
    CHECK(PadButtonsName(0x0100 | 0x0002) == L"LB+DOWN");
    Config c = ParseConfig(L"[Crafting]\nKey=F7\nGamepad=RB+Y\n", nullptr);
    CHECK(c.craftPadButtons == (0x0200 | 0x8000));
    CHECK(ControlsName(c) == L"F7 / RB+Y");
    c.craftKey = 0;
    CHECK(ControlsName(c) == L"RB+Y");
    std::vector<std::wstring> w;
    CHECK(ParseConfig(L"[Crafting]\nGamepad=Turbo\n", &w).craftPadButtons == (0x0100 | 0x4000) && w.size() == 1);
    CHECK(ParseConfig(L"", nullptr).craftPadButtons == (0x0100 | 0x4000));  // default: LB+X
    CHECK(ParseConfig(L"[Crafting]\nGamepad=none\n", nullptr).craftPadButtons == 0);
}

// Pain cramps: Aloy's flinch, from sickness and from the last hunger blocks.
TEST(sickness_cramps_on_onset_on_every_color_change_and_more_often_when_worse) {
    Config c;
    CrampScheduler s;
    const HudStyle& h = c.hud;  // 10 blocks: 1-3 yellow, 4-7 purple, 8-10 red
    CHECK(SicknessColorBand(0.0, h) == 0 && SicknessColorBand(30.0, h) == 0);
    CHECK(SicknessColorBand(30.1, h) == 1 && SicknessColorBand(70.0, h) == 1 && SicknessColorBand(70.1, h) == 2);
    CHECK(!s.Update(1.0, false, 0, -1, c.cramps));   // healthy
    CHECK(s.Update(1.0, true, 10, -1, c.cramps));    // caught: always
    CHECK(!s.Update(1.0, true, 12, -1, c.cramps));
    double yellow = c.cramps.sickEveryMinutes[0] * 60;
    CHECK(!s.Update(yellow - 3, true, 12, -1, c.cramps));
    CHECK(s.Update(3.0, true, 12, -1, c.cramps));    // periodic, yellow
    CHECK(s.Update(1.0, true, 35, -1, c.cramps));    // yellow -> purple: always (gap ignored)
    CHECK(s.Update(1.0, true, 75, -1, c.cramps));    // purple -> red: always
    CHECK(c.cramps.sickEveryMinutes[2] < c.cramps.sickEveryMinutes[1]);
    CHECK(c.cramps.sickEveryMinutes[1] < c.cramps.sickEveryMinutes[0]);
    CHECK(c.cramps.minGapSeconds >= 30);
    CHECK(!s.Update(c.cramps.sickEveryMinutes[2] * 60 - 2, true, 75, -1, c.cramps));
    CHECK(s.Update(3.0, true, 75, -1, c.cramps));    // periodic, red
    CHECK(!s.Update(1.0, true, 25, -1, c.cramps));   // cured down to yellow: no cramp
    CHECK(s.Update(1.0, true, 35, -1, c.cramps));    // purple again: cramp again
    CrampScheduler loaded;
    loaded.Sync(true, 75, 1, c.cramps);                 // a save loads already sick and hungry
    CHECK(!loaded.Update(1.0, true, 75, 1, c.cramps));  // no cramp for that
    CrampConfig off = c.cramps;
    off.enabled = false;
    CrampScheduler s2;
    CHECK(!s2.Update(1.0, true, 75, 0, off));
}

TEST(cramp_head_grab_reaction_is_experimental_and_off) {
    Config d = ParseConfig(L"", nullptr);
    const uint8_t series[16] = {0x57, 0xA8, 0xE8, 0x1D, 0xD4, 0x97, 0x40, 0x9A,
                                0x9B, 0x86, 0x20, 0x83, 0x0F, 0x97, 0xC9, 0x5A};
    const uint8_t damage[16] = {0x0F, 0x21, 0x3D, 0x75, 0x6F, 0xFA, 0x4E, 0x65,
                                0x94, 0xCA, 0xC5, 0x38, 0xB6, 0x6F, 0xF6, 0xB8};
    CHECK(!d.cramps.reaction && std::memcmp(d.cramps.reactionSeries.data(), series, 16) == 0);
    CHECK(std::memcmp(d.cramps.reactionDamageType.data(), damage, 16) == 0);
    Config c = ParseConfig(L"[Cramps]\nReaction=true\nReactionSeries=11111111-2222-3333-4444-555555555555\n", nullptr);
    CHECK(c.cramps.reaction && c.cramps.reactionSeries[0] == 0x11);
}

TEST(cramp_pain_voice_is_aloys_own_line_by_default) {
    Config d = ParseConfig(L"", nullptr);
    const uint8_t pain[16] = {0x31, 0xEF, 0x9B, 0x95, 0xA0, 0x85, 0x48, 0x84,
                              0x88, 0xF0, 0x2F, 0xB5, 0x84, 0xCC, 0xA6, 0xC8};  // as the game stores it
    CHECK(d.cramps.voice && std::memcmp(d.cramps.voiceLine.data(), pain, 16) == 0);
    Config c = ParseConfig(L"[Cramps]\nVoice=false\nVoiceLine=11111111-2222-3333-4444-555555555555\n", nullptr);
    CHECK(!c.cramps.voice && c.cramps.voiceLine[0] == 0x11 && c.cramps.voiceLine[15] == 0x55);
}

TEST(hunger_cramps_only_in_the_last_blocks_and_more_often_near_empty) {
    Config c;
    CrampScheduler s;
    CHECK(HungerBlockFromEnd(5.0, 10) == 0 && HungerBlockFromEnd(25.0, 10) == 2 && HungerBlockFromEnd(35.0, 10) == 3);
    CHECK(!s.Update(3600.0, false, 0, 3, c.cramps));  // 4th block from the end: never
    CHECK(s.Update(1.0, false, 0, 2, c.cramps));      // 3 blocks left: always
    double first = c.cramps.HungerEverySeconds(2), last = c.cramps.HungerEverySeconds(0);
    CHECK(last < first);
    CHECK(!s.Update(first - 2, false, 0, 2, c.cramps));
    CHECK(s.Update(2.0, false, 0, 2, c.cramps));
    CHECK(!s.Update(last - 1, false, 0, 0, c.cramps));
    CHECK(s.Update(2.0, false, 0, 0, c.cramps));
    // Hunger and sickness together still keep the gap between cramps.
    CrampConfig quick = c.cramps;
    quick.hungerEveryMinutesFirst = quick.hungerEveryMinutesLast = 0.1;  // 6 s
    quick.minGapSeconds = 60;
    CrampScheduler both;
    CHECK(both.Update(1.0, true, 10, 0, quick));    // onset
    CHECK(!both.Update(10.0, true, 10, 0, quick));  // hunger due, but too soon after the last cramp
    CHECK(both.Update(51.0, true, 10, 0, quick));
    Config p = ParseConfig(L"[Cramps]\nEnabled=false\nStrength=2\nHungerLastBlocks=2\nSicknessEveryMinutesRed=1\n", nullptr);
    CHECK(!p.cramps.enabled && p.cramps.strength == 2.0 && p.cramps.hungerLastBlocks == 2);
    CHECK(p.cramps.sickEveryMinutes[2] == 1.0);
}

TEST(config_reads_values_case_insensitive_with_comments) {
    std::vector<std::wstring> w;
    Config c = ParseConfig(
        L"[Hunger]\nSecondsToEmpty = 28800 ; long game\nKillAtZero=false\n"
        L"[crafting]\nkey=F6\nHoldSeconds=1.5\n"
        L"[RecipeMid]\nMeatCost=4\nRestore=64\n"
        L"[Hud]\nColorFull=#FF000080\n",
        &w);
    CHECK_NEAR(c.secondsToEmpty, 28800.0, 1e-9);
    CHECK(!c.killAtZero);
    CHECK(c.craftKey == VK_F6);
    CHECK_NEAR(c.craftHoldSeconds, 1.5, 1e-9);
    CHECK(c.recipes[1].meatCost == 4);
    CHECK_NEAR(c.recipes[1].restore, 64.0, 1e-9);
    CHECK_NEAR(c.hud.fill.r, 1.0, 1e-6);
    CHECK_NEAR(c.hud.fill.a, 128 / 255.0, 1e-3);
    CHECK(w.empty());
}

TEST(config_invalid_value_warns_and_keeps_default) {
    std::vector<std::wstring> w;
    Config c = ParseConfig(L"[Hunger]\nSecondsToEmpty=lots\n", &w);
    CHECK_NEAR(c.secondsToEmpty, 24000.0, 1e-9);
    CHECK(w.size() == 1);
}

TEST(default_recipes_give_better_value_when_bigger) {
    Config c;
    CHECK(ValidateRecipes(c.recipes).empty());
    CHECK(c.recipes[0].PerMeat() < c.recipes[1].PerMeat());
    CHECK(c.recipes[1].PerMeat() < c.recipes[2].PerMeat());
}

TEST(recipe_with_worse_value_is_reported) {
    std::vector<std::wstring> w;
    ParseConfig(L"[RecipeHigh]\nMeatCost=10\nRestore=100\n", &w);  // 10/meat < Mid 18.3/meat
    CHECK(w.size() == 1);
}

TEST(pointer_chain_cheat_engine_formats) {
    PointerChain p;
    CHECK(ParsePointerChain(L"HorizonForbiddenWest.exe+812ABC0 -> 10 -> 0x88 -> -8", &p));
    CHECK(p.module == L"HorizonForbiddenWest.exe");
    CHECK(p.base == 0x812ABC0);
    CHECK(p.offsets.size() == 3);
    CHECK(p.offsets[0] == 0x10 && p.offsets[1] == 0x88 && p.offsets[2] == -8);
    CHECK(ParsePointerChain(L"Game.exe+0x10, 20, 30", &p));
    CHECK(p.offsets.size() == 2 && p.offsets[1] == 0x30);
    CHECK(ParsePointerChain(L"7FF612340000", &p));
    CHECK(p.module.empty() && p.base == 0x7FF612340000ull && p.offsets.empty());
    CHECK(!ParsePointerChain(L"Game.exe+zz", &p));
    CHECK(!ParsePointerChain(L"+10", &p));
}

TEST(key_names) {
    int vk = -1;
    CHECK(ParseKey(L"F7", &vk) && vk == VK_F7);
    CHECK(ParseKey(L"j", &vk) && vk == 'J');
    CHECK(ParseKey(L"Numpad5", &vk) && vk == VK_NUMPAD5);
    CHECK(ParseKey(L"0x76", &vk) && vk == 0x76);
    CHECK(ParseKey(L"none", &vk) && vk == 0);
    CHECK(!ParseKey(L"F99", &vk));
}

TEST(shipped_ini_parses_cleanly_and_matches_defaults) {
    std::vector<std::wstring> w;
    Config c = LoadConfigFile(HUNGERMOD_SOURCE_DIR L"/HungerMod.ini", &w);
    for (auto& m : w) std::printf("    warning: %ls\n", m.c_str());
    CHECK(w.empty());
    Config d;
    CHECK_NEAR(c.secondsToEmpty, d.secondsToEmpty, 1e-9);
    CHECK(c.craftPadButtons == d.craftPadButtons && c.hud.showControls == d.hud.showControls);
    CHECK(c.craftKey == d.craftKey && c.reloadKey == d.reloadKey && c.debugKey == d.debugKey);
    CHECK_NEAR(c.feedRatePerSecond, d.feedRatePerSecond, 1e-9);
    for (int i = 0; i < 3; ++i) {
        CHECK(c.recipes[i].meatCost == d.recipes[i].meatCost);
        CHECK_NEAR(c.recipes[i].restore, d.recipes[i].restore, 1e-9);
        CHECK(c.recipes[i].name == d.recipes[i].name);
    }
    CHECK_NEAR(c.hungry.threshold, d.hungry.threshold, 1e-9);
    CHECK_NEAR(c.starving.maxHealthFraction, d.starving.maxHealthFraction, 1e-9);
    CHECK_NEAR(c.starving.drainPerMinute, d.starving.drainPerMinute, 1e-9);
    CHECK(c.starving.vignette && !c.hungry.vignette);
    CHECK(!c.health.configured && c.meats.empty());  // pointers ship empty
    CHECK(c.gameMode == GameMode::Auto);
    // The ini repeats the built-in food lists and sickness settings.
    Config p = ParseConfig(L"", nullptr);
    CHECK(c.meatItems.size() == p.meatItems.size());
    for (size_t i = 0; i < c.meatItems.size() && i < p.meatItems.size(); ++i) {
        CHECK(c.meatItems[i].name == p.meatItems[i].name);
        CHECK(std::memcmp(c.meatItems[i].guid, p.meatItems[i].guid, 16) == 0);
    }
    CHECK(c.food.green.size() == p.food.green.size() && c.food.purple[0].name == L"Fiberzest");
    CHECK_NEAR(c.food.whiteOnlyBelow, p.food.whiteOnlyBelow, 1e-9);
    CHECK_NEAR(c.food.blueBelow, p.food.blueBelow, 1e-9);
    const SicknessConfig &cs = c.sickness, &ds = d.sickness;
    CHECK(cs.enabled && cs.killAtFull);
    CHECK_NEAR(cs.rollEveryMinutes, ds.rollEveryMinutes, 1e-9);
    CHECK_NEAR(cs.hungerCoefficient, ds.hungerCoefficient, 1e-9);
    for (int t = 0; t < 4; ++t) {
        CHECK_NEAR(cs.chance[t], ds.chance[t], 1e-9);
        CHECK_NEAR(cs.secondsToFull[t], ds.secondsToFull[t], 1e-9);
        for (int k = 0; k < 3; ++k) {
            CHECK(cs.doses[t][k].count == ds.doses[t][k].count);
            CHECK_NEAR(cs.doses[t][k].cure, ds.doses[t][k].cure, 1e-9);
        }
    }
    CHECK_NEAR(cs.critical.maxHealthFraction, ds.critical.maxHealthFraction, 1e-9);
    CHECK(cs.critical.vignette && !cs.mild.vignette);
    CHECK_NEAR(c.hud.posX, d.hud.posX, 1e-9);
    CHECK(c.hud.blocks == d.hud.blocks);
    CHECK(c.hud.sickLowBlocks == d.hud.sickLowBlocks && c.hud.sickMidBlocks == d.hud.sickMidBlocks);
    CHECK(std::fabs(c.hud.sickMid.b - d.hud.sickMid.b) < 0.01f);
}

// ---------- hunger model ----------

TEST(decays_only_while_active) {
    Config c;
    c.secondsToEmpty = 5 * 3600;
    c.startHunger = 100.0;  // from a full bar
    HungerModel m(c);
    m.Tick(3600, false);
    CHECK_NEAR(m.Value(), 100.0, 1e-9);
    m.Tick(3600, true);
    CHECK_NEAR(m.Value(), 80.0, 1e-6);
    for (int i = 0; i < 5 * 3600; ++i) m.Tick(1, true);
    CHECK(m.IsEmpty());
}

TEST(feeding_fills_gradually_like_healing) {
    Config c;
    c.feedRatePerSecond = 5.0;
    HungerModel m(c);
    m.SetValue(20.0);
    m.Feed(55.0);
    CHECK_NEAR(m.Value(), 20.0, 1e-9);
    CHECK_NEAR(m.Pending(), 55.0, 1e-9);
    m.Tick(2.0, false);
    CHECK_NEAR(m.Value(), 30.0, 1e-9);
    CHECK_NEAR(m.Pending(), 45.0, 1e-9);
    m.Tick(100.0, false);
    CHECK_NEAR(m.Value(), 75.0, 1e-9);
    CHECK_NEAR(m.Pending(), 0.0, 1e-9);
}

// Regression (real game): the bars must not keep moving while food or medicine is
// still being applied, or a Full Cure ends with sickness left.
TEST(hunger_does_not_drop_while_food_is_filling_the_bar) {
    Config c;
    c.feedRatePerSecond = 5.0;
    c.secondsToEmpty = 100;  // 1 point per second
    HungerModel m(c);
    m.SetValue(20.0);
    m.Feed(10.0);
    m.Tick(1.0, true);
    CHECK_NEAR(m.Value(), 25.0, 1e-9);  // +5 food, no decay
    m.Tick(1.0, true);
    CHECK_NEAR(m.Value(), 30.0, 1e-9);
    CHECK_NEAR(m.Pending(), 0.0, 1e-9);
    m.Tick(1.0, true);
    CHECK_NEAR(m.Value(), 29.0, 1e-9);  // decay again once it is done
}

TEST(full_cure_cures_even_when_the_disease_grows_fast) {
    Config c = ParseConfig(L"[Sickness]\nSecondsToFullTier1 = 10\n", nullptr);
    c.feedRatePerSecond = 10.0;
    SicknessModel m(c, [] { return 0.999; });
    m.Start(0, 95.0);  // tier 1, fills in 10 s
    m.Treat(100.0);
    for (int i = 0; i < 9; ++i) m.Tick(1.0, true, 100);
    CHECK(m.Sick());
    CHECK_NEAR(m.Value(), 5.0, 1e-9);           // only the cure moved the bar
    m.Tick(1.0, true, 100);
    CHECK(!m.Sick());                          // cured
}

TEST(feeding_never_exceeds_full) {
    Config c;
    HungerModel m(c);
    m.SetValue(90.0);
    m.Feed(100.0);
    CHECK_NEAR(m.Pending(), 10.0, 1e-9);
    m.Tick(60.0, false);
    CHECK_NEAR(m.Value(), 100.0, 1e-9);
}

TEST(instant_feed_when_rate_zero) {
    Config c;
    c.feedRatePerSecond = 0.0;
    HungerModel m(c);
    m.SetValue(10.0);
    m.Feed(15.0);
    CHECK_NEAR(m.Value(), 25.0, 1e-9);
}

TEST(tiers_and_debuffs_get_worse_with_hunger) {
    Config c;
    CHECK(TierFor(80, c) == Tier::Satiated);
    CHECK(TierFor(40, c) == Tier::Hungry);
    CHECK(TierFor(20, c) == Tier::VeryHungry);
    CHECK(TierFor(5, c) == Tier::Starving);
    CHECK(TierFor(0, c) == Tier::Empty);
    CHECK(DebuffsFor(80, c).maxHealthFraction > DebuffsFor(40, c).maxHealthFraction);
    CHECK(DebuffsFor(40, c).maxHealthFraction > DebuffsFor(20, c).maxHealthFraction);
    CHECK(DebuffsFor(20, c).maxHealthFraction > DebuffsFor(5, c).maxHealthFraction);
    CHECK(DebuffsFor(5, c).vignette);
    c.debuffsEnabled = false;
    CHECK_NEAR(DebuffsFor(5, c).maxHealthFraction, 1.0, 1e-9);
}

TEST(debuffs_cap_health_and_drain_never_kills) {
    DebuffState d;
    d.maxHealthFraction = 0.5;
    HealthAdjustment a = ApplyDebuffs(400, 500, d, 0.05, 0.05);
    CHECK(a.write && std::fabs(a.health - 250) < 1e-9);
    a = ApplyDebuffs(200, 500, d, 0.05, 0.05);
    CHECK(!a.write);
    d.drainPerMinute = 100.0;  // whole bar per minute
    a = ApplyDebuffs(30, 500, d, 60.0, 0.05);
    CHECK(a.write && std::fabs(a.health - 25) < 1e-9);  // floor = 5% of 500
    CHECK(!ApplyDebuffs(0, 500, d, 1, 0.05).write);
}

// ---------- crafting ----------

struct FakeInventory : MeatInventory {
    std::vector<std::optional<int>> counts;
    bool failWrites = false;
    int MeatTypes() const override { return (int)counts.size(); }
    std::optional<int> Count(int i) override { return counts[i]; }
    bool SetCount(int i, int v) override {
        if (failWrites) return false;
        counts[i] = v;
        return true;
    }
};

static CraftEvent Hold(RationCrafter& cr, FakeInventory& inv, double seconds, double hunger = 50) {
    CraftEvent last;
    for (double t = 0; t < seconds; t += 0.05) {
        CraftEvent e = cr.Update(true, FoodOptions(cr.GetConfig(), hunger, inv), hunger, 0.05, inv);
        if (e.result != CraftResult::None) last = e;
    }
    return last;
}

static CraftEvent Release(RationCrafter& cr, FakeInventory& inv) {
    return cr.Update(false, FoodOptions(cr.GetConfig(), 50, inv), 50, 0.05, inv);
}

TEST(tap_cycles_recipes_low_mid_high) {
    Config c;
    RationCrafter cr(c);
    FakeInventory inv;
    inv.counts = {5};
    CHECK(cr.Selected() == 0);
    Hold(cr, inv, 0.1);
    CHECK(Release(cr, inv).result == CraftResult::RecipeChanged);
    CHECK(cr.Selected() == 1);
    Hold(cr, inv, 0.1);
    Release(cr, inv);
    CHECK(cr.Selected() == 2);
    Hold(cr, inv, 0.1);
    Release(cr, inv);
    CHECK(cr.Selected() == 0);
}

TEST(tap_skips_disabled_recipes) {
    Config c;
    c.recipes[1].enabled = false;
    RationCrafter cr(c);
    FakeInventory inv;
    inv.counts = {5};
    Hold(cr, inv, 0.1);
    Release(cr, inv);
    auto options = FoodOptions(c, 50, inv);
    CHECK(options.size() == 2 && options[cr.Selected()].recipe == 2);  // Low -> High, Mid skipped
}

TEST(hold_crafts_selected_recipe_and_spends_meat_across_types) {
    Config c;
    RationCrafter cr(c);
    FakeInventory inv;
    inv.counts = {1, 5};
    Hold(cr, inv, 0.1);
    Release(cr, inv);  // select Mid: 3 meat
    CraftEvent e = Hold(cr, inv, c.tapMaxSeconds + c.craftHoldSeconds + 0.2);
    CHECK(e.result == CraftResult::Crafted);
    CHECK_NEAR(e.amount, c.recipes[1].restore, 1e-9);
    CHECK(inv.counts[0] == 0 && inv.counts[1] == 3);
    CHECK(e.consumed.size() == 2 && e.consumed[0] == 1 && e.consumed[1] == 2);
    // Holding on does not craft again until the key is released.
    CHECK(Hold(cr, inv, 5.0).result == CraftResult::None);
}

TEST(flinch_test_key_is_off_unless_set) {
    Config d = ParseConfig(L"", nullptr);
    CHECK(d.flinchTestKey == 0 && !d.spyReactions);
    CHECK(d.debugKey == 0 && d.spyMarkKey == 0);  // release: every debug key is off
    Config on = ParseConfig(L"[Keys]\nDebug=F9\n[Debug]\nSpyMark=F11\n", nullptr);
    CHECK(on.debugKey == VK_F9 && on.spyMarkKey == VK_F11);
    CHECK(ParseConfig(L"[Debug]\nSpyReactions=true\n", nullptr).spyReactions);
    CHECK(d.flinchTestStrength == 1.0);
    Config c = ParseConfig(L"[Keys]\nFlinchTest=F10\nFlinchTestStrength=0.25\n", nullptr);
    CHECK(c.flinchTestKey == VK_F10 && c.flinchTestStrength == 0.25);
}

TEST(aloy_crouches_while_crafting_and_stands_up_after) {
    CHECK(ParseConfig(L"", nullptr).crouchWhileCrafting);
    CHECK(!ParseConfig(L"[Crafting]\nCrouchWhileCrafting=false\n", nullptr).crouchWhileCrafting);
    CraftPose p;
    CHECK(p.Update(false, true, false) == kStanceNone);       // not crafting
    CHECK(p.Update(true, true, false) == kStanceCrouch);      // hold starts: crouch
    CHECK(p.Update(true, true, true) == kStanceNone);         // once
    CHECK(p.Update(false, true, true) == kStanceStand);       // crafted or cancelled: stand up
    CHECK(p.Update(false, true, false) == kStanceNone);
    CHECK(p.Update(true, true, true) == kStanceNone);         // already crouching: leave her
    CHECK(p.Update(false, true, true) == kStanceNone);        // and do not stand her up
    CHECK(p.Update(true, false, false) == kStanceNone);       // CrouchWhileCrafting = false
    CHECK(p.Update(false, false, false) == kStanceNone);
    CHECK(p.Update(true, true, std::nullopt) == kStanceNone); // stance unknown (functions not found)
    CHECK(p.Update(false, true, std::nullopt) == kStanceNone);
}

TEST(release_before_done_cancels_and_keeps_meat) {
    Config c;
    RationCrafter cr(c);
    FakeInventory inv;
    inv.counts = {3};
    Hold(cr, inv, c.tapMaxSeconds + 1.0);
    CHECK(cr.Crafting());
    CHECK(cr.Progress() > 0.0 && cr.Progress() < 1.0);
    CHECK(Release(cr, inv).result == CraftResult::Cancelled);
    CHECK(inv.counts[0] == 3);
    CHECK(cr.Selected() == 0);  // a long press never changes the recipe
}

TEST(not_enough_meat_and_full_are_reported) {
    Config c;
    RationCrafter cr(c);
    FakeInventory inv;
    inv.counts = {0, std::nullopt};
    CHECK(Hold(cr, inv, 1.0).result == CraftResult::NotEnoughMeat);
    Release(cr, inv);
    inv.counts = {5, 0};
    CHECK(Hold(cr, inv, 1.0, 99.0).result == CraftResult::Full);
    CHECK(inv.counts[0] == 5);
}

TEST(failed_write_rolls_back) {
    Config c;
    RationCrafter cr(c);
    FakeInventory inv;
    inv.counts = {2};
    inv.failWrites = true;
    CHECK(Hold(cr, inv, c.tapMaxSeconds + c.craftHoldSeconds + 0.2).result == CraftResult::WriteFailed);
    CHECK(inv.counts[0] == 2);
}

TEST(detector_feeds_on_game_meat_use_but_not_own_crafts_or_loads) {
    MeatUseDetector d;
    std::vector<std::optional<int>> counts = {10, 4};
    d.Update(counts, 0.05, 10);
    counts = {8, 4};
    auto spent = d.Update(counts, 0.05, 10);
    CHECK(spent[0] == 2 && spent[1] == 0);

    d.ExpectDecrease(1, 3);  // the mod crafted with 3 meat
    counts = {8, 1};
    spent = d.Update(counts, 0.05, 10);
    CHECK(spent[1] == 0);

    counts = {50, 1};  // increases never count
    CHECK(d.Update(counts, 0.05, 10)[0] == 0);
    counts = {10, 1};  // a jump of 40 is a load, not cooking
    CHECK(d.Update(counts, 0.05, 10)[0] == 0);

    d.SuppressFor(1.0);
    counts = {5, 1};
    CHECK(d.Update(counts, 0.5, 10)[0] == 0);
    counts = {4, 1};
    CHECK(d.Update(counts, 0.6, 10)[0] == 0);  // still suppressed this tick
    counts = {3, 1};
    CHECK(d.Update(counts, 0.05, 10)[0] == 1);
}

// Cooking only helps a nearly empty bar, and never past the last 3 blocks.
TEST(game_cooking_feeds_only_in_the_last_blocks_and_never_past_them) {
    CHECK_NEAR(GameMeatFeed(10, 1, 15, 30), 15.0, 1e-9);
    CHECK_NEAR(GameMeatFeed(20, 2, 15, 30), 10.0, 1e-9);  // stops at 30
    CHECK_NEAR(GameMeatFeed(30, 2, 15, 30), 0.0, 1e-9);
    CHECK_NEAR(GameMeatFeed(70, 3, 15, 30), 0.0, 1e-9);   // fuller bar: nothing
    CHECK_NEAR(GameMeatFeed(5, 0, 15, 30), 0.0, 1e-9);
    Config d = ParseConfig(L"", nullptr);
    CHECK(d.feedOnGameMeatUse && d.gameMeatUseFeedsBelow == 30.0);
    CHECK(ParseConfig(L"[Crafting]\nGameMeatUseFeedsBelow=50\n", nullptr).gameMeatUseFeedsBelow == 50.0);
}

// A new game (or a save the mod never saw) starts hungry: 20, in the last 3 blocks.
TEST(new_games_start_at_20_hunger_by_default) {
    Config d = ParseConfig(L"", nullptr);
    CHECK(d.startHunger == 20.0);
    CHECK(HungerModel(d).Value() == 20.0);
    CHECK(ParseConfig(L"[Hunger]\nStartHunger=100\n", nullptr).startHunger == 100.0);
}

TEST(detector_ignores_failed_reads) {
    MeatUseDetector d;
    d.Update({10}, 0.05, 10);
    CHECK(d.Update({std::nullopt}, 0.05, 10)[0] == 0);
    CHECK(d.Update({7}, 0.05, 10)[0] == 0);  // no baseline after a failed read
}

// ---------- save registry ----------

static std::wstring TempPath(const wchar_t* name) {
    wchar_t buf[MAX_PATH];
    GetTempPathW(MAX_PATH, buf);
    std::wstring dir = std::wstring(buf) + L"hungermod_tests";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\" + name;
}

TEST(save_registry_roundtrip_and_time_check) {
    std::wstring path = TempPath(L"state.ini");
    DeleteFileW(path.c_str());
    {
        SaveRegistry r(path);
        r.Record(L"C:\\x\\QuickSave0.dat", 42.5, 1000000000ull);
        r.UpdateObservedMaxHealth(320);
        CHECK(r.Store());
    }
    SaveRegistry r(path);
    CHECK(r.Load());
    auto v = r.Lookup(L"quicksave0.dat", 1000000000ull + 10'000'000ull);  // 1 s later: same save
    CHECK(v.has_value() && std::fabs(*v - 42.5) < 1e-6);
    CHECK(!r.Lookup(L"quicksave0.dat", 1000000000ull + 600'000'000ull).has_value());  // rewritten later
    CHECK(!r.Lookup(L"autosave0.dat", 1000000000ull).has_value());
    CHECK_NEAR(r.ObservedMaxHealth(), 320, 1e-9);
    DeleteFileW(path.c_str());
}

// ---------- signatures and native-mode config ----------

TEST(pattern_parses_bytes_and_wildcards) {
    std::vector<int> p;
    CHECK(ParsePattern("48 8B 0D ? ?? 85", &p));
    CHECK(p.size() == 6 && p[0] == 0x48 && p[1] == 0x8B && p[3] == -1 && p[4] == -1 && p[5] == 0x85);
    CHECK(!ParsePattern("", &p));
    CHECK(!ParsePattern("? ?", &p));      // all wildcards
    CHECK(!ParsePattern("4 8B", &p));     // not two hex digits
    CHECK(!ParsePattern("ZZ 8B", &p));
}

TEST(pattern_finds_all_matches_with_wildcards_and_leading_wildcard) {
    const uint8_t data[] = {0x00, 0x48, 0x8B, 0x11, 0x90, 0x48, 0x8B, 0x22, 0x90, 0x48, 0x8B};
    std::vector<int> p;
    ParsePattern("48 8B ? 90", &p);
    auto hits = FindPattern(data, sizeof(data), p);
    CHECK(hits.size() == 2 && hits[0] == 1 && hits[1] == 5);
    ParsePattern("? 48 8B ? 90", &p);  // anchor is not the first byte
    hits = FindPattern(data, sizeof(data), p);
    CHECK(hits.size() == 2 && hits[0] == 0 && hits[1] == 4);
    ParsePattern("48 8B 33", &p);
    CHECK(FindPattern(data, sizeof(data), p).empty());
    ParsePattern("48 8B ? 90", &p);
    CHECK(FindPattern(data, sizeof(data), p, 1).size() == 1);  // maxHits
    CHECK(FindPattern(data, 3, p).empty());                    // pattern longer than data
}

TEST(rip_target_is_relative_to_instruction_end) {
    // lea rcx, [rip+0x10] at offset 0 (7 bytes) -> target = 7 + 0x10
    const uint8_t code[] = {0x48, 0x8D, 0x0D, 0x10, 0x00, 0x00, 0x00};
    CHECK(RipTarget(code, 3, 7) == code + 7 + 0x10);
    const uint8_t back[] = {0x48, 0x8D, 0x0D, 0xF9, 0xFF, 0xFF, 0xFF};  // -7 -> start of instruction
    CHECK(RipTarget(back, 3, 7) == back);
}

TEST(guid_parses_to_windows_memory_order) {
    uint8_t g[16];
    CHECK(ParseGuid(L"F570080D-4FAA-D04C-BCA9-97BD25D51B60", g));
    const uint8_t expect[16] = {0x0D, 0x08, 0x70, 0xF5, 0xAA, 0x4F, 0x4C, 0xD0,
                                0xBC, 0xA9, 0x97, 0xBD, 0x25, 0xD5, 0x1B, 0x60};
    CHECK(std::memcmp(g, expect, 16) == 0);
    uint8_t braces[16];
    CHECK(ParseGuid(L" {f570080d-4faa-d04c-bca9-97bd25d51b60} ", braces) && std::memcmp(braces, expect, 16) == 0);
    CHECK(!ParseGuid(L"F570080D4FAAD04CBCA997BD25D51B60", g));
    CHECK(!ParseGuid(L"F570080D-4FAA-D04C-BCA9-97BD25D51B6X", g));
}

TEST(item_list_parses_names_and_rejects_bad_ids) {
    std::vector<ItemId> items;
    CHECK(ParseItemList(L"F570080D-4FAA-D04C-BCA9-97BD25D51B60:Wild Meat, A54BDFD1-0866-9A4B-AA08-0AF11E1A6C96", &items));
    CHECK(items.size() == 2 && items[0].name == L"Wild Meat");
    CHECK(items[1].name == L"A54BDFD1-0866-9A4B-AA08-0AF11E1A6C96");  // no name: the id
    CHECK(!ParseItemList(L"not-a-guid:Meat", &items));
    CHECK(items.size() == 2);  // untouched on failure
}

TEST(default_meat_items_are_the_four_game_meats_cheapest_first) {
    auto items = DefaultMeatItems();
    CHECK(items.size() == 4);
    CHECK(items.size() == 4 && items[0].name == L"Wild Meat" && items[3].name == L"Rich Meat");
}

TEST(config_reads_game_mode_and_watches_food_and_cures) {
    std::vector<std::wstring> w;
    Config c = ParseConfig(L"[Game]\nMode = pointers\n[Food]\nWhite = 5A4CFD6B-DA47-724E-B368-85013707837B:Bird Meat\n", &w);
    CHECK(w.empty());
    CHECK(c.gameMode == GameMode::Pointers);
    CHECK(c.food.white.size() == 1 && c.meatItems[0].name == L"Bird Meat");
    Config d = ParseConfig(L"", nullptr);
    CHECK(d.gameMode == GameMode::Auto);
    // Every food item and every disease cure is watched once, food first.
    CHECK(d.meatItems.size() > 100 && d.meatItems.size() <= 256  /* kMaxNativeMeats */);
    CHECK(d.meatItems[0].name == L"Wild Meat");
    for (const Disease& dis : Diseases()) CHECK(IndexOfItem(d.meatItems, dis.cure.guid) >= 0);
    std::vector<std::wstring> w2;
    Config bad = ParseConfig(L"[Game]\nMode = turbo\nMeatItems = nope\n[Food]\nGreen = nope\n", &w2);
    CHECK(w2.size() == 3);  // bad mode, old MeatItems key, bad list
    CHECK(bad.gameMode == GameMode::Auto && bad.food.green.size() == d.food.green.size());
}

// ---------- food by hunger level ----------

TEST(cost_coefficient_scales_every_craft_in_whole_items) {
    CHECK_NEAR(ParseConfig(L"", nullptr).costCoefficient, 1.0, 1e-9);
    struct WatchAll : MeatInventory {
        std::vector<int> counts;
        int MeatTypes() const override { return (int)counts.size(); }
        std::optional<int> Count(int i) override { return counts[i]; }
        bool SetCount(int i, int v) override { counts[i] = v; return true; }
    } inv;
    auto counts = [&](double coef, double hunger, int recipe) {
        Config c = ParseConfig(L"[Crafting]\nCostCoefficient=" + std::to_wstring(coef) + L"\n", nullptr);
        inv.counts.assign(c.meatItems.size(), 0);
        std::wstring s;
        auto options = FoodOptions(c, hunger, inv);  // keep it alive while iterating its parts
        for (const auto& p : options[recipe].parts) s += std::to_wstring(p.count) + L";";
        return s;
    };
    CHECK(counts(2.0, 75, 2) == L"10;10;10;2;");  // Feast: 5 portions x 2, + purple 1 x 2
    CHECK(counts(1.5, 25, 1) == L"5;2;");       // 3 x 1.5 = 4.5 -> 5 (rounded, whole items), + blue
    CHECK(counts(1.5, 25, 0) == L"2;");         // 1 x 1.5 = 1.5 -> 2
    CHECK(counts(0.3, 25, 1) == L"1;1;");         // 3 x 0.3 = 0.9 -> 1
    CHECK(counts(0.0, 25, 2) == L"1;1;");         // 0 never makes a craft free: at least 1
    CHECK(counts(-3.0, 25, 2) == L"1;1;");
    Config c = ParseConfig(L"[Crafting]\nCostCoefficient=0.5\n", nullptr);
    auto shards = MedicineOptions(c, 1, 7, L"Metal Shards");  // medicine too: 50/100/200 x 0.5
    CHECK(shards[0].parts[0].count == 25 && shards[1].parts[0].count == 50 && shards[2].parts[0].count == 100);
    auto purple = MedicineOptions(c, 4, 7, L"X");              // 1/2/3 x 0.5 = 0.5/1/1.5 -> 1/1/2
    CHECK(purple[0].parts[0].count == 1 && purple[1].parts[0].count == 1 && purple[2].parts[0].count == 2);
}

// Hearty always asks for blue food, Feast always for purple; Small follows the bar only.
// Hunger and sickness tiers also make Aloy take more damage and cap her Concentration.
TEST(tiers_raise_damage_taken_and_cap_concentration) {
    Config c = ParseConfig(L"", nullptr);
    CHECK_NEAR(DebuffsFor(100, c).damageTaken, 1.0, 1e-9);
    CHECK_NEAR(DebuffsFor(100, c).concentration, 1.0, 1e-9);
    CHECK_NEAR(DebuffsFor(40, c).damageTaken, 1.10, 1e-9);
    CHECK_NEAR(DebuffsFor(40, c).concentration, 0.85, 1e-9);
    CHECK_NEAR(DebuffsFor(20, c).damageTaken, 1.25, 1e-9);
    CHECK_NEAR(DebuffsFor(5, c).damageTaken, 1.5, 1e-9);
    CHECK_NEAR(DebuffsFor(5, c).concentration, 0.40, 1e-9);
    DebuffState sick = SicknessDebuffs(95, true, c);
    CHECK_NEAR(sick.damageTaken, 1.5, 1e-9);
    CHECK_NEAR(sick.concentration, 0.40, 1e-9);
    CHECK_NEAR(SicknessDebuffs(40, true, c).damageTaken, 1.10, 1e-9);
    DebuffState w = WorstDebuffs(DebuffsFor(40, c), sick);
    CHECK_NEAR(w.damageTaken, 1.5, 1e-9);
    CHECK_NEAR(w.concentration, 0.40, 1e-9);
    Config e = ParseConfig(L"[Debuffs]\nHungryDamageTaken=2\nHungryConcentration=0.3\n[Sickness]\nMildDamageTaken=0.5\n", nullptr);
    CHECK_NEAR(DebuffsFor(40, e).damageTaken, 2.0, 1e-9);
    CHECK_NEAR(DebuffsFor(40, e).concentration, 0.3, 1e-9);
    CHECK_NEAR(SicknessDebuffs(40, true, e).damageTaken, 1.0, 1e-9);  // never below 1: no protection
}

// A hit takes "multiplier" times the health; the mod's own drops are not hits.
TEST(hits_take_extra_health_when_damage_taken_is_raised) {
    CHECK_NEAR(*ExtraDamageHealth(100, 80, 1.5, 0), 70.0, 1e-9);
    CHECK(!ExtraDamageHealth(100, 80, 1.0, 0));    // no penalty
    CHECK(!ExtraDamageHealth(80, 100, 1.5, 0));    // healing
    CHECK(!ExtraDamageHealth(100, 99.8, 1.5, 0));  // noise
    CHECK(!ExtraDamageHealth(100, 97, 1.5, 3));    // the mod's own drain or cap
    CHECK_NEAR(*ExtraDamageHealth(100, 90, 2.0, 3), 83.0, 1e-9);  // only the hit part is scaled
    CHECK(!ExtraDamageHealth(10, 0, 2.0, 0));      // dead: the game handles it
    CHECK_NEAR(*ExtraDamageHealth(10, 2, 3.0, 0), 1.0, 1e-9);  // never kills: down to 1 HP
}

TEST(bigger_rations_always_ask_for_better_food) {
    Config c = ParseConfig(L"", nullptr);
    struct WatchAll : MeatInventory {
        std::vector<int> counts;
        int MeatTypes() const override { return (int)counts.size(); }
        std::optional<int> Count(int i) override { return counts[i]; }
        bool SetCount(int i, int v) override { counts[i] = v; return true; }
    } inv;
    inv.counts.assign(c.meatItems.size(), 0);
    auto labels = [&](double hunger, int recipe) {
        std::wstring s;
        auto o = FoodOptions(c, hunger, inv);
        for (const auto& p : o[recipe].parts) s += p.label + L"x" + std::to_wstring(p.count) + L";";
        return s;
    };
    CHECK(labels(25, 0) == L"Wild Meatx1;");                         // Small: unchanged
    CHECK(labels(25, 1) == L"Wild Meatx3;Rich Meatx1;");             // Hearty: + blue
    CHECK(labels(25, 2) == L"Wild Meatx5;Fiberzestx1;");             // Feast: + purple
    CHECK(labels(75, 1) == L"Wild Meatx3;green meatx3;Rich Meatx3;"); // blue already there
    CHECK(labels(95, 2) == L"Fiberzestx5;");                         // purple already there
    Config off = ParseConfig(L"[RecipeHigh]\nAlwaysAsk=none\n[RecipeMid]\nAlwaysAsk=purple\nAlwaysAskCount=2\n", nullptr);
    c = off;
    CHECK(labels(25, 2) == L"Wild Meatx5;" && labels(25, 1) == L"Wild Meatx3;Fiberzestx2;");
}

TEST(food_ingredients_follow_hunger_level) {
    Config c = ParseConfig(L"", nullptr);
    struct WatchAll : MeatInventory {
        std::vector<int> counts;
        int MeatTypes() const override { return (int)counts.size(); }
        std::optional<int> Count(int i) override { return counts[i]; }
        bool SetCount(int i, int v) override { counts[i] = v; return true; }
    } inv;
    inv.counts.assign(c.meatItems.size(), 0);
    auto at = [&](const ItemId& id) { return IndexOfItem(c.meatItems, id.guid); };
    auto labels = [](const CraftOption& o) {
        std::wstring s;
        for (const auto& p : o.parts) s += p.label + L"x" + std::to_wstring(p.count) + L";";
        return s;
    };
    // Last 3 blocks: white meat only. Low = 1 portion, Mid = 3, High = 5.
    auto low = FoodOptions(c, 25, inv);
    CHECK(low.size() == 3 && labels(low[0]) == L"Wild Meatx1;" && labels(low[1]) == L"Wild Meatx3;Rich Meatx1;");
    CHECK(labels(FoodOptions(c, 45, inv)[0]) == L"Wild Meatx1;green meatx1;");
    CHECK(labels(FoodOptions(c, 75, inv)[2]) == L"Wild Meatx5;green meatx5;Rich Meatx5;Fiberzestx1;");
    CHECK(labels(FoodOptions(c, 95, inv)[0]) == L"Fiberzestx1;");  // last blocks: purple only

    // Any green meat counts; the first one you have is used.
    inv.counts[at(c.food.white[0])] = 2;
    inv.counts[at(c.food.green[3])] = 1;  // Southern Beast Haunch
    std::vector<int> take;
    int have = 0;
    CHECK(PlanCost(FoodOptions(c, 45, inv)[0], inv, &take, &have) && have == 1);
    CHECK(take[at(c.food.white[0])] == 1 && take[at(c.food.green[3])] == 1);
    CHECK(!PlanCost(FoodOptions(c, 45, inv)[1], inv, nullptr));  // Mid needs 3 of each
}

// ---------- sickness ----------

TEST(disease_table_has_every_tier_and_known_cures) {
    int perTier[5] = {};
    for (const Disease& d : Diseases()) {
        CHECK(d.tier >= 1 && d.tier <= 4);
        ++perTier[d.tier];
        uint8_t zero[16] = {};
        CHECK(std::memcmp(d.cure.guid, zero, 16) != 0);
    }
    CHECK(perTier[1] == 3 && perTier[2] == 46 && perTier[3] == 45 && perTier[4] == 54);
    CHECK(Diseases()[0].cure.name == L"Metal Shards");
    CHECK(FindDisease(L"Grazer Fever") >= 0 && Diseases()[FindDisease(L"Grazer Fever")].cure.name == L"Grazer Circulator");
}

TEST(disease_chance_grows_per_missing_hunger_block) {
    Config c = ParseConfig(L"", nullptr);
    CHECK_NEAR(DiseaseChance(c, 1, 100), 0.05, 1e-12);
    CHECK_NEAR(DiseaseChance(c, 4, 100), 0.01, 1e-12);
    CHECK_NEAR(DiseaseChance(c, 1, 85), 0.05 * 1.05, 1e-12);          // one block missing
    CHECK_NEAR(DiseaseChance(c, 1, 5), 0.05 * std::pow(1.05, 9), 1e-12);  // last block
    Config k = ParseConfig(L"[Sickness]\nChanceTier1 = 10\nHungerCoefficient = 2\n", nullptr);
    CHECK_NEAR(DiseaseChance(k, 1, 75), 0.10 * 4, 1e-12);
}

TEST(sickness_roll_countdown_runs_only_while_playing_and_reports_each_roll) {
    Config c = ParseConfig(L"[Sickness]\nRollEveryMinutes = 1\n", nullptr);
    SicknessModel m(c, [] { return 0.999; });  // every roll misses
    CHECK_NEAR(m.SecondsToNextRoll(), 60, 1e-9);
    m.Tick(20, true, 100);
    CHECK_NEAR(m.SecondsToNextRoll(), 40, 1e-9);
    m.Tick(500, false, 100);                   // game in the background or a menu: the timer waits
    CHECK_NEAR(m.SecondsToNextRoll(), 40, 1e-9);
    CHECK(!m.JustRolled());
    m.Tick(40, true, 100);
    CHECK(m.JustRolled() && !m.JustRolled());  // reported once
    CHECK(!m.Sick() && std::fabs(m.SecondsToNextRoll() - 60) < 1e-9);
}

TEST(sickness_rolls_every_five_minutes_rises_and_is_cured_by_medicine) {
    Config c = ParseConfig(L"[Crafting]\nFeedRatePerSecond = 0\n", nullptr);
    std::vector<double> rolls;
    size_t next = 0;
    SicknessModel m(c, [&] { return next < rolls.size() ? rolls[next++] : 0.999; });
    CHECK(m.Tick(299, true, 100) == -1 && !m.Sick());  // no roll before 5 minutes
    rolls = {0.5, 0.5, 0.5, 0.04, 0.0};  // tiers 4,3,2 miss; tier 1 hits; first disease of tier 1
    next = 0;
    int got = m.Tick(1.5, true, 100);
    CHECK(got == 0 && m.Sick() && m.Current()->cure.name == L"Metal Shards");
    CHECK_NEAR(m.Value(), 10, 1e-9);
    m.Tick(720, true, 100);                         // tier 1 fills in 2 h: 12 min = +10
    CHECK_NEAR(m.Value(), 20, 1e-9);
    m.Tick(720, false, 100);                        // paused: no change
    CHECK_NEAR(m.Value(), 20, 1e-9);
    m.Treat(45);
    m.Tick(0.01, true, 100);
    CHECK(!m.Sick() && m.JustCured() && !m.JustCured());
    m.Start(0, 99.9);
    m.Tick(10, true, 100);
    CHECK(m.IsFull());
    m.Set(L"Unknown disease", 50);
    CHECK(!m.Sick());
}

TEST(sickness_debuffs_and_worst_of_both_bars) {
    Config c = ParseConfig(L"", nullptr);
    CHECK(SicknessDebuffs(95, false, c).maxHealthFraction == 1.0);
    CHECK_NEAR(SicknessDebuffs(20, true, c).maxHealthFraction, 1.0, 1e-9);
    CHECK_NEAR(SicknessDebuffs(65, true, c).maxHealthFraction, 0.65, 1e-9);
    DebuffState crit = SicknessDebuffs(95, true, c);
    CHECK(crit.vignette && crit.drainPerMinute > 0);
    DebuffState w = WorstDebuffs(DebuffsFor(40, c), crit);
    CHECK_NEAR(w.maxHealthFraction, 0.40, 1e-9);
}

// Strong Dose always asks for a blue part (a tier 3 cure), Full Cure for a purple one
// (a tier 4 cure), unless the disease's own cure already is that good.
TEST(bigger_doses_always_ask_for_better_parts) {
    Config c = ParseConfig(L"", nullptr);
    auto tierOf = [&](int idx) {
        for (const Disease& d : Diseases())
            if (IndexOfItem(c.meatItems, d.cure.guid) == idx) return d.tier;
        return 0;
    };
    auto t1 = MedicineOptions(c, 1, 7, L"Metal Shards");
    CHECK(t1[0].parts.size() == 1);                                   // Light: cure only
    CHECK(t1[1].parts.size() == 2 && t1[1].parts[1].count == 1 && t1[1].parts[1].label == L"blue part");
    CHECK(!t1[1].parts[1].anyOf.empty() && tierOf(t1[1].parts[1].anyOf[0]) == 3);
    CHECK(t1[2].parts.size() == 2 && t1[2].parts[1].label == L"purple part" && tierOf(t1[2].parts[1].anyOf[0]) == 4);
    auto t3 = MedicineOptions(c, 3, 7, L"X");
    CHECK(t3[1].parts.size() == 1 && t3[2].parts.size() == 2);       // blue cure already
    auto t4 = MedicineOptions(c, 4, 7, L"X");
    CHECK(t4[1].parts.size() == 1 && t4[2].parts.size() == 1);       // purple cure already
    Config off = ParseConfig(L"[Medicine]\nMidAsksBlue=0\nHighAsksPurple=2\n", nullptr);
    auto o = MedicineOptions(off, 1, 7, L"X");
    CHECK(o[1].parts.size() == 1 && o[2].parts[1].count == 2);
}

TEST(medicine_doses_use_the_cure_and_get_better_when_bigger) {
    Config c = ParseConfig(L"", nullptr);
    auto shards = MedicineOptions(c, 1, 7, L"Metal Shards");
    CHECK(shards.size() == 3 && shards[0].medicine && shards[0].parts[0].count == 50 && shards[2].amount == 100);
    for (int t = 1; t <= 4; ++t) {
        auto o = MedicineOptions(c, t, 3, L"X");
        CHECK(o[0].parts[0].anyOf[0] == 3);
        for (int d = 1; d < 3; ++d)
            CHECK(o[d].amount / o[d].parts[0].count >= o[d - 1].amount / o[d - 1].parts[0].count);  // per cure item
    }
    CHECK(MedicineOptions(c, 2, -1, L"X").empty());  // cure not readable: no medicine
}

TEST(save_registry_keeps_sickness_per_save) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring path = std::wstring(tmp) + L"hunger_state_sick_test.ini";
    {
        SaveRegistry r(path);
        r.Record(L"save1.dat", SaveRegistry::State{70, 42.5, L"Grazer Fever"}, 1000);
        r.Record(L"save2.dat", 30, 2000);
        CHECK(r.Store());
    }
    SaveRegistry r(path);
    CHECK(r.Load());
    auto s1 = r.LookupState(L"save1.dat", 1000);
    CHECK(s1 && s1->hunger == 70 && std::fabs(s1->sickness - 42.5) < 1e-9 && s1->disease == L"Grazer Fever");
    auto s2 = r.LookupState(L"save2.dat", 2000);
    CHECK(s2 && s2->disease.empty() && s2->sickness == 0);
    DeleteFileW(path.c_str());
}

// ---------- which full save read is a real load ----------

TEST(load_menu_previews_while_playing_change_nothing) {
    LoadGate<std::wstring> g;
    double t = 0;
    CHECK(!g.Update(t, true));
    // Browsing the load menu in game: every highlighted save is read whole.
    g.OnFullRead(L"courtesysave0.dat", t += 1, true, true);
    g.OnFullRead(L"manualsave2.dat", t += 1, true, true);
    CHECK(!g.Update(t, true));
    // Back to playing: nothing is ever applied.
    for (int i = 0; i < 100; ++i) CHECK(!g.Update(t += 1, true));
    // A death much later is not a load of what was browsed.
    CHECK(!g.Update(t += 1, false));
    CHECK(!g.Update(t += 5, true));
}

TEST(loading_a_save_from_the_game_applies_the_last_highlighted_one) {
    LoadGate<std::wstring> g;
    double t = 0;
    g.Update(t, true);
    g.OnFullRead(L"courtesysave0.dat", t += 1, true, true);
    g.OnFullRead(L"manualsave2.dat", t += 1, true, true);  // highlighted, then chosen
    CHECK(!g.Update(t += 3, false));                       // loading screen
    CHECK(!g.Update(t += 10, false));
    auto load = g.Update(t += 1, true);                     // back in the game
    CHECK(load && *load == L"manualsave2.dat");
    CHECK(!g.Update(t += 1, true));                         // only once
}

TEST(loading_from_the_main_menu_applies_the_last_read_save) {
    LoadGate<std::wstring> g;
    double t = 0;
    CHECK(!g.Update(t, false));  // main menu: no player
    g.OnFullRead(L"autosave0.dat", t += 1, false, true);
    g.OnFullRead(L"quicksave1.dat", t += 1, false, true);
    CHECK(!g.Update(t += 20, false));
    auto load = g.Update(t += 1, true);
    CHECK(load && *load == L"quicksave1.dat");
}

TEST(old_preview_does_not_arm_a_later_loading_screen) {
    LoadGate<std::wstring> g;
    double t = 0;
    g.Update(t, true);
    g.OnFullRead(L"manualsave2.dat", t += 1, true, true);
    t += LoadGate<std::wstring>::kArmWindowSeconds + 1;
    CHECK(!g.Update(t, false));
    CHECK(!g.Update(t += 1, true));
}

TEST(without_a_way_to_tell_menus_every_full_read_applies_at_once) {
    LoadGate<std::wstring> g;
    g.OnFullRead(L"quicksave0.dat", 1, true, false);
    auto load = g.Update(1, true);
    CHECK(load && *load == L"quicksave0.dat");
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
