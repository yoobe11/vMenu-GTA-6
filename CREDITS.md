# Credits

leonida-pc is licensed under GPL-3.0-or-later (see `LICENSE`).

## Leonida

The menu being ported is **Leonida** (LeonidaVI) by **AlexZero / goodfeelings**, a GTA VI mod menu for the PS5.
Leonida's own translation rules require that these names are kept.

**Before any public release, this port needs permission from the Leonida author.**

The vehicle spawn takes Leonida's vehicle table (kVeh, menu 0xF1E30) and class table (kVehClass, menu 0xFA130): its 327 vehicles in 24 class pages and their order, its 41 English vehicle names, the spawn options (`spawnInside`, `deletePreviousSpawn`, `randomStyle`, `spawnCustomized`) and the 400 m of Aircraft spawn in the air.

## worldsmith

The darner integration (mod loading, game-image identification, the script-thread native bridge,
input handling and the overlay menu) follows **worldsmith by worldsmithh** and the worldsmith
contributors (GPL-3.0-or-later): https://git.gtahub.st/WorldSmith/WorldSmithTrainerVI (its old GitHub home is gone).

The script-task spawn and give path (Task 8s: `src/features/script_task.*`, Give all weapons) is ported from
worldsmith's `scriptspawn.rs` and `people.rs`, including its PIN / UNPIN functions, now found by signature.

The free mod shop (Vehicle Menu > Customize, Paint and Stance & wheels: `src/features/mod_shop*`,
`tools/mod_shop_sigs.py`, docs/mod-shop-map.md) ports worldsmith's car-look code from `spawn.rs` and
`scriptthread.rs`: the item install and slot remove, the look rebuild, the respray (palette and list-entry swap), the item
registry and appearance catalog reading, the livery and decal detection, the paint colour registry, the vehicle pool walk
and NO_RANDOM_SLOTS. Its functions and data are found by signatures made from worldsmith's addresses. The part names come
from Leonida's own table (LDT1 section 9, `src/features/leonida_tables/parts.h`), and the slot names from Leonida's slot table
(LeonidaLoader_v0.6.elf, `kSlotLabels` in `src/features/mod_shop_names.cpp`). Its Stock and Reset to stock take a part off
with the game's REMOVE_VEHICLE_CUSTOM_ITEM (ADD_VEHICLE_CUSTOM_ITEM is FIT_NITROUS): both names and hashes from worldsmith's
`core/data/1.0.2.1/public.tsv`, and the order (remove, re-read the list about 250 ms later, empty the slot only if a
part is still there) from its `custom.rs` `put`.

Drift mode (Vehicle Menu > Drift, `src/features/drift.cpp`) uses worldsmith's call shapes for SET_ENTITY_VELOCITY and
the force type of APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS (`toggles.rs`, lines 964-988). The drift model itself
(`src/features/drift_math.*`) is the port's own.

The phase 1 plumbing (docs/ws-phase1-plumbing-map.md) ports worldsmith's methods: the game-thread context (`gamethread.rs`,
`vmhook.rs`), hooked here at its callers; the entity pool layout and lookups (`game.rs`, `esp.rs`, `spawn.rs`, `shape.rs`,
`scriptthread.rs`); and the inventory transaction sequence (`garage.rs`, `wallet.rs`, `spawn.rs`). The files are
`src/core/entity_pools*`, `game_thread*`, `inventory*`, `tools/game_thread_sigs.py`, `tools/inventory_sigs.py` and
`docs/ws-phase1-plumbing-map.md`. The signatures are made from worldsmith's public addresses on our copy of build 1.0.2.1.

The vehicle spawn (Spawn Vehicle, Spawn a trailer, Delete previous spawn, Delete last spawned, Clone last car, Spawn saved car; `src/features/spawn.*`) uses worldsmith's `ScriptTasks`, its PIN / UNPIN functions, and the call shapes of `script_delete` and `seat_driver` (`spawn.rs`), with vicehook's create block (below). No game memory is written beyond PIN / UNPIN and no code is patched.

The worldsmith menu art is by **Cavs**; Yoobe Menu uses none of it.

The Worldsmith parity work (`docs/worldsmith-parity.md`) takes its feature list, methods and addresses from worldsmith
v2026.12.11 (commit 6b8a789, "Export worldsmith 91cae41"). worldsmith's notice is kept, unchanged, in
`NOTICES/worldsmith-NOTICE.md`, and the menu shows the credit under Settings Menu > Credits.

As worldsmith's notice requires, this credit is kept in the documentation and credits of every
copy, port or re-implementation of its code, addresses, signatures, methods or texts.

The phase 2 rows (`docs/ws-phase2-quick-wins-map.md`) port worldsmith's methods from `toggles.rs`, `wanted.rs`, `mission.rs`, `menu.rs`, `car.rs`, `spawn.rs` and `scriptspawn.rs`: the damage proofs, Stagger-proof, No fall damage, Fast health regen, Explosive ammo, No clip, the wanted-level clear and suspect stars, Lock doors, Indicators (hazards), Auto-repair, Teleport to objective, Go back / forward, Skip cutscenes, Auto-skip on fail and Skip checkpoint. No game memory is written and no code is patched.

## vicehook

The vehicle spawn's create block is **vicehook** by Ethan Aldrich (MIT, https://github.com/0x000NULL/vicehook): the model-mode
`VI_CREATE_VEHICLE_ASYNC` block (bytes +0x46 / +0x47 at 0, the token in cell 13), the rule that a task is released only
when it is done, and the 64-bit model keys (GET_ENTITY_MODEL and the spawn read the whole key). Its notes cite ScriptHook
VI's documentation (marked *(SHVI)* there); no code from ScriptHook VI is used. The licence and vicehook's NOTICE.md are kept, unchanged, in `NOTICES/vicehook-LICENSE.txt` and `NOTICES/vicehook-NOTICE.md`. vicehook's own notice (its `NOTICE.md`) lists its third-party material: the GTA VI NativeDB
(CC BY 4.0, credited under "ScriptHook VI NativeDB" below, a selection of entries used here as well), MinHook (BSD
2-Clause, not used or linked by Yoobe Menu), and the statement that it contains no game code, data or assets and is not
affiliated with Rockstar Games or Take-Two. The same applies here.

## Kerosene

The order of the vehicle spawn is from **Kerosene** by ACDevkit and the Kerosene contributors (MIT, https://github.com/ACDevkit/Kerosene):
stream the model first, seat the player and only then delete the old car, spawned cars as mission entities, and the
model-name cross-check. The licence is kept, unchanged, in `NOTICES/kerosene-LICENSE.txt`.

## gta6master

The identity of Leonida's vehicle tables (the kVeh / kVehClass layout and the MurmurHash3 model keys), the radians of
the heading, and the model-names cross-check are from **gta6master** by the gta6master contributors (MIT). The licence is
kept, unchanged, in `NOTICES/gta6master-LICENSE.txt`.

## ScriptHook VI NativeDB

GTA VI NativeDB from ScriptHook VI (https://github.com/modpapi/scripthook-vi), licensed under CC BY 4.0 (https://creativecommons.org/licenses/by/4.0/). Changed: a selection of entries was used. Drift mode also uses two entries the NativeDB marks inferred-high (SET_VEHICLE_FRICTION_OVERRIDE, IS_PED_ON_ANY_BIKE; `src/features/drift_hashes.h`), approved by the user and pending the in-game checks (docs/in-game-checks.md, Drift mode), and, on its Checks page only, two entries the NativeDB leaves unnamed (_0x119635536CC86D8E, _0x67096786675FFCB9), approved by the user for testing.
