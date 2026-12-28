# Horizon Hunger — survival hunger and sickness for Horizon Forbidden West (PC)

A hunger bar for Aloy. It drains slowly while you play (one block every 40
minutes by default, 6 h 40 min from full to empty), you craft rations from
the food in your inventory to refill it, hunger makes you weaker, and an empty bar kills you. Now and then Aloy also
catches one of 148 diseases: a second bar fills up until you cure it with the
right machine part, or it kills her. Both bars are stored per save. A new game
starts hungry (20), so the hunt for food begins right away.

Horizon Hunger runs on [LarrysModLoader](https://github.com/larryAlmostDieStillAlive/LarrysModLoader),
so it works alongside other mods. Its files live in `mods\HungerMod\`.

![HUD preview](docs/hud_preview.png)

## Features

- **Segmented hunger bar** drawn in a style that fits the game's HUD: angled
  blocks, a diamond icon and condensed caps. It changes color as you get
  hungrier and pulses when you are starving.
- **Ration crafting** with one key (`F7`): **tap** to pick a recipe, **hold** to
  craft it. A ring fills like the game's own "hold to craft" prompts, and
  letting go early cancels without spending anything. While you hold, Aloy
  crouches, and she stands up when it is done (`CrouchWhileCrafting`).
- **Pain cramps:** Aloy flinches in pain when she catches a disease, each time
  the sickness bar turns purple or red, and when hunger reaches its last 3
  blocks, then every few minutes (more often the worse it gets, always with a
  pause between cramps). A cramp stands her up if she is crouching, so it
  breaks stealth, and Aloy groans with her own in-game pain line. Everything is
  in `[Cramps]`.
- **Hunger and sickness weaken Aloy:** each debuff tier also makes hits hurt more
  (x1.10 / x1.25 / x1.5) and caps her Concentration (85% / 65% / 40%):
  `DamageTaken` and `Concentration` in `[Debuffs]` and `[Sickness]`.
- **Pausing stops everything:** in the pause menu, map or inventory (game time
  frozen) the bars, the health drain and the cramps wait for you.

  | Recipe | Portions | Hunger | Per portion |
  |---|---|---|---|
  | Small Ration | 1 | +15 | 15 |
  | Hearty Ration | 3 | +55 | 18.3 |
  | Feast | 5 | +100 | 20 |

  Bigger recipes always give more hunger per portion. The mod warns in its log
  if an edited ini breaks that rule.
- **What a portion costs depends on how hungry you are** (`[Food]`):

  | Hunger | One portion |
  |---|---|
  | below 30 (last 3 blocks) | 1 Wild Meat |
  | 30 – 60 | 1 Wild Meat + 1 green meat (bird, mutton, fish, scorpion...) |
  | 60 – 90 | 1 Wild Meat + 1 green meat + 1 Rich Meat |
  | 90 and up | 1 Fiberzest only (the game's only purple food) |

  On top of that, a Hearty Ration always asks for 1 Rich Meat and a Feast for
  1 Fiberzest, if the portion doesn't already have it (`AlwaysAsk` in each
  `[Recipe*]`). The Small Ration only follows the bar.

  Medicine works the same way: the Strong Dose also asks for 1 blue part (any
  tier 3 cure) and the Full Cure for 1 purple part (any tier 4 cure)
  (`[Medicine] MidAsksBlue / HighAsksPurple`).

  The HUD shows the exact cost and how many rations you can afford.
  `[Crafting] CostCoefficient` multiplies what every ration and medicine dose
  asks for (rounded to whole items, never below 1).
- **Sickness** (`[Sickness]`): every 5 minutes of play there is a chance to catch
  a disease. With a full stomach it is 5% for an easy one (tier 1) down to 1%
  for the hardest (tier 4), and every missing hunger block multiplies the
  chance by 1.05. A sick Aloy gets a second bar that fills over 2 – 6 hours:

  | Tier | Diseases | Cure | Doses (Light / Strong / Full) |
  |---|---|---|---|
  | 1 | 3 | Metal Shards | 50 / 100 / 200 shards |
  | 2 | 46 | a green machine part (circulators...) | 1 / 2 / 4 |
  | 3 | 45 | a blue part (from machines and humans) | 1 / 2 / 4 |
  | 4 | 54 | a purple part (apex machines, endgame) | 1 / 2 / 3 |

  While sick, tapping the craft key also cycles the medicine doses. The HUD names
  the cure and where to get it. Sickness debuffs work like hunger ones, the
  worse of the two applies, and a full bar kills (you respawn still sick at 50).
  The full list is in [docs/SICKNESS-TABLE.md](docs/SICKNESS-TABLE.md).
- **Gradual feeding**, like healing: crafted food fills the bar at
  `FeedRatePerSecond`, and the incoming amount shows as a lighter preview.
- **Meat spent by the game** (cooking, crafting) also feeds you, but only in the
  last 3 blocks of the bar, and never past them (`GameMeatUseFeedsBelow`).
- **Debuffs by tier**:

  | Tier | Hunger | Health cap | Health drain | Screen |
  |---|---|---|---|---|
  | Hungry | < 50 | 85% | none | normal |
  | Very hungry | < 25 | 65% | none | normal |
  | Starving | < 10 | 40% | 2% of max per minute | red vignette |

  The drain never takes health below `DrainFloor`. Only an empty bar kills.
- **Death at 0**. In the last block health slides quickly down to 1 HP
  (`LastBlockSeconds`, 10 s from full health) and stays there; when the block
  runs out Aloy dies. After you respawn, hunger is set to at least `RespawnHunger`.
- **Hunger and sickness saved with the game**: every save file gets its own
  values in `HungerMod_state.ini`. The game's saves are never modified.
- **Everything is configurable** in `HungerMod.ini`. Press `F8` in game to
  reload it.

## Install

1. Extract the Horizon Hunger zip **into the game folder** (next to
   `HorizonForbiddenWest.exe`). It makes a `HorizonHunger-v<version>` folder;
   run `install.bat` inside it. The mod goes into `mods\HungerMod\`. You can
   delete the extracted folder afterwards.
2. That is all you need: the zip carries
   [LarrysModLoader](https://github.com/larryAlmostDieStillAlive/LarrysModLoader)
   too, and the installer sets it up when the game does not have it yet. If it
   is already installed (another mod brought it), it is kept as it is.
3. Set the game to **Borderless** or **Windowed** display mode. The HUD is an
   overlay window and cannot appear over exclusive fullscreen.
4. Play. There is nothing to set up: the mod finds Aloy's health and your meat
   by itself. Check `mods\HungerMod\HungerMod.log` for the line
   `Game access: native (...)` to confirm.

**Updating from 1.x:** run this version's `install.bat`. It replaces the old
`winmm.dll` with LarrysModLoader and moves your `HungerMod.ini` and saved
hunger into `mods\HungerMod\`, so nothing is lost.

To uninstall, run `uninstall.bat`. Your ini and hunger state are kept unless you
run `uninstall.ps1 -All`. LarrysModLoader and other mods are not touched.

## Automatic game access (default)

With `[Game] Mode = auto` the mod finds the game's own functions by their code
bytes when it starts:

- **Health** is read and lowered through the game's own `GetHealth`,
  `GetMaxHealth` and `SetHealth` functions, so death works the normal way.
- **Meat** (Wild, Bird, Desert Reptile and Rich Meat by default, see
  `[Game] MeatItems`) is read from Aloy's inventory and removed with the game's
  own `RemoveItem`, which also shows the usual "-3 Wild Meat" notice.
- All of this runs as a game job under the game's own entity lock. A bad read
  is caught and logged instead of crashing.
- Hunger pauses while no character is loaded (main menu, loading screens), and
  waits `[Hunger] StartDelaySeconds` (15 s) of play after a load before it drops.

The exact byte patterns were verified on game versions **1.0.37.0** and **1.5.80.0**
(Patch 1.5, the final update). For other
versions each function has fallbacks, tried in order:

1. the exact pattern (the same one matches 1.0.37.0 and 1.5.80.0);
2. the **script export name** the game registers next to the function
   (`Entity_ExportedGetHealth`, ...): names survive recompiles;
3. a **short pattern**, accepted only when the function's first bytes have the
   expected shape.

Only the player and health functions are required. If `RemoveItem` is missing,
crafting lowers the meat stack directly; if the game's job system is missing,
the work runs on the mod's thread under the entity lock. The log and the F9
panel say which method found each function. Only if the player or health
functions cannot be found at all does the mod fall back to pointer mode below.
Hunger, HUD and saves keep working either way.

## Pointer mode (fallback only)

Only needed if the log says `this game version does not match`. You find the
addresses once with [Cheat Engine](https://www.cheatengine.org/) and write them
in `HungerMod.ini`. Without them the bar still works, but nothing can kill you,
weaken you or spend meat.

1. **Health.** Attach Cheat Engine to `HorizonForbiddenWest.exe`. Search
   *Unknown initial value* as *Float*, take damage, search *Decreased value*,
   heal, search *Increased value*. Repeat until a few addresses remain.
2. **Make it survive restarts.** Right-click the address and choose *Pointer
   scan for this address*. Restart the game, load the same save, find health
   again, and *Rescan memory* with the new address. Pick a short path that
   still works.
3. Copy it into the ini exactly as Cheat Engine shows it. All numbers are hex:

   ```ini
   [Game]
   Health = HorizonForbiddenWest.exe+0812ABC0 -> 10 -> 88 -> 1C4
   HealthType = float
   ```

4. **Meat.** Do the same with your meat count (*4 Bytes*, value = how many you
   have; pick some up or sell some to change it) and put it in `[Meat1] Count`.
   Each meat item gets its own `[MeatN]` section.
5. Set `[Keys] Debug = F9` and press **F9** in game. The debug panel shows the values the mod reads. If a
   line says `(unreadable)`, the path is wrong for the current session.

## Controls

| Key | Action |
|---|---|
| `F7` tap | Select the next ration (and, while sick, medicine dose) |
| `F7` hold | Craft it |
| `F8` | Reload `HungerMod.ini` |
| `[Keys] Debug` | Debug panel (game access, health, meat, save events). Off by default: set a key such as `F9` |

Every debug tool is off by default; the `[Debug]` section of the ini explains
how to turn each one on.

**Gamepad:** `LB+X` (PlayStation `L1+Square`) held together by default. `[Crafting] Gamepad` takes a
button or a combo held together, e.g. `LB+DPadDown` (Xbox names) or `L1+DPadDown` (PlayStation names); the ini lists
every button. It works with XInput pads, and with PlayStation pads through
Steam Input. Tap and hold work exactly like the key.

The HUD shows the selected ration and its controls as key / button glyphs under
the bar (`[Hud] ShowControls`, on by default); it fades with the rest of the HUD.

Hunger duration is `[Hunger] SecondsToEmpty` (24000 = 6 h 40 min, one block every
40 min). Old ini files with `HoursToEmpty` still work.

## Files in mods\HungerMod\

| File | What it is |
|---|---|
| `HungerMod.dll` | The mod, loaded by LarrysModLoader |
| `HungerMod.ini` | Settings |
| `HungerMod_state.ini` | Hunger and sickness per save file (delete it to reset) |
| `HungerMod.log` | Log of the last session. Read it first when something does not work |

## How it works

- **Loading:** LarrysModLoader (the game's `winmm.dll`) loads
  `mods\HungerMod\HungerMod.dll` when the game starts, and the mod starts on its
  own thread.
- **Saves:** a folder watcher records hunger whenever a `*.dat` save is written.
  File API hooks (MinHook) detect when the game reads most of a save, which
  means it is loading that save. Game 1.5 reads a save in 256 KB pieces, one
  open each; pieces read within 2 s of each other add up, and 90% of the file
  counts as a load. Reading only part of a file, as the save list does
  (~96 KB per file), is ignored. Game 1.5 also reads a whole save each time it is
  highlighted in the load menu, even while you play: such a read is applied only
  when a loading screen follows (the player disappears and comes back), and the
  last highlighted save wins. Each record is checked against the save's write time, so a
  save rewritten without the mod falls back to `StartHunger`.
- **HUD:** Direct2D draws into a click-through layered window that sits above
  the game window. It does not hook the swap chain, so it does not conflict
  with DLSS, FSR or frame generation.

### Known limitations

- Needs Borderless or Windowed mode.
- A game update may change the code patterns; the mod then falls back to
  pointer mode until it is updated.
- Hunger keeps draining in the pause menu (alt-tab, the main menu and loading
  screens pause it).
- Selling or dropping meat counts as "meat used by the game" and feeds you a
  little. Set `FeedOnGameMeatUse = false` if you mind.
- Medicine needs automatic game access (the pointer fallback only knows meat).
- Item IDs were checked on game versions 1.0.37.0 and 1.5.80.0. Metal Shards as a cure has
  not been tested in game yet.

## Building

You need Visual Studio 2022 or its Build Tools, with the C++ workload. CMake
comes with them.

```powershell
.\build.ps1      # configure, build (Release x64) and run all tests
.\package.ps1    # build + test + dist\HorizonHunger-v<version>.zip
```

Tests:

- `hunger_tests`: config parsing, hunger model, recipes, food by hunger level,
  crafting, the disease table, sickness and the save registry.
- `save_monitor_tests`: real file APIs through the hooks.
- `native_tests`: the game-job logic against fake engine structures with the
  real layout, and the signatures against the real `HorizonForbiddenWest.exe`
  when it sits next to the repo or the `HFW_EXE` environment variable points
  to it (otherwise that case is skipped).
- `e2e_fake_game`: a fake `HorizonForbiddenWest.exe` loads the real
  `mods\HungerMod\HungerMod.dll` and checks the health cap, death, meat
  detection, save recording and that its files stay in its own folder.

`hud_preview.exe out.png` renders the HUD states to an image.

## Credits

[MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (see
`THIRD_PARTY_NOTICES.md`). Engine structure offsets and item IDs come from the
public research in [hfw-gameplay-tweaks](https://github.com/nukem9/hfw-gameplay-tweaks)
by Nukem (only the facts: offsets and item name → ID pairs; no code reused).
Item names and sources were checked against the
[Game8 wiki](https://game8.co/games/Horizon-Forbidden-West/archives/368714). Not affiliated with Guerrilla Games or Sony
Interactive Entertainment.

## License

Copyright 2026 larryAlmostDieStillAlive. Licensed under the
[Apache License, Version 2.0](LICENSE): you may use, change and share this code,
keeping the copyright and license notices (see `NOTICE`). Contributions are
accepted under the same license.
