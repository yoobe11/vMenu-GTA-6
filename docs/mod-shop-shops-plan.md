# Mod shop: every real shop (plan)

Status: built on branch `feat/mod-shop-shops` (commits 0830b55 to 5e67850, plus the docs commit; plan:
`docs/superpowers/plans/2026-12-12-mod-shop-real-shops.md`). Not installed: the installed build is 441e83d.
In-game checks are pending (`docs/in-game-checks.md`, "Mod shop: real shops"). Full shop list done (2026-12-12).

## What the game does

The game marks every shop with a number (its `ModShops` list has 44 numbers, 0 to 43).

- **Each part** says which shops sell it: a 64-bit set at part record +0x40.
  The menu already holds this record (the "key" at def+0x10: +0x08 name, +0x0C slot, +0x10 item).
- **Each vehicle record** (the "appearance object" the menu already reads) says:
  - +0xA0: every shop that services the car (all car shops for a car, the bike shops for a bike);
  - +0xB8: its *specialist* shop (Comet7 = Euroform, Primo = Rideout, Bison = Wasteland);
  - +0x38/+0x40: its mod sets (136 for the Primo). The mod sets hold the **shared parts**
    (rims, steering wheels, paint, generic body parts) that every shop sells for the car.
- Mod sets and kits carry a shop set at +0x40 / +0x30 as well.

Why the menu was wrong:
- It grouped parts by a word in the part's name ("offr" -> "Rideout"), not by the game's shop set.
- It showed only the car's own parts (85 on the Primo). The shared parts from the mod sets
  (hundreds per car: every rim style, steering wheels, ...) were never listed.

Sources: SixNG dumps of data.rpf and packs.rpf (327 vehicles, 138,327 part records,
3,837 mod sets), the game's text tables, and the loader.log part dump.
Nothing from them is shipped; the menu reads the same data from game memory at run time.

## Every shop number the game uses (23 of 44)

"Sure" = at least two independent clues agree: the style word of the rims and steering wheels it sells,
the game's own description of the shop, the cars that list it as their specialist, its map blip,
and the game script's list of the 11 car mod shops (Euroform, Lowballers, Rideout, Coastal,
Stockyard, Vice Vinyl, Capri, Vice Auto, Wasteland, One-Eyed Willie's, Whisler). Those 11 names
match the 11 car shop numbers exactly.

| # | Shop | How sure | Sells (distinct parts) | Specialist for |
|---|------|----------|------------------------|----------------|
| 0 | Rideout Customs (donks, hi-risers) | sure | 940: donk rims and steering wheels, body kits | 10 cars: Primo, Willard, Merit LX, Asterope2, Chavos XS, Woodland, ... |
| 2 | Euroform Automotive (high-end) | sure | 2,293: "hiend" rims/wheels, splitters, spoilers | 27 cars: Comet7, Cheetah2, Infernus2, Banshee, Coquette, ... |
| 3 | Stockyard Speedshop (hot rods), **Ultimate Edition** | likely | 1,430: "hotrod" rims/wheels, body kits | 4: Slamvan, Hustler, Hermes, Declasse 500 |
| 4 | Lowballers Customs (lowriders) | sure | 1,015: "lowrider" rims/wheels | 7: Chino, Manana, Emperor, Impaler6, Stanier55, ... |
| 5 | Capri Classic (muscle) | sure | 1,371: "muscle" rims/wheels | 23: Dominator, Gauntlet, Buccaneer, Ruiner, ... |
| 6 | Wasteland Off-Road (trucks, 4x4) | sure | 1,617: "offroad" rims, off-road body parts | 29: Bison, Rebel, Sandking, Kamacho, Mesa, ... |
| 7 | Whisler Motorsport (track racing) | sure | 1,995: "race" rims | none |
| 9 | Coastal Auto Care (vintage), **Ultimate Edition** | likely | 1,483: "retro" rims/wheels, 379 liveries, body kits | none |
| 10 | Vice Auto Customs (street racing) | sure | 2,423: "street" rims/wheels | 34: Futo, Sultan, Elegy, Penumbra, ... |
| 11 | Every car shop (standard stock) | likely | 3,589: respray, rim colour, basic parts | none |
| 12 | Ledford (choppers) | sure | 321: chopper bike parts | 4: Avarus, Nightblade2, Zombie B, Sovereign |
| 13 | Dirt Merchants (off-road bikes) | sure | 226: off-road bike rims | 6: Sanchez, Manchez, Enduro, Blazer4, ... |
| 14 | Two Wheel Fury (sport bikes) | sure | 269: street bike rims | 6: Double, FCR, Lectro, Carbon RS, ... |
| 16 | Every bike shop (standard stock) | likely | 1,731: bike paint, rims, bike body parts | none |
| 33 | Aircraft shop | guess | no parts | serves 8 aircraft |
| 40 | Vice Vinyl (wraps, liveries) | sure | 82 liveries only | serves 24 cars |
| 41 | One-Eyed Willie's Auto Shop (paint, off-road look) | sure | 1,483: "offr" bumpers, skid plates, side steps, liveries | serves every car and bike |
| 42 | Shop 42 | unknown | 25: engine, transmission, intakes, respray | serves only the Elegy (maybe the GTA+ Elegy) |
| 17, 18, 20, 38, 43 | Shop N | unknown | 0 to 22 parts each | **no vehicle uses them**, so they never show |

Why Stockyard and Coastal are the Ultimate Edition shops: the game text names two UE mod shops
("custom rims and interiors, classic and antique sedans" and "custom, hand-painted liveries").
Both shops are in the script's list of car mod shops, but they are the only two with no map blip
in the base game data. Which description goes with which shop is not proven; it does not change the menu.
One-Eyed Willie's is sure now: its own text says "exclusive paint jobs and styling with an off-roading
look", which matches #41's parts ("offr" bumpers, skid plates, liveries).

Not used by any part or vehicle: 1, 8, 15, 19, 21-32, 34-37, 39.
Boats have no shop number with parts; boat parts carry no shop.
Other names in the game text (Leonida Customs, Willie's Service Center, Hargrove Service Co.,
Mud Club Auto Repair, New Wave Customs, Sunrise Autos, Gellhorn Customs) are story places, not mod shops:
none is in the script's mod shop list.

Answers to the earlier open questions:
1. **The metal-bar bumper** (`comet7_bumf_offr_04a`) is sold only by #41, One-Eyed Willie's, not Rideout.
2. **Ultimate Edition shops**: Stockyard Speedshop (#3) and Coastal Auto Care (#9), as above.

## Full list: every vehicle, every shop, every part

Built from the game files (research output, **not shipped**):
`E:\GTA Modding\work\out\modshop_full\`

- `parts_by_vehicle_and_shop.csv`: one row per vehicle x shop x part (206,941 rows): vehicle, shop number
  and name, whether it is the car's specialist, slot, part hash, part name, item id, every shop that sells it.
- `vehicles.csv`: per vehicle, its specialist, the shops that serve it, and the part count per shop.
- `shops.csv`: per shop, vehicles served and parts sold.
- `orphans.csv`: parts that carry a shop but no vehicle lists them.
- `stats.json`: the totals below.

How a vehicle's parts are found: its own part list (vehicle record +0x28), plus the parts in every mod set
it lists (+0x38), plus the global respray list. A part shows under every shop that both sells it
(part +0x40) and serves the vehicle (vehicle +0xA0).

## Coverage check

- **Vehicles: 327 of 327 read.**
  - 176 cars and bikes get shop parts.
  - 14 of them have an empty "shops that serve it" list in the data, though their parts carry shops:
    Aphid, Arcturus, Asterope2, Carbon RS, Cheetah2, Coquette, Drafter, Dubsta, Esskey, Flatdeck,
    Gresley XT, Jubilee, Lasso, Lowline. For these the list uses every shop that sells their parts.
    (The game may block these from its shops; the free menu does not need to.)
  - 151 get no shop parts. All are trailers, trains, boats, aircraft, bicycles, work, emergency or military vehicles.
    No normal car or motorbike is in this group.
- **Parts: 15,729 of 15,729 shop parts read.**
  - 14,670 reach at least one vehicle.
  - 319 are the global respray colours, offered to every vehicle whose shops sell them.
  - 740 reach no vehicle (`orphans.csv`): mostly liveries (291) and a few unnamed slots. Probably unused or
    locked content. The menu cannot offer them because no vehicle lists them.
- **Shops: every shop number any vehicle uses is in the table.** The unknown numbers serve no vehicle,
  except #42 (Elegy only).
- Example, Comet7 (parts per shop): standard stock 330, Vice Auto 189, Euroform 182 (specialist),
  Whisler 137, Lowballers 124, Rideout 118, Capri 81, Stockyard 61, Wasteland 57, One-Eyed 56, Coastal 13.

## Part names

The game has no display name per part in its text tables: the part and item hashes match no text label
(only 8 do: performance upgrades and 5 basic colours). Its slots do have labels ("Hood", "Style", "Color"),
so the game's shop most likely shows numbered options per slot. The menu will do the same:
"<slot> <n>", plus the internal name where one is known
(3,815 of 15,729 shop parts: Leonida's list plus names recovered by hashing).

## Build plan (after your OK)

All game access stays **reads**; installing a part uses the existing install call. No new writes.

1. **Read shop sets** (unit-tested against a fake game):
   part record +0x40; vehicle record +0xA0 (serviced by), +0xB8 (specialist), +0x38 (mod sets).
2. **Find the mod sets in memory** so the shared parts appear. Needs one new address
   (the mod-set records' type), taken from a unique signature like the others.
   If it is not found: the log says so, and only the car's own parts are listed (as today).
3. **Customize page:**
   - "Shops for this car": specialist first (marked), then each shop that sells at least one
     part for it, with its part count.
   - Inside a shop: its slots, and in each slot only the parts that shop sells for this car,
     plus "Stock".
   - "Max upgrades" inside each shop: the top part per slot **from that shop only**.
   - "All parts": every slot with every part, each labelled with its shop(s) (today's view, fixed).
   - "Parts no shop sells": the car's own parts with no shop set.
4. **Names:** a 44-entry table written by us (shop names only, no game data), "Shop N" for unproven ones.
5. **Checks:**
   - unit tests: shop grouping, specialist first, per-shop Max upgrades never mixes shops,
     no-shop parts, a missing mod-set address;
   - offline: compare the menu's log dump for Primo, Comet7 and a bike against the SixNG data
     (scratch script, not shipped);
   - in game: the list below.
6. Commit on feat/mod-shop; merge into test/combined and install **only after your yes**
   (darner and LarpCity currently run build 441e83d; the real-shops build is on `feat/mod-shop-shops`, not installed).

## In-game checks

1. Comet7: "Shops for this car" shows Euroform first and the shop count from the table.
2. Primo: Rideout first; its donk rims show under Rideout.
3. A truck (Bison): Wasteland first. A bike (Sanchez): Dirt Merchants first, no car shops.
4. Max upgrades in one shop changes only parts from that shop; pressing it twice installs nothing.
5. The metal-bar bumper shows under One-Eyed Willie's.
6. Stockyard Speedshop and Coastal Auto Care: do their parts match the real Ultimate Edition shops?
