# Worldsmith phase 1 plumbing Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give Yoobe Menu worldsmith's phase-1 plumbing: a shared, read-only entity-pools module; a log-only game-thread probe with a closed job queue; and the inventory-transaction signatures and thin wrappers. No menu row uses any of it yet.

**Architecture:**
- The pure logic goes in `leonida-logic`, behind small interfaces that the tests fake: the pool walk, the game queue, the probe counters, the site planning and the inventory sequences.
- The Windows glue goes in `leonida-win`, as `*_win.cpp`, so tests can drive it on fake RWX pages the way `tests/patch_test.cpp` does. That glue is the guarded game calls, the per-site detours and install/remove.
- The game-thread hook re-points the rel32 of the three `E8` calls into worldsmith's frame-flush function. It uses `CallSiteHook`, extended to 16-byte blocks, and chains to `previous`, so worldsmith works in either load order.

**Tech Stack:** C++20 (MSVC /W4, CMake, Ninja, GoogleTest via `build.cmd`); Python 3 stdlib checkers under `tools/` (`python -I`).

**Spec:** `docs/ws-phase1-plumbing-map.md` (with `docs/worldsmith-parity.md` sections 6-8)

## Global Constraints

- Signatures only. Each one matches exactly once in .text. Never use a fixed address, and never guess a hash. RVAs appear only as offline evidence, in `tools/` and the real-image tests.
- A miss logs `missed <name>` and disables only what depends on it. Never crash.
- Never touch worldsmith's bytes:
  - 0x51f20f0-f7;
  - the PLAYER_PED_ID entry 0x4504480-87;
  - the INV_SUBMIT_TXN entry 0xdaaba0-a7;
  - the 17 pad sites.
- No game-state writes in phase 1, except the approved code patch: the 3 call sites, plus our own stub pages.
- /W4 clean. All existing tests pass (948 at the start). Every new piece of pure logic gets tests.
- Credit "worldsmith by worldsmithh" (GPL-3.0 7(b)). Every ported file carries `// from worldsmith by worldsmithh (<module>.rs)` under its SPDX line.
- Offline, single player only. No network. Nothing is installed into the game folders.
- Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. No push, merge or history rewrite. `reference/` is never committed.
- The game-thread queue stays CLOSED. `game_thread::kQueueEnabled = false` is a compile-time constant, and nothing can open the process queue. Nothing may enqueue until the user's in-game probe check passes.
- No menu row calls a new wrapper. Every saved-progress row stays greyed, and `tests/row_counts_test.cpp` passes unchanged.
- Build and test from Git Bash in the repo root: `LEONIDA_GAME_IMAGE="E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe" cmd //c ".\build.cmd"`.
  - Expected: `100% tests passed`, and no `warning C` line for the files the task touched.
  - With the variable set, the real-image tests run instead of skipping.
- Python checkers: `python -I -m unittest discover -s tools -p "test_*.py"` (expected `OK`).

## Review Focus

1. **Worldsmith first, Yoobe first, or a hot reload in between.** Our sites chain into worldsmith's patched entry, and no CAS block ever covers its bytes. Tests: `PlanSites.OverlapWithProtectedRangeIsMissed`, `GameThreadHook.ChainsIntoAPrePatchedFunctionEntry` (Tasks 3 and 4).
2. **A site re-pointed by someone else**, either before our install (another mod, or a kept-loaded earlier core) or after it.
   - Before: only that site is skipped, as `missed game_thread_site <n>`.
   - After: Remove leaves our stub as a pass-through.
   - Tests: `PlanSites.CallToAnotherTargetIsMissedOthersKept`, `GameThreadHook.LaterHookOwnsSiteLeavesStubPassThrough`.
3. **Unload or hot reload while a game thread is inside the detour.** Remove returns only after in-flight is 0. Test: `GameThreadHook.RemoveWaitsForAThreadInsideTheDetour` (Task 4).
4. **A half-built or garbage pool header** during a loading screen: null storage, element size 0, a capacity of 0xFFFFFFFF, unreadable flags. There must be no crash, no exception, and a bounded walk. Test: `EntityPools.GarbageHeaderGivesNothingAndWalkIsBounded` (Task 1).
5. **`RunOnGameThread` when the queue is closed, or when the game thread never ticks** (pause menu, loading). It returns `nullopt`, never deadlocks, and a timed-out job never runs late. Called from the game thread itself, it runs inline. Tests: `RunOnGameThread.*` (Task 3).

## File Structure

| File | Lib | Responsibility |
|---|---|---|
| `src/core/entity_pools.{h,cpp}` | logic | pool header read, IsLive, ForEach, FromHandle cache, FromId check; `Source` interface |
| `src/core/entity_pools_win.cpp` | win | guarded ENTITY_TO_SCRIPT_HANDLE / ENTITY_FROM_ID calls; the real `Source` |
| `src/core/code_patch.{h,cpp}`, `callsite_hook.{h,cpp}` | win | `CasCode128`, `Rel32Block`; `CallSiteHook` accepts a rel32 inside one 16-aligned block |
| `src/core/game_thread.{h,cpp}` | logic | `GameQueue`, `RunOnGameThread`, `ProbeStats`, `PlanSites` |
| `src/core/game_thread_win.cpp` | win | per-site detours (gate), `InstallGameThread`, the "game thread" remover |
| `src/core/inventory.{h,cpp}` | logic | op buffers, `Calls` interface, `AddOne` / `RemoveOne` / `GiveCash` / `Balance` sequences |
| `src/core/inventory_win.cpp` | win | guarded wrappers over the 13 inventory targets |
| `src/core/addresses.{h,cpp}` | logic | 21 new fields and their `sig::` constants |
| `src/features/mod_shop.{h,cpp}`, `mod_shop_win.cpp` | logic/win | walk the vehicle pool through `pools::EntityPools` |
| `src/core/main.cpp` | core | log and attach pools, install the probe, log the inventory targets |
| `tools/game_thread_sigs.py`, `tools/inventory_sigs.py` (+ `test_*.py`) | - | offline checkers against the map's RVAs |

---

### Task 1: Entity pools core module

**Files:**
- Create: `src/core/entity_pools.h`, `src/core/entity_pools.cpp`, `src/core/entity_pools_win.cpp`, `tests/entity_pools_test.cpp`.
- Modify:
  - `src/core/addresses.h`, `src/core/addresses.cpp`;
  - `src/features/mod_shop.h` (the `Game` base, `Shop` private members), `src/features/mod_shop.cpp` (`Attach`, `IsLive`, `VehicleOf`), `src/features/mod_shop_win.cpp` (`GuardHandle` moves to the shared helper);
  - `src/core/main.cpp` (LogAddress lines and attaching pools);
  - `CMakeLists.txt`, `tests/CMakeLists.txt`.
- Test: `tests/entity_pools_test.cpp`, `tests/addresses_test.cpp`; `tests/mod_shop_test.cpp` unchanged.

**Interfaces:**
- Consumes: `Addresses::entity_pools`, `Addresses::entity_handle` (existing), `RipTarget`, `EntityHandle` (`natives.h`).
- Produces:
  - **New `Addresses` fields:**
    - `entity_from_id` (function, match + 0);
    - `ped_pool` (load: match + `sig::kPoolPedPoolAt` = 0x11);
    - `entity_pool_records` (lea: match + `sig::kPoolEntityRecordsAt` = 0x00).
  - **New `sig::` constants:** `kPoolEntityFromId`, `kPoolPedPool`, `kPoolEntityRecords`, `kPoolRipDispAt = 3`, `kPoolRipLen = 7`. The patterns are copied verbatim from the map's section 2 table.
  - **Namespace `leonida::pools`:**
  ```cpp
  enum class Kind : uint32_t { Vehicle = 2, Ped = 3, Object = 4 };
  inline constexpr uint32_t kIdIndexMask = 0x1ffff;          // entity id bits 0-16
  inline constexpr uint32_t kGenerationMask = 0x07fe0000;    // pool flag generation
  inline constexpr uint32_t kMaxSlots = 0x20000;             // any walk reads at most this many flags
  inline constexpr size_t kCacheMax = 64;                    // FromHandle cache entries before it is cleared
  constexpr uint32_t IndexOfId(uint32_t id);                 // id & 0x1ffff
  constexpr uint32_t TypeOfId(uint32_t id);                  // (id >> 17) & 0x1f
  struct Pool { uintptr_t storage; uint32_t elem; uint32_t capacity; uintptr_t flags; uint32_t occupied; };
  struct Targets { uintptr_t entity_pools = 0, ped_pool = 0, entity_pool_records = 0; };  // absolute; 0 = missed
  Targets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base);
  class Source {  // mod_shop::Game now derives from it
   public:
    virtual ~Source() = default;
    virtual bool Read(uintptr_t at, void* out, size_t n) = 0;                  // fault-safe, any thread
    virtual std::optional<EntityHandle> HandleOf(uintptr_t entity) = 0;       // ENTITY_TO_SCRIPT_HANDLE
    virtual uintptr_t FromId(uint32_t /*id*/) { return 0; }                    // ENTITY_FROM_ID; 0 = none (unnamed: /W4)
  };
  class EntityPools {
   public:
    void Attach(std::shared_ptr<Source> src, Targets t);                      // clears the cache
    std::optional<Pool> PoolOf(Kind k);
    bool IsLive(Kind k, uintptr_t entity);
    void ForEach(Kind k, const std::function<bool(uintptr_t entity)>& fn);    // index order; false stops
    std::optional<EntityHandle> HandleOf(uintptr_t entity);
    uintptr_t FromHandle(Kind k, EntityHandle h);                             // cached walk; 0 = none
    uintptr_t FromId(uint32_t id);                                            // 0 unless live in TypeOfId's pool
  };
  EntityPools& ProcessPools();
  // entity_pools_win.cpp
  std::optional<EntityHandle> GuardedEntityHandle(uintptr_t fn, uintptr_t entity);  // (entity, out u64[2], 2)
  uintptr_t GuardedEntityFromId(uintptr_t fn, uint32_t id);                          // (u32) -> entity
  std::shared_ptr<Source> ProcessPoolSource(const GameImage& game, const Addresses& a);
  ```

- [ ] **Step 0: Record the baseline.** Run the build command. Expected: `100% tests passed` with 948 tests.
- [ ] **Step 1: Write the failing tests** in `tests/entity_pools_test.cpp`.
  - Use a `FakeSource`: a `std::map<uintptr_t, uint8_t>` image, a set of unreadable ranges, `HandleOf` reading a u64 pair from `entity + 0x100`, and counters for `Read` and `HandleOf` calls.
  - Pool layout, as in the map:
    - `[pools + k*8]` is the pool;
    - the pool header holds storage at +0, the u32 element size at +0x8, the u32 capacity at +0xc, the flags pointer at +0x28 and the u32 occupied mask at +0x30;
    - the flags are u32 with a stride of 4.
  - Tests:
    - `IdFieldsSplit`:
      - `IndexOfId(0x00061234) == 0x1234`;
      - `TypeOfId(0x00061234) == 3`;
      - `TypeOfId(0x00041234) == 2`.
    - `VehiclePoolIsElement2`: `PoolOf(Kind::Vehicle)` gives the planted header, field for field.
    - `IsLiveNeedsOccupiedStrideAndCapacity`: true for slot 2. False when:
      - the pointer is not a multiple of the element size;
      - the index is >= capacity;
      - the flag lacks a mask bit;
      - the pointer is below storage.
    - `ForEachVisitsOccupiedSlotsInOrderAndStops`: with slots 1, 4 and 7 occupied, the visits are `{s+1e, s+4e, s+7e}`. Returning false at the second visit stops after 2 calls.
    - `PedPoolFallsBackToPedPoolGlobal`: when `[pools + 3*8] == 0`, `PoolOf(Kind::Ped)` reads the header at `*ped_pool`. When `ped_pool` is 0 too, the result is `nullopt`.
    - `FromHandleCachesAndRechecks`:
      - the first lookup walks;
      - the second makes no new flags read and returns the same pointer;
      - after the slot's flag is cleared, it returns 0.
    - `FromHandleDropsACachedSlotWhoseGenerationChanged`: the flag goes from `0x00020001` to `0x00040001`, with the same `HandleOf` value. The cache misses and the walk runs again.
    - `FromIdChecksTheIdsPool`:
      - `FromId` returns the source's pointer only if it is live in the pool for `TypeOfId(id)`;
      - for a pointer outside that pool, or a type outside {2, 3, 4}, it returns 0.
    - `GarbageHeaderGivesNothingAndWalkIsBounded`:
      - storage 0: no visits;
      - element size 0: `IsLive` is false;
      - capacity 0xFFFFFFFF: the single flags read is at most `kMaxSlots * 4` bytes;
      - unreadable flags: no visits;
      - none of these throws.
    - `MissingTargetsGiveNothing`: `Targets{}` gives `PoolOf == nullopt`, `FromHandle == 0` and `FromId == 0`.
  - In `tests/addresses_test.cpp`:
    - `PoolSignaturesResolveOnSyntheticImage` and `PoolSignatureTwiceIsNotFound`, in the existing `SoftSwap*` style.
    - `PoolSignaturesRealImageMatchTheMap`:
      - `entity_from_id == 0x4d9fa40`;
      - `RipTarget(ped_pool, 3, 7) == 0xabb6918`;
      - `RipTarget(entity_pool_records, 3, 7) == 0xabbf3b0`.
    - Factor the PE-section loader of `SoftSwapRealImageMatchesWorldsmith` into a file-local `std::optional<RealImage> LoadRealImage()`, which Tasks 3 and 5 reuse.
- [ ] **Step 2: Run the build and confirm it fails** (`entity_pools.h` not found).
- [ ] **Step 3: Implement.**
  - Add the fields and signatures, and resolve them in `ResolveAllRegions`.
  - `TargetsFrom` adds `base` to the RIP-decoded data offsets.
  - **`EntityPools`:**
    - every read goes through `Source::Read` and checks `PtrOk` (move `PtrOk` from `mod_shop.h` into `entity_pools.h` and keep `mod_shop::PtrOk` as a using-declaration);
    - one read of `min(capacity, kMaxSlots)` flags per walk;
    - the cache maps `{h.lo, h.hi}` to `{ptr, generation}` behind a `std::mutex`;
    - a cache hit requires `IsLive`, the same `flag & kGenerationMask`, and `HandleOf(ptr) == h`;
    - the cache is cleared when it holds more than `kCacheMax` entries.
  - **Mod shop:**
    - `mod_shop::Game : public pools::Source` (`Read` and `HandleOf` move to the base);
    - `Shop` replaces `vehicles_` with `pools::EntityPools pools_`, attached in `Shop::Attach` with `{.entity_pools = t.entity_pools}`;
    - `Shop::IsLive(v)` becomes `pools_.IsLive(Kind::Vehicle, v)`;
    - `Shop::VehicleOf(h)` becomes `pools_.FromHandle(Kind::Vehicle, h)`.
  - **`ProcessPoolSource`:** `ReadProcessMemory` for reads, plus the two guarded calls, using the SEH filter pattern of `mod_shop_win.cpp`. `mod_shop_win.cpp`'s `HandleOf` calls `GuardedEntityHandle`.
  - **`main.cpp`:**
    - add `LogAddress` for `entity_from_id`, `ped_pool` and `entity_pool_records`;
    - then `pools::ProcessPools().Attach(ProcessPoolSource(*game, a), pools::TargetsFrom(a, game->regions, game->base))`;
    - then log `entity pools: vehicles, peds, objects <readable|greyed: missed entity_pools>; ENTITY_FROM_ID <found|missed>`.
  - The file header line is `// from worldsmith by worldsmithh (game.rs, esp.rs, spawn.rs, shape.rs, scriptthread.rs)`.
- [ ] **Step 4: Run the build.** Expected: all pass, including `mod_shop_test` unchanged. The real-image test passes and does not skip.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/core/entity_pools.h src/core/entity_pools.cpp src/core/entity_pools_win.cpp src/core/addresses.h src/core/addresses.cpp src/features/mod_shop.h src/features/mod_shop.cpp src/features/mod_shop_win.cpp src/core/main.cpp CMakeLists.txt tests/CMakeLists.txt tests/entity_pools_test.cpp tests/addresses_test.cpp
  git commit -m "feat(pools): shared read-only entity pools module; mod shop walks through it"
  ```

### Task 2: 16-byte code CAS and CallSiteHook over one 16-aligned block

**Files:**
- Modify: `src/core/code_patch.h`, `src/core/code_patch.cpp`, `src/core/callsite_hook.h`, `src/core/callsite_hook.cpp`.
- Test: `tests/patch_test.cpp`.

**Interfaces:**
- Produces:
  ```cpp
  struct alignas(16) Code128 { uint64_t lo = 0, hi = 0; };
  bool CasCode128(uintptr_t at, Code128 expected, Code128 desired);  // false unless `at` is 16-aligned; InterlockedCompareExchange128
  struct CodeBlock { uintptr_t at = 0; size_t size = 0; };            // size 8 or 16
  // The smallest aligned block that holds the call's rel32 (site+1 .. site+4): the 8-aligned qword if it fits there,
  // else the 16-aligned block if it fits there, else nullopt. constexpr, so the pure code (Task 3) can use it.
  constexpr std::optional<CodeBlock> Rel32Block(uintptr_t call_site);
  ```
  - `CallSiteHook`'s public API is unchanged.
  - Internally, `original_qword_` and `patched_qword_` become `CodeBlock block_`, `Code128 original_` and `Code128 patched_`.
  - Install and Remove use `CasCode64` when `block_.size == 8`, and `CasCode128` when it is 16.
  - The refusal text becomes `the call's rel32 does not fit one aligned 8- or 16-byte block`.

- [ ] **Step 1: Write the failing tests** in `tests/patch_test.cpp`.
  - `Rel32Block.PicksQwordThen16Block`:
    - 0x336879 gives `{0x336878, 8}`;
    - 0x9d9d15 gives `{0x9d9d10, 16}`;
    - 0x22a2374 gives `{0x22a2370, 16}`;
    - 0x100D gives `nullopt` (its rel32 crosses 0x1010).
  - `CasCode128.SwapsOnlyOnMatchAndRefusesMisaligned`: on a VirtualAlloc page,
    - a match swaps and returns true;
    - a mismatch returns false and leaves the bytes untouched;
    - `at = page + 8` returns false.
  - `CallSiteHook.InstallsAndRestoresARel32Straddling8InOne16Block`:
    - use a C3-shaped caller (`48 83 EC 28 E8 rel32 B0 01 48 83 C4 28 C3`) at a 16-aligned page offset, calling a `jmp [rip]` thunk to a counting C++ function;
    - install a detour that counts and calls `previous()`;
    - calling the caller gives the order `{"detour", "callee"}`;
    - `Remove() == Restored`, and all 16 bytes equal the snapshot taken before.
  - `CallSiteHook.RefusesRel32Crossing16Block`: the E8 is at offset 0xD of a 16-aligned block. Install fails, `err` names the block, and the bytes are unchanged.
  - `CallSiteHook.LeftChainedOn16BlockWhenTheBlockChanged`:
    - after install, another `CallSiteHook` installs on the same site;
    - the first one's `Remove() == LeftChained`;
    - calling still reaches the callee.
- [ ] **Step 2: Run the build.** Expected: FAIL (`Rel32Block` and `CasCode128` are undefined).
- [ ] **Step 3: Implement.**
  - A 16-aligned block never crosses a cache line, so no split-lock check is needed.
  - `CasCode128` sets `PAGE_EXECUTE_READWRITE` around `InterlockedCompareExchange128` and flushes the 16 bytes, like `CasCode64`. It compares `expected` against the comparand that the intrinsic writes back.
  - Keep the comment in `callsite_hook.h` true: it should say "one 8- or 16-aligned block".
- [ ] **Step 4: Run the build.** Expected: all pass, including the existing `CallSiteHook.*` and `ScriptGate.*` tests.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/core/code_patch.h src/core/code_patch.cpp src/core/callsite_hook.h src/core/callsite_hook.cpp tests/patch_test.cpp
  git commit -m "feat(patch): 16-byte code CAS; call-site hooks accept a rel32 inside one 16-aligned block"
  ```

### Task 3: Game-thread signatures, queue, probe counters and site planning (pure)

**Files:**
- Create: `src/core/game_thread.h`, `src/core/game_thread.cpp`, `tests/game_thread_test.cpp`, `tools/game_thread_sigs.py`, `tools/test_game_thread_sigs.py`.
- Modify: `src/core/addresses.h`, `src/core/addresses.cpp`, `tests/addresses_test.cpp`, `CMakeLists.txt`, `tests/CMakeLists.txt`.

**Interfaces:**
- Consumes: `Rel32Block` (Task 2); `NativeLog` (`native_queue.h`); `Addresses::script_tick` (the PLAYER_PED_ID entry). Task 5 adds the INV_SUBMIT_TXN range to `WorldsmithRanges`.
- Produces:
  - **New `Addresses` fields:**
    - `game_thread_fn`: the match of `sig::kGameThreadBody` minus `sig::kGameThreadBodyBack = 8`, if the match is >= 8;
    - `game_thread_site1`, `game_thread_site2`, `game_thread_site3`: the match of `sig::kGameThreadCaller1/2/3` plus `sig::kGameThreadCaller1At = 0x1f`, `kGameThreadCaller2At = 0x55` and `kGameThreadCaller3At = 0x04`.
    - The patterns are the map's A pattern and its C1, C2 and C3 patterns, verbatim.
  - **Namespace `leonida::game_thread`:**
  ```cpp
  // from worldsmith by worldsmithh (gamethread.rs, vmhook.rs)
  inline constexpr bool kProbeEnabled = true;    // phase 1: the log-only probe is installed
  inline constexpr bool kQueueEnabled = false;   // phase 1: CLOSED until docs/in-game-checks.md "Worldsmith phase 1" passes
  inline constexpr std::chrono::milliseconds kCallTimeout{5000};
  inline constexpr uint64_t kSummaryEveryMs = 10000;
  inline constexpr int kSites = 3;
  class GameQueue {
   public:
    explicit GameQueue(bool open);
    bool Enqueue(std::function<void()> job);  // false (job dropped) when closed
    void Drain();                              // runs the jobs queued before it started, once, FIFO; never waits
    void Close();                              // refuses from now on; drops what is queued
    bool open() const;
    size_t Size() const;
  };
  GameQueue& ProcessQueue();                   // GameQueue(kQueueEnabled); there is no way to open it
  bool InGameThread();                         // true only inside Drain, on the draining thread
  template <class R>
  std::optional<R> RunOnGameThread(GameQueue& q, std::function<R()> fn, std::chrono::milliseconds timeout = kCallTimeout);
  struct ProbeCounts { uint64_t calls = 0; std::array<uint64_t, kSites> per_caller{}; };
  class ProbeStats {
   public:
    void Record(int caller, uint32_t tid, uint64_t now_ms);          // caller 1..3, else ignored; lock-free
    std::optional<std::string> TakeSummary(uint64_t now_ms, std::optional<uint32_t> window_tid);
    ProbeCounts Counts() const;                                      // since the start, not just this window
  };
  ProbeStats& ProcessProbe();
  using ReadFn = std::function<bool(uintptr_t at, void* out, size_t n)>;
  struct Range { uintptr_t at = 0; size_t size = 0; };
  struct SitePlan { int n = 0; uintptr_t site = 0; std::string missed; };  // site 0: `missed` holds the reason
  std::vector<Range> WorldsmithRanges(const Addresses& a, uintptr_t base);  // [fn,+8) [script_tick,+8); Task 5 adds [inv_submit_txn,+8); empty fields skipped
  std::array<SitePlan, kSites> PlanSites(const Addresses& a, uintptr_t base, const ReadFn& read,
                                         std::span<const Range> protect);
  ```
  - **The summary line**, exactly: `game thread probe: <calls> calls in <s.s> s (<r.r>/s); tids <t1>[, <t2>...][ (+more)]; window thread <tid|unknown>; callers 1:<a> 2:<b> 3:<c>`.
    - At most 4 distinct tids are shown. A fifth sets `(+more)`.
    - The window starts at the first `Record` after the previous summary. The winner of a CAS on the window start formats the line; other threads get `nullopt`.
  - **`PlanSites` reasons** (each logged as `missed game_thread_site <n>: <reason>` in Task 4):
    - `the game-thread function signature was not found or not unique`;
    - `its caller signature was not found or not unique`;
    - `its bytes cannot be read`;
    - `it is not an E8 call`;
    - `its call does not target the game-thread function (another hook, or an earlier core)`;
    - `its rel32 does not fit one aligned 8- or 16-byte block`;
    - `its patch block would overlap bytes Worldsmith patches`.
  - **`RunOnGameThread`:**
    - on the game thread (`InGameThread()`), it runs `fn` inline;
    - if `Enqueue` refuses, it returns `nullopt` at once;
    - otherwise it waits on a shared state (mutex, condition variable, `std::optional<R>`, abandoned flag);
    - on timeout it sets abandoned, so the job does nothing if it is drained later.

- [ ] **Step 1: Write the failing tests** in `tests/game_thread_test.cpp`.
  - **GameQueue:**
    - `GameQueue.ClosedQueueRefusesJobs`: `GameQueue(false).Enqueue(f) == false` and `Size() == 0`.
    - `GameQueue.ProcessQueueIsClosedInPhase1`: `EXPECT_FALSE(kQueueEnabled)`, `EXPECT_FALSE(ProcessQueue().open())`, `EXPECT_FALSE(ProcessQueue().Enqueue([]{}))`.
    - `GameQueue.DrainRunsQueuedJobsFifoOnce`: the order is `{1,2,3}`, and a second Drain runs nothing.
    - `GameQueue.JobQueuedDuringDrainWaitsForNextDrain`.
    - `GameQueue.ThrowingJobDoesNotStopOthers`: the 2nd job throws and the 3rd still runs. The NativeLog sink gets a line that starts `game job threw`.
    - `GameQueue.InGameThreadOnlyInsideDrain`.
    - `GameQueue.CloseDropsQueuedJobs`.
  - **RunOnGameThread:**
    - `RunOnGameThread.ReturnsValueFromTheDrainingThread`: a `std::thread` drains every 1 ms, and the result is `== 42`.
    - `RunOnGameThread.ClosedQueueReturnsNulloptAtOnce`: the elapsed time is < 100 ms.
    - `RunOnGameThread.TimesOutAndTheLateJobNeverRuns`: a 50 ms timeout returns `nullopt`. A later `Drain()` leaves the `ran` flag false.
    - `RunOnGameThread.FromTheGameThreadRunsInline`: inside a drained job, a nested call returns 7 without a deadlock.
  - **ProbeStats:**
    - `ProbeStats.NoSummaryBeforeTenSeconds`: a record at t=0, then `TakeSummary(9999, …)` is `nullopt`.
    - `ProbeStats.SummaryLine`: 600 records of caller 3 with tid 42 between t=0 and t=9000. `TakeSummary(10000, 42)` equals `"game thread probe: 600 calls in 10.0 s (60.0/s); tids 42; window thread 42; callers 1:0 2:0 3:600"`.
    - `ProbeStats.SummaryResetsTheWindow`: the next summary counts only the new calls, while `Counts().calls` keeps the total.
    - `ProbeStats.FiveThreadsShowsMore`: the summary contains `tids 1, 2, 3, 4 (+more)`, and `window thread unknown` when `nullopt` is passed.
    - `ProbeStats.CallerOutOfRangeIgnored`: callers 0 and 4 are not counted.
    - `ProbeStats.ConcurrentRecordsAllCounted`: 4 threads record 10000 each, and `Counts().calls == 40000`.
  - **PlanSites** (on a fake byte map):
    - `PlanSites.AllThreeWhenEachCallTargetsTheFunction`;
    - `PlanSites.CallToAnotherTargetIsMissedOthersKept`;
    - `PlanSites.MissingBodyMissesAllThree`;
    - `PlanSites.MissingCallerMissesOnlyThatSite`;
    - `PlanSites.UnreadableSiteIsMissed`;
    - `PlanSites.OverlapWithProtectedRangeIsMissed`: a protect range covering a site's block gives that block's reason. A range that only touches the block's end does not overlap.
  - **In `tests/addresses_test.cpp`:**
    - `GameThreadSignaturesResolveOnSyntheticImage`;
    - `GameThreadSignatureTwiceIsNotFound`;
    - `GameThreadSignaturesRealImageMatchTheMap`:
      - `game_thread_fn == 0x51f20f0`;
      - the sites are `0x336879`, `0x9d9d15` and `0x22a2374`;
      - `RipTarget(regions, site, 1, 5) == 0x51f20f0` for each site.
  - **In `tools/test_game_thread_sigs.py`**, using `_pe` and `_load` from `test_soft_swap_sigs`:
    - `test_reads_the_repository_constants`;
    - `test_all_ok`;
    - `test_call_to_other_target_fails`;
    - `test_caller_twice_fails`;
    - `test_block_overlapping_ws_bytes_fails`.
- [ ] **Step 2: Run the build and the Python tests.** Expected: FAIL.
- [ ] **Step 3: Implement** the signatures, `game_thread.{h,cpp}`, and `tools/game_thread_sigs.py check EXE`.
  - The checker reads the `kGameThread*` signatures and offsets from the sources, in the `mod_shop_sigs.py` style.
  - Expected values:
    - the body is found once at 0x51F20F8, so fn = 0x51F20F0;
    - the callers are found once each at 0x33685A, 0x9D9CC0 and 0x22A2370;
    - the sites are 0x336879, 0x9D9D15 and 0x22A2374;
    - each site's byte is `E8` and its target is fn;
    - the blocks are an 8-byte qword for C1 and 16 bytes for C2 and C3;
    - no block overlaps 0x51F20F0-F7.
  - It ends with `all game-thread targets unique and equal to the map's RVAs`.
- [ ] **Step 4: Run the build, the Python unittests, and `python -I tools/game_thread_sigs.py check "E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe"`.** Expected: all pass, unittest `OK`, checker exit 0.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/core/game_thread.h src/core/game_thread.cpp src/core/addresses.h src/core/addresses.cpp tests/game_thread_test.cpp tests/addresses_test.cpp tools/game_thread_sigs.py tools/test_game_thread_sigs.py CMakeLists.txt tests/CMakeLists.txt
  git commit -m "feat(game-thread): signatures, closed game queue, probe counters and site planning"
  ```

### Task 4: Game-thread probe hook: install, detours, remove

**Files:**
- Create: `src/core/game_thread_win.cpp`, in `leonida-win`, with declarations in `game_thread.h` under a "Windows (game_thread_win.cpp)" comment.
- Modify: `src/core/main.cpp`, `CMakeLists.txt`.
- Test: `tests/game_thread_test.cpp` (fake-page tests).

**Interfaces:**
- Consumes: `CallSiteHook` (Task 2); `PlanSites`, `WorldsmithRanges`, `ProcessProbe`, `ProcessQueue` and `kProbeEnabled` (Task 3); `HookRegistry`; `LogFile`.
- Produces:
  ```cpp
  namespace leonida::game_thread::gate {
  using TickFn = void (*)(int caller) noexcept;
  extern std::atomic<uintptr_t> previous[kSites];  // CallSiteHook::Install publishes site n's previous into [n-1]
  void SetTick(TickFn tick);
  void SetOpen(bool open);                          // false: every pass goes straight to previous
  int InFlight();
  const void* DetourFor(int n);                     // n = 1..3: Detour<1..3>, each calls its own previous
  }
  namespace leonida::game_thread {
  // Registers "game thread" in `hooks` (under `mutex`) before patching. Returns true if at least one site is hooked.
  bool InstallGameThread(const LogFile& log, uintptr_t base, const Addresses& a, HookRegistry& hooks, std::mutex& mutex);
  }
  ```
  - **`Detour<N>()`**, which takes no arguments (the callee reads none, and the callers use neither rax nor the flags afterwards):
    - in_flight++;
    - if the gate is open and this thread is not already in the tick, call `tick(N)`;
    - call `previous[N-1]()`;
    - in_flight--.
    - The tick runs before the call, as worldsmith's `on_tick` runs before the function.
  - **The tick** (amended after the final review, I1 and I2) only records:
    - `ProcessProbe().Record(N, GetCurrentThreadId(), GetTickCount64())`, which is atomics only;
    - drain the process queue only if `kQueueEnabled` (it is false).
    - No I/O, no allocation and no lock: site 1's caller holds the game's five global locks. `ProcessProbe()` is
      `constinit`, so even its first call takes no lock. No per-call log.
  - **`ReportProbe()`** writes the summary, off the game thread:
    - The menu overlay thread calls it on its ~50 ms tick, menu open or not. That thread holds no game lock and already
      does file I/O. No new `std::thread` (core/dll_exit.h).
    - `ProbeReporter::Report` returns at once unless a 10 s window is due. Once one is, it resolves the window thread,
      calls `TakeSummary` and writes the line to the log.
    - The window thread comes from `GameWindowThread()` (core/game_window.h). This is the overlay's filter, moved to one
      shared helper: the biggest visible, unowned window of our process with no overlay style, so Worldsmith's topmost
      overlay is never picked. It is looked up lazily and retried at each summary until found, then kept. A game
      window that appears after the install is therefore named from the next summary on.
    - `ReportProbe` and the remover share one mutex. Before the install and after the remover, `ReportProbe` does
      nothing, so it never writes after the probe's log is gone. That covers a failed CoreStart, where "game thread"
      is removed before "menu-overlay".
    - Without the overlay (no script bridge or no input) no summary is written. The remover's
      `game thread probe: <total> calls in total` still is.
  - **Install log lines:**
    - `game thread: hooked site <n> at 0x… (image+0x…), previous target 0x…`;
    - `missed game_thread_site <n>: <reason>` (PlanSites, or the `CallSiteHook` error);
    - `game thread probe: <k> of 3 sites hooked; log only, the game-thread queue is closed`.
    - With `kProbeEnabled` false: `game thread probe: off in this build` and no patch.
  - **The remover** follows `RemoveScriptBridge`'s pattern:
    - `gate::SetOpen(false)`;
    - `Remove()` on each hook, logging `game thread: site <n> restored` or `game thread: site <n> left as a pass-through (a later hook owns it)`;
    - `Sleep(200)` if anything was installed or is in flight;
    - wait up to 5 s for `InFlight() == 0`, otherwise throw `std::runtime_error("game thread: threads still inside the hook")`;
    - `Sleep(50)`;
    - `ProcessQueue().Close()`;
    - log `game thread probe: <total> calls in total`.
    - It is idempotent.

- [ ] **Step 1: Write the failing tests** (fake RWX page, `base = page`, `Addresses` fields as page offsets).
  - **The fake page:**
    - fn at +0x100 is a `jmp [rip]` thunk to a C++ `FakeFlush` that appends `"fn"`;
    - caller 1 is at +0x213, with its E8 at +0x217 (rel32 +0x218-0x21b), in a qword;
    - caller 2 is at +0x300, C3-shaped, with its E8 at +0x304, in a 16-byte block;
    - caller 3 is at +0x381, with its E8 at +0x385 (rel32 +0x386-0x389), in a 16-byte block;
    - each caller is `sub rsp,0x28; call; add rsp,0x28; ret`.
  - Tests:
    - `GameThreadHook.CountsEachCallerTickBeforeFunction`: calling caller 2 twice and caller 3 once gives `Counts().per_caller == {0,2,1}`. The order is the tick (`Counts` rising) before `"fn"`.
    - `GameThreadHook.RemoveRestoresEveryByteAndWaitsForInFlight`: after `hooks.RemoveAll()`, the page's bytes equal the snapshot (the stubs live on their own AllocNear pages), and `gate::InFlight() == 0`.
    - `GameThreadHook.RemoveWaitsForAThreadInsideTheDetour`:
      - `FakeFlush` blocks on an event while a second thread calls caller 1;
      - `RemoveAll()` on the main thread has not returned after 300 ms;
      - after the event is set, it returns true.
    - `GameThreadHook.SiteChangedBeforeInstallIsSkipped`: caller 3's rel32 is re-pointed elsewhere before install. The log has `missed game_thread_site 3:` and sites 1 and 2 are hooked.
    - `GameThreadHook.LaterHookOwnsSiteLeavesStubPassThrough`: a second `CallSiteHook` is put on site 1 after install. Remove logs `left as a pass-through`, and calling caller 1 still reaches `"fn"`.
    - `GameThreadHook.ChainsIntoAPrePatchedFunctionEntry`: fn's first 8 bytes are first replaced with `E9` to a worldsmith-style thunk that appends `"ws"` and then jumps to `FakeFlush`. The order is tick, `"ws"`, `"fn"`, and fn's 8 bytes are untouched by install and remove.
    - `GameThreadHook.QueueStaysClosedWhileHooked`: `ProcessQueue().Enqueue` is false while installed.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement** `game_thread_win.cpp`, file header `// from worldsmith by worldsmithh (gamethread.rs, vmhook.rs)`.
  - `SafeRead` is the `ReadProcessMemory` helper, as in `script_bridge.cpp`.
  - In `main.cpp`, after the script-bridge block and independent of it: `game_thread::InstallGameThread(log, game->base, a, g_hooks, g_mutex);`. Also log `LogAddress` for `game_thread_fn` and `game_thread_site1..3`.
- [ ] **Step 4: Run the build.** Expected: all pass (`ScriptGate.*`, `CallSiteHook.*` and `CoreStop*` included).
- [ ] **Step 5: Commit.**
  ```bash
  git add src/core/game_thread_win.cpp src/core/game_thread.h src/core/main.cpp CMakeLists.txt tests/game_thread_test.cpp
  git commit -m "feat(game-thread): log-only probe on the three calls into the frame flush (queue closed)"
  ```

### Task 5: Inventory transaction signatures and thin wrappers

**Files:**
- Create: `src/core/inventory.h`, `src/core/inventory.cpp`, `src/core/inventory_win.cpp`, `tests/inventory_test.cpp`, `tools/inventory_sigs.py`, `tools/test_inventory_sigs.py`.
- Modify: `src/core/addresses.h`, `src/core/addresses.cpp`, `tests/addresses_test.cpp`, `src/core/game_thread.cpp` (`WorldsmithRanges` gains `[inv_submit_txn, +8)`), `tests/game_thread_test.cpp`, `src/core/main.cpp`, `CMakeLists.txt`, `tests/CMakeLists.txt`.

**Interfaces:**
- Consumes: `InGameThread()` and `WorldsmithRanges` (Task 3); `RipTarget`; `LoadRealImage()` (Task 1).
- Produces:
  - **13 `Addresses` fields** with their `sig::` constants, the patterns verbatim from the map's section 3:
    - `inventory_get` (`kInvInventoryGet`);
    - `inv_begin_txn` (`kInvBeginTxn`);
    - `inv_op_init` (`kInvOpInit`);
    - `inv_txn_add` (`kInvTxnAdd`);
    - `inv_op_drop` (`kInvOpDrop`);
    - `inv_submit_txn` (`kInvSubmitTxn`, match - `kInvSubmitTxnBack = 8`, if the match is >= 8);
    - `inv_txn_remove` (`kInvTxnRemove`);
    - `inv_add_items_checked` (`kInvAddItemsChecked`);
    - `inv_no_txn` (a load at that same match + `kInvNoTxnAt = 0x09`, decoded with `kInvNoTxnDispAt = 2`, `kInvNoTxnLen = 6`);
    - `item_def` (`kInvItemDef`);
    - `item_db` (`kInvItemDb`, load at + `kInvItemDbAt = 0x00`, decoded with `kInvRipDispAt = 3`, `kInvRipLen = 7`);
    - `money_cash_now` (`kInvMoneyCashNow`);
    - `money_bank_now` (`kInvMoneyBankNow`).
  - **Namespace `leonida::inventory`:**
  ```cpp
  // from worldsmith by worldsmithh (garage.rs, wallet.rs, spawn.rs)
  inline constexpr size_t kOpSize = 0x400;        // INV_ADD_OP_SIZE is withheld; INV_OP_INIT writes up to +0x1e7
  inline constexpr size_t kRemoveOpSize = 0x40;
  inline constexpr size_t kRemoveOpReason = 0x10, kRemoveOpGuid = 0x18, kRemoveOpCount = 0x28, kRemoveOpHash = 0x30;
  inline constexpr uint32_t kReasonRemove = 0x3B8F078A, kCashItem = 0x7C407083, kCashKind = 0xBC9403C8;
  inline constexpr uintptr_t kInventoryQuery = 0x190;  // query pointer at [inv + 0x190 + 8]
  using Guid = std::array<uint64_t, 2>;
  struct alignas(16) AddOp { std::array<uint8_t, kOpSize> bytes{}; };
  struct alignas(16) RemoveOp { std::array<uint8_t, kRemoveOpSize> bytes{}; };
  struct Targets { uintptr_t inventory_get = 0, begin_txn = 0, op_init = 0, txn_add = 0, op_drop = 0, submit_txn = 0,
                   txn_remove = 0, add_items_checked = 0, no_txn = 0, item_def = 0, item_db = 0, cash_now = 0,
                   bank_now = 0; };  // absolute; 0 = missed
  Targets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base);
  enum class Need { Add, Remove, Cash, Balance, ItemDef };
  std::string MissingFor(const Targets& t, Need n);   // "" or ", "-joined Addresses names
  class Calls {  // every method: 0 / false / nullopt when its target is missing or the call faulted
   public:
    virtual ~Calls() = default;
    virtual const Targets& targets() const = 0;
    virtual bool Read(uintptr_t at, void* out, size_t n) = 0;
    virtual uintptr_t InventoryGet(uint32_t entity_id) = 0;
    virtual uint64_t BeginTxn(uintptr_t inv, uint32_t reason) = 0;                        // (inv, reason, 0, 0)
    virtual bool OpInit(AddOp& op, uint32_t hash, int64_t count, const Guid& parent, uint32_t slot,
                        uint32_t reason) = 0;                                             // (…, 0, reason, &zero, 0, 1)
    virtual uint8_t TxnAdd(uint64_t txn, AddOp& op) = 0;                                  // (txn, &op, 0)
    virtual bool OpDrop(AddOp& op) = 0;
    virtual bool Submit(uintptr_t inv, uint32_t* out, uint64_t* txn) = 0;
    virtual uint8_t TxnRemove(uint64_t txn, RemoveOp& op) = 0;                            // (txn, &op, 0)
    virtual bool AddItemsChecked(uintptr_t query, uint32_t* txn, uint32_t item, int64_t amount, uint32_t kind,
                                 const uint8_t* flag) = 0;
    virtual std::optional<uint32_t> NoTxn() = 0;                                          // [INV_NO_TXN]
    virtual uintptr_t ItemDef(uint32_t hash) = 0;                                         // ITEM_DEF([ITEM_DB], hash)
    virtual std::optional<int64_t> CashNow() = 0;
    virtual std::optional<int64_t> BankNow() = 0;
  };
  struct AddRequest { uint32_t entity_id = 0; Guid parent{}; uint32_t slot = 0; uint32_t hash = 0; int64_t count = 1; uint32_t reason = 0; };
  struct RemoveRequest { uint32_t entity_id = 0; Guid guid{}; int64_t count = 0; uint32_t hash = 0; uint32_t reason = kReasonRemove; };
  RemoveOp BuildRemoveOp(const RemoveRequest& r);       // tag left 0 (REMOVE_OP_TAG withheld; worldsmith passes 0)
  std::string AddOne(Calls& c, const AddRequest& r);    // "" = ok
  std::string RemoveOne(Calls& c, const RemoveRequest& r);
  std::string GiveCash(Calls& c, uint32_t entity_id, uint32_t amount);
  std::optional<int64_t> Balance(Calls& c, bool bank);
  std::shared_ptr<Calls> ProcessInventory(const Targets& t);   // inventory_win.cpp: SEH-guarded calls
  ```
  - **The sequences mirror worldsmith's `garage.rs` add_one and remove_as, and `spawn.rs` give_cash.** In order:
    1. Each first refuses with `not on the game thread` unless `InGameThread()`.
    2. It then refuses with `the inventory call is missing: <names>` if `MissingFor` is not empty. No call is made in either case.
    3. `InventoryGet`; a pointer that fails `PtrOk` gives `no inventory for this entity`.
    4. `BeginTxn`; a txn of 0 gives `the game refused the transaction`.
    5. **Add:** `OpInit`, `TxnAdd`, `OpDrop`, then **`Submit` always**. If the add was refused, the result is `op refused (txn id 0x<out>)`.
    6. **Remove:** `BuildRemoveOp`, `TxnRemove`, then `Submit` always, with no drop. If refused, the result is `the game refused it`.
    7. **Cash:**
       - read the query at `inv + kInventoryQuery + 8` and check it with `PtrOk`;
       - `txn = NoTxn()`;
       - `AddItemsChecked(query, &txn, kCashItem, amount, kCashKind, &zero_flag)`;
       - ok iff the txn changed; otherwise `the game refused it`.
  - **The startup log** (`main.cpp`):
    - 13 `LogAddress` lines (`resolved …` or `missed <name>: …`);
    - then `inventory: wrappers ready (<list>|none missing); no menu row uses them, saved-progress rows stay greyed`.
    - Nothing calls `ProcessInventory` in phase 1 except its test.

- [ ] **Step 1: Write the failing tests.** `tests/inventory_test.cpp` uses a `FakeCalls` that records `{name, args}` and is driven inside `GameQueue(true).Drain()`.
  - `Inventory.OpBuffersAreSizedAndAligned`: `sizeof(AddOp) == 0x400`, `alignof(AddOp) == 16`, `sizeof(RemoveOp) == 0x40`. The `AddOp&` handed to `OpInit` is 16-aligned and all zero.
  - `Inventory.AddOneCallsTheSequenceInOrder`:
    - the calls are `{"get","begin","init","add","drop","submit"}`;
    - begin gets `(inv, reason)`;
    - init gets `(hash, count, parent, slot, reason)`;
    - the result is `""`.
  - `Inventory.AddOneStopsWhenInventoryMissing`: the calls are `{"get"}` and the result is `"no inventory for this entity"`.
  - `Inventory.AddOneStopsWhenBeginRefuses`: the calls are `{"get","begin"}` (no submit) and the result is `"the game refused the transaction"`.
  - `Inventory.AddOneStillDropsAndSubmitsWhenAddRefuses`: the full sequence runs and the result is `"op refused (txn id 0x2a)"` (the fake's `out` is 0x2a).
  - `Inventory.RemoveOpLayout`:
    - reason at +0x10;
    - guid lo and hi at +0x18 and +0x20;
    - count (i64) at +0x28;
    - hash at +0x30;
    - every other byte is 0.
  - `Inventory.RemoveOneSequence`: the calls are `{"get","begin","remove","submit"}`.
  - `Inventory.GiveCashSucceedsOnlyWhenTxnChanges`: `AddItemsChecked` gets `kCashItem` and `kCashKind`, and the query is read at `inv + 0x198`.
  - `Inventory.EverySequenceRefusedOffTheGameThread`: called outside Drain, every sequence gives `"not on the game thread"` and the fake records no call.
  - `Inventory.MissingTargetRefusesBeforeAnyCall`: with `op_drop = 0`, `AddOne` gives `"the inventory call is missing: inv_op_drop"` and makes no call.
  - `Inventory.ProcessInventoryWithoutTargetsCallsNothing`: `ProcessInventory(Targets{})` returns 0, false or nullopt for every method.
  - In `tests/game_thread_test.cpp`, `PlanSites.WorldsmithRangesCoverInvSubmitTxn`: with `inv_submit_txn = 0x5000`, `WorldsmithRanges` contains `{base + 0x5000, 8}`.
  - **In `tests/addresses_test.cpp`:**
    - `InventorySignaturesResolveOnSyntheticImage`, `InventorySignatureTwiceIsNotFound`;
    - `InventorySignaturesRealImageMatchTheMap`, with these expected values:
      - inventory_get 0x50ab0d0;
      - begin 0x2ec2410;
      - op_init 0x2eba520;
      - txn_add 0x15a4f20;
      - op_drop 0xbfe920;
      - submit 0xdaaba0;
      - txn_remove 0x1d82990;
      - add_items_checked 0x11fc930;
      - `RipTarget(inv_no_txn, 2, 6)` 0xab3cd80;
      - item_def 0xb1ed80;
      - `RipTarget(item_db, 3, 7)` 0xabb75a0;
      - cash 0xb7c9e0;
      - bank 0xb7c910.
  - **In `tools/test_inventory_sigs.py`:**
    - `test_reads_the_repository_constants`;
    - `test_unique_and_equal_passes`;
    - `test_twice_fails`;
    - `test_submit_is_match_minus_8`;
    - `test_no_txn_decodes_len6_disp2`.
- [ ] **Step 2: Run the build and the Python tests.** Expected: FAIL.
- [ ] **Step 3: Implement** the signatures, `inventory.{h,cpp}`, `inventory_win.cpp` and `tools/inventory_sigs.py check EXE`.
  - `inventory_win.cpp` uses one `__try` guard function per call shape, as `mod_shop_win.cpp` does, with the `extern "system"` shapes of the map and worldsmith.
  - The checker uses the same RVAs as the real-image test. Its last line is `all inventory targets unique and equal to the map's RVAs`.
- [ ] **Step 4: Run the build, the Python unittests, and `python -I tools/inventory_sigs.py check "E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe"`.** Expected: all pass, `row_counts_test` unchanged, checker exit 0.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/core/inventory.h src/core/inventory.cpp src/core/inventory_win.cpp src/core/addresses.h src/core/addresses.cpp src/core/game_thread.cpp src/core/main.cpp tests/inventory_test.cpp tests/addresses_test.cpp tests/game_thread_test.cpp tools/inventory_sigs.py tools/test_inventory_sigs.py CMakeLists.txt tests/CMakeLists.txt
  git commit -m "feat(inventory): transaction signatures and guarded wrappers (no row uses them)"
  ```

### Task 6: Docs, credits and in-game checks

**Files:**
- Modify: `docs/worldsmith-parity.md`, `docs/in-game-checks.md`, `CREDITS.md`.

- [ ] **Step 1: Update `docs/worldsmith-parity.md`.**
  - **Plumbing table:**
    - Affine jobs: `have: ScriptTasks::OnThread / OnOwner / After (script_task.h:163-167); no elected thread, so use OnThread`, Suggested `done`.
    - Entity pools + entity -> handle: `have: core/entity_pools (vehicles 2, peds 3 with the PED_POOL fallback, objects 4; ENTITY_TO_SCRIPT_HANDLE; ENTITY_FROM_ID)`, Suggested `done`.
    - Game-thread hook: `probe: log-only hooks on the three calls into the frame flush (core/game_thread_win.cpp); queue closed until docs/in-game-checks.md "Worldsmith phase 1" passes`, Suggested stays P1.
  - **Section 2:**
    - the Plumbing row becomes `8 | 0 | 4 | 12`, and the total becomes `71 | 66 | 79 | 216`, with the note "the game-thread probe counts as missing until its in-game check passes";
    - the "Suggested" sentence becomes 31 P1 and 56 done.
  - **Section 6:**
    - the Script-thread entry "Adopt?" cell says affine jobs are had;
    - the Game-thread hook "Yoobe" cell says `probe (log only, option C)`.
- [ ] **Step 2: Update `docs/in-game-checks.md`.**
  - Change the intro sentence, so it no longer says the Soft swap is the only section that writes. This section adds a code patch.
  - Add an overview bullet with the MUST PASS items.
  - Add a section `## Worldsmith phase 1: game-thread probe` (all PENDING).
  - **Start lines:**
    - `resolved` or `missed` for the 3 pool names, the 4 game-thread names and the 13 inventory names;
    - the `entity pools:` line, the `inventory:` line, three `game thread: hooked site …` lines, and `game thread probe: 3 of 3 sites hooked; log only, the game-thread queue is closed`.
  - **MUST PASS items:**
    - about every 10 s, a `game thread probe:` line, showing three callers or fewer, the thread id(s), the window thread and a calls/s figure (report the lines);
    - no crash over 15 minutes of play: driving, a mission, a cutscene, a loading screen, the pause menu;
    - Worldsmith loaded before Yoobe, and separately after it:
      - both menus work;
      - worldsmith's game-thread features still act (e.g. stop time);
      - worldsmith's log has no `unexpected bytes ... not hooking`;
      - the probe line still appears;
    - unload, and separately hot reload:
      - no crash;
      - the log shows `game thread: site <n> restored` (or `left as a pass-through`) and `game thread probe: <total> calls in total`;
      - after the hot reload, the new core hooks 3 of 3 again.
  - **If a MUST PASS fails:** report `loader.log`. The fix is a build with `game_thread::kProbeEnabled = false`, and the queue stays closed.
  - **Plain check:** after the probe passes, the user decides on opening the queue. That is not part of this phase.
- [ ] **Step 3: Update `CREDITS.md`.** Add a paragraph under worldsmith with this content:
  - The phase-1 plumbing ports worldsmith's methods:
    - the game-thread context (`gamethread.rs`, `vmhook.rs`), hooked here at its callers;
    - the entity pool layout and lookups (`game.rs`, `esp.rs`, `spawn.rs`, `shape.rs`, `scriptthread.rs`);
    - the inventory transaction sequence (`garage.rs`, `wallet.rs`, `spawn.rs`).
  - The files are `src/core/entity_pools*`, `game_thread*`, `inventory*`, `tools/game_thread_sigs.py`, `tools/inventory_sigs.py` and `docs/ws-phase1-plumbing-map.md`.
  - The signatures are made from worldsmith's public addresses on our copy of build 1.0.2.1.
- [ ] **Step 4: Verify the credit lines.** Run `grep -L "from worldsmith by worldsmithh" src/core/entity_pools.h src/core/entity_pools.cpp src/core/entity_pools_win.cpp src/core/game_thread.h src/core/game_thread.cpp src/core/game_thread_win.cpp src/core/inventory.h src/core/inventory.cpp src/core/inventory_win.cpp tools/game_thread_sigs.py tools/inventory_sigs.py`. Expected: no output. Then run the build: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add docs/worldsmith-parity.md docs/in-game-checks.md CREDITS.md
  git commit -m "docs: phase 1 plumbing status, in-game probe checks and worldsmith credit"
  ```
