# Worldsmith parity plan for Yoobe Menu

**Purpose.** This plan lists every Worldsmith feature, shows what Yoobe already has, and suggests a build order. Nothing gets built until the user approves this table. The Priority column is left blank for the user to fill in.

**Sources**
| Source | What it is | Date |
|---|---|---|
| Worldsmith DLL strings | `worldsmith.dll` file version 2026.12.11 (14,844,416 bytes): 56 modules, 24 of them NEW, 12 top pages. Strings only, no disassembly | 2026-12-11 |
| Worldsmith old source | `%USERPROFILE%\dev\leonida-pc\reference\worldsmith-src\`, commit ef4f3ca: 133 features, each with file:line and its method | 2026-12-07 |
| Yoobe status | branch test/combined, HEAD 9e663f1: 9,526 rows, 8,823 working, 703 greyed | map made 2026-12-12 |
| Worldsmith new source | **read-only clone** at `%USERPROFILE%\dev\leonida-pc\reference\worldsmith-src-2026-12-11\`, tag v2026.12.11, commit 6b8a789 "Export worldsmith 91cae41" (matches the installed DLL). Game data: `core/data/1.0.2.1/public.tsv` (RVAs, 8-byte code checks, offsets, 416 native hashes); `private.tsv` gives names only, values withheld | 2026-12-11 |

**Credit and licence.** Worldsmith is GPL-3.0-or-later. Its NOTICE.md adds a GPL 7(b) term: any port, translation or re-implementation of its code, addresses, signatures, methods or texts must keep the notice and visibly credit **"worldsmith by worldsmithh"**. This also covers methods we only studied. This plan will:
- copy NOTICE.md to `NOTICES/worldsmith-NOTICE.md`;
- add an in-menu **Credits** row;
- mark every ported piece of code with `// from worldsmith by worldsmithh (<module>.rs)`.

No Worldsmith art is used, so no credit to Cavs is needed for this work.

**Legend.**
- **Status:** **have** = works today; **greyed** = the row exists but is off; **missing** = no row.
- **Cites:** `file.rs:line` points into the new clone (`core/src/`). A cite tagged (old) points into ef4f3ca.
- **How WS finds game code:** WS has **no signature scan**. Every game function or global is a fixed RVA for build 1.0.2.1, often with an 8-byte code check at that RVA.
  - **RVA only in WS** = Yoobe must make its own signature, which must match exactly once in .text.
    - **(public)** = the RVA is printed in public.tsv. We build the signature from that address on our copy of the exe.
    - **(withheld)** = only the name is in private.tsv. We must find the code ourselves.
  - No row is "sig in WS".
- **Change types:** **code hook** / **code patch** / **memory write** = changes game code or data; it needs the user's OK (see section 8, Q2).
- **Hidden in WS** = the row exists in WS v2026.12.11 but is hidden by `HIDDEN` (menu.rs:416-421).
- **Effort:** S = hours, M = days, L = a week or more.
- **Suggested:** P1 / P2 / P3; "done" = nothing left to do.

## 2. Summary counts

| Area | have | greyed | missing | rows |
|---|---|---|---|---|
| Player | 15 | 4 | 1 | 20 |
| Weapons | 7 | 7 | 4 | 18 |
| Character & body | 5 | 5 | 9 | 19 |
| Police | 8 | 1 | 2 | 11 |
| Vehicles | 9 | 9 | 4 | 22 |
| My cars | 0 | 4 | 2 | 6 |
| Car tuning | 14 | 2 | 4 | 20 |
| World | 6 | 10 | 9 | 25 |
| People & bodyguards | 5 | 5 | 4 | 14 |
| Teleport & places | 6 | 0 | 6 | 12 |
| Missions / Story | 3 | 0 | 4 | 7 |
| Camera & graphics | 0 | 8 | 2 | 10 |
| Money & relationship | 0 | 3 | 4 | 7 |
| The menu itself | 3 | 1 | 9 | 13 |
| Plumbing | 8 | 0 | 4 | 12 |
| **Total** | **89** | **59** | **68** | **216** |

The game-thread probe counts as missing until its in-game check passes.

15 of the 71 "have" rows cover only part of the WS feature (e.g. heat, the vest, a slider). Suggested: **31 P1, 61 P2, 68 P3, 56 done**. After phase 2 (2026-12-12): 17 of the P1 rows are ported (ws2), so 14 P1, 61 P2, 68 P3, 73 done, and the table above counts 87 have, 61 greyed, 68 missing (the table's own columns, moved by those 17 rows). After the vehicle spawn (2026-12-12, approved W1): Spawn a vehicle and Remove last spawn are ported (spawn), so 12 P1, 61 P2, 68 P3, 75 done, and the table counts 89 have, 59 greyed, 68 missing.

## 3. The table

### Player
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Invincible (god mode) | player | yes | have: God mode (self.cpp:170) | SET_ENTITY_INVINCIBLE 0x3BD903475A3C78C9, every 2 s | - | | done |
| Damage proofs: Bulletproof, Fireproof, Explosion-proof | toggles | yes | missing -> ported (ws2) | SET_ENTITY_PROOFS 0x9076F4470511F663, bits 1 / 2 / 4 | S | | ported (ws2) |
| Stagger-proof | toggles | yes | missing -> ported (ws2) | SET_RAGDOLL_BLOCKING_FLAGS 0x988D727BD996A138 (0x2F7F7), SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT 0x16F545DA2066C11A; off: CLEAR_RAGDOLL_BLOCKING_FLAGS 0x302FF5B42792EFE0 | S | | ported (ws2) |
| No fall damage | toggles | yes | missing -> ported (ws2) | SET_PLAYER_DEFENSE_TYPE_MODIFIER 0x1AC032FA6C0B6635 (type 10, 0.0), SET_PED_FALL_DAMAGE_SCALE 0x904A2993EA9F3327 (-1; back to 15) | S | | ported (ws2) |
| Infinite stamina | player | yes | have: Infinite stamina (self.cpp:266) | SET_PED_CONFIG_FLAG 0x40BE3B9CE6EC01B3, flag 540 | - | | done |
| Infinite focus | toggles | yes | have: Infinite focus (self.cpp:279) | SET_SPECIAL_ABILITY_METER 0x74C5D2DAF356C98E | - | | done |
| Fast health regen | toggles | yes | missing -> ported (ws2) | SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER 0x14308F2177663DBB (8.0) | S | | ported (ws2) |
| Heal | player | yes | have: Full heal (self.cpp:172) | GET_PED_MAX_HEALTH 0x17CDB10CB8FF5BE9, SET_ENTITY_HEALTH 0x742054EA53D89812 | - | | done |
| Armor (puts a vest on, fills it) | character | yes | have: Refill armour (self.cpp:184; no vest) | vest: IS_PED_MALE 0x8B7745B99260A055, REQUEST_OUTFIT_FOR_PED_FROM_KIT 0xAAB1DA038E5C18C0 as a script task, APPLY_INVENTORY_ITEM_TO_PED 0x33E80177B03DA5B6, RELEASE_OUTFIT 0x73D9CF64D8561193. New: SET_ARMOUR_PROFILE 0x3A50383585BB93AA, ARMOUR_ZONE_MAX 0x9B2B5774602469A3, SET_ARMOUR_ZONE_HEALTH 0xC3357AF4A6E5DEC9, GET_PED_TOTAL_ARMOUR 0x6FC6758E4241EB7C (character.rs:246-254) | S | | P2 |
| Fast run (+ speed) | toggles | yes | greyed: Super run / Run speed (self.cpp:358-365) | **memory write**: PED_COMPONENT_51 (public 0x4da6540, check `89 c8 25 00 00 3e 00 3d`) gives the component; f32 at comp+RUN_MULTIPLIER (withheld; old 0x1C0), on the game thread (toggles.rs:1352-1400). RVA only in WS | M | | P2 |
| Super strength ("super force") | toggles | yes | greyed: Forcefield / Smash / Hulk (self.cpp:385-429) | GET_MELEE_TARGET_FOR_PED 0xED6802C6E75C1611, HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY 0xEEBC537984918413, SET_ENTITY_VELOCITY 0x91692E90E3664484, APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS 0xACCB24C8CE258313 | S | | P2 |
| No ragdoll | toggles | yes | have: No ragdoll (self.cpp:215) | SET_PED_CAN_RAGDOLL 0xA95AB1D54ED7C88F | - | | done |
| Noclip (+ speed) | toggles | yes | greyed: No clip, No clip speed (self.cpp:370-371) -> ported (ws2) | GET_GAMEPLAY_CAM_ROT 0xA7D6A859FDAD2D4A, SET_ENTITY_COLLISION 0xF6BAC47309907DF6, SET_ENTITY_COORDS_NO_OFFSET 0x53E25C7ADC65CCAE, SET_ENTITY_HEADING 0xBA3B9AE430D463F9; landing GET_GROUND_Z_AND_NORMAL 0x9CE61954D5D63565 | M | | ported (ws2) |
| Fly (jetpack) | toggles | yes | greyed: Jetpack (self.cpp:385-394) | SET_PED_GRAVITY 0x495269F5600BB849 + velocity pushes; refused in a car | M | | P2 |
| Never drown | toggles | no | have: Infinite breath (self.cpp:221) | SET_PED_CONFIG_FLAG 0x40BE3B9CE6EC01B3, flag 211 (DROWNS_IN_WATER) = 0, back to 1 (toggles.rs:176, 773, 1124) | - | | done |
| Wetness: Everything, Skin, Hair, Clothes, Dry off | shape (was body) | no | have: Wet clothes up to, Clean player (self.cpp:294,318) - part only | natives only (shape.rs:557-597): _SET_MESH_WETNESS_LOCKED 0x1DE2344762D1AE35, SET_PED_WETNESS_HEIGHT 0x2DA8E55FBB349BB8 / CLEAR_PED_WETNESS 0x255BC181638DF889, _SET_PED_WETNESS_FADE_TARGET 0xFD9C071918446FC4, _SET_PED_WETNESS_AMOUNT 0x8F175D3406300A44, _SET_PED_HAIR_WETNESS 0x10128FD6A87EE4A5, _SET_OUTFIT_WETNESS_LEVEL 0xF035151831499B64; read _GET_PED_WETNESS_LEVEL 0x0D0B08D30A857C71 | S | | P2 |
| Unstick me | unstick | no | missing | natives (unstick.rs:118-139): drop script cams (DOES_CAM_EXIST 0x89B028FBEAC52BA8, SET_CAM_ACTIVE 0x9EC7FF3778D6A435, DESTROY_CAM 0x2802AEBAB1981F49, IS_CAM_RENDERING 0x3AC92C60BBEA0759), RENDER_SCRIPT_CAMS 0x1B6BD1B0CCD7EE98, CLEAR_FOCUS 0x1B6C104179335083, unfreeze, collision on, REMOVE_CONTROL_REQUEST 0xB02B860C01D73770, CLEAR_STATE_REQUEST 0xCCFB5B184D9361EA, view reset (CLEAR_GAMEPLAY_CAM_SCRIPT_STATE 0x94C7B901D0D198CD, CLEAR_CAM_BOOL_OVERRIDE 0x11563E280405C143). Internal: walks INPUT_LISTS (public 0xab778d0), calls ERASE_REQUEST (public 0x19d0a70); PLAYER_RECORD, PRESET_INDEX, INPUT_LIST_COUNT withheld; **memory write** of a state-set count to 0 (unstick.rs:93). RVA only in WS. The natives part alone is S | M | | P2 |
| Hide me | hide | no | have: Invisible (self.cpp:439; alpha, not WS's way) | ADD_STATE_REQUEST 0xD9EE36D7A7D55161 (player, 3, joaat of an own tag) / CLEAR_STATE_REQUEST 0xCCFB5B184D9361EA; GET_CURRENT_PLAYER_ID 0x726FFB7950D1EB82 (hide.rs:6-47). Native only | S | | P3 |
| See-through me | toggles | yes | have: Invisible alpha (%) (self.cpp:455) | SET_ENTITY_ALPHA 0xE2618458F20896D4 (110), RESET_ENTITY_ALPHA 0xB88626548BB4610B | - | | done |
| Ghost mode (stop time + hide me + police ignore + everyone ignores) | world | no | greyed: Ghost rider (self.cpp:419; a different feature) | world.rs:714-750: Stop time + Hide me + Police ignore me + Everyone ignores me. Stop time needs a code hook | S | | P3 |

### Weapons
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Give weapons (quick full set) | people | yes | have: Give all weapons (weapon.cpp:296; needs PIN/UNPIN) | INT_TASK 0x8DD851918FCDCCA4 / GIVE_WEAPON 0xF6B90B9A3B4F8493 script task; GET_MAX_AMMO 0x85DF36CC23E9EDD3, SET_PED_AMMO_BY_TYPE 0xEE189281A02E1E0F, SET_CURRENT_PED_WEAPON 0xAB6883F352096D4D | - | | done |
| Pick a weapon (every weapon, special variants, collections) | weapons | no | have: Give weapon, 111 rows (weapon.cpp:261-280); variants greyed (:284-288) | list: walks the ITEM_DB registry (public 0xabb75a0; entry offsets withheld) (weapons.rs:78-140); names: WEAPON_INFO_FIND 0x81790, NAME_LABEL 0x3061ef0, TEXT_GET_STRING 0x10fbf80 (public, 8-byte checks) on the game thread; variants: PRESET_STORE (withheld) + weapon-presets.txt (weapons.rs:155-204); give: GIVE_WEAPON script task (weapons.rs:326-345). RVA only in WS | M | | P2 |
| Infinite ammo | player | yes | have: Infinite ammo (weapon.cpp:407) | SET_PED_INFINITE_AMMO_CLIP 0x494358BE0455E1F9, SET_PED_INFINITE_AMMO_ALL_WEAPONS 0xB97496400434A90C | - | | done |
| No reload | toggles | yes | have: No reload (weapon.cpp:425) | SET_PED_INFINITE_AMMO_CLIP 0x494358BE0455E1F9 | - | | done |
| Refill all ammo | weapons | no | have: Max ammo (weapon.cpp:441); Refill clip greyed (:450) | HAS_PED_GOT_WEAPON 0x770BD74372134FD0 over the list, GET_PED_AMMO_TYPE_FROM_WEAPON 0xCD94608B80152C74, GET_MAX_AMMO, SET_PED_AMMO_BY_TYPE (weapons.rs:403-415). Native only | S | | P3 |
| Remove all weapons | weapons | no | greyed: Remove all weapons (weapon.cpp:302-311) | REMOVE_WEAPON_FROM_PED 0xFF803F19DF75E777 for each weapon held (weapons.rs:417-428). Native only | S | | P2 |
| Save my weapons / Give back saved weapons | weapons | no | greyed: Save loadout / Restore loadout (weapon.cpp:308-309) | HAS_PED_GOT_WEAPON + GET_PED_AMMO_BY_TYPE 0xAA86B93EC62DDFCE; give back by GIVE_WEAPON task; key `weapons.saved=` hash:rounds (weapons.rs:353-401, 808). Native + task | S | | P2 |
| Carry every weapon | weapons | no | greyed: Carry every gun (weapon.cpp:302-311) | **memory write**: INVENTORY_GET (public 0x50ab0d0, 8-byte check), then 7 carry limits (CARRY_* offsets, withheld) set to 50, on the game thread (weapons.rs:273-316). RVA only in WS | M | | P3 |
| No bullet spread | weapons | no | missing | **code patch**: 5 bytes at SPREAD_CALL (withheld) `e8 f3 73 76 fe` -> `c5 f8 57 c0 90` (the call becomes "xmm0 = 0") (weapons.rs:16-18, 458-483). RVA only in WS (withheld) | M | | P2 |
| Clean weapon / No weapon wear | weapons | no | missing | SET_WEAPON_SOOT 0x13271B19192BEE83, SET_WEAPON_DIRT 0x73406ED11F4030B6, SET_WEAPON_RUST 0xD24BF2C8F2E87588 = 0; SET_WEAPON_NEVER_DEGRADE 0x778A1EDA835E6355 (weapons.rs:430-456). Native only | S | | P3 |
| Weapons anywhere | toggles | yes | missing | IS_WEAPON_SELECTION_DISABLED 0x1DCC2C16FEAFF6BF -> ENABLE_WEAPON_SELECTION 0xF3EC1BE581569450; DISABLE_PLAYER_FIRING 0x2A060376D68F6D60 (player, 0) | S | | P2 |
| Fire ammo | toggles | yes | have: Fire ammo (weapon.cpp:339) | SET_FIRE_AMMO 0x080FFE81EDA3499E | - | | done |
| Explosive ammo | toggles | yes | greyed: Explosive bullets (weapon.cpp:325, "no explosion-type ids") -> ported (ws2) | SET_EXPLOSIVE_AMMO 0xFC2FB742A0E6A6F3 (needs no explosion id) | S | | ported (ws2) |
| Nuke bullets | weapons | no | missing | fires on the PlayerShot event = **code hook** at GUN_SHOT_PLAYER_SPREAD (withheld) (events.rs:15-21); camera ray START_SHAPE_TEST_LOS_PROBE_SYNC 0x5CE1AA79C886F927 + GET_SHAPE_TEST_RESULT 0xAEF704E212175383; ADD_EXPLOSION 0x6256DACF8290A709 type 55, 9 blasts (weapons.rs:617-727, 782-789). RVA only in WS (withheld) | M | | P3 |
| Teleport gun | weapons | no | greyed: Gun modes (weapon.cpp:369-400) | same shot hook + ray; a car hit seats you with SET_PED_INTO_VEHICLE 0x61E3F9C208A4F29D, else teleports (weapons.rs:617-727) | M | | P3 |
| Fun guns (fire, explosion, water, firework, airstrike, delete people, vehicle cannon) | weapons | no | greyed: Fun guns (weapon.cpp:349-366) | same shot hook + ray; ADD_EXPLOSION types fire 2, explosion 0, water 10, firework 21; vehicle cannon spawns model 0x2e0b7176d1978a5c (needs Spawn a vehicle) (weapons.rs:617-727) | M | | P3 |
| Carry / throw (person, prop or empty car) | weapons | no | greyed: Psychokinesis / Throw the floating cars (self.cpp:385-394) | natives each frame: FREEZE_ENTITY_POSITION, SET_ENTITY_COLLISION, SET_ENTITY_COORDS_NO_OFFSET; throw: SET_ENTITY_VELOCITY 30; pick by a 30 m camera ray (weapons.rs:844-910). The ray start uses CAMERA (public) + withheld offsets; GET_GAMEPLAY_CAM_COORD 0xF467A691A6ACDFDF could replace it | M | | P3 |
| One-hit kill / More damage | weapons | no | greyed: One shot kill (weapon.cpp:332) | _SET_DAMAGE_MODIFIER_FOR_DAMAGE_TYPE 0x382010F8E2E729CB for types 0-18 (100.0, or DAMAGE_MULT default 3.0) (toggles.rs:430-434, 777, 795). Native only | S | | P2 |

### Character & body
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Switch Jason / Lucia | swap | yes | missing | GET_PARTNER_CHARACTER_HASH 0xD619914E19AA62DD -> QUERY_PERSCHAR_INDEX_FROM_HASH 0xCFF4391AEED220A9 -> GET_PERSCHAR_PED_INDEX 0x9351E011CE38F58E, then CHANGE_PLAYER_TO_PED 0x0AB768C90340657C | S | | P1 |
| Playable characters: Vicki, Mandy, Back to yourself | swap | yes | have: Model Changer rows, Back to my character (player_model.cpp:633-639; needs PIN/UNPIN) | CREATE_PED task + CHANGE_PLAYER_TO_PED (already ported from swap.rs) | - | | done |
| Play as NPC (by model) / Become | swap | yes | have: Model Changer, 1,664 rows (player_model.cpp:630-635) | as above | - | | done |
| Play as nearest person (10 m) | swap | yes | missing | pool 3; IS_PED_HUMAN 0x566D8862467FF9E2; story check GET_PERSCHAR_INDEX_FROM_PED_INDEX 0xC2AFEF69CD5E1C47 -> GET_PERSCHAR_INFO_HASH 0xE14D40F7F7B2B95D; CHANGE_PLAYER_TO_PED | M | | P2 |
| Become a copy of the nearest person | swap | no | missing | swap.rs:176-182 -> people::nearest_model (people.rs:1394-1445: model key from ent+0x20 -> +0x60, plus the worn outfit) -> spawn person + CHANGE_PLAYER_TO_PED. Needs entity pools | M | | P3 |
| Play as an animal | animal | no | have: Model Changer "Animals" groups, 261 rows | spawn beside you + CHANGE_PLAYER_TO_PED + SET_ENTITY_INVINCIBLE (swap.rs:152-164); list animals.tsv | - | | done |
| Animal actions: call, bite, jump, fly, land | animal | no | greyed: Animal attack (player_model.cpp:696-707) | call: TASK_BARK 0xC94D0C0D7C403E07 + TASK_COMBAT_ANIMAL_WARN 0x8499F169069F0C2A; bite: TASK_COMBAT_ANIMAL_CHARGE_PED 0x30660C9711C55BEB + APPLY_DAMAGE_TO_PED 0x29C0E72B968EA831 (40); jump: TASK_JUMP_TO_COORD 0xEC828DAB6EF7CEFC; fly / land: TASK_FLY_TO_COORD 0x6258DFBD29303D2A every 500 ms, steered by the camera (swap.rs:194-345). Native only | M | | P3 |
| Animal guards ("attack at your side") | animal | no | have: Bodyguard > Pick model includes animals (bodyguard.cpp:408-413) | guard setup on an animal model (people.rs:662-680) | - | | done |
| Dances & emotes (9 groups; you or the nearby person) | emote | no | greyed: Animations Menu (runtime_pages.cpp:12); 11-row Scenario list works (bodyguard.cpp:506) | TASK_START_SCENARIO_IN_PLACE_HASH 0xEDD6EAB0ADB4ABC9 (ped, joaat(scenario), 0, 1, 0, -1.0, 0); check IS_PED_USING_SCENARIO_HASH 0xA837DD93CB2953EE; stop: SET_PED_SHOULD_PLAY_NORMAL_SCENARIO_EXIT 0xB0D524675C56D663 + CLEAR_PED_TASKS 0xE9500D321E10C3ED (emote.rs:52-81); list emotes.tsv. Native only | S | | P1 |
| Poses: Face shape, Clothes fit, Glasses / Hood / Mask | pose | no | missing | **code hook** at SKEL_POSE (public 0x4da5740, 8-byte check) that calls SKEL_UPDATE (public 0x4da4db0); BONE_INDEX 0x746e0, BONE_WORLD_POS / ROT (public) (pose.rs:240-262, 309-358). RVA only in WS | L | | P3 |
| Fitness levels: Weight, Muscle, Body type (17), Apply | body (old) | yes | missing | **Hidden in WS** (rows 94-97), and body.rs is gone from the export; method only in the old source: scans RW memory for a state object (+0xc kind, +0x10 weight, +0x1c muscle); BY_LEVELS 0x2F989D7004B07C3F; apply: START_PLAYER_TELEPORT_SWITCH 0x0D8AD85198086247, SWITCH_STATE 0xCED1E23992A1AA21, STOP_PLAYER_SWITCH 0xF96536DD12A0B022; check GET_STAT 0x5BEA2E0B99571F5A | M | | P2 |
| Body shape (size, muscle/weight per region, head/hand/foot size, random, undo, saved shapes) | shape | no | missing | calls SetFloatParam (SET_FLOAT_PARAM, public 0x4f95310, 8-byte check) per value on the game thread (shape.rs:259-300); finds the store via ENTITY_FROM_ID, TYPE_X / TYPE_A / TYPE_STORE (public) + about 20 withheld offsets (shape.rs:238-256); BodyParam event = **code hook** at SET_FLOAT_PARAM (shape.rs:506). RVA only in WS | L | | P2 |
| Outfits: next / previous | outfit | yes | greyed: Outfit Changer (player_model.cpp:645) | MODEL_OUTFITS (public 0xfb4c70) lists outfits; GET_EQUIPPED_OUTFIT_FOR_PED 0xC876053467457493; REQUEST_OUTFIT_FROM_PED 0x0D705C30D6E46F42 as a task (outfit.rs:128-147). RVA only in WS | M | | P2 |
| Saved looks (20 slots) / What you wore before | outfit | no | have: Outfit presets page, Undo last change (player_model.cpp:649-681) | saves the worn kits per slot in looks.txt; wears them as Wardrobe does (outfit.rs:1426-1470) | - | | done |
| Wardrobe (any piece that fits) | outfit | no | missing | REQUEST_COLLECTION 0xF3C87E2F9F2FF6B1, COPY_PED_OUTFIT_TO_COLLECTION 0xB50C7619AE6B8700, INSERT_COLLECTION_ITEM 0x702229C7017811F7 (kit, variant<<32), then FETCH_COLLECTION 0x7CB2C44217AD78A0 + ADD_INVENTORY_ITEM_TO_PED 0xCB938A84ADA7AA53 as a task, RELEASE_COLLECTION 0x8D7FC24751107432 (outfit.rs:155-161, 219-238). Other bodies' pieces: REQUEST_OUTFIT_FROM_MODEL 0xF5232E6708E87849 task (outfit.rs:335-354); KIT_DEF (public 0x65fb0) gives the slot. Mostly native; list wardrobe.txt | M | | P2 |
| Appearance (hair, makeup, nails, tattoos, teeth) | outfit | no | greyed: Remove tattoos (player_model.cpp:666-668) | as Wardrobe, with appearance.txt (outfit.rs:254-266) | M | | P3 |
| Own all wearable outfits | owned | no | missing | walks ITEM_DB (public; record offsets withheld) for pieces not owned, then adds them in one inventory transaction (garage::create_many, reason joaat("purchase")) (owned.rs:98-117). **Writes saved progress**. RVA only in WS | M | | P3 |
| Invisible body | outfit | no | missing | keeps the outfit in one collection, wears one holding only the clothes (outfit.rs:1479-1520); "what is worn" reads APPEARANCE (public 0x50a16e0) + withheld offsets | M | | P3 |
| NPC outfits (nearby person: next outfit) | outfit | yes | greyed: Nearby peds' outfits (player_model.cpp:670-683) | as Outfits, on a person within 3 m (outfit.rs:128-147) | M | | P2 |

### Police
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Clear wanted level and heat (all kinds) | wanted | yes | have: Clear wanted level (wanted.cpp:113) - heat missing -> ported (ws2) | now named (wanted.rs:123-167): _HAS_ENTITY_CRIMES_FOR_FACTION_TYPE 0x15FA506FF1BA23FF, _GET_FACTION_STANDING_FOR_ENTITY 0x1DF6322485C715F2, _GET_WANTED_INCIDENT_FOR_PED 0xC6083B9EAAA46238, IS_INCIDENT_VALID 0x2BEDDB95C60D4E45, DELETE_INCIDENT 0x9551F511A302F0F2, _CLEAR_PED_LAW_RECORDS_FOR_FACTION 0xA69A47FF7FACE4E7, _DISCARD_CRIMES_OF_PED 0x26C0FED09E467C98, _CLEAR_PED_CRIMES_FOR_FACTION 0xD2E370F78B14A944, _GET_LAW_FACTION_OF_PED 0x9AB9EA8A6F0865EC, _ABSOLVE_PED_CRIMES 0x86C2F731EA528E4D, _CLEAR_CRIME_RECORD_FOR_PED 0xDE5E897C76041647, _CLEAR_PED_LAW_JURISDICTION 0x0E31A388B1913533, _ABSOLVE_PED_RECOGNITION 0x765EEACC6CBCDD50, _ABSOLVE_PED_FROM_WITNESSES 0x18C604751D80CE34, RESET_WANTED_LEVEL_DIFFICULTY 0x7174F351F9D2EB0E, CANCEL_ALL_POLICE_REPORTS 0x898F4E904B06F050; CLEAR_PLAYER_WANTED_LEVEL 0x6D738559B1B46693 | S | | ported (ws2) |
| Wanted level +1 | wanted | yes | missing (Set wanted stars covers it) | GET_PLAYER_WANTED_LEVEL 0xF6740262543ACD06, SET_WANTED_LEVEL_FOR_PED 0x88C97E5E37D82C5F | S | | P3 |
| Max wanted level | wanted | yes | have: Max wanted level (wanted.cpp:166) | SET_MAX_WANTED_LEVEL 0x11DC91E6D75B42D3 | - | | done |
| Never wanted | wanted | yes | have: Never wanted (wanted.cpp:126) | max 0 + clear, every tick | - | | done |
| Lock wanted level | wanted | no | have: Freeze wanted level (wanted.cpp:143) | game fns (public): CLEAR_WANTED 0x3eb8530, WANTED_COMPONENT 0xd01e10 (level at a withheld offset), SET_WANTED_LEVEL 0x2367480, SET_MAX_WANTED 0x582f080 (wanted.rs:26-107). RVA only in WS | - | | done |
| Police ignore me | toggles | yes | have: Police ignore me (wanted.cpp:185) | ABSOLVE_PED_BY_FACTION 0xF617195306751EC8, SET_WANTED_ACTION_INHIBITED 0xC6E004E4798B2EC7 | - | | done |
| Everyone ignores me | toggles | yes | have: Everyone ignores you (self.cpp:432) | SET_EVERYONE_IGNORE_PLAYER 0x76DA47ADCB9CF589 | - | | done |
| Criminal status (Jason's / Lucia's profile) | character | yes | greyed: Criminal profile (stats.cpp:39-66, "changes saved progress") | GET/SET_TEMPER_VALUE 0xDBC5FD94E329B1B7 / 0x4FA3A918D3A62600, GET_TEMPER_LEVEL 0x6FD083FFCF8D1155, GET/SET_TEMPER_CONDITION 0x8E7E5529D775CC9F / 0xB99BA0E3611EFFBB | S | | P2 |
| Suspect stars | wanted | yes | missing -> ported (ws2) | crime tiers 0xDCE6E966, 0xB846A9F9, 0x79899614, 0x622EEB4E, 0x5D81EFFB, 0x9326A70C; set with _SET_FACTION_STANDING_FOR_ENTITY 0xBB220F6518A9D70E (wanted.rs:186) | S | | ported (ws2) |
| Lock suspect stars | toggles | yes | missing -> ported (ws2) | keeps the tier, re-sets it when it changes | S | | ported (ws2) |
| No random police | toggles | no | missing | SET_CREATE_RANDOM_COPS 0xFDB2AC92EFD1974D (0; back to 1) (toggles.rs:721, 1096). Native only | S | | P2 |

### Vehicles
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Spawn a vehicle (25 classes) | spawn | yes | greyed: Spawn Vehicle (vehicle.cpp:318; 0 models) -> ported (spawn): 327 vehicles in 24 class pages, in the Vehicle Menu, the Object Spooner and Spawn a trailer | no native: engine build. Our method (spawn): vicehook's VI_CREATE_VEHICLE_ASYNC in model mode, 96-byte block, held with PIN / UNPIN (no factory RE, no memory write). Old note: Public: VEH_PARAMS_CTOR 0x5285ab0, WORLD_ADD 0x509c0b0, VEHICLE_DELETE 0x9ea7e0. Withheld: VEHICLE_FACTORY, VEHICLE_CREATE_FROM_DESC, VEHICLE_REGISTER, DESC_INIT / DESC_PREP, POPULATION_GENERATE, STREAMING_MANAGER, about 25 VEHICLE_DESC_* offsets (spawn.rs). RVA only in WS; the withheld parts need our own RE | L | | ported (spawn) |
| Spawn aircraft in the air / Replace the last spawned / Spawn on the road | vehicle | no | greyed: Spawn Options (vehicle.cpp:322-327) -> Spawn aircraft in the air (400 m, Leonida's) and Delete previous spawn (the replace) are ported (spawn); Spawn on the road stays missing | air: class 15/16 goes up 150 m, seated, engine on, planes pushed forward 50 (vehicle.rs:170-243); replace: deletes the last one and keeps the riders (IS_VEHICLE_SEAT_FREE 0x355B131B1FAD3E4E, GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS 0xEA19D1F9563AA0E3) (vehicle.rs:179-222); road: _FIND_CLOSEST_VEHICLE_NODE 0x079672557DDCDDD8 + GET_VEHICLE_NODE_POSITION 0xDB211E0471728D00 (vehicle.rs:100-120, travel.rs:241-265). Natives on top of Spawn | M | | P3 |
| Get in last spawned vehicle | spawn | yes | greyed: Spawn Options (vehicle.cpp:322-327) | SET_PED_INTO_VEHICLE 0x61E3F9C208A4F29D (ped, veh, -1) | S | | P2 |
| Get into the nearest vehicle | vehicle | no | greyed: Nearest vehicle (teleport.cpp:316) | vehicle pool walk (30 m), free seat by VEHICLE_SEAT_OCCUPANT 0x8F49AC9944BF22DD, SET_PED_INTO_VEHICLE (vehicle.rs:245-269). Pools: ENTITY_TYPE_POOLS (public 0xabbe7c0). RVA only in WS | S | | P1 |
| Bring nearest vehicle | spawn | yes | greyed: Nearest vehicle (teleport.cpp:316) | vehicle pool 2, 3-400 m, then SET_ENTITY_COORDS 0xF9F5FD94F97BC258 4 m ahead. ENTITY_TYPE_POOLS (public 0xabbe7c0). RVA only in WS | M | | P1 |
| Lock / Unlock car | menu | yes | greyed: Lock doors (vehicle.cpp:542) -> ported (ws2) | GET_VEHICLE_DOOR_LOCK_STATUS 0xB0DB962C379802EB, SET_VEHICLE_DOORS_LOCKED 0xF8A2AA2669087595 (menu.rs:1449-1469) | S | | ported (ws2) |
| Hazard lights | car | yes | greyed: Indicators (hazards) (vehicle.cpp:742) -> ported (ws2) | SET_VEHICLE_INDICATOR_LIGHTS 0x1561A233A564614A | S | | ported (ws2) |
| Plate text (8 characters) | vehicle | no | missing (only a plate slot in Customize) | game fns (all public): VEHICLE_VISUAL_COMPONENT 0x4ec8c40, PLATE_DATA 0x37d880, PLATE_SET_TEXT 0x38a34c0, PLATE_APPLY 0x3d3b2b0, PLATE_TEXT 0x12941f0, VEHICLE_MOD_COMPONENT 0x4e681d0; **memory write** of the text at comp+0x508 and a dirty flag at +0x510; reset: _RESET_VEHICLE_NUMBER_PLATE_TEXT 0x627BE048D91DF1C7 (vehicle.rs:320-367). RVA only in WS | M | | P2 |
| Remove last spawn / Remove spawned vehicles | spawn | yes | greyed: Delete last spawned (vehicle.cpp:327) -> ported (spawn): Delete last spawned and the Spooner's Delete everything spawned (DELETE_VEHICLE on a VEHICLE_TASK owner); Leonida has no "remove spawned vehicles" row | release: obj+0xb4; delete: VEHICLE_DELETE (public 0x9ea7e0), only if v+0x80 == 0. Its 8-byte check `56 48 83 ec 20 48 89 ce` is shared with PED_DELETE, so it is not a usable signature. RVA only in WS | S | | ported (spawn) |
| Flying car | flycar | no | greyed: Flying car (vehicle.cpp:583-585) | natives each frame: GET_ENTITY_SPEED, GET_ENTITY_ROTATION 0x3CD34B701F635079, SET_ENTITY_ROTATION, SET_ENTITY_VELOCITY; takes off at 18 m/s (flycar.rs:16-127). Native only | M | | P3 |
| Top speed boost / Power boost ("more power") | vehicle | no | missing | MODIFY_VEHICLE_TOP_SPEED 0x8B353295CA526C73, SET_VEHICLE_CHEAT_POWER_INCREASE 0xAD41E5E73182066B (custom.rs:662-681); read back via DAMAGE_COMPONENT 0x4db7a10 / POWER_COMPONENT 0x4ec2d10 (public) + withheld offsets. The old toggle is now "Retired: more power". Setting is native only | S | | P2 |
| Race catch-up (Off / Game) | racecatchup | no | missing | **Hidden in WS** (row 310) and no racecatchup module in the export: method still unknown (DLL names RUBBER_BAND_SET, RUBBER_BAND_TABLE) | M | | P3 |
| Engine on / off | car | yes | have: Keep engine on, Kill engine (vehicle.cpp:659,933) | IS_VEHICLE_ENGINE_ON 0xD33613CFE552CF8A, SET_VEHICLE_ENGINE_ON 0x3465D18749B305EB | - | | done |
| Lights (Game / on / off) | car | yes | have: Lights (vehicle.cpp:826) | SET_VEHICLE_LIGHTS 0x6AD351829D60F5F1 | - | | done |
| Doors open / shut | car | yes | have: Open doors, Door (vehicle.cpp:853,869) | SET_VEHICLE_DOOR_OPEN 0x5B98DBEDAAF31C6D, SET_VEHICLE_DOORS_SHUT 0xA4EE0DA55B00329B | - | | done |
| Autopilot to waypoint | car | yes | have: Auto-drive to waypoint (vehicle.cpp:704) | TASK_VEHICLE_DRIVE_TO_DESTINATION 0xEBCABA7C80DBE5F2. Hidden in WS (row 72) | - | | done |
| Speedometer | toggles | yes | greyed: Speedometer (vehicle.cpp:592) | GET_ENTITY_SPEED 0x5ACC207E04945AEF, GET_VEHICLE_ESTIMATED_MAX_SPEED 0x6EAD60F401AD0CBB | S | | P2 |
| Sirens | car | no | greyed: Siren (vehicle.cpp:745) | IS_VEHICLE_SIREN_ON 0x2BD8340A7E0612F6, SET_VEHICLE_SIREN 0xBF8DB1700AE93DC1, _SET_EMERGENCY_VEHICLE_SIREN_STATE 0x23E82748BCEE97B8 (vehicle.rs:72-88) | S | | P3 |
| Stop the vehicle | car | no | greyed: Instant stop (vehicle.cpp:686) | SET_VEHICLE_FORWARD_SPEED 0x60ED09180606D50B (0) (vehicle.rs:90-98) | S | | P2 |
| Invisible vehicle | car | no | have: See-through (vehicle.cpp:751; alpha) | SET_ENTITY_VISIBLE 0x37B27ED0E86B4B03 (toggles.rs:452-475, 778) | - | | done |
| Seatbelt | car | no | greyed: Seatbelt (self.cpp:380) | SET_PED_CONFIG_FLAG flag 6 (no windscreen exit) = 1 (toggles.rs:146, 779, 1131) | S | | P2 |
| Mark my vehicle on the map | garage | no | missing | **Hidden in WS** (rows 208/209), no handler. BLIP_ADD_FOR_ENTITY 0x2591839EDC08B3D0 / REMOVE_BLIP 0xB8555AB50D3C3625 declared only (vehicle.rs:19-21); garage.rs:331-351 uses _SET_ENTITY_FOR_CONTENT_LOCATION_SLOT 0x65F45909812A5248 | S | | P3 |

### My cars
All six rows are **Hidden in WS** v2026.12.11 (menu.rs:417). The garage.rs code is still there (make_mine 249, bring_car 513, move_car 691), but no menu handler uses it.

| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Bring my vehicle to me | car, garage | yes | greyed: Personal vehicles (teleport.cpp:328) | active car under PERSONAL_STORAGE 0x9d966c16 (inventory walk via INVENTORY_GET, public 0x50ab0d0); match serial by DECOR_EXIST 0xCB9B2320262E3240 / DECOR_GET_INT 0x889D0264BB249D8D; new bring_car spawns the model, links the record, applies the look (garage.rs:513-540). RVA only in WS. Hidden in WS | M | | P2 |
| Make this vehicle mine | garage | yes | greyed: Make personal vehicle (vehicle.cpp:895) | record native 0xB06B500DCD937238; rebuild the car item tree with an inventory transaction (public: INV_BEGIN_TXN 0x2ec2410, INV_OP_INIT 0x2eba520, INV_TXN_ADD 0x15a4f20, INV_OP_DROP 0xbfe920, INV_SUBMIT_TXN 0xdaaba0; about 20 ITEM_VEH_* offsets withheld); decor set 0xAD59F6F01770B280 / 0x64E3C88D01D91B9F; SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER 0x12C6863A44A5C057; link 0x9B10D2F10DC7C11E. **Writes saved progress**. RVA only in WS. Hidden in WS | L | | P2 |
| Call a vehicle from a garage | garage | yes | greyed: Personal vehicles (teleport.cpp:328) | old: VEHICLE_TASK 0xB160382E3F59FF92 / CREATE_VEHICLE 0xE964952958DEF7B3 task from the record key, then 0x07F708582FFBA237, 0x0BD67FB8D7739376; new move_car sends a garage move request (GARAGE_MOVE_REQUEST_VTABLE public 0x66246a0; GARAGE_MOVE_SUBMIT, GARAGE_SEND_* withheld) (garage.rs:691). Hidden in WS | L | | P2 |
| Copy an owned car to a free garage | garage | yes | missing | create_item for each part (inventory transaction), new serial. Hidden in WS | M | | P2 |
| Remove an owned car | garage | yes | missing | remove_item, depth first (INV_TXN_REMOVE public 0x1d82990). RVA only in WS. Hidden in WS | M | | P3 |
| Remove tracker | spawn | yes | greyed: Remove tracker (vehicle.cpp:540-541) | the row is hidden because WS now removes trackers **by itself** on every car change (vehicle.rs:46-70, VehicleChanged event = **code hook** at PED_STATE_BIT_SET, withheld). spawn::clear_slot on TRACKER_SLOT 0x8c570222 (spawn.rs:1073): VEHICLE_APPEARANCE_COMPONENT 0x4e68150, COMPONENT_SLOT_ID 0x19da0 (public); COMPONENT_REMOVE_SLOT, APPEARANCE_REBUILD (withheld). RVA only in WS | M | | P1 |

### Car tuning
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Fix vehicle | player | yes | have: Repair vehicle (vehicle.cpp:428) | SET_VEHICLE_FIXED 0x562E51A9867EED7D | - | | done |
| Flip upright | toggles | yes | have: Flip upright (vehicle.cpp:443) | SET_ENTITY_ROTATION 0x0121BBE16337CEB2, SET_VEHICLE_ON_GROUND_PROPERLY 0xFE1F80AD8D9CCCDA | - | | done |
| Boost forward | toggles | yes | have: Boost now (vehicle.cpp:582) | SET_VEHICLE_FORWARD_SPEED 0x60ED09180606D50B (45) | - | | done |
| Refuel / Infinite fuel | toggles | yes | have: Refill fuel & charger, Infinite fuel (vehicle.cpp:440,523) | SET_PETROL_LEVEL_FRACTION 0x27AF2B2CB362AC7B | - | | done |
| Invincible vehicle | toggles | yes | have: God mode, Bulletproof tyres (vehicle.cpp:461,494) | SET_ENTITY_INVINCIBLE, SET_VEHICLE_STRONG 0x36077FC254CEAAEA, SET_VEHICLE_TYRES_CAN_BURST 0xCAEF901A142F5B16 | - | | done |
| Tyres can't burst (this car) | vehicle | no | have: Bulletproof tyres (vehicle.cpp:494) | GET_VEHICLE_TYRES_CAN_BURST 0x04A118052839F2CC / SET_VEHICLE_TYRES_CAN_BURST 0xCAEF901A142F5B16, per car (vehicle.rs:152-168) | - | | done |
| Auto-repair vehicle | toggles | yes | missing -> ported (ws2) | SET_VEHICLE_FIXED 0x562E51A9867EED7D on the slow tick | S | | ported (ws2) |
| No dents or fires | vehicle | no | greyed: No visual damage (vehicle.cpp:487) | SET_VEHICLE_STRONG, SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED 0x17EEABE3B407ECE5, SET_VEHICLE_HAS_UNBREAKABLE_LIGHTS 0xFD75FA0D36FC7AA1, SET_DISABLE_VEHICLE_ENGINE_FIRES 0xD4F946A12EB911A0, SET_DISABLE_VEHICLE_PETROL_TANK_FIRES 0xE64FB50048F67954 (vehicle.rs:122-150); WS re-applies it on car change (event hook); a tick works too | S | | P2 |
| Unlimited nitrous | toggles | yes | have: Nitro / Infinite nitro (vehicle.cpp:551,567) | HAS_NITROUS 0xCAC43A3DF62352DD, FIT_NITROUS 0xF8D9720AB9633C40, SET_NITROUS_LEVEL 0xF8608BD96BB7A1E7 | - | | done |
| Always clean vehicle | toggles | yes | have: Wash, Dirt (%) (vehicle.cpp:449,816) - no auto toggle | RESET_ALL_VEHICLE_DIRT 0x64F3F1110638A77E, REMOVE_DECALS_FROM_VEHICLE 0x28D1EA2EEAD34512, SET_VEHICLE_DIRT_LEVEL 0x116EA2F58A73CB9F, SET_VEHICLE_MUD_LEVEL 0x9B34CD75B2EA1B68, SET_INTERIOR_DIRT_LEVEL 0x5575CDEB38C8B5A0, SET_VEHICLE_WET_LEVEL 0x9042E078A5544F60 | S | | P2 |
| Make vehicle filthy | toggles | yes | have: Dirt (%) (vehicle.cpp:816) - no splatter | the 4 dirt setters at 1.0, TRIGGER_LOCALIZED_DIRT_AT_COORD 0xB9B374CC2F030170, ADD_DECAL_WITH_PARAMS 0xD5FD8059A5ADD7F7 | S | | P3 |
| Dirt colour | spawn | yes | missing | **memory write**: ENTITY_SHADER_PARAMS (public 0x4f56f90); RGB floats at SHADER_PARAMS_RGB_A / _B (withheld; old +0x124 / +0x134). RVA only in WS | S | | P3 |
| Max out upgrades | spawn | yes | have: Customize > Max upgrades per group (mod_shop.cpp:69) | WS: a **random** part per slot (spawn.rs:1255 (old)); Yoobe: the top option | - | | done |
| Max all performance / Back to stock / Reset this vehicle | custom | no | have: Max upgrades, Reset to stock (vehicle.cpp:421) - part only | top part per performance slot (4 MAX_SLOTS) from vehicle-slots.tsv, installed with ADD_VEHICLE_CUSTOM_ITEM 0xF8D9720AB9633C40 (same hash as FIT_NITROUS) / REMOVE_VEHICLE_CUSTOM_ITEM 0xBAF45734DD937C4E; falls back to spawn::install_item / clear_slot (custom.rs:462-489, 556-598). Native first | S | | P3 |
| Save / Load / Delete setup (one per model) | custom | no | missing | settings `custom.<model>=slot:item,...;k=v`, applied with the natives above (custom.rs:604-639, 683-710) | M | | P2 |
| Paint (next colour) / Paint finish | spawn | yes | have: Paint > Colour, Finish, Respray colours (vehicle.cpp:348,357) | WS: re-points the paint def in comp+0x308 (PAINT_REGISTRY public 0xa922f70), rebuild look (APPEARANCE_REBUILD, withheld) | - | | done |
| Liveries / decals | spawn | yes | have: Wraps & liveries (mod_shop_pages.cpp) | liveries.tsv; DECAL_VTABLE (withheld; old 0x063e1150) | - | | done |
| Neon underglow | custom | no | greyed: Neon (vehicle.cpp:806-810) | SET_VEHICLE_NEON_SIDES 0x10BB3CFC3250A9D5 (custom.rs:520-532) | S | | P3 |
| Unique looks: Unique look, next variant, next upgrade, Car body | spawn | yes | missing | respawn + apply preset: VARIATION_REGISTRY 0xa922f28, ITEM_DEF_POOL 0xab83ec0 (public); VEHICLE_PRESET_VTABLE, VARIATION_BUILD (withheld). RVA only in WS; needs vehicle spawn | M | | P3 |
| Randomize looks | spawn | yes | missing | random part per slot from the appearance catalog; APPEARANCE_*_VTABLE (withheld; old 0x063e3020 / 0x063e2240 / 0x063e21f0). RVA only in WS | M | | P3 |

### World
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| ESP (modes, range; tracers, health bars, model names, arrows are NEW) | esp | yes | greyed: Misc > ESP, 27 rows (misc.cpp:198-235) | CAMERA 0xa02cf40, RENDER_SIZE 0x92d7924, ENTITY_TYPE_POOLS 0xabbe7c0 (public); CAMERA_POS / FWD / UP / FOV and ARCHETYPE_BOX* offsets withheld; tags IS_PED_A_COP 0xCC532654BF7AE433, GET_RELATIONSHIP_BETWEEN_PEDS 0xF1508EDE145A52C5; new toggles: toggles.rs NAMES 61-64. RVA only in WS | L | | P2 |
| People density (levels) | toggles | yes | have: Ghost town (world.cpp:309) - no slider | PED_DENSITY 0x20E10293D13ADD21, 0x1DF591DA54F2AAC0, 0x5E3FC76785AA9EBC | S | | P2 |
| Traffic density | toggles | yes | have: Traffic density (%) (world.cpp:337) | 0x03D84ECC9F9C8B14, 0x6F1E15F3E06E2BBB, 0x48E24B3273B0167D | - | | done |
| No trains / No boats | toggles | no | missing | SET_RANDOM_TRAINS 0x817D5675EEA93911, SET_RANDOM_BOATS 0xB1C924780BB2BB92 (toggles.rs:715-718, 1090-1093) | S | | P3 |
| Aggressive traffic | world | yes | missing | GET_DRIVER_OF_VEHICLE 0x9C8175D8D69C4A3E, SET_DRIVER_AGGRESSIVENESS 0x35EFB1C358CE09F7, SET_DRIVER_ABILITY 0xFBD03A3C4E6A0057; new: SET_DRIVE_TASK_CRUISE_SPEED 0x82CE26F7A3647B42 (world.rs:283-336) | M | | P3 |
| Weather (19 types incl. snow, held, saved) | toggles | yes | have: 14 weather rows + Hold (world.cpp:150-191) | SET_WEATHER_TYPE 0x01F6A4A5A6E8B0E5, SET_WEATHER_TYPE_FROZEN 0x247EEB5028B53208, CLEAR_OVERRIDE_WEATHER 0x9001C33C7F5C670E | S | | P3 |
| No rain | toggles | yes | missing | GET_RAIN_LEVEL 0x3ECFDDB46CE4A0B3 > 0.01 -> clear sky | S | | P2 |
| Sky: Lightning flash, Rain / Wind held | sky | no | greyed: Waves & wind, Clouds (world.cpp:182,185) | FORCE_LIGHTNING_FLASH 0xAEF05F7FC9624A4D; SET_RAIN 0xD97CF029E6C203FA, SET_WIND_SPEED 0x23FB56602FF3D27D, held each tick (sky.rs:19-21, 77-148, 188). Native only | S | | P3 |
| Ocean waves / Flood | world | no | greyed: Water Menu (world.cpp:276-282) | _OVERRIDE_OCEAN_BEAUFORT_SCALE 0x077EC09603F21411; _SET_GLOBAL_WATER_HEIGHT_OFFSET 0x0E6AB09603F21411 (0 / 2 / 5 / 10 / 25 m) (world.rs:661-712). Native only | S | | P3 |
| Slow motion | speed | yes | have: Slow motion (self.cpp:368) | SET_TIME_SCALE 0xAF7AB7A9697D509F (0.4) | - | | done |
| Stop time | speed | no | missing | **code hook** at SPEED_SITE (withheld) to hold a flying camera; game fns PAUSE_ON / PAUSE_THREADS / PAUSE_OFF (withheld) and UNPAUSE_THREADS (public 0x29d5eb0); **memory write** of the camera state (CAM_STATE_PTR, withheld) (speed.rs:28-105). RVA only in WS (withheld) | L | | P3 |
| Time of day | player | yes | have: Hour, Minute, presets (world.cpp:48,268) | SET_CLOCK_TIME 0x04D21127C5AD3A60 | - | | done |
| Freeze time | toggles | yes | have: Freeze time (world.cpp:245) | PAUSE_CLOCK 0x6D40C881B2E5A6F3 | - | | done |
| Date (day, month, year) / Game hour lasts | sky | no | missing | SET_CLOCK_DATE 0xA9D6BE1DFD52CF6D, GET_CLOCK_DAY_OF_MONTH 0x3ABB7F5A20D02869 / _MONTH 0x86154E53D2BB1703 / _YEAR 0x73B5B7451EC9235D; SET / GET / RESET_MS_PER_GAME_MINUTE 0xB7253097FB1124C7 / 0x9AFE13AD1B3472ED / 0xD20E6BAF34F4CF18 (sky.rs:9-18, 149-187) | S | | P3 |
| Reveal map (map fog) | travel | no | greyed: Reveal map (teleport.cpp:378) | SET_MINIMAP_FOW_REVEAL_COORDINATE 0xA99134918CCB7BFD on a 25 m grid in 4 ms slices, then _SET_MINIMAP_FOW_SHOULD_UPDATE 0x0815AC2C9CD55EF4 (map 0x36548962) (travel.rs:285-328). Native only; cannot be undone | S | | P3 |
| Minigame maps / Interiors / map parts (IPLs) | maps | no | greyed: Interiors (world.cpp:327-331), IPL Menu 0/14 (ipl.cpp:43-47) | **Hidden in WS** (rows 230/231); no maps module in the export; ipl-names.tsv is packed but not read. Method still unknown (DLL name IPL_STATE_LOOKUP) | M | | P3 |
| Chaos: random NPC weapons, random vehicles (also aircraft / boats; Clear chaos vehicles) | world | no | greyed: Chaos & zombies, 11 rows (fun.cpp:100-110) | GIVE_WEAPON_COLLECTION 0x338DA2FB7665FB50 with random loadouts (lo_criminal, lo_police_officer, lo_swat ...) (world.rs:365); random cars by engine spawn near roads, GET_INTERIOR_FROM_ENTITY 0xA89B909E4BE89767, GET_WATER_HEIGHT 0xD77EC09603574DC0 (world.rs:338-657). Cars need Spawn a vehicle | M | | P3 |
| Riot | world | yes | missing | every 2 s: GIVE_WEAPON_COLLECTION 0x338DA2FB7665FB50 ("lo_criminal") + TASK_COMBAT_PED 0xF8453B7B0E991B7B (world.rs:191-282) | M | | P3 |
| Anyone can die | world | yes | missing | SET_PERSCHAR_CAN_BE_KILLED 0x74F8B4CEE63F4C87 | S | | P3 |
| Kill everyone near | world | yes | greyed: Fun nearby actions (fun.cpp:113-141) | SET_ENTITY_HEALTH 0 within 50 m; skips IS_PED_A_PLAYER 0x73934974EDACB3CB, IS_ENTITY_A_MISSION_ENTITY 0xB24B442EEC7E6F09 (world.rs:29) | S | | P3 |
| Clear area / Keep area clear | world | yes | greyed: Clear area, 6 rows (world.cpp:290-303) | clear: 5 game fns with 8-byte checks, all public: SCRIPT_OWNER 0xb82e60, NONRANDOM_OCCUPANT 0x2fae00, PED_CAN_BE_DELETED 0x4c8910, VEHICLE_DELETE 0x9ea7e0, PED_DELETE 0x124d700; ENTITY_POPULATION offset withheld (world.rs:81-152). Keep clear (new): the density natives at 0 every frame (toggles.rs:788). RVA only in WS | M | | P2 |
| NPCs hostile and armed | world | no | missing | GIVE_WEAPON_COLLECTION, REGISTER_TARGET 0x05CB045DD0DA2651, TASK_COMBAT_PED, SET_PED_RELATIONSHIP_GROUP_HASH 0x7D62226D37F58B53, SET_PED_FLEE_ATTRIBUTES 0x837128368F5D2EEC, SET_PED_COMBAT_ABILITY 0xC94D0257389DD3F2, SET_PED_COMBAT_INFO 0x65906998C42CE8FF (world.rs:338-530). Native only | M | | P3 |
| Blackout | world | no | greyed: Blackout (world.cpp:285-287) | DISABLE_LODLIGHTS 0x953D811632D7B1D0 + DISABLE_VEHICLE_DISTANTLIGHTS 0x2E0E737BE23808C2 (toggles.rs:440-443, 791-794); WS also dims timecycle vars through the timecycle hook. The natives part is S | S | | P3 |
| Radio: next track | world | no | missing | _GET_PLAYER_RADIO_STATION_HASH 0x0329D4DB2FC4C2D5, GET_CURRENT_TRACK_SOUND_NAME 0x82C12348BE8EF532, _GET_CURRENT_TRACK_TIME_REMAINING 0xC5B48E0FBDE625BF, _SKIP_RADIO_STATION_FORWARD 0x26B0B99597630CA0 (world.rs:154-174) | S | | P3 |
| Spawn props / buildings; Search props; Recently used; Delete last / all mine | props | yes | greyed: Props (spooner.cpp:324-328,411-417) | engine object build: WORLD_ADD (public 0x509c0b0); OBJECT_CREATE, ENTITY_PLACE, PHYSICS_ADD, DESC_INIT (withheld); crash journal; prop-catalogue.tsv. RVA only in WS | L | | P2 |

### People & bodyguards
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Spawn person / Count / Quick pick / Pick from every model | people | yes | have: Spooner peds & animals, 1,664 rows (spooner.cpp:348; needs PIN/UNPIN) | PED_TASK 0x50C400F33D4A0D55 / CREATE_PED 0xC3A8018F37C83A00 task; TASK_STAND_STILL 0x126CE6A66E641EC1 | - | | done |
| Spawn enemies | people | yes | greyed: Spawn and attackers (bodyguard.cpp:576-593) | REGISTER_TARGET 0x05CB045DD0DA2651, TASK_COMBAT_PED 0xF8453B7B0E991B7B, GET_SCRIPT_TASK_STATUS 0x79CD772A880E4147 | S | | P2 |
| Spawn a copy of the nearest person | people | yes | missing | model key ent+0x20 -> +0x60 plus the worn outfit (people.rs:1394-1458); spawn as above | M | | P3 |
| Saved people (now 20 slots) | people | yes | missing | settings `personN=model,outfit` (SAVED_COUNT people.rs:1460) | S | | P3 |
| Nearby people: Freeze, Invincible, Flee, Calm, Angry, Release (+ Hands up, Cower, Wander NEW) | people | yes | greyed: Fun nearby actions (fun.cpp:113-141); Everyone flees works (:126) | CLEAR_PED_TASKS 0xE9500D321E10C3ED, TASK_FLEE_PED 0x9202831602BAE8A5, SET_BLOCKING_OF_NON_TEMPORARY_EVENTS 0x9268240B607556B2, TASK_WANDER_STANDARD 0xD8B095E444631F88; new: TASK_HANDS_UP 0x865806EF0D154CE6, TASK_COWER 0x716F71EAC14E0161 (people.rs:1558-1575) | M | | P2 |
| NPCs near me page / The person I look at | npcs | no | missing | ped pool walk (40 m, max 20), IS_PED_MALE; per person: play as, copy, hands up, cower, wander, give weapon, outfit back, recruit (npcs.rs:248-269); look-at = 60 m camera ray + cone (people.rs:1717). Pools: RVA only in WS | M | | P2 |
| Bodyguards: spawn, count, presets, any model | people | yes | have: Spawn bodyguard(s), Count, Pick model (bodyguard.cpp:343,408-419) | guard setup natives (people.rs:277-312 (old)); SET_PED_COMBAT_ATTRIBUTES 0xF86A1FE660886B8C | - | | done |
| Bodyguards: follow me / hold position | people | no | greyed: Follow me (bodyguard.cpp:365) | SET_PED_AS_GROUP_MEMBER 0x9A24CE4A60CB7F01, REMOVE_PED_FROM_GROUP 0x04EB943D128BFF80, SET_PED_CAN_TELEPORT_TO_GROUP_LEADER 0x4C0DB9B8D1D0BDBF, GET_PED_GROUP_INDEX 0x4B18598A0E9D1ECC; hold: TASK_STAND_STILL + SET_PED_KEEP_TASK; run with call_in (people.rs:1628-1652) | S | | P2 |
| Bodyguards: attack (my target, nearest person) | people | yes | have: Attack my target (bodyguard.cpp:370) | GET_PLAYER_TARGET_ENTITY 0x6637598F5199C222, TASK_COMBAT_HATED_TARGETS 0x5D642A687E7D4A9E | - | | done |
| Recruit the nearest person / the person I look at | people | no | missing | guard setup + SET_PED_AS_GROUP_MEMBER, max 10; refuses story characters and police (people.rs:1676-1688, 1752-1773) | M | | P2 |
| Bodyguards invincible / Heal bodyguards | people | no | have: Invincible (bodyguard.cpp:354) - heal missing | invincible: people.rs:541; heal: SET_ENTITY_HEALTH to max, SET_PED_LOCO_INJURED 0xA7167B7E74C34F7E, CLEAR_PED_BLOOD_DAMAGE 0x5A5BA7E8701DD98A (people.rs:735-757) | S | | P3 |
| Bodyguards' weapon | people | no | greyed: Give weapon, Weapon (bodyguard.cpp:346,416-433) | GIVE_WEAPON task + SET_CURRENT_PED_WEAPON + SET_PED_AMMO_BY_TYPE (people.rs:682-727) | S | | P2 |
| Guards ride with you | people | yes | greyed: Vehicle convoy (bodyguard.cpp:566-572) | SET_PED_GROUP_MEMBER_PASSENGER_INDEX 0x139430C3F4224726, TASK_ENTER_VEHICLE 0xB92F63573DF1AF55, TASK_VEHICLE_ESCORT 0xA0CFDBFFF0591B48 | M | | P2 |
| Dismiss bodyguards | people | yes | have: Delete all (bodyguard.cpp:344) | SET_PED_AS_NO_LONGER_NEEDED 0xC9AB631CDA6A22BD, DELETE_PED 0x066C9A3A33F10EBF | - | | done |

### Teleport & places
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| To map waypoint | menu | yes | have: Teleport to waypoint (teleport.cpp:277) | GET_WAYPOINT_COORDS 0x3C0878C4D64CF2F8; GET_GROUND_Z_AND_NORMAL; FREEZE_ENTITY_POSITION 0x294E68AB82610485 for 2 s, then ground again | - | | done |
| Safe landing (ground or water, fall-through rescue, with your car) | travel | no | missing | freeze, REQUEST_COLLISION_AT_COORD 0x9D5FCC36F5C8DF0E, wait for HAS_COLLISION_LOADED_AROUND_ENTITY 0xAD4630A3414E9FF6, probe GET_GROUND_Z_AND_NORMAL at stepped heights, GET_WATER_HEIGHT 0xD77EC09603574DC0; goes home if all fail (travel.rs:10-200). Native only (GROUND_PROBE / HEIGHTMAP_HEIGHT are used by spawn.rs, not here) | M | | P2 |
| To mission objective | spawn | yes | greyed: Teleport to objective (teleport.cpp:310, "not a native") -> ported (ws2) | GPS slots 1 / 2 / 3: HAS_ROUTE_IN_GPS_SLOT 0xA62271C0366ECBA9, _GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT 0x249A764B1F4692DB (spawn.rs:943-945) | S | | ported (ws2) |
| 50 m forward / 20 m up | spawn | yes | have: Teleport forward, Teleport up (teleport.cpp:336,356) | SET_ENTITY_COORDS 0xF9F5FD94F97BC258; moves your car too | - | | done |
| Saved positions (10, kept on disk) | positions | yes | have: Save / Teleport to saved position (teleport.cpp:389,403) - memory only | positions file, `slotN=x,y,z,heading,car`; GET_ENTITY_HEADING 0x91D0AAF83DCF226A | S | | P2 |
| Places (search, nearest 40, region, kind) | places | no | have: Places pages, 2,142 rows (teleport.cpp:482) | places.tsv (community map data, CC BY 4.0) | S | | P3 |
| Go to coordinates | travel | no | missing | text entry (menu.rs:2632), parse "x y [z]" (travel.rs:222-240), then Safe landing | S | | P3 |
| Nearest road | travel | no | missing | _FIND_CLOSEST_VEHICLE_NODE 0x079672557DDCDDD8 + GET_VEHICLE_NODE_POSITION 0xDB211E0471728D00 (travel.rs:241-284) | S | | P3 |
| Into the nearest train | vehicle | no | missing | **Hidden in WS** (row 247); no code in the export. Method still unknown | M | | P3 |
| Go back / Go forward again | menu, travel | no | missing -> ported (ws2) | keeps the spot before each teleport; go_back swaps it with the current one (teleport + 2 s freeze) (menu.rs:1840-1863). Native only | S | | ported (ws2) |
| Nuke the waypoint | world | yes | missing | ADD_EXPLOSION 0x6256DACF8290A709, type 55, 9 spots, waypoint at least 150 m away (world.rs:62) | S | | P3 |
| Save the free camera's spot | positions | no | missing | positions::save_camera (menu.rs:1425); needs Free camera | S | | P3 |

### Missions / Story
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Skip checkpoint | mission | yes | missing -> ported (ws2) | SUBMIT_SCRIPT_EVENT 0xE220C2324E227F3C (payload code 4 = SKIP_STAGE), sent with call_in from the script thread that owns EVENT_TYPE 0xB73A81DDDB2C9477 (mission.rs:19-46) | M | | ported (ws2) |
| Auto-skip checkpoint on fail | mission | yes | missing -> ported (ws2) | after IS_PED_DEAD_OR_DYING 0x7736AFC7CCE82124 / IS_PLAYER_BEING_ARRESTED 0x9C3A7C8B37E7C516 / IS_SCREEN_FADED_OUT 0x20D007B80AB8D37F, presses INPUT_GAME_MENU_OPTION 0xFBD7B3E6 with SET_CONTROL_VALUE_NEXT_FRAME 0x045C4FA1175DA798 (mission.rs:66-90) | S | | ported (ws2) |
| Skip cutscenes | toggles | yes | missing -> ported (ws2) | IS_CUTSCENE_PLAYING 0x5729033625EDA6F2 -> SET_CONTROL_VALUE_NEXT_FRAME with INPUT_SKIP_CUTSCENE 0xCDC4E4E9 (toggles.rs:831) | S | | ported (ws2) |
| Skip mission (cannot be undone) | mission | no | missing | **script code patch**: finds the mission controller program (hash 0xB63FE7D7) through SCRIPT_THREADS (public 0x9df7858) + withheld offsets; checks 25 bytes at CONTROLLER_JCC (withheld offset) in its bytecode, writes a 22-byte payload, then puts the bytes back after about 150 ms (mission.rs:102-157). **Changes saved progress** | M | | P2 |
| Mission events (send an event code) | mission | no | missing; Mission Replay greyed (misc.cpp:430) | the Skip checkpoint path with any code (mission.rs:19-46) | S | | P3 |
| Skip intro movies | darner | no | missing | writes the launcher's own settings file (darner, VIctory); applies at next start (menu.rs:1378) | S | | P3 |
| Fast-forward the opening | mission | no | missing | **Hidden in WS** (row 246); only the toggle name is left (toggles.rs:134), no code. Method still unknown (DLL names OPENING_READER_A/B, OPENING_FLAG) | S | | P3 |

### Camera & graphics
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| First person (key + pad combo) | toggles, gamethread | yes | greyed: First person (on foot) (self.cpp:196) | CAM_SETTINGS (public 0x5073c20) + CAM_REQUEST_VIEW (withheld; old 0x041F8D60)(c, 2) each game-thread tick (toggles.rs:835-845, gamethread.rs:20-22); state: IS_IN_GAMEPLAY_CAM_VIEW_MODE 0xBCEC04005EA61048; restore SET_GAMEPLAY_CAM_BASE_VIEW_MODE 0x9A7EE6A1D6661AD0. Needs the game-thread hook. RVA only in WS | M | | P1 |
| Free camera | toggles | yes | greyed: Free cam (misc.cpp:288-297) | CREATE_CAMERA 0x15B993B9A8320786, SET_CAM_ACTIVE 0x9EC7FF3778D6A435, RENDER_SCRIPT_CAMS 0x1B6BD1B0CCD7EE98, SET_CAM_COORD 0x611B6219061182BE, SET_CAM_ROT 0xF52878E69C20597E, SET_FOCUS_POS_AND_VEL 0x99BABF1DDA091077; new: GET_GAMEPLAY_CAM_COORD 0xF467A691A6ACDFDF, GET_GAMEPLAY_CAM_FOV 0x311391AF095691A5, SET_CAM_FOV 0x77262BD6D89991A6, ADD_CONTROL_REQUEST 0xFCF521ABE199E7EF (toggles.rs:1513-1528) | M | | P2 |
| Field of view / Reset | fov | no | greyed: FOV, Reset FOV (misc.cpp:284-285) | **code hook** at FOV_SITE (withheld): the stub multiplies the camera FOV (cam+0x70) by a factor, clamped 1-130 (fov.rs:21-80) | M | | P2 |
| Vignette (Game / Off / colours) | toggles | yes | greyed: No vignette (misc.cpp:359-364) | **code hook** on the timecycle task TC_TASK (withheld, 16-byte check); calls TC_UPDATE (public 0x52a9590); TC_KEYFRAME withheld (toggles.rs:997-1062). RVA only in WS | M | | P2 |
| Graphics: DOF, Motion blur, Colour filter, White balance, Chromatic aberration, Tint R/G/B, Reset | toggles | no | greyed: Effects Menu sliders (misc.cpp:367-377) | same hook; timecycle var ids (toggles.rs:851-875): vignette 0x2e2-0x2e5, DOF 0x298 / 0x29b / 0x29f-0x2a1, motion blur 0x291 / 0x293 / 0x2a6, colour filter 0x2bb-0x2bd / 0x2c2-0x2c4 / 0x2d8-0x2db, white balance tint 0x436 (row hidden in WS), chromatic aberration 0x336 / 0x337, tint 0x2a7-0x2a9 | M | | P2 |
| Screen look (15 looks) | toggles | no | greyed: Post Effects camera (misc.cpp:348-350) | timecycle modifiers: SET_TIMECYCLE_MODIFIER 0xDF6B189FEBC2F881, GET_TIMECYCLE_MODIFIER_INDEX 0x6C1D4C2C58FAC6BD, CLEAR_TIMECYCLE_MODIFIER 0x29CB6E04F1C0B50D (toggles.rs:151-167, 383-424). Native only | S | | P3 |
| Night / Thermal vision | toggles | no | greyed: Night vision, goggles (misc.cpp:359-364) | night: SET_TIMECYCLE_MODIFIER 0x8655EAC1 (toggles.rs:148, 780-787); thermal: _SET_THERMAL_VISION_ACTIVE 0xC9A1158E603136A2 (toggles.rs:774). Native only | S | | P3 |
| Hide HUD | toggles | yes | missing | PHOTO_MODE_THIS_FRAME 0x21A3A4042A77F3DC each frame (toggles.rs:800-801) | S | | P2 |
| No black bars | toggles | yes | missing | **Hidden in WS** (TOGGLE+42); only the constant is left (toggles.rs:122). Old method: **code patch** LETTERBOX_OFF (old RVA 0x03238F10, `C6 05 rel32 01 C3`) | S | | P3 |
| Position & FPS | toggles | no | greyed: Overlay FPS / frame time (misc.cpp:435-440) | GET_ENTITY_COORDS 0x6C660BB25792A0F9, heading and clock, drawn by the menu (toggles.rs:611-635) | S | | P3 |

### Money & relationship
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Wallet & bank (readout) | wallet | yes | missing | inventory walk; keys CHARACTER_SLOTS 0xDEA71BFA / 0xD07C7F8D, BANKS 0x33D93B8C, ACCOUNT 0x00FC0216; amount at ITEM_COUNT (withheld; old item+0x18) (wallet.rs:106-123) | M | | P2 |
| Give cash (fill wallet) | wallet | yes | greyed: Add/Remove cash (stats.cpp:66, kMoney) | cash add INV_ADD_ITEMS_CHECKED (public 0x11fc930; CASH 0x7C407083, reason 0xBC9403C8) on INVENTORY_GET (public 0x50ab0d0). RVA only in WS | M | | P2 |
| Fill the bank | wallet | yes | greyed: Add/Remove bank (stats.cpp:66) | create_stack(account, slot 0x9E5F7B71, CASH, amount): inventory transaction (INV_* public). RVA only in WS | M | | P2 |
| No wallet limit | wallet | yes | missing | **memory write**: raises the cash cap entry (slot 0xF8248DC6) to 0x7FFFFFFF in the item def (ITEM_DB 0xabb75a0, ITEM_DEF 0xb1ed80 public; slot-table offsets withheld); restored on unload (wallet.rs:21-105). RVA only in WS | M | | P3 |
| Empty the bank | wallet | yes | missing | remove_item on the bank stacks (wallet.rs:125-132); press twice (menu.rs:1477-1484) | S | | P3 |
| Lock cash | wallet | no | missing | on each InventoryChanged event (**code hook** at INV_SUBMIT_TXN, public 0xdaaba0 with 8-byte check) reads cash with MONEY_CASH_NOW (public 0xb7c9e0) on the game thread and gives back any loss with give_cash (wallet.rs:167-208). RVA only in WS | M | | P3 |
| Relationship status (5 states + Natural) | character | yes | greyed: Relationship (stats.cpp:59-61, "changes saved progress") | SET_RELATIONSHIP_STATE 0x3F29BC097139E9E0, SET_RELATIONSHIP_LEVEL 0xE511D254B392363D; bounds SET/CLEAR_RELATIONSHIP_UPPER_BOUND 0xB73A05ABFF4ED420 / 0x1801667A89FC9FD1, LOWER 0x2A5FB5EBF1CD7145 / 0x415CCE4D7FD22084 (character.rs:10-20) | S | | P2 |

### The menu itself
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Credits row ("worldsmith by worldsmithh") | - | no | missing | menu row + NOTICES/worldsmith-NOTICE.md (licence term) | S | | P1 |
| Context rows (hide rows that don't fit) | menu | yes | missing | `applies` (menu.rs:1938): no car, not hurt, ... | M | | P2 |
| Closed-menu prompt + act key (F6) | menu | yes | missing | every 2 s while closed, a 6 s prompt: tracker (0xbcd8a25f), car on its side, wanted, locked car (menu.rs:1117-1197 (old)); drawing: menu.rs:3720-3740. WS v2026.12.11 hides the act-key rows 8 and 93 | M | | P1 |
| Hide prompts | menu | no | missing | turns the prompt above off. Hidden in WS (row 161) | S | | P3 |
| Quick menu (10 rows, own key / pad combo) | quick | no | missing (only the R3 + D-pad open chord) | **Hidden in WS** (menu.rs:419); only row ids remain (menu.rs:348-355). Pure menu code: build Yoobe's own | M | | P1 |
| Search (Tab, pad Y, synonyms) | menu | yes | greyed: Search this page (debug.cpp:105-109) | ranks translated labels and help text, synonyms (menu.rs:149-211 (old)) | M | | P1 |
| All values (step, typed value, default, tested range) | values | no | have: Debug > Preview rows (debug.cpp:53-88) - part only | values.rs: menu-side table of steps, defaults and ranges; no game calls | M | | P2 |
| DualSense / DualShock 4 | dualsense | no | missing (XInput only) | raw HID: finds Sony (VID 0x054c) devices with HidD_GetAttributes, reads reports with CreateFileW / ReadFile (dualsense.rs:12-23, 145-181) | M | | P3 |
| Translations / Language | lang | yes | have: language.json, Language (settings.cpp:48-66) | WS: Windows display languages, many tables | - | | done |
| Unload row | menu | yes | missing (loader hot-unload exists) | writes `unload.request`; the loader unloads | S | | P2 |
| Keys page (rebind in the menu; open-menu and first-person pad combos) | hotkey | yes | missing (settings.txt only) | "Press the key you want (Esc keeps the old one)"; pad picks in hotkey.rs (menu.rs rows 92, 99, 275) | S | | P3 |
| Game speed with menu open | menu | no | have: Time while menu is open (misc.cpp:444) | - | - | | done |
| Reset everything | menu | yes | missing | press twice within 3 s: every toggle off, picks to defaults, Natural reputation, guards gone; saved positions and cars stay (menu.rs:1587-1600, 3025) | S | | P3 |

### Plumbing
| Feature (Worldsmith label) | WS module | In old source? | Yoobe status | Method | Effort | Priority | Suggested |
|---|---|---|---|---|---|---|---|
| Native calling (.pdata scan, Ctx) | scriptthread, natives | yes | have: ParseNativeHandlers, CallNative (script_bridge.cpp:122-132) | WS now scans .data for runs of handler pointers (natives.rs:30-86); Yoobe's .pdata scan still works | - | | done |
| Script-thread entry (PLAYER_PED_ID) | scriptthread | yes | have: call-site hook at +0x1a (script_bridge.cpp:159-185) | WS patches the entry; its prologue check `56 57 53 48 83 ec 30 83` (PLAYER_PED_ID_HANDLER_CODE, public) | - | | done |
| Affine jobs (run in the thread that owns a script type) | scriptthread | yes | have: ScriptTasks::OnThread / OnOwner / After (script_task.h:163-167); no elected thread, so use OnThread | `call_in` (scriptthread.rs:135); GET_ID_OF_THIS_THREAD 0x9410969FAAADA3CB | M | | done |
| Game-thread hook | gamethread | yes | probe: log-only hooks on the three calls into the frame flush (core/game_thread_win.cpp); queue closed until docs/in-game-checks.md "Worldsmith phase 1" passes | **code hook** at GAMETHREAD_SITE (withheld; old 0x051F20F0) with an 8-byte check (gamethread.rs:9-10, 64-71). RVA only in WS (withheld): we must find our own site | M | | P1 |
| Script tasks (PIN / UNPIN) | scriptspawn | yes | have: signatures (core/addresses.cpp) | PIN 0x381a110 / UNPIN 0x205d410 (public). RVA only in WS; Yoobe already has its own signatures | - | | done |
| Entity pools + entity -> handle | game, esp | yes | have: core/entity_pools (vehicles 2, peds 3 with the PED_POOL fallback, objects 4; ENTITY_TO_SCRIPT_HANDLE; ENTITY_FROM_ID) | ENTITY_TYPE_POOLS 0xabbe7c0, ENTITY_TO_SCRIPT_HANDLE 0x2a6520 (public); pool offsets (POOL_LIVE, POOL_FLAG_SIZE ...) withheld. RVA only in WS | M | | done |
| Inventory transactions (create / remove item) | garage | yes | missing | INV_BEGIN_TXN 0x2ec2410, INV_OP_INIT 0x2eba520, INV_TXN_ADD 0x15a4f20, INV_OP_DROP 0xbfe920, INV_SUBMIT_TXN 0xdaaba0, INV_TXN_REMOVE 0x1d82990 (public); ITEM_* offsets withheld. RVA only in WS | L | | P1 |
| Car item install / rebuild look | spawn | yes | have: mod shop functions (mod_shop.h) | VEHICLE_APPEARANCE_COMPONENT 0x4e68150, COMPONENT_INSTALL_DEF 0x3d1e560 (public); APPEARANCE_REBUILD (withheld; old 0x0082c970). RVA only in WS; Yoobe has its own signatures | - | | done |
| Pad patching (17 call sites) | padmenu | yes | have: pad gate (pad_gate.h) | PAD_WRITE_SITE_01..17 0x7a4339..0x7a4671 (public). RVA only in WS; Yoobe scans | - | | done |
| Timecycle hook (vignette, graphics, blackout) | toggles | yes | missing | see Vignette. TC_TASK withheld | M | | P2 |
| Game event hooks | events | no | missing | 5 **code hooks** with a flag-byte trampoline (events.rs:15-21, 54-74): InventoryChanged at INV_SUBMIT_TXN (public), BodyParam at SET_FLOAT_PARAM (public), VehicleCreated at VEHICLE_FACTORY, VehicleChanged at PED_STATE_BIT_SET, PlayerShot at GUN_SHOT_PLAYER_SPREAD (all withheld) | M | | P3 |
| Build check | locate | yes | have: build check (logfmt.cpp:27-29) | RSDS GUID + age + SizeOfImage (locate.rs identify) | - | | done |

## 4. Excluded, with the reason

- **Nudity, explicit body sliders and jiggle** (undressing rows, "What you wear" / "Skin pieces" / "Take clothes off", bodyguards no clothes, skin and body-hair layers, breast/genital sliders, chest/butt physics, `jiggle.rs`): the user does not want them.
- **Edition unlock** (`player.rs`: special edition, pre-order and membership checks answer "owned"; signatures EDITION_*): it unlocks paid content the user has not bought, so it is excluded.
- **Online-related features:** Worldsmith has none except the membership check inside the edition unlock above. Yoobe's own ViceOnline page (31 greyed rows) stays out of scope.
- **Dev-only tools:** `shot` (screenshots), the F5 player snapshot, F11/F12 prop stepping, the dev pipe commands, the `*_dev` outfit helpers, the vmhook diagnostics and the DEV_* off switches.
- **Worldsmith's community link** (fluxer.gg) and its menu art: they belong to Worldsmith, not Yoobe.

## 5. Overlaps with Yoobe's own work

- **Mod Shop vs the WS car-item method.** Both use the same vehicle item component (comp_of, install, rebuild look); Yoobe's mod shop is already credited to Worldsmith (CREDITS.md:20-25). Yoobe's paint is a single compare-and-swap in the car's item list, which matches WS's respray. WS "Max out upgrades" puts a **random** part in each slot (spawn.rs:1255 (old)); Yoobe's puts in the **top** option, as the user decided. Keep Yoobe's; a "Randomize" row can be added separately. WS's new Customise page installs parts with the natives ADD/REMOVE_VEHICLE_CUSTOM_ITEM first (custom.rs:462-489), a cheaper path for Yoobe too. Port WS's per-model save/load setup into the Yoobe page; do not build a second Customise page.
- **Character mask / Soft swap vs WS swap.rs.** swap.rs uses CHANGE_PLAYER_TO_PED: a live, temporary take-over of a ped, which Yoobe already uses for Play as. Soft swap is a different thing: it writes two game data fields (Lucia first; Jason is greyed) and lasts until Undo. Keep both, with clear labels. "Switch Jason / Lucia" and "Play as nearest person" add to swap.rs-style rows and do not touch Soft swap.
- **Drift.** Worldsmith has no equivalent; only the call shapes are credited (CREDITS.md:27-28). Flying car and Power boost act on the same car, so test them with Drift mode on.
- **The live Yoobe theme.** Keep Yoobe's renderer, theme and effects; Worldsmith rows come in as rows only. The quick menu, search, prompt and values page must draw with Yoobe's theme. WS menu size and opacity can become theme settings.

## 6. Plumbing comparison

| Part | Worldsmith (v2026.12.11) | Yoobe | Adopt? |
|---|---|---|---|
| Native calling | scans .data for runs of handler pointers (natives.rs:30-86); old: .pdata scan; Ctx {args, ret, argc, retc=4} | .pdata scan and the same Ctx (script_bridge.cpp:122-132, natives.h:20-70) | nothing new |
| Script-thread entry | patches the first 8 bytes of the PLAYER_PED_ID handler (check `56 57 53 48 83 EC 30 83`); one "elected" thread, sticky for 1 s | hooks the `E8` call site at +0x1a (bytes +0x18..+0x1f); the two never share bytes and chain in either load order | keep Yoobe's; WS's **affine jobs** (`call_in`) are had: ScriptTasks::OnThread / OnOwner / After |
| Game-thread hook | GAMETHREAD_SITE, withheld (private.tsv), 8-byte check | probe (log only, option C) | **adopt**, with our own site and signature. Needed for first person, fast run, the wallet cap, cash lock and raw engine calls |
| Script tasks | PIN / UNPIN at public RVAs 0x381a110 / 0x205d410, TEB walk | PIN/UNPIN found by signature; 3,702 rows work without them | keep Yoobe's |
| Pad patching | the same 17 `E8` sites (public RVAs), each checked to target WRITE_BUTTON / WRITE_TRIGGER / WRITE_LEFT_STICK; 3 s deadline | the same 17 sites, found by scan, all-or-nothing, 3 s dead-man | keep Yoobe's (see the risk below) |
| Addresses | **no signature scan.** public.tsv has 131 RVAs, 19 8-byte code checks, 84 offsets and 416 native hashes; private.tsv names 49 RVAs, 10 code checks and 276 offsets with values withheld. The build is matched by CodeView GUID + age + SizeOfImage (locate.rs) | signatures only, each must match once; "missed <name>" greys only its rows | **signatures only**: build each one ourselves from the public RVA on our copy of the 1.0.2.1 exe and check it matches once in .text. The 8-byte checks are not unique (VEHICLE_DELETE, PED_DELETE and VEHICLE_CREATE share `56 48 83 ec 20 48 89 ce`). Withheld names need our own RE |
| Code patches | one helper (vmhook `patch` / `patch_with` / `store_code`): trampoline page, 8-byte compare-and-swap, restore on unload | hooks only, today | adopt the pattern per phase, with the user's OK |
| Game events | 5 hooks feed callbacks (events.rs) | none | only where a tick cannot do the job (PlayerShot, InventoryChanged) |

**Risks**
- **Pad gate coexistence.** Whichever mod loads second finds the 17 call targets already re-pointed, so it does not install. WS then logs "the game keeps the controller", and Yoobe's all-or-nothing scan stays off. Nothing breaks, but the second menu does not block the pad. Keep the strict checks, and never restore bytes Yoobe did not write. A hot-reload of yoobe-core can hand the sites to WS.
- **Shared sites.** Every WS patch checks 8 bytes first. If Yoobe hooks the same site, WS sees "unexpected bytes" and turns that feature off. Pick different sites, or chain the way the +0x1a call site does.
- **Code hooks and patches** go beyond Yoobe's current "hooks only" rule: the game-thread site; the timecycle task (vignette, graphics, blackout); FOV_SITE; SPEED_SITE (stop time); SKEL_POSE (poses); the 5 event hooks; the 5-byte spread patch; the letterbox byte; and the mission-controller **script bytecode** patch (skip mission). Each needs a byte check, a self-disable and the user's OK.
- **Memory writes:** carry limits, wallet cap, the unstick state-set count, plate text, the fast-run multiplier, shader RGB (dirt colour), the camera state (stop time).
- **Saved progress:** Make mine, Own all outfits, cash and bank, Skip mission, Relationship, Criminal profile (Q4).
- **Withheld addresses** need our own RE on 1.0.2.1 and are the slowest rows: GAMETHREAD_SITE, CAM_REQUEST_VIEW, TC_TASK / TC_KEYFRAME, FOV_SITE, SPEED_SITE, PAUSE_*, VEHICLE_FACTORY / _CREATE_FROM_DESC / _REGISTER, DESC_*, OBJECT_CREATE / ENTITY_PLACE / PHYSICS_ADD, SPREAD_CALL, GUN_SHOT_PLAYER_SPREAD, PED_STATE_BIT_SET, APPEARANCE_REBUILD, COMPONENT_REMOVE_SLOT, GARAGE_*, PRESET_STORE, and many offsets.
- **The old body.rs memory scan** (Fitness) reads all private RW memory. WS dropped it from the export and hid Fitness, so treat it as unproven.

## 7. Suggested build order

1. **Plumbing** (L): Credits row + NOTICE copy; game-thread hook (site withheld: find our own); entity pools + handle and inventory transactions (public RVAs, our own signatures); affine jobs (`call_in`).
2. **Quick wins** (**done: phase 2, 2026-12-12**, see docs/ws-phase2-quick-wins-map.md and the in-game checks, all still PENDING; the Q4 rows were approved, the gate constants are true) (15 rows, all S, native only): Damage proofs, Stagger-proof, No fall damage, Fast health regen, Explosive ammo, Clear heat (all natives now named), Suspect stars, Lock suspect stars, Lock car, Hazard lights, Auto-repair, To mission objective, Go back / forward, Skip cutscenes, Auto-skip on fail. Also Noclip (M) and Skip checkpoint (M, needs affine jobs). Next, the P2 rows that are now native-only S: No random police, Stop the vehicle, Seatbelt, Remove all weapons, Save / give back weapons, One-hit kill, No dents, Wetness, Top speed / power, Bodyguards follow / hold / weapon.
3. **Character & body** (M): Switch Jason / Lucia (S), Dances & emotes (S: native only, plus a rebuilt emotes.tsv), First person (M: game-thread hook + withheld CAM_REQUEST_VIEW). Fitness is now P2: WS hid it.
4. **Cars** (L): Spawn a vehicle and Remove spawned (**done: 2026-12-12**, vicehook's create block instead of our own factory RE; docs/spawn-vehicle-map.md), Get into / Bring nearest vehicle (S/M, needs pools), Remove tracker (M; run it on car change, as WS now does). Make mine, Bring my vehicle and Call from a garage are now P2: WS hid the whole My vehicles page in v2026.12.11.
5. **Menu experience** (M): Closed-menu prompt, Quick menu (Yoobe's own design), Search.
6. **The rest:** all P2, then P3 rows, in table order.

**What the new source settled.**
- Every "unknown until new source" row now has a method, except 5 whose rows WS hid and whose code is not in the export: Race catch-up, Interiors / IPLs, Into the nearest train, Fast-forward the opening, Quick menu.
- No old-RVA row gets a WS signature (vehicle spawn, garage, wallet, first person, fast run, vignette and graphics, clear area, ESP, props, dirt colour, outfits, game thread, pools, inventory, pin/unpin). WS uses fixed RVAs only: for public RVAs we write our own signature from the address; withheld ones need our own RE.

**Data-file names.** Real names: catalogue = `prop-catalogue.tsv`, models = `ped-models.tsv`, presets = `vehicle-presets.tsv`, slots = `vehicle-slots.tsv`, variants = `unique-variants.tsv`, vehicles = `unique-vehicles.tsv`, names = `names.txt` / `names2.txt`. There is no `gameemotes.tsv`; the file is `emotes.tsv`. All 21 files ship compressed inside the DLL (props.rs:37) and are not in the repository.

### 7.1 Data lists to rebuild from game files

The user decided to rebuild these lists from the game files with our own tools (SixNG, E:\GTA Modding), not to extract them from the DLL. The table below shows how WS parses each file, so our rebuild can produce the same columns. Hashes are hex. `#` lines are comments.

| File | Columns (as WS reads them) | What the code needs | Read at |
|---|---|---|---|
| vehicles.txt | space-separated: `model-hash(64) name WxDxH`; the name may be a path `Class\|Sub\|Name` | hash -> model name and size; class from the game when there is no path; model name -> `<name>_base_spec` joaat for presets | menu.rs:685-728; spawn.rs:1520, 1570; garage.rs:504-510; world.rs:543; esp.rs:236 |
| vehicle-names.txt | one model name per line | joaat(name) matched to the model-info name hash, and to `vehiclespec_<name>_base_spec_item` | garage.rs:232-235, 524-525 |
| ped-models.tsv | tab: `model-key(64) \t (unused) \t model name` | name prefix groups the people page: `cs` story, `g` gangs, `s` services (cop / army / security words), `a_f` / `a_m` + age y / m / o; `cr` names skipped | people.rs:79-93; menu.rs:859-899 |
| animals.tsv | tab: `model-key \t group 0-9 \t name` | 10 groups (animal.rs:21); groups 2 and 3 are birds (they fly) | animal.rs:28-42 |
| names.txt / names2.txt | space-separated: `hash name WxDxH` | props / buildings; drops names with `_lod`, `slod`, `proxy`, `_shad`, `decal`, `gi_`; minimum size 0.05 m / 0.5 m; groups by `_` parts; ESP loot labels for items under 1 m | menu.rs:721-726; esp.rs:640-668 |
| prop-catalogue.tsv | tab: `hash \t name \t size \t group` | used instead of names.txt when present; 30 groups (menu.rs:758); pages of 200 | menu.rs:767-797 |
| props.txt | `name = hash` | name lookup for props | props.rs:50-64 |
| weapon-models.txt | space-separated: `hash name [size]` | ESP weapon pickup label from the name prefix (`w_ar_`, `w_pi_` ...) | esp.rs:640-680 |
| weapon-presets.txt | `preset-hash name`; name split by `_`, the 4th token is the category | weapon variant names and groups | weapons.rs:155-172 |
| emotes.tsv | tab: `group \t scenario name \t label`; the scenario is joaat'd at load | 9 groups (emote.rs:15) | emote.rs:17-30 |
| vehicle-slots.tsv | tab, two kinds: `slot \t slot-hash \t group word \t label` and `part \t slot-hash \t item-hash \t level` | group words: respray, liveries, decals, underglow, plates, performance, wheels, interior, hidden (else bodywork); level orders parts for Max | custom.rs:59-82 |
| liveries.tsv | tab, 6+ columns: col 0 model hash (16 hex digits), col 2 item hash, col 5 name; cols 1, 3, 4 unused | livery names; rows named "decal ..." / "paint ..." are skipped | spawn.rs:1116-1122 |
| vehicle-presets.tsv / unique-variants.tsv | tab, 4+ columns: col 0 model hash (16 hex digits), col 2 label, col 3 look / preset id; col 1 unused | presets (shown as Collections) / unique variants per model | spawn.rs:1061-1066, 1097-1133 |
| unique-vehicles.tsv | tab: `look-id \t category` | Collections sub-groups | spawn.rs:1551-1562 |
| wardrobe.txt / appearance.txt | tab: `kit-hash \t category \t sub \t fits (letters) \t owner model-hash` | the menu filters by the fits letters; owner model = whose wardrobe must be loaded | outfit.rs:254-266; menu.rs:804-823 |
| places.tsv | tab, 8 columns: `x \t y \t region \t district \t kind \t flags \t name \t area` | search, nearest 40, region and kind pages. Community map data (CC BY 4.0), not game files: keep Yoobe's own list | places.rs:67-77 |
| ipl-names.tsv, property-names.tsv | packed in the DLL, but no code in this export reads them | - | props.rs:37 |

## 8. Open questions for the user

1. ~~May we fetch the new source?~~ **Answered: yes.** It is cloned read-only at `%USERPROFILE%\dev\leonida-pc\reference\worldsmith-src-2026-12-11\` (v2026.12.11, 6b8a789).
2. ~~Approve game-data and code writes per phase or per row?~~ **Answered: ask per phase.** Each phase's plan lists its writes and patches for approval (see the risks in section 6).
3. ~~Extract the data lists from the DLL, or rebuild them?~~ **Answered: rebuild from game files** with SixNG and E:\GTA Modding (section 7.1).
4. **Answered for four rows (2026-12-12):** the user approved Clear heat, Suspect stars and Lock suspect stars, Skip checkpoint and Auto-skip on fail. **Still open for the rest:** some rows change saved progress, which is why Yoobe greys them today:
   - Relationship;
   - Criminal profile;
   - Own all outfits;
   - Skip mission;
   - Make this vehicle mine;
   - cash and bank.

   Should they stay greyed, or be ported with a warning?
