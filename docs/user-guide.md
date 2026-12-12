# Yoobe Menu: user guide (full details)

**Yoobe Menu, a PC port of the Leonida v0.6 mod menu by AlexZero / goodfeelings.** The **Leonida** v0.6 GTA VI mod
menu was first made for the PS5 by **AlexZero / goodfeelings**; this is its port to the PC as a darner mod. The darner integration (mod loading, finding the game, the script-thread native bridge, input and the
overlay window) follows **worldsmith by worldsmithh**, whose notice is kept in `NOTICES/worldsmith-NOTICE.md`. See `CREDITS.md`
and the in-menu Settings Menu > Credits page.

Credits: GTA VI NativeDB from ScriptHook VI (https://github.com/modpapi/scripthook-vi), licensed under CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/). Changed: a selection of entries was used.

The vehicle spawn (Spawn Vehicle) uses the create block and the rule of releasing a task only when it is done from **vicehook** by Ethan Aldrich (MIT, `NOTICES/vicehook-LICENSE.txt`); its order of streaming the model first, seating, then deleting from **Kerosene** by ACDevkit and the Kerosene contributors (MIT, `NOTICES/kerosene-LICENSE.txt`); the identity of Leonida's vehicle tables and the names cross-check from **gta6master** by the gta6master contributors (MIT, `NOTICES/gta6master-LICENSE.txt`); and the task machinery from **worldsmith by worldsmithh**. See `CREDITS.md`.

Licensed **GPL-3.0-or-later** (see `LICENSE`). The source of a release is `yoobe-menu-<version>-src.zip`, made next
to the binary zip (`yoobe-menu-<version>.zip`).

**Status: not yet tested in the game.** Every in-game check in `docs/in-game-checks.md` is still pending. Expect
problems, and keep `loader.log` when you report one.

## Supported game build

Only **GTA VI, Xbox Series build 1.0.2.1, running on the PC under darner**. The core identifies the game image
(darner's `darner-image-*.dll` module) by its image size and its PDB GUID and age, and finds everything it hooks or
calls by unique byte signatures: there are no fixed addresses.

Any other build is refused before anything is changed. `loader.log` then shows:

```
module darner-image-....dll does not match a known build
GTA VI unknown is not supported, nothing was changed
```

If no game image appears within 2 minutes of the mod loading, the log says `waiting for the game image` and then the
same `not supported` line. If the build matches but a signature does not, the log has
`missed <name>: signature not found or not unique` and only what depends on it is switched off; without the script
bridge (`native bridge unavailable: ...`) the menu is not started.

## Install

1. Install darner and make sure the game runs under it.
2. Close the game.
3. Extract the whole zip into `%LOCALAPPDATA%\darner\mods\` (the `mods` folder itself, not a new folder inside
   it). You then have `...\darner\mods\yoobe.dll` and `...\darner\mods\yoobe\yoobe-core.dll`. The zip's
   `README.md`, `LICENSE` and `CREDITS.md` land next to `yoobe.dll`; they are harmless there (darner only loads
   DLLs) and can be deleted. Copying by hand works too: `yoobe.dll` into `mods\`, and the zip's `yoobe` folder
   into `mods\` (not into `mods\yoobe\`, which would give `mods\yoobe\yoobe\yoobe-core.dll`: the loader
   would find no core and the mod would do nothing).
4. Start the game. `%LOCALAPPDATA%\darner\mods\yoobe\loader.log` should show `version gate: GTA VI 1.0.2.1 is
   supported`, `script bridge: hooked ...` and `menu: overlay ready ...`.

**Never put `yoobe-core.dll` in the `mods` folder itself.** darner loads every DLL it finds there as a mod, so the
core would be loaded a second time, outside the loader's control. `yoobe.dll` is the small loader: it loads a copy
of the core from `mods\yoobe\` (the copy goes to `%TEMP%\yoobe-live\`), starts it, and stops it cleanly before
it is replaced. Replacing `mods\yoobe\yoobe-core.dll` while the game runs reloads the core within a few seconds.

**Updating from the Leonida-named build** (`mods\leonida.dll` and `mods\leonida\`): install as above, then rename
`mods\leonida.dll` to `mods\leonida.dll.old` (darner loads only `.dll` files; `tools\install-dev.cmd` does this
for you and never deletes it). At its next start the loader copies, file by file, `settings.txt` and every file under
`config\`, `lang\` and `xml\` from `mods\leonida\` into `mods\yoobe\`, each only if `mods\yoobe\` does not
have it yet (it never overwrites a file), and logs each file it copied and the total in `mods\yoobe\loader.log`. A
`config.json` or `language.json` at the root of `mods\leonida\` (the layout up to v0.5b) is copied too and moved
into `config\` / `lang\` by the menu. Each file is written under a temporary name and then renamed, so a copy cut
short is finished at the next start. It never changes or deletes `mods\leonida\`: delete that folder yourself once
the menu has your settings. If `mods\leonida.dll` is still there, only one of the two loaders runs the menu; when the
old one wins, `mods\yoobe\loader.log` says that `mods\leonida.dll` must be renamed or removed. If the old loader
has no core (`mods\leonida\leonida-core.dll` is gone), it cannot show a menu, so Yoobe Menu runs anyway.

The menu is a window drawn over the game, so darner should present windowed or borderless (exclusive fullscreen is
not verified).

## Uninstall

Close the game, then delete `%LOCALAPPDATA%\darner\mods\yoobe.dll` and the folder
`%LOCALAPPDATA%\darner\mods\yoobe\` (keep its `settings.txt` and its `config`, `lang` and `xml` folders if you
want your key bindings, settings and files back later). `%TEMP%\yoobe-live\` only holds copies of the core and can be deleted too.
A build from before the rename used `mods\leonida.dll`, `mods\leonida\` and `%TEMP%\leonida-live\`: delete those too.

## Keys

| | Keyboard (default) | Controller |
|---|---|---|
| Open / close the menu | **F7** | hold **R3** (right stick click) and press **D-pad Right** |
| Move up / down | Up / Down arrow | D-pad Up / Down |
| Change a value (sliders, lists) | Left / Right arrow | D-pad Left / Right |
| Select (toggle, run, open a page) | Enter | A |
| Back one page | Backspace | B |

Up, Down, Left and Right repeat when held (after 300 ms, then every 100 ms). The open key closes the menu from any
page; Back on the first page does nothing. While R3 is held, D-pad Right belongs to the open chord and does not
change values; D-pad Up, Down and Left still navigate.
The controller is read with XInput (the first connected pad). Keys only count while the game window is in front.

The menu is shown only while the game window is in front and not minimised, and not during a cutscene, a screen
fade or a character switch (asked of the game ten times a second). While it is shown, its navigation keys are kept
from the game, and the game's menu, phone and jump controls are disabled each frame.

The keys can be changed in `mods\yoobe\settings.txt`, one `name=value` per line, values in hex:
`key_open`, `key_up`, `key_down`, `key_left`, `key_right`, `key_select`, `key_back` take a Windows virtual-key code
(1 to FE, for example `key_open=76` is F7), and `pad_hold` / `pad_press` take an XInput button mask (defaults `80`
= R3 and `8` = D-pad Right). F5, F6, F8, F11 and F12 are refused (Worldsmith uses them). A line that is wrong is
reported in `loader.log` and the default is kept. The file is optional (at most 64 KB).

## Files and logs

Everything lives in `%LOCALAPPDATA%\darner\mods\yoobe\` (the PC place of the PS5's `/data/leonida/`):

- `loader.log`: the log, of both the loader (lines starting `loader: `) and the core. There is no separate
  `menu.log` on the PC: the menu's lines (`menu: ...`, `input: ...`, `config: ...`, `xml: ...`) are in `loader.log`.
- `spawn-journal.txt`: a record of spawns in progress, used to spot a model that crashed the game.
- `settings.txt`: the PC-only key bindings (above).
- `config\config.json`: saved settings, as Leonida's CONFIG.md describes (same keys and format). Settings Menu >
  Save settings writes every setting row; Load saved settings applies the file; Delete saved settings writes `{}`
  (after a `.old` backup, keeping the `menu*` theme keys); Load on start applies it about 10 s after the menu
  starts, guarded by `config\config.applying` (a game that closed within 60 s of that load does not load it
  again; a hot reload of the core is not counted as a close). Nothing is saved or applied by itself. Keys the
  port does not know are kept. A file at the old place (`mods\yoobe\config.json`) is moved into `config\`.
  The menu's default look is the Yoobe "Sunset" look: a pink-to-orange header band, a deep plum panel, a
  sunset-gradient selected row, switches and sliders. The `menu*` theme keys still work, each over its own part:
  `menuHeaderColour` makes the header band that one colour, `menuHighlightColour` the accent (selected row,
  switches, sliders, header line), `menuPanelColour` and `menuTextColour` the panel and the text; `menuTitle`
  (default `Yoobe Menu`), `menuOpacity`, `menuCorner`, `menuMargin` and `menuRows` are as before. A colour key wins
  over the live theme too, for its own part.
  **The live theme** (Settings Menu, port-only rows, saved by Save settings and kept by Delete saved settings like the
  theme keys):
  - **Menu theme**: `Live` (the default: the look follows the game), `Sunset` (fixed) or `Classic` (the earlier
    blue look). Key `menuTheme`: 0, 1 or 2.
  - **Theme effects**: `Full`, `Subtle` (weaker, slower) or `Off` (the mood's colours, no motion). Key
    `menuThemeEffects`: 0, 1 or 2.
  - **Flashing effects**: off by default. Off, a lightning bolt fades in and out softly with no flicker and the police
    lights fade slowly between red and blue; on, a bolt strikes and re-strikes on the same path and the police lights
    alternate (at most 2.5 times a second). Key `menuFlashingEffects`: `true` / `false`.

  With Live, the menu takes a mood from the game, about 4 times a second and only while the menu is shown, by
  priority: wanted (a red and blue light sweeping round the border, faster and brighter with more stars) > low health
  under 30% (a red border pulse, about once a second, faster under 15%) > storm (a darker panel, drifting clouds, heavy rain in
  two layers with splashes, a forked lightning bolt every 4 to 12 s) > rain, fog or clouds (a cooler, greyer sunset;
  light rain and clouds; a soft haze) > night, 21:00 to 05:00 (a
  darker panel, neon pink and cyan, a soft glow round the selected row) > sunny. Moods blend over about 1.5 s. The
  effects draw only behind the rows and the description or on the border, never over text, the selected row, switches
  or sliders; within a few pixels of any text they never get so bright that the text drops under 4.5:1 contrast. The weather is read with
  `0x09D5557CAEFDE2C9`, Worldsmith's weather read; Worldsmith and NativeDB disagree on its name (previous or next
  weather), so it is used only as "the weather the game is in or heading to", for the colours.
- `lang\language.json`: translations, as Leonida's TRANSLATING.md describes. Missing or invalid: English.
- `xml\<kind>\<name>_by_<author>.xml`: community files, as Leonida's XML_COMMUNITY.md describes (teleports, outfits,
  garage, favorites, spooner\maps, spooner\vehicles). The XML Community pages list them (when a page opens or on
  Reload folder); locations, outfits and favorites act through the menu, the other kinds are listed only. Save
  current position and Export the 20 preset slots write new files (never over another file); nothing is written
  otherwise. The old `config\*.cfg` files are reported in the log and left alone (their format is not known).

The port never writes the game's save files and makes no network connection. It writes game data in two places only:
the Soft swap (Player Model Menu > Soft swap) changes two data fields (Lucia's model-map slot and the picked body's
model info +0x60), each by a compare-and-swap from its original value, and puts them back when the swap is switched
off, the menu is reloaded or unloaded. Never the save. Keep a save from before the swap and don't
overwrite it while swapped: the port writes no save, but the game's own autosave may keep state from while the swap was
on. The other place is the mod shop's paint respray (Vehicle Menu > Paint): one 8-byte compare-and-swap of a
definition pointer in the car's item list, approved for paint only (see the header of `src/features/mod_shop.h`).
Parts are put on through the game's own item functions, not by writing memory. Game code is changed only by the
documented call-site hooks (the PLAYER_PED_ID handler, the game-thread probe's three calls, the pad gate's call sites), each by
compare-and-swap and undone on unload; see `docs/security-review.md`.

**Soft swap, how to use it** (Player Model Menu > Soft swap): 1. Character to change: Lucia (Jason is not on PC yet).
2. Change into: pick a model (Leonida's list without the animals). 3. Swap now (then load a save). Status says
`ON for Lucia: now load a save`; then load a save from the pause menu (don't quit the game). Undo swap puts Lucia back.
It needs the game's script-task functions for the play-as. The face may stay Lucia's (Leonida's head check is not on PC).

## Worldsmith compatibility

Yoobe Menu and Worldsmith can run at the same time, in either load order:

- **Hooks.** Worldsmith patches the start of the PLAYER_PED_ID native handler; Yoobe Menu leaves that alone and only
  re-points the lock call inside the same handler (+0x1a), so both run. `loader.log` says so when it finds
  Worldsmith's patch (`... is already patched ...: another mod hooks it (Worldsmith does) ... so both run`).
  Both mods run their game calls on the game's script thread.
- **Keys.** Worldsmith uses F8 (its menu), F6, F5 and, in its dev mode, F11 / F12; Yoobe Menu opens with F7 and refuses
  those keys in `settings.txt`. On the controller Worldsmith uses RB + D-pad Left (its menu) and RB + D-pad Down
  (first person); Yoobe Menu uses R3 + D-pad Right. Both menus navigate with the arrows and the D-pad, so open one
  menu at a time.
- **Windows.** Each draws its own overlay window; Yoobe Menu skips Worldsmith's when it looks for the game window.
- **Files.** Separate: Worldsmith keeps its files in `%LOCALAPPDATA%\worldsmith\`, Yoobe Menu in `mods\yoobe\`.

## What is not available on PC yet

The menu has all of Leonida v0.6's 20 root menus and their rows, in Leonida's order and with its labels. A row
whose game call has not been identified on this build with confidence is shown greyed out with
**" (not available on PC yet)"** (or **" (PS5 only)"** for PS5 system features); selecting it does nothing. Each
such row's reason is in the source (`src/features/*.cpp`) and in `docs/leonida-features.md`.

About 9,539 of the 10,228 rows work in 0.1.0, 9,544 when the mod shop's game functions are found (3,729 / 3,734 if the game's script-task functions, PIN / UNPIN, are not found:
that greys out spawning peds and props, the bodyguard spawns, player-model changes, the Give weapon pages and Give all weapons;
the Soft swap's switch-on and undo need none of them, but its Swap now plays as the chosen model, which does).
The total grew from 866 to 976 because of the Give weapon pages: their 111 weapon rows took the place of the one
greyed Give weapon row; and from 976 to 3,114 because of Leonida's place pages (Places, Strip clubs, Nightclubs,
Secrets): their 2,142 place rows took the place of four greyed rows; and from 3,114 to 8,104 because of Leonida's
model list on Model Changer, Peds & animals and Bodyguard > Pick model (1,664 model rows on each page, plus a
greyed Favorites row on two of them, in place of Worldsmith's two play-as rows, its soldier row and the greyed
Pick model row); and from 8,104 to 9,506 because of the Soft swap's model picker (Change into: 1,403 rows, Leonida's
models without the animals; the page's 8 rows became 7); from 9,506 to 9,509 because of the Soft swap's three
read-only Mask checks rows; from 9,509 to 9,512 because of the three menu-look rows in Settings (Menu theme,
Theme effects, Flashing effects); and from 9,512 to 9,528 because of the Drift page's 16 rows (Vehicle Menu > Drift; 14 at first, then two grip checks);
and from 9,528 to 9,532 because of the four Settings Menu > Credits rows; and from 9,532 to 9,546 because of the phase-2 Worldsmith rows
(Self +6, Weapon +1, Wanted +2, Vehicle +1, Teleport +1, Misc +3: docs/ws-phase2-quick-wins-map.md); and from 9,546 to 10,225 because of the vehicle spawn (Vehicle Menu > Spawn Vehicle: Leonida's 327 vehicles in 24 class pages, +326 rows, and the Object Spooner's Spawn Vehicle and Spawn a trailer pages, +353 rows). Of the vehicle spawn's rows, 688 work: they need the script-task functions (PIN / UNPIN), and Random style and Spawn customized stay greyed (not approved); and from 10,225 to 10,228 because of the three Credits rows for vicehook, Kerosene and gta6master.
By area:

| Menu | Working rows | Why the rest are greyed |
|---|---|---|
| Self | 28 of 68 | natives not identified on this build; Leonida writes memory or hooks the game for many of them; the proofs, fast health regen and No clip work (phase 2) |
| Player Model | 3,086 of 3,110 (1,416 without the script-task functions) | Jason's soft swap (the Soft swap page lists him, but it says he is not on PC yet) and "Keep the model's walk & voice" (the port never writes the voice fields); ready-made outfit lists are built at run time (Model Changer's 1,664 models are 1,664 of the rows) |
| Stats | 0 of 20 | they change saved progress, and no native for them is known |
| Wanted Level | 9 of 12 | police response and crime reporting are memory writes or game functions |
| Weapon | 117 of 175 | natives not identified; memory writes; aim-target reads (the Give weapon pages are 111 of the rows and need the script-task functions) |
| Vehicle | 385 of 460 with the mod shop's game functions found (380 without; 47 without the script-task functions) | Drift mode (Vehicle Menu > Drift, 16 rows) works through natives; the free mod shop (Customize, Wheel design, Wraps & liveries, Respray colours: pages built for the car you drive; Colour, Finish, Rainbow paint and speed, Reset to stock; live only, not saved) works through Worldsmith's car-look functions; pearl / flake, body trim, stance and light tints have no path on this build; Leonida's own driving controls; Spawn by name (no text entry on PC), Random style and Spawn customized (not approved) |
| Teleport | 2,154 of 2,162 | Map locations is built from game memory; vehicle-pool searches (the place pages are 2,142 of the rows) |
| World | 32 of 62 | interiors, clear-area and memory-write rows |
| Consumables | 0 of 79 | Leonida's own item table and game functions |
| Object Spooner | 2,024 of 2,047 | props need the game's object factory at fixed addresses (Peds & animals' 1,664 models are 1,664 of the rows; Spawn Vehicle's 327 and Spawn a trailer's 28 work with the script-task functions) |
| Bodyguard | 1,671 of 1,750 | pages built at run time from Leonida's own tables; animation natives not named (Pick model's 1,664 models are 1,664 of the rows) |
| Fun | 5 of 49 | ped and vehicle pool searches not ported |
| Particles | 0 of 13 | no particle native is named on this build |
| Game Mods, IPL | 0 of 19 | no radio, audio or map-data (IPL) natives named |
| Misc | 6 of 124 | online (ViceOnline) features are not part of the PC port; ESP; photo-mode values; 6 rows are PS5 only |
| Debug | 11 of 55 | the widget preview rows work (menu only); HUD-message and drawing natives not named |
| Settings | 16 of 16 | |
| Animations | 0 of 1 | built at run time in Leonida, not extracted |
| XML Community | its pages work | the six entry rows open the pages built from your `xml` files |

This release includes lists extracted from Leonida v0.6 (places, secrets, models), so it needs Leonida's author's
permission before it is shared.

The VI-Patches (Leonida's PS5 game patches) are not applied: this release patches no game code beyond the one hook
above.

## In-game checks

`docs/in-game-checks.md` lists what has to be checked in the game, by task (start-up and hot reload, the script
bridge, input, the overlay, every menu, saved settings and the XML files). None of it has been confirmed yet.

## Build from source

Requires VS Build Tools 2022 (MSVC, CMake, Ninja). Run `build.cmd` (from Git Bash: `cmd //c ".\build.cmd"`): it
configures, builds and runs the tests. Extra arguments are passed to the CMake configure step. Then
`tools\install-dev.cmd` copies the build into the darner mods folder, and `tools\package-release.cmd` writes the
release zips to `dist\`.

- `leonida`: the loader DLL (built as `yoobe.dll`); `leonida-core`: the core DLL (built as `yoobe-core.dll`);
  `leonida-logic`: the pure-logic static library; `leonida-tests`: the GoogleTest suite, registered with CTest. (The
  targets, the C++ namespace `leonida::` and the source file names keep the Leonida name.)
- The version is set once, in `CMakeLists.txt` (`project(... VERSION ...)`).
- `reference/` holds local-only reference material (game dumps, the Leonida and Worldsmith files). It is git-ignored
  and must never be committed; `docs/security-review.md` records the check.
