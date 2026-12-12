# Spawn Vehicle: research map (read-only)

Date 2026-12-12. Yoobe: `%USERPROFILE%\dev\leonida-pc-parity`, branch `feat/spawn-vehicle` (from feat/ws-phase2 424485e).
Game image: `E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe` (build 1.0.2.1). Nothing was built, installed or
edited for this map. Scratch scripts are in `.superpowers/spawn-vehicle/` (not committed):

- `match_keys.py`: Leonida's table against the model names;
- `peek.py`: bytes, pattern counts and imm64 hits in the image;
- `hashes.txt`: input for `.superpowers/scratch/ws2/check_hashes.py`, the native-map replica.

The plan is `docs/superpowers/plans/2026-12-12-spawn-vehicle.md`.

**The user's direction:** take the working parts from each source and combine them. Leonida gives the menu: page
layout, English labels, config keys, spawn options and class grouping. The method comes from whichever source works on
this build. Every row below names the source of each part.

## 0. Verdict in one paragraph

The vehicle create that works on this build is **vicehook's** (MIT): `VI_CREATE_VEHICLE_ASYNC` with a 96-byte block in
**model mode**. Kerosene (MIT) confirms it in game for all 327 models. The port already has the machinery around it:
`ScriptTasks`, ported from **worldsmith by worldsmithh** (`scriptspawn.rs run_task`). It finds the token, holds the task
with PIN, polls on the owning thread, releases with UNPIN, and releases late tasks. PIN and UNPIN are already found by
signature and checked at start.

The only thing that kept the rows greyed was the cell layout. The port sends Worldsmith's cells, whose bytes
`+0x45`/`+0x46` switch the game to **definition-key mode**. vicehook's cells leave those bytes at 0 (**model mode**), so
the game takes cell 0 as the 64-bit model key.

Leonida's own vehicle table is in `LeonidaLoader_v0.6.elf`: 327 models, 24 classes, label hashes and 41 English names.
It extracts the same way as `models.h`. Every key is proven by hash against a model name from the user's game files.

So:
- **No new internal function.**
- **No new game-memory write.**
- **No code patch.**

The only game-side effect beyond natives is the existing PIN/UNPIN strong handle (W1, section 6).

## 1. Sources and what each one gives

| Part | Source | Licence / credit | Status on this build |
|---|---|---|---|
| Page layout, labels, keys, options, class grouping, model keys, 41 names | Leonida v0.6 (`LeonidaLoader_v0.6.elf`, menu image; `language.json`; `CONFIG.md`; `CHANGELOG.txt`) | Leonida by AlexZero / goodfeelings | Read from our copy (section 4) |
| Create native, 96-byte block (model mode), status / result layout, "release only when done" | vicehook `src/spawn.cpp`, `docs/SPAWNING.md` (tests 5-8) | MIT, (c) 2026 Ethan Aldrich; it cites ScriptHook VI docs *(SHVI)* | Spawned in game (vicehook test 6, 2026-12-01) |
| Token lookup, PIN / poll / UNPIN on the owning thread, late release, follow-up natives on that thread | worldsmith `scriptspawn.rs`, `people.rs`; port `src/features/script_task.*` (Task 8s / 10a) | GPL-3.0-or-later, "worldsmith by worldsmithh" | Ported; PIN / UNPIN signatures unique, start check |
| Request the model first; seat, then delete the old car; mission entity; categories of trains / trailers | Kerosene `src/vehicles.cpp`, `src/spawn.cpp`, `src/game.cpp`, `research/vehicles/NOTES.md` | MIT, (c) 2026 ACDevkit and the Kerosene contributors | "Works in game" (FEATURES.md row 4-6) |
| Identity of Leonida's kVeh / kVehClass layout; MurmurHash3 model keys; model names (cross-check) | gta6master `analysis/vehicle-model-catalog-scarlett.md`, `data/vehicles.tsv` | MIT, (c) 2026 gta6master contributors | Static analysis; names hash-verified (section 4) |
| Delete call shape (mission entity, DELETE_VEHICLE by reference, DOES_ENTITY_EXIST) | worldsmith `spawn.rs script_delete` (1413-1432); Kerosene `game.cpp deleteEntity` | as above | Worldsmith in use; Kerosene in game |
| Model names | the user's game files (SixNG export `E:\GTA Modding\work\out\modshop_full\vehicles.csv`, 327 rows) | not shipped as files; names only, hash-verified | 326 named + 1 `unnamed_21d5…` = `journey` (MIT lists, hash-verified) |

## 2. Method, step by step

Every step runs on the script thread inside Pump, as one queued job at a time (`ScriptTasks`). Nothing blocks a tick.

| # | Step | Native / function | Hash / RVA | Verified | Source |
|---|---|---|---|---|---|
| 1 | Check the key | IS_MODEL_VALID (key) and IS_MODEL_A_VEHICLE (key); full 64-bit key in cell 0 | 0xF848F103C6D37271 / 0x445f9b0; 0xD21824F5CAB09D98 / 0x4460540 | map + NativeDB corroborated, argc 1 | Kerosene `spawnNow`; gta6master (u64 model args) |
| 2 | Stream the model | REQUEST_MODEL (key, 0), then each Pump HAS_MODEL_LOADED (key), timeout 10 s | 0x9DB903CF05D701C5 / 0x4461060; 0x622A2E49ED7C4747 / 0x44695e0 | corroborated, argc 2 / 1 | Kerosene (`loadModel` before create); port `VehicleSpawner` loop |
| 3 | Where | PLAYER_PED_ID; GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS (me, {0, d, 0}); GET_ENTITY_HEADING (me), radians, passed through | 0x4F1ED7B7E7660CD7 / 0x3c0bd10; 0x91D0AAF83DCF226A / 0x3c09ed0 | WS-named + verified-high / corroborated | Leonida "in front of you" (XML_COMMUNITY.md:112); radians: gta6master (worker 0x2084FA0), Kerosene (`game.cpp:7`) |
| 4 | Wait for an owning thread | `ScriptTasks::Run` → `TaskTypeToken(VEHICLE_TASK 0xB160382E3F59FF92)` each Pump, up to 5 s | reads only: TLS block, program +0x144/+0x148, records 136 B | ported, tested (`ScriptTask.*`) | worldsmith `scriptspawn.rs:36-60`; vicehook `tokenFor` (same walk) |
| 5 | Create | VI_CREATE_VEHICLE_ASYNC (14 cells: block[12], cancel 0, token) | 0xE964952958DEF7B3 / **0x4a80260** | map: unique handler; NativeDB inferred-medium, argc 14; **WS-named** (`task_hash::CREATE_VEHICLE`); 3 game scripts call it | vicehook cells (section 3); Worldsmith hash |
| 6 | Hold the task | **PIN** (holder, task) | image+0x381a110 | signature unique; start check (`CheckTaskFunctions`); real-image test `tests/resolver_test.cpp` | worldsmith / SHVI / vicehook `kPinRva` (same RVA) |
| 7 | Poll on the owning thread | GET_ID_OF_THIS_THREAD; task through block +0x1470 → +0x1610 slot × +0x161c stride (GC moves it); status byte +0x12 == 5 | 0x9410969FAAADA3CB / 0x4468ff0 | ported | worldsmith `resolve`; vicehook `resolveStrong` (same) |
| 8 | Release | **UNPIN** (holder) only at status 5. A task still running at 300 polls is kept and released later. | image+0x205d410 | signature unique; start check | vicehook ("an early release corrupted the heap", test 7); port Task 10a late release |
| 9 | Read the result | error u64 +0x20 (0 = ok); entity handle 16 B at +0x28 | - | ported | vicehook, worldsmith (same offsets) |
| 10 | Release the model | SET_MODEL_AS_NO_LONGER_NEEDED (key), after the task is done or failed | 0xD742B065B5269106 / 0x4460770 | corroborated, argc 1 | Kerosene (`releaseModel` after create) |
| 11 | Set up, on the task's thread | `OnThread(o.thread)`; SET_ENTITY_AS_MISSION_ENTITY (car, 1, 1); SET_VEHICLE_ON_GROUND_PROPERLY (car, 0, 0, 0) unless in the air | 0xF7D1A79123E63D77 / 0x3c12f00; 0xFE1F80AD8D9CCCDA / 0x4a94020 | corroborated, argc 4 / 5; WS-named | Kerosene (spawns are mission entities); worldsmith call shapes (`people.rs:655`, `toggles.rs`) |
| 12 | Spawn inside | SET_PED_INTO_VEHICLE (me, car, -1 as u32) | 0x61E3F9C208A4F29D / 0x4bf8ea0 | corroborated, argc 5 | Leonida option; worldsmith `spawn.rs seat_driver` shape; Kerosene order |
| 13 | Aircraft in the air | step 3 adds 400 m to z; step 12 forced; SET_VEHICLE_ENGINE_ON (car, 1, 1, 0); planes also SET_VEHICLE_FORWARD_SPEED (car, 50.0f, 0) | 0x3465D18749B305EB / 0x4a93160; 0x60ED09180606D50B / 0x4a933c0 | corroborated; WS-named | Leonida CHANGELOG ("400 m up with the engine running"); WS call shapes (`car.rs`, `toggles.rs`); 50 m/s is the port's value |
| 14 | Delete a car | `OnOwner(VEHICLE_TASK)`: SET_ENTITY_AS_MISSION_ENTITY (car, 1, 1); DELETE_VEHICLE (&handle); DOES_ENTITY_EXIST (car) → gone? | 0x73B58F071DF56F62 / 0x4a80530; 0xD1F0E9882BD42914 / 0x3c07510 | corroborated argc 1 / 2; WS-named | worldsmith `script_delete` (minus its inventory unlink), people.rs owner-thread pattern; Kerosene `deleteEntity` |

All handler RVAs above come from the native-map replica: 6,820 handlers, the number `loader.log` prints. The NativeDB
`vi.rva` agrees for every one.

**Internal functions called by us:** only PIN and UNPIN. Both are already resolved by signature (`addresses.cpp`
`task_pin` / `task_unpin`). Their start check is `CheckTaskFunctions`. vicehook's RVAs for them (0x381A110 / 0x205D410)
match ours. On a miss, `ScriptTasksAvailable()` is false and every spawn row is greyed with `kNoScriptTask`. The log
already carries `missed task_pin` / `missed task_unpin` from the resolver.

**Leads looked at and not used** (each RVA checked against our image):

| Lead | RVA | Our check | Why not used |
|---|---|---|---|
| Task builder (vicehook §2) | 0x192D3C0 | not called by us | the native calls it; reading only |
| Result copy | 0xBCCB60 | - | the result offsets are enough |
| gta6master's three-argument create entry | 0x4ABE250 | - | its own callbacks / request ids, a pool watch to find the car; vicehook's native is simpler and proven |
| Worldsmith's vehicle factory (`spawn.rs spawn_vehicle_real`) | ~15 fixed addresses + captured descriptor | - | game thread, many globals; not needed |
| Game text lookup `LookupLabelWithoutReference` (gta6master) | 0x10FBF80 | pattern `48 83 EC 28 41 89 D0 89 CA 48 8D 4C 24 20 48 B8 00 00 00 00 FF FF FF FF 48 89 01 E8 ?? ?? ?? ?? 90 48 83 C4 28 C3` matches **once** | the registry's labels are fixed at build time; kept for a later "game text labels" phase (section 4) |
| Its callee `LookupLabel` | 0xB85CF0 | `41 57 41 56 56 57 53 48 83 EC 20 4C 8D 35 ?? ?? ?? ?? 48 89 CF 44 89 C3 89 D6 4C 89 F1 E8 ?? ?? ?? ?? 48 89 F9 89 F2 45 31 C0 45 31 FF E8` matches **once** | as above |
| VI_TEXT_LABEL_TO_STRING | 0x1DB1E7D1420C2FDB / 0x3e928f0 | in map; NativeDB inferred-medium | untrusted, not WS-named |
| `_0x18E48FD30685E9FA` (model → label hash) | 0x4a82d90 | in map; unnamed | Leonida's table already holds the label hash |

## 3. The create block (cells 0-11 = 96 bytes, copied by value by the handler)

Layout: vicehook `spawnVehicle` (`spawn.cpp:239-248`), the game's own initializer *(SHVI)*, and Kerosene `spawn.cpp:178-184`.

| Offset | Cell | vicehook (model mode, **used**) | Worldsmith `VehicleCells` (definition mode, kept for records) |
|---|---|---|---|
| +0x00 | 0 | 64-bit model key | definition key |
| +0x08 | 1 | 0 (the game's per-model field; a kit hash there never finishes, Kerosene) | 0 |
| +0x10 | 2 | 0 | 0 |
| +0x18 | 3 | `0xFFFFFFFF00000000` (-1 at +0x1C) | same |
| +0x20 | 4-5 | x, y, z (floats), pad 0 | same |
| +0x30 | 6 | heading (float, radians), pad 0 | same |
| +0x38 | 7 | `0x0000000000010100` (+0x39 = 1, +0x3A = 1) | `0xFFFFFFFF00010100` |
| +0x40 | 8 | **0** (+0x46 = +0x47 = 0: cell 0 is a model key) | `0x0001010000000000` (+0x45 = 1, +0x46 = 1: definition key) |
| +0x48 | 9 | 0 | 1 |
| +0x50 | 10 | `0xBF80000000000000` (-1.0f at +0x54) | same |
| +0x58 | 11 | 0 | 0 |
| - | 12 | cancel token 0 | 0 |
| - | 13 | type token (this program's index of type 0xB160382E3F59FF92) | same |

The mode rule was read in the port's earlier analysis (docs/worldsmith-architecture.md 7a, from handler 0x4a80260 →
0x4ab82c0 → 0x4ab91f0): model mode only when bytes +0x46 and +0x47 are both 0. gta6master's `0x4AB91F0` note says the
same.

The block is written into our own native-argument buffer. That is not a game-memory write.

## 4. The vehicle list: decision

### What Leonida has

The menu image holds three structures. Each is found by structure and by the 327 keys, and the menu code refers to
each through `lea reg, [rip+…]`:

- **kVeh** at menu vaddr 0xF1E30 (loader file 0x5F1400): 327 records of
  `{u64 model; u32 label; u8 class; u8 flags; u16 name}`. 18 code references.
- **The name pool** at 0xF32A0 (file 0x5F2870). It holds the 24 English class names, then 41 English vehicle names.
  8 references.
- **kVehClass** at 0xFA130 (file 0x5F9700): 24 records of `{u16 first; u16 count; u32 name; u32 label}`. 6 references,
  among them menu 0xa299f / 0xa29b3, right after the shared "`<name> (<count>)`" label builder at 0xa2962-0xa297f.
  The Model Changer categories use that builder.
- The layout is gta6master's reading of Leonida v0.2, whose symbols named them `kVeh` / `kVehClass`. v0.6 has no
  symbols, but its layout is identical.

**Classes, in Leonida's order** (counts from kVehClass):

| | Class | Count |
|---|---|---|
| 0 | Super | 7 |
| 1 | Sports | 13 |
| 2 | Sports Classics | 9 |
| 3 | Muscle | 15 |
| 4 | Coupes | 14 |
| 5 | Sedans | 34 |
| 6 | Compacts | 4 |
| 7 | SUVs | 19 |
| 8 | Pickups | 24 |
| 9 | Off-Road | 6 |
| 10 | Vans | 14 |
| 11 | Motorcycles | 19 |
| 12 | Cycles | 8 |
| 13 | Boats | 32 |
| 14 | Helicopters | 12 |
| 15 | Planes | 11 |
| 16 | Emergency | 4 |
| 17 | Military | 3 |
| 18 | Trucks | 11 |
| 19 | Service | 7 |
| 20 | Industrial | 10 |
| 21 | Utility | 14 |
| 22 | Trailers | 28 |
| 23 | Trains | 9 |

Together: 327. Each class is contiguous (`first` = the running sum).

**Flags**, as observed. The meaning is inferred from where each value occurs; it is not read from Leonida's code:

| Flag | Count | Where it occurs | Port's reading |
|---|---|---|---|
| 0x01 | 27 | every trailer | trailer |
| 0x02 | 9 | every Trains entry | train |
| 0x04 | 23 | every helicopter and plane | aircraft |
| 0x08 | 31 | every boat | boat |
| 0x10 | 28 | buses, trucks, big vans | large |
| 0x20 | 3 | the tow ring, two damaged buses | special |

The port uses only Leonida's class for "aircraft" (Helicopters / Planes) and "trailer" (Trailers). The flags pick
the spawn distance.

**Labels.** Every record's `label` is a game text hash (joaat). SixNG `text --label` on the user's `data.rpf` resolves
295 of the 327. The other 32 all have one of Leonida's 41 English names, so Leonida's design is: its own name when it
has one, else the game's text.

**Keys.** Every key is the low 64 bits of MurmurHash3 x64_128 (seed 0) of the lower-case model name. This is vicehook's
and gta6master's finding; we checked `player_story000_00` → 0x6B13B6B43F959856, `emerus` → 0x9132B1FA6B156C7C and
`journey` → 0x21D5061307A28EDC. Proven matches for Leonida's 327 keys:

| Name source | Matches |
|---|---|
| The user's game files (SixNG export, 327 names) | 326; the 327th is exported as `unnamed_21d5061307a28edc` |
| gta6master `vehicles.tsv` (MIT) | 327 (it names the 327th `journey`; hash equal) |
| Kerosene `vehicles.txt` (MIT) | 327 |

No game model is missing: the export has exactly the same 327.

### The options

| | How the list reaches the menu | Classes | Labels | Effort / risk | DMCA |
|---|---|---|---|---|---|
| (a) Built at run time from game memory / natives | gta6master's model catalog (global 0x0A922F30, entries +0x20 key) + `_0x18E48…` label + text lookup 0x10FBF80 | **none**: the game's payload +0x14 is the model year, not a class. Leonida's grouping is lost. | game text, any language | two data-global signatures, two internal calls, a snapshot per frame batch; rows would have to be built after the menu is live (the registry is fixed at start) | nothing shipped |
| (b) A compact list in our source | `src/features/leonida_tables/vehicles.h`, generated by `tools/leonida_tables.py` from Leonida's ELF: key, Leonida class, label hash, Leonida's name | Leonida's 24 | Leonida's 41 names, else the model name made pretty ("Buffalo6"), the way `mod_shop_names` does | small; same tool, same provenance as `models.h` / `parts.h` (already shipped) | ships Leonida's data (as today) + 327 model identifiers (as Kerosene, gta6master and Worldsmith do); **no game text, no game file** |
| (c) Read the user's game files at run time | decrypt RPF9 with keys from the user's exe (vicerpf / SixNG method), parse vehicle metadata | the game's archive folders (15, Kerosene) | game text | large: an archive reader inside the DLL; slow at start | nothing shipped |

**Recommendation: (b), built from Leonida plus the user's game files.**

- Keys, classes, order, label hashes and the 41 names come from Leonida's own table, read from our copy of Leonida.
  This is the same path as `models.h`, and it never touches the Worldsmith DLL.
- Each model name comes from the user's own game files: the SixNG export, plus `journey` from the MIT lists. The
  generator checks every name by MurmurHash3 against Leonida's key. Nothing is guessed: a name that does not hash to
  its key fails the generator.
- Game display text ("Emerus", "Furia") is **not** shipped.
- This matches the user's earlier rule ("rebuild data lists from game files, never extract from the Worldsmith DLL").
  The export file itself is never committed or shipped (PIPELINE.md, Take-Two DMCA).

**Flag for the user:**
- the menu will show "Emerus" only for Leonida's 41 names, and "Buffalo6"-style pretty model names for the rest;
- the game's localized names need option (a)'s text lookup, a later, separate phase, because rows are fixed at start;
- shipping 327 internal model identifiers is the one new kind of data. It is what gta6master and Kerosene ship (MIT).

## 5. Rows to fill

Legend for sources:

| Code | Source |
|---|---|
| L | Leonida (menu, label, key, option, class) |
| VH | vicehook create block and lifetime rule |
| WS | worldsmith by worldsmithh (`ScriptTasks`, PIN / UNPIN, call shapes) |
| K | Kerosene (stream-first, mission entity, seat-then-delete) |
| G6 | gta6master (table identity, radians, names cross-check) |
| GF | the user's game files (model names, verified by hash) |
| P | the port's own choice |

| Page | Label (kind) | Key | Sources of each part | Verdict |
|---|---|---|---|---|
| Vehicle Menu | Spawn Vehicle (submenu) | - | page, 24 class pages "`<Class> (<n>)`", order: L; list: L + GF (G6 / K cross-check) | **works** (pending in-game); replaces the disabled placeholder |
| … > `<Class> (<n>)` | 327 vehicle rows (action) | - | label: L name, else pretty GF name (P); create: VH block + WS `ScriptTasks` (PIN / UNPIN by signature); stream first: K; place in front: L + P (5 m, 9 m for flag 0x10); mission entity + ground: K + WS shapes | **works** (pending in-game) |
| Vehicle Menu | Spawn by name (type it) | - | needs on-screen text entry | **greyed**: no text entry on PC (the spawn half now exists) |
| Spawn Options Menu | Spawn inside (toggle) | `spawnInside` | L option; SET_PED_INTO_VEHICLE with WS shape; K order | **works** |
| Spawn Options Menu | Aircraft spawn in the air (toggle) | - (none in CONFIG.md) | L (CHANGELOG: 400 m up, engine on); class from L; WS shapes for engine / speed; P: 50 m/s for planes | **works** |
| Spawn Options Menu | Delete previous spawn (toggle) | `deletePreviousSpawn` | L option; delete: WS `script_delete` shape + owner-thread pattern; K order (new car, seat, then the old one, never the car I am in) | **works** |
| Spawn Options Menu | Random style (toggle) | `randomStyle` | L option. Leonida's only linked call is ps5:0x6b641e0 (argc 3) on its last-spawned var; what "style" it picks is not mapped. Proposed: the mod shop's random respray (WS palette, already approved for paint). | **greyed behind `kSpawnStyleApproved = false`** until the user OKs W3 |
| Spawn Options Menu | Spawn customized (toggle) | `spawnCustomized` | L option; Leonida's effect not mapped. Proposed: the mod shop's Max upgrades, standard parts (WS install, already approved for Max upgrades). | **greyed behind `kSpawnStyleApproved`** until the user OKs W4 |
| Spawn Options Menu | Delete last spawned (action) | - | L; delete as above | **works** |
| Vehicle Menu > Extras | Clone last car (model) (action) | - | L; GET_ENTITY_MODEL of the last car read as **64-bit** (vicehook: it returns the whole key); then the same spawn | **works** if the 64-bit read holds (in-game check; else IS_MODEL_VALID refuses and logs) |
| Vehicle Menu | Spawn saved car (action) | - | L; `GarageSlots` widened to 64-bit keys (P); same spawn | **works** (in-memory slots, as today) |
| Object Spooner Menu > Spawn Entity Into World | Spawn Vehicle (submenu) + same 24 pages / 327 rows | - | L pages; same spawn, not seated, recorded as `SpawnKind::Vehicle` in the spooner list (P) | **works** |
| Object Spooner Menu > Remove Entities | Delete last object / Delete all objects / Delete everything spawned | - | existing rows; vehicles now deleted with DELETE_VEHICLE on a VEHICLE_TASK owner (WS + K) | **works** (kind-aware delete) |
| Object Spooner Menu > Towing | Spawn a trailer (submenu) | - | L's Trailers class (28) as the page; placed 10 m behind me (P); recorded in the spooner | **works** (spawn only; attach / detach stay greyed) |
| Bodyguard Menu > Vehicle convoy | Spawn convoy car (vehicle list) | - | the guards' convoy driving is not ported (`kConvoy`) | **greyed**: reason becomes the convoy, not the spawn |
| Bodyguard Menu > Other peds > Spawn and attackers | Vehicle attackers (list) | - | attacker models and their attack are not ported | **greyed**: reason drops the spawn part |
| XML Community / Spooner | Saved vehicles (XML), Garage files | - | file pages (Task 9) | unchanged, greyed; the spawn now exists for a later task |

Leonida has **no** "Remove spawned vehicles" row. The two it has are "Delete last spawned" and Spooner's "Delete
everything spawned", both above. Worldsmith's "removed {n} spawned vehicles" is not added: there is no Leonida row
for it.

## 6. Game-memory writes and code patches, for approval

| # | What | Kind | Where | Needed by | Status |
|---|---|---|---|---|---|
| **W1** | PIN (holder, task) gives every create task **one strong GC handle** in the script heap's strong table. UNPIN releases it once the task is done. A task that never finishes keeps it: the leaked-pin crash mode. Kept small by one spawn at a time. | game function we call; it writes the game's own heap | image+0x381a110 / +0x205d410, by signature | every spawn row | the same call as Task 8s (Give all weapons, ped spawn); **needs this phase's OK** (gate `kSpawnVehicleApproved`) |
| W2 | the 96-byte block and the 16-byte handle buffers | our own memory, passed to natives | - | every spawn | **not a game write** |
| **W3** | Random style → the mod shop's respray of the new car (Worldsmith's palette list-entry swap) | game-memory write (approved for paint in the Mod Shop phase) | `mod_shop::Shop::PaintIndex` | Random style | **needs the user's OK** to use it on spawned cars (gate `kSpawnStyleApproved`) |
| **W4** | Spawn customized → the mod shop's Max upgrades on the new car (Worldsmith's item install game functions) | game-function calls that change the car's items (approved for Max upgrades) | `mod_shop::Shop::MaxUpgrades` | Spawn customized | **needs the user's OK** (gate `kSpawnStyleApproved`) |
| - | script-heap switch | - | - | - | **not needed**: the create runs inside a real game script thread's native call, so the task is made under that program's own heap (vicehook §4) |
| - | detour or code patch | - | - | - | **none** |

Everything else is a native call.

## 7. Coexisting with Worldsmith (loaded or not, either order)

- Nothing reads, calls or waits for Worldsmith. The token is looked up per program, per Pump.
- Both mods take PIN handles from the same game free list. Each releases only its own holders.
- One spawn at a time on our side keeps our share at most 1, plus late releases.
- If Worldsmith hooks the same script thread first, the port's existing call-site hook coexistence applies (phase 1).
- A car Worldsmith spawned is never in our list, so our delete rows never touch it. The same holds the other way.

## 8. Risks for in-game testing

1. **Script tasks first.** `docs/in-game-checks.md` (Task 8s section) is not ticked yet. Confirm Give all weapons and
   the Spooner ped spawn before testing cars. They share every step but the cells.
2. **No owning thread.** If no script thread with VEHICLE_TASK ticks within 5 s, the row logs
   `script task: no script thread with task type b160382e3f59ff92 ...` and nothing is made. vicehook saw the token in
   the shared range 0 (2810), so any thread should do.
3. **The car's owner script.** The car belongs to the game script whose thread ran the task. If that script ends or
   cleans up, the car may vanish. Watch for spawned cars disappearing after a mission or area change.
4. **Model streaming.** A key that never loads times out in 10 s and releases the model. Cold loads of big aircraft
   take longer than ped models.
5. **Odd classes.**
   - Trains (flag 0x02): Kerosene lists them as spawnable, but off the rails.
   - Trailers (0x01), the tow ring and damaged buses (0x20): may refuse (error at +0x20, logged) or behave oddly.
   - Boats spawn on land in front of you.
6. **Aircraft in the air.** A plane at 400 m needs its forward speed. 50 m/s is the port's guess, tune it in game.
   Helicopters may need blades spun up; no native for that is used.
7. **DELETE_VEHICLE.** NativeDB's scout reads it as `RELEASE_SCRIPT_VEHICLE_BY_REF`. If the car stays,
   DOES_ENTITY_EXIST logs `vehicle spawn: delete left the car`. No fallback: Worldsmith's game-thread
   `VEHICLE_DELETE` is not ported.
8. **GET_ENTITY_MODEL 64-bit** (Clone last car, Save current car here). If the handler returns only 32 bits, the key
   fails IS_MODEL_VALID and the row logs it. Nothing is created.
9. **Leaked pins.** A create that never reaches status 5 keeps a handle (the port's late release covers slow ones).
   Never spam the rows while the game is loading.
10. **Trackers.** Factory presets can fit a tracker part (Kerosene "No trackers"). A spawned police-style car may bring
    heat. Leonida's own "Remove tracker (no police)" row handles it.
11. **Unload during a spawn.** The unload reset (`ResetJob`) first runs `ScriptTasks::Drain`. Queued steps do
    nothing from then on (no new PIN, no answer). Every task still held with PIN is UNPINned on its own script thread
    once the game is done with it, within 250 ms (half of the 500 ms reset wait). A task still running after that
    stays held, and the log gives the count (`N held task(s) not released within the unload budget`). Then
    `Spawner().Abandon()` releases the model and `Tasks().Abandon()` drops what is left. A car whose create finishes
    during the unload is released but left in the world without its set-up step (mission entity, seat, engine).
    Final review I1, commit 6a5e9ec.

In-game checks (added to `docs/in-game-checks.md` by the plan): `loader.log` lines, one car per class, Spawn inside,
Aircraft in the air, Delete previous, Delete last spawned, Clone, Spooner page, Spawn a trailer, unload mid-spawn,
and Worldsmith loaded before and after.

## 9. Credits to add

- **CREDITS.md:**
  - vicehook (MIT, Ethan Aldrich): create block, lifetime rule; with its *(SHVI)* findings credited to ScriptHook VI's
    docs;
  - Kerosene (MIT, ACDevkit and the Kerosene contributors): stream-first, seat-then-delete, mission entity;
  - gta6master (MIT, gta6master contributors): Leonida table identity, radians, names cross-check;
  - "worldsmith by worldsmithh": `ScriptTasks`, PIN / UNPIN, call shapes;
  - Leonida: the menu, table, classes and names.
- **NOTICES/:** the three MIT licence texts (`vicehook-LICENSE.txt`, `kerosene-LICENSE.txt`,
  `gta6master-LICENSE.txt`), as MIT asks for substantial portions.
- **Code comments:** `// from vicehook (MIT, Ethan Aldrich): …`, `// from Kerosene (MIT): …`,
  `// from gta6master (MIT): …`, `// from worldsmith by worldsmithh (<module>.rs)`, and `// Leonida: …` on each block.
- No mod's DLL was decompiled. Only source and docs were read. Leonida's ELF was read with the port's existing table
  tooling, as for `models.h`.
