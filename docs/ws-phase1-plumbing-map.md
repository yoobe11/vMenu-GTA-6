# Phase 1 "plumbing": research and design (read-only)

Date 2026-12-12. Game image: `E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe` (build 1.0.2.1). All addresses are RVAs.
Yoobe: `%USERPROFILE%\dev\leonida-pc-parity` (branch feat/worldsmith-parity, HEAD f944275). Worldsmith (WS): `reference\worldsmith-src-2026-12-11\core\src` (v2026.12.11).
Helper scripts: run with `python -I` (stdlib, capstone 5.0.7, numpy); not part of the repo.
Signatures use the method in `tools/soft_swap_sigs.py`: IDA pattern, `??` = any byte, rel32 of branches, RIP displacements and `gs:[0x58]` reads wildcarded, and an exactly-once count over every executable section. Every count below was checked with that full regex scan. Nothing was built, installed, edited or committed.

**Licence note (WS NOTICE.md, AGENTS.md section 5).** WS is GPL-3.0-or-later with an extra 7(b) term: any port or re-implementation of its code, addresses, signatures **or methods**, even one only studied, must keep NOTICE.md and visibly credit **"worldsmith by worldsmithh"**. Everything below is built on WS's methods: the game-thread context, the pool layout, the handle call and the inventory transaction sequence. So every phase-1 file needs the `// from worldsmith by worldsmithh (<module>.rs)` line and the Credits row (parity doc section 1).

---

## 1. Game-thread calls

### What WS does
- `gamethread.rs:9-10`: SITE = GAMETHREAD_SITE, EXPECT = GAMETHREAD_SITE_CODE. Both are withheld (`private.tsv:5, :27`).
- **The value is not secret in practice.**
  - The old public source had `const SITE: u64 = 0x051f_20f0` and EXPECT `41 57 41 56 41 54 56 57` (`reference\worldsmith-src\core\src\gamethread.rs:9-10`).
  - **So WS's site today is 0x51f20f0** (function entry, 8 bytes).
- `install` (`gamethread.rs:63-70`) calls `vmhook::patch(site, EXPECT, trampoline, 3)`.
  - `vmhook.rs:56-76` reads the 8 bytes at the site. If they are not EXPECT, it logs `vmhook: unexpected bytes ... not hooking` and returns. **That is the self-disable.**
  - Otherwise it allocates a page below the site (`alloc_near`, `vmhook.rs:91-101`).
  - It writes the trampoline there: save rax, rcx, rdx and r8-r11 plus xmm0-5, call `on_tick`, restore, run the 8 original bytes, then `jmp site+8`.
  - It then stores `E9 rel32 + 3x 90` over the 8 bytes with one atomic 8-byte store (`store_code`, `vmhook.rs:120-134`).
- `on_tick` (`gamethread.rs:18-39`) runs every time the hooked function is entered:
  - forces the first-person view if that toggle is on (`toggles::request_view(2)`);
  - runs `speed::game_frame` (stop time);
  - drains QUEUE, each job under `guard`.
- `call(f)` (`gamethread.rs:86-98`) queues a closure and blocks the caller for up to 5 s on a channel.
- `remove` (`gamethread.rs:72-83`) stores EXPECT back, sleeps 200 ms, waits for IN_FLIGHT = 0, then clears the queue.
- **What runs through it (`gamethread::call`)**:
  - raw engine calls: inventory transactions (`garage.rs:33-160, 582-660`), vehicle and prop factory, pin, physics (`spawn.rs` ~40 calls), outfits (`outfit.rs` 9 calls), SET_FLOAT_PARAM body shape (`shape.rs:243-300`), pose (`pose.rs:479`);
  - memory writes it wants ordered with the game: fast run (`toggles.rs:1369-1374`), wanted (`wanted.rs:41-93`), carry limits and weapon names (`weapons.rs:96-287`), wallet cap and cash (`wallet.rs:27, 171`), script bytecode (`mission.rs:135`), time stop (`speed.rs:197`).

### What 0x51f20f0 is (static analysis, `p1/gt1.py` to `gt7.py`)
- It is a frame "flush / sync" function (one .pdata entry, 0x51f20f0-0x51f2378):
  - it sets a byte flag (`mov byte [0x98f14c8], 1` at +0xd);
  - it runs five list-flush callees (0x338030, 0x51f3900, 0x3376b0, 0x51f33a0, 0x337640);
  - it walks an array of objects calling a virtual on each;
  - it clears the flag (+0xb0), then resets six lists.
- While that flag is 1, some entity handlers skip certain entity types:
  - 0x337120 and 0x51f28f0 test `bt 0x3032, [ent+0x30]`;
  - 0x95fbe1 skips a call.
  - So code run **inside** the flush sees different game behaviour.
- It has exactly three direct callers (rel32 xref scan; no absolute pointers in .rdata/.data):
  - 0x336879 in 0x336740, which first takes five global locks: `call 0x4b40` on 0x77d8f10 ... and releases them via 0x4d9dab0;
  - 0x9d9d15 in 0x9d9cc0, reached through a vtable (.rdata 0x655bdf0 -> thunk 0x9d9cb0);
  - 0x22a2374 in the 16-byte wrapper 0x22a2370.
- The wrapper 0x22a2370 is registered as a frame-pipeline callback by 0x229e540 (`lea r9` at 0x229e85f), next to sibling callbacks:
  - 0x22a22c0, which calls 0x33a790: the same five-lock begin;
  - 0x22a22d0, which calls 0x336db0.
- In every path the order is: 0x33a790 / the five locks, then 0x336db0, then 0x51f20f0.
- **Evidence that the script thread is not that thread.** Yoobe's own log records four times "the script thread (tid N) is NOT the game window's thread":
  - `%LOCALAPPDATA%\CNF-Larp-Community\mods\yoobe\loader.log` lines 69, 2138, 3933, 4237 (written by `mod_shop_win.cpp:169-194`).
- `INV_OP_INIT` itself reads thread-local state: `gs:[0x58] -> [+0x1448]` at 0x2eba6fa-0x2eba718 decides a byte of the op. So which thread runs a transaction changes what the game records.

### Can Yoobe avoid a new hook?
- **Pieces 2 and 4: yes.** They are reads, natives or the existing ScriptTasks.
- **Engine calls that change game state:**
  - inventory transactions, factory, CAM_REQUEST_VIEW, run multiplier, cash;
  - plus mod-shop install / rebuild, which today runs on the script thread (`mod-shop-map.md:182-186`).
  - Running these from the existing PLAYER_PED_ID hook is **not shown to be safe**:
    - that hook runs on whichever script thread enters first (`script_gate.cpp:57-68`), a worker thread, not WS's context;
    - it runs outside the frame flush and its locks.
  - WS deliberately keeps natives on the script thread and these calls on the game thread.
  - **Recommendation: no raw state-changing engine call from the script thread; add a game-thread hook.**
- The "native lock" is not a substitute. 0x4b40 / 0x4d9dab0 is a generic reentrant lock with 14,592 / 15,091 callers; PLAYER_PED_ID locks its own object 0xaad44e0.

### Candidate sites (none uses WS's 8 bytes 0x51f20f0-0x51f20f7)
Every site below is an `E8 rel32` that Yoobe would re-point to a stub with its existing `CallSiteHook` technique (`callsite_hook.h:79-129`):
- one atomic compare-and-swap of the aligned block holding the rel32;
- the stub jumps to whatever the call pointed at before, so it chains with WS in either load order.

The detour can be a plain C++ function, as `gate::Detour` is:
- the callees read no argument registers;
- the callers use neither rax nor flags after the call.

| Option | Site(s) | Signature (verified match count) | Field | Context | 
|---|---|---|---|---|
| **C (recommended)**: the three calls **into** WS's function | 0x336879, 0x9d9d15, 0x22a2374 | C1 `48 8D 05 ?? ?? ?? ?? 48 8D B4 24 18 01 00 00 48 89 06 E8 ?? ?? ?? ?? 48 89 F1 E8 ?? ?? ?? ?? E8 ?? ?? ?? ??` **1 match** (start 0x33685a); C2 `56 48 83 EC 30 8B 05 ?? ?? ?? ?? 48 85 C0 74 23 48 C1 E0 04 31 C9 48 8D 15 ?? ?? ?? ?? 45 31 C0 44 03 44 11 0C 48 83 C1 10 48 39 C8 75 F2 45 85 C0 75 06 48 83 C4 30 5E C3 48 8D 05 ?? ?? ?? ?? 48 8D 74 24 28 48 89 06 E8 ?? ?? ?? ?? 48 89 F1 E8 ?? ?? ?? ?? E8 ?? ?? ?? ??` **1 match** (0x9d9cc0); C3 `48 83 EC 28 E8 ?? ?? ?? ?? B0 01 48 83 C4 28 C3 48 83 EC 28 E8 ?? ?? ?? ?? B0 01 48 83 C4 28 C3 E9 ?? ?? ?? ?? CC CC CC CC CC CC CC CC CC CC CC 48 83 EC 28 31 C9` **1 match** (0x22a2370) | C1 +0x1f, C2 +0x55, C3 +0x4 | exactly where WS's trampoline runs: just before the function, flag 0, in all three paths |
| A: one call **inside** WS's function | 0x51f2109 (`call 0x51f3900`) | `53 48 83 EC 28 C6 05 ?? ?? ?? ?? 01 E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ??` **1 match**, start 0x51f20f8 (function + 8: it never reads WS's 8 bytes) | +0x11 | same thread and frame, but **inside the flush with the flag = 1** (different from WS) |
| B: entry of the sibling 0x336db0 | 0x336db0 (`56 48 83 EC 20 48 89 CE`, 3 whole instructions, 16-aligned) | `56 48 83 EC 20 48 89 CE E8 ?? ?? ?? ?? 48 89 F1 E8 ?? ?? ?? ?? 48 89 F1 E8 ?? ?? ?? ?? 48 89 F1 E8 ?? ?? ?? ?? 48 89 F1 E8 ?? ?? ?? ?? 48 89 F1 E8 ?? ?? ?? ?? 48 89 F1 48 83 C4 20 5E E9 ?? ?? ?? ?? CC CC CC CC CC CC CC CC CC CC CC CC CC CC 48 81 EC 88 00 00 00` **1 match** | +0 | runs just before WS's function in two paths; in the pipeline path it is another callback (0x22a22d0) |

- **Option C, what it takes:**
  - C1 is the only site whose rel32 fits one aligned qword.
  - C2 and C3 cross a qword boundary but each sits inside one 16-aligned block (0x9d9d10-1f, 0x22a2370-7f). They need a new `CasCode128` (`InterlockedCompareExchange128`) next to `CasCode64` (`code_patch.h:151`). Today `CallSiteHook` refuses a straddling rel32 (`callsite_hook.h:88-93`).
  - Each site is installed only if its E8 target equals the function found from A's body pattern (match - 8). Otherwise Yoobe logs `missed game_thread_site` and chains or skips, as `script_bridge.cpp:156-164` does.
- **Option A** is a single qword CAS with no new helper, but it runs mid-flush.
- **Option B** patches a function entry with the WS-style 8-byte jump and needs a register-saving trampoline.
- **Collisions with WS's other withheld sites:**
  - FOV_SITE, SPEED_SITE, TC_TASK, VEHICLE_FACTORY, PED_STATE_BIT_SET and GUN_SHOT_PLAYER_SPREAD are unknown, so a collision cannot be excluded 100%.
  - None of the old public WS sites is near these bytes: 0x51f20f0, TC_TASK 0x494c90, letterbox 0x3238f10, the pad sites 0x7a4339-0x7a4671, PLAYER_PED_ID 0x4504480, SKEL_POSE 0x4da5740 and INV_SUBMIT_TXN 0xdaaba0.
- **Confidence:**
  - **High** that the C sites are WS's exact game-thread context: the instruction that enters WS's hooked function, in all three callers.
  - **Medium-low** that this context is safe for every engine call. We inherit WS's choice; we have not proved it.
  - **Not proved** that it is "the main thread", or how many times it runs per frame (three callers).
  - Before any feature uses it, a log-only probe (tid, calls per second, which caller) must run in game.

### Design for Yoobe
- `core/game_thread.{h,cpp}`:
  - a `GameQueue` (like `NativeQueue`, `native_queue.h:200-227`) with in-flight, open and busy flags;
  - `RunOnGameThread(fn, timeout)` returning `std::optional<R>` through a promise, 5 s like WS. The tick never waits;
  - jobs must be short and must not call natives: `Invoke` already refuses outside `InScriptPump`.
- Detour: `GameDetour()` with the gate pattern: tick, then call `previous`. It is registered in `HookRegistry` as "game thread".
- Remove: `CallSiteHook::Remove` restores the call, or leaves the stub as a pass-through; then wait for in-flight = 0, then clear the queue (as `script_bridge.cpp:86-105`).
- Signatures go in `addresses.cpp` as `kGameThreadBody` (A's pattern; fn = match - 8) plus `kGameThreadCaller1..3`, with a `tools/game_thread_sigs.py` checker in the soft_swap_sigs style.

---

## 2. Entity pools and handles

### What WS does
**Ped lookup** (`game.rs:122-160`):
- `[LOCAL_PLAYER]`, then the u32 at +LOCAL_PLAYER_PED_HANDLE (withheld; its own error text says +0x9c);
- idx = h & 0x1ffff;
- pool = `[ENTITY_TYPE_POOLS + 3*8]`, falling back to `[PED_POOL]`;
- occupied iff `flags[idx] & occ == occ`; type byte == 3.

**Walks:**
- ESP (`esp.rs:122-145`), peds (`people.rs:180-195`), vehicles (`spawn.rs:1944-1967`), objects (OBJECT_POOL = 4, `esp.rs:627`).

**Handle:**
- `handle_of` (`scriptthread.rs:275-284`) calls ENTITY_TO_SCRIPT_HANDLE(entity, out u64[2], 2) after a vtable check (VTABLE_TYPE_CHECK, withheld).
- Handle -> pointer: walk a pool and compare handle_of (`outfit.rs:819`, `people.rs:644`).
- Entity id -> pointer: ENTITY_FROM_ID (`shape.rs:12-13, 239-243`).

**Struct offsets:**
- Pool header (`public.tsv:177-181`, `game.rs:139-147`): +0 storage, +0x8 element size u32, +0xc capacity u32, +0x10 live count (POOL_LIVE withheld; logged as "+0x10" at `game.rs:173`), +0x28 flags pointer, +0x30 occupied mask u32.
- Flags are u32, stride 4 (POOL_FLAG_SIZE is withheld, but `spawn.rs:1949` uses `i*4`). Generation = flag & 0x07fe0000.
- Entity (`public.tsv:146-160`): +0x20 archetype (+0x60 model key), +0x30 type byte (2 vehicle, 3 ped, 4 object), +0x40 matrix, +0x50 forward, +0x70 position (cell-relative; ENTITY_CELL withheld), +0x9c u32 entity id.
- Entity id (from the game code): idx = bits 0-16; type = bits 17-21 (`bextr 0x511` in ENTITY_FROM_ID at 0x4d9fa6c); generation above.
- ENTITY_POOL_RECORDS has records of 0x238 bytes: `imul r8, rax, 0x238` at 0x4d9fa71.

### What Yoobe already has (verified today with `tools/mod_shop_sigs.py` and `tools/soft_swap_sigs.py`, all "ok")
- `entity_pools` = ENTITY_TYPE_POOLS:
  - `kModShopEntityPools`, **1 match**, load at 0x2989 -> 0xabbe7c0 (`addresses.cpp:121-127`, `addresses.h:49`).
- `entity_handle` = ENTITY_TO_SCRIPT_HANDLE:
  - `kModShopEntityHandle`, **1 match** at 0x2a6520 (`addresses.cpp:108-110`).
- `local_player` = LOCAL_PLAYER:
  - `kSoftSwapLocalPlayer`, **1 match** at 0x28bf990, load at 0x28bf9af -> 0xab56e38 (`addresses.cpp:64-67`).
- The vehicle-pool walk and handle -> pointer search (`mod_shop.cpp:516-556`, `IsLive` / `VehicleOf`) and a guarded `HandleOf` (`mod_shop_win.cpp:117-121`).
- **The parity row "Entity pools + entity -> handle: missing" (`worldsmith-parity.md:328`) is out of date: it is mostly "have".**

### New signatures (built on our image, counts verified)
| WS name (public.tsv line) | RVA | Pattern | Field | Matches |
|---|---|---|---|---|
| ENTITY_FROM_ID (:31) | 0x4d9fa40 | `48 83 EC 28 E8 ?? ?? ?? ?? 48 85 C0 74 09 48 8B 40 30 48 83 C4 28 C3 31 C0 EB F7 CC CC CC CC CC B8 11 05 00 00` (wrapper + start of its callee) | match + 0 | **1** |
| PED_POOL (:87), optional fallback | 0xabb6918 | `56 48 83 EC 20 8B 51 0C 48 81 FA FF FF 01 00 74 57 48 8B 05 ?? ?? ?? ??` (function 0x3c7c30) | load at +0x11, `mov rax,[rip+d]`, len 7, disp at +3 | **1** |
| ENTITY_POOL_RECORDS (:32), optional | 0xabbf3b0 | `48 8D 0D ?? ?? ?? ?? BF 08 00 00 00 45 31 F6 48 01 CD 81 E6 FF FF 01 00` (in 0x33a790) | load at +0, lea, len 7, disp at +3 | **1** |

ENTITY_FROM_ID's 8-byte code check (`48 83 ec 28 e8 17 00 00`, `shape.rs:13`) equals INVENTORY_GET_CODE: neither is unique on its own, hence the longer patterns.

### Natives instead?
- The NativeDB (`tools/nativedb.py`) has no GET_*_POOL native.
- Trusted ("corroborated") neighbours:
  - GET_PED_NEARBY_PEDS 0x8173B594DC070A03 (argc 4);
  - GET_PED_NEARBY_VEHICLES 0x05DEF27D30079634 (argc 3);
  - GET_CLOSEST_VEHICLE 0xC9BAE7E4AD0BA2FC (argc 5);
  - GET_CLOSEST_PED 0x58807E9B3CC54789 (argc 10);
  - _GET_NUM_FREE_SLOTS_IN_PED_POOL 0x356EA71DCEC88712.
- Yoobe has already rejected these for the same rows (`world.cpp:110-114, 127-131`; `teleport.cpp:173-178`; `misc.cpp:114-127`):
  - the array layout has no source on this build;
  - there is no type filter;
  - they are not verified-high.
- **Use natives where they need no pointer:**
  - positions via GET_ENTITY_COORDS on the handle (this avoids the withheld ENTITY_CELL);
  - model via GET_ENTITY_MODEL.
- **Use pools only to enumerate** (pointers -> handles).

### Design
- `core/entity_pools.{h,cpp}`:
  - factor `IsLive` / `VehicleOf` out of `mod_shop.cpp` into `Pool(kind)` for 2, 3 and 4;
  - `ForEach(kind, fn(ptr))`, `IsLive(ptr)`, `HandleOf(ptr)`, `FromHandle(kind, h)` (cached walk), and `FromId(u32)` via ENTITY_FROM_ID.
- Reads are fault-safe (ReadProcessMemory) from any thread; slots are re-checked (occupied + generation) before use.

### Writes and patches
- None. Only reads, plus ENTITY_TO_SCRIPT_HANDLE / ENTITY_FROM_ID, which only write to Yoobe's own out-buffer.

---

## 3. Inventory transactions

### What WS does
**add_one** (`garage.rs:49-77`, always inside `gamethread::call`, `garage.rs:33, 44`):
- `inv = INVENTORY_GET(entity_id)`;
- `txn = INV_BEGIN_TXN(inv, reason, 0, 0)` (0 = refused);
- `INV_OP_INIT(&op, item hash, count, &parent GUID[2], slot, 0, reason, &zero[2], 0, 1)` into a 16-aligned stack buffer of INV_ADD_OP_SIZE (withheld);
- `ok = INV_TXN_ADD(txn, &op, 0)`;
- `INV_OP_DROP(&op)`;
- `INV_SUBMIT_TXN(inv, &out, &txn)`.

**Remove** (`garage.rs:84-118`): the same, with a 0x40-byte op and `INV_TXN_REMOVE`. Fields:
- tag (REMOVE_OP_TAG withheld; WS passes 0);
- reason +0x10, GUID +0x18, count +0x28, hash +0x30 (`public.tsv:185-189`).

**Cash** (`spawn.rs:1694-1708`):
- `INV_ADD_ITEMS_CHECKED([inv+0x190+8], &txn, CASH 0x7C407083, amount, 0xBC9403C8, &flag)`;
- success iff txn != `[INV_NO_TXN]`.

**Balances**: MONEY_CASH_NOW / MONEY_BANK_NOW (`wallet.rs:167-171`).

**Lookups**:
- ITEM_DEF(`[ITEM_DB]`, hash) (`wallet.rs:24-36`);
- the items walk (`garage.rs:120-160`) needs ITEM_PARENT, ITEM_SLOT and ITEM_COUNT (all withheld).

**Users:** Own all outfits (`owned.rs:98-117`), Make mine / copy / remove car (`garage.rs`), Give cash / Fill bank / Lock cash (`spawn.rs`, `wallet.rs`). **The vest does not use transactions:** it is natives plus a script task (`character.rs:246-254`, parity row 69).

### Signatures (built on our image; all **1 match**; target = match + field)
| Name (public.tsv line) | RVA | Pattern | Field |
|---|---|---|---|
| INVENTORY_GET (:43) | 0x50ab0d0 | `48 83 EC 28 E8 ?? ?? ?? ?? 48 85 C0 74 09 48 8B 40 18 48 83 C4 28 C3 31 C0 EB F7 CC CC CC CC CC 89 C8 25 00 00 3E 00 3D 00 00 06 00 75 3A 81 E1 FF FF 01 00 0F AF 0D ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 83 C1 26 0F B7 04 48 48 3D FF FF 00 00 74 17 48 8B 0D ?? ?? ?? ?? 48 0F AF 81 68 02 00 00 48 03 81 60 02 00 00 C3 31 C0 C3 CC CC CC CC CC 56` (wrapper + its ped-component callee) | +0 |
| INV_BEGIN_TXN (:45) | 0x2ec2410 | `48 83 EC 28 89 D0 48 8D 54 24 27 44 88 02 41 89 C0 E8 ?? ?? ?? ?? 90 48 83 C4 28` | +0 |
| INV_OP_INIT (:48) | 0x2eba520 | `41 57 41 56 56 57 55 53 48 81 EC 48 01 00 00 44 8B 94 24 B0 01 00 00 48 89 CE` | +0 |
| INV_TXN_ADD (:50) | 0x15a4f20 | `41 56 56 57 53 48 81 EC 18 02 00 00 48 8D 5C 24 30 48 89 CE 48 8D 7C 24 2F` | +0 |
| INV_OP_DROP (:47) | 0xbfe920 | `41 57 41 56 56 57 53 48 83 EC 20 48 8D 05 ?? ?? ?? ?? 48 89 CE 48 89 01 31 C0` | +0 |
| INV_SUBMIT_TXN (:49) | 0xdaaba0 | `89 D6 49 8B 10 48 8D 1D ?? ?? ?? ?? 48 85 D2 74 1F` (starts at entry **+8**: WS hooks the first 7 bytes, `events.rs:16`, installed at start-up via `wallet::install`, `lib.rs:210`) | **-8** |
| INV_TXN_REMOVE (:51) | 0x1d82990 | `41 56 56 57 53 48 83 EC 68 48 8D 44 24 2F 48 89 CE 44 88 00 4C 8D 44 24 30` | +0 |
| INV_ADD_ITEMS_CHECKED (:44) | 0x11fc930 (no .pdata record; preceded by CC padding) | `4D 85 C9 0F 8F ?? ?? ?? ?? 8B 05 ?? ?? ?? ?? 89 02 C3 CC CC CC CC CC CC` | +0 |
| INV_NO_TXN (:46) | 0xab3cd80 | derived from the same pattern: `mov eax,[rip+d]` at +9, len 6, disp at +2 -> 0xab3cd80 (verified). Separate pattern if wanted: `8B 35 ?? ?? ?? ?? 89 F0 48 83 C4 68 5B 5F 5E 41 5E C3 CC CC CC CC CC CC` (load at +0, len 6, disp at +2) | |
| ITEM_DEF (:53) | 0xb1ed80 | `56 57 48 83 EC 28 89 D6 48 89 CF E8 ?? ?? ?? ?? 84 C0 74 13 89 F1 E8 ?? ?? ?? ??` | +0 |
| ITEM_DB (:52) | 0xabb75a0 | `4C 8B 3D ?? ?? ?? ?? 44 89 E8 44 39 ED 74 2E FF C5 89 E8 44 39 E8 73 1C` (in 0xd351f0) | load at +0, `mov r15,[rip+d]`, len 7, disp at +3 |
| MONEY_CASH_NOW (:634) | 0xb7c9e0 | `48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 85 C0 74 17 8B 88 9C 00 00 00 E8 ?? ?? ?? ?? 48 89 C1 48 83 C4 28 E9 ?? ?? ?? ?? 31 C0 EB F0 CC CC CC CC CC 48 85 C9 74 10 BA 83 70 40 7C 41 B8 61 DE F2 96` | +0 |
| MONEY_BANK_NOW (:635) | 0xb7c910 | `48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 85 C0 74 17 8B 88 9C 00 00 00 E8 ?? ?? ?? ?? 48 89 C1 48 83 C4 28 E9 ?? ?? ?? ?? 31 C0 EB F0 CC CC CC CC CC 56` | +0 |

- The public 8-byte checks match our bytes: INV_SUBMIT_TXN `56 57 53 48 83 ec 20 48` and INVENTORY_GET `48 83 ec 28 e8 17 00 00`.
- INV_SUBMIT_TXN's pattern is the shortest (17 bytes). It is unique today, but the least robust.

### Op size
- INV_ADD_OP_SIZE is withheld (`private.tsv:135`).
- INV_OP_INIT writes the op directly up to +0x1e7 (`mov byte [rsi+0x1e7],0` at 0x2eba728) and inits a sub-object at +0x1c0.
- Design: a 16-aligned buffer of 0x400 bytes. An oversized buffer is harmless because INV_OP_INIT / INV_OP_DROP touch only the op's own fields, so no value is guessed.

### What each call writes into game memory
| Call | Writes |
|---|---|
| INVENTORY_GET, ITEM_DEF, MONEY_*_NOW | nothing (lookups) |
| INV_BEGIN_TXN | creates a pending transaction in the entity's inventory |
| INV_OP_INIT / INV_OP_DROP | only Yoobe's stack buffer (the op's vtable, fields, inline lists; drop frees what init allocated) |
| INV_TXN_ADD / INV_TXN_REMOVE | copies the op into the game's transaction |
| INV_SUBMIT_TXN | commits: the game creates or removes items in the player's inventory (saved with the game = **saved progress**) and fires its listeners, WS's InventoryChanged hook included |
| INV_ADD_ITEMS_CHECKED | adds a cash stack to the wallet (saved progress) |

**Undo:**
- created items can be removed with a remove transaction by GUID (WS REASON_REMOVE 0x3B8F078A);
- removed items can only be re-created;
- nothing is automatic.

**Still needed before any row can use this** (our own RE, withheld in WS):
- ITEM_PARENT, ITEM_SLOT, ITEM_COUNT (the items walk, `private.tsv:142, 158, 163`);
- for Make mine: ~20 ITEM_VEH_* offsets.

---

## 4. Affine jobs (`call_in`)

**WS:**
- `call_in(thread, want, wait, f)` (`scriptthread.rs:134-151`) queues `(thread, want, job)` in AFFINE.
- `run_affine` (`:117-132`), on **every** script thread's tick, asks GET_ID_OF_THIS_THREAD 0x9410969FAAADA3CB. It runs the jobs whose thread equals that id, or, for thread 0, those whose `want()` is true (always `scriptspawn::owns(type)`: OUTFIT_TASK, PED_TASK, EVENT_TYPE ...).
- The caller blocks for up to 5 s and gets `(result, thread id)`.
- Ordinary jobs run only on one "elected" thread (`:153-167`).

**Yoobe already has this:**
- `ScriptTasks::OnThread(thread, fn, missed)` (`script_task.cpp:386`);
- `OnOwner(type, fn, missed)` (`:411`, via `TaskTypeToken`);
- `After(ms, fn)` (`:436`);
- declared at `script_task.h:163-167`; used by `bodyguard.cpp:184`, `player_model.cpp:74, 96`, `spooner.cpp:170`.
- They requeue themselves each Pump until the right thread ticks, with a deadline and a `missed` callback. That is non-blocking, which is better than WS's 5 s wait.

**Gap:**
- Yoobe has no elected thread: plain `Enqueue` jobs run on whichever script thread ticks first (`script_gate.cpp:57-68`). Anything that must stay on one thread must use OnThread.
- Skip checkpoint (parity row 270) = `OnOwner(0xB73A81DDDB2C9477, SUBMIT_SCRIPT_EVENT ...)`, buildable now.

**Writes and patches:** none. **Change the parity row (`worldsmith-parity.md:325`) to "have".**

---

## Game-memory writes and code patches to approve (phase 1)

| # | Piece | What | Where | When | Undo | Risk |
|---|---|---|---|---|---|---|
| P1 | 1 | **Code patch:** re-point the rel32 of three `E8` calls to Yoobe stubs (option C), each compare-and-swapped against the bytes read just before (8-byte CAS for 0x336879; new 16-byte CAS for 0x9d9d15, 0x22a2374) | .text 0x33687a-7d, 0x9d9d16-19, 0x22a2375-78; stub pages from AllocNear (RW, then sealed RX) | core start, after the four signatures resolve and each E8 targets the function found by the body pattern | `CallSiteHook::Remove`: CAS back if still ours, else leave the stub as a pass-through; wait for in-flight = 0; stub pages never freed | context not yet proved in game; jobs block a frame; a probe run is needed first. Fallback A = one 8-byte CAS at 0x51f2109 (runs mid-flush) |
| W1 | 1 | memory: stub pages (our allocation, not game data) | near each site | install | kept as pass-through after unload | none to game data |
| W2 | 3 | **game-state change through the game's own functions:** inventory transactions (create / remove item, add cash) | player's inventory (saved progress) | only on a user action, run as a game-thread job | inverse transaction; no automatic undo; persists in saves | Q4 (saved progress) is still open; a wrong op could corrupt the inventory; WS's InventoryChanged hook fires (its Lock cash may react) |
| - | 2 | none (reads; the out-buffers of two lookup calls) | - | - | - | stale pointer: re-check slot and generation |
| - | 4 | none | - | - | - | - |

---

## Coexistence (either load order)

**WS patches, and how they relate to ours:**

| WS patch | Bytes | Relation to Yoobe |
|---|---|---|
| Game-thread hook | 0x51f20f0-f7 (8 bytes; from the old public source) | none of ours touch these bytes |
| PLAYER_PED_ID entry | 0x4504480-87 | Yoobe stays at +0x1a, unchanged |
| INV_SUBMIT_TXN | 0xdaaba0-a7 | Yoobe never patches it; its signature skips these 8 bytes |
| Pad sites | 17 E8s at 0x7a4339-0x7a4671 | Yoobe's existing pad gate, unchanged |
| Old letterbox | 0x3238f10 | not in the current WS code |
| TC_TASK | old 0x494c90 | not touched by us |

- **Yoobe first:**
  - WS reads its 8 bytes, which are still original, and installs.
  - Its trampoline then runs after our caller-side stub and before the body.
  - Both queues run on the same thread, sequentially.
- **WS first:**
  - our signatures never cover its patched bytes;
  - the call sites still target 0x51f20f0 (the patched entry), so `previous` = 0x51f20f0 and we chain into WS's trampoline.
- **Unload / hot reload:**
  - Yoobe restores only bytes it wrote. If WS re-points them later, Yoobe leaves its stub as a pass-through (`callsite_hook.h:107-116`).
- **Residual risk:**
  - WS's withheld FOV_SITE, SPEED_SITE, VEHICLE_FACTORY, PED_STATE_BIT_SET, GUN_SHOT_PLAYER_SPREAD and BODY_NODE_EVAL are unknown. A collision would show up as a failed CAS or a wrong target, which we already treat as "missed".

---

## Recommendation

**Build in phase 1:**
1. NOTICE copy and Credits row.
2. `entity_pools` core module: factor the mod-shop walk; add ENTITY_FROM_ID (1 match). Read-only, needs no write approval.
3. Game-thread hook, option C (or A if one patch is preferred), shipped first as a **log-only probe**: tid, calls/s, which caller. Open the queue only after the probe is confirmed in game.
4. Inventory transaction wrappers with the signatures above, plus `tools/inventory_sigs.py`. Keep every row that uses them greyed until ITEM_PARENT / SLOT / COUNT are found and Q4 is answered.
5. Mark affine jobs and pools as "have" in the parity doc.

**Defer:**
- rows that need other withheld RE: CAM_REQUEST_VIEW (first person), RUN_MULTIPLIER (fast run), CARRY_*, ITEM_VEH_* (Make mine), SPEED_SITE;
- the INV_SUBMIT event hook (Lock cash);
- moving the mod shop onto the game thread, until the probe passes.

**Open risks:**
- the game-thread context is unproved in game;
- saved-progress writes (Q4);
- three caller sites, one 16-byte CAS helper;
- the short INV_SUBMIT_TXN pattern;
- WS's InventoryChanged fires on our submits.

**Unlocked rows (`docs/worldsmith-parity.md` line):**

| Piece | Rows |
|---|---|
| Piece 1 | First person 281, Fast run 70, Carry every weapon 92, Pick a weapon names 86, Body shape 118, Give cash 296, Fill bank 297, Lock cash 300, plus every piece-3 row; each still needs its own withheld RE where noted |
| Piece 2 | Play as nearest 110, Copy nearest 111, Get into nearest vehicle 148, Bring nearest vehicle 149, ESP 207, Spawn copy of nearest 238, NPCs near me 241, Recruit nearest 245 |
| Piece 3 | Own all outfits 123, Make mine 174, Copy owned car 176, Remove owned car 177, Give cash 296, Fill bank 297, Lock cash 300 |
| Piece 4 | Skip checkpoint 270 (already buildable) |
