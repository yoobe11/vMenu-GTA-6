# Leonida v0.6's soft swap: map

Source: the menu ELF inside `reference/leonida-v0.6/LeonidaLoader_v0.6.elf` (git-ignored). "menu 0x..." is a menu
vaddr (Ghidra address - 0x100000), at loader file offset vaddr + 0x4ff5d0 (`docs/leonida-tables.md`). Mapped
2026-12-09 from a capstone disassembly of the whole menu `.text`, read by hand. Every row below cites the
instructions it comes from. "ps5:0x..." is a native handler offset; a plain PS5 address such as `0xe961800` is an
absolute address in the PS5 game, which is not PIE. Spec: `docs/superpowers/specs/2026-12-09-soft-swap-design.md`.
Tasks 2-4 of `docs/superpowers/plans/2026-12-09-soft-swap.md` build from this file.

## In one paragraph

The soft swap gives the protagonist the **body the player has now**. You first become the model through Model
Changer. Then you switch on "Lucia plays as this model". Leonida writes **two data fields**:

- The game's model map entry for **Lucia's key** gets the body model's map value, so the game loads the body when
  it asks for Lucia.
- The body model's info `+0x60`, its u64 model key, gets **Lucia's key**, so the game's own "is this the
  protagonist?" test (info `+0x60` == Lucia's key) still passes.

Nothing is written when you switch it on. Leonida only fills a record, and its main tick writes the two fields on
every tick while the record is on. You then **load a save**, and the game makes Lucia from the rewritten map entry.

A third group of fields, the **voice fields**, is written in the same tick (see T3). There is no code patch and no
save write. Switching it off, a menu reload or unload, and the next menu start each put the old values back.

## The page

Player Model Menu > Soft swap (the story keeps working). Rows from the menu's page tree, in order:

| Row | Kind | Leonida's text / var |
|---|---|---|
| 1. | info | "Model Changer: pick a human" (menu 0xe77b1) |
| 2. | info | "Switch on Lucia or Jason" (menu 0xe8284) |
| 3. | info | "Load a save: the swap starts" (menu 0xdcf86) |
| Both | info | "repeat 1-2 for the other" (menu 0xddaaf) |
| Swap | header | - |
| Lucia plays as this model | toggle | var 0x136528 (index 0) |
| Jason plays as this model | toggle | var 0x13652c (index 1) |
| Keep the model's walk & voice | toggle | var 0x1399b4 |
| Status | info | text buffer var 0x1186c0, written by menu 0x60213 (it copies a message into the buffer) |

Protagonist index: 0 = Lucia, 1 = Jason. Evidence: menu 0x11d4-0x11ec picks "Lucia" when the index is 0. Menu
table 0xea750 (12-byte records: a u64 key, then a u32) holds Lucia's record at index 0 and Jason's at index 1:

| Index | Key (u64) | u32 |
|---|---|---|
| 0 (Lucia) | 0x6b13b6b43f959856 | 0xe472b687 |
| 1 (Jason) | 0xfbf1dae41545b75d | 0xae2449ef |

## Where the picked model comes from

It is **not a menu variable**. It is the model of the **player's current body**, read when the toggle is
processed:

- PLAYER_PED_ID (ps5:0x6c7c1d0, menu 0x5c598) gives the ped handle.
- PS5 game function 0xaccc70 (menu 0x5bae8, `jmp rax`) turns the handle into the entity.
- Entity `+0x20` is the model info (menu 0x66a3). Its `+0x60` is the model key (menu 0x16ab0).

So the source is whatever Model Changer (page 0x12) made the player become. Info row 1 says so, and refusal R3 below
refuses the swap while the player is still Lucia or Jason. For the port (plan Task 4), the equivalent is the key the
player is playing as through Model Changer's play-as now. It is not the last row picked on a list.

## The toggle and the pending action

`main tick` = menu function 0x50.

- Menu 0x1989-0x1a1f, for each index i in {0, 1}:
  - toggle `var 0x136528 + 4i`, shadow `var 0x139628 + 4i`, record `0x136450 + 0x48 * i`.
  - If the toggle differs from the shadow and no action is pending (var 0x139630 == 0): shadow = toggle, pending
    var 0x139630 = **9** if the toggle is on, else **10** (`cmp r8d, 1; adc r9d, 9`), and var 0x139634 = i.
  - Else, if nothing is pending, toggle == shadow and toggle != record.active: the toggle and the shadow are set to
    record.active. A refused switch-on therefore flips the toggle back off.
- The action waits, still pending, while var 0x136534 is set (menu 0x1a5a). It is then taken (pending cleared at
  0x1a67). It is dropped with Status "busy, try again" (menu 0x1ae7-0x1b11) in either case:
  - one of vars 0x1288e8, 0x128918, 0x128978, 0x128d60 is set: a model or outfit change is running (menu
    0x1aba-0x1ae1);
  - PLAYER_PED_ID gives no ped (menu 0x665e-0x6665).
- Menu 0x666b-0x6687: pending 9 runs the **switch-on** handler (menu 0x668d, continued at 0x16a7b, 0x21f86 and
  0x230ea). Pending 10 runs the **switch-off**, `0x60235(i)`, at menu 0x14da0.

## Targets

### Written

| Name | What it is in game terms | Width | Value read first (kept as the old value) | Value written | When | Menu read / write | How Leonida finds it on PS5 | On Xbox 1.0.2.1 |
|---|---|---|---|---|---|---|---|---|
| **T1 map slot** (the protagonist's model-key mapping) | The value the game's model map holds for the protagonist's key (Lucia: 0x6b13b6b43f959856). The low 22 bits are a model index into the model-info table (menu 0x5efe7 masks 0x3fffff). | u32 (whole value copied, upper bits included) | The protagonist's own map value, read at switch-on: menu 0x231a0 (`mov eax, [rax]`, rax = slot pointer [rsp+0xb0]), kept in record +0x20 | The **body model's** map value (its own key's slot, menu 0x231ae, record +0x24) | Main tick, every tick while record.active and PLAYER_PED_ID gives a ped. Written only if the slot differs and `0x5efe7(new, 1)` finds a model info for the new value (menu 0x10f7-0x1126). Not at switch-on. | read 0x231a0; write **0x1126** (`mov [r12], eax`); undo write **0x60cbb** | Fixed data at PS5 0xe961800, searched by menu 0x5ef7e(key). Bucket count u32 at 0xe961804. Bucket b = (key % count) at 0xe961800 + 0x58 * b: +0x0c entry count (u32), +0x10 pointer to u64 keys, +0x20 pointer to u32 values. Linear search for the key; returns &values[k]. | `Addresses::model_map` (signature `kSoftSwapModelByHash` + 0x20, `lea` in the game's lookup at RVA 0xbf810: map RVA 0x76d5cd0) and `model_map_count` (+ 0x09: u32 at RVA 0x76d5cd4). Same bucket layout as PS5. Before each write: the body's index is not in the second list of Lucia's bucket or of its own bucket, and its info resolves (R11 below). |
| **T2 model info +0x60** | The u64 model key inside the body model's model info (archetype), the info the player's body points to | u64 | The body's own key (menu 0x16ab0, record +0x10) | The protagonist's key (menu table 0xea750 + 12i, record +0x08) | Main tick, every tick while record.active: written if `[info+0x60] != record+0x08` (menu 0x112a-0x1138). Not at switch-on. | read 0x16ab0; write **0x1138** (`mov [rcx+0x60], rax`); undo write **0x60cd6** | The info pointer is the player body's entity `+0x20` at switch-on (see "Where the picked model comes from"), kept in record +0x40. | `Addresses::local_player` (signature `kSoftSwapLocalPlayer` + 0x1f: RVA 0xab56e38) holds the player's ped; ped `+0x20` = info; info `+0x60` = the u64 key. The game's own test at RVA 0x28bf990 reads this chain. |
| **T3 voice fields** (the walk & voice group) | Up to 8 fields of the body's model info that hold the protagonist's personality. Chosen at switch-on by comparing the body's info with the protagonist's info (see "Voice fields" below). | u32 or u64 per field | The body's own value of each field (voice record +0x28, at menu 0x23316) | var 0x1399b4 == 0 (the default): the **protagonist's** value (voice record +0x68). var 0x1399b4 == 1 ("Keep the model's walk & voice" on): the body's own value. | Main tick, every tick while record.active: `0x61017(i, var 0x1399b4)` at menu 0x113c-0x1145 writes each field that differs. | plan 0x2321e-0x23337; write **0x61077** (u64) / **0x61089** (u32); undo `0x61017(i, 1)` at 0x6025a | Offsets found at switch-on by scanning both infos (rule below). The protagonist's info is `0x5efe7(protagonist map value, 0)` (menu 0x2313f), else the protagonist ped's entity `+0x20` (menu 0x23151-0x2315d). | Not written on PC (ruling R7); not looked for. |

Leonida writes nothing else in game memory for the swap. Every store in these paths was checked:

- menu 0x10e2-0x145f, 0x16a7b-0x16c8c, 0x21f86-0x21fec, 0x22215-0x22250 (with its jump to 0x230ea), 0x230ea-0x23337,
  0x2341b-0x234d5 (0x21ff1-0x22210 lies between them but belongs to other features: the swap never reaches it);
- the helpers 0x60235, 0x60c5e, 0x61017, 0x61093, 0x61114, 0x620d7;
- the keep-look helper 0x61306.

Their other stores go to menu variables, the stack, and the loader's control page at 0x9200000000. That page is
not game memory: the loader maps it (`docs/leonida-features.md` intro). Persistence below.

### Read only (no write)

| Name | What it is | Width | Read at (menu) | How Leonida finds it on PS5 | Used for | On Xbox 1.0.2.1 |
|---|---|---|---|---|---|---|
| **player body info** | The model info of the player's current body | pointer | 0x66a3 (switch-on); 0x11b5 every 150 ticks (logged "soft swap %s: player body info %x is %s, protagonist map value %x (swap's %x)", menu 0x1211) | PLAYER_PED_ID -> PS5 game function 0xaccc70 -> entity `+0x20` | the swap's info (record +0x40); is the body still the swap's (menu 0x1222-0x129e) | `[local_player] + 0x20` (T2 row). No handle and no pool lookup. |
| **body's map slot** | The map value for the body's own key | u32 | 0x16bb9 (pointer), 0x231ae (value) | menu 0x5ef7e(body key) | the new value of T1; refusal R8 if it is missing | The map, as in T1: the body key's bucket, its value array entry. |
| **protagonist ped** | Lucia's body left behind when Model Changer made the player another model | pointer | 0x16b01-0x16b7b | Model Changer's kept original ped handle, var 0x128930 ("model state kept: orig %x", menu 0x27b75); else the ped from ps5:0x6c7c390 (argc 0). Of the two, the one whose info is index i by `+0x68` (0x5f096) is used. | refusal R7, the head, the voice source fallback | No target: the port takes the protagonist info from the map (next row). |
| **protagonist info** | Lucia's real model info | pointer | 0x2313f / 0x23159 | `0x5efe7(*protagonist slot, 0)`, else the protagonist ped `+0x20` | the voice-field scan | `model_info(value)`: index = value & 0x3fffff; bit `index` of `*[model_info_bits]` set (RVA 0x76d5cc0); then `*(*[model_info_table] + index * [model_info_stride])` (RVAs 0x76d5c98, 0x76d5ca0). The value is the protagonist's slot **before** T1 is written (the journaled old value). |
| **protagonist head** | A u32 item of the protagonist ped's current look | u32 | 0x231e9 (switch-on, record +0x34); 0x13b6 (main tick, on the body's ped) | PS5 game function 0x985520(ped `+0x9c`). In its result: the slot table at +0x160 / +0x168 (3 items per 0x78-byte group, 0x28 bytes each). Of the item whose descriptor has `+0x54 == 0x378ad10c`, the first u32 (menu 0x61262). | keep-look only: when the body's head item equals Lucia's, the game has put Lucia's look on the body (menu 0x13ae-0x13c4) | Not looked for (keep-look only). |
| **info +0x68** | A u32 name hash in model info: 0xe472b687 = Lucia, 0xae2449ef = Jason | u32 | 0x5f0bf (menu 0x5f096 returns 0, 1 or -1) | info pointer + 0x68 | which body is really a protagonist, independent of the +0x60 rename: refusals R3, R5, R7, and the undo guard of T2 | **Not confirmed** (R10 below): the substitute is used. |
| **VI-Patch swap state** | The loader's "Lucia replaced by" VI-Patch: 1 Mandy, 2 Vicky, 3 a model | u32 | 0x60c29 | loader control page 0x9200000848 (menu 0x60c1f) | refusals R5 and R6, and the log "VI-Patch swap %s" (menu 0x16c2b) | No target: the VI-Patch row is disabled on PC. |

## Order of events

**Switch on (pending 9, index i).** Each refusal R1-R8 below goes to menu 0x21ce1. It logs "soft swap refused: %s", puts
the message in Status (0x60213) and plays feedback 6 (menu 0x5c645). The toggle is then reset by the tick (see "The
toggle and the pending action"). The checks, in Leonida's order:

| # | Condition (menu) | Message |
|---|---|---|
| R0 | a model or outfit change is running, or no player ped (0x1aba-0x1ae1, 0x6665). Logged "outfits req %d refused: busy ...", not "soft swap refused" | "busy, try again" |
| R1 | record i already on (0x16c3d) | "already on (switch it off first)" |
| R2 | the body info is not a valid pointer, or its `+0x60` is 0 (0x16c55-0x16c6a) | "no player ped" |
| R3 | `0x5f096(body info) >= 0`: the body is Lucia or Jason by `+0x68` (0x16c70-0x16c85) | "change model first (you are Jason / Lucia)" |
| R4 | the other index's record is on with the same info (0x21f86-0x21fab, 0x22238) | "this model already plays Jason" (i = 0) / "this model already plays Lucia" (i = 1) |
| R5 | the body's `+0x60` is Lucia's or Jason's key although `+0x68` says it is not a protagonist (0x21fb1-0x21fec) | "this body is VI-Patch's Lucia" if the VI-Patch swap is on, else "body renamed: restart the game" |
| R6 | the VI-Patch swap is on and i = 0 (0x22215-0x22233) | "VI-Patch already replaces Lucia" |
| R7 | no protagonist ped (0x230ea-0x230f3, 0x233ea) | "Lucia not found: change model from her" / "Jason not found: change model from him" |
| R8 | the protagonist's or the body's map slot is not found (0x230f9-0x23118) | "model not in the game's model map" |

Then the record is filled (menu 0x2311e-0x23200, layout below) and the voice fields are planned (0x2321e-0x23337).
The record is saved to the control page (0x620d7, at 0x23422). Leonida logs "soft swap ON: %s %x -> body %x",
"soft swap ON: map slot %x: %x -> %x" and "soft swap ON: info %x +0x60: %x -> %x, protagonist head %x". Status is
"ON for Lucia: now load a save" ("ON for Jason: ..."), or "ON (voice not found): load a save" when no voice field was
found. **No game write happens here.**

**Main tick, each index i with record.active** (menu 0x10e2-0x145f; skipped if PLAYER_PED_ID gives no ped, menu
0xf92-0xf99):

1. T1: re-assert the map slot (0x10f7-0x1126).
2. T2: re-assert info `+0x60` (0x112a-0x1138).
3. T3: the voice fields, per var 0x1399b4 (0x113c-0x1145).
4. Every 150 ticks (frame counter var 0x11a348 against record +0x28):
   - call ps5:0x6cd1e10 with (body key, 0). Part F calls this handler "the request": it keeps the body model
     requested.
   - Read the player body info (above) and log it when it changes.
   - PC: ported (in-game fix 1) with the Xbox natives REQUEST_MODEL (0x9DB903CF05D701C5, key and false) and, for the
     log, `SoftSwap::Watch` ("soft swap watch: ..." lines in loader.log, on a change). The PS5 handler's identity is
     inferred from its purpose, not mapped; the first request is the first tick after a switch-on.
5. If the body is the swap's and no model or outfit change is running: **keep look** (0x61093, 0x61114, 0x61306).
   When the game puts the protagonist's outfit or head on the body, Leonida puts the body's own look back
   ("%s %s: protagonist / game outfit on the body, its own look back (%d items)", menu 0x61929). This goes through
   Leonida's outfit functions and natives (0x5f39c, ps5:0x6baeea0, ...), the same family as Lock outfit; it writes
   no game memory directly.
   PC: ported (in-game fix 2) through the outfit path (PlayerModels::Equipped / Wear), not Leonida's head read (PS5 game function 0x985520, not on PC): the body's face may stay the protagonist's. It needs the script-task functions, acts once per new body ped (a new player handle whose info is the body) and does not fight later outfit changes the game makes on the same ped. The game may save the worn outfit; keep-look now does this on PC too. The undo paths do no keep-look.

**Save load.** Nothing in Leonida runs on a save load. The user loads a save (info row 3); the game makes the
protagonist from the map, which T1 points at the body model. T1-T3 stay asserted by the tick.

## Record layouts (menu memory)

Swap record `0x136450 + 0x48 * i` (filled at menu 0x2311e-0x23200):

| Offset | Width | Content |
|---|---|---|
| +0x00 | u32 | active (set by `mov qword [r15], 1`; cleared at 0x60274) |
| +0x04 | u32 | keep-look state (0 at switch-on) |
| +0x08 | u64 | the protagonist's key: T2's new value and the map key of T1 |
| +0x10 | u64 | the body's own key: T2's old value; the request / release key |
| +0x18 | u64 | last handle seen by keep-look (0 at switch-on) |
| +0x20 | u32 | T1's old value (the protagonist's own map value) |
| +0x24 | u32 | T1's new value (the body's map value) |
| +0x28 | u32 | frame stamp of the 150-tick step |
| +0x30 | u32 | the protagonist's u32 from table 0xea750 (0xe472b687 for Lucia): keep-look's outfit-base lookup (menu 0x61093) |
| +0x34 | u32 | the protagonist head |
| +0x38, +0x3c | u32 | keep-look state |
| +0x40 | u64 | T2 / T3 target: the body's model info pointer |

Voice record `0x1399d0 + 0xa8 * i`:

| Offset | Content |
|---|---|
| +0x00 | count, at most 8 |
| +0x04 | u16 info offsets [8] |
| +0x14 | u16 widths [8] (4 or 8) |
| +0x28 | u64 body values [8] (old) |
| +0x68 | u64 protagonist values [8] (new) |

Keep-look store `0x139b30 + 0x800 * i` (its first qword is cleared at switch-on, menu 0x231e4).

## Voice fields (T3): how Leonida picks them

The scan runs at menu 0x2321e-0x23337. P is the protagonist's info, B is the body's info, and pers is
joaat("player_lucia") = 0xd058819f for Lucia, joaat("player_jason") = 0x072b3ff4 for Jason (menu 0x2322c-0x2323d).

For each offset off in 0, 4, ..., 0x3f8, while the count is below 8:

- Skip off = 0x60 and off = 0x68: `(off & 0x3f4) == 0x60`, menu 0x232a2-0x232ad.
- **u64 field**: take it if all of these hold:
  - off is 8-aligned;
  - B's u64 at off, masked with `~0x3ffff`, equals 0xb400000;
  - P's u64 at off is in [0xb410000, 0xb430000).

  These are pointers into a fixed PS5 game data range.
- **u32 field**: otherwise take it if P's u32 at off == pers, or if off == 0x17c (always taken, menu 0x232cc).
- Record the field: new = P's value, old = B's value, logged "soft swap voice: info +%x (%d B) %x -> %x".

If nothing is found, Leonida dumps both infos ("soft swap voice: personality %x not in the protagonist's model
info: dump", menu 0x234dc) and still switches on.

## PC page (in-game fix 3)
The map above is Leonida's own menu and stays as it is. The PC port's page is its own design, at the user's request
(2026-12-10): Character to change (Lucia / Jason; Jason is not on PC yet), Change into (a picker of Leonida's model
categories without the animals; it only stores the pick), Chosen, Swap now (then load a save), Undo swap, Keep the
model's walk & voice (greyed) and Status. Swap now chains the whole flow: it switches a swap that is on off, goes back to
your own character if you are borrowing a ped, plays as the chosen model (PlayerModels::PlayAs) and then runs the
switch-on above (R0 first; R9: the body is that ped). Undo swap is the Switch off below plus going back to your own
character. The main tick above is owned by Status, so it runs whenever the swap is on. The rows "1.", "2.", "3.",
"Both", "Lucia plays as this model" and "Jason plays as this model" of the table above are not on the PC page.

## Undo

- **Switch off** (pending 10, or a refusal-free off). `0x60235(i)` (menu 0x60235-0x602fb) does nothing but log
  "soft swap off: %s was not on" (Status "off (was not on)") unless the record is on. Otherwise:
  1. `0x61017(i, 1)`: the voice fields get the body's own values back.
  2. `0x60c5e(record+0x08, record+0x10, record+0x20, record+0x40)` (menu 0x60c5e-0x60ce8):
     - log "soft swap undo: map slot %x %x -> %x, info %x +0x60 %x -> %x";
     - **the slot of the protagonist's key gets the old value**, if the slot is found;
     - **info `+0x60` gets the body's key back**, only if it still holds the protagonist's key and `0x5f096(info)
       < 0` (the info is not a real protagonist by `+0x68`).
  3. The record goes off (0x60274). The control-page copy is cleared (0x620d7).
  4. ps5:0x6cd6590 is called through wrapper 0x5d01a with (body key, 0). It has the same key as the tick's request.
     Elsewhere this handler follows ps5:0x6cd1e10 with the same key (menu 0x2823b / 0x27fb0, 0x457c3 / 0x45843), so
     it is probably the release; it is not identified on PC.
     PC: ported (in-game fix 1) as SET_MODEL_AS_NO_LONGER_NEEDED (0xD742B065B5269106) with the body key only (PS5
     passes (key, 0)); chosen by purpose, so the identity is inferred. Called at every switch-off of a swap that was
     on, even when some fields were left (the request is ours). A menu reload or unload does not call it (no natives
     in CoreStop / UndoAll): the body model stays requested until the game drops it.
  5. Status "Lucia off (load your save)" / "Jason off (load your save)".
- **Menu reload / unload** (menu 0xf06-0xf53, every tick): when var 0x11a398 (unload requested) is set, each active
  record logs "soft swap: menu reload / unload, undoing it" and runs `0x60235(i)` as above.
- **Next menu start** (menu 0xd19-0xea4, once per menu image, flag var 0x139790):
  - At switch-on, `0x620d7(i)` stored the swap on the loader's control page: at 0x92000008d0 + 16i, the u64
    `0x535732 << 40 | voice count << 32 | old map value`; at 0x92000008d8 + 16i, the body's key. An older
    `SWP1` layout is converted first.
  - On the next start, each stored swap is undone with `0x60c5e(table key i, body key, old value, 0x5efe7(*slot of
    the body key, 0))`.
  - The voice fields are **not** restored then. Leonida logs "soft swap undo: %d voice fields of the earlier image not
    restored (restart the game)".
  - Status "off (earlier swap undone: load a save)".

Leonida's undo order at switch-off is T3 (0x6025a), then T1 (0x60cbb), then T2 (0x60cd6); the tick applies T1, T2,
T3. This is not a strict reverse, and it does not need to be: the three targets are independent fields, and each
undo writes back its own recorded old value.

## Other refusals tied to the swap

- **"Soft swap plays Lucia: switch it off first"** (menu 0x47428-0x47458). The VI-Patches row "Lucia replaced by"
  (var 0x184f94; Part C: disabled on PC, it needs a game-code patch) is set while Lucia's record is on. Leonida sets
  var 0x184f94 back to 0 and shows the message. On PC the row is disabled, so this never fires; keep it as a guard if
  that row is ever ported.
- **"Soft swap body: switch the swap off first"** (menu 0x91a-0x97a). On "favorite current model" (trigger var
  0x188e40), the current model resolves to table index 0 or 1 (Lucia or Jason), but `0x5f096(body info)` is not that
  index: the body is a renamed one, not the real protagonist. Leonida refuses to add it.
- The switch-on refusals R0-R8 above.

## Ties to the Xbox build (evidence for Task 2)

These are prior art and disassembly, not values for `src/`: Task 2 finds each by signature.

- **Map slot = the map that Worldsmith's `model_by_hash` reads.** Worldsmith calls Xbox RVA 0xbf810 as
  `lookup(key, &out, 0)` (spawn.rs:332-337). Its disassembly (capstone, `game_scarlett_master.exe`):
  - The bucket count is u32 at RVA 0x76d5cd4 (read at 0xbf819); the base is RVA 0x76d5cd0 (0xbf830).
  - The bucket is base + 0x58 * (key % count): +0x0c entry count, +0x10 key array (u64), +0x20 value array (u32).
  - It searches the keys linearly and writes the matching u32 value to `*out` (0xbf86b-0xbf8e7).

  This is the same layout as the PS5 map at 0xe961800 (menu 0x5ef7e). **T1 is that value array's entry for the
  protagonist's key.**

  One difference: with its third argument 0, the Xbox function also returns 0 when the value's index is in a second
  list: bucket +0x2c (u32 count) and bucket +0x30 (pointer to a u32 array). At 0xbf845, `lea rdx, [rdx + r10 + 8]`
  moves rdx to bucket + 8, so the reads `[rdx+0x24]` (0xbf884) and `[rdx+0x28]` (0xbf88f) are bucket +0x2c and
  +0x30; the compare loop is 0xbf8b1-0xbf8e0 (confirmed by Task 2: `mov ebx, [rdx+rsi]` at 0xbf8b1, back edge
  `jne 0xbf8b1` at 0xbf8e0; a hit jumps to 0xbf864, `xor eax, eax`, and `*out` is not written). Leonida's PS5 helper
  has no such check. What the list holds and what T1 must check: "On Xbox 1.0.2.1" below.
- **Map value -> model info = Worldsmith's model-info table.** `model_by_hash` tail-calls RVA 0x4e929d0, which:
  - masks the value with 0x3fffff;
  - tests the bitset at the pointer RVA 0x76d5cc0;
  - returns `table[index * stride]`: table pointer at RVA 0x76d5c98, stride u32 at RVA 0x76d5ca0.

  Worldsmith's `model_info` (spawn.rs:322-326) uses the same two globals (stride 8 assumed). PS5 menu 0x5efe7 does
  the same with 0xeb58078 (bitset), 0xeb58058 (table) and 0xeb58060 (stride). Worldsmith's `model_by_hash` returns
  `out & 0x3fffff` as the model index. So **the map value's low 22 bits are the index into Worldsmith's model-info
  table**.
- **Model info +0x60 = the u64 model key.**
  - Worldsmith reads entity `+0x20` -> info and info `+0x60` as the model key (people.rs:1110, spawn.rs:345,
    menu.rs:926). Leonida's PS5 code reads the same: menu 0x66a3, 0x16ab0.
  - The keys are the same values on both builds. Xbox `.text` has 0x6b13b6b43f959856 (Lucia) at 27 sites and
    0xfbf1dae41545b75d (Jason) at 20.
  - Xbox RVA 0x51b90 returns `info+0x60 == Lucia's key || == Jason's key`, and RVA 0x388500 maps a key to 0 / 1 / -1.
    **The game itself recognises its protagonist by info `+0x60`**: this is why T2 keeps the story working.
- **Voice fields.** Xbox `.text` has joaat("player_lucia") 0xd058819f at 9 sites and joaat("player_jason")
  0x072b3ff4 at 7, so the personality hashes exist on Xbox. The u64-field rule uses a fixed PS5 address range
  (0xb400000-0xb43ffff), which has no established Xbox equivalent.
- **info +0x68** (0xe472b687 / 0xae2449ef): **not confirmed on Xbox**. Neither constant appears as an immediate in
  Xbox `.text`, and Worldsmith never reads info `+0x68`.

## On Xbox 1.0.2.1 (Task 2)

Found 2026-12-10 by signature on `game_scarlett_master.exe` (read-only) and on darner's image, which keeps its section
RVAs. `python -I tools/soft_swap_sigs.py check <exe>` checks every row below. Every target is reached through a
RIP-relative load in the game's own code: the `Addresses` field holds the load's image offset, and `RipTarget(regions,
field, 3, 7)` gives the data offset. The RVAs are evidence; `src/` holds none.

| `Addresses` field | Signature (`sig::`) | Load at | Data RVA | Worldsmith cross-check |
|---|---|---|---|---|
| `model_map_count` | `kSoftSwapModelByHash` + 0x09 | 0xbf819 `mov r10d, [rip+...]` | 0x76d5cd4 (u32 bucket count) | the map + 4; the signature starts at 0xbf810 = Worldsmith's `model_by_hash` (spawn.rs:333): equal |
| `model_map` | `kSoftSwapModelByHash` + 0x20 | 0xbf830 `lea r10, [rip+...]` | 0x76d5cd0 (the map) | read in that function: equal |
| `model_info_bits` | `kSoftSwapModelInfo` + 0x0e | 0x4e929de | 0x76d5cc0 (pointer to the bitset) | spawn.rs:323: equal; the signature starts at 0x4e929d0 = `model_by_hash`'s tail-jump target: equal |
| `model_info_table` | `kSoftSwapModelInfo` + 0x26 | 0x4e929f6 | 0x76d5c98 (pointer to the info pointers) | spawn.rs:325: equal |
| `model_info_stride` | `kSoftSwapModelInfo` + 0x3d | 0x4e92a0d `imul ecx, [rip+...]` | 0x76d5ca0 (u32 stride) | the table + 8 (Worldsmith assumes stride 8): equal |
| `local_player` | `kSoftSwapLocalPlayer` + 0x1f | 0x28bf9af | 0xab56e38 (pointer to the player's ped) | build.rs:30 `local_player`: equal |

Each signature runs from a function's entry, with only the RIP displacements wildcarded. `kSoftSwapModelByHash`
(131 bytes) ends at the read of the second list's pointer (0xbf88f). `kSoftSwapModelInfo` (87) and
`kSoftSwapLocalPlayer` (83) are whole functions. So a match also pins the layout the port re-implements:

- **The map** (`kSoftSwapModelByHash`, RVA 0xbf810). Map +0 is the capacity and +4 the bucket count, both 10007
  (0x2717) after the game's init (RVA 0x26755e3, 0x1d2807b-0x1d280d7). Bucket b = map + 0x58 * (key % count):
  - +0x0c: u32 entry count;
  - +0x10: pointer to the u64 keys;
  - +0x20: pointer to the u32 values (T1 is the entry at the key's index);
  - +0x2c: u32 count of the second list;
  - +0x30: pointer to the second list, u32 values.

  Value -> info (`kSoftSwapModelInfo`, RVA 0x4e929d0): index = value & 0x3fffff (0x3fffff = none), the index's bit
  in the bitset, then `*(table + index * stride)`. This is the same as PS5 menu 0x5ef7e / 0x5efe7.
- **The player's ped.** The game's own test at RVA 0x28bf990 reads `[[local_player] + 0x20] + 0x60` and compares
  it with Jason's and Lucia's keys. The pointer is the ped entity itself:
  - +0x20 is its model info (this test);
  - +0x70 is its position (Worldsmith's `ENTITY_POS`; read 27 times right after a load of the global);
  - +0x9c is its handle (read 42 times right after a load).

  The game loads this global at about 1840 sites. **The port reads the player body info as `[[local_player] + 0x20]`**,
  with no PLAYER_PED_ID and no handle lookup. This keeps the whole swap in data reads, from any thread. The pointer
  can be 0 (the test above does not check it; the port must). Leonida's PS5 route (PLAYER_PED_ID, then game
  function 0xaccc70) is not used and was not checked.

**R11: the second list.** It holds the map values of the bucket's models that are registered but **not ready yet**:

- RVA 0x5247960 (one bucket's pending work) appends info `+0x5c`, the model's own map value, at 0x5247e32-0x5247e4e
  when 0x5248170(info) says so. It then marks the bucket in a bitset (RVA 0x77acce8).
- RVA 0x9dd416-0x9dd4da walks the marked buckets. It removes each value whose info's virtual call `+0x40` returns
  true, and unmarks the bucket once its list is empty.
- Unregistering a model (RVA 0x3d60f0) removes its key, its value and its second-list entry, and sets info `+0x5c`
  to 0x3fffff.

`model_by_hash(key, &out, 0)` therefore reports "no model" while the model's value is in **its key's bucket's**
second list. After T1, `model_by_hash(Lucia's key)` reads the body's value from Lucia's slot and then searches
**Lucia's bucket's** list for the body's index. So it fails only while the body's index is in that list: when the
body is still pending, and only if it was queued in Lucia's bucket. Without a check this is a rare case, not a block.
The swap must check, with data reads only:

- before switch-on and before each tick's re-assertion of T1, the body's index (value & 0x3fffff) is **not in the
  second list of Lucia's bucket**, nor in that of the body's own bucket (the body is ready);
- the body's value resolves to an info (bitset bit set, table entry not 0). This is Leonida's `0x5efe7(new, 1)` check
  before the write (menu 0x10f7-0x1126).

Otherwise it does not write (Status "busy, try again"), and it tries again on a later tick. No code patch is needed.

**R10: info +0x68 is not confirmed on Xbox.** Neither 0xe472b687 nor 0xae2449ef occurs anywhere in the executable,
in any section. No game code compares `+0x68` with them, the value must come from data at run time, and Worldsmith
never reads it. **The refusals (R3, R5, R7) and the T2 undo guard use the substitute** (Open questions): Lucia's and
Jason's real infos are `model_info(their slot values)`. Read them **before** T1 is written. Once T1 is in place,
Lucia's slot resolves to the body, so take Lucia's real info from the journaled old value of her slot.

## Stop questions

1. **Does the swap patch game code ("VI-Patch swap")? Is that patch needed for the look, or only for walk & voice?**
   No to both.
   - "VI-Patch swap %s" (menu 0x16c2b) prints the state of a **different feature**, the loader's VI-Patch "Lucia
     replaced by" (Off / Mandy / Vicky / a model). The soft swap **only reads** that state from the loader control
     page 0x9200000848 (menu 0x60c1f), to log it and to refuse (R5, R6). The patch belongs to VI-Patches Menu > Lucia
     replaced by (var 0x184f94), already disabled on PC as a code patch.
   - Every store in the soft-swap paths is listed under "Targets": none writes game code.
   - The look is T1 + T2 (data). Walk & voice is T3, also data (menu 0x61077 / 0x61089). It is not a code patch and
     needs no native: the natives the spec names for it, ps5:0x6cd1e10 / ps5:0x6c7c390, are linked to the row only
     because they run under the same guard. ps5:0x6cd1e10 is the model request (step 4 above). ps5:0x6c7c390 (argc
     0) gives a second ped handle: the "secondary" of the switch-on log (menu 0x16ad8), and the main tick's fallback
     when the player's body is not the swap's (menu 0x1233). T3 stays greyed because its field choice depends on PS5 data
     addresses (see Open questions), not because of a code patch. **Not a block.**
2. **Does it write saved data?** No.
   - The targets are the model map and model info: run-time tables the game builds from its data at start.
   - Leonida's own text says a restart restores what it could not undo: "... voice fields of the earlier image not
     restored (restart the game)" (menu 0xe5e). After switching off it asks you to "load your save".
   - Nothing in the swap paths writes a save buffer or calls a save function.
   - One indirect effect: the keep-look step changes the worn outfit through outfit functions, as Lock outfit does,
     and the game may save the worn outfit. This is not a memory write by the swap.
3. **Can every target be described well enough to find it on Xbox?** Yes for the look:
   - T1: the map, with the same layout and algorithm as Xbox `model_by_hash`.
   - T2: model info `+0x60`, tied to Worldsmith and the game's own check.
   - The reads it needs: entity `+0x20`, the info table.

   Not for T3 (voice fields: a PS5 address-range rule) or the head read (PS5 game function 0x985520, keep-look only).
   The head read is not on PC; the outfit part of keep-look is needed for the look (the in-game retest of fix 1 showed the game dressing the body in the protagonist's look) and is ported by the outfit. info `+0x68` is used by refusals R3, R5, R7 and the T2 undo guard, and is
   unconfirmed on Xbox; see Open questions for a substitute.

## Open questions

- **Walk & voice default.** In Leonida, T3 is written **by default**: var 0x1399b4 is 0 and in `.bss`, so the swapped
  body gets Lucia's voice fields. The toggle "Keep the model's walk & voice" on means *don't* copy. A PC port without
  T3 therefore behaves like that toggle **on**: the body keeps its own walk and voice. The spec's reason for greying
  the toggle (natives ps5:0x6cd1e10 / ps5:0x6c7c390) is not what the code shows. The real blocker is the PS5
  address-range rule for the u64 fields. The u32 fields (pers, +0x17c) could be found on Xbox only if the info layout
  matches, which is unconfirmed.
- **info +0x68 on Xbox.** Unconfirmed (Task 2, R10 above). A substitute that needs no `+0x68`: before any write,
  resolve Lucia's and Jason's real infos through the map (their keys -> values -> infos). A body is "really a
  protagonist" if its info pointer is one of them. **Decided by Task 2: the port uses the substitute.**
- **The second list in the Xbox lookup** (bucket +0x2c count, +0x30 pointer to a u32 array). **Answered by Task 2**
  (R11 above): it holds pending models' values. T1 needs a data-read check before each write, and no code patch.
- **Protagonist ped (R7).** Leonida refuses unless Lucia's original body is still in the world. It finds it by var
  0x128930, the ped Model Changer keeps, or by ps5:0x6c7c390. The port's Model Changer play-as must keep an
  equivalent, or the port must take the protagonist info from the map instead. That would keep R7 only as "the
  protagonist's key has a map slot".
- **Keep-look.** Not mapped as a memory target: it uses outfit functions and natives. Ported (in-game fix 2): the retest showed the wrong
  look without it. The face (the head read) is the open in-game check.
- **Release native.** ps5:0x6cd6590 is called at switch-off with the body's key, probably the release of the model
  request; it is not identified on PC. Task 3 may skip the request and the release if the body stays loaded, or use
  the port's own model request.
- **Persistence.** Leonida keeps a copy on the loader page so the next menu image can undo after a reload without an
  unload. On PC the DLL's unload path undoes. Task 3 decides whether a hot reload can skip that path.
- **Timing.** Tick-rate re-assertion (T1 and T2 on every tick) is Leonida's way. It is not known whether the game ever
  rewrites these fields on its own.
