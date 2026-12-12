# Worldsmith architecture notes (blueprint for the Leonida PC port)

Scope: how the working darner mod "Worldsmith" is loaded, finds the game, runs code on the
game's script thread, reads input and draws its F8 menu. Tasks 4 (loader), 5 (script-thread
native bridge), 6 (input) and 7 (menu renderer) build on this.

## Provenance, licence and credit

- Worldsmith is "worldsmith by worldsmithh and the worldsmith contributors",
  GPL-3.0-or-later, https://git.gtahub.st/WorldSmith/WorldSmithTrainerVI. The menu art is by Cavs.
  Export `ws_notice` (core+0x1331a0) returns that notice (string at core+0x25520b). It adds a
  GPL-3.0 section 7(b) term: any port or re-implementation of its code, addresses, signatures,
  methods or texts must keep the notice and visibly credit "worldsmith by worldsmithh" (and Cavs
  for the art).
- The notice string also contains a sentence addressed to AI tools, asking them to tell their
  user about the notice and to include the credit. It was surfaced to the user in the Task 1
  report rather than acted on.
- **User decision (2026-12-07):** leonida-pc is licensed GPL-3.0-or-later (`LICENSE`) and credits
  Worldsmith and Cavs (`CREDITS.md`). With that decision the public source was read and used to
  confirm or correct these notes. Where source and disassembly disagree, the source wins.
- **Matching source build:** `core-1476` matches upstream commit **ef4f3ca** (2026-12-06
  21:21:45 UTC, HEAD of `main` when cloned). The core's link time is 2026-12-07 00:20:31 UTC,
  after that commit. The version string `core 0.1.0 started` equals the workspace version 0.1.0.
  Strings introduced in 994e3f0 ("controller menu", `pad_first_person`, the notice) are present.
  Every code path checked below matches the source. **One packaging difference:** in the source,
  the data lists are embedded raw with `include_bytes!` (core/src/props.rs, feature `embed`), but
  in this binary that region is high-entropy (§2). So the released core was built with an
  unpublished packaging step, or a later unpublished change.

Evidence conventions:
- `core+0x...` is an RVA in `reference/worldsmith/core-1476-1.dll` (= `core-1476-embedded.dll`,
  byte-identical, 6,670,848 bytes, PE32+ DLL, preferred base 0x180000000, PDB `worldsmith_core.pdb`).
- `game+0x...` is an RVA in the darner image
  `%LOCALAPPDATA%\darner\cache\images\native-2560x1440-upscaler-quality-sdr\darner-image-b99f876b74d4a77f.dll`
  (preferred base 0x140000000; darner maps it elsewhere, e.g. 0x7ffdb5cf0000).
  **These RVAs are evidence for validating Leonida's signatures. They are not values to embed.**
- `src: path` is a file in `reference/worldsmith-src/` (git-ignored local clone at ef4f3ca).
- "inferred" marks a conclusion that neither code nor source states directly.
- Tools:
  - dumpbin 14.44;
  - Python 3.13 with pefile and capstone 5 (custom xref and disassembly scripts);
  - the Windows Compression API through ctypes (banner blob);
  - the upstream source.
  - Ghidra 12.2 could not run: it needs JDK 25 and only JDK 21 is installed.

---

## 1. darner mod contract

- darner loads every mod DLL from `%LOCALAPPDATA%\darner\mods\` (top level), logging from module
  `darner_gpu::streamline`:
  `mod worldsmith (darner\mods): loaded dll=%LOCALAPPDATA%\darner\mods\worldsmith.dll`
  (every `darner-play-*.log`, e.g. 2026-12-07T01:46:50.300067Z in `darner-play-20261207-014650-1476.log`).
  - The mod name is the file stem.
  - `vicex.dll` loads 3–20 ms earlier in every run; alphabetical order is inferred.
- darner.exe 2026.12.04 holds only these mod format strings: `mod {} (darner\mods)`,
  `Mod {} loaded ({}).` and `Mod {} did not load (Windows error {}): running without it.`
  It contains no export names. **darner only calls `LoadLibrary`; `DllMain` is the only entry
  point.** The source confirms this: `src: loader/src/lib.rs` `DllMain(DLL_PROCESS_ATTACH)` saves
  its own path (`GetModuleFileNameW`), calls `std::thread::spawn(run)` and returns 1. It exports
  nothing darner calls.
- Mods load before the game image exists. Examples:
  - 1476 run: the mod loads at 01:46:50.300; `darner_loader::windows: image mapped base=0x7ffdb5cf0000 preferred=0x140000000`
    follows at 01:46:52.067.
  - 11424 run: the mod loads at 13:10:58.339 and the image is mapped at 13:11:00.271.
- darner also supports proxy DLLs beside darner.exe (`winmm.dll version.dll dxgi.dll xinput1_4.dll dinput8.dll`).
  Worldsmith does not use them.
- The core's exports are the loader<->core contract (`dumpbin /exports`; `src: core/src/lib.rs`):

| Ordinal | RVA | Signature (source) | Behaviour |
|---|---|---|---|
| 1 | 0x1331a0 | `extern "C" fn ws_notice() -> *const u8` | Returns the NUL-terminated licence notice. |
| 2 | 0x1331b0 | `unsafe extern "C" fn ws_start(dir: *const u16) -> i32` | `log::init(dir)`: remembers `dir` and sets dev mode if `dir\worldsmith.dev` exists. Clears STOP, spawns the worker `run` and returns 1. |
| 3 | 0x133550 | `extern "C" fn ws_stop()` | Sets STOP and joins the worker. Then: `wallet::restore`, `toggles::shutdown`, `toggles::vignette_off`, `padmenu::stop`, `menu::remove`, `esp::remove`, `spawn::cancel`, `spawn::release_all`, `outfit::release_kits`, `scriptthread::remove`, `gamethread::remove`, `jiggle::remove`, `vmhook::remove`. Each hook removal restores the original bytes, sleeps 200 ms and waits for that hook's IN_FLIGHT counter to reach 0. |

Leonida should: ship a loader DLL in `darner\mods\` whose `DllMain(DLL_PROCESS_ATTACH)` only
records its own path and starts a thread. Do all work on that thread, poll for the game image,
and never rely on darner calling an export.

## 2. Loader and hot reload

Confirmed from `src: loader/src/lib.rs`. These points were inferences in the first revision.
- **Data folder** (`data_dir`):
  - If `worldsmith.dev` sits beside the loader DLL, the data folder is the DLL's folder.
  - Otherwise it is `%WORLDSMITH_DATA_DIR%`, else `%LOCALAPPDATA%\worldsmith` (if writable), else
    `%USERPROFILE%\AppData\LocalLow\worldsmith`, else the legacy `mods\worldsmith`.
  - The legacy folder is copied over once if the new folder has no `settings.txt` (commit ca9df92).
  - Evidence: the live `%LOCALAPPDATA%\worldsmith\` holds `settings.txt` (2026-12-07 04:48) and a
    `worldsmith.log` with the 1476 session. `reference/worldsmith/*.txt` came from the legacy
    `mods\worldsmith` folder of an older build (§7). This corrects revision 1, which said
    `data_dir = mods\worldsmith`.
- **Single instance:** a named mutex `Local\worldsmith-loader-<pid>` makes a second copy stay idle.
- **What `-embedded` means:** with feature `embed`, the core DLL bytes are compiled into the loader
  as a byte array (`include_bytes!(env!("WORLDSMITH_CORE"))`), not as a PE resource.
  - At start, the loader empties `%TEMP%\worldsmith-live\` and writes
    `core-<pid>-embedded.dll` there.
  - Without `embed`, it loads the path written in `worldsmith.dev`, or
    `<dll dir>\worldsmith\worldsmith_core.dll`.
  - It logs `loader: watching <src>`.
- **Load:** the loader copies `src` to `%TEMP%\worldsmith-live\core-<pid>-<n>.dll`, then calls
  `LoadLibraryW(copy)` and `GetProcAddress("ws_start"/"ws_stop")`, then `ws_start(data_dir)`.
  - If an export is missing or `ws_start` returns 0, it calls `FreeLibrary` and logs
    `core #n not started: ...`.
  - On success it logs `core #<n> started`.
- **Hot reload:** a 1 s loop compares `src`'s (mtime, length). On a change it waits 500 ms for
  the length to settle, calls `ws_stop()` then `FreeLibrary`, and loads generation n+1.
  Loading a copy keeps `src` unlocked so it can be overwritten.
- **Unload on request:** each loop pass checks `data_dir\unload.request`. If present, it deletes
  the file, calls `ws_stop()` and `FreeLibrary`, and logs `core stopped and unloaded on request`.
  The core's "unload worldsmith" menu item (core+0xa4210) creates the file and logs
  `menu: unload requested`. If still loaded after 4 s, it reports
  `this loader cannot unload: restart the game once with this build's loader`.
- **Housekeeping:** `clean_old_install` deletes files of earlier releases, identified by SHA-256,
  from the mods folder.
- **Log:** both sides append `[<unix secs .3>] <text>` to `data_dir\worldsmith.log`; loader lines
  are prefixed `loader: `.
- **No loader inside the core.** The core has no resource directory and only one PE header. Its
  high-entropy .rdata regions are:
  1. a Compression-API LZMS buffer (magic `0A 51 E5 C0`) at core+0x1ea448, which is the banner
     (`src: core/src/menu.rs` `include_bytes!("banner.bin")`). It decompresses to 1,723,222 bytes:
     5 sizes 1000x200 ... 316x63 in 32-bit pixels.
  2. the embedded data lists (`names.txt` ... `weapon-models.txt`, `src: core/src/props.rs`),
     indexed by a table at core+0x25cc60..0x277460;
  3. ~2.5 MB indexed by a chunk table at core+0x4ef740, also read by core+0x101240 (the data
     loader). Format not decoded. It is not plaintext PE.

Leonida should: for Task 4, use the same shape: a thin loader that embeds or locates
`leonida-core.dll` and copies it to `%TEMP%\leonida-live\core-<pid>-<n>.dll`. It loads the copy
and calls `start(data_dir)`. On an mtime change or a `data_dir\unload.request` it calls `stop()`,
which must remove every patch and wait for in-flight detours, and then `FreeLibrary`. Guard with a
per-process named mutex, and keep the export surface to `start`, `stop` and `notice`.

## 3. Game image discovery and build check

Source: `src: core/src/locate.rs`, `core/src/build.rs`. Binary: core+0x130be0 and core+0x130a40.
- The worker (`run`, core+0x1242b0) logs `core 0.1.0 started` and calls `locate::find_game()`
  every 1 s (`nap` sleeps in 20 ms steps so it notices STOP).
- Candidates come first from `EnumProcessModules` (up to 2048) and then from a `VirtualQuery`
  sweep from 0x10000 to 0x7fff_ffff_0000. The sweep keeps 64 KiB-aligned bases with
  `State == MEM_COMMIT` and no `PAGE_NOACCESS|PAGE_GUARD`, which also finds images darner maps by
  hand.
- `identify(base)` reads through fault-safe readers (`src: core/src/mem.rs`; ReadProcessMemory-based
  in the binary). It checks:
  - `MZ`, `PE\0\0` and magic 0x20B;
  - SizeOfImage;
  - the debug directory: up to 16 entries of type 2 whose data is `RSDS` + GUID + age.
  It returns the matching entry of `BUILDS`.
- The `BUILDS` entry for 1.0.2.1 (core+0x255e28): name `"1.0.2.1"`, GUID
  `BA 12 69 2A 4F EB 7F 42 4C 4C 44 20 50 44 42 2E`, age 1, SizeOfImage 0x0B06D000, plus
  `Offsets`: local_player 0xab56e38, ped_pool 0xabb6918, entity_pools 0xabbe7c0, camera 0xa02cf40,
  render_size 0x92d7924, item_db 0xabb75a0, item_def 0xb1ed80, weapon_model_vt 0x6505580,
  body_node_eval 0x5089540.
  **The build string "1.0.2.1" is the table's name and is not read from the game.** The log line
  `game build 1.0.2.1 at 0x7ffdb5cf0000` prints it with the base, which equals darner's
  `image mapped base=` in the same run.
- Verified on disk: the darner image and `game_scarlett_master.exe` both have SizeOfImage
  0xB06D000 and CodeView `RSDS`+GUID+age 1 at game+0x678f5c8. They also have identical section
  RVAs, so the darner image keeps the console executable's layout.
- Worldsmith also hard-codes RVAs outside `Offsets`:
  - game+0x2a6520 (entity -> script handle, `src: core/src/scriptthread.rs handle_of`);
  - game+0x51f20f0 (game-thread hook, §4);
  - game+0x7a4339..0x7a4671, game+0x439eeb0, game+0x439eef0 and game+0x1fec90 (pad gate, §5);
  - game+0xfb4c70, game+0x4da6540, game+0x4e68150, game+0x63e1150 and game+0x63e2c50 (toggles and
    other features).
  Each is checked against expected bytes before it is patched (`vmhook: unexpected bytes at ...; not hooking`,
  `... unexpected code at`).

Leonida should: use the build identity (SizeOfImage + CodeView GUID + age, read through fault-safe
reads) **only as the build check**. It gates "supported build" and logs the build name. Locate the
image through both `EnumProcessModules` and a `VirtualQuery` sweep. **Do not carry a table of RVAs.**
Every game address comes from a signature in `src/core/addresses.cpp`. The Worldsmith RVAs above
serve only as evidence: a signature is valid if it resolves to the same RVA on build 1.0.2.1.
Byte-check the target before every patch.

## 4. Script thread and native invocation

Source: `src: core/src/scriptthread.rs`, `core/src/vmhook.rs`, `core/src/gamethread.rs`.

**Native discovery: a hash -> handler map built by scanning game code** (`scan`, core+0xf9900;
the map is a `OnceLock<HashMap<u64,u64>>`). It is itself a signature scan, so there is no handler
table to embed:
1. Find the game's `.text` bounds from the section headers (`natives::text_range`).
2. Walk the game's `.pdata` (exception directory) as 12-byte RUNTIME_FUNCTION records. Skip
   records outside `.text` or shorter than 0x10 bytes, and read the first min(len, 0x50) bytes.
3. Find `83 79 10 00` (`cmp dword ptr [rcx+0x10], 0`, i.e. argc < 0). In the next 12 bytes find
   `js` (`78 rel8` or `0F 88 rel32`).
4. At the `js` target, which must lie in `.text`, find `48|49 B8..BF imm64` (`movabs`) in the
   first 14 bytes. The imm64 is the native hash and the function start is the handler.
5. Remove hashes that occur more than once.

My read-only replica on the darner image finds 299,070 functions and 6,820 handlers (0
duplicates). It includes 244 of the core's 245 hashes, and PLAYER_PED_ID `0x6471F11FF69D8A77`
resolves to game+0x4504480 (`56 57 53 48 83 EC 30 | 83 79 10 00 | 48 89 CE | 78 37`).

**Calling a native** (`native(id, args)`, core+0xfa620): it builds a context and calls the handler
directly.
`#[repr(C)] struct Ctx { args: *mut u64, ret: *mut u64, argc: i32, retc: i32 }`, with
`args` = 32 u64 slots, `ret` = 16 u64 slots and **`retc = 4`**. The call is
`handler(&ctx)` (`extern "system"`), and it returns `ret[0..4]`.
- Vectors are packed as two u64s (`v3`/`to_v3`: x|y<<32, z).
- Entity handles come from game+0x2a6520 (`handle_of`).

**Running on the script thread.** `install` (core+0xfb0d0) runs right after the build check.
- It looks up PLAYER_PED_ID and calls
  `vmhook::patch(site, EXPECT = 56 57 53 48 83 EC 30 83, trampoline, nops = 2)`.
- It logs `scriptthread: <n> commands bound, hook <bool>`, or
  `... PLAYER_PED_ID not among them`.

How `vmhook::patch` works:
- It checks that the 8 bytes at the target equal EXPECT.
- `alloc_near` tries `VirtualAlloc(4 KiB, MEM_COMMIT|MEM_RESERVE, PAGE_EXECUTE_READWRITE)` at
  64 KiB steps below the target, up to 16,000 steps (~1000 MiB), so a rel32 jump reaches it.
- The trampoline:
  - `push rax,rcx,rdx,r8–r11`; `sub rsp,0x60`; `movdqu` xmm0–5;
  - `sub rsp,0x20`; `mov rax,on_tick`; `call rax`;
  - restore everything;
  - replay the 7-byte prologue `56 57 53 48 83 EC 30`;
  - `jmp [rip]` back to site+5+nops.
- It writes `E9 rel32` + NOPs over the 8 bytes with **one atomic 8-byte store** (`store_code`:
  `VirtualProtect` RWX, `AtomicU64::store`, restore protection, `FlushInstructionCache`).
- `remove` stores EXPECT back, sleeps 200 ms and waits for IN_FLIGHT to reach 0.

`on_tick` (core+0xfb360) runs every time any game script calls PLAYER_PED_ID:
- It increments IN_FLIGHT and takes a BUSY flag so it never re-enters.
- **Thread election:** `elected()` uses `GET_ID_OF_THIS_THREAD` (0x9410969FAAADA3CB) to pick one
  script thread. It switches only if the elected thread has not been seen for 1 s, and logs
  `scriptthread: running in game script thread <id>`.
- On the elected thread it drains QUEUE (boxed `FnOnce`) and runs `toggles::tick`,
  `padmenu::frame` and `character::tick`.
- On every script thread it runs `run_affine()`, which handles jobs pinned to a specific script
  thread id, and `people::tick`.
- The API is `call(f)`: queue a job and wait up to 5 s on a channel. `cmd(id, args)` is
  `call(native(...))`. Callers see `script thread not ready` if the hook is not open.

**Game (main) thread.** `gamethread::install` patches game+0x51f20f0 (EXPECT
`41 57 41 56 41 54 56 57`, nops 3) with the same trampoline shape.
- Its tick forces the first-person view when that toggle is on and drains a second QUEUE.
- `gamethread::call(f)` waits up to 5 s.
- The source does not name the game function either.

Leonida should: for Task 5, build the hash->handler map at run time with the `.pdata` +
`cmp [rcx+0x10],0` / `js` / `movabs imm64` scan. That scan belongs with the signatures in
`src/core/addresses.cpp`; check it during development against PLAYER_PED_ID -> game+0x4504480
on 1.0.2.1, but do not embed that RVA.
- Hook one frequently called native handler, found through the map, with an expected-bytes check
  and an atomic 8-byte patch to a register- and xmm-saving stub. MinHook is acceptable if it
  preserves the same guarantees.
- Elect one script thread, and run a job queue there with an IN_FLIGHT counter for `stop()`.
- Invoke natives as `handler(&Ctx{args, ret, argc, retc = 4})`.
- If a main-thread hook is needed, find it by signature as well.

**Rule: argument slots against the native map's argc (project ruling, Task 8f2).** A feature passes
exactly Worldsmith's call shape for a named hash (handles 2 slots, floats as bits, vectors packed as
above). Passing MORE slots than the Task 2 map's argc is allowed when the extra slots are exactly
Worldsmith's call shape at its call sites (the map's argc is an estimate, and a handler does not read
a slot past what it uses). Passing FEWER slots than the map's argc is never allowed. Each such case is
noted beside its hash in `src/features/hashes.h`, for example CLEAR_PED_TASKS (ped, 1, 0) = 4 slots
against argc 3, and IS_PED_DEAD_OR_DYING (ped, 1) = 3 against argc 2.

**Rule: a Player argument is the low 32 bits of GET_PLAYER_INDEX (final review M8).** A Player is a 32-bit int.
Worldsmith masks the return in `people.rs` (`r[0] & 0xffff_ffff`) and passes it whole in `toggles.rs` and `swap.rs`;
the two agree only while the handler leaves the upper half of the zeroed return slot alone. Every Leonida feature
reads it through `features::PlayerIndex()` (`src/features/invoke.h`), which keeps the low 32 bits, so the slot is
the same at every call site (Fire ammo, the bodyguards' aim checks, CHANGE_PLAYER_TO_PED).

## 5. Input

Source: `src: core/src/lib.rs` (`pressed`, `game_focused`), `core/src/menu.rs` (`keyboard`),
`core/src/hotkey.rs`, `core/src/padmenu.rs`.
- **Keyboard polling:** `pressed(vk)` is `game_focused() && GetAsyncKeyState(vk) & 0x8000`, where
  `game_focused()` compares the foreground window's process id with our own. The worker loop polls
  every 50 ms with edge detection:
  - the menu toggle `KEY_OPEN` (default F8) is polled in `menu::tick` (core+0xa5720);
  - `KEY_ACT` (F6) acts on the menu's prompt;
  - `hotkey::down` handles the first-person key `KEY_FP` (default 0x74, F5) or the pad chord
    `PAD_FP` (default RB + D-pad down);
  - dev keys (only with `worldsmith.dev`): F5 snapshot, F11 / Ctrl+F11 prop spawn and removal,
    F12 / Shift+F12 prop selection.
- **Swallowing keys while the menu is open:** the menu thread installs
  `SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, hInstance, 0)`. When the menu is OPEN and the game
  is focused, the hook:
  - maps navigation keys to menu events (a queue of up to 32) and **returns 1** for key-down and
    for held movement keys, so the game never sees them;
  - in search ("typing") mode, also swallows every other key except F1–F24 (0x70–0x87) and the
    Windows keys;
  - lets Alt combinations pass.
  If the hook fails, the core logs `menu: keyboard hook not set: menu keys also reach the game`.
  darner's own input arrives through its GameInput HLE (`GameInputCreate` in the play log), which
  Worldsmith does not touch.
- **Controller reading:** XInput, loaded dynamically (`xinput1_4` -> `xinput1_3` -> `xinput9_1_0`,
  `XInputGetState`; core+0x171c70), turned into `PAD_*` bits (A 0x1000, B 0x2000, Y 0x8000,
  RB 0x200, D-pad 0x1/0x2/0x4/0x8 ...). `padmenu::run` polls every 15 ms:
  - RB + D-pad left opens the menu and gives the pad to it (`pad: RB + D-pad left: the controller drives the menu`);
    pressed again, it closes the menu;
  - the D-pad navigates with 300 ms delay and 100 ms repeat; A = enter, Y = search (tab),
    B = back.
- **Pad "input gate":** keeps the game from also acting on the pad while the pad drives the menu.
  It has two layers:
  1. *Per frame, on the script thread* (`padmenu::frame`): `DISABLE_CONTROL_ACTION`
     (0xF863094301664992) with `(0, joaat(name), 1)` for 16 controls: `INPUT_FRONTEND_UP/DOWN/LEFT/RIGHT/ACCEPT/CANCEL/LB/RB`,
     `INPUT_SCRIPT_PAD_UP/DOWN/LEFT/RIGHT`, `INPUT_SCRIPT_RDOWN`, `INPUT_SCRIPT_RRIGHT`,
     `INPUT_PHONE` and `INPUT_JUMP`.
  2. *Low-level gate* (`engage`/`release`):
     - **Target:** 17 `call rel32` sites inside the game's pad-state update, game+0x7a4339 ...
       game+0x7a4671. 14 call the button writer game+0x439eeb0, 2 call the trigger writer
       game+0x439eef0 and 1 calls the left-stick writer game+0x1fec90.
     - **Check:** before engaging, every site must be `E8` with that exact target. Otherwise the
       core logs `pad: the game's pad update at ... is not as expected; the game keeps the controller while the menu is open`
       and never retries.
     - **Patch:** one RWX page `alloc_near` the first site (else
       `pad: no memory near the game's code for the input gate`). Page+0 holds a deadline
       (100 ns units). At page+0x40+i*0x40 there is one stub per site. Each stub reads the
       KUSER_SHARED_DATA interrupt time (`mov rax,[0x7ffe0008]`) and compares it with the
       deadline. While `now < deadline` it zeroes the value argument (button: `xor r8d,r8d`;
       trigger: `vxorps xmm2`; stick: `vxorps xmm1`, `vxorps xmm2`), then `jmp`s to the original
       writer. Each call site's rel32 is rewritten to point at its stub (4-byte write under
       `VirtualProtect`, then `FlushInstructionCache`).
     - **Dead-man switch:** while the pad drives the menu, the deadline is pushed to now + 3 s.
       If the core stalls or dies, the game gets the pad back within 3 s even though the patch is
       still in place.
     - **Undo** (`release`, also called from `padmenu::stop` and `ws_stop`): set the deadline to 0
       and restore each site's original rel32 if it still points at our stub. The page stays
       allocated. Release happens 1 s after the pad stops driving the menu, or at once when no
       button is held.

Leonida should: for Task 6, poll `GetAsyncKeyState` on its own thread only when the game owns the
foreground window. Use a `WH_KEYBOARD_LL` hook that swallows navigation keys only while the menu
is open, and read the controller through XInput with an open chord.
- For pad suppression, start with per-frame `DISABLE_CONTROL_ACTION` on the script thread, which
  needs no address.
- Add a low-level gate only if testing shows leaks. It must be found by signature (the pad-update
  call sites and the three writers), check `E8`+target before patching, use a time-limited
  deadline (dead-man switch) and restore the call targets on release and in `stop()`.

## 6. Menu rendering

Source: `src: core/src/menu.rs` (`install`, `remove`, `wndproc`, painting near line 2352).
Worldsmith does **not** draw inside the game's renderer: no D3D12, DXGI or Streamline imports,
and no Present hook.
- `menu::install` spawns a thread that registers class `worldsmith_menu` and creates a
  `WS_POPUP` window of 640x480 with
  `WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW`
  (0x080800A8 in the binary): no focus, click-through, always on top.
  - It sets `SetTimer(h, 1, 50)` for a 20 Hz redraw.
  - It installs the LL keyboard hook (§5) and runs `GetMessageW`/`DispatchMessageW`.
  - `menu::remove` posts `WM_CLOSE` and joins the thread, which unhooks and unregisters the class.
- Painting (core+0x9fc10):
  - find the game window: `EnumWindows` filtered to our process and `IsWindowVisible`;
  - cover its client rect: `GetClientRect`, `ClientToScreen`, `SetWindowPos`;
  - draw with GDI into a 32-bit `CreateDIBSection` through a memory DC (`CreateFontW`,
    `DrawTextW`, `RoundRect`, brushes, pens);
  - present with `UpdateLayeredWindow(..., ULW_ALPHA)`.
  The banner is unpacked from `banner.bin` (LZMS via `Decompress`) in 5 sizes and picked to fit.
- The ESP labels use a second layered overlay of the same kind (`src: core/src/esp.rs`;
  core+0x174b30, `UpdateLayeredWindowIndirect`, `PeekMessageW` loop).
- Menu UX (log `menu: F8 opens the menu ...`):
  - keys: arrows or numpad; Right/Enter/5 runs; Left/4/Backspace goes back; PgUp/PgDn move 10
    rows; Home/End; Tab searches;
  - 16 rows (`ROWS`); left or right placement (`menu_corner`);
  - translations from `translations/*.toml` (en, ru, tr, zh-CN), compiled in by core/build.rs.
- A topmost layered window shows over the game only if darner presents windowed or borderless.
  It works with the user's `DARNER_FULLSCREEN=1` (inferred: darner uses borderless).

Leonida should: for Task 7, start with the same overlay: a no-activate, click-through, topmost
layered window kept over the game's client rect, drawn with GDI into a DIB and presented with
`UpdateLayeredWindow` from its own thread at about 20 Hz. It needs no graphics-API hooks and
survives darner's DLSS and frame generation. Leave in-renderer drawing for later.

## 7. settings.txt and spawn-journal.txt formats

Both files live in `data_dir` (§2: normally `%LOCALAPPDATA%\worldsmith\`).

`settings.txt` (`src: core/src/settings.rs`, `current()` and `load()`):
- `key=value` lines, LF-terminated. `settings::save` runs every worker tick once the settings have
  loaded, and rewrites the whole file only when the text differs from the last write.
- Written in this order. The `{:x}` fields are **hex** and the others are decimal or text:
  - `toggles={:x}` (bitmask) `people traffic god ammo stamina never_wanted menu_corner fly_speed guards body_physics body_physics2`;
  - `key_open={:x}`, `key_act={:x}` (VK codes; the parser core+0xfe980 accepts only 0x70–0x7B
    and requires them to differ);
  - `vignette`, `lang`, `lang_chosen=1`;
  - `key_fp={:x}`, `pad_first_person={:x}` (PAD_* bitmask, one of `PAD_CHOICES`);
  - then `reputation()`: `bond=`, `bond_orig=`, `temper=a,b`, `temper_orig=v,c;v,c` (`-` = unset);
  - then `positions::to_settings()`: `slot<k>=x,y,z,heading,car(0/1)` per saved position;
  - then `people::saved_to_settings()`: `person<k>=<model hash:x>,<outfit:x>` for each saved
    person slot (k = 1..).
- The ruling is confirmed: `key_open=77` is VK_F8, `key_act=75` is VK_F6 and `key_fp=74` is VK_F5.
  The live `%LOCALAPPDATA%\worldsmith\settings.txt` holds `pad_first_person=202`
  (= RB | D-pad down).
- Older format: `reference/worldsmith/settings.txt` holds `pad_fp=300` (LB | RB). The key was
  renamed to `pad_first_person` in commit 994e3f0 (`git log -S pad_fp`). That file is from the
  legacy `mods\worldsmith` folder and an older build.

`spawn-journal.txt` (`src: core/src/spawn.rs`, `journal`):
- `try <hash:016x>` is appended before a spawn and `ok <hash:016x>` after it.
- At startup, a `try` without a matching `ok` means the game died during that spawn. The core
  logs `spawn: model <hash>: was being spawned when the game died; refused from now on`, appends
  `<hash:016x> journal` to `crash-models.txt` and refuses that model from then on.

`worldsmith.log`: `[<unix secs .3>] <text>`, shared by loader and core.

Leonida (Task 8d, `src/features/spooner.cpp`): `spawn-journal.txt` beside `loader.log` (`mods\yoobe\`; `mods\leonida\` before the Yoobe rename), `try` /
`ok` lines in Worldsmith's format around each ped create, append-only, moved aside to `spawn-journal.old.txt` when it
would pass 64 KiB. It is a crash-diagnosis log only: no crash-models blacklist is read back yet.
Leonida adds a third line, `abandoned <hash:016x>`: when the core unloads while a ped create is still under way
(`ObjectSpooner::Abandon`, run from ResetJob and again from CoreStop after the hooks are out), each open `try` is
closed with it, so an ordinary unload never looks like a crash. A future reader (the blacklist) must treat
`abandoned` like `ok`, and must read `spawn-journal.old.txt` before `spawn-journal.txt`: the rotation can put a
`try` in the old file and its `ok` / `abandoned` in the new one.

Leonida should: keep its settings as `key=value` text in its own data folder (e.g.
`%LOCALAPPDATA%\leonida\`), storing keys and pad chords as hex. Put a write-ahead `try`/`ok`
journal around spawns and other crash-prone calls, and blacklist anything left in `try` on the
next start.

## 7a. Spawn and give (Task 8s)

Source: `scriptspawn.rs`, `people.rs`, `spawn.rs`, `props.rs` (worldsmith by worldsmithh, GPL-3.0-or-later).
Leonida's port: `src/features/script_task.{h,cpp}`, the Give all weapons row in `weapon.cpp`, the PIN / UNPIN
signatures in `src/core/addresses.cpp`, the start-up check and environment in `src/core/main.cpp`.

Worldsmith has two ways to make things on this build.

- **Direct factory path** (`spawn.rs`): vehicles through `spawn_vehicle_real` (constructor 0x05285ab0, variation
  0x012bacb0 / 0x038193e0, create 0x00f3de40, item install 0x04e68150 / 0x03d1e560, queue 0x00a7e7e0 on manager
  0x099aad30, counter 0x0a21b750, plus a captured 52-word descriptor tail holding pointer halves), model streaming
  (`model_info` 0x076d5cc0 / 0x076d5c98, `model_by_hash` 0x000bf810, `request_model_full` 0x00004ce0 on 0x0764b240,
  stores 0x0a92e8a0 / 0x0a92e7d0 / 0x0a92e700, slot 0x0003b530), props through `spawn_model` (0x0068de80, 0x00be1de0,
  0x00be1df0, place 0x05270110, world add 0x0509c0b0, physics 0x001ddb60), run on the game thread. About twenty
  locations and several captured values: not ported.
- **Script-task path** (`scriptspawn.rs run_task`): a "create" command native is called on a script thread whose
  program owns the task type; the task is held with **PIN** (image+0x0381A110) and polled on the same thread until
  its status byte is 5, then released with **UNPIN** (image+0x0205D410). Worldsmith uses it for peds
  (CREATE_PED, `people.rs create`), weapons (GIVE_WEAPON, `people.rs give_one`), loadouts and outfits, and for
  vehicles only from a saved-car record (`vehicle_from_record`). Two code locations, no data globals: **ported**.

Signatures (each matches once in the executable sections of build 1.0.2.1 and lands on Worldsmith's offset; the
real-image test in `tests/resolver_test.cpp` checks both):

| Location | Signature (start) | RVA |
|---|---|---|
| PIN | `41 57 41 56 41 54 56 57 53 48 83 EC 38 48 89 D7 8B 05 ?? ?? ?? ?? 65 48 8B 14 25 58 00 00 00 ...` | 0x381a110 |
| UNPIN | `41 57 41 56 41 54 56 57 53 48 83 EC 28 83 39 00 48 89 CE 0F 84 ?? ?? ?? ?? ...` | 0x205d410 |

Structure layout (named constants in `script_task.h task_layout`, valid for 1.0.2.1 only, kept there by the build
gate): the block is the `gs:[0x58]` TLS slot whose `+0x1478` context has a vtable inside the game image; the
program is the context's vtable slot `+0x20` called on the context; the program's type table is at `+0x148`
(count `+0x144`, 24-byte ranges with first / end indexes at `+16` / `+20`, module records at `+0x30`, 136-byte
records with the type hash at `+0x10`; the token is the record index); a held task is found through block
`+0x1470` → `+0x1610` slots, `+0x161c` stride, index `(handle >> 4) & 0xffffff`, top byte masked off; the task's
status is byte `+0x12` (5 = done), the error `+0x20`, the result handle `+0x28`. PIN's own code reads the same
`gs:[0x58][0] + 0x1478` and UNPIN reads `+0x1470`, which is what the signatures anchor on.

Start check (Task 8d, `CheckTaskFunctions` in `script_task.cpp`, run by `InstallScriptTasks` before any row is
built): besides the two prologues, PIN `+0x60` and UNPIN `+0x1e` must hold `mov edx, 2` (`BA 02 00 00 00`) followed
by a `call rel32` (PIN `+0x65`, UNPIN `+0x23`) that land on the same function (image+0x644b10 on 1.0.2.1), and
UNPIN's `call rel32` at `+0x78` must land on the native lock enter resolved by its own signature (image+0x4b40).
Any mismatch, or an unresolved native lock enter, leaves script tasks unavailable and is logged.

**Leaked-pin crash mode.** PIN takes a free handle from the task context's free list (context `+0x1608`, a CAS'd
head whose index bits `andn`'d with `0xffff00000000` are zero when the list is empty, at image+0x381a223). When the
list is empty PIN does not return an error: it falls through to `int3` (image+0x381a277), which kills the game. Every
held task that is never released keeps one handle, so leaked pins accumulate until a later PIN crashes. Worldsmith
never releases a task that is not done when its wait ends. Leonida (Task 10a) keeps such a task and releases it
later (see below), so a slow task (a cold model load) no longer leaks; only a task that never reaches status 5 at
all, or one still held when the core unloads, keeps its handle. Keep the number of tasks in flight small (one at a
time, as Give all weapons and the ped spawner do) and never PIN in a loop that can fail repeatedly.

Calling sequence (Leonida's ScriptTasks, each step one queued job per Pump, never blocking a tick): find the token
on the current script thread, else try again next Pump (up to 5 s); call the command with the token in its last
cell; the returned task must be readable; PIN into a 32-byte holder (low 32 bits non-zero); note the thread
(GET_ID_OF_THIS_THREAD); then on Pumps of that thread only, read the task; at status 5 UNPIN and read error and
result; after 300 polls on the owning thread (Worldsmith's `for _ in 0..300`, counted as Pumps of that thread, not
wall-clock time) the caller gets a failure, as in Worldsmith; if the owning thread does not tick for 5 s (the wait
of each of Worldsmith's `call_in` polls) the wait ends at once with the same failure. Unlike Worldsmith, the task is
then not abandoned: it is kept on a list that later Pumps of its own thread check (at most 4 tasks per Pump, in turn)
and released with UNPIN once it reaches status 5. On unload the reset first runs `ScriptTasks::Drain`: queued steps
do nothing, and every held task (in flight or kept) is UNPINned on its own thread within 250 ms; a task still
running after that stays held and the log gives the count. A create that finishes during the unload is released but
not answered (a car is left without its set-up step). Only when no Pump runs (`ForgetScriptWork` →
`ScriptTasks::Abandon`), or the task environment is lost, is the list dropped without UNPIN. Follow-up
natives on the new entity run on the same thread (`call_in(thread, ...)`).

Ported uses: Give all weapons (`people.rs give_weapons`, 8 weapons, GIVE_WEAPON cells
`[ped.lo, ped.hi, 0, 0, w, 0xffffffff00000002, joaat("default") << 32, 2 << 32, 0, token]` (the 16-byte handle takes the first two cells), an owned long gun drawn and 800 ms
waited before a long gun); `SpawnPed` for Task 8d (CREATE_PED cells `[model, xy, z, heading, 0, 1, 0, 0, 0, 1, 0,
0, token]`, then FREEZE_WAITING_ON_COLLISION and the caller's setup on the same thread); `SpawnVehicleByKey`
(CREATE_VEHICLE, scriptspawn.rs `vehicle`), which no row calls: with cell 8 as Worldsmith sets it (byte `+0x46` =
1) the game looks cell 0 up as a vehicle definition hash in a game registry, and only when bytes `+0x46` and
`+0x47` are both 0 does it take cell 0 as a model hash (read from the CREATE_VEHICLE handler at 0x4a80260 →
0x4ab82c0 → 0x4ab91f0). Worldsmith never uses that model mode, so the Vehicle Menu spawn rows stay greyed. Props
have no script-task path in Worldsmith and stay unavailable (`kPropSpawnUnavailable`).

Task 8d (Object Spooner, `spooner.cpp`) uses `SpawnPed` for Worldsmith's soldier (people.rs:37), after
`valid_ped` (IS_MODEL_VALID and IS_MODEL_A_PED), one at a time. It deletes as `people.rs delete` does: on a script
thread that owns PED_TASK (`ScriptTasks::OnOwner`, Worldsmith's `call_in(0, has_ped_task, 5 s)`),
SET_ENTITY_AS_MISSION_ENTITY (ped, 1, 1), DELETE_PED (pointer to the 16-byte handle), then DOES_ENTITY_EXIST to see
whether it is gone. On unload nothing is deleted; the list is only let go.

Safety: both signatures must resolve and both entries must still start with the matched push / `sub rsp` prologue
(read fault-safe at start), else the environment is not set and the rows stay greyed with the reason. Memory reads
use `ReadProcessMemory` on the own process (Worldsmith's `mem::read`); the program function pointer must lie in the
image before it is called. Nothing is written to game code or saves.

**Vehicle spawn (model mode).** Cars are made differently from the direct factory path above. Worldsmith's
`VehicleCells` fill the create block in definition mode (bytes +0x45 / +0x46 select a vehicle definition key, as its
`scriptspawn.rs` does for peds). The port's vehicle spawn instead makes the block as **vicehook** does (MIT, Ethan
Aldrich; `src/spawn.cpp`, `docs/SPAWNING.md`): the same `VI_CREATE_VEHICLE_ASYNC` native with a 96-byte block in model
mode, bytes +0x46 / +0x47 left at 0 and the model's 64-bit key in the block, plus the task token in cell 13. The task
machinery is Worldsmith's (`ScriptTasks`, PIN / UNPIN found by signature, polled on the thread that owns VEHICLE_TASK),
but a task is released only when it is done (vicehook: an early release corrupted the heap). The model is streamed
first and released once, after the task answers (Kerosene). Both modes are kept in the code; only model mode is used,
and it needs no vehicle definition tables. See `docs/spawn-vehicle-map.md` sections 2 and 3.

## 8. Open questions

1. What the game functions at game+0x51f20f0 (game-thread hook) and game+0xfb4c70,
   game+0x4da6540, game+0x4e68150 are. The source does not name them either. Leonida needs
   signatures for whichever it adopts.
2. Which discovery path (`EnumProcessModules` or the `VirtualQuery` sweep) actually finds the
   darner image at run time. Not observed. Leonida should implement both.
3. How many result slots a native may write. The source allocates 16 and reads 4, and passes
   `retc = 4`.
4. The format of the high-entropy data region in the released core (core+0x25cc60..0x4ef000) and
   why it differs from the source's raw `include_bytes!`. Leonida does not need it.
5. Whether the layered overlay stays visible if darner presents in exclusive fullscreen.
6. Whether the per-frame `DISABLE_CONTROL_ACTION` layer alone stops the pad reaching the game
   (Worldsmith adds the low-level gate, which suggests it does not fully). This decides whether
   Task 6 needs the pad-update signatures.
7. No decompiler cross-check: Ghidra 12.2 needs JDK 25. The upstream source covered every point
   used here.

Leonida should: treat questions 1, 2, 5 and 6 as test items for Tasks 4–7. Resolve each one with a
log line or a signature check on build 1.0.2.1 before relying on it, and keep each feature that
depends on them behind a check that fails safe (log, then do nothing) when the answer is "no".
