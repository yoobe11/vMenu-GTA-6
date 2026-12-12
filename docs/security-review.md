# Security review (Task 10a, first PC release 0.1.0)

Scope: the code that runs inside the game process and touches untrusted input or game memory: `src/core`
(resolver, addresses, PE reader, native map, native call path, call-site hook, script gate, input, logging,
core start/stop), `src/loader` (live core copy and reload), `src/menu/overlay.cpp` (overlay thread and window
procedure), `src/features/script_task.cpp` (PIN / UNPIN), and the boundaries of the file parsers (json, config,
lang, xml_store), which Tasks 9a and 9b already reviewed in depth. Reviewed at commit 112a23a, by hand, with the
`ecc:security-review` checklist (its secrets, input-validation, sensitive-logging and dependency items apply; its
web items do not: there is no server, no auth, no database, no HTML).

Severity: **Critical** = a likely crash, corruption or compromise in normal use; **High** = the same under a
realistic condition; **Medium** = a real but unlikely or contained problem; **Low** = hardening. Every Critical
and High had to be fixed in this task.

Result: **no Critical or High findings.** Two Low findings were fixed (with tests), and in fix round 1 two Medium
findings (M-1, M-3) were fixed too, by controller ruling (with tests). The rest are listed below with
the reason they are deferred.

## Findings

| ID | Severity | Where | Finding | Status |
|---|---|---|---|---|
| M-1 | Medium | `src/features/script_task.cpp:328`, `:336-384`, `:234` | A task held with PIN was released only when it reached status 5 within the wait. A task not done after 300 polls on its thread (a slow model load can take longer), or whose thread went silent for 5 s, was never UNPINned, as in Worldsmith. Leaked pins use up the task context's free list, and PIN on an empty list runs into the game's `int3` (crash), documented in `docs/worldsmith-architecture.md` §7a. | **Fixed** in 76586bc (fix round 1, controller ruling). The caller still gets the same failure, but the task is kept (`Keep`) and later Pumps of its own script thread check it, at most 4 kept tasks per Pump (`kLateChecksPerPump`), and release it with UNPIN once it reaches status 5 (`Sweep`). Unload: the reset (`ResetJob`, spawn-vehicle final review I1, 6a5e9ec) first runs `ScriptTasks::Drain`, which UNPINs every held task (in flight or kept) on its own script thread within 250 ms; a task still running after that stays held and the log gives the count; a create that finishes during the unload is released but its caller is not answered (a car is left without its set-up step). Only if no Pump runs (`ForgetScriptWork` → `Abandon`), or the task environment is lost, is the list dropped without UNPIN, with the count logged. Still held for good: a task that never reaches status 5, one still running 250 ms into the unload, or any held task when no Pump runs. Tests also: `ScriptTaskDrain.*`, `ResetJobDrain.*`. Tests: `ScriptTask.ATaskThatFinishesAfterTheWaitIsReleasedOnceOnItsThread`, `OwningThreadSilentForTheCallWaitFailsAndReleasesTheTaskWhenItReturns`, `AHeldTaskStillPendingAtUnloadIsDroppedWithoutUnpin`, `HeldTasksAreDroppedWhenScriptTasksGoAway`, `ManyHeldTasksAreCheckedABoundedNumberPerPump`. |
| M-2 | Medium | `src/core/code_patch.cpp` (`CasCode64`, and since phase 1 `CasCode128`, which works the same way), called from `CallSiteHook::Install` and `Remove` in `src/core/callsite_hook.cpp` (the script bridge and the game-thread probe's three sites) | `CasCode64` sets the code page to RWX, does one 8-byte CAS and restores the old protection. If another mod (Worldsmith patches the same PLAYER_PED_ID handler's entry, on the same page) changes the protection of that page at the same instant, one side's restore can leave the page read-only while the other writes (an access violation) or leave it RWX. The two patches never share bytes (handler+0..7 vs handler+0x18..0x1f). | Deferred. The window is a few microseconds, once at start and once at unload. Our half could be hardened (the CAS wrapped in `__try` / `__except`, re-protecting and retrying on an access violation); Worldsmith's half, its own write after our restore, cannot be closed from our side. The user's 30-minute run with Worldsmith (Task 10) and the hot-reload checks cover it. |
| M-3 | Medium | `src/core/xml_store.cpp:979-1016`, `src/core/config.cpp:147-173` | (Task 9b M-3.) `WriteNew` checked `fs::exists` and then renamed with `MOVEFILE_REPLACE_EXISTING`. A file created between the two, or an `exists` that failed with an error (treated as "not there"), was replaced: a user's community XML file could be lost. | **Fixed** in ac36944 (fix round 1, controller ruling). New `WriteFileNew` writes the same flushed temp and renames it with `MoveFileExW` without `MOVEFILE_REPLACE_EXISTING`; on `ERROR_ALREADY_EXISTS` it removes the temp and reports the name taken, and `WriteNew` tries the next " (n)" name. A failed existence check counts as taken. `config.json`'s own atomic replace (`WriteFileAtomic`) is unchanged. Tests: `Config.WriteFileNewWritesANewFileAtomically`, `Config.WriteFileNewNeverReplacesAFileThatIsAlreadyThere`, `XmlFolders.AFileThatAppearsAfterTheCheckIsNotOverwritten`, `XmlFolders.AnExistenceCheckErrorCountsAsTaken`. |
| L-1 | Low | `src/core/input.cpp:218` (was 257-268) | `settings.txt` was read whole with no size limit (`ifstream` + `rdbuf`), unlike every other data file. A huge file could exhaust memory at core start (contained: `CoreStart` catches and reports). | **Fixed** in c623eda: `LoadKeyMap` (`src/core/keymap.cpp`) reads through `ReadSmallFile` with a 64 KiB cap (`kSettingsFileMax`); a bigger file is not read, the default keys are used and the reason is logged. Tests `KeyMapLoad.*`. |
| L-2 | Low | `src/core/input.cpp:134`, `:269` | XInput was loaded by bare name with `LoadLibraryW`, so the default DLL search order (the game's folder first) applied: a planted `xinput1_4.dll` would be loaded into the game. | **Fixed** in c623eda: `LoadSystemDll` uses `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`. Test `InputXInput.SystemDllLoaderIgnoresTheApplicationFolder`. |
| L-3 | Low | `src/loader/runtime.cpp:93-98` | The loader copies `yoobe-core.dll` (before the Yoobe rename: `leonida-core.dll`) to `%TEMP%\yoobe-live\core-<pid>-<n>.dll` and loads the copy (so the original can be replaced for hot reload). Something running as the same user could swap the copy between `CopyFileW` and `LoadLibraryW`. | Accepted. `%TEMP%` is per user, and the same user can already replace the DLLs in the mods folder; the copy adds no new trust boundary. |
| L-4 | Low | `src/core/script_bridge.cpp:93`, `:100` | Unload waits for threads in the detour with an in-flight counter, plus fixed sleeps (200 ms before, 50 ms after) for a thread between the stub's jump and the counter, or in the detour's epilogue after it. | Accepted design (Worldsmith uses the same 200 ms). The stub page is never freed and is switched to a pass-through first, so nothing jumps into the unloaded DLL through it; a thread still inside after 5 s makes `CoreStop` fail and the loader keeps the DLL loaded. |
| L-5 | Low | `src/menu/overlay.cpp:334`, `src/core/input.cpp:128` | `CoreStop` joins the overlay and keyboard-hook threads without a timeout. If the overlay thread were stuck (for example listing a page of XML files on a very slow disk), the loader thread waits with it. | Deferred. The game keeps running; only the hot reload or unload waits. |
| L-6 | Low | `src/menu/overlay.cpp:121` | (Task 9b note.) `settings_.Start` in the `Overlay` constructor is not wrapped like `xml_.Start`. A throw there ends the overlay set-up. | Deferred. It is caught by `ThreadMain`'s `catch (...)` (`overlay.cpp:309`): logged, the menu is not drawn this session, no crash. |
| L-7 | Low | `src/core/config.cpp:220` | (Task 9b note.) The stray-temp scan's `directory_iterator` can throw on an I/O error in the middle of the listing. | Deferred. Same containment as L-6 (it runs on the overlay thread inside `ThreadMain`'s `try`). |
| L-8 | Low | `src/core/log.cpp:32`, `src/core/input.cpp:208` | `loader.log` is appended forever; every navigation key adds a line while the menu is open. | Deferred. Disk use only (a long session writes a few hundred KB). No secrets are logged: lines hold addresses, file names, row labels and XML author names the user wrote. |
| L-9 | Low | `CMakeLists.txt:22-25`, `:57` | MinHook is fetched and linked into `leonida-core` but nothing calls it (no `MH_` call in `src`). Build-time supply-chain surface only (pinned tag v1.3.4). | **Fixed** at the final review (M6): `leonida-core` no longer links it. It is still fetched for the test program only: `tests/patch_test.cpp`'s `MinHookEntry` test uses it to show why the entry is not hooked (ruling 2). |

## Checked and found sound

- **Resolver** (`src/core/resolver.cpp`): `memchr` reads at most `base + anchor + last_start <= image.size() - 1`; a
  candidate is only compared when `start <= last_start`. A malformed or all-wildcard pattern returns no match. A
  signature that matches 0 or 2+ times anywhere (`FindUniqueAcross`, across all readable executable regions)
  resolves to nothing; every consumer then disables its feature and logs `missed <name>: signature not found or
  not unique` (`src/core/logfmt.cpp`).
- **Regions** (`src/core/game.cpp:38-52`): only committed, readable, non-guard pages of executable sections,
  bounded by `SizeOfImage`, are scanned in place; everything else is read with `ReadProcessMemory` on our own
  process, which fails instead of faulting (`SafeRead` in `game.cpp`, `main.cpp`, `script_bridge.cpp`).
- **PE reader** (`src/core/pe.cpp`): `e_lfanew` limited to 0x40..0x1000, at most 16 debug entries and 96 sections,
  every read through the fault-safe reader.
- **Native map** (`src/core/native_map.cpp`): every byte read is checked to lie inside one code region
  (`Bytes`), the `js` window stays inside the function, duplicate ids are dropped. The `.pdata` read is capped at
  64 MiB (`script_bridge.cpp:126`).
- **Native calls** (`src/core/natives.h`, `natives.cpp`): `Invoke` refuses off the script thread
  (`InScriptPump`), refuses more than 32 argument slots, refuses unknown hashes (logged once), and passes a
  16-slot return buffer with `retc = 4`. Entity handles take two slots; extra trailing slots follow the project
  ruling (exactly Worldsmith's call shape, never fewer than the handler reads).
- **Thread ownership**: natives run only inside `Pump` on the script thread; the overlay and keyboard threads
  only enqueue jobs or touch atomics (`input.cpp`, `overlay.cpp`). Jobs queued by objects the overlay thread
  owns capture only `shared_ptr`s or copies (`xml_community.cpp` `Send`), never `this`; jobs that capture
  `this` belong to process-lifetime singletons (`Features()`, `Tasks()`).
- **Re-entrancy** (`src/core/script_gate.cpp`): `t_pumping` stops a native called from `Pump` (e.g.
  PLAYER_PED_ID) from re-entering the tick, and `g_busy` lets only one script thread pump at a time.
- **Hook install** (`src/core/callsite_hook.cpp`): the call site is verified (handler body signature, `E8`, rel32
  inside one aligned block) before the CAS; the CAS compares against the bytes `previous` was computed from, so a
  concurrent change fails the install instead of chaining to a stale target. The block is the 8-aligned qword
  holding the rel32 when it fits one (`CasCode64`), else the 16-aligned block (`CasCode128`, one
  `InterlockedCompareExchange128`, refused unless 16-aligned; a 16-aligned block never crosses a cache line, so it
  is never a split lock); a rel32 that fits neither is refused (`Rel32Block`, `src/core/code_patch.h`).
- **Game-thread probe** (`src/core/game_thread_win.cpp`, phase 1, log only): the same call-site technique on the
  three `E8` calls into the game-thread function. Each site is planned first (`PlanSites`, `src/core/game_thread.cpp`):
  both signatures found, the 5 bytes readable (fault-safe), an `E8` whose target is that function, its rel32 in one
  aligned block, and that block clear of the bytes Worldsmith patches (`WorldsmithRanges`: its 8-byte entry jumps on
  the function and on PLAYER_PED_ID); a site that fails any check is logged (`missed game_thread_site <n>: ...`) and
  skipped alone. The detours only count the call (lock-free atomics) and log one summary line per 10 s; the
  game-thread queue is compiled closed (`kQueueEnabled = false`), so no job runs on that thread. Removal closes the
  gate, restores each site (or leaves its stub a pass-through when a later hook owns it), waits for in-flight 0
  (5 s, then the remover throws and the core stays loaded, as L-4), and closes the queue, which wakes any
  `RunOnGameThread` caller waiting on a dropped job.
- **Stop order** (`src/core/main.cpp:185-218`): features are reset while the bridge still pumps (500 ms max),
  then hooks are removed newest first (overlay thread joined, keyboard hook thread joined, script bridge
  unpatched and drained), then queued script work and the task environment are dropped. A hook that cannot be
  removed makes `CoreStop` return false and the loader keeps the DLL loaded. `ResetFeaturesBeforeUnload` holds
  `g_mutex` while waiting, but nothing on the script, overlay or keyboard threads takes `g_mutex`.
- **Script tasks** (`src/features/script_task.cpp`): PIN / UNPIN are found by signature and must pass the start
  check (`CheckTaskFunctions`: both prologues, the shared helper call, UNPIN's call on the resolved native lock);
  every game-memory read is fault-safe; the program function pointer must lie inside the game image before it is
  called; type-table and record loops are capped (64 ranges, 4096 records).
- **File parsers, boundary only**: every data file is read through `ReadSmallFile` with a cap: `config.json`
  1 MiB, `language.json` 1 MiB, XML files 64 KiB (Spooner 384 KiB), `teleport_author.txt` 4 KiB, and now
  `settings.txt` 64 KiB. Paths are built from fixed folder names; the only name taken from user input is a new XML
  file's, which `FileNamePart` (`xml_store.cpp:475`) limits to 40 ASCII letters, digits, space, `-` and `_`, so
  it cannot leave its folder. Theme numbers from `config.json` are range-checked (`theme.cpp`). JSON nesting is
  capped at 64.

## Things that must be absent

| Item | Evidence |
|---|---|
| Game-code patching beyond the documented hook | The writes to game memory are: game code only by the call-site rel32 patches, all by compare-and-swap through `src/core/code_patch.cpp` — `CasCode64` / `CasCode128` in `src/core/callsite_hook.cpp` (the aligned 8-byte qword, or else the 16-aligned 16-byte block, holding a call's rel32, at install and removal) for the PLAYER_PED_ID handler's lock call (a qword) and for the game-thread probe's three calls into the game-thread function (`src/core/game_thread_win.cpp`: one qword and two 16-byte blocks, each only after `PlanSites` checked it), and the pad gate's `CasCode32` call-site patches in `src/core/pad_gate.cpp`; and game data only by the Soft swap's two DATA fields (user's permission 2026-12-09; `src/features/soft_swap.cpp`, `soft_swap_win.cpp`): Lucia's model-map slot (u32) and the body's model info +0x60 (u64), found by signature per load, each written by a CAS from the original value, journaled and undone (switch-off, reload, unload; also in CoreStop). The swap itself never writes code and never the save. The mod shop's paint respray (user's approval, for paint only; `src/features/mod_shop.h` header) also writes one game data qword: a definition pointer in the car's item list, by one 8-byte compare-and-swap; the mod shop's parts go through the game's own item functions, not memory writes. `grep -rn "VirtualProtect\|WriteProcessMemory\|MH_\|InterlockedCompareExchange" src` finds only these files: `src/core/callsite_hook.cpp`, `callsite_hook.h` (a comment), `code_patch.cpp` (the code-page CAS helpers `CasCode64` / `CasCode32` / `CasCode128`), `code_patch.h` (a comment), `pad_gate.h` (a comment), `src/features/soft_swap.h` (a comment) and `soft_swap_win.cpp` (the Soft swap's data CAS). The mod shop's paint CAS (`SwapListEntry`, `src/features/mod_shop_win.cpp`) goes through that same helper (`soft_swap::ProcessMemory`), so the grep does not list `mod_shop_win.cpp`. MinHook is not linked into anything that ships (L-9). Game *functions* are called (native handlers, PIN / UNPIN, the program-context function), which change game state as designed. Not game memory, listed apart: our own stub pages (`VirtualAlloc` in `src/core/code_patch.cpp`, `AllocNear`, used by `src/core/callsite_hook.cpp`: one per hooked call site, so four with the game-thread probe's three), non-game allocations the call-site patches jump to. Worldsmith's own bytes (its entry jumps on the game-thread function and on PLAYER_PED_ID, its pad sites, its inventory-submit entry) are never written. |
| Network | `dumpbin /dependents`: `leonida.dll` (now `yoobe.dll`) imports KERNEL32 only; `leonida-core.dll` (now `yoobe-core.dll`) imports GDI32, USER32, KERNEL32. `grep -rni "winsock\|ws2_32\|socket\|WinHttp\|WinInet\|URLDownload\|connect(\|recv(\|send(" src` finds nothing. The only run-time `LoadLibrary` calls are XInput (System32 only) and the live core copy. The URLs in `CMakeLists.txt` are build-time FetchContent sources. |
| Save-game writes | No save, stat or profile native is in `src/features/hashes.h`; the Stats Menu rows that would change saved progress are disabled. Files are written only under `mods\yoobe\` (before the Yoobe rename `mods\leonida\`; the loader's migration copies `settings.txt`, the files under `config\`, `lang\` and `xml\`, and a root `config.json` / `language.json` from there into `mods\yoobe\`, file by file under a temporary `*.yoobe-migrating` name renamed into place (a leftover is removed at the next start), never overwriting and never changing the old folder; `config\config.json` atomically, `config\config.applying`, `config\*.old` backups, `xml\...` new files, `spawn-journal.txt`, `loader.log`) and `%TEMP%\yoobe-live\` (the core copy): `grep -rn "ofstream\|WriteFileAtomic(\|GENERIC_WRITE\|FILE_APPEND_DATA\|fs::rename\|fs::copy\|CopyFileW\|MoveFileExW" src`. (The game's own autosave may keep what the menu changed in the world, e.g. weapons given.) Soft swap: the port writes no save, but the game's own autosave (or a manual save) made while the swap is on may keep state from then; the page, the README and Part C tell the user to keep a save from before the swap and not overwrite it while swapped, and `docs/in-game-checks.md` (Soft swap) has a MUST PASS for loading such a save after the swap is off. |
| Hard-coded addresses | Every address is resolved by a unique signature (`src/core/addresses.cpp:14-67`, eleven signatures: the eight of the script hook, pad gate, native lock and script-task functions, and the three soft swap ones, `kSoftSwapModelByHash` :51, `kSoftSwapModelInfo` :58 and `kSoftSwapLocalPlayer` :64) or by the `.pdata` scan of native handlers (`native_map.cpp`). The build is identified by `SizeOfImage`, PDB GUID and age (`src/core/version.cpp`), which is identity, not an address. `image+0x...` values appear only in comments and log lines. |
| Secrets | None: no keys, tokens or credentials anywhere (`git grep -niE "api[_-]?key\|secret\|token\|password"` finds only menu labels such as "Secrets" and the disabled online rows "Create session (name, password)", and "token" as the script-task type token). |
