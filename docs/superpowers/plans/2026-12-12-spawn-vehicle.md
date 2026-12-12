# Spawn Vehicle Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Fill Leonida's vehicle-spawn rows with a method that works on this build:

- Vehicle Menu > Spawn Vehicle: 24 class pages, 327 cars;
- the Spawn Options Menu;
- Clone last car (model) and Spawn saved car;
- Object Spooner > Spawn Vehicle;
- Towing > Spawn a trailer.

Leonida gives the menu, labels, keys, options and classes. The method combines sources:

| Part | Source |
|---|---|
| Model-mode create block | vicehook |
| Task machinery, PIN / UNPIN | worldsmith, already ported as `ScriptTasks` |
| Stream first, seat then delete, mission entity | Kerosene |
| Table identity, radians | gta6master |

**Architecture:**
- **Data.** Leonida's own vehicle table (kVeh / kVehClass / name pool) is generated into
  `src/features/leonida_tables/vehicles.h` by the existing `tools/leonida_tables.py`. Model names come from the user's
  game files (the SixNG export) plus the MIT lists, each checked by MurmurHash3 against Leonida's key.
- **Pure logic, tested without the game:**
  - `vehicle_catalog.{h,cpp}`: model key hash, labels, class pages, placement;
  - `ModelVehicleCells`: the 96-byte block;
  - `VehicleSpawner`: lifetime, one at a time, model release, abandon.
- **Game side.** A `SpawnBackend` built on `ScriptTasks` runs the create on an owning script thread and the follow-up
  natives on the task's thread. Rows in `vehicle.cpp`, `spooner.cpp` and `bodyguard.cpp` call one process-wide spawner.
- No new internal function, no new memory write, no code patch. PIN / UNPIN (existing signatures) are the only game
  functions called.

**Tech Stack:** C++20 (MSVC /W4, CMake, Ninja, GoogleTest via `build.cmd`); Python 3 stdlib for the generator.

**Spec:** `docs/spawn-vehicle-map.md`. It holds the method, the RVAs, the cell layout, the vehicle-list decision, the
rows, the writes and the risks.

## Global Constraints

- **Never guess an address or a hash.**
  - The only game functions called are PIN / UNPIN, already found by signature (`addresses.cpp` `task_pin` /
    `task_unpin`, start check `CheckTaskFunctions`). On a miss, every spawn row is greyed with `kNoScriptTask` and the
    resolver's `missed task_pin` / `missed task_unpin` line stays the log.
  - Hashes: only those in map section 2. New constants go in `src/features/hashes.h`:
    - DELETE_VEHICLE in the Worldsmith section;
    - HAS_MODEL_LOADED and IS_MODEL_A_VEHICLE in the NativeDB section, each with a `kNativeDbUsed` row.
  - Every hash is asserted at its handler RVA in the real image's native map.
- **No game-memory write and no code patch** beyond W1 (PIN / UNPIN, existing).
  - The block and the handle buffers are our own memory.
  - Random style and Spawn customized (W3 / W4) stay greyed behind `kSpawnStyleApproved = false`.
- **Phase gate.** All spawn rows ship greyed behind `kSpawnVehicleApproved = false` (`spawn.h`) with
  `kSpawnAwaitingApproval` as the reason, until the user OKs W1 for this phase in chat. The implementer flips the
  constant only when the controller passes on the user's yes. Tests cover both states through a `bool approved`
  parameter of `AddVehicleMenu` / `AddObjectSpoonerMenu` (default: the constant).
- **Offline, single player only.** Nothing here touches the network.
- **Coexist with Worldsmith.** Nothing reads, calls or waits on Worldsmith. Our delete rows only ever touch cars in our
  own lists.
- **Never ship a game file.** The SixNG export (`E:\GTA Modding\work\out\modshop_full\vehicles.csv`) is read by the
  generator on the dev machine. Only the generated header (Leonida data + model identifiers) is committed. Game display
  text is never committed.
- **Credit.** Every block names its source in a comment:
  - `// from vicehook (MIT, Ethan Aldrich): …`;
  - `// from Kerosene (MIT): …`;
  - `// from gta6master (MIT): …`;
  - `// from worldsmith by worldsmithh (<module>.rs)`;
  - `// Leonida: …`.

  Task 10 adds CREDITS.md entries and the three MIT licences in `NOTICES/`.
- /W4 clean. All existing tests pass: **1110** at the start. Every new pure function has tests with the exact values
  below.
- **Build and test** from Git Bash in the repo root:
  `LEONIDA_GAME_IMAGE="E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe" LEONIDA_NATIVEDB="%USERPROFILE%\dev\leonida-pc\reference\scripthook-vi-nativedb\db_1794606036_natives.json" cmd //c ".\build.cmd"`
  - Expected: `100% tests passed`, and no `warning C` line.
- **Python tool tests:** `python -I -m unittest discover -s tools -p "test_leonida_tables.py"`.
- **Commits** end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. No push, merge or install. Never
  commit `reference/` or `.superpowers/`.
- Labels and keys are Leonida's exactly. These keys already exist: `spawnInside`, `deletePreviousSpawn`, `randomStyle`,
  `spawnCustomized`. Aircraft spawn in the air has none.

## Review Focus

1. **The block is vicehook's model mode, byte for byte.** Bytes +0x46 / +0x47 are 0, and cell 13 is the token. Tests:
   - `VehicleCreate.ModelCellsAreViceHooks` (Task 3);
   - `VehicleCreate.BlockOffsetsMatchTheHandler` (Task 3).
2. **Task lifetime.**
   - One spawn at a time.
   - The model is released exactly once: after the task answers, on a load timeout, or on Abandon.
   - A late answer after Abandon creates nothing more and touches nothing.
   - UNPIN only at status 5 (ScriptTasks, unchanged).

   Tests: `VehicleSpawn.ReleasesTheModelOnceAfterTheTaskAnswers`, `VehicleSpawn.AbandonReleasesAndIgnoresALateAnswer`
   (Task 5); `SpawnTask.FollowUpsRunOnTheTaskThread` (Task 6).
3. **Delete previous never deletes the car I sit in.** It runs only after the new car exists (and after the seat, if
   Spawn inside is on). Test: `VehicleMenu.DeletePreviousSpawnDeletesTheOldCarAfterTheNewOneButNotMine` (Task 7).
4. **Names are proven.** The generator refuses a name whose MurmurHash3 is not the key, and any of the 327 keys with no
   name. Tests: `test_vehicle_names_must_hash_to_key`, `test_every_key_needs_a_name` (Task 1);
   `VehicleCatalog.EveryNameHashesToItsKey` (Task 2).
5. **The gates.** Greyed by default with the exact reasons. Approved, the rows work. Tests:
   - `VehicleMenu.SpawnRowsWaitForApproval`;
   - `VehicleMenu.RandomStyleAndSpawnCustomizedStayGreyed` (Task 7).
6. **Every new hash is in the real image's native map at the map's RVA.** Test: `NativeDb.SpawnVehicleHashesInRealImageMap`
   (Task 4).

## File Structure

| File | Responsibility |
|---|---|
| `tools/leonida_tables.py`, `tools/test_leonida_tables.py` | read kVeh / kVehClass / name pool, MurmurHash3, `--vehicle-names`, write `vehicles.h` |
| `src/features/leonida_tables/vehicles.h` (generated) | `kVehicles[327]`, `kVehicleClasses[24]` |
| `src/features/vehicle_catalog.{h,cpp}` (new) | `ModelKey`, `VehicleRowLabel`, `VehicleClassLabel`, `ForEachVehicleRow`, `PlaceSpawn` |
| `src/features/script_task.{h,cpp}` | `VehicleCreateBlock`, `ModelVehicleCells` (next to Worldsmith's `VehicleCells`) |
| `src/features/hashes.h` | DELETE_VEHICLE, HAS_MODEL_LOADED, IS_MODEL_A_VEHICLE |
| `src/features/spawn.{h,cpp}` | `VehicleSpawner` (64-bit, async create), `SpawnBackend`, `TaskSpawnBackend`, gates, `SpawnPrefs` |
| `src/features/vehicle.{h,cpp}` | Spawn Vehicle pages, Spawn Options, Clone last car, Spawn saved car; `GarageSlots` to u64 |
| `src/features/spooner.{h,cpp}` | Spawn Vehicle pages, Spawn a trailer, kind-aware delete |
| `src/features/bodyguard.cpp` | the two greyed reasons |
| `src/features/features.cpp` | wire the backend; `ForgetScriptWork` abandons the spawner |
| `CMakeLists.txt`, `tests/CMakeLists.txt` | new sources and test |
| `tests/vehicle_catalog_test.cpp` (new), `script_task_test.cpp`, `vehicle_test.cpp`, `spooner_test.cpp`, `nativedb_test.cpp`, `row_counts_test.cpp`, `leonida_tables_test.cpp` | tests |
| `docs/leonida-features.md`, `docs/in-game-checks.md`, `CREDITS.md`, `NOTICES/*-LICENSE.txt`, `docs/worldsmith-architecture.md` 7a | docs and credits |

---

### Task 1: Generate Leonida's vehicle table

**Files:**
- Modify: `tools/leonida_tables.py`, `tools/test_leonida_tables.py`.
- Create (generated): `src/features/leonida_tables/vehicles.h`.

**Interfaces:**
```python
# leonida_tables.py
VEH_TABLE = 0xF1E30      # menu vaddr of kVeh: 327 x {u64 model; u32 label; u8 cls; u8 flags; u16 name}
VEH_POOL = 0xF32A0       # name pool: class names, then Leonida's 41 vehicle names (u16 offsets)
VEH_CLASSES = 0xFA130    # kVehClass: 24 x {u16 first; u16 count; u32 name; u32 label}
VEH_COUNT, VEH_CLASS_COUNT = 327, 24
def model_key(name: str) -> int: ...          # low 64 bits of MurmurHash3_x64_128(seed 0) of name.lower()
def read_vehicles(data: bytes) -> list[dict]: ...   # model, label, cls, flags, name ('' if none)
def read_vehicle_classes(data: bytes) -> list[dict]: ...  # title, first, count, label
def load_vehicle_names(paths: list[str], keys: set[int]) -> dict[int, tuple[str, str]]:  # key -> (name, source)
    """Each file: a CSV with a 'vehicle' column (SixNG export), a TSV with a 'model' column (gta6master), or
    Kerosene's 'category|name' lines. The first file that names a key wins. A name is kept only if
    model_key(name) == key. Raises if any key of `keys` has no name."""
```
CLI: `gen <elf> <out_dir> --vehicle-names <file> [--vehicle-names <file> ...]`. `check` takes the same options.
Without `--vehicle-names`, `vehicles.h` is not written and `check` skips it.

```cpp
// vehicles.h (generated)
struct VehicleModel {
  const char* model;         // internal model name (user's game files / MIT lists, hash-verified)
  uint64_t key;              // Leonida's key (MurmurHash3 lo64 of model)
  uint32_t label;            // game text hash (not resolved in the port)
  uint8_t cls;               // index into kVehicleClasses
  uint8_t flags;             // Leonida's flags, as read (map section 4)
  const char* leonida_name;  // Leonida's English name, "" if none (41 have one)
};
struct VehicleClass { const char* title; uint16_t first; uint16_t count; uint32_t label; };
inline constexpr VehicleModel kVehicles[] = {...};          // 327, Leonida's order
inline constexpr size_t kVehiclesCount = 327;
inline constexpr VehicleClass kVehicleClasses[] = {...};   // 24
inline constexpr size_t kVehicleClassesCount = 24;
```
The header comment gives:
- the ELF SHA-256;
- the menu vaddrs;
- the name sources with counts (game export 326, gta6master 1);
- the line "Leonida data + model identifiers; no game text".

- [ ] **Step 0: Record the baseline.** Run the build command. Expected: `100% tests passed` with 1110 tests.
- [ ] **Step 1: Write the failing Python tests.**
  - `test_model_key_vectors`:
    - `model_key('player_story000_00') == 0x6B13B6B43F959856`;
    - `model_key('prop_am_gurney_01a') == 0x69A90EE1885248A2`;
    - `model_key('emerus') == 0x9132B1FA6B156C7C`;
    - `model_key('journey') == 0x21D5061307A28EDC`;
    - `model_key('a') == 0x85555565F6597889`;
    - `model_key('abcdefghijklmnopq') == 0x7564747F88BDA657` (17 bytes: one block plus a tail);
    - `model_key('EMERUS') == model_key('emerus')`.
  - `test_read_vehicles_from_synthetic_menu`: a fake loader blob with two records and a pool. The fields come back in
    order, and `name` is the pool string at its u16 offset.
  - `test_vehicle_classes_must_tile`: classes whose `first` is not the running sum, or whose counts do not add to the
    record count, raise.
  - `test_vehicle_names_must_hash_to_key`: a names file with `buffalo` against a key of `emerus` raises
    `SourceError("no name for key 0x9132B1FA6B156C7C")`.
  - `test_every_key_needs_a_name`: as above, with one key not named by any file.
  - `test_first_source_wins_and_is_recorded`: two files that both name a key; the result's source is the first file's
    stem.
  - `test_real_loader_vehicles` (skips without `reference/leonida-v0.6/LeonidaLoader_v0.6.elf`):
    - 327 records and 24 classes;
    - class titles in order, from `"Super"` to `"Trains"` (map section 4);
    - counts `[7, 13, 9, 15, 14, 34, 4, 19, 24, 6, 14, 19, 8, 32, 12, 11, 4, 3, 11, 7, 10, 14, 28, 9]`;
    - record 0 is `(0x9132B1FA6B156C7C, 0x4EE74355, 0, 0, '')`;
    - record 88 has name `'Transgressor'`;
    - record 290 is class 22, flags 1, name `'Advert Trailer'`;
    - 41 records have a name.
  - `test_gen_vehicles_header_deterministic`: two gens with the same inputs give byte-identical `vehicles.h`.
- [ ] **Step 2: Run them.** Expected: FAIL (no `model_key`).
- [ ] **Step 3: Implement.** MurmurHash3 x64_128, seed 0, h1 after the final mix (map section 4; vicehook
  `tools/spawnlist.py`; gta6master). Comment: `# from vicehook (MIT) / gta6master (MIT): model keys are MurmurHash3 lo64`.
- [ ] **Step 4: Generate.**
  ```bash
  python -I tools/leonida_tables.py gen reference/leonida-v0.6/LeonidaLoader_v0.6.elf src/features/leonida_tables \
    --vehicle-names "E:/GTA Modding/work/out/modshop_full/vehicles.csv" \
    --vehicle-names "%USERPROFILE%/dev/leonida-pc/reference/gta6master/data/vehicles.tsv"
  ```
  Expected: `vehicles.h` with 327 entries; sources: game export 326, gta6master 1 (`journey`). `models.h`, `parts.h`,
  `places.h` and `category.h` are unchanged (`git diff --stat` shows only `vehicles.h`).
- [ ] **Step 5: Run the Python tests and the build.** Expected: all pass. `vehicles.h` compiles once a test includes
  it (Task 2).
- [ ] **Step 6: Commit.**
  ```bash
  git add tools/leonida_tables.py tools/test_leonida_tables.py src/features/leonida_tables/vehicles.h
  git commit -m "feat(tables): Leonida's vehicle table with hash-verified model names"
  ```

### Task 2: The vehicle catalog (pure)

**Files:**
- Create: `src/features/vehicle_catalog.h`, `src/features/vehicle_catalog.cpp`, `tests/vehicle_catalog_test.cpp`.
- Modify: `CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/leonida_tables_test.cpp`.

**Interfaces:**
```cpp
namespace leonida::features {
uint64_t ModelKey(std::string_view name);  // MurmurHash3_x64_128 seed 0, low 64 bits, of the lower-cased name
// Leonida's label: its own name when it has one, else the model name prettified (mod_shop::PrettyName: "buffalo6"
// -> "Buffalo6"). The game's text for `label` is not resolved (map section 4).
std::string VehicleRowLabel(const leonida_tables::VehicleModel& v);
std::string VehicleClassLabel(const leonida_tables::VehicleClass& c);  // "<title> (<count>)"
bool IsAircraft(const leonida_tables::VehicleModel& v);  // class Helicopters (14) or Planes (15)
bool IsPlane(const leonida_tables::VehicleModel& v);     // class Planes (15)
bool IsTrailer(const leonida_tables::VehicleModel& v);   // class Trailers (22)
// Calls row(path, index) for each vehicle in Leonida's order; path = base + the class page label. A class filter
// (Spawn a trailer) lists one class's records directly under base, with no class page.
template <class Fn> void ForEachVehicleRow(const rows::Path& base, Fn&& row);
template <class Fn> void ForEachVehicleInClass(const rows::Path& base, uint8_t cls, Fn&& row);

struct SpawnPrefs { bool inside = false; bool aircraft_in_air = false; bool delete_previous = false; };
enum class SpawnSite { Menu, Spooner, Trailer };
// Where and how a spawn goes (port's values, Leonida's "in front of you" and "400 m up"):
struct Placement {
  float forward_m;      // along the player's facing: 5 (9 when flags & 0x10, large); trailer -10
  float up_m;           // 0, or 400 for an aircraft with aircraft_in_air
  bool seat;            // Menu: prefs.inside, or forced for an aircraft in the air; Spooner / Trailer: false
  bool on_ground;       // SET_VEHICLE_ON_GROUND_PROPERLY: !in the air
  bool engine_on;       // in the air
  float forward_speed;  // 50 for a plane in the air, else 0
};
Placement PlaceSpawn(const leonida_tables::VehicleModel& v, const SpawnPrefs& p, SpawnSite site);
}  // namespace leonida::features
```

- [ ] **Step 1: Write the failing tests** (`tests/vehicle_catalog_test.cpp`).
  - `VehicleCatalog.ModelKeyVectors`: the seven vectors of Task 1, Step 1.
  - `VehicleCatalog.EveryNameHashesToItsKey`: for all 327, `ModelKey(v.model) == v.key`. All keys are distinct.
  - `VehicleCatalog.ClassesTileTheTable`:
    - 24 classes;
    - `first` is the running sum and the counts add to 327;
    - every record in `[first, first + count)` has `cls == class index`;
    - titles `kVehicleClasses[0].title == "Super"`, `[22] == "Trailers"`, `[23] == "Trains"`.
  - `VehicleCatalog.RowLabelPrefersLeonidasName`:
    - record 88 → `"Transgressor"`;
    - record 0 (`emerus`, no Leonida name) → `"Emerus"`;
    - a record whose model is `buffalo6` → `"Buffalo6"`.
  - `VehicleCatalog.RowLabelsAreUniquePerClass`: no two rows of a class share a label.
  - `VehicleCatalog.ClassLabelHasTheCount`: `"Super (7)"`, `"Sedans (34)"`, `"Trailers (28)"`.
  - `VehicleCatalog.ForEachVehicleRowWalksLeonidasOrder`:
    - 327 calls;
    - the first path is `{"Vehicle Menu", "Spawn Vehicle", "Super (7)"}` with index 0;
    - the last path is `{..., "Trains (9)"}` with index 326.
  - `VehicleCatalog.ForEachVehicleInClassListsTrailersFlat`: class 22 gives 28 calls, each path exactly the base, with
    indices 290..317.
  - `VehicleCatalog.PlaceSpawn`:
    - an ordinary car, Menu, prefs `{inside=true}` → `{5, 0, true, true, false, 0}`;
    - a flags-0x10 truck → forward 9;
    - a helicopter with `{aircraft_in_air=true}` → `{5, 400, true, false, true, 0}`;
    - a plane, same prefs → forward_speed 50;
    - a helicopter without the option → `{5, 0, prefs.inside, true, false, 0}`;
    - Spooner with `{inside=true}` → `seat == false`;
    - Trailer → `{-10, 0, false, true, false, 0}`.
  - `LeonidaTables.VehiclesHeaderMatchesTheMap` (`tests/leonida_tables_test.cpp`):
    - `kVehiclesCount == 327`, `kVehicleClassesCount == 24`;
    - 41 records with a non-empty `leonida_name`;
    - flag counts `{0: 205, 1: 27, 2: 9, 4: 23, 8: 31, 16: 28, 17: 1, 40: 1, 48: 2}`.
- [ ] **Step 2: Run the build.** Expected: FAIL (`vehicle_catalog.h` not found).
- [ ] **Step 3: Implement.** Comments:
  - `// from vicehook (MIT, Ethan Aldrich) / gta6master (MIT): 64-bit model keys`;
  - `// Leonida: classes, order, names`.
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/vehicle_catalog.* tests/vehicle_catalog_test.cpp tests/leonida_tables_test.cpp CMakeLists.txt tests/CMakeLists.txt
  git commit -m "feat(spawn): vehicle catalog, model keys and placement (Leonida's classes)"
  ```

### Task 3: The model-mode create block

**Files:** Modify `src/features/script_task.h`, `src/features/script_task.cpp`. Test: `tests/script_task_test.cpp`.

**Interfaces:**
```cpp
// from vicehook (MIT, Ethan Aldrich): src/spawn.cpp spawnVehicle, docs/SPAWNING.md 1 and test 6 (the game's own
// initializer, after ScriptHook VI's notes). Model mode: +0x46 and +0x47 both 0, so cell 0 is a 64-bit model key.
struct VehicleCreateBlock {
  uint64_t model = 0;          // +0x00
  uint64_t per_model = 0;      // +0x08 (0 works; a kit hash never finishes, Kerosene NOTES 2026-12-06)
  uint64_t zero10 = 0;         // +0x10
  int32_t zero18 = 0;          // +0x18
  int32_t minus1 = -1;         // +0x1C
  float pos[4] = {};           // +0x20 x, y, z, pad
  float heading = 0;           // +0x30 radians
  uint32_t zero34 = 0;         // +0x34
  uint8_t flags[0x18] = {0, 1, 1};  // +0x38..+0x4F: +0x39 = 1, +0x3A = 1; +0x46 / +0x47 = 0 (model mode)
  float zero50 = 0;            // +0x50
  float minus1f = -1.0f;       // +0x54
  uint64_t zero58 = 0;         // +0x58
};
static_assert(sizeof(VehicleCreateBlock) == 96);
std::vector<uint64_t> ModelVehicleCells(uint64_t model, Vector3 at, float heading, uint32_t token);  // 14 cells
```
Keep `VehicleCells` and `SpawnVehicleByKey` (definition-key mode, for garage records later). Their comment says so.

- [ ] **Step 1: Write the failing tests.**
  - `VehicleCreate.BlockOffsetsMatchTheHandler`: `offsetof` of model 0x00, per_model 0x08, minus1 0x1C, pos 0x20,
    heading 0x30, flags 0x38, minus1f 0x54, zero58 0x58; `sizeof == 96`.
  - `VehicleCreate.ModelCellsAreViceHooks`: with at `{1.5, -2.0, 30.25}`, heading `1.25f` and token 7, the cells are
    exactly `{key, 0, 0, 0xFFFFFFFF00000000, x | y << 32, z, h, 0x10100, 0, 0, 0xBF80000000000000, 0, 0, 7}`
    (vicehook `spawn.cpp:244-246`; `x`, `y`, `z`, `h` are the float bits).
  - `VehicleCreate.ModelModeBytesAreZero`: the bytes of cells 0-11 at +0x46 and +0x47 are 0. Worldsmith's
    `VehicleCells` has +0x46 == 1, the definition-key mode, kept as a regression note.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.** `ModelVehicleCells` memcpys a `VehicleCreateBlock` into 12 cells, then appends cancel 0
  and the token.
- [ ] **Step 4: Run the build.** Expected: all pass. `ScriptTask.CellsAreWorldsmiths` is unchanged.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/script_task.h src/features/script_task.cpp tests/script_task_test.cpp
  git commit -m "feat(spawn): vicehook's model-mode create block"
  ```

### Task 4: Hashes and the real-image check

**Files:** Modify `src/features/hashes.h`. Test: `tests/nativedb_test.cpp`.

**Interfaces:**
```cpp
// Worldsmith section (spawn.rs script_delete:1430; public.tsv DELETE_VEHICLE)
inline constexpr uint64_t DELETE_VEHICLE = 0x73B58F071DF56F62;  // (&car) [spawn.rs:1430; 1]
// NativeDB section ("Spawn Vehicle": Kerosene's stream-first and model check)
inline constexpr uint64_t HAS_MODEL_LOADED = 0x622A2E49ED7C4747;    // (Hash model) -> BOOL [nativedb corroborated; argc 1]
inline constexpr uint64_t IS_MODEL_A_VEHICLE = 0xD21824F5CAB09D98;  // (Hash model) -> BOOL [nativedb corroborated; argc 1]
// kNativeDbUsed: {HAS_MODEL_LOADED, 1, "HAS_MODEL_LOADED"}, {IS_MODEL_A_VEHICLE, 1, "IS_MODEL_A_VEHICLE"}
```

- [ ] **Step 1: Write the failing test.** `NativeDb.SpawnVehicleHashesInRealImageMap` (the `RealImageMap()` loader of
  phase 2; skips without the image). `map.at(h)` equals:

  | Hash | RVA |
  |---|---|
  | `task_hash::CREATE_VEHICLE` | 0x4a80260 |
  | `DELETE_VEHICLE` | 0x4a80530 |
  | `HAS_MODEL_LOADED` | 0x44695e0 |
  | `IS_MODEL_A_VEHICLE` | 0x4460540 |
  | `IS_MODEL_VALID` | 0x445f9b0 |
  | `REQUEST_MODEL` | 0x4461060 |
  | `SET_MODEL_AS_NO_LONGER_NEEDED` | 0x4460770 |
  | `SET_PED_INTO_VEHICLE` | 0x4bf8ea0 |
  | `SET_ENTITY_AS_MISSION_ENTITY` | 0x3c12f00 |
  | `DOES_ENTITY_EXIST` | 0x3c07510 |
  | `GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS` | 0x3c0bd10 |
  | `GET_ENTITY_HEADING` | 0x3c09ed0 |
  | `SET_VEHICLE_ON_GROUND_PROPERLY` | 0x4a94020 |
  | `SET_VEHICLE_ENGINE_ON` | 0x4a93160 |
  | `SET_VEHICLE_FORWARD_SPEED` | 0x4a933c0 |
  | `GET_ENTITY_MODEL` | 0x3c0a460 |

  The existing `kNativeDbUsed` check covers the two new NativeDB rows (trusted, argc 1, name).
- [ ] **Step 2: Run the build.** Expected: FAIL (unknown names).
- [ ] **Step 3: Add the constants.**
- [ ] **Step 4: Run the build.** Expected: all pass. The test runs, and does not skip.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/hashes.h tests/nativedb_test.cpp
  git commit -m "feat(spawn): DELETE_VEHICLE, HAS_MODEL_LOADED, IS_MODEL_A_VEHICLE, checked in the real image"
  ```

### Task 5: VehicleSpawner: 64-bit keys, async create, task lifetime

**Files:** Modify `src/features/spawn.h`, `src/features/spawn.cpp`. Test: `tests/vehicle_test.cpp` (the
`VehicleSpawn.*` group and its `SpawnRig`).

**Interfaces:**
```cpp
inline constexpr bool kSpawnVehicleApproved = false;  // W1 (docs/spawn-vehicle-map.md 6); flipped on the user's yes
inline constexpr bool kSpawnStyleApproved = false;    // W3 / W4
inline constexpr std::string_view kSpawnAwaitingApproval =
    "the vehicle spawn holds each create task with the game's PIN / UNPIN (a strong handle in the script heap, "
    "released when the task ends); waiting for the user's OK for this phase (docs/spawn-vehicle-map.md W1)";
inline constexpr std::string_view kModelNotVehicle = "that model is not a vehicle in this game";
inline constexpr std::string_view kCarNotMade = "the car could not be made";  // existing text kept

struct SpawnRequest {
  uint64_t model = 0;
  Placement place;   // vehicle_catalog.h
};
using CarFn = std::function<void(EntityHandle)>;  // null handle: none
struct SpawnBackend {
  std::function<bool(uint64_t)> valid;     // IS_MODEL_VALID && IS_MODEL_A_VEHICLE
  std::function<void(uint64_t)> request;   // REQUEST_MODEL (key, 0)
  std::function<bool(uint64_t)> loaded;    // HAS_MODEL_LOADED
  std::function<void(const SpawnRequest&, CarFn)> create;  // async: calls CarFn exactly once, in a later Pump
  std::function<void(uint64_t)> release;   // SET_MODEL_AS_NO_LONGER_NEEDED
  std::function<void(EntityHandle, std::function<void(bool gone)>)> remove;  // async delete
  bool complete() const;
};
enum class SpawnResult { Started, Busy, Unavailable, Invalid };
class VehicleSpawner {
 public:
  SpawnResult Spawn(const SpawnRequest& req, DoneFn done = {});
  void Delete(EntityHandle car, std::function<void(bool gone)> done = {});
  bool busy() const;
  uint64_t pending_model() const;  // 0 when idle
  EntityHandle last() const;
  void Forget(EntityHandle car);   // last() cleared if it is this car
  void SetBackend(SpawnBackend b); // features.cpp, at start
  void Abandon();
};
```
Lifetime:
- `Spawn` checks `valid`, then requests the model.
- Each Pump it looks at `loaded`; past `kTimeoutMs` it releases the model and says `kModelDidNotLoad`.
- Once the model is loaded it calls `create` and stays busy.
- The `CarFn` releases the model **once**, clears busy and sets `last()`. A null car says `kCarNotMade`.
- `Abandon` releases a model still held, clears busy, bumps the generation and forgets `last()`.
- A `CarFn` that arrives after `Abandon` (stale generation) does nothing. In particular it does not release again: the
  car, if any, is left in the world.

- [ ] **Step 1: Rewrite the `VehicleSpawn.*` tests on the new interface** (SpawnRig: a fake backend logging
  `"valid? 7"`, `"request 7"`, `"loaded? 7"`, `"create 7"`, `"release 7"`, `"remove {9,9}"`; `create` stores its
  `CarFn` for the test to answer).
  - `VehicleSpawn.LoadsAcrossTicksThenCreatesAndReleasesAfterTheTaskAnswers`:
    - Pumps until loaded;
    - the log is `{"valid? 7", "request 7", "loaded? 7", "loaded? 7", "create 7"}` with busy still true;
    - answering `{0x44, 0x45}` appends `"release 7"`, `busy() == false`, `last() == {0x44, 0x45}`, and `done` got it.
  - `VehicleSpawn.ReleasesTheModelOnceAfterTheTaskAnswers`: answering a null car appends one `"release 7"`, says
    `"the car could not be made"`, and leaves `last()` unchanged. A second answer through the same `CarFn` is ignored
    (no second release).
  - `VehicleSpawn.ASecondRequestWhileSpawningIsRefused`: also while waiting on the task; `"a car is still spawning"`,
    and the log is unchanged.
  - `VehicleSpawn.ATimeoutGivesUpCleanly`: not loaded after 10 000 ms → `"release 7"` once, `kModelDidNotLoad`, no
    create.
  - `VehicleSpawn.AnInvalidModelIsRefusedBeforeAnyRequest`: `valid` false → `SpawnResult::Invalid`,
    `"that model is not a vehicle in this game"`, log `{"valid? 7"}`.
  - `VehicleSpawn.AbandonReleasesAndIgnoresALateAnswer`: Abandon while waiting on the task → `"release 7"`, not busy.
    The late answer `{0x44, 0x45}` logs nothing, `last()` stays null, and `done` is not called.
  - `VehicleSpawn.KeysAreSixtyFourBit`: `Spawn({0x9132B1FA6B156C7C, …})` logs `"valid? 9132b1fa6b156c7c"` (the full key).
  - `VehicleSpawn.NoBackendIsUnavailable`: says the existing `kSpawnUnavailable` text, which now reads "script tasks
    are not available on this game image (PIN / UNPIN)".
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.** `Spawner()` starts with no backend; Task 6 sets it. Comments:
  - `// from Kerosene (MIT): stream the model first, release after the create`;
  - `// from vicehook (MIT): never release a task before it is done (ScriptTasks)`.
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/spawn.h src/features/spawn.cpp tests/vehicle_test.cpp
  git commit -m "feat(spawn): 64-bit, task-based VehicleSpawner with one-time model release"
  ```

### Task 6: The script-task backend and the delete

**Files:** Modify `src/features/spawn.h`, `src/features/spawn.cpp`, `src/features/features.cpp`. Test:
`tests/script_task_test.cpp` (its `Rig` with `FakeTaskGame` and the fake native log).

**Interfaces:**
```cpp
// spawn.h
SpawnBackend TaskSpawnBackend(ScriptTasks& tasks);
```
- **create:**
  1. `tasks.Run(VEHICLE_TASK, CREATE_VEHICLE, [req](token) { return ModelVehicleCells(req.model, at, heading, token); }, …)`.
     `at` and `heading` are computed **inside the cells lambda**, so they are read on the owning thread:
     `me = PLAYER_PED_ID`, `at = GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me, {0, forward_m, up_m})`,
     `heading = GET_ENTITY_HEADING(me)`.
  2. On ok with a non-null car, `tasks.OnThread(o.thread, …)` runs, in this order:
     - SET_ENTITY_AS_MISSION_ENTITY (car, 1, 1);
     - if `on_ground`, SET_VEHICLE_ON_GROUND_PROPERLY (car, 0, 0, 0);
     - if `seat`, SET_PED_INTO_VEHICLE (me, car, 0xFFFFFFFF);
     - if `engine_on`, SET_VEHICLE_ENGINE_ON (car, 1, 1, 0);
     - if `forward_speed > 0`, SET_VEHICLE_FORWARD_SPEED (car, speed, 0).

     Then CarFn(car). If the thread misses, CarFn(car) runs anyway, as `SpawnPed` does.
  3. A failure calls CarFn({}).
- **remove:** `tasks.OnOwner(VEHICLE_TASK, …)` runs SET_ENTITY_AS_MISSION_ENTITY (car, 1, 1), DELETE_VEHICLE (&h)
  (a 2-cell copy of the handle) and DOES_ENTITY_EXIST (car). `done(!exists)`. A miss calls `done(false)`.
  Log `vehicle spawn: delete left the car` when it still exists.
- **valid / request / loaded / release:** the natives of map section 2.
- `features.cpp`: `Spawner().SetBackend(TaskSpawnBackend(Tasks()))` when `ScriptTasksAvailable()` at build.
  `ForgetScriptWork` and `ResetJob` call `Spawner().Abandon()` (ResetJob already does).

- [ ] **Step 1: Write the failing tests.**
  - `SpawnTask.CreatesWithViceHooksCellsOnAnOwningThread`:
    - the fake owns VEHICLE_TASK;
    - the player is `{0x11, 0x22}`, the offset returns `{10, 20, 30}`, the heading is `1.0f`;
    - the CREATE_VEHICLE slots equal `ModelVehicleCells(0x9132B1FA6B156C7C, {10, 20, 30}, 1.0f, FakeTaskGame::kToken)`;
    - GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS got `{0x11, 0x22, bits(0.0f) | uint64_t(bits(5.0f)) << 32, bits(0.0f)}` (x 0, forward 5, up 0).
  - `SpawnTask.FollowUpsRunOnTheTaskThread`: `game.Finish(0, {0x44, 0x45})`, then Pumps on another thread id first
    (nothing sent), then on the task's thread. The calls in order:
    - `{SET_ENTITY_AS_MISSION_ENTITY, {0x44, 0x45, 1, 1}}`;
    - `{SET_VEHICLE_ON_GROUND_PROPERLY, {0x44, 0x45, 0, 0, 0}}`;
    - `{SET_PED_INTO_VEHICLE, {0x11, 0x22, 0x44, 0x45, 0xFFFFFFFF}}` (with seat).

    CarFn got `{0x44, 0x45}`.
  - `SpawnTask.AircraftInTheAirStartsTheEngineAndThePlaneMoves`:
    - placement `{5, 400, true, false, true, 50}`;
    - the offset call has up 400;
    - no ON_GROUND call;
    - `{SET_VEHICLE_ENGINE_ON, {0x44, 0x45, 1, 1, 0}}`, `{SET_VEHICLE_FORWARD_SPEED, {0x44, 0x45, bits(50.0f), 0}}`.
  - `SpawnTask.AGameErrorGivesNoCar`: `game.Finish(1, {})` → CarFn({}); no follow-up call.
  - `SpawnTask.DeleteRunsOnAnOwnerAndChecksExistence`: `remove({0x44, 0x45})` sends, in order:
    - `{SET_ENTITY_AS_MISSION_ENTITY, {0x44, 0x45, 1, 1}}`;
    - DELETE_VEHICLE with one slot that points at `{0x44, 0x45}`;
    - `{DOES_ENTITY_EXIST, {0x44, 0x45}}`.

    `done(true)` when the fake says gone; `done(false)` plus the log line when it exists.
  - `SpawnTask.DeleteWithNoOwnerInTimeSendsNothing`: no VEHICLE_TASK owner for 5 s → `done(false)` and no DELETE_VEHICLE.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.** Comments:
  - `// from worldsmith by worldsmithh (scriptspawn.rs run_task, spawn.rs script_delete / seat_driver)`;
  - `// from vicehook (MIT): model-mode cells`;
  - `// from Kerosene (MIT): mission entity; seat before the old car goes`.
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/spawn.h src/features/spawn.cpp src/features/features.cpp tests/script_task_test.cpp
  git commit -m "feat(spawn): script-task backend (create on an owner, follow-ups on its thread, delete)"
  ```

### Task 7: Vehicle Menu: Spawn Vehicle pages and Spawn Options

**Files:** Modify `src/features/vehicle.h`, `src/features/vehicle.cpp`. Test: `tests/vehicle_test.cpp`.

**Interfaces:**
```cpp
void AddVehicleMenu(FeatureRegistry& reg, GarageSlots& garage = Garage(), mod_shop::Shop* shop = nullptr,
                    VehicleSpawner* spawner = nullptr, bool approved = kSpawnVehicleApproved,
                    bool style_approved = kSpawnStyleApproved);
```
Rows, in Leonida's places:
- **Spawn Vehicle:** the placeholder action is removed. `ForEachVehicleRow({"Vehicle Menu", "Spawn Vehicle"}, …)`
  adds 327 actions. Each calls `spawner->Spawn({v.key, PlaceSpawn(v, prefs, SpawnSite::Menu)}, after)`. `after`
  handles Delete previous spawn: if it is on, the previous car exists, it is not the new car and it is not
  `GET_VEHICLE_PED_IS_USING(me)`, then `spawner->Delete(prev)`.
- **Spawn Options Menu:**
  - Spawn inside (`spawnInside`), Aircraft spawn in the air (no key) and Delete previous spawn
    (`deletePreviousSpawn`): toggles that set `SpawnPrefs`;
  - Delete last spawned: `spawner->Delete(spawner->last())`, then `Forget`. Nothing spawned → notify
    `"Nothing spawned yet"` (Leonida's string).
- **Random style** (`randomStyle`) and **Spawn customized** (`spawnCustomized`): stay greyed with
  `"waiting for the user's OK to apply the mod shop's <respray | Max upgrades> to spawned cars (docs/spawn-vehicle-map.md W3 / W4)"`
  while `style_approved` is false. Approved, `after` calls `shop->PaintIndex(car, kColourStride, rand() % n)` or
  `shop->MaxUpgrades(car, "")`, each only when `shop->Unavailable(...)` is empty.
- Every spawn row is greyed when `!approved`, with `kSpawnAwaitingApproval`, or without script tasks, with
  `kNoScriptTask`.
- Spawn by name (type it) keeps a greyed reason: `"needs on-screen text entry (not ported yet)"`.

- [ ] **Step 1: Write the failing tests** (Rig with a fake spawner backend that records `Spawn` requests and answers
  `{0x44, 0x45}`).
  - Update `VehicleMenu.RowsAreLeonidasInLeonidasOrder`:
    - `r.reg.size() == 134u - 1u + 327u`;
    - the Vehicle Menu page labels start with `"Spawn Vehicle"` as a **submenu** (no `Na()`), then
      `Na("Spawn by name (type it)")`, `"Spawn Options Menu"`;
    - the Spawn Vehicle page labels are the 24 `VehicleClassLabel`s in order.
  - `VehicleMenu.SpawnRowsWaitForApproval`: built with `approved = false`, every row under "Spawn Vehicle" plus Spawn
    inside, Aircraft spawn in the air, Delete previous spawn, Delete last spawned, Clone last car (model) and Spawn
    saved car has `unavailable == kSpawnAwaitingApproval`, and no apply.
  - `VehicleMenu.SpawnVehicleRowSpawnsLeonidasKey` (approved):
    - running "Emerus" on page "Super (7)" makes one request `{0x9132B1FA6B156C7C, {5, 0, false, true, false, 0}}`;
    - with Spawn inside on, `seat == true`;
    - "Transgressor" spawns `0x72439F02BA1A9AC3`.
  - `VehicleMenu.AircraftSpawnInTheAirOnlyLiftsAircraft`: with the option on, a helicopter row gives up 400 and
    seat; a Super car row gives up 0.
  - `VehicleMenu.DeletePreviousSpawnDeletesTheOldCarAfterTheNewOneButNotMine`:
    - spawn A → `{0x44, 0x45}`, then B → `{0x46, 0x47}`: one `Delete({0x44, 0x45})`, after B's answer;
    - with GET_VEHICLE_PED_IS_USING returning A: no delete;
    - with the option off: no delete.
  - `VehicleMenu.DeleteLastSpawnedDeletesTheLastCarOnce`: one Delete of `last()`, then `last()` is null. A second press
    says `"Nothing spawned yet"`.
  - `VehicleMenu.RandomStyleAndSpawnCustomizedStayGreyed`: by default both are greyed with the W3 / W4 reasons and keep
    their keys `randomStyle`, `spawnCustomized`.
  - `VehicleMenu.SpawnRowsGreyedWithoutScriptTasks`: approved, but `SetTaskEnv({})` → `kNoScriptTask`.
  - Update `VehicleMenu.UnavailableRowsEnqueueNothing` and `RowCounts.*` (Task 10 sets the final numbers).
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.** Comments:
  - `// Leonida: Spawn Vehicle from kVeh (menu 0xF1E30) / kVehClass (menu 0xFA130); Spawn Options vars 0x118fec / 0x1465d0 / 0x118fe8`;
  - `// from Kerosene (MIT): delete the old car after the new one, never the one I am in`.
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/vehicle.h src/features/vehicle.cpp tests/vehicle_test.cpp
  git commit -m "feat(vehicle): Leonida's Spawn Vehicle pages and spawn options"
  ```

### Task 8: Clone last car (model) and Spawn saved car

**Files:** Modify `src/features/vehicle.h`, `src/features/vehicle.cpp`. Test: `tests/vehicle_test.cpp`.

**Interfaces:**
- `GarageSlots` stores `uint64_t`:
  - `void Save(uint64_t)`;
  - `std::optional<uint64_t> At(int)`;
  - `Load(int, std::optional<uint64_t>)`;
  - `SlotText` shows the row label of the matching `kVehicles` entry ("Emerus"), else `"model 0x…"` with 16 hex digits.
- "Save current car here" reads `Call<uint64_t>(GET_ENTITY_MODEL, car)` (vicehook: the whole key).
- Clone last car (model): the last car is the current or last-used car (the existing `MyCar` state). Its 64-bit model
  is spawned with `PlaceSpawn` of its catalog entry, or of a plain car when it is not in the catalog.
- Spawn saved car: spawns the selected slot's key the same way.

- [ ] **Step 1: Write the failing tests.**
  - `GarageSlots.HoldSixtyFourBitKeysAndNameThem`: `Save(0x9132B1FA6B156C7C)` → `At(1) == 0x9132B1FA6B156C7C`,
    `SlotText() == "Emerus"`. `Save(0x1)` → `"model 0x0000000000000001"`.
  - `VehicleMenu.SaveCurrentCarKeepsTheWholeKey`: GET_ENTITY_MODEL returning `0x9132B1FA6B156C7C` is stored whole.
  - `VehicleMenu.CloneLastCarSpawnsItsModel`: car `{0x44, 0x45}` with model `0x4A107770FE63D53A` makes one request
    with that key. On foot with no last car, there is no request.
  - `VehicleMenu.SpawnSavedCarSpawnsTheSlot`: an empty slot makes no request and notifies `"Empty"`. A filled slot
    makes one request with its key.
  - Update `GarageSlots.SelectClampsAndLoadFillsASlot` and `xml_community` uses of `Load` to `uint64_t`.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/vehicle.h src/features/vehicle.cpp src/features/xml_community.cpp tests/vehicle_test.cpp tests/xml_community_test.cpp
  git commit -m "feat(vehicle): Clone last car and Spawn saved car with 64-bit model keys"
  ```

### Task 9: Object Spooner: Spawn Vehicle, Spawn a trailer, kind-aware delete; Bodyguard reasons

**Files:** Modify `src/features/spooner.h`, `src/features/spooner.cpp`, `src/features/bodyguard.cpp`. Test:
`tests/spooner_test.cpp`, `tests/bodyguard_test.cpp`.

**Interfaces:**
```cpp
// ObjectSpooner
void SpawnVehicle(VehicleSpawner& spawner, const leonida_tables::VehicleModel& v, SpawnSite site);
// records {car, v.key, SpawnKind::Vehicle} on success; journal "try" / "ok" as for peds
```
- Delete: `DeleteWhere` deletes a `SpawnKind::Vehicle` entry through `VehicleSpawner::Delete` (VEHICLE_TASK owner).
  Other kinds keep DELETE_PED on a PED_TASK owner. Delete last object, Delete all objects and Delete everything
  spawned cover vehicles. Delete spawned animals does not.
- Pages:
  - `{"Object Spooner Menu", "Spawn Entity Into World", "Spawn Vehicle"}`: `ForEachVehicleRow`, SpawnSite::Spooner;
  - `{"Object Spooner Menu", "Towing", "Spawn a trailer"}`: `ForEachVehicleInClass(…, 22, …)`, SpawnSite::Trailer.

  Each replaces its placeholder.
- Bodyguard:
  - "Spawn convoy car (vehicle list)" greyed with `kConvoy` alone;
  - "Vehicle attackers" greyed with its attackers reason, without `kSpawnUnavailable`.

- [ ] **Step 1: Write the failing tests.**
  - Update `ObjectSpoonerMenu.RowsAreLeonidasInLeonidasOrder`: `31u - 1u + 1664u - 1u + 327u - 1u + 28u`. The Spawn
    Entity Into World page has `"Spawn Vehicle"` as a submenu with 24 class pages. Towing has `"Spawn a trailer"` as a
    submenu with 28 rows, the first `"Advert Trailer"`.
  - `ObjectSpoonerMenu.VehicleRowSpawnsInFrontWithoutSeating`: "Emerus" → request
    `{0x9132B1FA6B156C7C, {5, 0, false, true, false, 0}}` even with Spawn inside on. On answer, the list holds
    `{{0x44, 0x45}, 0x9132B1FA6B156C7C, Vehicle}`, and the journal has `try 9132b1fa6b156c7c` /
    `ok 9132b1fa6b156c7c`.
  - `ObjectSpoonerMenu.TrailerRowSpawnsBehind`: "Advert Trailer" → forward -10, no seat.
  - `ObjectSpoonerMenu.DeleteEverythingDeletesCarsAsVehicles`: a ped and a car in the list. DELETE_PED goes to the ped
    only, `VehicleSpawner::Delete` to the car only, and both are forgotten once gone.
  - `ObjectSpoonerMenu.DeleteSpawnedAnimalsLeavesCars`.
  - `ObjectSpoonerMenu.VehiclePagesWaitForApproval`: with `approved = false`, all 355 rows are greyed with
    `kSpawnAwaitingApproval`.
  - `BodyguardMenu.ConvoyAndVehicleAttackersNameTheirOwnReason`: neither reason contains "vehicle factory".
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.** Comments: `// Leonida: Spawn Entity Into World > Spawn Vehicle, Towing > Spawn a trailer
  (CHANGELOG v0.6)`.
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/spooner.h src/features/spooner.cpp src/features/bodyguard.cpp tests/spooner_test.cpp tests/bodyguard_test.cpp
  git commit -m "feat(spooner): Spawn Vehicle and Spawn a trailer pages; cars deleted as vehicles"
  ```

### Task 10: Counts, docs, credits, in-game checks

**Files:**
- Modify:
  - `tests/row_counts_test.cpp`;
  - `docs/leonida-features.md`;
  - `docs/in-game-checks.md`;
  - `docs/worldsmith-architecture.md` (7a);
  - `CREDITS.md`.
- Create: `NOTICES/vicehook-LICENSE.txt`, `NOTICES/kerosene-LICENSE.txt`, `NOTICES/gta6master-LICENSE.txt` (the
  licence files, unchanged).

- [ ] **Step 1: Update `RowCounts.*`.** Defaults: `kSpawnVehicleApproved = false`, so the new rows are counted greyed.
  - With script tasks:
    - `"Vehicle Menu: 47 of 460"`;
    - `"Object Spooner Menu: 1669 of 2047"`;
    - `"total: 8848 of 10225"`.
  - Without script tasks: Vehicle `47 of 460`, Spooner and total as their current available counts over the new
    totals.
  - A new test `RowCounts.SpawnRowsWhenApproved` builds the two menus with `approved = true` and script tasks:
    - `"Vehicle Menu: 380 of 460"` (47 + 327 vehicles + Spawn inside, Aircraft spawn in the air, Delete previous
      spawn, Delete last spawned, Clone last car, Spawn saved car);
    - `"Object Spooner Menu: 2024 of 2047"` (1669 + 327 + 28).
- [ ] **Step 2: Docs.**
  - `docs/leonida-features.md`: each row of map section 5 gets
    **PC (spawn): ported (waiting for the user's OK, W1)** with its sources, or its new greyed reason.
  - `docs/worldsmith-architecture.md` 7a: one paragraph on the model-mode block (vicehook) next to Worldsmith's
    definition mode.
  - `docs/in-game-checks.md`, new section "Spawn Vehicle", with these checks:
    - `loader.log` has `script tasks: PIN …, UNPIN …`;
    - one car from each of Super, Motorcycles, Boats, Helicopters, Planes, Trailers and Trains appears in front;
    - Spawn inside seats me;
    - Aircraft in the air: 400 m up, engine on, a plane keeps flying;
    - Delete previous spawn removes the old car only after I am in the new one;
    - Delete last spawned;
    - Clone last car;
    - Save current car here + Spawn saved car;
    - Spooner > Spawn Vehicle, then Delete everything spawned;
    - Spawn a trailer;
    - unload during a spawn: no crash, the unload completes;
    - with Worldsmith loaded before and after Yoobe, both mods spawn and neither deletes the other's car;
    - spawned cars do not vanish after 2 minutes and an area change (map risk 3).
- [ ] **Step 3: Credits.** CREDITS.md gets three new sections and one addition:
  - **vicehook** (MIT, Ethan Aldrich): the model-mode create block, the release-only-when-done rule, the 64-bit keys;
    its notes cite ScriptHook VI's docs;
  - **Kerosene** (MIT, ACDevkit and the Kerosene contributors): stream first, seat then delete, mission entity, the
    model-name cross-check;
  - **gta6master** (MIT, gta6master contributors): the identity of Leonida's vehicle tables, radians, the names
    cross-check;
  - the worldsmith section: one sentence for the vehicle spawn (`ScriptTasks`, PIN / UNPIN, `script_delete` and
    `seat_driver` call shapes).

  The Leonida section names the vehicle table and its 41 names.
- [ ] **Step 4: Run the build.** Expected: `100% tests passed`, no `warning C`. The count is 1110 plus the new tests.
- [ ] **Step 5: Commit.**
  ```bash
  git add tests/row_counts_test.cpp docs/leonida-features.md docs/in-game-checks.md docs/worldsmith-architecture.md CREDITS.md NOTICES/vicehook-LICENSE.txt NOTICES/kerosene-LICENSE.txt NOTICES/gta6master-LICENSE.txt
  git commit -m "docs(spawn): rows, in-game checks, credits (vicehook, Kerosene, gta6master, worldsmith, Leonida)"
  ```

### After the user's OK (not part of this plan's commits)

- Flip `kSpawnVehicleApproved` to `true` (and `kSpawnStyleApproved` only if W3 / W4 are approved).
- Update `RowCounts.PerMenuAvailableRowsWithScriptTasks` to the approved numbers.
- Build, install with `tools/install-dev.cmd` when the user asks, then run the in-game checks.
