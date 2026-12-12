# Yoobe Menu

**A mod menu for GTA VI on PC: a port of the Leonida v0.6 menu, with a free mod shop, a vehicle spawner, a drift
mode and a menu that reacts to the game.**

Yoobe Menu runs on **GTA VI, Xbox Series build 1.0.2.1, on Windows under [darner](#requirements)**. It is a darner
mod: a small loader (`yoobe.dll`) and a core (`yoobe\yoobe-core.dll`) that reloads by itself while the game runs.
The menu is drawn as its own window over the game and works with keyboard and controller.

> **Status: work in progress.** The current build is in daily use by its author but many in-game checks are still
> open (`docs/in-game-checks.md`). Offline, single player only. Keep `loader.log` when you report a problem.

## What it does

The menu has all 20 of Leonida v0.6's root menus, in Leonida's order and with its labels. About 9,500 of its
10,228 rows work on PC; the rest are shown greyed with the reason (" (not available on PC yet)"). Highlights:

- **Free mod shop** (Vehicle Menu > Customize, Paint): sit in any car, anywhere, and change parts, upgrades, paint,
  wheels and liveries for free.
  - **Shops for this car** lists every in-game mod shop that services the car you are in, its specialist shop first,
    each with its own **Max upgrades**. Each shop page also shows the standard parts every shop sells (all
    transmission and engine levels).
  - **All parts** shows every part the car can take, with the shops that sell it; **Parts no shop sells** shows the rest.
  - **Stock** and **Reset to stock** take a part off with the game's own remove, then check the car and fall back
    if a part stays on.
  - Named slots include the material and colour slots (hood, bumpers, mirrors, roof, spoiler, trim, exhaust colour,
    customizable liveries).
- **Spawn Vehicle**: all 327 vehicles in 24 classes, spawn inside or beside, delete previous / last, clone, saved car.
- **Drift mode** (Vehicle Menu > Drift): throttle-steered slides with presets (Beginner, Street, Pro, Custom),
  angle, counter-steer assist, grip balance, steering lock and power sliders.
- **Live menu look**: a sunset theme that changes with the game: storm clouds, rain and lightning; a cooler look in
  rain and fog; neon at night; police lights round the border when wanted; a red pulse on low health. Effects stay
  behind the text. A Classic look and a no-motion setting are in Settings; flashing is off by default.
- **Player**: god mode, bullet-, fire-, explosion- and stagger-proof, no clip, fast health regeneration and more.
- **Police**: clear wanted level and heat, suspect stars (with lock).
- **Teleport**: Leonida's places, strip clubs, nightclubs and secrets (over 2,000 locations).
- **Soft swap**: change Lucia's look to another model while the story keeps working (experimental).
- **Saved settings**, translations and community XML files, in the same formats as Leonida.
- A **build number** in the menu's corner (`v0.1.<build> · <commit>`) so you always know which version runs.

The full list, per menu, with what works and why the rest is greyed: `docs/leonida-features.md`.

## Requirements

- GTA VI, Xbox Series build **1.0.2.1**, running on PC under **darner**. Any other build is refused before anything
  is changed (`loader.log` says so).
- darner set to windowed or borderless (the menu is an overlay window).

## Install

1. Close the game.
2. Extract the release zip into `%LOCALAPPDATA%\darner\mods\` (the `mods` folder itself). You get
   `mods\yoobe.dll` and `mods\yoobe\yoobe-core.dll`.
3. Start the game. `mods\yoobe\loader.log` should say `version gate: GTA VI 1.0.2.1 is supported` and
   `menu: overlay ready`.

Never put `yoobe-core.dll` directly in `mods\`. To update, replace `mods\yoobe\yoobe-core.dll`; it reloads within a
few seconds, even with the game running. Uninstall: delete `mods\yoobe.dll` and `mods\yoobe\`.

## Keys

| | Keyboard | Controller |
|---|---|---|
| Open / close | **F7** | hold **R3**, press **D-pad Right** |
| Move | Up / Down | D-pad Up / Down |
| Change a value | Left / Right | D-pad Left / Right |
| Select | Enter | A |
| Back | Backspace | B |

Keys can be changed in `mods\yoobe\settings.txt` (see the user guide).

## Works alongside Worldsmith

Yoobe Menu and Worldsmith can be loaded together, in either order: hooks chain, keys don't clash (Worldsmith uses
F8 / F6 / F5 and RB combos), and each keeps its own files. Yoobe Menu does not need Worldsmith.

## Safety

- Never writes the game's save files; no network connections; offline single player only.
- Finds everything by unique byte signatures, never fixed addresses. If one isn't found, only the rows that need it
  are greyed and `loader.log` says `missed <name>`.
- Game data is written in two documented places only (Soft swap, paint respray), each by compare-and-swap and put
  back on unload. Details: `docs/security-review.md`.

## Build from source

Requires Visual Studio Build Tools 2022 (MSVC, CMake, Ninja). From the repo root run `build.cmd` (from Git Bash:
`cmd //c ".\build.cmd"`): it configures, builds and runs the test suite (about 1,250 tests). Then
`tools\package-release.cmd` writes `dist\yoobe-menu-<version>.zip` and the source zip.

The build number is the number of commits in the repository you build from, so a build from this repository counts
from its own history.

## Documentation

- `docs/user-guide.md`: full user guide (install details, settings, files, live theme, Soft swap, per-menu status).
- `docs/leonida-features.md`: every menu row and its PC status.
- `docs/in-game-checks.md`: what still has to be checked in the game.
- `docs/mod-shop-map.md`, `docs/mod-shop-shops-map.md`: how the free mod shop works.

## Credits

- **Leonida** v0.6, the GTA VI mod menu this is a port of, by **AlexZero / goodfeelings**.
- **worldsmith by worldsmithh**: the darner integration, script-thread bridge, mod shop functions and more are built
  on its work (GPL-3.0-or-later; its notice is in `NOTICES/worldsmith-NOTICE.md`).
- **vicehook** (Ethan Aldrich), **Kerosene** (ACDevkit and contributors) and **gta6master** (contributors), MIT:
  vehicle spawn methods (`NOTICES/`).
- GTA VI NativeDB from **ScriptHook VI** (CC BY 4.0).

Full details: `CREDITS.md`.

## License

GPL-3.0-or-later (see `LICENSE`). GTA VI is a trademark of Take-Two Interactive; this project is not affiliated with
or endorsed by Rockstar Games or Take-Two. No game files are included.
