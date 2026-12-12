# Enable greyed rows with the ScriptHook VI NativeDB: Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Turn on every greyed Leonida PC row whose game function can be named with trusted evidence from the
ScriptHook VI NativeDB for Xbox build 1.0.2.1, menu by menu, without a single guessed native.

**Architecture:** The NativeDB (`reference/scripthook-vi-nativedb/db_1794606036_natives.json`, git-ignored, CC BY 4.0)
names Xbox native hashes with a confidence level, argc and argument cells. A tool lists only the trusted entries; a
test pins every NativeDB hash the features use to a trusted entry with the exact argc. Each menu task maps its greyed
rows to trusted natives by what the row does, cross-checked against Leonida's PS5 call evidence (Part C of
`docs/leonida-features.md`), and leaves every row it cannot prove greyed.

**Tech Stack:** C++20 (MSVC, CMake + Ninja, GoogleTest), Python 3.13 for the tool (stdlib only).

**Spec:** `docs/superpowers/plans/2026-12-07-leonida-pc-port.md` (Global Constraints, still binding),
`docs/leonida-features.md` (Part C: per-row PS5 evidence), `docs/worldsmith-architecture.md` §4 (call rules),
`reference/scripthook-vi-nativedb/README.md` (data licence and confidence levels).

## Evidence gathered before this plan (2026-12-08)

- NativeDB: 6,829 entries; all 6,820 handlers of our `.pdata` scan are in it **at the same RVA**.
- Confidence counts: corroborated 1,165, guide 550, inferred-medium 209, scout-high 147, guide-order-conflict 52,
  inferred-high 41, vi-natives 32, verified-descriptive 22, verified-high 20, verified-medium 18, verified-deny 2,
  unnamed 4,571.
- Against Worldsmith's names: verified-high/medium agree 14 of 14; corroborated agree 130 of 133 (one real conflict:
  0x09D5557CAEFDE2C9, Worldsmith GET_PREV_WEATHER_TYPE_HASH vs NativeDB GET_NEXT_WEATHER_TYPE_HASH_NAME); guide 7 of
  10; inferred-medium 2 of 10; scout-high 0 of 4.
- argc: NativeDB argc equals the argc of 89 of the 90 hashes in `src/features/hashes.h`; the exception PAUSE_CLOCK
  (NativeDB 2, Worldsmith passes 2, the port passes 1; the second slot is unused by the handler).

## Global Constraints

- Everything in the 2026-12-07 plan's Global Constraints still holds: build 1.0.2.1 only; no hard-coded addresses;
  no game-code patching beyond the PLAYER_PED_ID call-site swap; no save-game writes; no network; never guess a
  native; Worldsmith compatibility; no Leonida, Worldsmith or game bytes in the repo or a release.
- **Trusted NativeDB entry:** `vi.confidence` is one of `verified-high`, `verified-medium`, `verified-descriptive`,
  `corroborated`. Every other level (`guide`, `guide-order-conflict`, `inferred-*`, `scout-*`, `vi-natives`,
  `verified-deny`, `unnamed`) is never used.
- **Worldsmith first:** a hash Worldsmith names keeps Worldsmith's name and call shape. NativeDB is used only for
  hashes Worldsmith does not name. Hash 0x09D5557CAEFDE2C9 is excluded.
- **Exact call shape:** the slots passed equal the entry's `vi.argc` (an entity handle is 2 cells, a vector 2 cells,
  as `vi.cells` shows). Never fewer, never more.
- **A row may be enabled only if all hold:**
  1. each native it calls is trusted (or Worldsmith-named);
  2. the native's name and parameter list do what the row's label and Leonida's Part C notes say;
  3. where Part C lists PS5 calls for the row, one of them has the same argc as the chosen native (Part C's argc may
     be `?`; then this check is skipped and the reason is written in the commit message);
  4. every constant passed (enum, flag, type id, model hash) comes from Leonida's own tables, Worldsmith's source,
     or the NativeDB entry's evidence/comment, with that source in a code comment;
  5. it has a unit test with the fake invoker asserting the exact hash and every slot value;
  6. it has an entry in `docs/in-game-checks.md`.
  Otherwise the row stays greyed; its reason is updated if the old reason is no longer the true one.
- Rows that change saved progress (Stats, relationships, criminal profile) stay greyed (2026-12-07 ruling).
- Credit: `CREDITS.md` and `README.md` carry: GTA VI NativeDB from ScriptHook VI
  (https://github.com/modpapi/scripthook-vi), licensed under CC BY 4.0; changed: a selection of entries was used.
- Work stays on branch `feat/leonida-pc-port` (user decision: merge only after the in-game test passes).

## Review Focus

1. **A trusted name that is still wrong** (about 1 in 100 corroborated names). Expected: caught by the Part C argc
   cross-check and the in-game check; the reviewer checks each new native's name against its row's Part C evidence.
2. **An unsourced constant** (explosion type, task flag, enum). Expected: every literal passed to a new native has a
   source comment; the reviewer rejects any without one.
3. **No player or no vehicle** (loading screen, on foot). Expected: the row makes no native call and the menu says
   nothing happened; each task's tests include a null-handle case for its new rows.
4. **Unload / reload / car switch with a new toggle on.** Expected: the toggle's effect is undone as the existing
   rows do (`reset`, car-switch restore); each new toggle gets a reset test.
5. **Per-frame cost.** Expected: a new tick runs only while its row is on; tests pin that an off row makes no call.

---

### Task 1: NativeDB gate, tool and credits

**Files:**
- Create: `tools/nativedb.py`
- Modify: `src/features/hashes.h` (new section + table), `src/features/world.cpp` (PAUSE_CLOCK 2 slots)
- Create: `tests/nativedb_test.cpp`; Modify: `tests/CMakeLists.txt`
- Modify: `CREDITS.md`, `README.md`, `docs/leonida-features.md` (new "Part F: NativeDB mapping")

**Interfaces:**
- Produces: in `hashes.h`, `struct NativeDbEntry { uint64_t hash; int argc; const char* name; };` and
  `inline constexpr NativeDbEntry kNativeDbUsed[] = { ... };` listing every NativeDB-sourced hash the features
  use (empty in this task). New constants go in a section headed
  `// NativeDB (ScriptHook VI, CC BY 4.0): trusted entries only; see docs/leonida-features.md Part F.` with a
  comment per constant `// (args) [nativedb <confidence>; argc N]`.
- Produces: `tools/nativedb.py` with subcommands `find <regex>` (trusted entries whose name matches),
  `show <hash|name>` (one entry, all fields), `trusted --tsv` (all trusted entries). DB path from
  `--db` or default `reference/scripthook-vi-nativedb/db_1794606036_natives.json`. Excludes untrusted levels and
  hash 0x09D5557CAEFDE2C9; marks hashes already in `src/features/hashes.h` (Worldsmith-named).

- [ ] Step 1: write `tests/nativedb_test.cpp`:
  - `NativeDb.UsedEntriesAreTrustedWithExactArgc`: loads the DB (env `LEONIDA_NATIVEDB` or the default path;
    `GTEST_SKIP()` if missing); for every `kNativeDbUsed` entry asserts the hash exists, `vi.confidence` is in the
    trusted set, `vi.argc == entry.argc`, and `name` equals the DB name.
  - `NativeDb.RejectsUntrustedAndExcluded`: feed a small in-test JSON with one `guide`, one `inferred-medium`, one
    `corroborated` entry and hash 0x09D5557CAEFDE2C9 as corroborated; the checker accepts only the plain corroborated one.
  - `NativeDb.UsedHashesInRealImageMap`: every `kNativeDbUsed` hash resolves in the real-image native map (same
    skip rule as `NativeMap_RealImage`).
- [ ] Step 2: run, confirm the RejectsUntrusted test fails (checker not written).
- [ ] Step 3: implement the checker as a function in the test (or a small header in `tests/`), the table in
  `hashes.h`, PAUSE_CLOCK `(on, 0)` exactly as Worldsmith `toggles.rs` (update the note at hashes.h:95 and the
  world test), the tool, the credits and Part F (method, trust rule, evidence numbers above).
- [ ] Step 4: `build.cmd`: all tests pass (533 + new).
- [ ] Step 5: commit `feat: nativedb trust gate, tool and credits`.

### Tasks 2-8: one task per menu group

Each task follows the same steps. **Files:** the menu's `src/features/<menu>.cpp` (+ `.h` if needed),
`src/features/hashes.h` (new constants + `kNativeDbUsed` rows), the menu's test file, `docs/in-game-checks.md`
(new section "NativeDB: <menu>"), `docs/leonida-features.md` Part F (one line per enabled row: row → natives →
evidence). **Interfaces:** consumes Task 1's table and tool; uses the existing registry (`RowSpec`, `Action`,
`Off`, `apply`, `tick`, `reset`) and `Call<R>(hash, args...)` / `PlayerPed()` / `PlayerIndex()` from `invoke.h`.

- [ ] Step 1: list the menu's greyed rows (`Off(` in the file) and, for each, its Part C entry.
- [ ] Step 2: for each row, search the trusted entries (`tools/nativedb.py find`) and apply the Global Constraints
  rule 1-6. Record the decision per row (enable / stays greyed + reason) in the task report.
- [ ] Step 3: write the failing tests for every row to enable (exact hash + slots; null-handle case; reset /
  off-row-makes-no-call where it applies).
- [ ] Step 4: implement; rows not enabled keep `Off(...)` with a true reason.
- [ ] Step 5: `build.cmd`: all tests pass.
- [ ] Step 6: commit `feat: <menu> rows from the nativedb`.

| Task | Menus | Greyed rows now |
|---|---|---|
| 2 | Self | 47 |
| 3 | Weapon | 60 |
| 4 | Vehicle | 72 (vehicle spawning stays off: separate ruling) |
| 5 | World, Teleport, Wanted Level | 24 + 10 + 3 |
| 6 | Player Model, Bodyguard | 27 + 65 |
| 7 | Fun, Particles, Object Spooner | 40 + 13 + 22 |
| 8 | Misc, Debug, Consumables, IPL, Game Mods (Stats stays off) | 52 + 6 + 4 + 3 + 6 |

### Task 9: counts, docs and release

**Files:** `README.md` (the per-menu table and the "About N of 866 rows" line), `docs/in-game-checks.md` summary,
`dist\` zips via `tools\package-release.cmd`, install via `tools\install-dev.cmd`.

- [ ] Step 1: count available rows (with script tasks) per menu from the registry; update README's table.
- [ ] Step 2: `build.cmd` green; package; install; record the zip hashes in the ledger.
- [ ] Step 3: commit `docs: row counts after the nativedb tasks`.
