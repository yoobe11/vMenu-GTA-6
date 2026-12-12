# Mod shop: the game's real shops — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Vehicle Menu > Customize lists the car's parts by the game's own shops (specialist first), adds the shared
parts from the car's mod sets and kits, and gives one Max upgrades per real shop, replacing the name-tag guess.

**Architecture:** The catalog worker (mod_shop.cpp BuildCatalog) also matches two new record types in the same
`ScanAround` pass (mod sets, kits), keeps every appearance record per model, and reads each part's shop set through
its key record. `SlotsFor` takes the record chosen for the car; `Option` carries a 44-bit shop set; the pages filter
by shop. All game access stays reads; installing still uses the existing install call. No new writes.

**Tech Stack:** C++20, MSVC /W4, CMake, GoogleTest; Python tools (`tools/mod_shop_sigs.py`).

**Spec:** `docs/mod-shop-shops-plan.md` (what and why, shop table) and `docs/mod-shop-shops-map.md` (memory layout,
evidence, signatures — the authority on offsets). Existing design: `docs/mod-shop-map.md`.

## Global Constraints

- Offsets (all little-endian, from docs/mod-shop-shops-map.md): appearance object +0x18 u64 model key, +0x28 u32 n
  / +0x30 ptr own parts (u32), +0x38 u32 n / +0x40 ptr mod-set names (u32, stride 4), +0x48 u32 n / +0x50 ptr kit
  names (u32, stride 4), +0xA0 shops that serve it, +0xB8 specialist shops. Part key record (read through def+0x10):
  +0x40 shops that sell it. Mod set (vtable `vt_modset`): +0x08 u32 name, +0x20 u32 n / +0x28 ptr part names (u32).
  Kit (vtable `vt_kit`): +0x08 u32 name, +0x20 u32 n / +0x28 ptr mod-set names (u32).
- A shop set is read as a u64 and masked with `0x00000FFFFFFFFFFF` (`kShopMask`); shop n = bit n (0..43).
- Signatures (each matches once in .text of 1.0.2.1; the lea is at +3, RIP-relative like the existing vt_* ones):
  - `vt_modset`: `48 89 C8 48 8D 0D ?? ?? ?? ?? C5 F8 57 C0 48 89 08 31 C9 89 48 08 89 48 0B C5 FC 11 40 10 C5 FC 11 40 26 C5 F8 77 C3` -> RVA 0x063E2F80 (match at 0x05A0A590)
  - `vt_kit`: `48 89 C8 48 8D 15 ?? ?? ?? ?? C5 F8 57 C0 48 89 10 C7 40 08 00 00 00 00 C5 FC 11 40 10 48 C7 40 2E 00 00 00 00 C5 F8 77 C3` -> RVA 0x063E2FD0 (match at 0x05A17750)
- Bounds: list counts > 4096 are rejected (as the existing appearance read); names lists read in one `Read`.
- A missing signature logs `mod shop: missed vt_modset` / `missed vt_kit` and only the shared parts are left out
  (own parts still listed, as today). Never crash, never guess an address.
- Shop names (ours, no game data): 0 "Rideout Customs", 2 "Euroform Automotive", 3 "Stockyard Speedshop (Ultimate
  Edition)", 4 "Lowballers Customs", 5 "Capri Classic", 6 "Wasteland Off-Road", 7 "Whisler Motorsport", 9 "Coastal
  Auto Care (Ultimate Edition)", 10 "Vice Auto Customs", 11 "Any car shop (standard parts)", 12 "Ledford", 13 "Dirt
  Merchants", 14 "Two Wheel Fury", 16 "Any bike shop (standard parts)", 40 "Vice Vinyl", 41 "One-Eyed Willie's Auto
  Shop"; every other number: "Shop N".
- The respray slot `0x45080836` is left out of every part list (paint stays on the Paint pages).
- Free, offline, live only: no money, no inventory, no save writes. Script thread for game functions; catalog on
  its worker thread, read only.
- Keep Leonida's English row labels and config keys that exist today ("Customize", "Wheel design", "Wraps &
  liveries", "Max upgrades"...). Credit: offsets found from the game's own data with SixNG (no game data shipped).
- Build: `LEONIDA_GAME_IMAGE="E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe" LEONIDA_NATIVEDB="%USERPROFILE%\dev\leonida-pc\reference\scripthook-vi-nativedb\db_1794606036_natives.json" cmd //c ".\build.cmd"` from the repo root (Git Bash); every test passes, 0 `warning C`. Python: `python -I -m unittest discover -s tools -p "test_*.py"`.
- Do not install into the game. Do not push or merge.

## Review Focus

1. A model with two appearance records (37 models, e.g. police variants): the car must use the record whose own
   list holds the most of its fitted items (ties: the first found), and the candidates are logged once per model.
2. A vehicle whose serves-it set is 0 (14 cars, e.g. Coquette): its shops are the union of its own parts' shop sets,
   so it still gets shop pages.
3. A mod-set / kit name that no record resolves, or a duplicate name: unresolved names are skipped and counted in
   the log; duplicates join their lists (no part twice).
4. A part sold by no shop the car is served by, or with shop set 0: it appears only in "All parts" and "Parts no
   shop sells" (if set 0), never on a shop page.
5. Max upgrades in one shop installs only that shop's parts and nothing on a second press (already-fitted parts are
   skipped, as today).

---

### Task 1: Find the mod-set and kit types

**Files:**
- Modify: `src/core/addresses.h` (two optionals beside `vt_appearance`), `src/core/addresses.cpp` (resolve with
  `FindUniqueAcross` + `Plus`), the signature constants file that holds `sig::kModShopVtAppearance` (add
  `kModShopVtModSet`/`kModShopVtModSetAt = 3`, `kModShopVtKit`/`kModShopVtKitAt = 3`), `src/core/main.cpp:190`
  (the address log list), `src/features/mod_shop.h` `Targets` (`vt_modset`, `vt_kit`), `src/features/mod_shop.cpp`
  `TargetsFrom` (`data(a.vt_modset, "vt_modset")`, `data(a.vt_kit, "vt_kit")`), `tools/mod_shop_sigs.py` (the two
  targets in its check list)
- Test: the existing address/signature tests that cover the vt_* mod shop signatures, `tests/mod_shop_test.cpp`
  (TargetsFrom), `tools/test_mod_shop_sigs.py` if it lists targets

**Interfaces:**
- Produces: `Targets::vt_modset`, `Targets::vt_kit` (absolute, 0 when missed); log line `mod shop: missed vt_modset`.

- [ ] **Step 1: Tests**: TargetsFrom with both found gives base + RVA; with one missing logs exactly
  `mod shop: missed vt_kit (its signature did not match; the rows that need it stay greyed)` and leaves it 0; the
  real-image signature test (where the project has one, gated on `LEONIDA_GAME_IMAGE`) resolves 0x063E2F80 and 0x063E2FD0.
- [ ] **Step 2: Run them, see them fail.**
- [ ] **Step 3: Implement** as listed above.
- [ ] **Step 4: Build, all tests pass; `python -I tools/mod_shop_sigs.py check <exe>` reports both unique.**
- [ ] **Step 5: Commit** `feat(mod shop): find the mod-set and kit record types`.

### Task 2: Read shops, mod sets, kits and every record per model

**Files:**
- Modify: `src/features/mod_shop.h` (`Catalog`, new `ModelRecord`, `kShopMask`, `kRespraySlot`, `PickRecord`),
  `src/features/mod_shop.cpp` (`BuildCatalog`)
- Test: `tests/mod_shop_test.cpp` (FakeGame gains mod-set / kit / record objects)

**Interfaces:**
- Consumes: `Targets::vt_modset`, `Targets::vt_kit` (Task 1).
- Produces:
  ```cpp
  inline constexpr uint64_t kShopMask = 0x00000FFFFFFFFFFFull;
  inline constexpr uint32_t kRespraySlot = 0x45080836;
  struct ModelRecord {
    uintptr_t object = 0;              // the appearance object
    std::vector<uint32_t> own;         // +0x28/+0x30, game order
    std::vector<uint32_t> shared;      // parts of its mod sets (+0x38/+0x40) then of its kits' mod sets (+0x48/+0x50),
                                       // game order, no duplicates, none already in `own`
    uint64_t serves = 0, specialist = 0;  // +0xA0, +0xB8, masked
  };
  // Catalog gains:
  std::unordered_map<uint64_t, std::vector<ModelRecord>> records;  // model key -> every record, scan order
  std::unordered_map<uint32_t, uint64_t> part_shops;               // item -> key record +0x40, masked (0 if unread)
  size_t modsets = 0, kits = 0, unresolved = 0;                     // for the summary line
  // The record a car uses: the one whose `own` holds the most of `fitted` (ties: the first). Null if none.
  const ModelRecord* PickRecord(const Catalog& c, uint64_t model, const std::vector<uint32_t>& fitted);
  ```
  `Catalog::models` and `Catalog::objects` keep today's meaning (the first record) so existing callers still work.

- [ ] **Step 1: Tests** (FakeGame): (a) two mod sets with the same name join their parts, a kit reaches a mod set,
  the record's `shared` is own-excluded and deduplicated in game order; (b) `serves`/`specialist`/`part_shops` read
  as u64 and masked (a fake value `0xFFFF020000000EFD` gives `0x020000000EFD`); (c) a name no record resolves is
  skipped and counted in `unresolved`; (d) `vt_modset == 0` gives empty `shared` and the summary says the shared
  parts are left out; (e) two records for one model are both kept; `PickRecord` picks the one matching more fitted
  items, the first on a tie; (f) a list count of 5000 is rejected.
- [ ] **Step 2: Run, see them fail.**
- [ ] **Step 3: Implement**: in the existing `ScanAround` callback also collect `vt_modset` and `vt_kit` objects
  (name at +0x08); after the scan build name -> joined lists; for each appearance object fill a `ModelRecord`;
  read each def's key record (def+0x10, `PtrOk`) +0x40 into `part_shops`. Summary line adds
  `N mod sets, M kits, U unresolved names`.
- [ ] **Step 4: Build, all tests pass.**
- [ ] **Step 5: Commit** `feat(mod shop): read the game's shop sets, mod sets and kits`.

### Task 3: Slots and Max upgrades by real shop

**Files:**
- Modify: `src/features/mod_shop.h`, `src/features/mod_shop.cpp` (`Group`, `SlotsFor`, `ShopsOf`, `MaxPicks`,
  `Shop::View`, `Shop::MaxUpgrades`, `Shop::DumpParts`, `SlotsOf` cache), `src/features/mod_shop_names.h/.cpp`
  (`ShopName(int)`; `ShopOfTag` and the tag in labels are removed), `src/features/mod_shop_pages.h/.cpp` only as far
  as the changed `max_upgrades` signature needs
- Test: `tests/mod_shop_test.cpp`

**Interfaces:**
- Consumes: `ModelRecord`, `PickRecord`, `Catalog::part_shops`, `kRespraySlot` (Task 2).
- Produces:
  ```cpp
  struct Option { uint32_t item; std::string label; std::string name; uint64_t shops = 0; bool decal = false; };
  struct ShopGroup { int shop = 0; std::string name; bool specialist = false; size_t parts = 0; };
  std::string ShopName(int shop);                       // the Global Constraints table, else "Shop N"
  // own + shared parts of the record, grouped by slot (catalog order; respray slot and damage meshes left out).
  std::vector<Slot> SlotsFor(Game& g, const Catalog& c, const ModelRecord& r);
  // The car's shops: (r.serves, or the union of its own parts' shop sets when serves is 0) that sell at least one of
  // its listed parts; specialist ones first, then by number; `parts` = its listed parts that shop sells.
  std::vector<ShopGroup> ShopsFor(const std::vector<Slot>& slots, const ModelRecord& r);
  // Per slot outside NO_RANDOM_SLOTS: the last option whose shops has bit `shop`.
  std::vector<uint32_t> MaxPicks(const std::vector<Slot>& slots, int shop);
  std::string Shop::MaxUpgrades(EntityHandle car, int shop);
  // CarView gains: uint64_t served = 0;  (the set ShopsFor used) and `shops` is now ShopsFor's result.
  ```
  Option labels: Leonida's name, else the recovered internal name pretty-printed, else `"<slot name> <n>"`
  (n = 1-based among that slot's unnamed options); liveries stay "Livery n". No shop suffix in `label`.

- [ ] **Step 1: Tests**: shops order (specialist first, then ascending), counts per shop, serves 0 falls back to the
  own parts' union, a shop not in the served set never appears, respray slot absent, `MaxPicks` takes only parts of
  that shop (a slot with only another shop's parts gives no pick), a second `MaxUpgrades` installs 0, an unnamed
  option is labelled `"Front bumper 2"`, `ShopName(41)` is `"One-Eyed Willie's Auto Shop"` and `ShopName(42)` is
  `"Shop 42"`, `View` on a model with two records uses `PickRecord` and logs the candidates once
  (`mod shop: model <key> has 2 records; using <object> (k of n fitted parts in its own list)`).
- [ ] **Step 2: Run, see them fail.**
- [ ] **Step 3: Implement.** `DumpParts` dumps 0xD0 bytes of the chosen appearance object and 0x48 of each key record
  (for the in-game check of +0xA0/+0xB8/+0x40) and logs the chosen record's served/specialist sets in hex.
- [ ] **Step 4: Build, all tests pass.**
- [ ] **Step 5: Commit** `feat(mod shop): parts and Max upgrades by the game's real shops`.

### Task 4: Customize pages by shop

**Files:**
- Modify: `src/features/mod_shop_pages.h/.cpp` (`Show`, a reusable page pool instead of `slot_pages_` only)
- Test: `tests/mod_shop_test.cpp` (or the pages test file the project uses for ModShopPages), `tests/row_counts_test.cpp` if counts move

**Interfaces:**
- Consumes: `CarView::shops` (ShopGroup), `Option::shops`, `actions_.max_upgrades(int)` (Task 3).
- Produces the Customize page, in this order:
  1. `"Shops for this car"` submenu -> one row per ShopGroup: label `name` (+ `" (specialist)"`), value
     `"<parts> parts"`, submenu -> that shop's page: `"Max upgrades"` (this shop only), then one submenu per slot that
     has a part of this shop (its rows: `"Stock"` + this shop's options, marked "fitted"/"stock" as today).
  2. `"All parts"` submenu -> today's slot submenus (every part); each option label gets `" - "` + its shop names
     among the served ones, joined `", "`, at most 2 then `" +N"`; none -> `" - no shop"`.
  3. `"Parts no shop sells"` submenu (only when any option has shops 0) -> slot submenus of those options.
  4. `"Write part data to the log (for shop names)"` as today.
  Wheel design and Wraps & liveries list every part of their slot (now including shared ones).
  No car / catalog not read / parts unavailable: the same disabled rows and reasons as today.

- [ ] **Step 1: Tests**: from a fake CarView with shops {41, 2 specialist, 11}: the Shops page lists Euroform
  (specialist) first with its count; a shop page holds Max upgrades and only slots with its parts; All parts labels
  carry the shop suffix; "Parts no shop sells" is absent when every part has a shop; with no car every row is
  disabled with "get in a car first"; pressing a shop's Max upgrades sends `max_upgrades(2)`.
- [ ] **Step 2: Run, see them fail.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build, all tests pass.**
- [ ] **Step 5: Commit** `feat(mod shop): Customize pages by the game's real shops`.

### Task 5: Docs and package

**Files:**
- Modify: `docs/in-game-checks.md` (a "Mod shop: real shops" section, all pending: the 6 checks in
  mod-shop-shops-plan.md plus the 5 in mod-shop-shops-map.md "What must be checked in game"),
  `docs/leonida-features.md` (Customize / Max upgrades / Wheel design / Wraps & liveries notes: `**PC (modshop):
  ported** with the game's shop sets`), `docs/mod-shop-map.md` (point to the shops map), `docs/mod-shop-shops-plan.md`
  (status: built, commit; link this plan), `CREDITS.md` only if a credit line is missing.
- Add: commit `docs/mod-shop-shops-map.md` (written by research, uncommitted).

- [ ] **Step 1: Write the docs.**
- [ ] **Step 2: Build, all tests pass; `cmd //c "tools\\package-release.cmd"` writes dist/yoobe-menu-0.1.<build>.zip (build = the commit count, build/version.txt).**
- [ ] **Step 3: Commit** `docs(mod shop): real shops map, in-game checks, feature notes`.
