# Leonida PC Port — Development Plan (paste-ready prompt)

> **How to use this file:** Paste everything below the line into a fresh Claude Code session opened in the
> project folder (the `leonida-pc` repository folder). It is written as instructions to the agent.

---

You are porting the **Leonida** mod menu for GTA VI from the PS5 to the PC. On the PC the game runs as the
Xbox Series build (`game_scarlett_master.exe`, game build **1.0.2.1**) inside the **darner** runtime. Darner
loads mod DLLs from `%LOCALAPPDATA%\darner\mods\*.dll`. **Worldsmith** is a working darner mod and is the
blueprint. Work through the tasks below in order. Do not skip a skill gate.

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax.

**Goal:** Build `leonida.dll`, a darner mod that gives PC players the Leonida **v0.6** menu and features.

> **Amendment 2026-12-07:** the source is now Leonida **v0.6** (`reference/leonida-v0.6/`, Loader 1.9, same game version 01.002.001). It ships CHANGELOG.txt, CONFIG.md, XML_COMMUNITY.md, TRANSLATING.md and language.json. v0.4b stays in `reference/` for comparison only. Left out of the first PC release: ViceOnline co-op, TV M3U streaming, and the Web Browser phone app with its LeonidaWebServer. Task 2 lists them and marks them *later*.

**Architecture:** Use Worldsmith's two-part design. `leonida.dll` is a thin loader that darner loads. It copies
`leonida-core.dll` to `%TEMP%\leonida-live\core-<pid>-<n>.dll` and loads that copy, so the core can be rebuilt
while the game runs. The core finds the game image, checks the build, resolves addresses by signature scan, hooks
the script thread, input and HUD, and runs the menu. Leonida's PS5 parts (kernel offsets, ptrace injection,
etaHEN and kstuff) are **not ported**. Only its feature logic and menu content come across.

**Tech Stack:** C++20, MSVC x64, CMake + Ninja, MinHook (inline hooks), GoogleTest (pure-logic tests),
Ghidra 11 + x64dbg (reverse engineering).

**Spec / evidence (read these first):**
- `reference/leonida-v0.6/LeonidaLoader_v0.6.elf` (15.8 MB) plus its docs: **the port source**. Read CHANGELOG.txt, CONFIG.md and XML_COMMUNITY.md first.
- `reference/LeonidaLoader_v0.4b.elf`: the older PS5 payload, 8.7 MB, kept for comparison. Its strings show hooks `HOOK_PAD`,
  `HOOK_SCRIPT`, `HOOK_IMG` and `HOOK_ACQ`. It has a version gate ("works only on game version 01.002.001"). It
  keeps config in `/data/leonida/{garage,layout,outfits,theme}.cfg` and logs to `menu.log` and `loader.log`.
  Its menus are Player, Vehicle, Weapons, Spawn (peds, props, animals), Bodyguard, Animations, Consumables, Fun,
  Teleport, Weather/Time, Outfits, Garage, Cheat codes and Debug.
- `reference/worldsmith/` holds `core-*-embedded.dll`, copied from `%TEMP%\worldsmith-live\`, plus
  `settings.txt`, `spawn-journal.txt` and `worldsmith.log`. The log shows the loader hot-reloading
  `core-<pid>-embedded.dll`, the detected game base, the build `1.0.2.1`, and keys (F8 = menu, F6 = act, F5/F11/F12
  = dev). The settings file is `key=value` with Windows VK codes (`key_open=77`).
- The darner play logs (`%LOCALAPPDATA%\darner\logs\darner-play-*.log`) show the image base. They also show the
  line darner prints for each mod: `mod <name> (darner\mods): loaded dll=...`.

## Global Constraints

- Supported game build: exactly `1.0.2.1`. On any other build, log `GTA VI <build> is not supported, nothing was changed` and patch nothing. This mirrors Leonida.
- Mod files: `%LOCALAPPDATA%\darner\mods\leonida.dll` and the folder `%LOCALAPPDATA%\darner\mods\leonida\`.
  Config (`garage.cfg`, `layout.cfg`, `outfits.cfg`, `theme.cfg`, `settings.txt`) and logs (`menu.log`,
  `loader.log`) live in that folder.
- Leonida v0.6's file formats are kept, so a PS5 user can copy their files across: `config/config.json` (CONFIG.md, including its key-naming rule and crash guard), `xml/*.xml` (XML_COMMUNITY.md) and `lang/language.json` (TRANSLATING.md). Paths are relative to `%LOCALAPPDATA%\darner\mods\leonida\`.
- No hard-coded absolute addresses. Every game address comes from a signature in `src/core/addresses.cpp`.
- Leonida must run alongside Worldsmith and `vicex.dll`. Before hooking a function, check whether someone has
  already patched its first bytes. If so, chain the hook or skip it and log that. Leonida does the same:
  "ImageCreator changed by another mod: menu blur off."
- No code or data from Worldsmith, Leonida or the game is copied into the repository or a release. Reverse
  engineering is for understanding interfaces only. Get permission and credit from the Leonida author before
  any public release.

## Review Focus

1. **Game update or a different build.** The mod must refuse cleanly and must not crash. Test: `VersionGate_RejectsUnknownBuild`.
2. **A signature that matches 0 or more than 1 place.** The feature that needs it is disabled and the menu shows "unavailable". The other features keep working. Test: `Resolver_MissingSignatureDisablesOnlyItsFeature`.
3. **Hot reload while a hook is live.** Unloading the core removes every hook first. No crash on F-key spam during a reload. In-game check, Task 4.
4. **Calling a native from the wrong thread.** Every native call is queued and runs on the script-thread hook. Test: `NativeQueue_RunsOnlyWhenPumped`.
5. **A broken or partly written `config.json` or XML file.** Parse what can be read, log the problem, keep the defaults. Test: `Config_BadFileKeepsDefaults`.

---

## Skill gates (apply to every task)

| When | Skill |
|---|---|
| Before starting | `superpowers:using-git-worktrees` (or work on a branch in the repo) |
| Each task | `superpowers:test-driven-development` / `ecc:cpp-test` for pure logic. Use the in-game checklist for hooks |
| Any crash or failed test | `superpowers:systematic-debugging` before changing code |
| Build errors | `ecc:cpp-build` |
| End of each task | `ecc:cpp-review`, then `superpowers:requesting-code-review` |
| Before saying "done" | `superpowers:verification-before-completion`: paste the log line or test output that proves it |
| End of a session | `ecc:save-session`. Start the next one with `ecc:resume-session` |
| All tasks done | `superpowers:finishing-a-development-branch` |

---

### Task 0: Project setup

**Files:** Create `CMakeLists.txt`, `.gitignore` (ignores `reference/`, `build/`), `README.md`, `tests/CMakeLists.txt`.

- [ ] Create the `leonida-pc` folder and run `git init`. Copy the 5 Leonida ELFs and the Worldsmith files into `reference/`. Keep that folder out of git.
- [ ] Set up CMake targets: `leonida` (loader DLL), `leonida-core` (core DLL), `leonida-tests` (GoogleTest exe), and MinHook via FetchContent.
- [ ] Verify: `cmake -B build -G Ninja && cmake --build build && ctest --test-dir build` builds and reports 0 tests.
- [ ] Commit: `chore: scaffold leonida-pc`

### Task 1: Reverse Worldsmith → `docs/worldsmith-architecture.md`

No code. The deliverable is a document that answers each item below, with the addresses or exports as evidence:
- [ ] Which DLL exports darner looks for, or whether it only runs `DllMain`. Use `dumpbin /exports` on both DLLs.
- [ ] How the loader watches, copies and reloads the core. What `-embedded` means (a resource inside the loader?).
- [ ] How the core finds the game image and reads the build string `1.0.2.1`.
- [ ] How it runs code on the game's script thread: which function it hooks, and how it calls natives (hash to handler table?).
- [ ] How it reads keys (`GetAsyncKeyState`, a window proc hook, or darner's GameInput) and how it draws its F8 menu.
- [ ] The `settings.txt` and `spawn-journal.txt` formats.
- [ ] Commit: `docs: worldsmith architecture notes`

### Task 2: Reverse Leonida v0.6 → `docs/leonida-features.md`

- [ ] Open the ELF in Ghidra. For each of `HOOK_PAD`, `HOOK_SCRIPT`, `HOOK_IMG` and `HOOK_ACQ`, record which game function it patches and what it does there.
- [ ] Make one table row per menu item: menu path, label, the natives or game functions it calls, and the config it touches. This table is the backlog for Tasks 8a–8f.
- [ ] Confirm the file formats in CONFIG.md, XML_COMMUNITY.md and TRANSLATING.md against the loader's code. Put a sample of each in `tests/data/`.
- [ ] Mark each menu item as *port* or *later*. ViceOnline, TV M3U and the Web Browser are *later*.
- [ ] For each PS5 function used, find the matching function in the Xbox image. Match by shared strings and call shape. Save a byte signature in the table.
- [ ] Commit: `docs: leonida feature inventory and signature table`

### Task 3: Version gate and address resolver

**Files:** `src/core/version.{h,cpp}`, `src/core/resolver.{h,cpp}`, `src/core/addresses.{h,cpp}`, `tests/resolver_test.cpp`.

**Produces:**
- `bool IsSupportedBuild(std::string_view build)`
- `std::optional<uintptr_t> FindUnique(std::span<const uint8_t> image, std::string_view ida_pattern)`
- `struct Addresses { std::optional<uintptr_t> script_tick, pad_read, image_create, ...; }`
- `Addresses ResolveAll(std::span<const uint8_t> image)`

- [ ] Write the tests: `VersionGate_RejectsUnknownBuild` (`"1.0.2.1"` is accepted; `"1.0.3.0"` and `""` are rejected). `FindUnique` returns the offset for one match and `nullopt` for 0 or 2 matches. `?` wildcards work. Also `Resolver_MissingSignatureDisablesOnlyItsFeature`.
- [ ] Run `ctest` and confirm the tests fail. Implement until they pass. Commit: `feat: version gate and signature resolver`

### Task 4: Loader and hot-reloading core (mirrors Worldsmith)

**Files:** `src/loader/main.cpp`, `src/core/main.cpp`, `src/core/log.{h,cpp}`.

**Produces:** core exports `extern "C" bool CoreStart(const CoreHost*)` and `extern "C" void CoreStop()`. `CoreStop` removes every hook before it returns.

- [ ] The loader copies `leonida-core.dll` to `%TEMP%\leonida-live\core-<pid>-<n>.dll`, loads it, and calls `CoreStart`. When the source file's write time changes, it calls `CoreStop`, unloads, copies and loads again.
- [ ] The core logs `game build <b> at 0x<base>` to `mods\leonida\loader.log`, then the version gate result, then each address it resolved or missed.
- [ ] In-game check: the darner log shows `mod leonida (darner\mods): loaded`. Rebuild the core while the game runs; `loader.log` shows `core #2 started`, and the game does not crash. Run Worldsmith at the same time.
- [ ] Commit: `feat: darner loader with live core reload`

### Task 5: Script-thread native bridge (`HOOK_SCRIPT`)

**Files:** `src/core/natives.{h,cpp}`, `src/core/native_queue.{h,cpp}`, `tests/native_queue_test.cpp`.

**Produces:** `void Enqueue(std::function<void()>)`, `void Pump()` (called only from the script-tick hook), and `template<class R, class... A> R Invoke(uint64_t hash, A...)`.

- [ ] Test `NativeQueue_RunsOnlyWhenPumped`: queued work does not run until `Pump()` runs, then it runs once in FIFO order.
- [ ] Hook `Addresses::script_tick` with MinHook and call `Pump()` in it. Build the native lookup the way Task 1 found it.
- [ ] In-game check: a dev key runs one harmless native, e.g. read the player position, and the result is logged.
- [ ] Commit: `feat: script thread bridge and native invoke`

### Task 6: Input (`HOOK_PAD`) — keyboard and controller

**Files:** `src/core/input.{h,cpp}`, `src/core/keymap.{h,cpp}`, `tests/keymap_test.cpp`.

**Produces:** `enum class Action { Open, Up, Down, Left, Right, Select, Back, QuickCombo }` and `bool Pressed(Action)`.

- [ ] Keyboard default: F7 opens the menu (F8 belongs to Worldsmith). Controller default: hold R3 + D-pad, as on PS5. Both can be rebound in `settings.txt` with VK codes.
- [ ] While the menu is open, the game must not receive the menu inputs. Filter them in the pad-read hook.
- [ ] Test the key map parsing and that a rebound key overrides the default. Then check in game with both keyboard and controller.
- [ ] Commit: `feat: input layer with rebindable keys`

### Task 7: Menu model and renderer (`HOOK_IMG`)

**Files:** `src/menu/model.{h,cpp}` (tree, cursor, toggles, sliders), `src/menu/render.{h,cpp}`, `src/menu/theme.{h,cpp}`, `tests/menu_model_test.cpp`.

- [ ] Write the model test first: navigation wraps; toggles flip and report the change; sliders clamp; Back leaves a submenu.
- [ ] Draw the menu the way Worldsmith draws its F8 menu (from Task 1). Read colours and position from the menu's settings in `config/config.json`, with defaults if the file is missing. If another mod already owns the image hook, turn the blur off and log that.
- [ ] In-game check: the menu opens, you can move through it, and it hides during the pause menu and cutscenes.
- [ ] Commit: `feat: menu model and renderer`

### Task 8a–8f: Feature ports (one task per menu; use the Task 2 table as the checklist)

Each feature is a menu entry that calls `Enqueue(...)` with natives from the Task 2 table. For each one, add the
model test, port it, check it in game, and commit.
- **8a Player:** god mode, infinite ammo, stamina, clear/freeze wanted level, clean player, Hulk.
- **8b Weapons:** give all, give one, fire ammo, invisible weapon, car weapons.
- **8c Vehicles and Garage:** spawn (one at a time: "a car is still spawning"), freeze, explode, `garage.cfg`.
- **8d Spawn:** peds, props, animals. Delete the last one or all of them, freeze them. Keep a spawn journal like Worldsmith's.
- **8e World:** time, freeze time, weather hold, teleport to waypoint, auto-teleport, teleport list.
- **8f Bodyguards, Animations, Player Model and Outfits, Consumables, Fun, Cheat codes, Debug.**
- **8g IPL Menu, Object Spooner, XML Community, VI-Patches, Radio** (from v0.6; the Task 2 table decides the scope).

### Task 9: Config persistence

**Files:** `src/core/config.{h,cpp}`, `src/core/xml_store.{h,cpp}`, `src/core/lang.{h,cpp}`, `tests/config_test.cpp`.

- [ ] Tests: each sample from `tests/data/` reads in and writes back with the same keys and values. Also `Config_BadFileKeepsDefaults`. Also the CONFIG.md crash guard: if `config.applying` is still there at start, `loadOnStart` is set to false.
- [ ] Follow CONFIG.md: nothing is saved or applied by itself, and Load on start is off by default. Commit: `feat: leonida v0.6 file compatibility`

### Task 10: Release

- [ ] Run `ecc:security-review` on the hook code. Check that no reference bytes are in the repository.
- [ ] Package `leonida.dll` and `leonida-core.dll` into a zip with `README.md`: install path, keys, supported build, and Worldsmith compatibility.
- [ ] Do a clean install on a fresh darner profile. Play for 30 minutes with Worldsmith also running. No crash, and `menu.log` has no errors.
- [ ] Run `superpowers:finishing-a-development-branch`.
