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
4. Set up the pointers below.

To uninstall, run `uninstall.bat`. Your ini and hunger state are kept unless you
run `uninstall.ps1 -All`.

## Setting up the pointers (required for death, debuffs and crafting)

The game has no modding API, so the mod reads Aloy's health and your meat counts
directly from memory. You find their addresses once with
[Cheat Engine](https://www.cheatengine.org/) and write them in `HungerMod.ini`.
Without them the bar still works, but nothing can kill you, weaken you or spend
meat.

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
| `F9` | Debug panel (pointer values, save events) |

## Files in the game folder

| File | What it is |
|---|---|
| `winmm.dll` | The mod (a proxy that forwards everything to `winmm_orig.dll`) |
| `winmm_orig.dll` | Copy of Windows' `winmm.dll` |
| `HungerMod.ini` | Settings and pointers |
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
- Pointer paths can break after a game update. Find them again with Cheat Engine.
- Hunger keeps draining in the pause menu (only alt-tab pauses it).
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
- `e2e_fake_game`: a fake `HorizonForbiddenWest.exe` loads the real proxy and
  checks the health cap, death, meat detection and save recording.

`hud_preview.exe out.png` renders the HUD states to an image.

## Credits

[MinHook](https://github.com/TsudaKageyu/minhook) by Tsuda Kageyu (see
`THIRD_PARTY_NOTICES.md`). Not affiliated with Guerrilla Games or Sony
Interactive Entertainment.
