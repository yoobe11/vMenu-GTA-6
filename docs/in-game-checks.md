# In-game checks

Checks that need the real game. Nothing here has been run yet. (The Soft swap section checks a feature writing game
memory; the Worldsmith phase 1 section checks a code patch, the game-thread probe.)

## Overview: the NativeDB rows (read this first)

The seven `NativeDB: ...` sections (`NativeDB: Self Menu` ... `NativeDB: Misc / Debug / Consumables / IPL / Game Mods`)
cover the rows enabled from the ScriptHook VI NativeDB. With them the menu had 262 of its 976 rows working (131
without the game's script-task functions). `Leonida's tables: Teleport` adds Leonida's 2,142 place rows (2,404 of
3,114 rows), and `Leonida's tables: models` (last section) Leonida's 1,664 models on three pages (plus the Soft swap's
picker, 1,403 more rows) the three menu-look rows in Settings the Drift page's 16 rows, the four Credits rows the Worldsmith phase 2 rows and the vehicle spawn (the Spawn Vehicle section, last): 9,539 of 10,228 rows now work (3,729 without), counted per menu in README.md. Each section ends with what stays greyed.
- `NativeDB: Self Menu`, `Weapon Menu`, `Vehicle Menu`, `World / Teleport / Wanted`: the rows listed in each section;
  their checks are PENDING like the rest.
- Rows that act on the game in a way that could crash it or leave a lasting effect have a **MUST PASS** item. If one
  fails, grey that row out again and report it at once. The MUST PASS items, by section:
  - `NativeDB: Vehicle Menu`: Vehicle Menu > Extras > Car on fire (the car the player is in burns, and Off stops it).
  - `NativeDB: Player Model / Bodyguard`: Bodyguard Menu > Animations > Face, scenarios, voice > Scenario (and the
    stop on hot reload / unload).
  - `NativeDB: Fun / Particles / Object Spooner`: Fun Menu > Light aura (and its stop on hot reload / unload);
    Fun Menu > Nearby peds & vehicles > Everyone flees (and its stop on hot reload / unload).
  - `NativeDB: Misc / Debug / Consumables / IPL / Game Mods`: Misc Menu > View & Camera > Camera > Camera shake and
    Shake amount (and a steady camera after hot reload / unload).
  - `Leonida's tables: Teleport`: an interior place (Strip Clubs (4) > Delights Cabaret) and a rooftop place (Bars &
    Clubs (155) > Rico Huxley Hotels Rooftop Bar), and an interior in another region and category (Nightclubs (9) >
    NINE1NINE), each done from across the map, starting where the target area is not loaded:
    lands on solid ground at the named place; never falls through or into the void;
    if one fails, its entries are greyed.
  - `Leonida's tables: models`: on Model Changer one human (Story Characters (389) > Mandy) and one animal (Animals:
    Dogs (43) > American Foxhound): the player becomes that model and Back to my character returns you; on Peds &
    animals one ped (Police & Uniformed Services (151) > Navy Combat (M)) and one animal (Animals: Dogs (43) >
    American Foxhound): it appears beside you; on Bodyguard Menu > Pick model (Model Changer list) one human (Story
    Characters (389) > Mandy) and one animal (Animals: Dogs (43) > American Foxhound), each followed by Spawn
    bodyguard(s): the guards appear as that model beside you and the game keeps running; if it fails, Pick model's
    rows go back to greyed (guards are Worldsmith's soldier again).
  - `Mod shop` (last section): parts install through the game's own item functions; the paint respray swaps one entry of
    the car's look list (approved for paint only). If any MUST PASS fails, grey the rows it names:
    - Max upgrades, one body part, Wheel design and Reset to stock on a car you drive: no crash, and Reset to stock gives
      the stock car back;
    - Colour (or Respray colours) then Reset to stock: the stock paint comes back; then drive, get out, get in again: no crash.
  - `Mod shop: real shops` (section after `Mod shop`, all PENDING): the Customize page is listed by the game's real
    shops. If a MUST PASS fails, report it with `loader.log` (the `mod shop:` lines), the car and the row.
  - `Worldsmith phase 1: game-thread probe`: the probe line about every 10 s; no crash over 15 minutes of play;
    Worldsmith loaded before and after Yoobe (both menus work, its game-thread features still act, no `unexpected
    bytes ... not hooking` in its log); unload and hot reload (no crash, sites restored, 3 of 3 again after a
    hot reload). If one fails, build with `game_thread::kProbeEnabled = false`.
  - `Soft swap`: one of the two features that write game data (the other is the mod shop's paint respray). If any MUST PASS fails, Swap now
    goes back to greyed:
    - Soft swap: Character to change = Lucia, Change into a human, Swap now, load a save: Lucia shows the new body;
    - with the swap on, a story mission starts and plays;
    - switch it off and load a save: Lucia is herself again;
    - with the swap on, unload or reload the menu: Lucia is herself again after a save load;
    - with the swap on, unload the mod (and separately hot-reload it): the core log shows the soft swap undo lines, and after a save load Lucia is herself again;
    - with the swap on, let an autosave happen (or save); then switch off (or restart without the mod) and load that save: Lucia loads as herself, no crash, no broken outfit.

## Task 4: loader and hot-reloading core

Install (your action; nothing is copied automatically):
1. Copy build output `build\yoobe.dll` to `%LOCALAPPDATA%\darner\mods\`.
2. Copy `build\yoobe-core.dll` to `%LOCALAPPDATA%\darner\mods\yoobe\`.
   (`tools\install-dev.cmd` does both. Never put the core in the `mods\` root: darner loads every DLL there.)
3. Start the game via darner.

Checks (all PENDING):
- [ ] The darner log shows `mod yoobe (darner\mods): loaded`.
- [ ] `%LOCALAPPDATA%\darner\mods\yoobe\loader.log` shows, in order:
  - `loader: watching ...yoobe-core.dll`
  - `game build 1.0.2.1 at 0x<base>`, where `<base>` equals darner's `image mapped base=`
  - `version gate: GTA VI 1.0.2.1 is supported`
  - one `resolved <name> at 0x... (image+0x...)` line per address (script_tick, pad_button, pad_trigger, pad_stick, native_lock_enter, native_lock_leave), or `missed <name>: ...`
  - `loader: core #1 started`
- [ ] Rebuild the core while the game runs and copy it over `yoobe\yoobe-core.dll`. `loader.log` shows
  `loader: core #1 stopping`, then `core stopped, 0 hooks left`, then `loader: core #2 started`, and the game does not crash.
- [ ] Worldsmith running at the same time: both mods load, no crash.
- [ ] On an unsupported build, `loader.log` shows `GTA VI <build> is not supported, nothing was changed`
  (`unknown` when no identity is found; this is printed only after the 2-minute image wait) and `loader: core #1 not started: CoreStart returned false`.

## Yoobe Menu rename: migration and two loaders

Since the rename (docs/superpowers/specs/2026-12-11-yoobe-look-design.md Part 1) the files are `mods\yoobe.dll`,
`mods\yoobe\yoobe-core.dll`, `mods\yoobe\` and `%TEMP%\yoobe-live\` (before: `mods\leonida.dll`, `mods\leonida\`,
`mods\leonida\leonida-core.dll`, `%TEMP%\leonida-live\`).

Checks (all PENDING):
- [ ] With `mods\leonida\` from an older build (its `settings.txt`, `config\`, `lang\`, `xml\`) and no `mods\yoobe\`:
  install with `tools\install-dev.cmd` (it says it renamed `mods\leonida.dll` to `mods\leonida.dll.old`), start.
  `mods\yoobe\loader.log` shows `migration: carrying over ...`, one `migration: copied ...` line per file and
  `migration: N file(s) copied`, before `loader: core #1 started`. The saved settings, key bindings, translations and
  XML files work as before. `mods\leonida\` is unchanged. No `*.yoobe-migrating` file is left in `mods\yoobe\`.
- [ ] An old layout (`config.json` and `language.json` at the root of `mods\leonida\`, from v0.5b or earlier) and no
  `mods\yoobe\`: start. Both are copied, then `config: moved ...` puts them in `mods\yoobe\config\` and
  `mods\yoobe\lang\`; the settings work. Start again: nothing copied, no `config.json.old`.
- [ ] Start again: no `migration:` line (everything is there; nothing is copied twice or overwritten).
- [ ] With both `mods\leonida.dll` and `mods\yoobe.dll` installed: exactly one menu opens on F7. When the old one ran,
  `mods\yoobe\loader.log` says the old loader is running and `mods\leonida.dll` must be removed; when the new one
  ran, it says `mods\leonida.dll` is still installed and stays idle.
- [ ] Both loaders installed, but `mods\leonida\leonida-core.dll` removed: Yoobe Menu's menu opens on F7 even when
  the old loader started first (the log says the old loader has no core).
- [ ] The root page title reads "Yoobe Menu", and the menu has the Sunset look (pink-to-orange header band, deep plum
  panel, sunset selected row, switches and sliders).

## Yoobe Menu live theme: moods, effects and the menu-look settings

The live theme (docs/superpowers/specs/2026-12-11-yoobe-look-design.md Parts 3 and 4). It reads the game about 4 times a
second, only while the menu is shown, with read-only natives (the weather read 0x09D5557CAEFDE2C9, GET_RAIN_LEVEL,
GET_CLOCK_HOURS, GET_PLAYER_WANTED_LEVEL, GET_ENTITY_HEALTH / GET_PED_MAX_HEALTH, GET_VEHICLE_PED_IS_USING).
`loader.log` has one `menu: live theme mood <name>` line each time the top mood changes. In every check: the effects
stay behind the rows and the description or on the border; no text, selected row, switch or slider is ever drawn over;
all text stays easy to read.

Checks (all PENDING):
- [ ] Sunny (clear daytime, Settings > Menu theme Live): the Sunset look, nothing moving; `mood sunny`.
- [ ] Clouds (World Menu > Weather: Clouds or Overcast): a cooler, greyer sunset; `mood clouds`.
- [ ] Fog (Weather: Fog or Misty): a dusty palette with a slow soft haze drifting behind the rows; `mood fog`.
- [ ] Rain (Weather: Drizzle, Shower or Rain): a cool indigo palette, faint dark clouds drifting slowly, and light
  rain behind the rows in two layers (short faint far drops, longer brighter near ones, a slight wind slant) with
  no visible stripes or repeating pattern; a few drops running down the "glass"; `mood rain`. The rain gets denser
  as the rain level rises.
- [ ] Storm (Weather: Thunder or Thunderstorm): a darker panel, heavier slanted rain, darker clouds, small splashes
  where drops hit the panel's bottom and the header's lower edge; `mood storm`. Every 4 to 12 s a lightning bolt:
  a thin, bright, jagged channel with 1 to 3 forks from behind the header down the panel, a blue-violet glow round
  it and a glow in the clouds near it, a different shape each strike; the rain lights up a little. With Flashing
  effects on: a strike, a quick re-strike on the same path, then a short afterglow. Off: the bolt fades in over
  about 0.4 s and out over about 0.8 s, dimmer, with no flash or flicker. About one strike in four is a distant
  sheet flash (the clouds glow, no bolt). The bolt never covers text: near any text it dims to the panel's colour,
  and no splash lands next to the footer hints or the breadcrumbs. The clouds drift smoothly (no stepping), also
  at a large UI scale.
- [ ] Theme effects Subtle in a storm: thinner, dimmer bolts and less glow, no re-strike; Off: no bolts and no rain;
  the clouds stay, still and fainter.
- [ ] Night (clear, Time Menu to 22:00; then to 04:00; then to 05:00): neon pink and cyan accents on a darker panel,
  a soft glow round the selected row; at 05:00 it turns back to sunny.
- [ ] Wanted, 1 star (Wanted Level Menu): a dim red and blue light sweeping slowly round the border; `mood wanted`.
- [ ] Wanted, 5 stars: the sweep is brighter and faster. Clear the stars: it fades out within about 1.5 s.
- [ ] Low health under 30% (fall damage): a red border pulse about once a second; under 15%, faster (Flashing effects
  on; off, it stays at about once a second with a gentler swing). Heal: it fades. A health hovering near 30% gives one
  `mood low-health` line, not a line at every read.
- [ ] The health convention: the menu takes health / max health as it is (no death floor like V's 100 of 200 is
  assumed: neither the port nor Worldsmith shows one; both kill with health 0). Self Menu > Health & body > Health
  (%) 50 then Set health: the player lives; at 25%, the low-health pulse shows. If the player dies at about half of the
  maximum, report it: the fraction must then be taken above that floor.
- [ ] Priority: wanted in a storm shows the storm's colours and rain with the police sweep on the border.
- [ ] A mood change blends over about 1.5 s (no jump), except the lightning flash.
- [ ] Close the menu in a storm: no reads and no redraws while it is closed (the log is quiet); open it again: the
  storm look is there at once, with no blend from sunny.
- [ ] Settings > Menu theme: Sunset shows the fixed Sunset look (no effects, no reads); Classic the earlier blue look;
  Live the moods again, at once (in a storm: the storm, with no dip to sunny and no blend).
- [ ] Settings > Theme effects: Subtle (weaker and slower effects), Off (the mood's colours with nothing moving).
- [ ] Settings > Flashing effects: off (default) gives a soft bolt with no flicker and a slow red / blue fade; on gives
  a strike with a re-strike and alternating police lights, never more than about 2.5 times a second.
- [ ] Save settings writes `menuTheme`, `menuThemeEffects` and `menuFlashingEffects` to config.json; restart: the rows
  show the saved choices at once (without Load on start); Delete saved settings keeps them.
- [ ] A user colour key (e.g. `"menuHighlightColour": "#2E7BE0"`) with Live: that part stays the user's colour in every
  mood; the other parts still follow the mood.
- [ ] With the menu open in a storm, the game's frame rate is not visibly lower than with Theme effects Off.

## Task 5: script-thread native bridge (HOOK_SCRIPT)

Install as for Task 4 (`tools\install-dev.cmd`), start the game, and load into the world.

Checks (all PENDING):
- [ ] `loader.log` shows `native map: <n> handlers from <m> functions`, with `<n>` about 6820 (the offline scan of
  the darner image file finds 6820 handlers from 299257 functions).
- [ ] `loader.log` shows `script bridge: hooked the PLAYER_PED_ID lock call at 0x<addr> (image+0x450449a), previous target 0x<lock>`,
  where `<lock>` is the game base + `0x4b40` (the `resolved native_lock_enter` line).
- [ ] Once in the world, `loader.log` shows exactly one line
  `player ped 0x<lo>:0x<hi> at <x> <y> <z>` per core generation (coordinates with 2 decimals, matching where the
  player stands), and the game keeps running.
- [ ] Hot-reload the core: the new generation logs its own `player ped ...` line; no crash.
- [ ] Run alongside Worldsmith: both menus work, no crash. With Worldsmith loaded, whichever goes first,
  `loader.log` may also show `PLAYER_PED_ID entry 0x... is already patched (jmp rel32 to 0x...)` (Worldsmith's
  entry hook); Leonida must still log `script bridge: hooked ...` and the `player ped` line, and Worldsmith's log
  must show `scriptthread: <n> commands bound, hook true`.
- [ ] No line `native bridge unavailable: ...` on 1.0.2.1.

## Task 6: input (HOOK_PAD)

Install as for Task 4, start the game and load into the world. The menu is not drawn until Task 7: its open
state is only logged in `loader.log`. Optional `mods\yoobe\settings.txt` (`key=value`, hex VK codes) rebinds keys.

Checks (all PENDING):
- [ ] `loader.log` shows `input: ready (open key 0x76, pad chord 0x80 + 0x8)` and no `keyboard hook not set` line.
- [ ] F7 toggles: `menu: open (keyboard open key; ...)`, then `menu: closed ...`. Typing F7 in another app (game not
  focused) logs nothing.
- [ ] Hold R3 and press D-pad Right on the controller: the same `menu: open` / `menu: closed` lines
  (`controller chord`). D-pad Right alone does not toggle it.
- [ ] With the menu "open": arrow keys, Enter, Backspace and the D-pad / A / B log `input: Up|Down|Left|Right|Select|Back`;
  holding a direction repeats after about 300 ms, then every 100 ms. Nothing is logged while it is "closed".
- [ ] Suppression: with the menu "open", the D-pad, left stick, face buttons and arrow keys/Enter/Backspace do not move the
  character or camera, jump, or open the phone; they work again once it is "closed". If they still reach the game,
  the pad call-site gate (pad_button/pad_trigger/pad_stick) must be built.
  - [ ] Task 1c (the pad call-site gate, layer 2): at start `loader.log` shows
    `pad: gate ready (17 call sites, image+0x7a4339 .. image+0x7a4671)` and no `pad: gate unavailable` line. Opening
    the menu logs `pad: gate on (17 call sites)` once; closing it logs `pad: gate off` once (after the closing
    buttons are let go, 1 s after close at the latest). Unload / reload with the menu open also logs `pad: gate off`.
  - [ ] While the menu is open, the D-pad, the left stick, the triggers and the face buttons do nothing in the game
    (no walking, aiming, phone, jump); within about a second of closing they all work again. The right stick is not
    one of the 17 sites (Worldsmith gates only these): note whether it still turns the camera.
  - [ ] With Worldsmith loaded and its pad menu open (RB + D-pad left), open Leonida's menu: Leonida logs
    `pad: the game's pad update is not as expected (another mod holds it); the game keeps the controller while the menu is open`
    and nothing crashes. Close Worldsmith's menu, then close and reopen Leonida's: `pad: gate on` again.
    (Also with Worldsmith's pad menu open while the core starts or reloads: the start logs
    `pad: gate not ready at start: ...; scanning again when the menu opens`, and the first Leonida open after
    Worldsmith's menu is closed logs `pad: gate ready (17 call sites, ...)` and `pad: gate on (17 call sites)`.)
  - [ ] The reverse order, with Worldsmith loaded: open Leonida's menu first (`pad: gate on`), then open Worldsmith's
    pad menu (RB + D-pad left). Worldsmith finds the calls pointing at Leonida's stubs, logs its
    `pad: the game's pad update at ... is not as expected` line and never retries (docs/worldsmith-architecture.md §5),
    so for the rest of that session the controller also reaches the game while Worldsmith's pad menu is open (only
    its per-frame layer 1 applies). Expected: nothing crashes, Leonida's gate keeps working (`pad: gate off` /
    `pad: gate on` on close / open), and restarting the game gives Worldsmith its gate back.
  - [ ] Keyboard arrow keys with the menu open: note whether they still move the character (if they do, darner
    routes keys through the pad, and the gate's interaction with them needs a look).
- [ ] Write `key_open=79` (F10) into `settings.txt`, reload: F10 opens, F7 does not. `key_open=77` (F8) is refused in the
  log with `belong to Worldsmith` and F7 stays.
- [ ] With Worldsmith loaded, F8 still opens only Worldsmith's menu and F7 only toggles Leonida's state.

## Task 7: menu model and renderer (overlay window)

The menu is a click-through, topmost, no-activate layered window (class `leonida_menu`) kept over the game window,
drawn with GDI at 20 Hz; it needs darner to present windowed or borderless (as Worldsmith's does). It has the
placeholder tree only: the root "Leonida" lists the top-level menus, each page says "Coming soon". Optional
`config\config.json` keys: `menuHeaderColour`, `menuPanelColour`, `menuTextColour`, `menuHighlightColour` (`"#RRGGBB"`),
`menuOpacity` (0-255), `menuCorner` (`"left"`/`"right"`), `menuMargin`, `menuRows`, `menuTitle`.

Checks (all PENDING):
- [ ] `loader.log` shows `menu: overlay ready ...`; F7 / R3+Right draws the panel (blue header, "Leonida") over the game in
  the left corner.
- [ ] Up/Down move the highlight and wrap; Right/Enter enters a menu; Backspace / B leaves it. Backspace at
  the root does nothing (F7 closes).
- [ ] The panel hides on alt-tab and comes back on return; it hides during cutscenes, screen fades (death/arrest fade-out)
  and a character switch.
- [ ] PENDING (no native hash known): it hides on the pause menu. IS_PAUSE_MENU_ACTIVE is not in the reference sources; if
  it still draws over the pause menu, add that native to the safety query in `src/menu/overlay.cpp`.
- [ ] No flicker while open, and it never takes focus: the game keeps keyboard/pad input and no taskbar button appears;
  clicking through the panel reaches the game.
- [ ] With Worldsmith loaded, both menus can be open together; each reacts only to its own keys (F7 vs F8) and neither
  steals the other's input.
- [ ] `menuCorner: "right"` and a colour override in `config\config.json` take effect after a reload.
- [ ] Exclusive fullscreen: with darner set to exclusive fullscreen the overlay window cannot show. Note what happens
  (panel missing, flicker, or the game minimising) and confirm game input is not blocked while the menu is open there.
- [ ] Menu open but hidden (cutscene, fade, alt-tab): the game's own input works (walk, arrows, Enter, pad D-pad /
  A / B); suppression and the arrow-key swallowing resume only once the panel is back on screen.

## Task 8a: Self menu and feature framework

Rows now come from the feature registry (`src/features/`). Ported rows run their natives on the script thread; rows
with no identified native show " (not available on PC yet)" in grey and do nothing. Plus three rows of the plan's 8a
list that Leonida keeps elsewhere: Weapon Menu > Infinite ammo, Wanted Level Menu > Clear / Freeze wanted level.

Checks (all PENDING):
- [ ] Self Menu lists God mode, Full heal, Refill armour, First person (on foot) (greyed), then the five submenus;
  Up/Down still pass over greyed rows, and Enter / Left / Right on them change nothing.
- [ ] God mode: falls, gunfire and explosions do no damage; still on after 10 s and after a death-free mission
  checkpoint; off: damage returns.
- [ ] Full heal: health bar back to full after taking damage.
- [ ] Refill armour: with a vest on and damaged, the armour bar refills; without a vest nothing happens (no crash).
- [ ] Health & body > Infinite health (ragdoll): you still stagger / ragdoll, but health snaps back to full.
- [ ] No ragdoll: being hit by a car or a fall does not ragdoll; off: ragdolls again.
- [ ] Health (%) 25 + Set health: health bar at about a quarter; Health (%) 100 + Set health: full.
- [ ] Suicide: the player dies (with God mode off) and respawns normally; `loader.log` shows no refused native.
- [ ] Infinite stamina: sprint / swim for over a minute without tiring; off: stamina drains again.
- [ ] Infinite focus: the focus (special ability) meter stays full while used.
- [ ] Movement > Slow motion 75% / 50% / 25%: the world slows; Off: normal speed at once.
- [ ] Abilities > Freeze position: the player cannot move from the spot; off: moves again.
- [ ] Stealth & invisibility > Everyone ignores you: armed peds and police ignore you; off: they react again.
- [ ] Invisible (alpha 0): the player model disappears; alpha 50: half see-through; Invisible off: fully drawn.
- [ ] Weapon Menu > Infinite ammo: ammo count and clip never drop; off: they drop again.
- [ ] Wanted Level Menu > Clear wanted level: stars go to 0. Freeze wanted level at 2 stars: commit crimes, stays 2;
  off: stars change again.
- [ ] `loader.log` has no "unknown native" line for any of the hashes above (a refused hash is logged once).
- [ ] Unload with toggles on restores the game: with God mode, Slow motion, Invisible and Freeze position on, unload
  or hot-reload the core: damage, normal speed, a visible player and movement come back, and `loader.log` shows
  `features: N row(s) switched off before unload` (or the "no script tick" line if it was on a loading screen).
- [ ] Freeze position, then die or switch character: the new ped is frozen within 2 s.

## Task 8b: Weapon menu

The Weapon Menu now holds all 64 of Leonida's rows in Leonida's order, on the main page and the Inventory, Aimbot,
Bullets, Fun guns and Gun modes and aim pages.
(Note: Give weapon is now a page of 14 categories, not one greyed row; see "NativeDB: Weapon Menu" below.) Four rows are ported; the rest are greyed with " (not available on PC
yet)" (reasons in docs/leonida-features.md Part C). Infinite ammo moved here from its 8a stop-gap place: it is now
below Gun modes and aim, followed by No reload, Max ammo, Refill clip (greyed) and Crosshair style (greyed). Car weapons
stays in Vehicle Menu > Extras for Task 8c.

Checks (all PENDING):
- [ ] Weapon Menu lists Give weapon, All weapons & variants, Type weapon name, Weapon Editor (held gun) (all greyed),
  (note: Give weapon is no longer greyed; check it under "NativeDB: Weapon Menu" below, not here) the five submenus, then Infinite ammo, No reload, Max ammo, Refill clip (greyed), Crosshair style (greyed); Infinite
  ammo appears only here.
- [ ] Every sub-page opens and shows Leonida's rows; greyed rows (including lists and sliders such as Explosive
  bullets, Laser colour, Black hole strength) do not change on Enter / Left / Right.
- [ ] Infinite ammo: ammo count and clip never drop; off: they drop again (with No reload off).
- [ ] No reload: firing never empties the clip (no reload animation), reserve ammo still drops; off: reloads return.
- [ ] Infinite ammo on, No reload on, then Infinite ammo off: the clip still never empties; No reload off: it does.
- [ ] Max ammo: with a pistol or rifle low on ammo, the reserve goes to full; with no guns nothing happens (no crash).
- [ ] Bullets > Fire ammo (hit point burns): shot peds and surfaces catch fire; still on after 10 s; off: normal
  bullets.
- [ ] `loader.log` has no "unknown native" line for GET_PLAYER_INDEX, SET_FIRE_AMMO, HAS_PED_GOT_WEAPON,
  GET_PED_AMMO_TYPE_FROM_WEAPON, GET_MAX_AMMO or SET_PED_AMMO_BY_TYPE.
- [ ] Unload with Infinite ammo, No reload and Fire ammo on: after the unload, clips drain and reload normally again
  and bullets no longer burn; `loader.log` shows `features: 3 row(s) switched off before unload` (plus any other rows that were on).
- [ ] (fix round 1) The root "Leonida" page lists Leonida's 20 menus in its order: Self, Player Model, Stats, Wanted
  Level, Vehicle, Teleport, Weapon, World, Consumables, Object Spooner, Bodyguard, Animations, Fun, Particles, Game
  Mods, XML Community, IPL, Misc, Settings, Debug (each "Menu").

## Task 8c: Vehicle menu

The Vehicle Menu now holds all 117 of Leonida's rows in Leonida's order, on the main page and the Spawn Options Menu,
Paint, Stance & wheels, Extras and Funny car pages. 24 rows are ported (two of them status rows); the rest are greyed
with " (not available on PC yet)" (reasons in docs/leonida-features.md Part C). Every spawn row is greyed: Worldsmith
creates vehicles only through game functions at hard-coded addresses. The garage slots live in memory only; nothing is
read from or written to config/garage.cfg before Task 9.

Checks (all PENDING):
- [ ] Vehicle Menu lists Leonida's rows in order: Spawn Vehicle and Spawn by name (greyed), Spawn Options Menu, Paint,
  Customize and Handling (greyed), Stance & wheels, the quick fixes, ..., Explode vehicle last; Car weapons (hold R3) is
  greyed on the Extras page.
- [ ] Greyed rows, including lists and sliders (Colour, Finish, Ride height, Speedometer, Car weapons; Indicators now works for Off and Hazards, Left and Right stay inert),
  do not change on Enter / Left / Right.
- [ ] In a car: Repair vehicle fixes damage and dirt; Refill fuel & charger fills the tank; Empty fuel empties it (the
  car stalls when it runs dry); Flip upright puts a car on its roof back on its wheels; Wash cleans it; Boost now
  throws the car forward; Kill engine stops the engine.
- [ ] On foot, every car action does nothing (no crash).
- [ ] God mode: the car takes no damage and its tyres do not burst; still on after 10 s and in a new car; off: the car
  can be damaged again.
- [ ] Bulletproof tyres: shot tyres do not burst; with God mode also on, switching God mode off keeps the tyres
  bulletproof; both off: tyres burst again.
- [ ] Infinite fuel: the fuel gauge stays full while driving; off: it drains again.
- [ ] Nitro (fire with L3): the car gets nitrous and the game's nitrous button fires it; Infinite nitro: the nitrous
  never runs out; off: it drains.
- [ ] Extras > Freeze vehicle: the car is held in place (also after getting out); in another car, the new one is held
  and the old one is let go; off: the car moves again.
- [ ] Explode vehicle: the car in use explodes; on foot, the last car used explodes if it still exists.
- [ ] Extras > See-through: 25 % / 50 % / 75 % / 90 % make the car more see-through step by step; Off: solid again.
- [ ] Lights: On forces the lights on, Off forces them off, Auto gives them back to the game.
- [ ] Dirt (%): 100 makes the car filthy, 0 clean.
- [ ] Open doors: all doors open; Door (0 = all) 1 then Open doors: only the driver's door; off: doors shut.
- [ ] (fix round 1) Door (0 = all) 6, 7 and 8 (door indices 5-7; Worldsmith only opens 0-5): note what each opens on
  a car and on a van with rear doors; nothing crashes on a car that has no such door.
- [ ] (fix round 1) God mode, Bulletproof tyres and Lights On, then switch to another car: the old car can be damaged,
  its tyres burst and its lights are the game's again; the new car has all three.
- [ ] Garage: Garage slot 3, Save current car here: In this slot shows "model 0x........"; slot 4 shows "Empty";
  back to 3, Clear this slot: "Empty". Garage file shows "not loaded on PC yet". No file under config/ changes.
- [ ] `loader.log` has no "unknown native" line for any Task 8c native (GET_VEHICLE_PED_IS_USING, SET_VEHICLE_FIXED,
  SET_PETROL_LEVEL_FRACTION, GET_ENTITY_ROTATION, SET_ENTITY_ROTATION, SET_VEHICLE_ON_GROUND_PROPERLY, the dirt
  natives, SET_VEHICLE_STRONG, SET_VEHICLE_TYRES_CAN_BURST, the nitrous natives, SET_VEHICLE_FORWARD_SPEED,
  SET_VEHICLE_ENGINE_ON, SET_VEHICLE_LIGHTS, the door natives, GET_ENTITY_MODEL, DOES_ENTITY_EXIST, ADD_EXPLOSION).
- [ ] Unload with God mode, Bulletproof tyres, Freeze vehicle, See-through, Lights On and Open doors on, in a car:
  after the unload the car can be damaged, moves, is solid, its lights are the game's and its doors are shut; the car
  is not deleted.

## Task 8s: spawn and give by signature

The game's script-task hold / release functions (Worldsmith's PIN / UNPIN) are found by signature. Weapon Menu >
Inventory > Give all weapons is ported with Worldsmith's give path. The ped spawn for Task 8d is in place (used by the Object Spooner Menu from Task 8d on). The vehicle spawn rows stay greyed (see docs/worldsmith-architecture.md "Spawn and give").

Checks (all PENDING):
- [ ] `loader.log` shows `resolved task_pin at ... (image+0x381a110)` and `resolved task_unpin at ...
  (image+0x205d410)`, then
  `script tasks: PIN image+0x381a110, UNPIN image+0x205d410`.
- [ ] Weapon Menu > Inventory > Give all weapons is not greyed. With no weapons, pressing it gives Worldsmith's 8 guns
  within a few seconds (one after the other) with full ammo; `loader.log` shows `weapons: given 8, owned 8/8, ammo
  full` and no `script task:` error line.
- [ ] Owning a long gun that is not in the set, Give all weapons draws it before each long gun is given and no gun is
  lost.
- [ ] Pressing Give all weapons again while it is giving logs `weapons: still giving the last set` and gives nothing
  twice; pressing it with everything owned only fills the ammo.
- [ ] No crash or hang during Give all weapons in a mission, in a car and right after loading a save.
- [ ] `loader.log` has no "unknown native" line for GET_ID_OF_THIS_THREAD, GIVE_WEAPON or SET_CURRENT_PED_WEAPON.
- [ ] Unload while Give all weapons runs: the unload completes and the game keeps running.
- [ ] Vehicle Menu spawn rows are still greyed with the new reason (definition key, not model hash).


## Task 8d: Object Spooner menu

The Object Spooner Menu is filled with Leonida's rows. Peds & animals holds Worldsmith's soldier (the only ped model
its source names), spawned with the script-task CREATE_PED, one at a time. Everything the menu spawns is listed in
memory; Remove Entities and Freeze spawned objects work on that list. `spawn-journal.txt` is written beside
`loader.log`. Props, animals, towing, map icons and the XML pages stay greyed with their reasons. The script-task
start check now also decodes PIN's and UNPIN's calls.

Checks (all PENDING):
- [ ] `loader.log` shows `script tasks: PIN image+0x381a110, UNPIN image+0x205d410` (the stricter start check
  passes) and no `script tasks unavailable` line.
- [ ] Object Spooner Menu > Spawn Entity Into World > Peds & animals > soldier (since Leonida's tables, Task 4: Police &
  Uniformed Services (151) > Navy Combat (M)) makes one soldier about 3 m from the
  player, standing on the ground (not inside it, not falling); pressing it again at once logs
  `spooner: a ped is still spawning` and makes nothing.
- [ ] `mods\yoobe\spawn-journal.txt` gets `try 3fdca8bfd9f800ae` then `ok 3fdca8bfd9f800ae` for each soldier.
- [ ] Remove Entities > Delete last object removes the newest soldier only; Delete all objects and Delete everything
  spawned remove the rest; `loader.log` shows `spooner: deleted N`. With none left the row logs `spooner: nothing
  spawned by the menu is left`.
- [ ] A soldier killed or despawned by the game is skipped by the delete rows (logged as `already gone`), no crash.
- [ ] Settings > Freeze spawned objects on: the soldiers stop moving (and one spawned while on is frozen at once); off:
  they move again.
- [ ] Unload with Freeze spawned objects on and soldiers standing: after the unload they are unfrozen and still
  there (not deleted).
- [ ] Spawn about 20 soldiers in a row (waiting for each): no crash (a leaked task pin would end in `int3` inside
  PIN, see docs/worldsmith-architecture.md 7a).
- [ ] `loader.log` has no "unknown native" line for IS_MODEL_VALID, IS_MODEL_A_PED, CREATE_PED,
  FREEZE_WAITING_ON_COLLISION, SET_ENTITY_AS_MISSION_ENTITY, DELETE_PED, DOES_ENTITY_EXIST or
  FREEZE_ENTITY_POSITION.
- [ ] Give all weapons still works after the stricter start check; pressing it again after a hot reload while the
  old run was giving starts a new run.
- [ ] (8e) Press soldier and unload the core (hot reload) at once: `spawn-journal.txt` ends with
  `abandoned 3fdca8bfd9f800ae` after the `try` (no `ok`), and the next start spawns normally.

## Task 8e: World and Teleport menus

The World Menu and the Teleport Menu are filled with Leonida's rows. Ported: the 14 weathers (Leonida's weather
hashes from menu.elf 0xbd650), Natural weather, Hold the picked weather (on by default), Sync with console clock,
Hour, Minute, Freeze time, the seven time presets, Ghost town, Traffic density, Teleport to waypoint, Auto teleport
to waypoint, Teleport forward / up / to space, and one saved position kept in memory. Every other row is greyed with
its reason. Nothing these menus do is written to a save; teleports are not undone on unload.

Checks (all PENDING):
- [ ] Weather Menu > Rain turns the weather to rain within a few seconds, and it stays rain (Hold is on). Check every
  one of the 14 weathers: the hashes come from Leonida's table, not from Worldsmith (only Thunderstorm is the same
  name in both). Note any that do nothing or give an odd mix (Dark overcast is Leonida's hash of "overcastdark", a name
  Worldsmith does not use).
- [ ] With Hold on, the held weather does not flicker or restart its transition every 2 s (the hold re-applies it).
- [ ] Hold off: the weather is unfrozen and changes on its own again. Natural weather: the game's own weather returns.
- [ ] Time Menu > Noon 12:00 sets midday; Hour 7 then Minute 30 sets 07:30; Freeze time on: the clock stops (watch a
  few in-game minutes), off: it runs again.
- [ ] Sync with console clock on: the game time follows the PC's local time; Console time shows the PC's hh:mm.
- [ ] Ghost town on: no people, no traffic and no trains appear; off: they come back. Traffic density 30 %: fewer cars;
  100 %: normal traffic.
- [ ] Unload with Freeze time, Ghost town and a held weather on: after the unload the clock runs, trains return and
  the weather is unfrozen.
- [ ] Teleport to waypoint (on foot, then in a car): lands on the ground at the marker, not under the map and not
  falling from high; a car lands on its wheels. With no waypoint `loader.log` says so and nothing moves.
- [ ] Teleport to waypoint over water and over a tall building: note where it lands.
- [ ] Auto teleport to waypoint on: placing a marker teleports once; the same marker does not teleport again; a new
  marker does. Off: markers are left alone.
- [ ] Movement & height: Teleport forward moves the player (or car) 25 m the way it faces; Teleport up 1000 m and
  Teleport to space (4 km) lift the player and they fall back (no crash).
- [ ] Save current position, move away, Teleport to saved position: back at the same place and heading.
- [ ] Unload during the 2 s settle after a waypoint teleport: the player is not left frozen.
- [ ] `loader.log` has no "unknown native" line for SET_CLOCK_TIME, PAUSE_CLOCK, SET_WEATHER_TYPE,
  SET_WEATHER_TYPE_FROZEN, CLEAR_WEATHER_TYPE_PERSIST, CLEAR_OVERRIDE_WEATHER, the density natives,
  SET_RANDOM_TRAINS, SET_ENTITY_COORDS, GET_GROUND_Z_AND_NORMAL, IS_WAYPOINT_ACTIVE, GET_WAYPOINT_COORDS,
  GET_ENTITY_HEADING, SET_ENTITY_HEADING or GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS.

## Task 8f1: Player Model, Stats, Wanted Level and Consumables menus

The four menus are filled with Leonida's rows. Ported: the Wanted Level Menu's Wanted level status, Set wanted stars,
Clear wanted level and Freeze wanted level (moved here from the 8a stop-gap page), Never wanted, Max wanted level and
Police ignore me; the Player Model Menu's Model Changer (Worldsmith's two play-as models, Mandy and Vicki), Back to my
character, Lock outfit and the Outfit presets (Slot, In this slot, Save, Load, Clear, Undo; kept in memory only, the
file is Task 9). Every Stats Menu row and every Consumables Menu row is greyed with its reason (no row of this task
changes saved progress). Every other row is greyed with its reason.

Checks (all PENDING):
- [ ] Wanted Level Menu > Wanted level shows "0 star(s)" while the page is open, and follows the stars within a
  second after a crime.
- [ ] Set wanted stars (fix round 1: a list whose Cross runs the action): Left / Right from 0 to 5 change only the
  shown value, the stars do not move on the way; Cross then sets 5 stars at once. Cross again on the same value sets it
  again; 0 + Cross clears them. Unload afterwards: the stars stay (an action is not undone).
- [ ] Clear wanted level: the stars go to 0. Freeze wanted level at 2 stars: commit crimes, it stays 2; with Freeze
  on, Set wanted stars 4 and then Clear move the frozen level (4, then 0) instead of being pulled back.
- [ ] Never wanted on: the stars go to 0 and crimes add none; off: crimes add stars again up to 6 (or up to the
  picked Max wanted level).
- [ ] Max wanted level 2: stars never go above 2; Game: up to 6 again. Note whether some mission caps the stars lower
  on its own and whether Game (6) undoes that cap (Worldsmith gives back 6, not the game's own cap).
- [ ] Police ignore me on: with stars, police do not chase or shoot; off: they react again.
- [ ] Unload with Never wanted, Freeze, Max wanted level 2 and Police ignore me on: after the unload stars can go up to
  6 again and the police react.
- [ ] Player Model Menu > Model Changer > Mandy (since Leonida's tables, Task 4: Story Characters (389) > Mandy) (on
  foot, no mission, no cutscene): a woman appears beside you and
  you become her; the camera and controls follow her. Then Vicki is refused with "go back to yourself first" in
  `loader.log`.
- [ ] Model Changer during a cutscene, with a mission route on the map, and in a car: refused with Worldsmith's text
  in `loader.log`; no ped is left behind.
- [ ] Back to my character: you are Lucia / Jason again, where the model stood, and the model is gone (deleted).
- [ ] Outfit presets on Mandy: Save current outfit here in slot 1, In this slot shows "Mandy outfit <hash>"; change
  her look in the game if possible, then Load (model, then outfit): the saved look comes back; Undo last change: the
  look before the load comes back.
- [ ] Back to my character, then Load on slot 1: you become Mandy again and then wear the saved outfit.
- [ ] Save on Lucia / Jason: refused ("play as a Model Changer model first"); nothing changes on them.
- [ ] Lock outfit on Mandy: when the game changes her look it is put back within about 2 s (`loader.log`: "lock
  outfit: the game changed the look"); off: it is left.
- [ ] Unload while playing as Mandy: you are put back on Lucia / Jason before the core unloads; Mandy's ped stays in
  the world (it is only let go). Note anything odd with the story (save, missions) after that.
- [ ] (fix round 1) Mandy / Vicki appear dressed after the swap (Worldsmith's dress_default is not ported). If they
  appear without clothes or broken, report it: the Model Changer rows are then to be disabled.
- [ ] (fix round 1) Die while playing as Mandy (or get wasted / busted): note what the game does (respawn as Mandy,
  as Lucia / Jason, or stuck). Then unload: with Mandy dead or dying, or the game already back on Lucia / Jason,
  `loader.log` says "not switched back" and no switch happens.
- [ ] (fix round 1) An autosave while playing as Mandy (finish a mission step or sleep): reload that save and note
  whether it loads as Lucia / Jason and whether anything of the swap stays in it.
- [ ] (fix round 1) Lock outfit switched on as Lucia / Jason: `loader.log` says once "play as a Model Changer model
  first"; after Mandy it starts guarding her look.
- [ ] (fix round 1) Never wanted and Freeze wanted level both on: Freeze does not bring stars back while Never wanted
  is on; after Never wanted off, Freeze holds its level again.
- [ ] (fix round 1) Greyed Cross-action lists (Explode myself, Trick, Door, All windows, Nearest vehicle, Last used
  vehicle, Add / Remove cash / bank): Left / Right and Cross do nothing; they stay greyed.
- [ ] Stats Menu and Consumables Menu: every row is greyed with "(not available on PC yet)"; nothing changes the save.
- [ ] `loader.log` has no "unknown native" line for SET_MAX_WANTED_LEVEL, ABSOLVE_PED_BY_FACTION,
  SET_WANTED_ACTION_INHIBITED, CHANGE_PLAYER_TO_PED, IS_PLAYER_SWITCH_IN_PROGRESS, CHARACTER_IS_SWITCHING,
  IS_CUTSCENE_PLAYING, IS_SCREEN_FADED_OUT, HAS_ROUTE_IN_GPS_SLOT, GET_EQUIPPED_OUTFIT_FOR_PED,
  REQUEST_OUTFIT_FROM_PED, APPLY_INVENTORY_ITEM_TO_PED or RELEASE_OUTFIT.

## Task 8f2: Bodyguard, Fun and Particles menus

Commit 1 ("fix: allow worldsmith's extra trailing slots"): Vehicle Menu > Extras > Auto-drive to waypoint (driver) is
ported with Worldsmith's autopilot. It was greyed in 8c only because Worldsmith stops it with CLEAR_PED_TASKS in four
argument slots while the native map says 3; the project now allows Worldsmith's extra trailing slots.

Checks (all PENDING):
- [ ] Set a waypoint, sit in a car as the driver, switch Auto-drive to waypoint on: the car drives itself to the
  waypoint; `loader.log` says `autopilot: driving you to the waypoint <x>, <y>`.
- [ ] Switch it off while driving: you get control back at once (the drive task is cleared), `loader.log` says
  `autopilot off`, and there is no refusal for CLEAR_PED_TASKS (no "unknown native" or "refused" line for it in
  `loader.log`).
- [ ] On with no waypoint: `autopilot: no waypoint set on the map`, nothing moves; on foot: `autopilot: get in a car
  first`; switching off after either does nothing.
- [ ] Unload while it drives: the drive task is cleared before the core unloads.
- [ ] `loader.log` has no "unknown native" line for TASK_VEHICLE_DRIVE_TO_DESTINATION or CLEAR_PED_TASKS.

Commit 2 ("feat: bodyguard, fun and particles menus"): the three menus are filled with Leonida's rows. Ported: the
Bodyguard Menu's Spawn bodyguard(s) (with Count), Delete all bodyguards, Kill all bodyguards, Invincible and Attack my
target; the Fun Menu's Slow motion (the Self Menu's row: one shared time scale) and Alien & UFO > Back to my
character (the Player Model Menu's swap back). Every other row, and the whole Particles Menu, is greyed with its
reason. Guards are Worldsmith's soldier, carry no weapon and do not follow (the group natives are not named in
Worldsmith's source).

Checks (all PENDING):
- [ ] Bodyguard Menu > Spawn bodyguard(s) with Count 2: two soldiers appear one after the other around you (about
  3 and 4 m out), standing on the ground; `loader.log` says `bodyguards: 2 made`; no "unknown native" or "refused"
  line for SET_PED_COMBAT_INFO, SET_PED_RELATIONSHIP_GROUP_HASH, SET_PED_COMBAT_ATTRIBUTES,
  SET_BLOCKING_OF_NON_TEMPORARY_EVENTS or SET_RELATIONSHIP_BETWEEN_GROUPS.
- [ ] Count 8, Spawn: eight guards; a second Spawn while they are still being made is refused with "a ped is still
  spawning". Note whether guards stand still where they were made (expected: they do not follow).
- [ ] Shoot at the guards: with Invincible on (the default) they take no damage; switch it off, they can be hurt;
  switch it on again, they are invincible again.
- [ ] Attack my target (on by default): aim at a pedestrian and shoot (or punch one): the guards on foot attack that
  ped; `loader.log` says `bodyguards: <n> sent at the player's target`; no "unknown native" line for
  GET_ENTITY_PLAYER_IS_FREE_AIMING_AT, GET_PLAYER_TARGET_ENTITY, GET_MELEE_TARGET_FOR_PED, IS_PED_SHOOTING,
  HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY, IS_ENTITY_A_PED, REGISTER_TARGET or TASK_COMBAT_PED. Only aiming without
  shooting sends nobody. With no guards, the loader log shows no attack lines at all.
- [ ] Kill all bodyguards: every guard drops dead; `bodyguards: <n> killed`.
- [ ] Delete all bodyguards: the guards (dead or alive) vanish; peds spawned from the Object Spooner stay. Pressed
  again: `no bodyguards (Spawn bodyguard(s) first)`.
- [ ] Object Spooner > Remove Entities > Delete everything spawned also deletes the guards.
- [ ] Unload with guards alive and Invincible on: the guards stay in the world (not deleted) and can be hurt again
  (Invincible was switched off by the unload).
- [ ] Fun Menu > Slow motion 50%: time slows; the Self Menu's Slow motion row is a separate row on the same scale: pick
  75% there, the game runs at 75%. Off on both: normal speed. Unload with either on: normal speed. (Superseded by
  fix round 1 below: the two rows are now one value.)
- [ ] Fun Menu > Alien & UFO > Back to my character after Player Model Menu > Model Changer > Mandy: you are Lucia /
  Jason again, as with the Player Model Menu's row.
- [ ] Every greyed row in the three menus shows " (not available on PC yet)" and does nothing when pressed.

Fix round 1 ("fix: spooner rows spare guards, shared slow motion"). Checks (all PENDING):
- [ ] Spawn two guards and one Object Spooner soldier. Object Spooner > Remove Entities > Delete last object removes the
  soldier, not a guard; Delete all objects then logs `spooner: nothing spawned by the menu is left` and the guards
  stay; Delete everything spawned removes the guards.
- [ ] Object Spooner > Settings > Freeze spawned objects on, then Spawn bodyguard(s): the new guards are not frozen
  (they turn and fight with Attack my target); guards there before Freeze was switched on are not frozen either.
- [ ] Spawn bodyguard(s) twice (Count 2): after the second press there are still two guards (the first two vanish
  before the new ones appear); `loader.log` shows `spooner: deleted 2`. A press while a guard is still spawning logs
  `a ped is still spawning` and removes nobody.
- [ ] Kill all bodyguards with no guards logs `no bodyguards (Spawn bodyguard(s) first)`.
- [ ] Self Menu > Movement > Slow motion 75%: open Fun Menu, its Slow motion shows 75%. Pick 50% there: the Self row
  shows 50% and the game runs at 50%. Pick Off on either: both show Off and the game is at normal speed and stays
  there (nothing re-applies a scale).
- [ ] Unload with Slow motion on: normal speed; `loader.log`'s reset count counts it once.

## Task 8f3: Misc and Debug menus

Commit "feat: misc and debug menus": the Misc Menu (without its VI-Patches page, which Task 8g fills; a greyed
placeholder row keeps its place) and the Debug Menu are filled with Leonida's rows. Ported: Misc Menu > Time while
menu is open (SET_TIME_SCALE, the Slow motion rows' native), and the Debug Menu's menu-only rows (Preview,
Remember submenu rows). Every other row is greyed with its reason; nothing new is drawn on screen.

Checks (all PENDING):
- [ ] Misc Menu > Time while menu is open > Slow motion: with the menu open the game runs at a quarter speed; close
  the menu: normal speed at once; open it again: slow again. `loader.log` has no "unknown native" or "refused" line
  for SET_TIME_SCALE.
- [ ] With it on Slow motion, open the menu during a cutscene or while the screen is faded (the menu is hidden then):
  the game is not slowed.
- [ ] Self Menu > Movement > Slow motion 75% and Time while menu is open on Slow motion: menu open, quarter speed;
  menu closed, 75%. Time while menu is open back to Off with the menu open: 75% at once.
- [ ] Unload with Time while menu is open on Slow motion and the menu open: the game is at normal speed after the
  unload.
- [ ] Debug Menu > Preview: the toggles, sliders and list move and do nothing in the game; Sub Menu shows Depth 2;
  Info shows v0.6. Change Toggle, Int slider and Sub Menu > Nested toggle, then Reset preview values: they show
  their starting values again (Toggle Off, Toggle (on by default) On, Int slider 50, Float slider 25, Signed slider
  0, List Medium, Nested toggle Off).
- [ ] Debug Menu > Navigation > Remember submenu rows Off: leave a submenu on a lower row and open it again: it opens
  on its first row. On again: it opens on the row you left.
- [ ] Misc Menu: View & Camera, Screen Effects, Effects Menu, ESP, ViceOnline Menu (with Session options), VI-Patches
  Menu, Mission Replay and Overlay Menu rows are greyed with " (not available on PC yet)" and do nothing when
  pressed; Debug Menu > Notification Menu, ESP, Sounds, Textures, Search this page (R3) and Button hints likewise.

## Task 8g: IPL, VI-Patches, Game Mods and XML Community menus

Commit "feat: ipl, vi-patches, game mods and xml community menus": the IPL Menu, the Game Mods Menu (Radio Menu,
TV Menu, Web Browser), the XML Community Menu and the Misc Menu's VI-Patches page (replacing the 8f3 placeholder)
are filled with Leonida's rows. No row of them has a Worldsmith-named native, so every row is greyed with its
reason and calls nothing: no IPL native (IPL Menu), no radio or audio native (Radio Menu), the first-release
exclusions (TV Menu, Web Browser), file reading in Task 9 (XML Community) and the no-game-patch ruling (VI-Patches;
the PS5-only patches say "PS5-only patch; not applicable on PC").

Checks (all PENDING):
- [ ] IPL Menu: the 12 places, All IPLs and Unload / back are greyed with " (not available on PC yet)"; pressing
  them does nothing (the player does not move, nothing loads) and `loader.log` shows no native call for them.
- [ ] Game Mods Menu: Radio Menu opens Options (Radio on foot (headphones), Volume (%) 100) and Leonida Player
  (Shuffle), all greyed; TV Menu and Web Broweser (phone app) are greyed (Web Browser drawn On, Leonida's default); the game's
  radio is unchanged.
- [ ] XML Community Menu: Teleport Menu, Outfits, Garage, Model favorites, Spooner maps and Spooner vehicles are
  greyed and do nothing; no file under xml/ is read (no xml line in `loader.log`).
- [ ] Misc Menu > VI-Patches Menu opens a page of 18 greyed rows (FPS ... Close game fix); none changes the game.
  FPS, Resolution, PS5 Pro preset, Ultrawide, Skip intro logos and Close game fix end in " (PS5 only)", the others
  in " (not available on PC yet)".
- [ ] Every top-level menu opens a page with rows; Animations Menu shows one greyed row "Built at run time in Leonida
  (not available on PC yet)" that does nothing (Settings Menu: see Task 9a).
- [ ] Unload after opening these menus: nothing to undo; `loader.log` shows the usual reset count.

## Task 9a: saved settings (config.json) and language.json

Commit "feat: leonida v0.6 settings file compatibility": Leonida v0.6's `config.json` (CONFIG.md) and `language.json`
(TRANSLATING.md) at `mods\yoobe\config\config.json` and `mods\yoobe\lang\language.json`. The Settings Menu has
Load on start, Save settings, Load saved settings, Delete saved settings, Saved settings and Language.

Checks (all PENDING):
- [ ] With no `config\config.json`: the game starts as before; Settings Menu > Saved settings says "No saved
  settings"; nothing is written under `config\` until a Settings row is pressed.
- [ ] Self Menu > God mode On, Misc Menu > View & Camera > FOV moved (if available), then Settings Menu > Save settings:
  Saved settings says "Saved N setting(s)"; `config\config.json` is sorted, 2-space indented, about 176 keys;
  `loader.log` has "config: N setting(s) saved". A key added by hand (e.g. `"unknownFutureKey": 7`) or a `menu*` theme
  key is still there after a second save.
- [ ] Restart (Load on start Off): God mode is Off, nothing applied. Load saved settings: God mode On again (natives on
  the script thread, as a press); Saved settings says "Loaded N setting(s)".
- [ ] Load on start On, Save settings, restart: ~10 s of game after the menu starts the settings apply;
  `config\config.applying` exists for ~60 s of game, then is removed (`loader.log`: "config.applying removed").
- [ ] Crash guard: with Load on start On, close the game within 60 s of the start load (or leave
  `config\config.applying` in place by hand). Next start: nothing applied, `loadOnStart` is `false` in the file,
  `loader.log` says "config.applying found", and Saved settings shows "Saved settings not loaded: the game closed
  last time right after loading them".
- [ ] Delete saved settings: the file is first copied to `config\config.json.old` (then `.old2`, ...);
  `config\config.json` keeps only the `menu*` theme keys (`{}` if none); Load on start shows Off. On a broken
  `config.json`, Delete backs it up the same way, writes `{}` and Saved settings says it was not valid JSON.
- [ ] Crash guard with a read-only `config\config.json` (and `config\config.applying` present): nothing is applied,
  `config.applying` stays (`loader.log`: "config.applying kept"), every start stays guarded until the file is
  writable again.
- [ ] A broken `config.json` (e.g. a trailing comma): Load and Save do nothing and leave the file as it is;
  `loader.log` gives the line and column ("not valid JSON at line L, column C").
- [ ] A `config.json` (or `language.json`) put directly in `mods\yoobe\` is moved into `config\` (`lang\`) at the
  next start. If `config\` already has one, that one stays and the incoming file is kept next to it as
  `config.json.old` (then `.old2`, ...); nothing is deleted.
- [ ] `lang\language.json` from `tests/data/language.json`: God mode, Vehicle Menu, Full heal show in Spanish; Settings
  Menu > Language says "texts loaded: 6"; `loader.log` says 1 translation without the menu's name was left in English.
  A broken `language.json`: the menu stays English and Language says "language.json is not valid JSON".
- [ ] Player Model Menu > Lock outfit is never set from the file (no key), and loading the file says nothing about
  needing a model.

## Task 9b: community XML files and slot files

Commit "feat: leonida v0.6 xml and slot files": Leonida v0.6's community XML files (XML_COMMUNITY.md, Part D) at
`mods\yoobe\xml\<kind>\<name>_by_<author>.xml`, the six XML Community pages and the old `.cfg` files.

Checks (all PENDING):
- [ ] Start with no `xml\` folder: `xml\teleports\`, `outfits\`, `garage\`, `favorites\`, `spooner\maps\` and
  `spooner\vehicles\` are made empty; no file is written under them until a Save or Export row is pressed.
- [ ] Copy the samples from `tests/data/xml/` into their folders. XML Community Menu > each page: Reload folder says
  "files: 1"; the entry reads "<name>  by Tester". Pages open from Teleport Menu > Saved locations, Player Model Menu >
  Model favorites (XML), Outfit presets > Saved outfits (XML) and Object Spooner Menu > Saved maps / Saved vehicles
  (XML) are the same pages.
- [ ] Teleport page: pressing the sample location moves the player there (in a car: the car with them). A second file
  with a name sorting first (e.g. `A spot_by_Tester.xml`) is listed first after Reload folder.
- [ ] Save current position: a new `xml\teleports\Location X Y Z_by_<author>.xml` (author from
  `config\teleport_author.txt`, else `Player`); Reload folder says "saved: <file>"; pressing again without moving says
  "already saved"; moving a bit and pressing at the same rounded spot writes `... (2).xml`. No `.tmp` file is left.
  The file opens in a text editor in the loader's layout (`<Teleports version="2">`, `%.2f` position, `%.1f` heading).
- [ ] Outfits page: with a Model Changer model played (Player Model Menu), an outfit file for that model with a base
  puts the outfit on; its items are not put on (`loader.log` says how many). An outfit for a model not on the Model
  Changer is listed disabled with the reason.
- [ ] Outfits > Export the 20 preset slots with two used preset slots: two new `Outfit slot N_by_<author>.xml` files;
  pressing again writes nothing new ("already there: 2"). With no used slot: "no used preset slot to export".
- [ ] Model favorites page: the sample list opens a page of its models; a playable model plays when pressed, the others
  are disabled "(not on the PC Model Changer)".
- [ ] Garage, Spooner maps and Spooner vehicles pages: entries are listed, disabled "(not available on PC yet)", and
  pressing them does nothing.
- [ ] Hostile files: a file over 64 KB, one with `<!DOCTYPE`, one cut in the middle and one with bad UTF-8 in a name:
  the game does not hang or crash; the page counts them ("files (bad ones: loader.log): N") and `loader.log` names each
  with its line, column and reason.
- [ ] Old files: put `outfits.cfg`, `garage.cfg`, `theme.cfg`, `layout.cfg`, `vipatch.cfg` in `config\`. At start
  `loader.log` names each one as found and not read; none is changed, moved or deleted. Outfit presets > Presets file
  and Vehicle Menu > Garage file say "... kept, not read on PC (slots in memory)".
- [ ] No save-game file changes after any of the above.

## Task 10a: late release of slow script tasks, no-replace XML writes

- [ ] A spawn or Give all weapons that takes longer than the wait (first spawn of a model on a cold disk): if
  `loader.log` shows `script task: <command> is still held; it is released on script thread N once the game finishes
  it`, a later line `script task: released <command> (it finished after the wait)` follows, and further spawns work
  (no `int3` crash after many of them).
- [ ] XML Community Menu > Teleport Menu > Save current position, move, and save again: the second file is
  `... (2).xml` and the first file is unchanged.

## Final review fixes: quitting the game, hot reload

Checks (all PENDING):
- [ ] Quit the game normally (in-game quit, then the launcher closes) with the menu installed: no crash dialog or
  Windows Error Reporting entry for the game, darner's log shows a clean exit, and `loader.log` ends cleanly (its
  last line is an ordinary line, no exception or crash note).
- [ ] Load on start On: start the game, wait for the start load, then hot-reload the core within 60 s of it.
  `loader.log` shows `config: menu stopped cleanly (core reload) within 60 s of loading at start: config.applying
  removed`, the new core does not log `config.applying found`, `config\config.json` keeps `"loadOnStart": true`, and
  the new core loads the settings again ~10 s later.

## NativeDB: Self Menu

Rows enabled from the ScriptHook VI NativeDB (docs/leonida-features.md Part F) with Leonida's call arguments (Part G).
Checks (all PENDING):
- [ ] Self Menu > Health & body > Clean player: get bloody (take a few hits or a fall), muddy (roll in dirt or run
  through mud) and wet (swim, then step out), then press Clean player: blood, dirt and wetness are gone at once. The
  port makes only these three clearing calls (CLEAR_PED_BLOOD_DAMAGE, CLEAR_PED_ENV_DIRT, CLEAR_PED_WETNESS); Leonida's
  two other calls for the row are not ported. With no blood, dirt or wetness nothing visible happens and nothing
  breaks.
- [ ] Auto-clean On: take damage until blood shows, walk through mud: within about half a second the blood and dirt are
  gone again, and keep going while it is on. The port clears only blood and dirt (every 500 ms): swim and step out,
  the clothes stay wet. Auto-clean Off: blood and dirt stay again.
- [ ] Auto-clean On, then unload or hot-reload the core: `loader.log` counts it in `features: N row(s) switched off
  before unload`, and until it is switched on again (or loaded from saved settings) blood stays on the player.
- [ ] Self Menu > Abilities > Body, look, sound > Clear blood: get bloody and muddy, press Clear blood: the blood is
  gone, the dirt stays (the port makes only CLEAR_PED_BLOOD_DAMAGE).
- [ ] Self Menu > Health & body > Infinite breath On: dive and stay under water well past the normal breath time (the
  normal time first, with the row Off): no drowning, no damage from lack of air. Leave the water and come back: still
  no drowning. Off: dive again, the breath runs out after the game's normal time (not at once, not never). The port
  sends SET_PED_MAX_TIME_UNDERWATER 100000.0 while on (again every 2 s) and -1.0 once on Off, Leonida's two values.
- [ ] Infinite breath On, then unload or hot-reload the core: `loader.log` counts it in `features: N row(s) switched off
  before unload`, and the next dive runs out of breath after the normal time.
- [ ] Self Menu > Health & body > Wet clothes up to (% of body): on dry land pick 25, then 50, 75 and 100: the clothes
  look wet up to about a quarter, half, three quarters and all of the body (the port sends SET_PED_WETNESS_HEIGHT with
  0.4975, 0.995, 1.4925 and 1.99, again every second). Stay still for a minute: the wetness stays. Pick Off: the
  player is dry at once (CLEAR_PED_WETNESS). Leonida makes one more call after the height that the port does not; if
  the clothes do not look wet at all, report it.
- [ ] Wet clothes at 75, then unload or hot-reload the core: `loader.log` counts it in `features: N row(s) switched off
  before unload`, and the player is dry.
- [ ] On a loading screen (no player) press Clean player and Clear blood, switch Auto-clean and Infinite breath on and
  pick a Wet clothes height: no crash, no native refused.
- [ ] `loader.log` has no "unknown native" or refused-call line for CLEAR_PED_BLOOD_DAMAGE `0x5A5BA7E8701DD98A`,
  CLEAR_PED_ENV_DIRT `0x597BAD5A9A7A26AA`, CLEAR_PED_WETNESS `0x255BC181638DF889`, SET_PED_MAX_TIME_UNDERWATER
  `0xD7261ADD945BD73A` or SET_PED_WETNESS_HEIGHT `0x2DA8E55FBB349BB8`.
- [ ] If any of these rows does something other than its name says (the ped dies, drowns at once, is pushed, changes
  look, or the game crashes), switch that row off, note which press did it and report it: the NativeDB name (or the
  Leonida value passed to it) is then wrong for this build.

## NativeDB: Weapon Menu

Give weapon is built from Leonida's own weapon table (`src/features/weapon_table.h`); each row gives with Worldsmith's
GIVE_WEAPON script task, as Give all weapons does (Task 8s). This supersedes the Task 8b line above that lists Give
weapon as greyed. All other Weapon rows this task looked at stay greyed (reasons in the menu).
- [ ] Weapon Menu > Give weapon opens a page with 14 categories: Pistols, Revolvers, Submachine Guns, Shotguns, Assault
  Rifles, Tactical Rifles, Sniper Rifles, Machine Guns, Launchers, Explosives, Special, Melee, Sports, Equipment. Each
  opens a list of weapon names (Pistols: Duke 1922 ... Scorpio Nipper .38, 8 rows; Melee 28 rows). Names with "&"
  read "Hawk & Little .38" (no "&amp;"). If PIN / UNPIN did not resolve, every weapon row is greyed with the
  script-task reason.
- [ ] Give weapon > Pistols > Duke 1922 with no pistol owned: within a second or two the pistol is in the player's
  hand with full ammo; `loader.log` says `weapons: Duke 1922 in hand, ammo full`. Press it again: no new give (it is
  owned), it is drawn again and the ammo topped up.
- [ ] One row from each category (for example Revolvers > Wortham WCR1, Shotguns > Kozlov KVGA-12, Launchers >
  Hauners H-AT, Explosives > Frag Grenade, Melee > Machete, Sports > Basketball, Equipment > Flashlight): each is
  given and drawn, or `loader.log` says `weapons: the game refused <name> (the give task finished, the weapon is not
  owned)` or `weapons: <name> not given: <reason>` (the task failed or timed out) and nothing else happens. Report
  every refused or not-given name with its line (Leonida's table also lists items the game may refuse, such as Hauners H-AT Homing and the Arcade
  weapons).
- [ ] Owning Schlamm DW-9 (or another long gun of Worldsmith's LONG list outside its WEAPONS set), give a long gun
  of that list that is not owned (Tactical Rifles > Hillinger M306): the owned long gun is drawn first, about 0.8 s
  later the new one is given and drawn (Worldsmith's step before a long gun, people.rs:690-696, as Give all weapons
  does). Then open the weapon wheel: note whether the gun owned before is still there or was dropped. Leonida's own
  step here is different and is not ported: before a melee or sports item, and again on a failed give, it sends an
  owned item of the same slot class to storage (menu 0x6e06f / 0x6e37a, through a game call with no identified
  native). So also give two melee items in a row (Melee > Machete, then Melee > Crowbar) and two sports items
  (Sports > Basketball, then Sports > Football): note whether the first is dropped, kept or the second refused, and
  report it.
- [ ] Owning a long gun (for example Tactical Rifles > Hillinger M306), give a long gun that is not in Worldsmith's
  LONG list (for example Shotguns > Girardi AZ1200): the port takes no step first for it (Worldsmith's step is only
  for its LONG list). Then open the weapon wheel and record whether either gun was lost: the one owned before, the
  new one, both or neither.
- [ ] Press two weapon rows quickly: the second says `weapons: still giving <first name>` and is not given; press it
  again after the first one is in hand: it is given.
- [ ] On a loading screen (no player), press a weapon row: nothing happens, no crash.
- [ ] Refill clip, Invisible weapon, Night vision on aim (L2) and All weapons & variants stay greyed with their new
  reasons (Refill clip: Leonida's ped-only call has no trusted native; Invisible weapon: its value is not determined;
  All weapons & variants: built from the game's data at run time).

## NativeDB: Vehicle Menu

Rows enabled from the ScriptHook VI NativeDB (docs/leonida-features.md Part F) with Leonida's call arguments (Part G):
Extras > Car on fire, Extras > Keep engine on and Extras > Next seat (Task 8c listed them greyed). Every other Vehicle
row this task looked at stays greyed; No visual damage, Fix engine, Auto flip, Door, All windows, Destroy
body and Extras > Shuffle seat (animated) have new reasons (in the menu and in Part C). (Lock doors was ported later, in
Worldsmith-parity phase 2.) Vehicle spawning stays off.
Checks (all PENDING):
- [ ] MUST PASS: Vehicle Menu > Extras > Car on fire On, in a car: the car the player is in catches fire at once
  (START_ENTITY_FIRE with Leonida's 1.0, 0, 0). Off: the fire goes out (STOP_ENTITY_FIRE with 0, 0). If the car does
  not burn, or Off does not stop the fire, Car on fire must be greyed again: report it at once. If the car blows up
  before Off, that is the game's fire; note how long it took.
- [ ] Car on fire On, then get into another car (within about 2 s): the new car catches fire too, the old one keeps
  burning (Leonida applies it to each car in use). A car that is already burning is not set alight again
  (IS_ENTITY_ON_FIRE first) and is not tracked. Off: only the car the port set alight last is put out, if it still
  exists; a car that was burning already when the row looked at it keeps burning, and if the car set alight is gone
  (blown up and cleared, or despawned) nothing is sent.
- [ ] Car on fire On while sitting in a car that is already burning: nothing new happens; Off: the fire is not put
  out by the port (the game's own fire carries on).
- [ ] Extras > Keep engine on On, in a car with the engine off: the engine starts (Worldsmith's SET_VEHICLE_ENGINE_ON
  1, 1, 0). Get out and walk away: the engine keeps running (SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED 1). Off, get
  back in and out: the engine stops as the game normally does. Off is sent only to the car the row last held, and
  only if that car still exists: if it was blown up and cleared, nothing is sent (not even to the car in use). Leonida also changes the car's lights here; the port
  does not, so the headlights stay as they were.
- [ ] Extras > Next seat, driving a car with free seats: the player moves at once (no animation) to the next free
  seat (passenger seat 0 first, normally the front one); press again: the next free seat, round to the driver's seat.
  A seat with a passenger in it is skipped. In a one-seat car or a full car nothing happens and `loader.log` says
  `next seat: no free seat in this car`. Only passenger seats 0 .. 14 are looked at (Last used vehicle's limit); in a
  vehicle with more seats, from passenger seat 15 or above nothing happens and `loader.log` says
  `next seat: the player is not in one of this car's seats`.
- [ ] Next seat is a partial port: Leonida's call ps5:0x6c3ee80 (ped, 51, ...) before the move is not ported (its
  native is not identified). From the driver's seat with the front passenger seat free, Next seat: the player stays
  in the passenger seat (does not shuffle back); if they shuffle back, report it.
- [ ] Car on fire, Keep engine on and Next seat on foot, and on a loading screen (no player): nothing happens, no crash.
- [ ] Car on fire and Keep engine on On in a car, then unload or hot-reload the core: `loader.log` counts them in
  `features: N row(s) switched off before unload`; the fire goes out and the engine stops when the player leaves.
- [ ] Start the game in a car with Keep engine on saved Off (config.json `"extrasKeepEngineOn": false`): the engine
  is not touched (no start, no stop) when the settings load.
- [ ] `loader.log` has no "unknown native" or refused-call line for IS_ENTITY_ON_FIRE `0x31DA83C1E4283C8E`,
  START_ENTITY_FIRE `0x5BB297DD3B238BE7`, STOP_ENTITY_FIRE `0x3BF3E1677C6F8AE2`,
  SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED `0x17C5DC7CEAB64580`, SET_PED_INTO_VEHICLE `0x61E3F9C208A4F29D`,
  GET_SEAT_PED_IS_USING `0xDDD5FF1AB18934A8`, GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS `0xEA19D1F9563AA0E3` or
  IS_VEHICLE_SEAT_FREE `0x355B131B1FAD3E4E`.
- [ ] If any of these rows does something other than its name says (the player is thrown out, lands in a wrong or
  occupied seat, the car is deleted, the player burns, or the game crashes), switch the row off, note which press did
  it and report it: the NativeDB name (or the Leonida value passed to it) is then wrong for this build.

## NativeDB: World / Teleport / Wanted

Rows enabled from the ScriptHook VI NativeDB (docs/leonida-features.md Part F) with Leonida's call arguments (Part G):
World Menu > Time Menu > +1 hour and -1 hour, and Teleport Menu > Teleport to vehicles > Last used vehicle (Task 8e
listed them greyed). Every other World, Teleport and Wanted Level row this task looked at stays greyed; Crimes add no
stars, Police difficulty, Nearest vehicle, Nearest: type, Nearest: not closer than (m), Reveal map (fog of war), the
six Clear area rows, All nearby peds, Pick nearby peds, Freeze traffic, Ghost traffic (hidden cars), Open doors
(parked cars) and Push cars away have new reasons (in the menu and in Part C).
Checks (all PENDING):
- [ ] World Menu > Time Menu > +1 hour at about 13:45: the game clock shows 14:45 (minutes and seconds kept, not reset
  to :00). -1 hour: back to 13:45. At 23:xx, +1 hour gives 00:xx; at 00:xx, -1 hour gives 23:xx. The day does not
  change (watch the date on the phone or the map, if the game shows one).
- [ ] +1 hour with Freeze time on: the clock jumps one hour and stays frozen there. With Sync with console clock on,
  the next second puts the PC's time back (that row sets the clock every second).
- [ ] After +1 hour the Hour and Minute rows still show what they showed before (Leonida updates them; the port does
  not). Moving Minute then sets the clock to the Hour row's value, as before.
- [ ] Teleport Menu > Teleport to vehicles > Last used vehicle, Driver (Left / Right picks, Cross runs): get out of a
  car, walk away 50 m or more, Cross: the player is in the driver's seat of that car at once (no animation). With
  someone at the wheel (a passenger left there by the game, or a friend in the car), note what happens to them.
- [ ] Last used vehicle with a ped in the target seat (Driver with someone at the wheel; Passenger is only sent to a
  free seat): report whether the player is seated or not, and where the other ped ends up. The port sends
  SET_PED_INTO_VEHICLE once and has no follow-up. Leonida's follow-up is not ported: after its move (helper menu
  0x5c99e sets var 0x1287a0 = 1 at menu 0x5ca33 and saves x, y at 0x1287b8 / 0x1287bc and the car object's float
  +0x78 at 0x1287c0) its main tick (menu 0x28c61-0x28e6a) retries SET_PED_INTO_VEHICLE while the seat is free (helper
  0x5ea6b at menu 0x28cc8), when its counter is 15 moves the other ped out beside the car (helper 0x5eac0 at menu
  0x28e12, then helper 0x5e809, ps5:0x6b753e0), and when the counter reaches 31 puts the player at the saved x, y,
  +0x78 (helper 0x5c7c2 at menu 0x28e6a). So on PC, if the game does not seat the player at once, nobody moves: no
  retry, nobody is moved out, the player is not put beside the car. That outcome is expected; report it all the same.
- [ ] Last used vehicle, Driver, with a car the game gives no seat layout (if there is one): Leonida moves nobody
  then (seat -99 at menu 0x5cc61-0x5cc67 when its seat count, helper menu 0x5ee68, is 0); the port does not read
  that count and always sends seat -1 for Driver. If the player ends up somewhere odd, report the car.
- [ ] No on-screen message after +1 hour, -1 hour or Last used vehicle: Leonida's feedback message (helper menu
  0x5c645: rdi 3 at menu 0x547a and 0x5ca6c, rdi 6 at menu 0x295af) is not ported; a failure is only in `loader.log`.
- [ ] Last used vehicle, Passenger: the player is put in the first free passenger seat (the front one first, as
  Leonida's seat search). In a full car or a one-seat bike: nothing moves and `loader.log` says "no free passenger
  seat". Already sitting in that very seat (e.g. Driver while driving the last car): nothing happens.
- [ ] Last used vehicle is a partial port: Leonida's call ps5:0x6c3ee80 (ped, 51, ...) before the move is not ported
  (its native is not identified, as in Next seat). As Passenger with the driver's seat free: the player stays in the
  passenger seat (does not shuffle to the wheel); if they shuffle, report it.
- [ ] Last used vehicle when the last car was destroyed and cleared away, or right after loading a save before using
  any car: nothing moves and `loader.log` says "no last used vehicle". Leonida's fallback (putting the player next to
  something that is not a car) is not ported: if the player had last used a non-car (a bike counts as a vehicle; a
  horse or other ride, if the game has one, may not), note what happens.
- [ ] +1 hour, -1 hour and Last used vehicle on a loading screen (no player): no crash; Last used vehicle moves nobody.
- [ ] Unload or hot-reload the core after using these rows: nothing is undone and `loader.log` does not count them in
  `features: N row(s) switched off before unload` (they are actions).
- [ ] `loader.log` has no "unknown native" or refused-call line for GET_CLOCK_HOURS `0x3D4E6E6637D30DF7`,
  GET_CLOCK_MINUTES `0x47DC2440B1E9DDCE`, GET_CLOCK_SECONDS `0x9D4A0F7F49EFE541`, GET_PLAYERS_LAST_VEHICLE
  `0xF4F4E615D069188D` or SET_PED_INTO_VEHICLE `0x61E3F9C208A4F29D`.
- [ ] If any of these rows does something other than its name says (the clock jumps to 01:00 or another wrong hour,
  the date changes, the player is put into a different car than the last one, into an occupied passenger seat, is
  thrown out, or the game crashes), note which press did it and report it: the NativeDB name is then wrong for this
  build.

## NativeDB: Player Model / Bodyguard

Row enabled from the ScriptHook VI NativeDB (docs/leonida-features.md Part F) with Leonida's call arguments (Part G):
Bodyguard Menu > Animations (play on bodyguards) > Face, scenarios, voice > Scenario (Task 8f2 listed it greyed). It
plays on the player only, as Leonida's does (Leonida's scenario never uses Play on). Its exit is the port's own, not
Leonida's: the port remembers the player ped it started a scenario on (only if the start was not refused). Cross on
Scenario again while that same ped is the player sends Worldsmith's player-task clear CLEAR_PED_TASKS (ped, 1, 0)
instead of starting another; with another player ped (a Player Model swap, or a respawn if it gives a new ped handle)
Cross starts the picked scenario instead. Reset / unload send that clear only while the player is the ped the scenario was started
on, and forget it either way.
Leonida's Stop scenario row stays greyed (its native is not identified). Every other Player Model and Bodyguard row
this task looked at stays greyed; the animation, face clip, stop, walk style, Say ouch, Give weapon to guards, Follow
me, Revive and Walk me to waypoint rows have new reasons (in the menu and in Part C). No clip plays on PC:
TASK_PLAY_ANIM has no NativeDB entry. Leonida's animation tables are in `src/features/animation_table.h`.
Checks (all PENDING):
- [ ] MUST PASS: Bodyguard Menu > Animations (play on bodyguards) > Face, scenarios, voice > Scenario: move Left /
  Right (nothing happens), then Cross on "Smoke": the player starts the smoking scenario where they stand (with its
  enter animation) and keeps it up (duration -1). Cross on Scenario again (any entry): the player stops the scenario
  and can walk. If the player does not stop, Scenario must be greyed again: report it at once.
- [ ] MUST PASS: start a scenario, then hot-reload the mod (or unload it): the player stops the scenario, and
  `loader.log` counts it in `features: N row(s) switched off before unload`. Unload with no scenario started: nothing
  is sent and it is not counted.
- [ ] Start each of the 11 entries in turn (Cross to start, Cross again to stop): Smoke, Arms crossed, Wait, Phone,
  Stand, Sit ground, Sit + phone, Lean + phone, Lean wall, Sit ground 2, Lean wall 2; note any entry that does nothing
  or plays something other than its name. Lean wall needs a wall behind the player; note what it does in the open.
- [ ] While a scenario runs, push the left stick: note whether moving ends it (this is the game's behaviour, not
  something the port does). If it does, and the player is still the same ped handle (no Player Model swap, and no
  respawn that gave a new handle, since the start), the next Cross on Scenario still sends the stop (the port has no is-in-scenario check, so it does
  not know the player left), which clears whatever task the player has then; the Cross after that starts a scenario
  again. If the player ped has changed since the start, that Cross starts the picked scenario instead (no stop).
- [ ] Start a scenario, then switch to another model with Player Model (the player is then another ped): the next
  Cross on Scenario starts the picked scenario on the new model at once; it does not first clear its tasks. Start a
  scenario, switch model with Player Model, then hot-reload or unload: nothing is sent to the borrowed model and
  `loader.log` does not count Scenario in `features: N row(s) switched off before unload`.
- [ ] Start a scenario, die and respawn, then Cross on Scenario: note whether it starts a scenario (the respawned
  player is a new ped handle) or only stops one (the same handle: the clear is sent, as above). Either is expected;
  report which, and any crash.
- [ ] Scenario while driving, swimming, falling or in a cutscene: Leonida checks first (ped helper menu 0x9adad with
  helpers menu 0x5bae8 / 0x5c049, the capacity check menu 0x61d96, and var 0x182d10 == 0) and the port does not; note
  what the game does (most likely ignores the task); report any crash or the player being pulled out of a car.
  Leonida's own scenario flag var 0x182d0c is replaced by the port's remembered player ped; its reset check
  ps5:0x6cc7e20 is not ported.
- [ ] Scenario on a loading screen (no player): nothing happens, no crash; the next Cross with a player behaves as
  before (a stop if the port started a scenario on that same player ped, otherwise a start).
- [ ] Restart the game with config.json saved after picking a scenario: no scenario starts on load (a Cross list is
  never applied from the settings).
- [ ] `loader.log` has no "unknown native" or refused-call line for TASK_START_SCENARIO_IN_PLACE_HASH
  `0xEDD6EAB0ADB4ABC9` or CLEAR_PED_TASKS `0xE9500D321E10C3ED`.
- [ ] If Scenario does something other than its name says (the player is teleported, killed, made to wander off or
  attack, or the game crashes), note the entry and report it: the NativeDB name or a Leonida value passed to it is
  then wrong for this build.

## NativeDB: Fun / Particles / Object Spooner

Rows enabled from the ScriptHook VI NativeDB (docs/leonida-features.md Part F) with Leonida's call arguments (Part G):
Fun Menu > Light aura and Aura range m, and Fun Menu > Nearby peds & vehicles > Everyone flees (Task 8f2 listed them
greyed). Light aura draws a light on the player every frame with DRAW_LIGHT_WITH_RANGE at Leonida's intensity (4.0)
and colours; its position comes from GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS (the player plus 0.5 m up), which stands
in for Leonida's own read of the player's matrix, and its Rainbow / Strobe / Police timing runs on the port's own
frame counter (Leonida's is halved in some game states). Everyone flees sends SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME for
the player every frame while on; nothing is sent when it goes off. Every Particles Menu row and every other Fun and
Object Spooner row stays greyed; 28 have new reasons (in the menu and in Part C). Fireworks is greyed on purpose:
its call matches a trusted native, but the link from the row to it was read by hand.
Checks (all PENDING):
- [ ] MUST PASS: Fun Menu > Light aura: pick White: a white light surrounds the player (lighting the ground and
  nearby walls, best seen at night), follows them as they walk, run, swim and drive, and goes out at once on Off.
  Pick Red, Blue, Green: the light takes that colour. If nothing lights up, or something other than a light happens
  (fire, explosion, crash), Light aura must be greyed again: report it at once.
- [ ] MUST PASS: Light aura on, then hot-reload the mod (or unload it): the light goes out (it is drawn per frame;
  nothing is left behind). Unload with the aura Off: nothing is sent.
- [ ] Light aura: Rainbow cycles smoothly through the colours (about a 3-second cycle at 60 fps); Strobe flashes
  white on and off about 4 times a second; Police alternates red and blue about 4 times a second. Note the rates seen
  and the frame rate (they follow frames, not time).
- [ ] Aura range m: with White on, move it from 6 to 1 and to 30: the lit area shrinks and grows. At Off, moving it
  changes nothing.
- [ ] Light aura on a loading screen or during death / respawn: no crash; the light returns when the player is back.
- [ ] MUST PASS: Fun Menu > Nearby peds & vehicles > Everyone flees: on, near pedestrians: they run away from the
  player (and keep running while it stays on). Off: new pedestrians stop fleeing (those already running may keep
  running: that is the game's own behaviour). If peds do something else (attack, freeze, die) or the game crashes,
  Everyone flees must be greyed again: report it at once.
- [ ] MUST PASS: Everyone flees on, then hot-reload the mod (or unload it): peds stop being told to flee (they calm
  down as the game lets them); `loader.log` counts the row in `features: N row(s) switched off before unload`; no
  native is sent for it. With the row off, unload sends nothing for it.
- [ ] Everyone flees: note whether drivers flee too (abandon or speed off) and whether police or story characters
  are affected; report it either way (the NativeDB says "random peds").
- [ ] These rows have no config.json key (CONFIG.md names no Fun key): after a restart Light aura is Off and
  Everyone flees is off, and nothing is sent for them until pressed.
- [ ] `loader.log` has no "unknown native" or refused-call line for DRAW_LIGHT_WITH_RANGE `0xF206D80B2D261FB3`,
  GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS `0x4F1ED7B7E7660CD7` or SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME
  `0xD0E214F52A3E6759`.
- [ ] Greyed rows: Particles Menu (all 13), Fireworks, Drunk mode, Lightning strike (aim), Lightning storm, Waypoint
  blasts, Meteor shower, Clear effect, Show spawned on map, Remove leftover map icons, Drop stash bag, Cash in bag and
  the four animal rows show their new reasons and do nothing when pressed.

## NativeDB: Misc / Debug / Consumables / IPL / Game Mods

Rows enabled from the ScriptHook VI NativeDB (docs/leonida-features.md Part F) with Leonida's call arguments (Part G):
Misc Menu > View & Camera > Camera > Camera shake and Shake amount (Task 8f3 listed them greyed). Picking Hand or
Drunk sends SHAKE_GAMEPLAY_CAM with Leonida's shake name (its table at menu 0xd4e28) and intensity Shake amount x 0.1
(default 10, so 1.0); a new pick, a changed amount or Off first sends STOP_GAMEPLAY_CAM_SHAKING(1), and only for a
shake this session started. Partial port: Leonida also calls ps5:0x6b1c0a0 argc 0 at menu 0x99ae2 before each new
shake (between the stop and the shake; result ignored), and every 30 frames (counter var 0x11a348) calls it again at
menu 0x99b22-0x99b4c and starts the shake again when bit 0 of the result is 0; that handler is linked low only and not
identified on this build, so both are left out, and a shake the game ends by itself (a cutscene, a camera change)
stays ended until the row is picked again. Every other Misc, Debug, Consumables, IPL and Game Mods
row stays greyed; 151 have new reasons (in the menu and in Part C). The VI-Patches No Vignette reason no longer names
the hash 0x8D8F3FA93F9BF140, which came from the rejected PS5-to-Xbox order alignment.
Checks (all PENDING):
- [ ] MUST PASS: Misc Menu > View & Camera > Camera > Camera shake: pick Hand: the gameplay camera sways gently like a
  hand-held camera, on foot and in a vehicle. Pick Drunk: the sway becomes the slow drunk wobble. Pick Off: the camera
  is steady at once. If nothing shakes, or something other than the camera shakes or changes (the screen colour, the
  player, a crash), both shake rows must be greyed again: report it at once.
- [ ] MUST PASS: Shake amount: with Hand on, move it from 10 to 30: the sway gets clearly stronger; to 1: barely
  visible. With Camera shake Off, moving it shows nothing, and the next pick uses the new amount.
- [ ] MUST PASS: Camera shake on, then hot-reload the mod (or unload it): the camera is steady afterwards;
  `loader.log` counts the row in `features: N row(s) switched off before unload`. With Camera shake Off, unload sends
  nothing for it and does not count it.
- [ ] Camera shake on, then aim, enter first person, enter a vehicle, start a cutscene, die and respawn: note whether
  the shake stays, ends or comes back (the port does not restart a shake the game ended; picking the row again
  restarts it). Report what is seen; no crash.
- [ ] These rows have no config.json key (Part C names none): after a restart Camera shake is Off and nothing is sent
  for it until picked.
- [ ] `loader.log` has no "unknown native" or refused-call line for SHAKE_GAMEPLAY_CAM `0xAFADFAD6264CE4B9` or
  STOP_GAMEPLAY_CAM_SHAKING `0x6F049A061F21BC2D`.
- [ ] Greyed rows show their new reasons and do nothing when pressed: Misc Menu > FOV, Reset FOV, Driving camera,
  First person in vehicles, Top-down / Wardrobe / Orbit cam, Post Effects Camera Menu (all four), Screen Effects (all
  six), Effects Menu (all 13 sliders), ESP (NPC ESP, Ped model names, Vehicle names, Object model hashes; same in Debug
  Menu > ESP), Overlay Menu FPS and Frame time, VI-Patches No Vignette; Debug Menu > Notification Menu (all 10),
  Action (plays a sound), Sounds, Textures (Blips, Images, Animated); Consumables Menu (all 79); IPL Menu (12 places and
  All IPLs); Game Mods Menu > Radio on foot, Volume, Shuffle.

## Leonida's tables: Teleport

Task 3 of the Leonida's-tables plan: Teleport Menu > Places, Strip clubs, Nightclubs and Secrets are built from
Leonida's data table (`src/features/leonida_tables/places.h`; docs/leonida-tables.md sections 2 and 3; Part C and
Part F of docs/leonida-features.md). Places: 50 category submenus "<name> (<count>)" (1,563 places); Strip clubs: 4
places; Nightclubs: 9 places; Secrets: 26 category submenus (566 secrets). Every place row works; Map locations (clubs,
stores ...) stays greyed (Leonida builds it from game memory). How a place row moves the player: a place with a height
(all but 16) uses Teleport to saved position's move (Worldsmith's saved-position return): the player (or the car) is
put at the table's x, y, z at once, keeping the current heading; a car is put on its wheels. Nothing is held and
nothing waits for the area to load. The 16 places with no height (z -100000.0 in the table, e.g. the Hunting Spots and
VYB) use the Teleport to waypoint teleport (ground probe from 1000 m, settled after 2 s). Partial port: Leonida also
requests collision and loads interiors before placing the player; the port does not, because those natives are not
tied on this build. Labels are the table's English strings (Leonida shows the game's own text when the game has it);
Leonida's focus calls, its own probe, its road-node step for a car and its on-screen message are not ported.
Checks (all PENDING). For every place below: note the label, where the player ends up, whether the area around is
fully drawn, and whether the player stands or falls.
- [ ] MUST PASS, an interior place: Places > Strip Clubs (4) > Delights Cabaret, done from across the map, starting
  where the target area is not loaded:
  lands on solid ground at the named place; never falls through or into the void (inside the club, on its
  floor; not under it, not in an empty or black room).
- [ ] MUST PASS, a rooftop place: Places > Bars & Clubs (155) > Rico Huxley Hotels Rooftop Bar (about 184 m up), done
  from across the map, starting where the target area is not loaded:
  lands on solid ground at the named place; never falls through or into the void (on the roof terrace, not on
  the street below).
- [ ] MUST PASS, an interior place in another region and category: Places > Nightclubs (9) > NINE1NINE, done from across
  the map (not from Delights Cabaret's area), starting where the target area is not loaded:
  lands on solid ground at the named place; never falls through or into the void (inside the club, on its
  floor; not under it, not in an empty or black room).
- [ ] If any MUST PASS fails, or any place below drops the player under the map, into the sea far from it, or
  inside an empty or black interior: report the page, category and label at once. Its entries get greyed (for a
  failing interior or rooftop place, every place of that kind is greyed until collision and interior loading can be
  ported).
- [ ] Places: the last entry, Utilities (61) > LPL Substation - Wild Hog Point.
- [ ] Places, an outdoor place: Activities (8) > Basketball Hoop: standing on the court, not on a roof above it.
- [ ] Places, a place with no height: Hunting Spots (7) > Big Pine Hunting Spot: as Teleport to waypoint (dropped
  2 m above the ground, settles after 2 s; `loader.log` has the `teleport: to x, y` line), standing on the ground.
- [ ] Places, a UTF-8 label: Gun Stores (26) > Martez Empeños shows the "ñ" (not a box or "Ã±"), and Food & Drink
  (294) > Down Time Café shows the "é". Food & Drink: scroll to the last of its 294 rows and select it: it teleports.
- [ ] Strip clubs: the first entry, Delights Cabaret, and the last, Jack of Hearts Bar (both inside a club). This page
  has no outdoor and no rooftop place.
- [ ] Nightclubs: the first entry, Doigt d'Or - South Vice-Dale County, and the last, VYB Bar; NINE1NINE
  (a MUST PASS above); VYB (no height: the ground-probe teleport). Outdoor place: none clearly outdoors on this page (VYB lands
  outside, on the ground at its x, y). This page has no rooftop place.
- [ ] Secrets: the first entry, Cards: America's Next Top Hooker Trading Cards (23) > Angel (bronze), and the last,
  Viewpoints (28) > Viewpoints (viewpoint, 189 m) (a high place: on the viewpoint, not below it).
- [ ] Secrets, an outdoor place: Statues (44) > Andrews Antiques (classical statue, 19 m); a rooftop place:
  Viewpoints (28) > Piker Financial Center (viewpoint, 244 m). An underwater one: Discoverables (114) > Discoverables
  (gold coin) (z -28.8): note whether the player lands on the sea bed or at the surface.
- [ ] Secrets, the UTF-8 category: Cards: Vice City Club de Fútbol (27) shows the "ú".
- [ ] A far place (across the map): note whether the player stands at once or falls a little while the area loads;
  falling through the floor fails the check above.
- [ ] In a car: Places > Strip Clubs (4) > Delights Cabaret and Activities (8) > Basketball Hoop with the player
  driving: the car goes along, keeps its heading and lands on its wheels (an interior with a car: report what happens).
- [ ] Select a no-height place (VYB), then within 2 s select another place or Teleport up: the newer move wins; nobody
  is left frozen in the air.
- [ ] Map locations (clubs, stores ...) is greyed and shows its reason; selecting it does nothing.

## Leonida's tables: models

Task 4 of the Leonida's-tables plan: Player Model Menu > Model Changer, Object Spooner Menu > Spawn Entity Into World >
Peds & animals and Bodyguard Menu > Pick model (Model Changer list) list Leonida's 1,664 models
(`src/features/leonida_tables/models.h`, `src/features/model_pages.h`; docs/leonida-tables.md section 4; Part C and
Part F of docs/leonida-features.md): 17 category submenus "<name> (<count>)", from Main Characters (2) to Pedestrians:
Women (119); Model Changer and Pick model also have a greyed Favorites row first (Leonida's starred list, not ported).
Worldsmith's Mandy and Vicki are now Model Changer > Story Characters (389) > Mandy / Vicki, and Worldsmith's soldier
is Peds & animals > Police & Uniformed Services (151) > Navy Combat (M). Partial port: the rows do Worldsmith's
actions with Leonida's list (Model Changer: the play-as swap of Task 8f1; Peds & animals and the guards: the spooner
spawn of Task 8d, CREATE_PED as a script task); Leonida's own natives for them are not identified on PC. Labels are
the table's English strings (Leonida shows the game's own text for some models and "* " before favourites). Pick model
chooses the model the next Spawn bodyguard(s) makes (with no pick: Worldsmith's soldier, as before).
Checks (all PENDING). For every row below note the label, what appears, and whether `loader.log` says why if nothing
does.
- [ ] MUST PASS, a human on Model Changer: Player Model Menu > Model Changer > Story Characters (389) > Mandy (on foot,
  no mission, no cutscene): the player becomes that model; Back to my character returns you (Lucia / Jason again, the
  model ped gone).
- [ ] MUST PASS, an animal on Model Changer: Model Changer > Animals: Dogs (43) > American Foxhound: the player becomes
  that model; Back to my character returns you. If the game refuses it, `loader.log` says why and nothing is left
  behind; report what happened (a crash or a stuck player fails the check: the animal rows get greyed).
- [ ] MUST PASS, a ped on Peds & animals: Object Spooner Menu > Spawn Entity Into World > Peds & animals > Police &
  Uniformed Services (151) > Navy Combat (M): it appears beside you (about 3 m, on the ground).
- [ ] MUST PASS, an animal on Peds & animals: Peds & animals > Animals: Dogs (43) > American Foxhound: it appears
  beside you.
- [ ] Model Changer, the first and the last row: Main Characters (2) > Lucia Caminos and Pedestrians: Women (119) >
  Yoga Sport (F): the player becomes that model (or, for Lucia, note what the game does), then Back to my character.
- [ ] Peds & animals, the first and the last row: Main Characters (2) > Lucia Caminos and Pedestrians: Women (119) >
  Yoga Sport (F): each appears beside you; `spawn-journal.txt` gets `try 6b13b6b43f959856` / `ok ...` and
  `try 201823ead37caaba` / `ok ...`.
- [ ] MUST PASS, Pick model: Bodyguard Menu > Pick model (Model Changer list) > Story Characters (389) > Mandy, then
  Spawn bodyguard(s); then Animals: Dogs (43) > American Foxhound, then Spawn bodyguard(s): each time the guards appear
  as that model beside you, and the game keeps running (no crash, no freeze). If either fails, Pick model's rows go
  back to greyed (with the reason), and guards are Worldsmith's soldier again; report the model and what happened.
- [ ] Pick model, the first and the last row: Bodyguard Menu > Pick model (Model Changer list) > Main Characters (2) >
  Lucia Caminos, then Spawn bodyguard(s): the guards are that model (`loader.log`: "bodyguards: next guards are
  Lucia Caminos"); then Pedestrians: Women (119) > Yoga Sport (F) and Spawn again: the old guards go, the new ones are
  that model. A pick spawns nothing by itself.
- [ ] Pick model, the animal of the MUST PASS above (American Foxhound): with Attack my target on, note whether the
  dogs attack the player's target.
- [ ] Model Changer: pick Mandy, then at once (before she appears) Vicki: `loader.log` says "a model change is still
  under way"; only Mandy appears, once.
- [ ] Peds & animals, delete: an animal from Peds & animals is recorded as a spawned ped (SpawnKind::Ped), so Object
  Spooner Menu > Remove Entities > Delete last object, Delete all objects and Delete everything spawned remove it
  (IsObject covers everything but bodyguards), and Delete spawned animals does not (ruling R14: left as is,
  disclosed): expect that, and report if the animal stays after Delete everything spawned.
- [ ] Beach & Tourists (165) has two pairs of rows with the same label ("Local Beach Pop (F) #2" and "Local Beach Pop (M)
  #2" each appear twice, with different models: Leonida's data). Expect two rows with the same name; they are not a
  bug.
- [ ] Peds & animals: two rows at once: the second logs "spooner: a ped is still spawning" and makes nothing.
- [ ] A model the game refuses (if one is found, e.g. a Workers or Beach row): `loader.log` says "not a valid person
  here" (Model Changer) or "that model is not a valid ped here" (Peds & animals); no crash. Report the label.
- [ ] Labels with UTF-8: Story Characters (389) > José Bermúdez shows the "é" and "ú" (not boxes).
- [ ] Favorites (first row of Model Changer and of Pick model) is greyed and shows its reason; selecting it does
  nothing.

## Soft swap

Soft swap plan, Task 5: Player Model Menu > Soft swap (the story keeps working) (`src/features/soft_swap.cpp`,
`soft_swap_win.cpp`, the page in `src/features/player_model.cpp`; `docs/soft-swap-map.md`; Part C and Part F of
docs/leonida-features.md). In-game fix 3: the page is three choices, the port's own design at the user's request: **Character
to change** (Lucia; Jason says he is not on PC yet), **Change into** (a model picker without the animals, which only
stores the pick; **Chosen** shows it) and **Swap now (then load a save)**, which plays as the chosen model and switches the
swap on in one step, so Lucia uses that body while she stays the story protagonist. Then load a save from the pause menu
(don't quit the game) to see it. **Undo swap** puts everything back (and your own character). It is one of the two features that write game data (the other is the mod shop's paint respray) (user's
permission, 2026-12-09), and only two DATA fields: Lucia's model-map slot (u32) and the body's model info +0x60 (u64),
both found by signature each time the game loads. Each write is a compare-and-swap from the original value, journaled
and undone: never game code, never the save. Like Leonida, the two fields are re-asserted each tick while the swap is on,
but only from their original value (a third value is left alone and shown in Status).

Partial port (disclosed): the port never writes the voice fields, so Lucia keeps the picked model's walk & voice
(Keep the model's walk & voice stays greyed); Leonida's keep-look is ported by the outfit only (not Leonida's head read (PS5 game function 0x985520, not on PC): the body's face may stay the protagonist's. It needs the script-task functions, acts once per new body ped (a new player handle whose info is the body) and does not fight later outfit changes the game makes on the same ped. The game may save the worn outfit; keep-look now does this on PC too. The undo paths do no keep-look.); the body model's request (every 150 ticks) and release (at a switch-off) are ported with the Xbox natives REQUEST_MODEL / SET_MODEL_AS_NO_LONGER_NEEDED chosen by purpose (the PS5 identities are inferred), and after a menu reload or unload the model stays requested until the game drops it;
Jason is in the Character list but not on PC yet (Swap now says so); switch-on applies at once; a refused Swap now leaves
the swap off and Status shows why; Undo swap is never refused. Leonida's own risk remains: if the game unregisters the
body's info while the swap is on, Lucia's map entry is lost until a restart (game data, not the save).

**Keep a save from before the swap; don't overwrite it while swapped.** The port writes no save, but the game's own
autosave (or a manual save) made while the swap is on may keep state from then; the MUST PASS below checks that such a
save still loads as Lucia.

"The core log" below means the core's lines in `loader.log`. Checks (all PENDING). Take a save you can load again first.
- [ ] MUST PASS: Soft swap: Character to change = Lucia, Change into a human (e.g. Story Characters (389) > Mandy), Swap now, pause menu > load a save: Lucia shows the new body.
  - In-game fix 1: after the switch-on, and again after the save load, send back the "soft swap watch:" lines from
    loader.log. "(the body)" means the swap took (the game built the player from the body's info); "(Lucia's own)"
    means the game built Lucia from her own model, so the swap did not take; "(other)" is some third info; "(none)" is
    no ped yet.
  - In-game fix 2: after the save load, look for `soft swap keep look:` lines in loader.log:
    - at the switch-on: `soft swap keep look: body outfit <hex> saved`;
    - after the load: `soft swap keep look: new body ped, putting its own outfit back (<hex>)`. It is logged when the
      wear starts, not when it succeeds. A failed wear shows as `outfits: outfit <hex> not applied` and is not retried
      on that ped;
    - `soft swap keep look: could not put the body's outfit back` is a failure (600 tries refused, then given up).
    - The check for the face: after the load, does the body's face stay Lucia's? Report it either way.
- [ ] MUST PASS: with the swap on, a story mission starts and plays.
- [ ] MUST PASS: Undo swap and load a save: Lucia is herself again.
- [ ] MUST PASS: with the swap on, unload or reload the menu: Lucia is herself again after a save load.
- [ ] MUST PASS: with the swap on, unload the mod (and separately hot-reload it): the core log shows the soft swap undo lines, and after a save load Lucia is herself again.
- [ ] MUST PASS: with the swap on, let an autosave happen (or save); then Undo swap (or restart without the mod) and load that save: Lucia loads as herself, no crash, no broken outfit.
- [ ] The Soft swap page, in order: Character to change (Lucia / Jason), Change into (a submenu of Leonida's model
  categories, no "Animals: ..." one), Chosen ("none yet: pick one in Change into" until you pick, then the model's
  name), Swap now (then load a save), Undo swap, Keep the model's walk & voice (greyed with its reason), Tip ("keep a
  save from before the swap; load from the pause menu"), Status.
  Shops & items on a model (on the Player Model page) shows "need Soft swap". The menu cannot go back by itself after a
  pick: press Back; Chosen and the log line "Soft swap: <name> chosen" confirm it.
- [ ] The first thing to check after Swap now: Status reaches "ON for Lucia: now load a save" (the switch-on waits up to
  about 5 s for the game to build the new body; if it cannot, Status says "could not switch on: <reason>", the log has
  one "soft swap refused: could not switch on: ..." line, and nothing was written). If a switch-on is refused after the
  play-as, you stay as the new character with no swap; the next Swap now or Undo swap goes back to your own character first.
- [ ] Swap now while a swap is on and the new play-as would be refused (a cutscene, a mission, a car): the old swap stays on
  and Status gives the reason. If the earlier swap's undo leaves a field: "could not undo the earlier swap: restart the game".
- [ ] Status texts: before anything "off"; after a good Swap now "ON for Lucia: now load a save"; after Undo swap
  "Lucia off (load your save)", or "Lucia off: 1 field left (restart the game)" if the game changed a field meanwhile
  (report it); Undo swap with no swap on "off (was not on)".
- [ ] Refusals (Status shows the reason, the log has "soft swap refused: ..."): Swap now with nothing chosen ("none yet:
  pick one in Change into"); with Jason selected ("Jason: not on PC yet (Lucia only for now)"); busy, right after a
  model pick ("busy, try again", log "outfits req 9 refused: busy ..."); a model the game will not make
  ("... could not make her here" or "not a valid person here"). Nothing is written and a save load shows Lucia unchanged.
- [ ] Swap now while you play as someone (Model Changer): it goes back to your own character first, then plays as the
  chosen model. Swap now over a swap that is on switches it off first, then swaps again.
- [ ] Refusal, still Lucia: if the chosen model somehow leaves the player as Lucia, Status says "change model first (you
  are Jason / Lucia)" and the swap stays off.
- [ ] Refusal, Model Changer while on: with the swap on, pick another model on Model Changer (and, if you have XML
  favorites / outfits, one of those): it is refused with "Soft swap body: switch the swap off first"; Undo swap first,
  then pick. Back to my character is not refused.
- [ ] Core log lines on a good switch-on: "soft swap ON: Lucia 0x... -> body 0x...", then one line each for
  "map slot 0x...: ... -> ..." and "info 0x... +0x60: ... -> ...". On switch-off: "soft swap undo: ..." lines for both
  fields and "soft swap undo: Lucia: 2 of 2 fields restored". If a field changed meanwhile: "soft swap: ... is ..., not
  ours" or "undo: ... left alone"; report them.
- [ ] Hot reload or unload with the swap on: "soft swap: menu reload / unload, undoing it" and the undo lines above, in the
  core log, before the core stops.
- [ ] With the swap on and the story running for a while (a mission, a cutscene, a save load, a fast travel): no
  crash, no freeze, no T-pose body, Status stays "ON for Lucia: now load a save" (or shows a one-line reason if a third
  value is seen: report it).
- [ ] The save: after the swap is switched off and a save is loaded, save, quit and load again: Lucia is herself (the
  swap wrote nothing to the save).

If any MUST PASS fails (or the game crashes, freezes or leaves Lucia changed after the undo): Swap now goes back
to greyed. Report it with `loader.log` (the soft swap lines), the model you picked, the Status text, when
it happened (switch-on, save load, mission, switch-off, unload), and whether a restart brought Lucia back (the
documented risk: a lost map entry lasts until a restart).

## Mask checks (read-only)

Under Player Model Menu > Soft swap > Mask checks (read-only). Three checks for the Character mask research
(docs/character-mask-map.md section 6). They only read the game: no memory is written, no outfit or model changes, and
nothing is saved. Each line they write to the loader log starts with `mask check:`. A row that is greyed says which
target the core did not find (also logged once at load as `mask check: ... not found`); send that line instead.

- [ ] **P1, Dump looks.** (1) As Lucia, press Dump looks (P1). (2) Play as Mandy (Player Model Menu > Model Changer), then
  press Dump looks (P1) again. The dump also logs `script handle ...` next to the ped's `+0x9c` handle (`equal` or
  `differ`): that line settles whether the two are the same number. Send both sets of `mask check:` lines (header, items, tag groups, and the kit definition
  lines for "heads" and for any slot the list does not name). Expected: a `player: handle ...` header, `appearance items N`,
  one `item i slot ... kit ... variant ...` line per item, `tags group ...` lines including the tone `0x0e56e910`, and
  `kit ... def slot ... variants ...` plus `variant ... assets ...` for the heads kit. Two lines are expected and are not
  errors: `Lucia's own ped: not dumped` (only while you are a borrowed ped) and `persistent-character ped: not dumped`.
- [ ] **P2, Watch rebuilds.** Switch it on (`mask check: watch on: ...` appears within a second), then play through, in
  any order: load a save, die, a cutscene, start a mission, switch to Jason and back, buy clothes in a shop, save and
  reload. Switch it off at the end (`mask check: watch off`). Send every `mask check:` line. Each `change:` line shows the
  ped pointer, its handle, info pointer, model key, the heads kit, the first kit in a slot the list does not name (the hair
  candidate), the item count, and the flags `dead`, `arrested`, `loading`, `switching` (1 = yes). At most 20 lines a
  second are written; if more happen you get one `mask check: N changes not logged` line after things go quiet. The
  switch is off at every start and is not saved. A cutscene has no flag here (IS_CUTSCENE_PLAYING is not corroborated
  in NativeDB): tell us when each one started and ended.
- [ ] **P3, Dump model infos.** Press Dump model infos (P3). Send the `model info ...` lines: 0x300 bytes each for Lucia,
  Mandy (cs_mandy) and Jason, as 16-byte rows. A model that is not loaded says `not loaded`: play as Mandy first, then
  press it again.
- [ ] MUST PASS: with all three used, nothing changed in the game: your character, outfit and saves are as before. If
  anything did change, report it at once and grey the rows out.

## Mod shop

Vehicle Menu > Customize, Paint and Stance & wheels (docs/mod-shop-map.md). All PENDING. Changes are live only: the mod
shop writes nothing to the save or the car's inventory, so a saved car comes back stock after a save load (report it if
it does not). Everything is free: money never changes.

Start: core log lines `resolved item_component ...` ... `resolved vt_decal ...` (13 lines; a `missed <name>` line greys
only the rows that need it), then `mod shop: parts (...) live; paint (...) live; changes are live only`. Once, on the
first change: `mod shop: game calls run on ...` (whether the script thread is the game window's thread; report it).

Test these first:
- [ ] **MUST PASS** Max upgrades: get in a car, Vehicle Menu > Customize > Shops for this car > a shop > `Max upgrades`
  (each shop page has its own; see "Mod shop: real shops" below). The car gets that shop's top parts, no crash. Log: `mod shop: Max upgrades (<shop>): N
  part(s) installed over M slot(s) ...`. Press it again: `0 part(s) installed` (a shop's parts no longer replace each
  other).
- [ ] **MUST PASS** Primary colour: Paint > Colour, move the slider a few steps. The body colour changes each step. Log:
  `mod shop: respray (stride 0x38): K part(s) -> <hash>`. Report whether trim or a second colour changed with it.
- [ ] **MUST PASS** One body part: Customize > (a slot, e.g. Front bumper or Exhaust) > pick an option. That part
  changes; the row shows `fitted`, the stock option shows `stock`. Then pick Stock: the stock part is back.
- [ ] **MUST PASS** Stock after the `offr` (One-Eyed Willie's) bumper bar (the bug of 2026-12-11): Customize > Front bumper > a `Bumf Offr`
  part (the bar), then Stock: the car has its stock bumper again, not no bumper. Log: `... stock part(s) another change
  took off put back` when the game had taken the stock bumper off.
- [ ] **MUST PASS** Stock after Lights front 1 / wheel Option 1 / a bonnet on Furia and Banshee (the bug of 2026-12-12:
  Stock said `emptied` but the part stayed) gives the original look. Each fit logs `list n -> m; added ...; removed
  ...`; each Stock logs `mod shop: stock check: ...`, which says `matches stock` (when only that slot was changed). If
  not, send the log. Press Stock before driving away or letting the car stream out: streaming forgets what the fits
  added. After Max upgrades, a per-slot Stock may still show `extra` (other slots stay changed): use Reset to stock for a
  full return.
- [ ] **MUST PASS** Wheels: Stance & wheels > Wheel design (Customize) > pick a rim. The wheels change, no crash.
- [ ] **MUST PASS** Reset to stock (Stance & wheels): after the four above, the car is stock again (parts, wheels,
  livery, paint). Log: `mod shop: reset to stock: ...`. A second press says the shop has not changed this car.

Then:
- [ ] Without a car: Customize shows `Max upgrades (get in a car first)`; Colour, Finish and Reset to stock show
  `(get in a car first)` and do nothing. Get in a car: they turn on within a second.
- [ ] Customize right after the game starts: `Max upgrades (reading the game's part lists, a few seconds)`, then the
  slots appear. Report how long it took (core log `mod shop: catalog: ...` line).
- [ ] Slot and part names: slots show Leonida's names (Front bumper, Body kit, Roof attachments, Bonnet catches,
  Interior rollcage, Stickers windows side, Interior props ...); in All parts, parts show `<name> - <shop names>`. Report each
  `More parts 0x...` and `Option n (unnamed)`, with the car, and what the slot changes on the car.
- [ ] Shops: on a car you know, Customize > `Write part data to the log (for shop names)`, then send `loader.log`
  (the `mod shop dump:` lines): it is read to find which shop sells each part. Say which shops the car has in the game
  (e.g. Comet7: Euroform Automotive, Rideout Customs, One-Eyed Willie's, an Ultimate Edition shop).
- [ ] Finish: each of the seven list entries changes the finish; report which game finish each name gives (the order
  is unproven).
- [ ] Rainbow paint on, Rainbow speed 1, then 10: the colour cycles slower, then faster. Off: the last colour stays.
  Reset to stock brings the stock paint back.
- [ ] Respray colours (by name): the names roughly match the colours (Red #..., Blue #...).
- [ ] Wraps & liveries (gold): pick a livery and a `(decal)` entry: each shows on the car.
- [ ] Change cars: Customize lists the new car's slots; Reset to stock on the old car (get back in) still restores it.
- [ ] Get out and leave the car, let it despawn (drive far away), come back in another car: no crash.
- [ ] Hot reload and unload with a changed car: no crash; the car keeps its look (the mod does not undo on unload).
- [ ] Save, quit and load: the car is stock again (live only). Report if any change was saved.
- [ ] Greyed with a reason (no path on this build): Paint types (pearl, flake), Body trim (gold, carbon), the stance
  sliders, Tail light tint (?) and Headlight tint (?).

If a MUST PASS fails (a crash, a car that stays broken after Reset to stock, a frozen game): report it with
`loader.log` (the `mod shop:` lines), the car, and the row; grey that row again (paint rows: Colour, Finish, Rainbow,
Respray colours; parts rows: Customize, Wheel design, Wraps & liveries).

## Mod shop: real shops

Vehicle Menu > Customize, now listed by the game's real shops (docs/mod-shop-shops-plan.md, docs/mod-shop-shops-map.md).
Branch `feat/mod-shop-shops`. The installed build is 72256a5 (the real-shops mod shop + the Stock fix); the standard
parts on shop pages and the 8 slot names (Ruling R16b, below) are not installed yet. All PENDING. Layout of Customize:
`Shops for this car` (one row per shop, the specialist first: `<name> (specialist) - N parts`; each shop page has
`Max upgrades` for that shop, greyed with `this shop sells no upgradable parts for this car` when it has none, then
that shop's slots; a car or bike shop's page also lists the standard parts every car / bike shop sells (shop 11 / 16,
Ruling R16b), in the game's order, and N counts them; Max upgrades still takes only the shop's own parts), `All parts` (every slot; each part shows the car's shops that sell it, `no shop for this car`
when only other shops sell it, or `no shop` when no shop does), `Parts no shop sells` (only when some part has no
shop) and `Write part data to the log (for shop names)`. Wheel design and Wraps &
liveries now include the shared parts. The respray slot is left out (paint stays on the Paint pages).

Start: core log line `mod shop: catalog read: ... N mod sets, N kits, N unresolved names` (a note after it means the
mod-set or kit type was not found and the shared parts are left out; report it). A model with several game records
logs once per record chosen: `mod shop: model ... has N records; using ... (k of n fitted parts in its own list);
candidates: 0x...: k of n fitted, own N; ...` (every record with its score, the chosen one marked `(chosen)`; the
record that matches most fitted parts wins, then the longer own list).

From the plan:
- [ ] Comet7: `Shops for this car` shows Euroform first, with the shop count from the table in the plan.
- [ ] Primo: Rideout first; its donk rims show under Rideout.
- [ ] A truck (Bison): Wasteland first. A bike (Sanchez): Dirt Merchants first, and no car shops.
- [ ] **MUST PASS** Max upgrades in one shop changes only parts from that shop; pressing it twice installs nothing.
- [ ] The metal-bar bumper shows under One-Eyed Willie's Auto Shop (not Rideout).
- [ ] Stockyard Speedshop and Coastal Auto Care: do their parts match the real Ultimate Edition shops? Report.

From the memory map:
- [ ] Dump of the vehicle record (0xD0 bytes) and a part record (0x48 bytes): +0xA0, +0xB8 and +0x40 give the plan's
  numbers (Primo: serves 0x020000000EFD, specialist bit 0; primo_bonnet_01: bit 11). Send the log lines.
- [ ] The scan finds the mod sets and kits: the log counts (the data has 1,339 mod-set names and 29 kits), and how many
  of the car's mod-set names resolve (Primo: 136).
- [ ] One mod set: its part count and first hashes match its parts.
- [ ] A model with several game records (Aleutian or Buffalo): the log's `candidates:` line lists every record with
  its score and marks the one used, once per record chosen; the shops it lists fit the car.
- [ ] One of the 14 cars no shop serves (e.g. Coquette): `Shops for this car` lists the shops that sell its own parts
  (its served set is 0: the part-data dump shows +0xA0 = 0 / `serves 0x0`); `All parts` shows those shops.

Also:
- [ ] Max upgrades in a shop that does not serve the car (if one can be reached): it refuses and says why.
- [ ] Wheel design shows rims of every style the car's shops sell (shared parts too), not only the car's own.
- [ ] Wraps & liveries shows shared liveries as well; pick one: it shows on the car.
- [ ] Respray does not appear as a part slot in Customize; Paint > Colour still works.
- [ ] Reset to stock after Max upgrades in two shops: the car is stock again.
- [ ] `Parts no shop sells` appears only on a car that has such parts.
- [ ] No visible stutter the first time Vehicle Menu > Customize opens for a car.
- [ ] Max upgrades in a shop: note whether it picked the car's own part or a generic (shared) one in each slot; report
  slots where a car-specific part should have won.

Standard parts on the shop pages and slot names (2026-12-13, Ruling R16b; the user saw 4 transmission choices in the
game's specialist shop, the menu's Euroform page showed 1). A car served by no standard-parts shop logs once
`mod shop: no standard-parts shop serves this car; shop pages show only each shop's own parts`.
- [ ] On a car shop page Transmission shows 3 levels plus stock; Max upgrades leaves performance parts at the shop's
  own level until the level order is known. (Transmission 1 / 2 / 3 are the parts' places in the game's list, not
  their levels: report which one the game's real shop marks as fitted after fitting each from `All parts`.)
- [ ] The 8 new slot names show: Exhaust colour, Hood material, Front bumper material, Rear bumper material, Mirror
  material, Roof material, Spoiler material, Trim material.

Stock and Reset with the game's own remove (2026-12-13, Ruling R17: REMOVE_VEHICLE_CUSTOM_ITEM 0xBAF45734DD937C4E;
docs/mod-shop-map.md). PENDING, not installed yet. Each Stock line ends `; n item(s) off with the game's remove,
checked in 250 ms`; about 250 ms later the log says `mod shop: stock via game remove: a off by REMOVE, b replaced by
the stock part's install` (plus `mod shop: REMOVE left <def>=<item>@<slot> on; used remove-slot` for a part the native
left on, and `mod shop: REMOVE also took <def>=<item>@<slot> off` for a child item it took along) and then `mod shop:
stock check: ...`. Report the a / b numbers: a = 0 with b > 0 means the stock part's install did the work, not REMOVE. A line `REMOVE_VEHICLE_CUSTOM_ITEM was refused` or `no item hash to pass to the game's remove` means the old way
was used: send the log.
- [ ] **MUST PASS** Stock after Lights front 1 / bonnet / wheel Option 1 on the Furia gives the original look at once;
  log says `stock via game remove` (and `stock check: matches stock` when only that slot was changed). Drive away and
  come back (the car streams out and in): the part is still gone.
- [ ] Reset to stock after several parts (bumper, exhaust, lights): the car is stock again at once; log `stock via game
  remove` or `REMOVE left ... used remove-slot`, then the stock check.

## Drift mode

Vehicle Menu > Drift (`src/features/drift.cpp`, `drift_math.cpp`; design `docs/superpowers/specs/2026-12-11-drift-mode-design.md`,
natives `docs/drift-mode-map.md`). Extras > Drift mode (low tyre grip) is the same switch. No game memory is written;
two natives are inferred and user-approved (SET_VEHICLE_FRICTION_OVERRIDE, IS_PED_ON_ANY_BIKE), and two unnamed ones
are approved for the Checks page only. All checks PENDING.

**Reworked 2026-12-11** after the first test (the grip rows changed nothing, slides started by themselves, a slide
could not be steered). Now only the driver starts a slide (a handbrake tap while steering), and Drift holds it by
setting the car's direction of travel each tick: throttle sets the angle, the stick sets where the nose goes. It works
with the tyres at full grip; no grip native is used unless Checks > Drift uses grip from picks one.

Inputs: the throttle, steering and handbrake are read from the pad (RT, left stick, RB) and the keyboard (W, A/D,
Space) together; a held key counts as full and wins over the stick. Nothing is read while the menu is open or the
game window is not in front. The speed push stops at 90 % of the car's top speed.

Drift's lines in loader.log start with `drift:`. A native missing from the map logs `drift: missed <name>` once; only
what needs it stops. Every slide logs one start line and one end line with its cause, for example
`drift: start (handbrake) at 63 km/h, slip +2 deg` and `drift: end (straightened and lifted) ...`. A slide you did not
start yourself shows up here with its cause.

**First, the parts on their own** (Vehicle Menu > Drift > Checks (testing); Drift mode off):
- [ ] Which grip native works (none may): on a flat road at about 50 km/h, steer hard with each of these on in
  turn, and report whether the car slides more than with both Off:
  - Grip test (friction) 0.4, then 0.0;
  - Grip test (unnamed) On level 0, then level 3.
  Back to Off after each: normal grip at once. Report "neither", "friction", or "unnamed at level N".
- [ ] MUST PASS: a grip test, then leave the car or unload the menu: that car's grip is normal again.
- [ ] Steer bias test +0.3 while driving straight: does the car pull right (or left) while you hold the stick
  centred? With full stick the other way, can you still turn fully? (This says whether a bigger steering lock can
  be built later. Report it either way.)
- [ ] Rear push test (Nose left / Nose right) at a standstill and at 30 km/h: the nose turns noticeably but does not
  spin the car round. Too weak or too strong: change Force scale (%) and try again; report the value that feels
  right.

**Drift mode**, preset Street unless said otherwise. Test route: an empty car park first (donuts, figure eights), then
a winding road.
- [ ] MUST PASS: without the handbrake nothing starts a drift: full throttle straight, hard cornering, lifting off
  mid-corner, quick left-right flicks (Status stays "Ready", and loader.log has no `drift: start` line).
- [ ] MUST PASS: Drift mode Off mid-slide: grip comes back at once and nothing pushes the car any more.
- [ ] MUST PASS: getting out mid-drift, then driving another car: both drive normally with Drift mode off.
- [ ] MUST PASS: no crash or freeze when switching Drift mode on and off 10 times, when unloading the menu with it
  on, and when hot-reloading the menu with it on.
- [ ] Status texts: on foot "Get in a car"; in a boat / train / on a bike "Not on a boat / train / bike (cars
  only)"; as a passenger "Only the driver can drift"; ready "Ready: tap the handbrake while steering (30+ km/h)";
  sliding "Drifting NN deg (aim MM)".
- [ ] Preset Beginner, then Pro: the four sliders jump to that preset's values; moving any slider sets Preset to
  Custom; Save settings, restart, Load saved settings: the values come back.
- [ ] Steering lock is greyed with its reason.

**Feel checklist** (report each as good / OK / bad, with the preset and car):
- [ ] Entry: a handbrake tap with some steering at 40-60 km/h starts a slide toward that side. A held handbrake
  starts only one. With Handbrake entry Off, lifting off then stabbing full throttle while steering hard at 43+ km/h, with the car already turning,
  starts one instead.
- [ ] Holding an angle: in a long corner, full throttle holds the angle the Angle slider gives (Status: "aim"),
  half throttle about half of it, and lifting closes it. Steering into the slide tightens the turn, counter-steering
  widens it.
- [ ] Control: you can hold a slide round a whole roundabout and choose where it ends, rather than the car deciding.
- [ ] Linking two corners: a slide one way can be swung into a slide the other way without stopping.
- [ ] The exit: straightening up and easing off ends the slide within about half a second (loader.log: `drift: end
  (straightened and lifted)`), without a snap the other way. Braking hard ends it at once.
- [ ] No snap spins: with Counter-steer assist at 50 or more, a big slide is caught rather than turning into a spin;
  at 0 the car never steers by itself.
- [ ] Speed: the car keeps most of its speed through a long slide; Power in drift 0 lets it slow down normally.
- [ ] In the air (a jump mid-slide): nothing pushes the car while it is airborne; it lands without a sudden kick.

If a MUST PASS fails, turn Drift mode off and report `loader.log` (the `drift:` lines), the car, the preset and
the Readout line (Checks (testing) > Readout: slip, aim, turn, drive, grip cut).

**Tuning, if the feel is wrong:** the turn is too lazy or too twitchy: Force scale (%) up or down (Checks). Slides
feel floaty on full grip: if a grip test above worked, pick it in Drift uses grip from and try again.

## Worldsmith phase 1: game-thread probe

Phase 1 adds shared plumbing: the entity pools, a game-thread probe and the inventory transaction wrappers. Only the
probe patches the game: it re-points the three calls into the game-thread (frame flush) function at a detour that counts
and logs. The game-thread queue stays closed, and no menu row uses the inventory wrappers or the pools. The pools and
inventory lines are for the log only. Everything here is PENDING.

**Start lines** in `loader.log` (report them all):
- [ ] `resolved <name> at ...` or `missed <name>: ...` for the 3 pool names (`entity_from_id`, `ped_pool`,
  `entity_pool_records`), the 4 game-thread names (`game_thread_fn`, `game_thread_site1`, `game_thread_site2`,
  `game_thread_site3`) and the 13 inventory names (`inventory_get`, `inv_begin_txn`, `inv_op_init`, `inv_txn_add`,
  `inv_op_drop`, `inv_submit_txn`, `inv_txn_remove`, `inv_add_items_checked`, `inv_no_txn`, `item_def`, `item_db`,
  `money_cash_now`, `money_bank_now`).
- [ ] The `entity pools:` line (`entity pools: vehicles, peds, objects readable; ENTITY_FROM_ID found`).
- [ ] The `inventory:` line (`inventory: wrappers ready (none missing); no menu row uses them, saved-progress rows stay greyed`).
- [ ] Three `game thread: hooked site <n> at ... (image+...), previous target ...` lines (n = 1, 2, 3), or a
  `missed game_thread_site <n>: <reason>` line for a site that was skipped.
- [ ] `game thread probe: 3 of 3 sites hooked; log only, the game-thread queue is closed`.

**MUST PASS** (if one fails, report `loader.log`):
- [ ] About every 10 s a `game thread probe: <n> calls in <s> s (<r>/s); tids ...; window thread ...; callers 1:<n> 2:<n>
  3:<n>` line appears. It shows three callers or fewer, the thread id(s), the window thread and a calls per second
  figure. Report the lines.
  - The line is written by the menu's overlay thread, not by the game thread, so it needs
    `menu: overlay ready` in the log. The menu does not have to be open.
  - `window thread unknown` is expected only until the game window exists.
- [ ] No crash over 15 minutes of play: driving, a mission, a cutscene, a loading screen, the pause menu.
- [ ] Worldsmith loaded before Yoobe, and separately after it:
  - both menus work;
  - Worldsmith's game-thread features still act (for example stop time);
  - Worldsmith's log has no `unexpected bytes ... not hooking`;
  - the probe line still appears.
- [ ] Unload, and separately hot reload:
  - no crash;
  - `loader.log` shows `game thread: site <n> restored` (or `left as a pass-through`) and
    `game thread probe: <total> calls in total`;
  - after the hot reload, the new core hooks 3 of 3 again.

**If a MUST PASS fails:** report `loader.log`. The fix is a build with `game_thread::kProbeEnabled = false`, and the
queue stays closed.

After the probe passes, the user decides whether to open the queue. That is not part of this phase.

## Worldsmith phase 2: quick wins

Phase 2 (`docs/ws-phase2-quick-wins-map.md`) adds 14 rows and fills 6 greyed ones with worldsmith's methods. Every row is a
native call on the script thread: no game memory is written and no code is patched. Everything here is PENDING. The
saved-progress rows (Clear wanted level, Suspect stars, Lock suspect stars, Skip checkpoint, Auto-skip checkpoint on fail)
were approved by the user on 2026-12-12 and ship working.

Lines in `loader.log` for the mission rows start with `missions:`; the wanted rows log `wanted:` lines, the teleport rows
`teleport:` lines. A native that is not in the game's
map is refused and logged once per hash as `unknown native 0x... (refused; logged once)` (src/core/natives.cpp); only
what needs it stops.

**Self Menu > Health & body** (turn each on, test, turn it off, and test again):
- [ ] MUST PASS: Bulletproof: a pistol shot from a cop does no damage. Off: it does again.
- [ ] MUST PASS: Fireproof: walk through fire (a burning car): no damage. Off: it hurts again.
- [ ] MUST PASS: Explosion-proof: a grenade at your feet does no damage. Off: it does again.
- [ ] One proof switched off keeps the others: with all three on, switch Fireproof off: bullets and explosions still
  do nothing.
- [ ] MUST PASS: Stagger-proof: a car bump at walking speed does not knock you down. Off: it does.
- [ ] MUST PASS: No fall damage: a 20 m drop does no damage. The player must **not glow or change brightness** while it is on
  or after it goes off: `SET_PED_FALL_DAMAGE_SCALE` `0x904A2993EA9F3327` is SET_PED_EMISSIVE_SCALE in the NativeDB (name
  conflict, docs/leonida-features.md Part F). Off: the same drop hurts again.
- [ ] Fast health regen: after taking damage the health refills visibly faster. Off: it is slow again.
- [ ] Switch each of the six on, then hot reload the menu: nothing stays applied (a drop hurts, the proofs are gone).

**Weapon Menu > Bullets**:
- [ ] MUST PASS: Explosive ammo: pistol hits explode. Off: they do not. (Explosive bullets stays greyed: Leonida's 29
  explosion types have no ids.)

**Self Menu > Movement > No clip** (on foot, then in a car):
- [ ] MUST PASS: W flies where the camera looks, S back, A / D sideways, Space up, Ctrl down, Shift faster. Report that
  forward is really where the camera looks (the angles are radians on this build).
- [ ] The pad: the left stick flies, LB down, RB up, L3 fast.
- [ ] MUST PASS: nothing moves while the menu is open.
- [ ] No clip speed: Slow, Normal, Fast, Very fast and Max (4, 12, 24, 48, 90 m/s) are visibly different.
- [ ] MUST PASS: off lands on the ground (not under the map, not high in the air); in a car it lands on its wheels.
- [ ] MUST PASS: a hot reload (and an unload) while flying lands the player.
- [ ] The car's landing height: report if it sits too low or too high.

**Vehicle Menu**:
- [ ] MUST PASS: Lock doors: on foot 10 m from your car, the car is locked (a try to enter fails). Within about 3 m it opens.
  Off: it stays unlocked. In the car it locks while you sit in it (WS's rule).
- [ ] Indicators: Hazards flashes both sides; Off stops them. Left and Right do nothing (the side index is not known):
  the log says so.
- [ ] Auto-repair: shoot the car; it is repaired within 1 s. Off: it stays damaged.

**Teleport Menu**:
- [ ] MUST PASS: Teleport to objective: during a mission with a GPS route it lands at the route end. Without a route
  nothing moves (the log says `teleport: no mission route on the GPS`).
- [ ] Go back to where I was: returns to the spot before the last teleport. Pressed again, it goes forward again.

**Misc Menu > Missions & cutscenes**:
- [ ] MUST PASS: Skip cutscenes: a mission cutscene ends within about 2 s of its start (the log shows `missions: cutscene
  playing, holding skip`). It keeps pressing while the menu is open (as worldsmith does).
- [ ] If a MUST PASS fails, the row to grey again and the log line to send are: the row itself, and the `missions:` lines.

**The saved-progress rows** (approved 2026-12-12; the checks are the same as the rest, but report what the save shows):
- [ ] MUST PASS: Clear wanted level: after a 3-star chase the stars reach 0, the log shows `records` ending in 0 (`wanted:
  cleared (records N -> 0, law standing ...)`), and the police stop searching.
- [ ] Suspect stars: picking 3 shows the tier in the log.
- [ ] Lock suspect stars: holds the tier after a new crime. Off: the tier moves again.
- [ ] MUST PASS: Auto-skip checkpoint on fail: on the third fail of a mission the skip option is taken, with the menu
  **closed**. Report whether the press works with the menu closed, and `IS_PLAYER_BEING_ARRESTED` (a name conflict: an arrest
  arms it only if the name is right).
- [ ] MUST PASS: Skip checkpoint: in a mission the stage advances and the log shows `missions: skip sent (record 0x..., id
  0x..., size N)` with a non-zero record. Outside a mission nothing happens and the log shows `missions: no mission script
  owns the event (no mission running?)` after 5 s. Greyed when the script-task functions are missing.

If a MUST PASS fails, grey that row out again (its gate constant for the saved-progress rows: `kWs2SavedProgressApproved`)
and report `loader.log`: the `missions:`, `wanted:`, `teleport:` and `indicators:` lines, and the car or the mission.

What stays greyed: Explosive bullets (the list), Indicators Left and Right (they do nothing), and the P2 / P3 rows of
`docs/worldsmith-parity.md`.

## Spawn Vehicle

The vehicle spawn (`docs/spawn-vehicle-map.md`, plan `docs/superpowers/plans/2026-12-12-spawn-vehicle.md`) was approved
by the user on 2026-12-12 (W1: hold the car while it spawns; car list: the short list in the mod). The rows work when the
script-task functions are found, and are greyed with the reason otherwise. Random style and Spawn customized were not
approved (W3 / W4): they stay greyed, and the check is only that they say so. It writes no game memory beyond PIN /
UNPIN (existing) and patches no code. Everything here is PENDING. Do the Task 8s checks first (Give all weapons, the
Spooner ped spawn): the car spawn shares every step with them but the create block.

Log lines start with `vehicle spawn:`. If a MUST PASS fails, set `kSpawnVehicleApproved = false` (src/features/spawn.h)
and report `loader.log`: the `vehicle spawn:` and `script task:` lines, the car, and whether you were loading or in a
mission.

- [ ] MUST PASS: `loader.log` has `script tasks: PIN image+0x..., UNPIN image+0x...` at load, and the spawn rows are not
  greyed. Spawns work right after the load, with no other menu opened first (the task environment is set before the
  rows are built).
- [ ] MUST PASS: Vehicle Menu > Spawn Vehicle: one car from each of Super (7), Motorcycles, Boats, Helicopters, Planes,
  Trailers and Trains appears in front of me (5 m; 9 m for the long ones), on the ground, undamaged. Boats land on land;
  trains and trailers may sit oddly (the map's risk 5): report what you see.
- [ ] Spawn inside: on, a new car seats me as the driver; off, it does not.
- [ ] Aircraft spawn in the air: on, a helicopter and a plane appear about 400 m up with the engine on, and the plane
  keeps flying (50 m/s is a guess). Off, they spawn on the ground.
- [ ] Delete previous spawn: on, with Spawn inside on, the old car goes only after I am in the new one. With Spawn inside
  off, the old car goes after the new one exists, and never the car I am sitting in.
- [ ] MUST PASS: Delete last spawned removes this menu's last car, really (the log has no `vehicle spawn: delete left the
  car`; the car is gone, not just forgotten). A car made by the Spooner is not removed by it (spawn one from the Spooner
  first, then press Delete last spawned: the Spooner car stays).
- [ ] Clone last car (model): in a spawned car, and in a car the game made, it makes the same model. This checks that
  GET_ENTITY_MODEL returns the full 64-bit key; if the log says the key failed IS_MODEL_VALID, report it.
- [ ] Save current car here, then Spawn saved car: the saved car comes back, the same model (also a model above 32 bits).
- [ ] The 64-bit key elsewhere: Drift mode still treats a boat as a boat (it refuses it); No clip lands a car on the
  ground and does not mistake it for another type.
- [ ] Random style and Spawn customized are greyed and the description says they were not approved (W3 / W4).
- [ ] Object Spooner > Spawn Entity Into World > Spawn Vehicle: a car appears, not seated, and is in the spawned list.
  Remove Entities > Delete last object and Delete everything spawned remove it (the car is gone, not just forgotten).
- [ ] Object Spooner > Towing > Spawn a trailer: a trailer appears 10 m behind me. Attach / Detach stay greyed.
- [ ] A spawned car does not vanish when the game script that owned the task ends: wait 2 minutes, then change area (go
  indoors or cross to another region), and end or fail a mission. The car is still there (map risk 3).
- [ ] A stuck spawn does not leave the menu busy: spawn a very big aircraft cold (or spam a row while loading); after a
  moment (the 10 s model timeout, the 5 s no-thread timeout) the row works again, and `Spawn Vehicle` does not say `a car
  is still spawning` for ever.
- [ ] Unload during a spawn (press the unload key right after a row): no crash, the unload completes, `loader.log` shows
  the unload, and the game goes on. The car, if made, stays.
- [ ] With Worldsmith loaded before Yoobe, then after it: both mods spawn cars, and neither deletes the other's car
  (Delete last spawned and Delete everything spawned touch only this menu's cars).
- [ ] Spawn rows with the script-task functions missing (only if the log has `missed task_pin` / `missed task_unpin`):
  every spawn row is greyed with the script-task reason.
