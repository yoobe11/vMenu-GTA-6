# Leonida's tables: design

Date: 2026-12-09. Branch: `feat/leonida-pc-port` (not merged; it waits on the in-game test of 352b6d0).

## Why

On PC, 262 of the menu's 976 rows work. Leaving out the 111 Give weapon rows, that is about one Leonida feature in six.
Many greyed pages have the same cause: Leonida builds them while it runs, from a table we have not extracted. Some of
those pages only need game functions the port already calls and that are already reviewed. For those pages, the
table is the only missing piece. The user chose to unlock those pages first, and to build the tables into the mod.

## Goals

1. Map Leonida v0.6's data table ("LDT1") completely, and write the map into the docs: its header, every section, its
   record layout, what each section is, and which menu page reads it. Later work (outfits, vehicle parts, animations)
   can then extract a section without mapping the file again.
2. Extract the sections that back pages whose action the port can already perform. Build them into the mod as
   generated C++ tables, committed.
3. Enable those pages. Expected:
   - Teleport Menu > Places, Strip clubs, Nightclubs, Map locations (clubs, stores ...), Secrets. The action is the
     existing teleport (`Teleporter` / `GoTo` in `src/features/teleport.cpp`).
   - Player Model Menu > Model Changer, with Leonida's own model list. The action is the existing play-as. The page
     currently holds only Worldsmith's two models.
   - Object Spooner Menu > Spawn Entity Into World > Peds & animals, with Leonida's list. The action is the existing
     `SpawnPed`; the page currently holds only the soldier.
   - Bodyguard Menu > Pick model (Model Changer list), only if Leonida's bodyguard spawn passes the picked model to a
     call the port already makes. Otherwise it stays greyed, and its reason is updated.
   Mapping (goal 1) may show that another page is backed by an LDT1 section and needs only reviewed natives. Such a
   page is in scope under the same rules. Mapping may also show that an expected page needs something more. That
   page stays greyed, with the reason written down.
4. Update the row counts (README, `tests/row_counts_test.cpp`), `docs/leonida-features.md` and
   `docs/in-game-checks.md`, as the NativeDB plan did.

## Non-goals

- No new game functions. A page whose action needs an unidentified native stays greyed, even if its table is
  extracted. That covers outfits, vehicle parts, map icons, textures and the 14 "All animations" pages.
- No extraction of sections that no enabled page uses. They are mapped (goal 1), but not built in. YAGNI: the
  70,119 animation clips would add megabytes for rows that stay greyed.
- No memory reads or writes in the game, and no fixed addresses.
- No sharing, pushing or publishing. The built-in tables make Leonida's author's permission a firm requirement
  before any release; README says so.

## Anti-goals (a failure even if it works)

- A teleport that drops the player under the map, into the void, or into an interior that isn't loaded.
- A model row that crashes the game or softlocks the player.
- A table that differs from Leonida's: wrong names, wrong order, an entry matched to the wrong coordinates or hash,
  or mangled non-ASCII labels (for example "Empeños").

## Constraints (all carried over from the NativeDB plan; they bind every task)

- Natives: only trusted NativeDB levels (verified-high, verified-medium, verified-descriptive, corroborated), with
  Worldsmith-first naming and the six enable rules (trusted native; name and params fit the row; Leonida call argc
  match; sourced constants cited; unit test with exact hash and every slot; an in-game-checks entry). The Task 1b
  data rules apply: hand-read code may decode values on a call already tied to the row; it never ties a row to a
  call.
- A row's behaviour follows Leonida's own code for that row (the call data from `tools/leonida_calls.py`, and the
  menu and loader ELFs), not a guess. When Leonida does something extra before the action that the port cannot do,
  for example loading an interior before a teleport, the entries that need it stay greyed (or are left out of the
  page, with a count and reason recorded). Rows that do not need it work.
- Only the source file is read: `reference/leonida-v0.6/LeonidaLoader_v0.6.elf`. The extractor checks its SHA-256
  and refuses any other file. `reference/` stays git-ignored. The committed tables hold names, hashes and numbers
  only, never raw bytes. Each table's header comment names its LDT1 section and offset.
- Generated tables are reproducible. Running the extractor again on the same file produces byte-identical headers.
  The extractor has a check mode that compares them, run locally (the source file is not in the repo).
- The existing standing rules hold: no save writes, no network, no game-code patching beyond the pad gate, vehicle
  spawning stays off, and every partial port is disclosed in the code comment, Part C, Part F and the in-game check.
- Build only through `build.cmd`; tests stay green. Commits end with the Co-Authored-By line.

## Approaches considered

- **Read the user's own Leonida file at run time.** No Leonida data in the repo or the release; one extra install
  step per user. Not chosen: the user wants the lists built in.
- **Build the tables into the mod (chosen by the user).** A Python extractor in `tools/` (like `leonida_calls.py`
  and `nativedb.py`) writes generated C++ headers into `src/features/`, which are committed. Simple install. The
  cost: a release must wait on Leonida's author's permission.
- **Hand-copy each page's list into the code.** Rejected: thousands of entries make copy errors likely, and the
  result can't be re-checked against the source.

## Decided

- The extractor is Python, `tools/leonida_tables.py`, with unit tests on synthetic LDT1 data (no Leonida bytes in
  the tests). Its output goes in `src/features/leonida_tables/*.h`, one header per section.
- Labels are decoded with the encoding LDT1 actually uses (the mapping step establishes it) and stored as UTF-8. The
  menu must show non-ASCII labels correctly. If the overlay font can't draw a character, the builder finds out and
  fixes it or reports it.
- Page order and labels match Leonida's, including the "(n)" counts it shows in page titles, if it shows them.

## Known before planning (checked 2026-12-09)

- LDT1 sits in the loader ELF at file offset 0xc7ac70, size 0xAD200. Its header starts `LDT1`, size, a 32-bit
  value, 0x200, then 10 (count, start) pairs: (1, 0x29d), (0x29e, 0x3e), (0x2dc, 0x9c), (0x378, 0x4d),
  (0x3c5, 0x50), (0x415, 0x3e), (0x453, 0x39), (0x48c, 0x14), (0x4a0, 0x0d), (0x4ad, 0xbc). What those mean is
  still to be confirmed by mapping.
- It is plain data, not compressed or encrypted. Readable labels run all through it:
  - outfit labels (for example "Jacket Suit 000 006 604");
  - place records with float coordinates next to their names (for example "Barra Rosa Pool Bar",
    "Beach Rose Apartments Poolside Bar - Vice Beach #1", "WHS - Downtown #2", "Hamlet Police Dept.");
  - ped model labels (for example "Bar Staff Formal (M)", "Retiree Swim (M, old)");
  - map icon names ("blip_..."), and vehicle part labels.
  The 70,119 clips fit in 0xAD200 bytes only if they are stored as hashes, not names; mapping will say.
- Ped model names (for example `a_m_y_vinewood_01`) also appear in the loader ELF outside LDT1, at about 0xa4fdf2.
- If a section turns out not to be decodable, or a page turns out not to be backed by LDT1, that page drops out of
  scope with its reason recorded. The plan does not stop.

## Calls made for the builder (the user can overrule)

- **Teleport entries.** An entry works when Leonida's own teleport for that page does nothing the port's teleport
  can't do. The port's teleport (`teleport.cpp`) probes the ground with GET_GROUND_Z_AND_NORMAL from a high point,
  then probes again after a short wait. If Leonida uses the record's exact z, the port uses it too. An entry that
  needs an interior, collision or IPL load first, which the port can't do, shows greyed on the page with its reason.
  A page with at least one working entry is enabled; its greyed entries stay listed, in Leonida's order.
- **Models.** The lists are Leonida's lists, as Leonida shows them, animals included. No extra filtering. Every
  model row keeps the existing guards: play-as already runs IS_MODEL_VALID / IS_MODEL_A_PED and its busy checks,
  and a ped that didn't become the player is deleted. In-game checks have a MUST PASS item for one animal model and
  for one human model on each enabled model page.
- **In-game checks.** The user runs them, like the rest of `docs/in-game-checks.md`. Each enabled page gets a
  sample-based entry: its first and last entries, plus one per kind it holds (outdoor and rooftop places; human and
  animal models). The anti-goals (falling through, softlock, wrong spot) are MUST PASS items.
- **The 111 Give weapon rows** are only mentioned to make the "one in six" figure fair. They are not in scope.
- **The extractor** uses the same Python and test conventions as `tools/leonida_calls.py` and `tools/nativedb.py`.

## Left to the builder

- The LDT1 header and record formats, the section-to-page mapping, and how each page's rows map to records.
- How Leonida teleports to a place (the record's z, a ground probe, heading, interiors), and so which entries
  can work.
- Whether model records carry hashes or names (a name would need hashing; the hash function must then be shown to
  match the game's on known pairs).
- How the big pages (hundreds of rows) are held in the registry, and whether scrolling stays fast.
- Task boundaries in the plan.
