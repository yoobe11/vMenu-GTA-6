# Soft swap (Lucia first): design

Date: 2026-12-09. Approved by the user the same day. Runs after the Leonida tables plan
(`docs/superpowers/plans/2026-12-09-leonida-tables.md`). It shares `src/features/player_model.cpp` with that plan's
Task 4 and reuses its extracted model list.

## Why

The user wants to play the story as Lucia with another character's look. Lucia keeps her missions, abilities and
save; only how she looks changes, plus the new character's walk and voice where possible. Model Changer can't do
this: it makes the player a different ped, and the story breaks. Leonida v0.6 has exactly this feature, "Soft swap
(the story keeps working)". On PC it is greyed, because Leonida does it by rewriting Lucia's model info in game
memory.

## Decision that unlocks it

The user lifted the port's no-memory-writes rule **for Soft swap only** (2026-12-09). The limits:
- Writes go to game data only: found by pattern search on the running Xbox build, never at fixed addresses.
- Never the save. Every write is recorded with its old value and undone when the swap is switched off, and on menu
  reload or unload (as Leonida does: "soft swap: menu reload / unload, undoing it").
- A game-CODE patch is not covered. Leonida's log mentions a "VI-Patch swap". If the swap needs a code patch on PC,
  stop and ask the user.

## What the user gets

The page Player Model Menu > Soft swap (the story keeps working), in Leonida's order and labels:
- a pick of the model, from Leonida's Model Changer list (extracted by the tables plan);
- **Lucia plays as this model** (toggle): on, Lucia is the picked body and stays the story protagonist; off, she is
  herself again;
- **Status**: what is swapped now;
- the info rows (1., 2., 3., Both) as Leonida shows them.

These stay greyed, with their reasons:
- **Jason plays as this model:** later, by the user's choice. Built the same way once Lucia works.
- **Keep the model's walk & voice:** needs Leonida's ps5:0x6cd1e10 and ps5:0x6c7c390, not identified on PC. It
  becomes a follow-up if they are found.

## Approaches considered

- **Port Leonida's soft swap (chosen):** rewrite the protagonist's model mapping and model info, as Leonida does.
- **Model Changer (CHANGE_PLAYER_TO_PED):** rejected. The player becomes an NPC, and the story breaks.
- **Replace Lucia's model files on disk:** rejected. It is permanent, can't be picked from a menu, and is outside
  what a script mod does.

## How (the builder works out the details)

1. Read Leonida's soft swap code in the menu ELF. Its log lines name what it touches: "map slot %x: %x -> %x"
   (the protagonist's model-key mapping), "info %x +0x60: %x -> %x" (one field of the model info), the protagonist
   head, "player body info", and "VI-Patch swap %s". Write down every read and write: its target, its value, and
   when it happens. Also every refusal Leonida makes ("Soft swap plays Lucia: switch it off first", "Soft swap body:
   switch the swap off first", "soft swap refused: %s").
2. Find each target on the Xbox build 1.0.2.1 by a pattern search that resolves once per load, like the existing
   resolver. No fixed addresses in `src/`.
3. Build it behind the existing registry. Writes are atomic per field. The undo journal restores old values in
   reverse order. Leonida's refusals are kept. On any resolve failure, the rows stay greyed with the reason.
4. Unit tests on a fake memory image cover apply, undo, refusals, unload undo, and resolve failure.
   In-game checks: a MUST PASS that Lucia shows the new body, a mission can start, and switching off (and unloading)
   brings her back.

## Stop points

- It needs a game-code patch: ask the user.
- The targets can't be found reliably on the Xbox build: report, and the page stays greyed.
- Leonida's swap turns out to change saved data: stop and report.
