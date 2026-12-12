# Menu look: readable text and a modern panel (design)

Date: 2026-12-10. Branch `feat/menu-look` (worktree `leonida-pc-menu`), from 329ec09.

## Why

From the user's in-game test (2026-12-10), in their words:
- "the text usually disappear in the end, like it's going behind the menu itself, so it's not fully readable";
- "make it modern, interactive, looking nice, not just boring menu".

The user left the look to us: "change the menu, make it better".

Cause of the cut text (src/menu/render.cpp):
- The panel is 360 px wide at 1080p.
- A row with a value splits the width in fixed halves: the label gets the left half (to `width / 2 + pad`), the value the
  right half. Anything longer is cut with an ellipsis. That covers:
  - long labels;
  - disabled rows' "not available: <reason>" suffixes;
  - Info values such as the Soft swap Status.
- Nothing shows the full text anywhere.

## Goals
- No text the user needs is ever unreadable: every row's full label and value can be read somewhere on screen.
- A modern panel: rounded corners, a soft shadow, a clear header, a highlight that moves smoothly, real switches and
  slider bars, a scrollbar.
- It still works with keys and the controller only, exactly as now.

## Non-goals and anti-goals
- **No mouse interaction.** The overlay never takes focus or input from the game. Keep `WS_EX_NOACTIVATE`, the
  layered window and its input path as they are.
- No change to the menu model's behaviour (navigation, values, change events) or to any feature row.
- No new dependency (no Direct2D, no image files). Plain GDI, plus our own pixel work in the DIB. gdi32 and msimg32 are
  already linked.
- The `menu*` config.json keys keep working (theme.h), so a user's colours still apply.
- No per-frame allocation storm: the renderer keeps its DC, DIB and fonts, as now.

## Approaches considered
1. **Widen the panel only, keep the look.** It fixes some clipping but not long texts, and the menu stays plain.
   Rejected: it misses half the request.
2. **Direct2D / DirectWrite rendering.** It looks best, but brings a COM dependency, device handling on the overlay
   thread, and more failure modes inside the game. Rejected: too much risk for a cosmetic change.
3. **GDI text plus our own anti-aliased shapes in the existing 32-bit DIB (chosen).** Rounded corners, shadows, pills
   and knobs with per-pixel alpha, using the drawing path that already works in the game.

## The design (the builder may refine sizes; keep the structure)

All sizes are at 1080p, scaled as now.

**Panel:**
- Width 440 px; rows 34 px; font 17 px Segoe UI, Semibold on the selected row.
- Corner radius 12, anti-aliased.
- A soft drop shadow, about 14 px, black, its alpha falling to 0. The buffer is larger than the panel by the shadow
  margin on every side. `PanelOrigin` places it so the visible panel keeps today's `margin` from the corner.
- Per-pixel alpha: the panel body gets `panel_alpha`; outside it is transparent except for the shadow. Premultiplied,
  as `UpdateLayeredWindow` needs.

**Header (~64 px):**
- The title: the menu name at the root, the page title below it. Semibold, ~24 px.
- Under it, a breadcrumb of the page path, ~12 px, dim: "Leonida › Player Model Menu › Soft swap". If it is too long,
  the middle parts are elided. This needs a read-only path accessor on `Menu`.
- A 2 px accent line at the header's bottom, in the highlight colour.

**Rows:**
- **The selected row:** a rounded pill (radius ~8, inset ~8 px from the sides) with a muted accent fill, and a 3 px
  accent bar at its left. Its label is Semibold.
- **Label and value split by measurement, not by halves.**
  - Measure the value with GetTextExtentPoint32W. The value gets what it needs, up to ~55% of the inner width. The label
    gets the rest.
  - Either one is ellipsized only if it still doesn't fit.
  - Put the split in a pure helper in theme.cpp so it can be tested, e.g.
    `RowSplit SplitRow(int inner_w, int gap, int label_w, int value_w)`.
- **Toggle:** a switch (a pill ~34x18 with a round knob): accent when on, grey when off. No "On / Off" text in the row;
  the description box says it.
- **Slider:** a short track with an accent fill, and the number to its right.
- **List:** "‹ value ›".
- **Submenu:** a "›" chevron.
- **Info, or Action with text:** the value text, dim when the row isn't selected.
- **Disabled:** the label dimmed, with a small "n/a" tag on the right. The full reason shows in the description box.

**Scrollbar:** a thin rounded thumb at the right edge of the rows area, shown only when the page has more rows than fit.

**Description box** (below the rows, above the footer):
- The selected row's full label and its full value or state, word-wrapped, at most 3 lines, dim text.
- This is where nothing is ever cut: a long Status, a disabled row's reason, a long label.
- On an empty page, "Coming soon" stays the row hint and the box is empty.

**Footer:** the "3 / 16" counter right-aligned; short key hints left-aligned ("↑↓ move  ←→ change  ⏎ select").

**Motion (60 fps while something moves):**
- The highlight slides from the old row to the new one with an ease-out of about 120 ms. It snaps on a page change.
- The panel fades in over about 120 ms when the menu opens.
- The renderer takes a time argument and reports `animating()`. While `animating()` is true, the overlay redraws even
  if `menu.revision()` did not change.
- The overlay timer goes from 50 ms to 16 ms.
- Without a time argument (tests), Render snaps: no animation, deterministic pixels.

**Default colours** (the theme keys still override them):
- Panel #12151B at alpha 240; header #181C24.
- Accent / highlight: "Leonida blue" #2E7BE0. The selected-row fill is a darker blend of it.
- Text #E8EAEE; dim #8A909C.

## Tests

In tests/menu_render_test.cpp and tests/menu_theme_test.cpp. Update the existing tests to the new layout.

- SplitRow: a short value leaves the label all the room, a long value is capped, and label and value never overlap.
- A long Info value's full text is drawn in the description box (non-panel pixels there), and the box height is
  reserved.
- Rounded corners: the buffer's corner pixel is fully transparent. A pixel just outside the panel's edge has shadow
  alpha > 0 and below the panel alpha.
- The highlight snaps without time and moves with time. After Move(1), a render at t puts the highlight between the
  rows, and one at t + 500 ms puts it on the new row. `animating()` is false once it settles.
- A toggle's switch area has the accent knob colour when on and not when off.
- Premultiplied alpha still holds for panel pixels.
- The existing behaviour tests (empty page, scale change, Info / Action value) are kept, adjusted to the new geometry.

## Left to the builder
Exact pixel sizes and blends within the structure above, and helper names. Report any change from this design.
