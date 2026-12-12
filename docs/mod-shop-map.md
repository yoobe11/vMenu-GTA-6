# Mod shop (Vehicle Menu > Customize, Paint, Stance & wheels): map

Source: Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later), `reference/worldsmith-src` at ef4f3ca, files
`core/src/spawn.rs`, `core/src/garage.rs`, `core/src/menu.rs`, `core/src/car.rs`, `core/src/scriptthread.rs`; the
Xbox executable of build 1.0.2.1 (`game_scarlett_master.exe`, read in place); the ScriptHook VI NativeDB
(`reference/scripthook-vi-nativedb`, Part F trust rule); Leonida v0.6's LDT1 table (`docs/leonida-tables.md`,
section 9). Mapped 2026-12-11 by scripts in the session scratchpad (not shipped). Every RVA below is evidence only:
the port finds each one by signature (`src/core/addresses.cpp`) and never carries an RVA.

## In one paragraph

On this build a car's look is **a list of item definitions** on the car's item component. Body parts, rims, tyres,
steering wheels, liveries and the paint are all items. The game's mod shop changes that list. Worldsmith does the
same with four game functions: it finds the car's component, **installs** an item definition (the game replaces the
item in the same slot), **removes** a slot, and **rebuilds** the look. Which items fit a car comes from the game's
per-model **appearance catalog** (item hash, slot hash), which Worldsmith finds by scanning loaded model data for
two object types. Paint is different: Worldsmith **writes** a sibling definition pointer into the component's list
(a direct memory write), then rebuilds. There is **no trusted native** for any of this, and Worldsmith has **no
path** for stance (ride height, camber, track width, rim and wheel size), light tints, neon, pearl/flake or
performance levels.

## Natives (step 1, "prefer a native")

NativeDB 1.0.2.1, every entry whose name mentions mods, colours, paint, livery, wheels, tint, neon, preset,
customization. **None is trusted** (Part F), so none may be used:

| Hash | NativeDB name | Confidence | argc |
|---|---|---|---|
| 0x3A33F4F946FA55EE | SET_VEHICLE_MOD_KIT | inferred-medium | 3 |
| 0x9CD285459F2C40F9 | GET_VEHICLE_COLOURS | inferred-medium | 4 |
| 0xED2A9000E44053EB | GET_NUMBER_OF_VEHICLE_COLOURS | inferred-medium | 2 |
| 0x2D3301DFFC5A2B99 | SUPPRESS_NEONS_ON_VEHICLE | inferred-medium | 3 |
| 0x2D591A002FDD2F1D | RESET_VEHICLE_WHEELS | inferred-medium | 3 |
| 0xDAE82BAE3137EEBD | IS_VEHICLE_EXTRA_TURNED_ON | inferred-medium | 3 |
| 0x5F92584040AFFA8B | _GET_VEHICLE_CUSTOMIZATION_VALUE_BY_KEY | scout-high | 3 |
| 0x6641A3E95C5A9BCF | _APPLY_VEHICLE_PRESET_BY_HASH | vi-natives | 3 |
| 0xF572D40E6E37C972 | (unnamed; Worldsmith names it SET_VEHICLE_TINT_RGB but never calls it) | unnamed | 5 |

No SET_VEHICLE_MOD, SET_VEHICLE_COLOURS, SET_VEHICLE_LIVERY, SET_VEHICLE_WHEEL_TYPE, tint or neon setter exists in
the trusted set. Also no trusted text-label native, so the game's own display names cannot be read (see "Slots and
names").

Worldsmith-named natives that touch a car's saved look (named by Worldsmith, "unnamed" in NativeDB):
0xB06B500DCD937238 (`add_record`: (car, 1) -> record key), 0x2EC787B5B6839B3A (`link_record`),
0xDE70272384A816A7 (`apply_record`: applies a saved record's look to a car). Used only by Worldsmith's garage.

## Game functions (Worldsmith's calls)

All run on Worldsmith's **game (main) thread** (`gamethread::call`), not its script thread. See "Thread" below.

| Name | RVA | Arguments (Worldsmith) | Returns | Worldsmith source | .pdata | Signature (unique in the executable sections) |
|---|---|---|---|---|---|---|
| vehicle item component | 0x04E68150 | (u32 entity id = entity +0x9c) | component pointer (0 = none) | spawn.rs install_items, respray, clear_slot | leaf, no record | `89 C8 25 00 00 3E 00 3D 00 00 04 00 75 3A 81 E1 FF FF 01 00 0F AF 0D ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 83 C1 1E` |
| install item | 0x03D1E560 | (component, item definition, u32 more = 1 while more items follow in a batch else 0, 0) | u64 (unused) | spawn.rs install_items / install_item | 0x449 bytes | `41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 58 04 00 00 48 89 CE` |
| remove slot | 0x004691A0 | (component, u32 slot) | - | spawn.rs remove_def | 0x298 bytes | `41 57 41 56 41 55 41 54 56 57 55 53 48 83 EC 68 44 8B A1 04 03 00 00` |
| rebuild look | 0x0082C970 | (component + 0x10, vehicle, 0xb, component + 0x60) | u64 (unused) | spawn.rs rebuild_look, respray | 0x7ed bytes | `55 41 57 41 56 41 55 41 54 56 57 53 B8 38 10 00 00` |
| entity -> script handle | 0x002A6520 | (entity, out u64[2], 2) | - | scriptthread.rs handle_of | 0xa0 bytes | `41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6` |
| slot of key | 0x00019DA0 | (u32 key, out u32 slot) | - | spawn.rs remove_def | - | **not needed**: it is `mov [rdx], ecx; ret`, the slot equals the key |

## Data the port reads (found through a RIP-relative load in game code)

| Name | Data RVA | Anchor function | Load | Signature (from the anchor start) |
|---|---|---|---|---|
| item registry pointer | 0x0AB83EB8 | 0x00EEB840 | +0x19, `mov r10, [rip+d]` (7 bytes, disp at 3) | `41 56 56 57 55 53 48 81 EC 80 00 00 00 C5 F8 29 7C 24 70 C5 F8 29 74 24 60 4C 8B 15 ?? ?? ?? ??` |
| item pool pointer | 0x0AB83EC0 | 0x00081790 | +0x81, `mov rdx, [rip+d]` | `41 57 41 56 41 54 56 57 53 48 83 EC 28 85 C9 0F 84 ?? ?? ?? ?? 48 8B 15 ?? ?? ?? ??` |
| paint colour registry pointer | 0x0A922F70 | 0x032DABC0 | +0x2e, `mov rsi, [rip+d]` | `41 57 41 56 56 57 53 48 83 EC 20 48 89 CE B9 98 00 00 00` |
| entity pools | 0x0ABBE7C0 | 0x000028D0 | +0xb9, `lea r9, [rip+d]` | `56 57 53 48 83 EC 20 44 0F B6 81 B0 00 00 00` |
| appearance object type (vtable) | 0x063E3020 | 0x057ED280 | +0x6, `lea rax, [rip+d]` | `56 57 48 83 EC 28 48 8D 05 ?? ?? ?? ?? 48 89 01 C7 81 C4 00 00 00 00 00 00 00` |
| catalog entry type 1 (vtable) | 0x063E2240 | 0x057EA660 | +0x9, `lea r8, [rip+d]` | 160 bytes from the start, running into the next function (92 and 96 bytes matched its twin too) |
| catalog entry type 2 (vtable) | 0x063E21F0 | its second reference (0x05A0A5D6) | +0x3, `lea rdx, [rip+d]` | solved: `48 89 C8 48 8D 15 ?? ?? ?? ?? C5 F8 57 C0 48 89 10 C5 FC 11 40 08 66 C7 40 28 00 00 C7 40 2A FF 00 00 00` |
| decal value type (vtable) | 0x063E1150 | its one reference (0x05A5224C, no .pdata record) | +0x0, `lea` | solved: 72 bytes from the lea (34 bytes matched twice); only used to label a livery "decal" |

Each signature above was counted over the executable sections with rel32 and RIP displacements wildcarded and
matches exactly once; each load decodes to Worldsmith's RVA. They are in `src/core/addresses.cpp` (`kModShop*`);
`python -I tools/mod_shop_sigs.py check <exe>` re-checks all 13 (all `ok` on this build), and
`tests/mod_shop_test.cpp` (ModShop.RealImageMatchesWorldsmith) does the same when LEONIDA_GAME_IMAGE is set.

## Structures (offsets Worldsmith reads; the port only reads them)

- **Vehicle entity:** `+0x20` model info (its `+0x60`: u64 model key), `+0x9c` u32 entity id (input of the
  component lookup).
- **Item component:** `+0x304` u32 count, `+0x308` pointer to an array of item definition pointers (the installed
  look). `+0x10` and `+0x60` are passed to the rebuild.
- **Item definition** (stride 0x80 inside the pool): `+0x10` -> key record (its `+0xc`: u32 slot key), `+0x20` u32
  item hash, `+0x2c` u32 value count, `+0x30` -> array of value entries (each `+0x10` -> value `v`). A paint value
  `v` has `+0x10` u32 value type (0xA16130B6, 0x7ED76B9F or 0x4C440679) and `+0x14` u32 colour/finish hash; the
  game keeps sibling values in a table of stride 0x38 (colour) or 0x20 (finish).
- **Item registry:** `*registry` = reg; `reg+0x14` u32 n, `reg+0x18` -> u32 offsets; definition = `*pool + offset`.
- **Paint colour registry:** same shape; definition `+0x20` hash, `+0x28` u16 (0xFFFF for a plain colour), `+0x2c`
  RGBA.
- **Appearance object** (vtable 0x063E3020): `+0x18` u64 model key, `+0x28` u32 n, `+0x30` -> u32 item hashes (every
  item that fits that model). **Catalog entry** (vtable 0x063E2240 or 0x063E21F0): `+0x8` u32 item hash, `+0xc` u32
  slot hash. Worldsmith finds both by scanning the memory blocks that hold item values (VirtualQuery over their
  allocation bases), once, read only.
- **Vehicle pool:** `*(entity_pools + 2*8)`: `+0` storage, `+0x8` u32 element size, `+0xc` u32 count, `+0x28` ->
  u32 flags, `+0x30` u32 occupied mask. A script handle becomes an entity by walking this pool and comparing
  `entity -> script handle` (Worldsmith `vehicle_of_handle`).

## Slots and names

Slot hashes are `joaat` of plain words. Matched offline: `livery` 0x805D8F10, `tracker` 0x8C570222, `wheels`
0x975AC445, `chassis` 0xD418625E (Worldsmith: the "whole look" slot), `plate_text` 0xA622A940. Worldsmith's other
"never randomize" slots (0x57F3C1F7, 0x5F826643, 0x6E24E5B7, 0x6BB95519, 0x080C1E2A, 0x93F5716C, 0xD450D996,
0x6387AEDF) are not named yet.

**Option names come from Leonida itself.** LDT1 section 9 (`vehicle_parts`, 3,568 records, key + English label) is
keyed by the game's item hash: `joaat("buccaneer_exhaust_mu_18")` = 0x0025DEA7 = the key of "Buccaneer Exhaust Mu
18". It covers body parts (bumpers, spoilers, splitters, bonnets, exhausts, roofs, seats, steering wheels), 546 rims
("Rim Race 33") and 51 tyres, plus 933 damage meshes ("Dmg", not shop parts). It has **no** paint, livery, trim,
engine, brakes, transmission, suspension, armour or turbo names. A slot is named from its options' labels (second
word: Bumf -> Front bumper, Bumr -> Rear bumper, Stwheel -> Steering wheel, Rim -> Wheels...), else from the matched
slot words above, else "Slot 0x...".

**Names recovered from hashes (in-game test fix, 2026-12-11).** Leonida's labels are the game's internal names,
prettified: 3,519 of its 3,568 keys are `joaat` of the label lower-cased with `_` and a 1- or 2-digit number
(`comet7_bumf_offr_04a` = 0x7AC793B4). Slots are named the same way. The in-game log of a Comet7 gave these slot
words: `bumper_f` 0xE7A4B1F5, `bumper_r` 0x8D48FD33, `spoiler` 0x8CB81681, `bonnet` 0x659DA09B, `splitter`
0x473DDC0C, `exhaust` 0x80116E55, `interior_rollcage` 0x75705483. Still unnamed there: 0x46268FEE (35 parts, none
with the car's word), 0x9BBFB64C, 0x6AE72F96, 0xB341236F. `mod_shop_names.cpp` recovers the parts Leonida does not
name by hashing `<car>_<part>_<n>` and `<car>_<part>_<tag>_<n>` (and the same without a car word) over the words of
Leonida's labels (178 car words, 71 part words plus a few more, 66 tags; numbers 0-99 as 1, 01, 01a, 1a, 01b); for
example `comet7_exhaust_histr_19` (0xCD4DC89F) and `comet7_splitter_histr_20` (0x493FBD40). A name is shown only when
its hash matches.

**Slot labels come from Leonida's slot table first.** LeonidaLoader_v0.6.elf holds a table of 117 rows (u32 slot hash,
u16 offset of its label in a string block starting "Rims\0Tyres", u8 group, u8 flags; groups 0 wheels, 1 body, 2
lights, 3 paint, livery and stickers, 4 performance, 5 interior, 6 other): `body_kit` 0x9BBFB64C "Body kit",
`roof_attachments` 0xFF4FB4A6, `bonnet_catches` 0x0796D948, `induction` 0xDA2AA669, `truckbed` 0x1C9DD6FE, `radio`
0x6E24E5B7, `towhook` 0x93F5716C, the stickers slots and the rest (`mod_shop_names.cpp` kSlotLabels). Slots it does
not list, named by hashing word lists after the in-game dump of a Primo (2026-12-11): `stickers_door_logos`
0x080C1E2A, `stickers_windscreen_sunstrip` 0x6AE72F96, `stickers_body_main` 0xF665AA7A, `propset_interior` 0xAC89920D,
`propset_interior_seat` 0x4ACFF0EB, `propset_interior_door` 0xFC3062EC, `plate_base` 0xE6190438. 0x46268FEE (parts
shared by many cars, none with a car word; 35 on a Comet7, 9 on a Primo) is the game's "Customizable liveries" (paint
stripes: long stripe, twin stripe, white stripe, accent line, luxury stripes; the user saw it in the game's own mod
shop, 2026-12-12); its options stay unnamed (which item is which stripe is not known). Still unnamed: Worldsmith's
0x57F3C1F7, 0x5F826643, 0x6BB95519, 0xD450D996, 0x6387AEDF. A slot nothing names is shown as "More parts 0x... (N
parts)".

**Shops.** The word between a part's part word and its number is its shop tag (`offr` in `comet7_bumf_offr_04a`).
The in-game test showed an `offr` part is a bumper bar. It was first thought to be Rideout Customs'; that was wrong: the
`offr` parts are sold by shop #41, One-Eyed Willie's Auto Shop (`docs/mod-shop-shops-plan.md`). The game's real shop sets
are read now (where they sit in memory: `docs/mod-shop-shops-map.md`; the shop table and plan: `docs/mod-shop-shops-plan.md`),
and Customize is listed by those shops. A car or bike shop's page also lists the standard parts every such shop sells
(the car's standard layer, shop 11 / 16, `PageShops`; Ruling R16b, 2026-12-13), in the slot's game order; its Max upgrades
still takes only the shop's own parts (R13). The tag grouping described here is the older design. The other tags (`histr`, `mu`, ...)
were never tied to a shop by name. Customize then put a part's shop group after its name and had one Max upgrades row per group, since parts of different shops can take each
other off (the second Max upgrades of that test still installed 6 parts: they replace each other). Customize's "Write
part data to the log" writes each part's definition, key record and catalog entries (raw bytes) to the core log, to
find where the game keeps a part's shop.

**Stock after another change.** In that test the `offr` (One-Eyed Willie's) bumper bar took the stock bumper off, and Stock on the bar's
slot (empty at stock) only emptied it: the car had no bumper. Stock now also puts back every stock part whose slot was
left empty by another change.

**Stock undoes everything a fit added** (2026-12-12, Furia and Banshee: Stock after Lights front 1, wheel Option 1 or a
bonnet said `emptied`, yet the part stayed, even after the car streamed out and back). Working hypothesis: one install
can add more than the chosen definition (a companion whose slot is another slot), and Stock only emptied the picked
slot. Each fit now records the definitions it added to the list (list before / after the install, logged as `list n ->
m; added <def>=<item>@<slot>; removed ...`), merged per slot; the slot's Stock empties the own slot of each of them
still on the car and not stock, then puts back stock parts whose slot is empty, and logs `mod shop: stock check:` (the
list against the stock snapshot: `matches stock`, or `extra ...; missing ...`). Reset to stock also empties the slot of
any non-stock definition left after its first pass (a second definition in a slot stock has filled) and logs the same
check. Same game calls as before (install, remove slot, rebuild); no new memory write. Guards: never slot 0, the
respray slot or a NO_RANDOM_SLOTS slot but the wheels; never a painted entry; never a slot holding a part the user
fitted there on purpose (logged `kept <slot> (fitted on purpose)`), and a part fitted on purpose leaves every other
slot's record; nothing is recorded when a list read is empty, and nothing is removed with an empty stock snapshot.
Reset installs with "more to come" and rebuilds once; it never empties a protected slot, and with no record of the stock parts (empty snapshot) it leaves every part as it is (paint still goes back). The record lives with the car in the menu's memory: a car that
streams out is forgotten, so press Stock before driving away. After Max upgrades a per-slot Stock may show `extra`; Reset
to stock returns the whole car.

**Stock and Reset use the game's own remove** (Ruling R17, 2026-12-13; docs/mod-shop-rims-map.md Q2). The part still
showed after Stock, even after the car streamed out and back: remove-slot (0x004691A0) and the rebuild are not on the
game's path. The game's shops take a part off with the native REMOVE_VEHICLE_CUSTOM_ITEM (0xBAF45734DD937C4E, `(car,
item hash)`, no result; Worldsmith-named in `public.tsv`, unnamed in the NativeDB), which queues the definition for
removal, takes its child items too and marks the look for update. Stock and Reset now call it, on the script thread
like FIT_NITROUS, with the item hash that is on the car (definition +0x20) for each definition they take off: the
slot's non-stock parts (in a slot stock fills, the stock part is then installed as before), the companions its fits
added, and for Reset every non-stock definition. All the guards above stay. No rebuild follows a game remove (the
game's shops call no refresh). About 250 ms later (`kRemoveCheckMs`, a later Pump through the script tasks' After,
never a sleep) the shop re-reads the same car's list (same handle and vehicle; otherwise `check of the game's remove:
the car changed or is gone; nothing done`) and logs who took each part off: `mod shop: stock via game remove: <a> off by
REMOVE, <b> replaced by the stock part's install` (the list is read right after the removes and again after the
installs; `; <c> still listed` when some are). A part still listed is logged `mod shop: REMOVE left <def>=<item>@<slot>
on; used remove-slot` and its slot is emptied the old way, unless something new is in that slot since the installs (a
later fit): `mod shop: slot <slot> changed since Stock; left as it is`. Any other definition that left the list (a
child item REMOVE took along) is logged `mod shop: REMOVE also took <def>=<item>@<slot> off` (with `(stock)`,
`(protected slot)`, `(painted)` or `(fitted on purpose)`); then the stock parts whose slot is empty are put back (a
non-stock child is not) and the stock check line follows (it comes from the later check now). While a check is pending,
a new stock snapshot of that car (after Reset) leaves out the parts on their way off. A slot is taken off either all
with the game's remove or all the old way: a slot with a definition whose item hash reads 0 or not at all, or every
slot once the native is refused, goes the old way at once, and the log says why. No new memory write. The stock part goes
back with the install function, not ADD_VEHICLE_CUSTOM_ITEM: Stock knows its definition from the snapshot, Reset
batches its installs with one rebuild, and ADD ends in the same install function anyway. In-game check pending
(docs/in-game-checks.md, Mod shop: real shops).

## Each path

| Feature | How (Worldsmith) | Calls | Memory write? | Port verdict |
|---|---|---|---|---|
| Parts / mod slots (Customize) | catalog for the car's model, grouped by slot; install one item | component, install | no | **can work** |
| "Stock" in a slot | take the slot's non-stock parts and each companion its fits added off with the game's REMOVE_VEHICLE_CUSTOM_ITEM (`custom.rs` `put`), put back the item the car had before the menu touched it; re-read 250 ms later and remove the slot (`remove_part`, `clear_slot`) for a part still there | component, REMOVE native, install, remove slot and rebuild as the fallback | no | **can work** |
| Upgrades: engine, brakes, transmission, suspension, armour, turbo | **none**. Worldsmith's "Max out upgrades" fills every slot with a random part and re-paints | - | - | **no evidence** these exist as items or levels on this build (not in Leonida's names, not in Worldsmith) |
| Nitrous | already ported (HAS_NITROUS / FIT_NITROUS, Worldsmith kit 0x587B20F4) | - | - | unchanged |
| Paint colour (Colour, Respray colours, Rainbow) | `respray`: for each installed definition with a paint value, swap the list entry to the sibling definition whose value has the target colour, then rebuild | component, rebuild | **yes**: writes a definition pointer into the component's list | **can work only with your OK for this write** |
| Primary vs secondary | same tables; Worldsmith changes all three paint value types at once | - | yes | which type is primary / secondary is **not known**; needs one in-game dump |
| Finish (gloss, matte, ...) | `respray` with stride 0x20 | component, rebuild | yes | can work with your OK; the game's finish order vs Leonida's 7 names is **not known** (in-game check) |
| Paint types (pearl, flake) | none | - | - | **cannot** (no path) |
| Respray colours (by name) | paint colour registry gives index, hash, RGB; no names | - | yes (the respray) | can work with your OK; rows show the colour as RGB, not a name |
| Wraps & liveries | items of the `livery` slot from the catalog; clear the slot for none | component, install, remove, rebuild | no | **can work**; names "Livery 1..n" (no names in Leonida's table) |
| Body trim (gold, carbon) | none; no slot identified | - | - | **cannot** yet |
| Wheels (Wheel design) | items of the `wheels` slot (rims; Leonida names them) | component, install | no | **can work** |
| Stance: ride height, camber, track width, rim size, wheel size/width (front/rear) | none | - | - | **cannot** (no native, no Worldsmith path) |
| Light tints, neon | none (0xF572D40E6E37C972 is named SET_VEHICLE_TINT_RGB but never called; its meaning is unproven) | - | - | **cannot** |
| Reset to stock | not in Worldsmith; built from the above: remember the car's definition list before the first change, then restore it | component, remove, install, rebuild (+ the paint write if paint changed) | only for paint | **can work** for everything this menu can change |

## Does a change stick?

The calls above change the **live car only**. Worldsmith's garage shows how the game keeps a look: an owned car is
an **inventory item**, and its parts are child items (parent = the car item, with a slot). Worldsmith adds them
through the inventory transaction functions (`garage.rs create_item / remove_item`: 0x050AB0D0, 0x02EC2410,
0x02EBA520, 0x015A4F20, 0x00BFE920, 0x00DAABA0, 0x01D82990) and the game re-applies a saved record's look when the
car is brought back (`apply_record` 0xDE70272384A816A7). A real mod-shop purchase is very likely that inventory
change. Writing inventory items **changes saved progress**, which the project keeps greyed (2026-12-07 ruling), so
the plan keeps changes live only: they last while the car exists, and an owned car called back from a garage comes
back as last saved. To be confirmed in game.

## Thread

Worldsmith calls every function above on the **game's main thread** (its own hook at 0x051F20F0), never on its
script thread. The port has only the script thread (the native queue and Pump). Plan: call them inside Pump, and
log once whether the script thread is the window's thread (GetWindowThreadProcessId of the game window): if it is,
it is the main thread and this is Worldsmith's context. If it is not, calling there may race the game; the fallback
is a main-thread hook like Worldsmith's (a new code patch, which needs your OK).

## Credits

Every function, offset, slot and value type above is Worldsmith's (worldsmith by worldsmithh, GPL-3.0-or-later; see
`CREDITS.md`). Part names: Leonida v0.6's own LDT1 table. Slot-word matches and the section 9 key match: this map.
