# HungerMod — survival hunger for Horizon Forbidden West (PC)

A hunger bar for Aloy. It drains slowly while you play (5 hours from full to
empty by default), you craft rations from the meat in your inventory to refill
it, hunger makes you weaker, and an empty bar kills you. The bar's value is
stored per save, so loading a save brings back the hunger you had.

![HUD preview](docs/hud_preview.png)

## Features

- **Segmented hunger bar** drawn in a style that fits the game's HUD: angled
  blocks, a diamond icon and condensed caps. It changes color as you get
  hungrier and pulses when you are starving.
- **Ration crafting** with one key (`F7`): **tap** to pick a recipe, **hold** to
  craft it. A ring fills like the game's own "hold to craft" prompts, and
  letting go early cancels without spending meat.

  | Recipe | Meat | Hunger | Per meat |
  |---|---|---|---|
  | Small Ration | 1 | +15 | 15 |
  | Hearty Ration | 3 | +55 | 18.3 |
  | Feast | 5 | +100 | 20 |

  Bigger recipes always give more hunger per meat. The mod warns in its log if
  an edited ini breaks that rule.
- **Gradual feeding**, like healing: crafted food fills the bar at
  `FeedRatePerSecond`, and the incoming amount shows as a lighter preview.
- **Meat spent by the game** (cooking, crafting) also feeds you.
- **Debuffs by tier**:

  | Tier | Hunger | Health cap | Health drain | Screen |
  |---|---|---|---|---|
  | Hungry | < 50 | 85% | none | normal |
  | Very hungry | < 25 | 65% | none | normal |
  | Starving | < 10 | 40% | 2% of max per minute | red vignette |

  The drain never takes health below `DrainFloor`. Only an empty bar kills.
- **Death at 0**. After you respawn, hunger is set to at least `RespawnHunger`.
- **Hunger saved with the game**: every save file gets its own hunger value in
  `HungerMod_state.ini`. The game's saves are never modified.
- **Everything is configurable** in `HungerMod.ini`. Press `F8` in game to
  reload it.

## Install

1. Download the release zip and extract it **into the game folder** (next to
   `HorizonForbiddenWest.exe`).
2. Run `install.bat`. It copies Windows' own 64-bit `winmm.dll` as
   `winmm_orig.dll` and puts the mod's `winmm.dll` next to the game.
3. Set the game to **Borderless** or **Windowed** display mode. The HUD is an
   overlay window and cannot appear over exclusive fullscreen.
4. Play. There is nothing to set up: the mod finds Aloy's health and your meat
   by itself. Check `HungerMod.log` for the line
   `Game access: native (...)` to confirm.

To uninstall, run `uninstall.bat`. Your ini and hunger state are kept unless you
run `uninstall.ps1 -All`.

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

The exact byte patterns were verified on game version **1.0.37.0**. For other
versions each function has fallbacks, tried in order:

1. the exact pattern of 1.0.37.0;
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
5. Press **F9** in game. The debug panel shows the values the mod reads. If a
   line says `(unreadable)`, the path is wrong for the current session.

A step-by-step guide in Spanish is in [docs/GUIDE-ES.md](docs/GUIDE-ES.md).

## Controls

| Key | Action |
|---|---|
| `F7` tap | Select the next ration recipe |
| `F7` hold | Craft the selected recipe |
| `F8` | Reload `HungerMod.ini` |
| `F9` | Debug panel (game access, health, meat, save events) |

**Gamepad:** set `[Crafting] Gamepad` to a button combo held together, e.g.
`LB+DPadDown` (Xbox names) or `L1+DPadDown` (PlayStation names); the ini lists
every button. It works with XInput pads, and with PlayStation pads through
Steam Input. Tap and hold work exactly like the key.

The HUD shows the selected ration and its controls as key / button glyphs under
the bar (`[Hud] ShowControls`, on by default); it fades with the rest of the HUD.

Hunger duration is `[Hunger] SecondsToEmpty` (18000 = 5 h). Old ini files with
`HoursToEmpty` still work.

## Files in the game folder

| File | What it is |
|---|---|
| `winmm.dll` | The mod (a proxy that forwards everything to `winmm_orig.dll`) |
| `winmm_orig.dll` | Copy of Windows' `winmm.dll` |
| `HungerMod.ini` | Settings |
| `HungerMod_state.ini` | Hunger per save file (delete it to reset) |
| `HungerMod.log` | Log of the last session. Read it first when something does not work |

## How it works

- **Loading:** the game imports `WINMM.dll`, so a `winmm.dll` placed next to the
  exe is loaded first. Every winmm function is forwarded to the real one, and
  the mod starts on its own thread.
- **Saves:** a folder watcher records hunger whenever a `*.dat` save is written.
  File API hooks (MinHook) detect when the game reads most of a save, which
  means it is loading that save. Reading only part of a file, as the save list
  does, is ignored. Each record is checked against the save's write time, so a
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
- There is no eating animation. The engine offers no way to trigger one from a mod.

## Building

You need Visual Studio 2022 or its Build Tools, with the C++ workload. CMake
comes with them.

```powershell
.\build.ps1      # configure, build (Release x64) and run all tests
.\package.ps1    # build + test + dist\HungerMod-v<version>.zip
```

Tests:

- `hunger_tests`: config parsing, hunger model, recipes, crafting and the save
  registry.
- `save_monitor_tests`: real file APIs through the hooks.
- `native_tests`: the game-job logic against fake engine structures with the
  real layout, and the signatures against the real `HorizonForbiddenWest.exe`
  when it sits next to the repo (otherwise that case is skipped).
- `e2e_fake_game`: a fake `HorizonForbiddenWest.exe` loads the real proxy and
  checks the health cap, death, meat detection and save recording.

`hud_preview.exe out.png` renders the HUD states to an image.

## Credits

[MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (see
`THIRD_PARTY_NOTICES.md`). Engine structure offsets and item IDs come from the
public research in [hfw-gameplay-tweaks](https://github.com/nukem9/hfw-gameplay-tweaks)
by Nukem (no code reused). Not affiliated with Guerrilla Games or Sony
Interactive Entertainment.
