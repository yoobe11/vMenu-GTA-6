# Leonida v0.6's data table (LDT1): map

Source: `reference/leonida-v0.6/LeonidaLoader_v0.6.elf` (git-ignored; SHA-256
`C4024DA2A8E6E1958FB61C83DE31E1427DDCE7D9740F81F20DB515CD6A8DCCF0`). LDT1 sits at loader file offset 0xc7ac70,
size 0xAD200. The menu ELF that reads it is embedded in the same loader at file offset 0x4fe5d0; "menu 0x..." below
is a menu vaddr (Ghidra address - 0x100000, as in `docs/leonida-features.md`), at loader file offset vaddr +
0x4ff5d0. Offsets "LDT1 0x..." count from the start of LDT1. Mapped 2026-12-09 from the menu's code (capstone
disassembly of the menu ELF, `tools/leonida_calls.py` call data); nothing here is inferred from labels alone.

Reader: `tools/leonida_tables.py` (stdlib only). `python -I tools/leonida_tables.py map <loader elf>` prints one line
per section; `load_ldt1`, `parse_header` and `read_records` give the records with the field names used below.

## How the menu gets LDT1

The menu cannot open files; the loader's helper serves LDT1 ("data.bin") to it one 0x200-byte block at a time
through the helper box. The menu caches 24 blocks (ids at menu var 0x1240c0, data at 0x1210c0, one 0x200-byte slot
each). A block is requested as id 0x1000000 | (block number + 1).

- **Header check** (menu 0x46b0c-0x46b44): once block 0 is in, the menu compares its first 12 bytes with `LDT1`,
  0xAD200 and 0x824f60f1. On a match var 0x121078 = 1 (tables on); otherwise -1 and the log line
  `data: data.bin sum %x, this image %x: differs, tables off`. Pages then show "Data file differs (send the
  matching loader)" or "Data not available (needs LeonidaLoader)" (menu 0x5bf0b-0x5bf56).
- **Record lookup** `lookup(section, key)` (menu 0x5bc3a): the menu does not read the LDT1 header for this. It has
  its own copy of the layout: a table at menu 0xf1dc0 (10 bytes per section: u16 start block, u16 block count,
  u16 index into menu 0xf0820, u8 fixed size, u8 string count, u8 keyed flag, u8 0) and, at menu 0xf0820, the
  first key of every block (checked: all 1,384 entries equal the first key of the matching LDT1 block). It binary
  searches the section's first keys for the block (menu 0x5bca5-0x5bcc6), then walks the block's records: a record's
  key is its leading u32 in a keyed section, else its index in the section (sections 2..6: `cmp r14d, 5` with r14d
  = section - 2, menu 0x5bd8b-0x5bd9f). To step over a record it adds the fixed size, then skips that many
  NUL-terminated strings (menu 0x5bdb0-0x5bdec). It returns a pointer to the record's fixed part.
- `string(section, record, n)` (menu 0x5bee5) skips the fixed part and n strings. `get_label(dst, section, key)`
  (menu 0x5bbd8) copies string 0 (up to 0x50 bytes).

## Header (block 0)

| LDT1 offset | Type | Value | Meaning |
|---|---|---|---|
| 0x00 | char[4] | `LDT1` | magic (menu 0x46b20) |
| 0x04 | u32 | 0xAD200 | LDT1 size in bytes (menu 0x46b36) |
| 0x08 | u32 | 0x824f60f1 | data sum: the menu only compares it with its own constant (menu 0x46b0c); how it is computed is not identified (it is not CRC-32 of the rest) |
| 0x0c | u32 | 0x200 | block size |
| 0x10 | u32 | 10 | section count |
| 0x14 | 10 x (u32, u32) | see below | per section: start block, block count. Blocks are 0x200 bytes, so a section starts at LDT1 offset start * 0x200. The ten sections are contiguous and end exactly at block 0x569 = 0xAD200 / 0x200. |
| 0x64..0x1ff | | 0 | padding |

The pairs are (start block, block count), not (count, start) as first noted in the design: (1, 0x29d),
(0x29e, 0x3e), (0x2dc, 0x9c), (0x378, 0x4d), (0x3c5, 0x50), (0x415, 0x3e), (0x453, 0x39), (0x48c, 0x14),
(0x4a0, 0x0d), (0x4ad, 0xbc). The menu's table at 0xf1dc0 holds the same starts and counts.

## Blocks and records

Every block after the header: u16 record count, the records packed back to back, zero padding to 0x200. A record
never crosses a block (checked: every block's records end inside it and its padding is zero). A record is a fixed
part followed by NUL-terminated strings. The strings are **UTF-8**: all 24,432 records decode as strict UTF-8, and
the non-ASCII labels are Spanish, French and German letters, for example "Martez Empeños" (place 836, bytes
`c3 b1` for "ñ"), "Casa de Empeño", "José Bermúdez" (model 197), "Vice City Club de Fútbol". There are no control
characters. Keys in keyed sections are unique and ascending.

## Sections

| # | Kind (tool) | LDT1 offset | Blocks | Records | Fixed part | Strings | Keyed | Read by (menu page) | Extracted by this plan |
|---|---|---|---|---|---|---|---|---|---|
| 0 | outfit_items | 0x000200 | 0x29d | 12,352 | 8 | 1 | yes | page 0x17 (Outfit Changer item list) | no |
| 1 | ready_outfits | 0x053c00 | 0x3e | 1,404 | 8 | 1 | yes | page 0x14 (Outfit presets > Jason / Lucia > Ready outfits) | no |
| 2 | places | 0x05b800 | 0x9c | 1,563 | 24 | 2 | no | page 0xd (Places categories, Strip clubs, Nightclubs) | yes |
| 3 | secrets | 0x06f000 | 0x4d | 566 | 24 | 2 | no | page 0xf (Secrets categories) | yes |
| 4 | models | 0x078a00 | 0x50 | 1,664 | 4 | 1 | no | page 0x12 (Model Changer, Bodyguard Pick model), page 0x4b (Peds & animals) | yes (labels; keys from the menu image) |
| 5 | blips | 0x082a00 | 0x3e | 1,609 | 0 | 1 | no | page 0x7 (Debug Menu > Textures > Blips), page 0x45 labels (Map locations) | no |
| 6 | textures | 0x08a600 | 0x39 | 887 | 8 | 1 | no | page 0x9 (Debug Menu > Textures > Images, one dictionary) | no |
| 7 | screen_effects | 0x091800 | 0x14 | 377 | 4 | 1 | yes | page 0x23 (Screen effects, Camera & grading, Fog & haze, UFO effects) | no |
| 8 | outfit_variants | 0x094000 | 0x0d | 442 | 4 | 1 | yes | outfit item label builder (menu 0x5e151), page 0x17 | no |
| 9 | vehicle_parts | 0x095a00 | 0xbc | 3,568 | 4 | 1 | yes | page 0x29 (Vehicle Menu > Paint > Paint types, Respray colours, Wraps & liveries, Body trim) | no |

"Fixed part" is in bytes; "Keyed" means the fixed part starts with the u32 key. The "map" output of the tool
(2026-12-09) agrees with this table:

```
0	outfit_items	0x000200	12352	""	"Hat Cap Casual 006 003 185"
1	ready_outfits	0x053c00	1404	"Meet the Heders 000"	"Slam Dunk 00"
2	places	0x05b800	1563	"Delights Cabaret"	"LPL Substation - Wild Hog Point"
3	secrets	0x06f000	566	"Angel (bronze)"	"Viewpoints (viewpoint, 189 m)"
4	models	0x078a00	1664	"Lucia Caminos"	"Yoga Sport (F)"
5	blips	0x082a00	1609	"blip_ambient_store_gun_range"	"blip_ambient_sound"
6	textures	0x08a600	887	"switch_jason"	"vit_tulip_id"
7	screen_effects	0x091800	377	"Access HighContrast"	"Pitch black"
8	outfit_variants	0x094000	442	"Bra Alt Dress"	"Natural"
9	vehicle_parts	0x095a00	3568	"Buccaneer Exhaust Mu 18"	"Futo Exhaust Histr 33"
```

Page ids are the menu's (page table at menu 0xbe400, 16 bytes per page: static rows pointer, row count; a page
with no static rows is built at run time by menu 0x9f705, which dispatches pages 2..0x41 through the jump table at
menu 0xd5424). Unless a page has its own count, its row count is the page table's second field (menu 0xa531a,
0xa5096): 50 for page 0xc, 26 for page 0xe, 18 for page 0x11. A submenu row is type 1 with the target page in
byte 1 and its parameter in the u32 at +4.

**Text hashes.** Several sections carry u32 game text hashes. The menu passes them to a game-text cache
(menu 0x5e695): when the game resolves the hash, the menu shows the game's text; otherwise it shows the LDT1 string.
The LDT1 string is the English label Leonida falls back to; the port has no game-text lookup and shows it.

### Section 0: outfit_items

| Field | Type | Offset |
|---|---|---|
| key | u32 | 0 |
| text_hash | u32 | 4 |
| label | UTF-8, NUL-terminated | 8 |

Read by `lookup(0, key)` at menu 0x5e36a in the outfit item label builder (menu 0x5e151; text_hash first, through
game function 0x3d1dc90 or the text cache, then label), called from page 0x17's rows (menu 0xa2aca; action 0x13,
keys from the run-time item list at menu var 0x1415d0) and from menu 0x27335. 1,482 records have an empty label and
a nonzero text_hash: their names exist only as game text.
Hand-decoded (R2): first record at LDT1 0x202 (block 0x200 holds 0x12 records): key 0x0006A39A, text_hash
0xDB5C677A, label "" (empty); second record at LDT1 0x20B: key 0x0008A1AE, text_hash 0, label
"Jacket Bomber 004 001 002".
Not extracted: its page dresses the player in outfit items, which needs natives this plan does not add (design
non-goal), and its keys come from a run-time list.

### Section 1: ready_outfits

Fields as section 0 (key u32 at 0, text_hash u32 at 4, label at 8).
Read by page 0x14 (menu 0xa2638-0xa2679: action 0x11, `lookup(1, key)` at menu 0xa266b with the key from the
run-time list at menu var 0x185390, 32 bytes per entry). Page 0x14 is "Ready outfits" under Player Model Menu >
Outfit presets > Jason / Lucia (static rows on pages 0xc4, 0xc5, 0xfc).
Hand-decoded (R2): first record at LDT1 0x53C02 (block holds 0x18 records): key 0x00057EC3, text_hash 0, label
"Meet the Heders 000".
Not extracted: putting on an outfit needs natives this plan does not add.

### Section 2: places

| Field | Type | Offset | Evidence |
|---|---|---|---|
| x | f32 | 0x00 | teleport helper menu 0x5cd5a reads +0, +4, +8 as x, y, z and logs `tp to %d %d` (menu 0x5ed44) |
| y | f32 | 0x04 | same |
| z | f32 | 0x08 | same; z > -99999.0 (menu 0x5cd74, constant menu 0xd3878): teleport to x, y with probe z + 2.0 and hold z + 1.0 (menu 0x5cd7e-0x5cd86); z <= -99999.0: ground probe path (menu 0x5c598, probe 1000.0, hold 40.0). 16 places have z = -100000.0, at or below the threshold. |
| f32_0c | f32 | 0x0c | passed as the 4th float to menu 0x5ed17 (menu 0x5cdef), stored in var 0x128780 (menu 0x5ed75) and sent as arg 4 of ps5:0x6b753e0 (argc 8, Leonida call at menu 0x5e851). Role not proven (values: -pi..pi, or 1.0e9 in 1,159 records). |
| text_hash | u32 | 0x10 | label builder menu 0xa61e3 (game text A) |
| text_hash2 | u32 | 0x14 | label builder menu 0xa61e3 (game text B) |
| label | UTF-8 | 0x18 | string 0: the full English label |
| suffix | UTF-8 | after label | string 1: appended after the game text (for example "#1"); empty in 1,326 records |

**Page 0xd.** Places (page 0xc; rows built at menu 0xa290d) lists the 50 place categories; row i is a submenu to
page 0xd with parameter i. Teleport Menu's static rows "Strip clubs" and "Nightclubs" on page 0xb (rows 7
and 8, counting from 0) are submenus to page 0xd with parameters 0 and 1. Entering page 0xd stores the parameter in var
0x185088 (menu 0x4b220; the submenu switch reads the target page from row byte 1 and the parameter from the row's
u32 at +4, menu 0x4a8ab-0x4a8b2). Page 0xd has `category.count` rows (menu 0xa4ef2-0xa4f04). Row r (menu
0xa2a29-0xa2a56): action 0xd, parameter = `category.start + r`, label = `a61e3(2, parameter)`. Row 0 is the category's
first record: the page has no leading rows.

**Label** (menu 0xa61e3): when text_hash is nonzero and resolves, and text_hash2 is 0 or resolves: game text A,
then " - " and game text B if any, then " " and the suffix if nonempty; otherwise string 0. In the port: string 0.

**Action 0xd** (action jump table menu 0xd56c0; menu 0xab87d-0xab8d6): `lookup(2, parameter)` (menu 0xab890,
section 2 because the action id is not 0xe), copies the 24-byte fixed part to var 0x1288c0 (x, y, z, f32_0c) and
0x1288d4 (the two text hashes), and sets the pending teleport var 0x1287dc = 0xd. The tick then calls the teleport
helper menu 0x5cd5a with var 0x1288c0 (menu 0x292d2-0x292e5, pending 0xd or 0xe).

**Category table** (menu image, not LDT1): menu 0x102510, 12 bytes per category: u32 (not read by pages 0xc
and 0xd), u16 start record at +4, u16 count at +6, u32 text hash at +8 (category name as game text, menu 0xa2952 ->
0xa61c5). Name: menu string pool 0x1035c0 + u16 offset from menu 0x103ba0 + 2i. 50 categories, tiling records 0..1562
exactly. Category 0 "Strip Clubs" = records 0..3, category 1 "Nightclubs" = records 4..12. Category row label =
name + " (" + count + ")" (menu 0xa295f-0xa297f, 0xa0f0c-0xa0f21). Several menu names contain `&amp;` (for example
"Bars &amp; Clubs"), as stored in the menu image.

Hand-decoded (R2): first record at LDT1 0x5B802 (block holds 0x0C records): x bits 0xC5C6C04C = -6360.0371f,
y 0x45604F2B = 3588.948f, z 0x41000000 = 8.0f, f32_0c 0x3FCEE632 = 1.6164f, text_hash 0x263E0D6A, text_hash2 0,
label "Delights Cabaret", suffix "".
Extracted: backs Teleport Menu > Places, Strip clubs and Nightclubs, whose action is a teleport the port has; which
entries work is decided per entry by the teleport rules (Task 3).

### Section 3: secrets

Fields as section 2 (x, y, z, f32_0c, text_hash, text_hash2, label, suffix); every record has a suffix (for
example "(bronze)", "(viewpoint, 189 m)"). No record has z <= -99999.0; f32_0c is 0..2pi, or 1.0e9 in 221
records.

**Page 0xf.** Secrets (page 0xe; rows built at menu 0xa273e) lists the 26 secret categories; row i is a submenu to page
0xf with parameter i; entering page 0xf stores it in var 0x18508c (menu 0x4b1dd). Page 0xf has `category.count`
rows (menu 0xa4eb5). Row r (menu 0xa40e8-0xa410d): action 0xe, parameter = `category.start + r`, label =
`a61e3(3, parameter)`. Action 0xe is the same handler as 0xd with `lookup(3, ...)` (menu 0xab882-0xab890) and
pending teleport 0xe.

**Category table**: menu 0x102770, same 12-byte layout; names at 0x1035c0 + u16 from menu 0x103c10 + 2i. 26
categories tiling records 0..565 (first "Cards: America's Next Top Hooker Trading Cards", last "Viewpoints").
Category 14's name is non-ASCII ("Cards: Vice City Club de Fútbol", UTF-8 in the menu image).

Hand-decoded (R2): first record at LDT1 0x6F002 (block holds 0x0A records): x 0xC610F9CB = -9278.448f,
y 0x4574C791 = 3916.4729f, z 0x407B3333 = 3.925f, f32_0c 0x4077F9F0 = 3.87463f, text_hash 0xF68342DB, text_hash2 0,
label "Angel (bronze)", suffix "(bronze)".
Extracted: backs Teleport Menu > Secrets, same action and rules as places.

### Section 4: models

| Field | Type | Offset |
|---|---|---|
| text_hash | u32 | 0 (nonzero in 279 records) |
| label | UTF-8 | 4 |

The record index is the **model index** 0..1663. The 64-bit model key is **not in LDT1**: it is in the menu image,
table menu 0xea750 (loader file offset 0x5e9d20), 1,664 entries of 12 bytes: u64 model key at +0, u32 at +8
(compared after a joaat-style finalisation at menu 0x8f8f-0x8fad; not needed here). All 1,664 keys are nonzero and
unique.

**Model Changer and Bodyguard Pick model (page 0x11 -> 0x12).** Player Model Menu > Model Changer and Bodyguard
Menu > Pick model (Model Changer list) are both submenus to page 0x11 (page 0x13 row 1, page 0x42 row 12). Page
0x11 has 18 rows: row 0 is "Favorites (" (submenu to page 0x4f, menu 0xa3149), rows 1..17 are submenus to page 0x12
with parameter row - 1 (menu 0xa2438-0xa24a0), labelled with the model category names. Entering page 0x12 stores
the parameter in var 0x185090 (menu 0x4b212). Page 0x12 has `category.count` rows (menu 0xa4ee2). Row r (menu
0xa401e-0xa4046): action 0x10, parameter = model index = `category.start + r`. Label (menu 0xa4510-0xa4579):
"* " first when the model is a favourite (menu 0xa4522), then the game text for text_hash when it resolves (menu
0xa4563), else LDT1 string 0.

**Action 0x10** (menu 0xabb4e-0xabb83, 0xac028-0xac05f): when page 0x42 (Bodyguard Menu) is on the menu stack
(var 0x18a2d0, depth 0x18a2c4), it calls menu 0x6adcf (bodyguard model pick: var 0x1192c8 = model index, var
0x1192cc = 6); otherwise it sets the pending play-as var 0x12897c = model index and var 0x128978 = 2.
- **Play-as**: the tick reads var 0x12897c and, for index 0..0x67f, takes the key as the qword at menu 0xea750 +
  12 * index (menu 0x27eb0-0x27ec2), logs `model req %d idx %d model %x` (menu 0x2813f), and passes it as arg 0 of
  ps5:0x6cd1c90 and ps5:0x6cd2250 (argc 2, Leonida calls at menu 0x2824a and 0x2825b; `tools/leonida_calls.py` lists
  `[var 0x12897c * 12 + menu 0xea750]` among the values arg 0 can take there) and of ps5:0x6cd1e10 (menu 0x2828d).
- **Bodyguards**: the key is the qword at menu 0xea750 + 12 * var 0x1192c8 (menu 0x6a0ff-0x6a11a), stored in var
  0x151978. Task 4 (read by hand): the guard spawn menu 0x6a033 passes it to ps5:0x6cd1e10 (key, 0), argc 2, at
  menu 0x6a18a (the call the spooner's helper menu 0x65d1c makes at 0x65d54) and, from var 0x151978, to the
  spooner's ped-make helpers menu 0x5d082 / 0x5d11c / 0x5ce1b (menu 0x2e2e0 / 0x2e382 / 0x2e396); so Pick model
  is enabled with the port's SpawnPed (bodyguard.cpp).

**Peds & animals (page 0x4a -> 0x4b).** Object Spooner Menu > Spawn Entity Into World > Peds & animals is a submenu
to page 0x4a (page 0x5b row 5). Page 0x4a has 17 rows (menu 0xa54ff), the model categories (menu 0xa154d,
submenu to page 0x4b with parameter = row); entering page 0x4b stores it in var 0x1850c0 if below 17 (menu
0x4ace3-0x4aceb). Page 0x4b has `category.count` rows (menu 0xa5503). Row r (menu 0xa17ad-0xa17e0): action 0x37,
parameter = 0x200000 + `category.start + r`, label = `get_label(4, model index)` (menu 0x5ba9e: LDT1 string 0,
no game text, no favourite mark). Action 0x37 stores the parameter in the spooner command var 0x146b90
(menu 0xab958); the spooner (menu 0x6ad0, command kept at [rsp+0xf0], menu 0x6d79, 0x858e) takes command - 0x200000
as the model index when it is 0..0x67f, reads the key at menu 0xea750 + 12 * index (menu 0x8f35-0x8f5e) and passes
it to the ped spawn helper menu 0x65d1c (Leonida call at menu 0x65d54, ps5:0x6cd1e10 argc 2, arg 0 = the key).

**Category table**: menu 0xfb5e0, same 12-byte layout (here the u32 at +0 is read: page 0x4a finds a category's
name by it, menu 0xa155e / 0xa69ed); names at 0x1035c0 + u16 from menu 0x1040c0 + 2i. 17
categories tiling model indexes 0..1663: Main Characters (0, 2), Story Characters (2, 389), Animals: Dogs (391,
43), Animals: Cats (434, 7), Animals: Birds (441, 68), Animals: Fish &amp; Sea Life (509, 64), Animals: Reptiles
&amp; Amphibians (573, 34), Animals: Farm (607, 12), Animals: Wild (619, 33), Police &amp; Uniformed Services
(652, 151), Emergency Services (803, 16), Gangs (819, 62), Workers: Shops &amp; Venues (881, 272), Workers: Other
Jobs (1153, 94), Beach &amp; Tourists (1247, 165), Pedestrians: Men (1412, 133), Pedestrians: Women (1545, 119)
(start, count).

**Model keys proven** (the code path above holds for every index; these three pairs are checked against Worldsmith):

| Worldsmith model | Key | Model index | Menu table address | LDT1 section 4 label | Category |
|---|---|---|---|---|---|
| Mandy | 0x95460BFDB3907738 | 243 | menu 0xeb2b4 | "Mandy" | Story Characters |
| Vicki | 0x63073D1EE4A0783A | 374 | menu 0xeb8d8 | "Vicki" | Story Characters |
| soldier (people.rs SOLDIER) | 0x3FDCA8BFD9F800AE | 672 | menu 0xec6d0 | "Navy Combat (M)" | Police &amp; Uniformed Services |

The key table at loader file offset 0x5e9d20 is byte-identical to the menu's 0xea750 (the loader's embedded menu
copy). The ped model names near loader 0xa4fdf2 were not needed; none of them hashes (joaat) to the u32 at +8.

Hand-decoded (R2): first record at LDT1 0x78A02 (block holds 0x21 records): text_hash 0x2562D88F, label
"Lucia Caminos"; its key (menu 0xea750, index 0) is 0x6B13B6B43F959856, the same constant the play-as code tests at
menu 0x28095.
Extracted (labels from LDT1, keys from the menu table): backs Model Changer, Peds & animals and Bodyguard Pick
model (Task 4); the actions are the port's existing play-as and SpawnPed (controller ruling R12).

### Section 5: blips

One string (label), no fixed part; 402 records have an empty label.
Read through `lookup(5, index)` (menu 0xa640f). Page 0x7 (Debug Menu > Textures > Blips, menu 0xa4090): row r ->
index u16 at menu 0x1040f0 + 2r. Page 0x45 (Teleport Menu > Map locations): rows come from a run-time list (menu
var 0x1853f0, 12 bytes per entry, count var 0x185094) that the tick fills from game memory (menu 0x4812f-0x48231:
game data through menu 0x5b09c, called with 0xeb69488, and 0x5eea4; position at +0xd0; ordered by distance);
the label is `lookup(5, i)` with i found by menu 0xa641c / 0x7550d in the menu's blip table menu 0xfd0d0, minus a
known prefix (menu 0x9fab2, strings at menu 0x104ebc).
Hand-decoded (R2): first record at LDT1 0x82A02 (block holds 0x1A records): label "blip_ambient_store_gun_range".
Not extracted: Map locations takes its places and coordinates from the game at run time (memory reads the port
does not do); LDT1 gives only the icon names. Debug texture pages need texture natives.

### Section 6: textures

| Field | Type | Offset |
|---|---|---|
| u32_0 | u32 | 0 |
| u16_4 | u16 | 4 |
| u16_6 | u16 | 6 |
| label | UTF-8 | 8 |

Read by page 0x9 (menu 0xa2870-0xa2890 -> menu 0xa6164): row r -> `lookup(6, dictionary.start + r)` with the
dictionary from menu table 0xd0df0 (24 bytes per entry, u16 start at +0x10, u16 count at +0x12) selected by var
0x185084; the 8-byte fixed part is copied out (menu 0xa61b1). Page 0x9 is opened from page 0x8 (Debug Menu >
Textures > Images, menu 0xa380b). The fixed fields' roles are not traced (u16_4 / u16_6 look like sizes: 172, 64).
Hand-decoded (R2): first record at LDT1 0x8A602 (block holds 0x18 records): u32_0 0x42004F53, u16_4 0x00AC,
u16_6 0x00AC, label "switch_jason".
Not extracted: drawing game textures needs natives this plan does not add.

### Section 7: screen_effects

Fields: key u32 at 0, label at 4.
Read by page 0x23 (menu 0xa2840-0xa2866): `get_label(7, key)` with the key from the per-list key array of menu
table 0xd17f0 (24 bytes per list) selected by var 0x1850b0. Page 0x23 is Misc Menu > View & Camera > Post Effects
Camera Menu > Screen effects / Camera & grading / Fog & haze, and Fun Menu > Alien & UFO > UFO effects (static
rows on pages 0x22 and 0xbe, parameters 0..3).
Hand-decoded (R2): first record at LDT1 0x91802 (block holds 0x15 records): key 0, label "Access HighContrast".
Not extracted: no post-effect native is named (Part F).

### Section 8: outfit_variants

Fields: key u32 at 0, label at 4.
Read by `lookup(8, key)` in menu 0x5e0e4 (returns string 0), called by the outfit item label builder (menu
0x5e4a5, inside menu 0x5e151) and by the tick (menu 0x2718b). Its role inside the outfit label is not traced.
Hand-decoded (R2): first record at LDT1 0x94002 (block holds 0x24 records): key 0x008CBE03, label "Bra Alt Dress".
Not extracted: outfit pages need natives this plan does not add.

### Section 9: vehicle_parts

Fields: key u32 at 0, label at 4.
Read by page 0x29 (menu 0xa2d32-0xa2d7d -> 0xa3ae2 -> `lookup(9, key)` at menu 0xa3dea, string 0 at 0xa3dff), the
key from the run-time list at menu var 0x1415d0 (the vehicle's available parts). Page 0x29 is opened from Vehicle
Menu > Paint (Paint types, Respray colours, Wraps & liveries, Body trim; static rows on page 0x2a, parameters 114,
115, 84, 116).
Hand-decoded (R2): first record at LDT1 0x95A02 (block holds 0x12 records): key 0x0025DEA7, label
"Buccaneer Exhaust Mu 18".
Extracted for the mod shop: `leonida_tables.py gen` writes `src/features/leonida_tables/parts.h` (`kVehicleParts`,
3,568 records sorted by key; keys unique). The mod shop names the game's part items from it (Customize, Wheel design,
Wraps & liveries); the item hashes themselves come from the game at run time (docs/mod-shop-map.md).

## Pages expected by the design, and what backs them

| Page (Part C) | Menu page | Backed by | Action | In scope |
|---|---|---|---|---|
| Teleport Menu > Places | 0xc -> 0xd | section 2 + category table menu 0x102510 | teleport (action 0xd) | yes |
| Teleport Menu > Strip clubs | 0xd, parameter 0 | section 2 records 0..3 | teleport (action 0xd) | yes |
| Teleport Menu > Nightclubs | 0xd, parameter 1 | section 2 records 4..12 | teleport (action 0xd) | yes |
| Teleport Menu > Secrets | 0xe -> 0xf | section 3 + category table menu 0x102770 | teleport (action 0xe) | yes |
| Teleport Menu > Map locations (clubs, stores ...) | 0x45 | run-time list from game memory; section 5 names only | teleport to a game-memory position | no: needs memory reads |
| Player Model Menu > Model Changer | 0x11 -> 0x12 | section 4 labels + key table menu 0xea750 + category table menu 0xfb5e0 | play-as (action 0x10) | yes |
| Object Spooner Menu > Spawn Entity Into World > Peds & animals | 0x4a -> 0x4b | same as Model Changer | spawn ped (action 0x37, spooner command 0x200000 + index) | yes |
| Bodyguard Menu > Pick model (Model Changer list) | 0x11 -> 0x12 (page 0x42 on the stack) | same as Model Changer | bodyguard model pick (menu 0x6adcf) | yes (Task 4) |
