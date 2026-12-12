# Character mask: map (Phase 1 research)

Goal (brief: `.superpowers/sdd/2026-12-09-soft-swap/mask-research-brief.md`): Lucia *looks* like another character
(for example Mandy) and stays Lucia in every other way: voice, lines, story, missions, cutscenes, phone, saves,
animations, walk, lip sync. Only the head, hair, body and clothes change, and the mask stays on until "Remove mask"
or an unload.

Research only. Nothing here was run in the game and no game memory was written. Sources: the Xbox 1.0.2.1 image
`game_scarlett_master.exe` (read-only; Python 3.13 + capstone 5 over the file), `reference/worldsmith-src/` (commit
ef4f3ca), the ScriptHook VI NativeDB (`tools/nativedb.py`), `docs/soft-swap-map.md` and the in-game log of
2026-12-10 (`CNF-Larp-Community\mods\leonida\loader.log`).

Credit: the appearance functions, offsets and outfit natives below were first used by **worldsmith by worldsmithh**
and the worldsmith contributors (GPL-3.0-or-later, https://git.gtahub.st/WorldSmith/WorldSmithTrainerVI). Every
"outfit.rs", "character.rs", "swap.rs" or "body.rs" reference is to that source. Natives cite the NativeDB (CC BY 4.0).

Marks: **confirmed** (read in code or a log), **likely** (follows from code but not seen working), **unknown**
(needs an in-game probe; the probe is named). "RVA 0x..." is an RVA in the Xbox image (base 0x140000000), given with
a short signature where it matters. RVAs are evidence for this doc, never values for `src/`.

---

## Summary

1. **GTA VI has no GTA V-style "component variation".** A ped's whole look (head, hair, naked body pieces and
   clothes) is a **list of kits** in a per-ped *appearance* record. A kit is a global item (kit hash + variant
   hash) from one game-wide catalogue. Kits are **not** numbered per model, so a kit of Mandy's can be put on
   Lucia. (confirmed in code; worldsmith already does it with clothes and body pieces.)
2. **The head is a kit too**, in the slot named "heads", and so are the body pieces ("bodyuppers", "bodylowers",
   "bodygenitals" ...). The skin tone is read from a tag on the ped, or else from the head. (confirmed in code) The
   hair is very likely a kit as well; its slot name was not found in code. (likely)
3. **So a mask does not need a model swap.** Lucia keeps her own model, so her skeleton, walk, animations, voice
   and story stay hers by construction. Only her kit list is replaced by Mandy's.
4. **Recommended: "look transplant".** Read Mandy's full kit list once, then put it on Lucia's ped with
   worldsmith's kit natives. A small watchdog puts it back each time the game rebuilds or re-dresses Lucia. Pure
   game API plus data reads: no code patch and no model-map write. The soft swap must be off.
5. **What a perfect mask needs that is still unknown:**
   - whether Mandy's head kit uses the same face rig as Lucia's (lip sync and expressions);
   - whether cutscenes dress Lucia separately;
   - whether the game saves the worn head into the save.

   Each has a read-only probe (end of this doc). Until those come back, a **perfect** mask cannot be promised. A
   very good one (clothes, hair, body, very likely the face) looks possible. It would show a short flicker of
   Lucia's own look after each rebuild.

---

## Recommendation

**Method: look transplant (kits), re-applied by a watchdog.** The soft swap (T1/T2) stays off.

What it does:

- Once: take a Mandy ped (one spawned for this, or the Model Changer one). Read her kit list: each item's slot,
  kit and variant, plus her tag list (tone). Store it as a "look" (memory and a small file).
- Before the first apply, store Lucia's own kit list the same way. It is the undo for "Remove mask".
- Apply: for each of Mandy's kits, run REQUEST_OUTFIT_FOR_PED_FROM_KIT on Lucia's ped as an OUTFIT_TASK script task,
  then APPLY_INVENTORY_ITEM_TO_PED and RELEASE_OUTFIT. This is worldsmith's `dress` (outfit.rs:166-168, put_on
  :107-116). Then take off the kits Lucia still wears in slots Mandy does not use (REMOVE_OUTFIT_KIT_FROM_PED,
  outfit.rs:162-164).
- Target: **Lucia's ped wherever she is**, not "the player". Find it as the persistent character "lucia"
  (QUERY_PERSCHAR_INDEX_FROM_HASH + GET_PERSCHAR_PED_INDEX, swap.rs:71-72). So the mask also stays on Lucia when
  you play Jason.
- Watchdog: every ~250 ms, read Lucia's "look signature" (the list of slot/kit/variant, with no native call: data
  reads). When it differs from the mask, re-apply only the slots that changed. It waits while a cutscene, a player
  switch or a loading screen is running (table "Rebuild moments").
- Remove mask / unload: put Lucia's stored kit list back the same way.

What it can do (likely, after the probes): Mandy's hair, body and clothes on Lucia, and Mandy's head. Lucia's
skeleton, walk, animations, voice, lines, phone, missions and saves stay hers, because her model never changes.

What it cannot do, or not promise:

- **Face rig (unknown):** if Mandy's head is rigged to face bones that Lucia's skeleton lacks, the face can freeze
  or warp while Lucia talks. Probe P1 + P4 settles it before anyone ships this.
- **Flicker (likely):** after a save load, death, a cutscene and so on, the game first puts Lucia's look back. The
  re-apply is an async script task (0.25-1 s or more in the log), so you see her own look for a moment.
- **Cutscenes (unknown):** if a cutscene uses its own copy of Lucia or dresses her for the scene, the mask is late
  or missing there (probe P2).
- **Saves (unknown):** the game may store the worn kits in the save. A save made with the mask on could then load
  Lucia already masked. "Remove mask" still restores her (the stored list), but a save made with the mask and
  loaded without the mod could keep Mandy's clothes, and possibly her head (probe P2, save step).
- **Gender / species:** refuse a character whose kit catalogue type or sex differs from Lucia's (see "Body
  skeleton").

**Is a perfect mask possible on this build?** Not provably today. The engine already mixes kits across models (the
game itself puts Lucia's head kit on a swapped body: Leonida's PS5 keep-look exists for exactly that). So the
look part is very likely. The face-rig question is the single real unknown. A flicker-free version would need the
load-time redirect (method A2 below) on top. It is data-only, but it is riskier, and it is not recommended before
the probes.

Order of work (each step needs the user's OK; Phase 2 is code):

1. P1 and P2 (read-only log lines, below).
2. P4: one transplant on a **spawned Lucia copy**, not the player. Watch her face while she talks.
3. Then build the mask page and the watchdog. Retire the soft swap page.

---

## 1. How a ped's look is put together (Xbox 1.0.2.1)

### The chain

| Step | What | Evidence | Mark |
|---|---|---|---|
| Ped -> handle | entity `+0x9c` is the ped's script handle | soft-swap-map "The player's ped"; RVA 0x456e10 reads `[ped+0x9c]` before the appearance lookup (sig `56 48 83 EC 20 48 85 C9 74 2A 8B 89 9C 00 00 00 89 D6 E8 ?? ?? ?? ?? 48 85 C0 74 18 83 B8 54 01 00 00 00`) | confirmed |
| Handle -> appearance record | RVA **0x50a16e0** (worldsmith `APPEARANCE`, outfit.rs:10). A pure lookup: the handle's type bits must be 3 (`and eax,0x3e0000; cmp eax,0x60000`), then index & 0x1ffff -> a u16 slot in a per-entity map -> `pool.base(+0x70) + slot * pool.stride(+0x78)`. No side effects. It has a byte-identical twin at RVA 0xfe83b0 for another component pool, so find it through the call in 0x456e10, not by its own bytes. | disassembly | confirmed |
| Appearance -> items | `+0x160` u32 item count; `+0x168` array of chunk pointers, 3 items per chunk, 0x28 bytes per item. `item+0x00` -> the item's resolved record (its `+0x54` is the **slot hash**); `item+0x08` -> the kit record (`+0` kit hash, `+4` variant hash; its `+0xc` is compared with a slot hash by the game's "has slot" test); `item+0x18` -> the resolved asset (used for the tone, below) | RVA 0x3998b20 (PED_TONE) reads item+0 -> +0x54 == "heads"; RVA 0x3997eb0 (has-slot, sig `41 57 41 56 56 57 53 48 83 EC 20 44 8B B1 60 01 00 00 4D 85 F6 74 47 89 D6`) reads item+8 -> +0xc; outfit.rs:56-62 reads item+8 -> (kit, variant). Leonida PS5's head read uses the same layout (soft-swap-map, "protagonist head", ps5 0x985520). | confirmed |
| Appearance -> tags | `+0x2d0` u32 group count, `+0x2d8` groups of 0x90 bytes (key/value pairs). The **tone** tag is 0x0e56e910. | RVA 0x3998b20 (`mov r9d,0xe56e910` with `[rcx+0x2d0]`, `[rcx+0x2d8]`); outfit.rs:570-607 | confirmed |
| Kit hash -> kit definition | RVA **0x65fb0** (worldsmith `KIT_DEF`, outfit.rs:11): `def(type, kit)`, one **game-wide** hash table per type (pointer at RVA 0xab566c0 + type * 0x30), keyed only by the kit hash; the table slot's `+4` is the index into a 0x58-byte definition array. Sig `0F B6 C1 48 8D 0C 40 C1 E1 04 48 03 0D ?? ?? ?? ?? E9 ?? ?? ?? ??` is **not unique**: it matches 3 sites (RVA 0x65fb0, 0x6d2a80, 0x3e479a0: wrappers of other tables), and the shared lookup body at 0x3e24460 has two identical copies for those. The port finds the right wrapper through its caller, the variant lookup at 0x3e479e0 (sig `56 53 48 83 EC 28 44 89 C6 89 CB E8 ?? ?? ?? ?? 48 85 C0 74 ?? 48 63 50 0C 48 85 D2 7E ?? 48 8B 48 10 39 31 74 ??`, one match, its call at +0x0b), checks the target has the wrapper bytes, and checks its `E9` lands on the lookup body. | disassembly of 0x65fb0 and 0x3e24460 | confirmed |
| Kit type | `type = (model info +0x264 != 0xf6a70676)`: two catalogues; Lucia and every human ped share one (likely type 0). | RVA 0x2799490, sig `56 48 83 EC 20 31 D2 45 31 C0 31 F6 E8 ?? ?? ?? ?? 48 85 C0 74 0E 81 B8 64 02 00 00 76 06 A7 F6` | confirmed (code); which value Lucia has: likely 0 |
| Kit definition | `+0x04` parent kit (inherited, walked up); `+0x0c` variant count, `+0x10` variants of 0xb8 bytes (`+0` variant hash, `+0x08..+0x20` four asset references, `+0xa8/+0xb0` a tag list); `+0x18` **slot**; `+0x1c` tag (BODY_PART 0xfcef23e3 marks body pieces); `+0x24` item | resolver RVA 0x3e4ab30 (sig `41 57 41 56 41 55 41 54 56 57 55 53 48 83 EC 58 41 89 51 50 4C 89 CE 44 89 C7`); outfit.rs:63-64, 432-435, 511-513 | confirmed (layout); what the four asset references point at (drawable / texture dictionaries): unknown |
| Slot names | `heads` 0x378ad10c, `bodyuppers` 0x3817131d, `bodyupper` 0x110a4625, `bodylowers` 0x44925bfd, `bodylower` 0x58c5c99c, `bodygenitals` 0x2a7a13a4 (joaat of the name = the constant; "heads" is used at 9 code sites, "bodyuppers" at 5) | joaat computed; constants in code at RVA 0x3998b9d, 0x278fff8, 0x27bc574, 0x279001e, 0x279006c, 0x3e4c215 | confirmed |

### Outfits

An *outfit* is a named set of kits that belongs to a model's catalogue.

- **Model -> outfit list:** RVA **0xfb4c70** (worldsmith `MODEL_OUTFITS`, outfit.rs:9, 38-42). It takes the model
  key, resolves the model info (`model_by_hash`, RVA 0xbf810), requires `info+0x99 & 7 == 6` (a ped model) and
  looks up **`info+0x21c`** in one game-wide hash table (pointer at RVA 0x78a9640). It returns a list of 0x20-byte
  entries, whose `+0` is the outfit hash. Sig `56 57 53 48 83 EC 20 48 8B 3D ?? ?? ?? ?? 48 85 FF 0F 94 C0 48 85 C9
  0F 94 C2`. (confirmed)
- **So the outfit catalogue is per model, keyed by model info `+0x21c`. The kits inside are global.** (confirmed)
- **REQUEST_OUTFIT_FROM_PED** `0x0D705C30D6E46F42` (impl RVA 0x3e986c0, sig `41 56 56 57 53 48 83 EC 48 C5 F9 6F 01
  44 89 CE C4 E2 79 17 C0 74 56 C4 E3 79 16 C0 01`):
  - ped -> `[ped+0x20]+0x60` (the model key);
  - RVA 0x27946f0 builds the request `{outfit, info+0x21c, flags}`;
  - RVA 0xdddf80 searches the outfit in **that model's** catalogue.

  So a ped can only request its own model's outfits by hash. The fail branch (RVA 0x51e8820) is not traced, so this
  limit is likely, not confirmed.
- **REQUEST_OUTFIT_FROM_MODEL** `0xF5232E6708E87849` (impl RVA 0x3e98e80): it takes any model key and requires the
  outfit to be in that model's list (0xfb4c70). The result is a handle that APPLY_INVENTORY_ITEM_TO_PED can put on
  **any** ped. worldsmith does exactly that with donor models' outfits on other peds (outfit.rs:651-656, the "lower
  detail" donors). (confirmed in code; worldsmith's in-game result: its log line "her look kept")
- **REQUEST_OUTFIT_FOR_PED_FROM_KIT** `0xAAB1DA038E5C18C0` (impl RVA 0x3e98f10):
  - ped -> its model's kit type;
  - `KIT_DEF(type, kit)` must exist, and RVA 0x3e479e0 checks the variant.

  **No slot filter was seen** in the function body (no compare with "heads" or BODY_PART). Body-piece kits are
  therefore likely allowed; not seen working for "heads".
- **GET_EQUIPPED_OUTFIT_FOR_PED** `0xC876053467457493` (impl RVA 0x3eb2130) gives the outfit hash a ped wears (0 =
  none).

### The face and the head

- **No head-blend system.** The NativeDB has no head-blend, head-overlay, face-feature, component-variation or
  prop-index native at any confidence level (search: `COMPONENT|PROP_INDEX|HEAD_BLEND|HEAD_OVERLAY|FACE_FEATURE|
  DRAWABLE|VARIATION`). The only hits are unrelated flags, KNOCK_OFF_PED_PROP and CREATE/REMOVE_MODEL_SWAP (a
  world-object swap at coordinates, not a ped swap). The head is the "heads" kit. (confirmed for the NativeDB; a
  hidden head-blend in data: unknown, but no code compares any other face slot)
- **Skin tone.** RVA 0x3998b20 (worldsmith `PED_TONE`) reads the ped's tone tag first. Without it, it reads the
  "heads" item's asset and maps it to one of the tone hashes 0xa15ae0a2, 0xe9f4717c, 0xc68aaaa9, 0x9311440f,
  0xbcd99747, 0x727202d1. These are the same tones worldsmith matches donor body pieces against (outfit.rs:484-497).
  So **head and body must agree on tone**, and the game picks garment variants by the ped's tone tag (RVA 0x4c951ad
  reads tag 0x0e56e910, then RVA 0x3e47940). (confirmed)
- **Face rig and facial animation.** PLAY_FACIAL_ANIM `0x5363FF121E19A357` and CLEAR_FACIAL_IDLE_ANIM_OVERRIDE
  `0xE114E7D08D9DA933` (both corroborated) act on the ped. Nothing found ties the facial rig to the head kit or to
  the model info. **Unknown** (Q3 below).

---

## 2. Mask methods

| Method | Can it work? | Needs | Risks | Save load |
|---|---|---|---|---|
| **A1. Redirect the outfit catalogue** (write Lucia's info `+0x21c` = Mandy's) | **No.** Every outfit the game asks for Lucia by hash (wardrobe, missions, save) would be looked up in Mandy's catalogue and fail (0xdddf80 returns 0) | one u32 data write | Lucia ends up undressed or in a fallback | n/a |
| **A2. Redirect kit definitions** (in the game-wide kit table, make the slot of Lucia's own head (and hair) kit hash point at Mandy's definition index) | **Likely, for kits that only Lucia wears.** Data-only: one u32 per kit, `table slot +4` (RVA 0x3e24538 path), so it can be journaled and compare-and-swapped. Every rebuild, cutscene copy and save load then builds Mandy's head with no flicker. | the kit table (signature of 0x65fb0 -> RVA 0xab566c0), Lucia's and Mandy's head/hair kit hashes (probe P1) | (1) Lucia's **variant** hash must also exist in Mandy's definition, or the request fails (0x3e479e0) and Lucia gets **no head**. (2) It changes every ped that wears those kits; body kits are shared by all women (worldsmith tests the one female body mesh for every adult female, outfit.rs:477, 528), so body, clothes and tone cannot be done this way. (3) Already-built peds keep their resolved pointers until re-dressed. (4) The table may be rebuilt at load (re-assert needed). | survives (the table is not saved) |
| **A3. Code hook** in the kit resolver (RVA 0x3e4ab30) | yes in theory | a code patch | the user's rule: code patches need asking; fragile | survives |
| **B. Per-kit override after spawn ("look transplant")** | **Yes (likely).** Kits are global, not per model; worldsmith puts other models' kits and outfits on peds (outfit.rs:166-168, 651-656); the game itself puts Lucia's head kit on another model (Leonida keep-look, soft-swap-map "protagonist head") | REQUEST_OUTFIT_FOR_PED_FROM_KIT `0xAAB1DA038E5C18C0`, REQUEST_OUTFIT_FROM_MODEL `0xF5232E6708E87849`, APPLY_INVENTORY_ITEM_TO_PED `0x33E80177B03DA5B6`, RELEASE_OUTFIT `0x73D9CF64D8561193`, REMOVE_OUTFIT_KIT_FROM_PED `0xD91AA37E72B91618`, OUTFIT_TASK `0xFB5F29C7C0D2C90F` (all worldsmith-named, R28 "corroborated by worldsmith"; APPLY and RELEASE are already in `src/features/hashes.h`, OUTFIT_TASK and REQUEST_OUTFIT_FROM_PED in `src/features/script_task.h`); reads: 0x50a16e0 and the item layout above | face rig (unknown); flicker after each rebuild; the tone tag stays Lucia's unless written (worldsmith writes it directly, outfit.rs:593-607, a memory write); the game may save the worn kits | re-applied by the watchdog |
| **C. The current two-field swap, made robust** | **Not for this goal.** It changes Lucia's **model**: skeleton, walk, animations and, without T3, the voice fields are the body's (soft-swap-map T1-T3). The face is not a model field: it is the "heads" kit, and the game keeps putting **Lucia's** kits back on the body (Leonida keep-look; the PC retest, soft-swap-map line "the in-game retest of fix 1"). | T1, T2, plus T3 (voice, a PS5 address-range rule with no Xbox equivalent: soft-swap-map "Voice fields") | fragile; fights the game's re-dress; voice not portable | worked once (log, below) |
| **D. Whole outfit of another model** (REQUEST_OUTFIT_FROM_MODEL(cs_mandy, her outfit) + APPLY on Lucia) | **Likely for clothes and body pieces**; for the head: unknown (does an outfit carry "heads"? probe P1 on Mandy) | the same natives as B | as B; one request instead of many | as B |

**Which fields carry voice and face (Q2 C)?**

- Voice: the T3 group of model-info fields. One is the personality hash (joaat "player_lucia" 0xd058819f). It is
  mapped on PS5 only (soft-swap-map "Voice fields"); not confirmed on Xbox.
- Face: no model-info field. It is the "heads" kit in the ped's appearance record, plus the tone tag. (confirmed)

**Why the keep-look outfit failed in the log (2026-12-10).** Lines 3795-3798:

```
script task: d705c30d6e46f42 not done in time (task 13b4515d8 status 3)
player model: outfits: outfit ed9eca8e not applied
script task: released d705c30d6e46f42 (it finished after the wait)
```

The task finished 0.25 s after the port stopped waiting. The port polls a fixed number of times
(`kDonePolls`, script_task.cpp:327); worldsmith waits up to 5 s (scriptspawn.rs:151-155). Right after a save load,
streaming is busy. So this is **likely a wait-budget problem, not a refusal**. A watchdog must wait longer, or retry.

---

## 3. Face rig and lip sync (Q3)

**Unknown.** Static reading did not find where the face rig comes from: the head asset, the model's skeleton, or a
model-info field. It also did not find what facial animation is bound to.

What is known:

- Lucia keeps her own model under method B, so her facial *animations* (dialogue, expressions) still play: on
  **her** skeleton, with her clip sets. (likely)
- The open part is whether **Mandy's head mesh** is skinned to face bones that Lucia's skeleton has:
  - Same rig: the face moves with Lucia's lines. Mouth shapes are tuned for Lucia's face, so they may look slightly
    off.
  - Different rig: the vertices bound to missing bones do not move. You get a frozen or collapsed face while she
    talks, or a broken head.
- The reverse case has already been seen: the game put Lucia's head kit on Mandy's body during the soft swap
  (soft-swap-map keep-look; PC retest). If the user remembers whether that face moved normally while talking, that
  is first evidence. **Please ask the user.**

How to check from data before applying (probe P1, then P3): compare Lucia's and Mandy's "heads" kit definitions.

- Look at their variant asset references (def `+0x10` variant, `+0x08..+0x20`).
- Look at the model infos: P3 dumps them side by side.
- If the two heads point at the same kind of asset and both characters have the same kit type and sex, the rig is
  likely shared.

A sure answer needs P4 (one transplant on a spawned Lucia copy, then PLAY_FACIAL_ANIM or a line of speech).

## 4. Body skeleton compatibility (Q4)

Method B never changes Lucia's skeleton: the body *pieces* change, the skeleton is hers. The check is whether
Mandy's body pieces fit it.

- Body kits are shared meshes. Every adult female wears the same upper-body mesh 0x78189d0486205147, and every adult
  male wears 0x84f9e7fa4e1f616d (worldsmith `FEMALE_UPPER` / `MALE_UPPER`, outfit.rs:477-478, used for any adult
  ped at :528). So a woman's body pieces fit any woman's skeleton. (likely)
- **Refuse when, from data:**
  - the kit type differs: `info+0x264` compared with 0xf6a70676 (RVA 0x2799490), so an animal or other catalogue is
    refused (confirmed field);
  - the model is not a ped: `info+0x99 & 7 != 6` (RVA 0xfb4c70);
  - the sex differs: IS_PED_MALE `0x8B7745B99260A055` (worldsmith character.rs:422), or the "bodyuppers" kit's
    mesh is the other sex's (outfit.rs:503-513);
  - the target is a child (worldsmith's `adult` check, people.rs:105).
- A true skeleton id (bone count or signature) was not found in model info. **Unknown** (probe P3).

---

## 5. Rebuild moments (Q5)

"Rebuild" means a new ped, or the same ped with its kit list replaced. One generic detector covers all of them.

**Look signature:** Lucia's ped pointer, its handle `+0x9c`, its info `[ped+0x20]`, item count `+0x160` and the
`(slot, kit, variant)` list. It is read with data reads only, every ~250 ms. 0x50a16e0 is a pure lookup over three
globals, so it can be re-implemented as reads.

The states below only tell the watchdog when to **wait** (no re-apply in the middle of a switch or a loading screen).

| Moment | What the game does | Detection | Evidence | Mark |
|---|---|---|---|---|
| Save load | A new player ped. For a moment it has another model's info (Jason's key fbf1dae41545b75d), then the final one. | `[local_player]` changes; wait while GET_IS_LOADING_SCREEN_ACTIVE `0x6F9A64F38E2B40A7` (corroborated) | log 3792-3794: "player info 27ae606c0 (other) key fbf1dae41545b75d", then "(the body)" | confirmed (new ped); its first look: unknown |
| Death and respawn | unknown: a new ped, or the same one resurrected and re-dressed | IS_PLAYER_DEAD `0x98670C68D163C034` (corroborated) edge, then the signature | in-game-checks "fix round 1" asks this; no answer logged | unknown (P2) |
| Arrest | unknown, as death | IS_PED_BEING_ARRESTED `0xBA0129776F5F60C5` (corroborated) edge, then the signature | none | unknown (P2) |
| Cutscene start / end | unknown: the player ped is used, or a copy, or it is re-dressed for the scene | IS_CUTSCENE_PLAYING `0x5729033625EDA6F2` (worldsmith swap.rs:16) edge; re-check at the end | none | unknown (P2) |
| Mission start | scripts often set an outfit (likely a re-dress of the same ped) | signature (kit list or GET_EQUIPPED_OUTFIT_FOR_PED changes); worldsmith's "in a mission" test HAS_ROUTE_IN_GPS_SLOT `0xA62271C0366ECBA9` (swap.rs:38) as context | none | likely re-dress |
| Character switch (Lucia <-> Jason) | the player ped becomes Jason's ped; Lucia stays as a persistent-character ped | IS_PLAYER_SWITCH_IN_PROGRESS `0xAD6886E212DF34E0` / CHARACTER_IS_SWITCHING `0xDDDB538E4C474272` (swap.rs:34); the player's key becomes Jason's; Lucia's ped from QUERY_PERSCHAR_INDEX_FROM_HASH(joaat "lucia" 0x2fe5af54) + GET_PERSCHAR_PED_INDEX (swap.rs:71-72) | Jason's key: soft-swap-map table 0xea750; perschar natives: worldsmith | likely |
| Shop and wardrobe | the same ped, kits changed; shops likely preview items on the ped | signature on the same ped; do not fight while the list keeps changing (wait ~2 s quiet) | none | likely |
| "Back to my character" | the player goes back to Lucia's original ped (another ped) | `[local_player]` changes; info is Lucia's own | log 3065-3066: "back to yourself", then "player info e14460460 (Lucia's own)" | confirmed |

Note: with the mask there is no play-as, so "Back to my character" only matters while the soft swap or Model
Changer is in use. The mask page should refuse while either is on.

---

## 6. Probes (read-only unless marked)

| # | What it logs | Settles |
|---|---|---|
| **P1 look dump** | For the player (Lucia) and for one Mandy ped (Model Changer leaves one, or one is spawned): every appearance item (slot hash at item+0 -> +0x54, kit and variant at item+8 -> +0/+4, the BODY_PART tag), the tag groups (+0x2d0/+0x2d8) and the tone (0x3998b20). For the "heads" kit and the hair kit (its slot hash is not known yet: P1 shows it), also the 0x58-byte definition and its variant record (0xb8). | which slots each character has; the kit lists a transplant needs; whether Mandy's head and Lucia's head look alike in data (Q3); whether an outfit of Mandy's carries "heads" (method D) |
| **P2 rebuild watch** | One line on every change of: `[local_player]`, ped `+0x9c`, `[ped+0x20]`, GET_EQUIPPED_OUTFIT_FOR_PED, the "heads" kit, Lucia's perschar ped handle. Each line also prints IS_CUTSCENE_PLAYING, IS_PLAYER_DEAD, IS_PED_BEING_ARRESTED, GET_IS_LOADING_SCREEN_ACTIVE, IS_PLAYER_SWITCH_IN_PROGRESS. The user plays through: load, die, arrest, a cutscene, a mission start, a switch, a shop, a save + reload. | Q5 rows marked unknown; whether cutscenes use the player ped; whether a reloaded save keeps a changed outfit (save step) |
| **P3 info diff** | 0x300 bytes of Lucia's, Mandy's and Jason's model infos, side by side (hex). | candidate skeleton / face fields (Q3, Q4); Lucia's `+0x21c`, `+0x264` |
| **P4 one transplant** (writes: natives on a **spawned copy**, never on the player; needs the user's OK) | spawn a Lucia copy, transplant Mandy's "heads" (then all) kits, play PLAY_FACIAL_ANIM or let her speak, screenshot | Q3 for sure; whether "heads" kits can be applied at all |

**Probe build:** P1, P2 and P3 exist as read-only rows (Player Model Menu > Soft swap > Mask checks), commit `b3534e8`;
steps in docs/in-game-checks.md "Mask checks (read-only)". Changes from the table: P1 dumps the player only (Lucia's own
ped while borrowed and her persistent-character ped are not dumped: a script handle is not proven to equal the ped's
`+0x9c` handle, and the perschar natives are not corroborated); P2 prints the heads kit, the first kit in a slot the doc
does not name (the hair candidate) and the item count in place of GET_EQUIPPED_OUTFIT_FOR_PED, and leaves out
IS_CUTSCENE_PLAYING (both are "unnamed" in NativeDB).

## 7. Where this stopped

- The asset side of a kit was not followed: what the four variant references (`+0x08..+0x20`) point at, and so which
  drawable and texture dictionaries a head loads. The answer would not change the recommendation; P1 gives it from
  live data.
- The REQUEST_OUTFIT_FROM_PED fail branch (RVA 0x51e8820) was not traced.
- No skeleton or face-rig field was located (P3, P4).
- No death, arrest or cutscene behaviour is on record (P2).
