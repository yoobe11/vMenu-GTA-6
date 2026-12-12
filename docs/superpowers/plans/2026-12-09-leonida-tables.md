# Leonida's tables Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Map Leonida v0.6's LDT1 data table, build the sections behind the Teleport place pages and the model pages
into the mod as generated C++ tables, and enable those pages with actions the port already has.

**Architecture:** A Python extractor (`tools/leonida_tables.py`) reads LDT1 from the SHA-256-pinned loader ELF in
`reference/`. It maps every section (`map`), writes one generated header per used section into
`src/features/leonida_tables/` (`gen`), and checks that committed headers match (`check`). The feature files build
their pages from those headers and act through the existing `GoTo` teleport, `PlayerModels::PlayAs` and
`ObjectSpooner::SpawnPed`.

**Tech Stack:** Python 3.13 (stdlib `unittest`; capstone 5.0.7 already present for `tools/leonida_calls.py`),
C++20 / MSVC / CMake / Ninja / GoogleTest via `build.cmd`.

**Spec:** `docs/superpowers/specs/2026-12-09-leonida-tables-design.md`

## Global Constraints

- Source file only: `reference/leonida-v0.6/LeonidaLoader_v0.6.elf`, LDT1 at file offset 0xc7ac70, size 0xAD200. The
  extractor checks the ELF's SHA-256 and refuses any other file. `reference/` stays git-ignored.
- Committed tables hold names, hashes and numbers only, never raw bytes. Each generated header's comment names its
  LDT1 section and offset. Python tests use synthetic LDT1 data only (no Leonida bytes).
- `gen` is deterministic: running it again on the same ELF gives byte-identical headers; `check` exits non-zero on
  any difference.
- Labels are decoded in LDT1's own encoding and stored as UTF-8 (for example "Empeños" must survive).
- Natives: only trusted NativeDB levels (verified-high, verified-medium, verified-descriptive, corroborated),
  Worldsmith-first naming; the six enable rules (trusted native; name and params fit the row; Leonida call argc
  match; sourced constants cited; unit test with exact hash and every slot; an in-game-checks entry). Task 1b data
  rules: hand-read code may decode values on a call already tied to the row; it never ties a row to a call.
- A row behaves as Leonida's own code for that row does. An entry that needs a step the port can't do (an interior,
  collision or IPL load) is shown greyed in place, in Leonida's order, with its reason. A page with at least one
  working entry is enabled.
- No new game functions, no memory reads/writes in the game, no fixed addresses, no save writes, no network, no
  game-code patching beyond the pad gate, vehicle spawning stays off.
- Every partial port is disclosed in four places: code comment, `docs/leonida-features.md` Part C, Part F, and
  `docs/in-game-checks.md`.
- Build only through PowerShell `& .\build.cmd` (repository root); all tests green. Python tests:
  `python -I -m unittest discover -s tools -p "test_*.py"` from the repo root.
- Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. No push, merge or publish.

## Review Focus

1. A non-ASCII label (e.g. "Empeños") shows correctly in the menu, not as "?" or mojibake. Task 2 tests the header
   bytes; Task 3 tests that the row label equals the UTF-8 text.
2. A page with hundreds of rows (more than 255) opens, scrolls to its last row and selects it. Task 3 test.
3. A place record with a non-finite or all-zero position never teleports: it is greyed with a reason. Task 3 test.
4. Two entries with the same base label ("... - Vice Beach #1", "#2") stay distinct and in Leonida's order. Task 2
   test.
5. Picking a model row while a model change is still running is refused, not queued twice. Task 4 test.

---

### Task 1: Map LDT1 and the extractor core

**Files:**
- Create: `tools/leonida_tables.py`, `tools/test_leonida_tables.py`, `docs/leonida-tables.md`
- Modify: `docs/leonida-features.md` (Part G inputs: add the LDT1 map's location)

**Interfaces:**
- Produces (Python, `tools/leonida_tables.py`):
  - `KNOWN_SHA256: str`: the loader ELF's SHA-256 (measured once, uppercase hex).
  - `LDT1_OFFSET = 0xC7AC70`, `LDT1_SIZE = 0xAD200`.
  - `load_ldt1(path: str) -> bytes`: reads the ELF, refuses (raises `ValueError` with the found hash) unless its
    SHA-256 equals `KNOWN_SHA256`, and returns the LDT1 bytes after checking the `b"LDT1"` magic and the size field.
  - `@dataclass(frozen=True) class Section: index: int; kind: str; offset: int; count: int; record_size: int | None`
  - `parse_header(blob: bytes) -> list[Section]`.
  - `decode_label(raw: bytes) -> str`, using the encoding the mapping establishes.
  - `read_records(blob: bytes, s: Section) -> list[dict]`: one dict per record with the decoded fields named in
    `docs/leonida-tables.md`.
  - CLI: `python -I tools/leonida_tables.py map <elf>` prints one line per section: index, kind, offset, count,
    first and last record labels.

- [ ] **Step 1: Map LDT1 by hand.** Using the header facts in the spec's "Known before planning" section, the menu
  ELF's readers of LDT1 (menu 0x46b0c-0x46b44 checks it; the page builder is menu 0x9f705), and
  `tools/leonida_calls.py`, establish: the header layout (the 10 (count, start) pairs and the other fields), every
  section's kind and record layout, the label encoding, and which menu page reads which section and how a row index
  becomes a record. For model sections, find how a record's value becomes the 64-bit model key `PlayAs` and
  `SpawnPed` take. Prove it on known pairs: Worldsmith's soldier `0x3fdca8bfd9f800ae`, Mandy `0x95460bfdb3907738`,
  Vicki `0x63073d1ee4a0783a`. The ped model names near ELF 0xa4fdf2 may help. Record any unproven value as
  unproven: a model section with no proven key is out of scope.
- [ ] **Step 2: Write `docs/leonida-tables.md`.** One table per section: index, kind, LDT1 offset, record size,
  count, fields (name, type, offset), the menu page that reads it, and the menu address that shows it. Add one
  sentence per section saying whether this plan extracts it, and why or why not.
- [ ] **Step 3: Write the failing tests** in `tools/test_leonida_tables.py` on a synthetic blob built in the test
  (magic, size, a header with 2 sections, 3 records each, one label containing "ñ" in LDT1's encoding):
  `test_parse_header_counts` (2 sections, exact offsets and counts), `test_decode_label_non_ascii`
  (`== "Empeños"`), `test_read_records_order` (labels in blob order), `test_bad_magic_refused` (`ValueError`), and
  `test_wrong_sha_refused` (a temp file with other bytes; `ValueError` naming the found hash).
- [ ] **Step 4: Run them.** `python -I -m unittest discover -s tools -p "test_*.py"`. Expected: FAIL (names
  missing).
- [ ] **Step 5: Implement the Interfaces above** in `tools/leonida_tables.py`, stdlib only.
- [ ] **Step 6: Run the tests** (expected: OK). Run `python -I tools/leonida_tables.py map
  reference/leonida-v0.6/LeonidaLoader_v0.6.elf`. Expected: its lines agree with `docs/leonida-tables.md`. Paste
  them into the report.
- [ ] **Step 7: Commit** `tools/leonida_tables.py tools/test_leonida_tables.py docs/leonida-tables.md
  docs/leonida-features.md` with message `feat(tools): map Leonida's LDT1 table`.

### Task 2: Generate the place and model tables

**Files:**
- Modify: `tools/leonida_tables.py`, `tools/test_leonida_tables.py`
- Create: `src/features/leonida_tables/places.h`, `src/features/leonida_tables/models.h` (generated, committed),
  `tests/leonida_tables_test.cpp`
- Modify: `tests/CMakeLists.txt` (add the test)

**Interfaces:**
- Consumes: Task 1's `load_ldt1`, `parse_header`, `read_records`, and the section map in `docs/leonida-tables.md`.
- Produces (C++, namespace `leonida::features::leonida_tables`, header-only, `constexpr` arrays):
  - `struct Place { const char* label; float x, y, z; float heading; uint32_t flags; };` Keep the fields LDT1
    holds; a field LDT1 lacks is dropped, and the drop is said in the header comment.
  - `struct PlacePage { const char* title; const Place* places; size_t count; };` and
    `inline constexpr PlacePage kPlacePages[]` in Leonida's page order. Titles are exactly the five Teleport rows:
    "Places", "Strip clubs", "Nightclubs", "Map locations (clubs, stores ...)", "Secrets". A page that no LDT1
    section backs is absent, and the header comment says so.
  - `struct PedModel { const char* label; uint64_t model; };` plus one `inline constexpr PedModel` array and
    `size_t` count per model list Leonida shows: `kModelChanger`, `kPedsAndAnimals`, `kBodyguardModels`. One array
    is shared when Leonida uses one section for several pages. An array exists only for a section whose key Task 1
    proved.
  - Python: `gen(elf: str, out_dir: str) -> list[str]` (the paths written) and `check(elf: str, out_dir: str) -> int`
    (0 if identical, else 1 and the differing paths printed). CLI subcommands `gen` and `check`.

- [ ] **Step 1: Write the failing Python tests:** `test_gen_deterministic` (gen twice into two temp dirs on a
  synthetic ELF built in the test with a known SHA patched into `KNOWN_SHA256`; files byte-identical),
  `test_gen_escapes_labels` (a label with `"` and `\` and "ñ" is written as a valid C++ UTF-8 string literal),
  `test_duplicate_base_labels_kept` ("Bar - Vice Beach #1" and "#2" both present, in order), and
  `test_check_detects_change` (`check` returns 1 after one header byte changes).
- [ ] **Step 2: Run them** (expected: FAIL), **implement `gen` and `check`** (headers carry SPDX
  `GPL-3.0-or-later`, a "generated by tools/leonida_tables.py; do not edit" line, the source SHA-256, and per array
  its LDT1 section and offset), then run them (expected: OK).
- [ ] **Step 3: Generate the real headers:** `python -I tools/leonida_tables.py gen
  reference/leonida-v0.6/LeonidaLoader_v0.6.elf src/features/leonida_tables`, then `check` (expected: exit 0).
- [ ] **Step 4: Write `tests/leonida_tables_test.cpp`.** For every array: the exact count, and the first and last
  entries (label and every numeric field), copied from the `map` output and the generated header. Plus
  `LabelsAreValidUtf8` (every label in every array), `PlacesFinite` (counts any non-finite entries, and the test
  expects the exact count from the map, often 0), and `DuplicateBaseLabelsInOrder` (one real "#1"/"#2" pair, if
  one exists).
- [ ] **Step 5: Build and test:** `& .\build.cmd` (repository root) (expected: all tests pass).
- [ ] **Step 6: Commit** the tool, the Python tests, the two headers, the C++ test and `tests/CMakeLists.txt`, with
  message `feat: generate Leonida's place and model tables`.

### Task 3: Teleport place pages

**Files:**
- Modify: `src/features/teleport.cpp` (replace the five `Off(...)` action rows at about line 379 and
  `kDynamicPlaces`), `src/features/teleport.h` if a new declaration is needed, `tests/teleport_test.cpp`,
  `tests/world_rig.h` if needed, `docs/leonida-features.md` (Parts C and F), `docs/in-game-checks.md`

**Interfaces:**
- Consumes: `kPlacePages` (Task 2); `bool GoTo(Teleporter& tp, Vector3 at, float heading)` and
  `Teleporter::ToMapPoint(float x, float y)` (existing).
- Produces: `void AddPlacePages(FeatureRegistry& reg, Teleporter* tp)`, called from `AddTeleportMenu` in place of
  the five greyed rows. Each title becomes a Submenu with one Action row per `Place`, in table order.

- [ ] **Step 1: Find Leonida's place teleport.** In the menu ELF and the call data, find what Leonida does when a
  place row is selected. Which natives, with which arguments: does it use the record's z or a ground probe, the
  heading, and any interior or IPL step? Tie each call to the row by high data or a high path only. Then decide,
  per `flags` value or record kind, which entries the port can do with `GoTo` (exact position) or `ToMapPoint`
  (ground probe), and which must be greyed. Write the reason into the code comment.
- [ ] **Step 2: Write the failing tests** in `tests/teleport_test.cpp`:
  - `PlacePagesAreSubmenus`: five submenus, with titles and row counts equal to `kPlacePages`.
  - `PlaceRowTeleportsLikeLeonida`: selecting the first working entry of "Places" issues exactly the native calls
    of Step 1. The world rig records the hash and every argument slot.
  - `GreyedPlaceDoesNothing`: an entry of a kind that needs a load is disabled, carries the reason suffix, and
    selecting it issues no native.
  - `NonFinitePlaceGreyed`: a synthetic page with a NaN and an all-zero place shows both greyed (factor the page
    builder so a test can pass its own `PlacePage`).
  - `LongPageScrollsToLastRow`: the largest page; the menu model reaches its last row and selects it.
  - `Utf8LabelShownAsIs`: a row whose label holds a non-ASCII character keeps the same UTF-8 bytes.
- [ ] **Step 3: Run them** with `build.cmd` (expected: the new tests FAIL).
- [ ] **Step 4: Implement `AddPlacePages`.** If the overlay font can't draw a non-ASCII character that a label
  uses, fix the glyph range in the overlay, or report it with the characters affected.
- [ ] **Step 5: Run them** with `build.cmd` (expected: all pass).
- [ ] **Step 6: Docs.** In `docs/leonida-features.md`, update Parts C and F for the five rows (working, partial,
  greyed counts per page, and the reason). In `docs/in-game-checks.md`, add a "Leonida's tables: Teleport" section.
  Per page: its first and last entries, one outdoor place, and one rooftop place (if one exists). MUST PASS:
  "lands on solid ground at the named place; never falls through or into the void".
- [ ] **Step 7: Commit** with message `feat(teleport): Leonida's place pages`.

### Task 4: Model pages

**Files:**
- Modify: `src/features/player_model.cpp` (Model Changer page, about line 466-490), `src/features/spooner.cpp`
  (Peds & animals, about line 300-317), `src/features/bodyguard.cpp` (Pick model), `tests/character_test.cpp` or
  the model tests in use, `tests/spooner_test.cpp`, `tests/bodyguard_test.cpp`, `docs/leonida-features.md`,
  `docs/in-game-checks.md`

**Interfaces:**
- Consumes: `kModelChanger`, `kPedsAndAnimals`, `kBodyguardModels` (Task 2; only those that exist);
  `PlayerModels::PlayAs(uint64_t key, std::string name, ...)`; `ObjectSpooner::SpawnPed(uint64_t model, SpawnKind
  kind, Vector3 at, float heading, ...)`.
- Produces: no new public interface.

- [ ] **Step 1: Find Leonida's actions.** For each of the three pages, find what Leonida does on selection: the
  calls and their arguments, tied by high data or a high path. Model Changer and Peds & animals map onto `PlayAs` and
  `SpawnPed` only if Leonida's calls match those paths: same natives, matching argc. Pick model is enabled only if
  Leonida's guard spawn passes the picked model to the same CREATE_PED script task the port's bodyguards use.
  Otherwise its greyed reason is rewritten to say exactly what is missing.
- [ ] **Step 2: Write the failing tests.**
  - Model Changer: `ModelChangerListsLeonidaModels` (row count = `kModelChanger` count, plus Worldsmith's two models
    if Leonida's page also shows them; otherwise they are replaced, and the code comment says which), and
    `ModelRowPlaysAsThatModel` (first and last rows call `PlayAs` with the exact key and label).
  - Peds & animals: `PedsPageListsLeonidaPeds`, and `PedRowSpawnsThatModel` (exact model key).
  - `ModelRowRefusedWhileChanging`: while `changing()` is true, a second model row issues nothing and says why.
  - Pick model, if enabled: `GuardPickModelUsedOnSpawn`; if not: `PickModelGreyedWithReason`.
- [ ] **Step 3: Run them** (expected: FAIL), **implement**, then **run them** (expected: all tests pass).
- [ ] **Step 4: Docs.** Update Parts C and F for the three rows. In-game checks, MUST PASS: one human and one
  animal model on Model Changer ("the player becomes that model; Back to my character returns you"), and one ped
  and one animal on Peds & animals ("it appears beside you"). Plus the first and last rows of each page.
- [ ] **Step 5: Commit** with message `feat: Leonida's model lists`.

### Task 5: Counts, README and release note

**Files:**
- Modify: `tests/row_counts_test.cpp`, `README.md` ("What is not available on PC yet" counts and table, plus a
  release note), `docs/in-game-checks.md` (overview: the new MUST PASS items)

**Interfaces:**
- Consumes: the registry after Tasks 3-4.

- [ ] **Step 1: Update `tests/row_counts_test.cpp`** to the new totals (all rows, working rows, and working rows
  without PIN/UNPIN). Run `build.cmd` to see it fail, then correct the expected numbers from the registry, with each
  delta explained in a comment by page.
- [ ] **Step 2: Update README.** The "About N of the M rows work" sentence and the per-menu table rows for Teleport,
  Player Model, Object Spooner and Bodyguard. Add one line saying the release includes lists extracted from Leonida
  v0.6 and needs Leonida's author's permission before it is shared.
- [ ] **Step 3: Update the in-game-checks overview** with the new MUST PASS items.
- [ ] **Step 4: Build and test** (expected: all pass); `python -I tools/leonida_tables.py check
  reference/leonida-v0.6/LeonidaLoader_v0.6.elf src/features/leonida_tables` (expected: exit 0).
- [ ] **Step 5: Commit** with message `docs: row counts after Leonida's tables`.
