// SPDX-License-Identifier: GPL-3.0-or-later
// Drives the model and the renderer into an offscreen DIB (no window) and checks pixels.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "lang.h"
#include "model.h"
#include "mood.h"
#include "render.h"
#include "theme.h"

using namespace leonida;

namespace {
uint32_t Px(const MenuRenderer& r, int x, int y) { return r.pixels()[size_t(y) * size_t(r.width()) + size_t(x)]; }
// A pixel in panel coordinates (the buffer has the shadow margin around the panel).
uint32_t PanelPx(const MenuRenderer& r, int x, int y) { return Px(r, x + r.metrics().shadow, y + r.metrics().shadow); }
uint32_t Alpha(uint32_t p) { return p >> 24; }
uint32_t Opaque(Rgb c) { return 0xFF000000u | (uint32_t{c.r} << 16) | (uint32_t{c.g} << 8) | c.b; }
Theme OpaqueTheme() {
  Theme t = DefaultTheme();
  t.panel_alpha = 255;  // exact colours, no premultiplication
  return t;
}
int RowMid(const Metrics& m, int row) { return m.rows_y + row * m.row_h + m.row_h / 2; }

// Pixels of a panel rectangle that are not the panel colour.
int NonPanel(const MenuRenderer& r, Rgb panel, int x0, int y0, int x1, int y1) {
  int n = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (PanelPx(r, x, y) != Opaque(panel)) ++n;
  return n;
}
// The header band's colour at panel column x (its gradient runs across the panel).
Rgb HeaderPx(const Theme& t, const Metrics& m, int x) { return HeaderAt(t, (x + 0.5) / m.panel_w); }
// Pixels of a header rectangle that are not the band's colour.
int NonHeader(const MenuRenderer& r, const Theme& t, int x0, int y0, int x1, int y1) {
  int n = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x)
      if (PanelPx(r, x, y) != Opaque(HeaderPx(t, r.metrics(), x))) ++n;
  return n;
}
bool Near(uint32_t p, Rgb c, int tol = 1) {
  auto d = [&](unsigned shift, uint8_t v) { return std::abs(int((p >> shift) & 0xFF) - int(v)) <= tol; };
  return (p >> 24) == 0xFF && d(16, c.r) && d(8, c.g) && d(0, c.b);
}
}  // namespace

TEST(MenuRender, HeaderIsTheThemeColourAndPanelHasItsOwn) {
  Menu menu = BuildPlaceholderMenu();
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  EXPECT_EQ(r.width(), m.width);
  EXPECT_EQ(r.height(), m.height);
  EXPECT_EQ(PanelPx(r, m.panel_w - 20, 4), Opaque(HeaderPx(t, m, m.panel_w - 20)));  // clear of the title text
  EXPECT_EQ(PanelPx(r, m.pad / 2, m.desc_y + m.desc_h / 2), Opaque(t.panel));  // left of the description text
  EXPECT_EQ(PanelPx(r, 2, m.header_h - 1), Opaque(AccentAt(t, 2.5 / m.panel_w)));  // the accent line starts in full
  // The Sunset band is a gradient: pink at the left, orange at the right.
  EXPECT_EQ(PanelPx(r, m.panel_w / 2, 4), Opaque(HeaderPx(t, m, m.panel_w / 2)));
  EXPECT_NE(PanelPx(r, m.panel_w - 20, 4), PanelPx(r, 20, 4));
}

// The Classic palette draws the menu-look's flat colours.
TEST(MenuRender, TheClassicPaletteIsFlat) {
  Menu menu = BuildPlaceholderMenu();
  Theme t = PaletteTheme(Palette::Classic);
  t.panel_alpha = 255;
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  EXPECT_EQ(PanelPx(r, m.panel_w - 20, 4), Opaque(t.header));
  EXPECT_EQ(PanelPx(r, m.pad / 2, 4), Opaque(t.header));
  EXPECT_EQ(PanelPx(r, 2, m.header_h - 1), Opaque(t.highlight));
  const Rgb pill = Lerp(t.panel, t.highlight, 0.30);
  EXPECT_EQ(PanelPx(r, m.panel_w - m.inset - 6, RowMid(m, 0)), Opaque(pill));
}

// The selected row's pill is a sunset gradient: pinker at its left, more orange at its right.
TEST(MenuRender, TheSunsetPillIsAGradient) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  menu.AddAction(root, "A");
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  const int y = RowMid(m, 0);
  const uint32_t left = PanelPx(r, m.inset + 14, y), right = PanelPx(r, m.panel_w - m.inset - 6, y);
  EXPECT_TRUE(Near(left, Lerp(t.pill, t.pill_to, (m.inset + 14.5) / m.panel_w)));
  EXPECT_TRUE(Near(right, Lerp(t.pill, t.pill_to, (m.panel_w - m.inset - 5.5) / m.panel_w)));
  EXPECT_GT((right >> 8) & 0xFF, (left >> 8) & 0xFF);  // more green: towards orange
}

TEST(MenuRender, SelectedRowIsHighlightedAndMovesWithTheCursor) {
  Menu menu = BuildPlaceholderMenu();
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics m = r.metrics();
  const int x = m.panel_w - m.inset - 6;  // inside the pill, right of every value
  const int bar = m.inset + 6;            // the pill's accent bar
  EXPECT_NE(PanelPx(r, x, RowMid(m, 0)), Opaque(t.panel));
  EXPECT_EQ(PanelPx(r, bar, RowMid(m, 0)), Opaque(t.highlight));
  EXPECT_EQ(PanelPx(r, x, RowMid(m, 1)), Opaque(t.panel));
  const uint32_t pill = PanelPx(r, x, RowMid(m, 0));
  menu.Move(1);
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  EXPECT_EQ(PanelPx(r, x, RowMid(m, 0)), Opaque(t.panel));
  EXPECT_EQ(PanelPx(r, x, RowMid(m, 1)), pill);
  EXPECT_EQ(PanelPx(r, bar, RowMid(m, 1)), Opaque(t.highlight));
}

TEST(MenuRender, TextDrawsSomething) {
  Menu menu = BuildPlaceholderMenu();
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  // The second row (not selected), left of the scrollbar.
  EXPECT_GT(NonPanel(r, t.panel, 0, m.rows_y + m.row_h, m.panel_w - 10, m.rows_y + 2 * m.row_h), 20);
}

TEST(MenuRender, PanelAlphaIsPremultiplied) {
  Menu menu = BuildPlaceholderMenu();
  Theme t = DefaultTheme();
  t.panel_alpha = 128;
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  const uint32_t p = PanelPx(r, m.pad / 2, m.desc_y + m.desc_h / 2);
  EXPECT_EQ(Alpha(p), 128u);
  EXPECT_NEAR(double((p >> 16) & 0xFF), t.panel.r * 128.0 / 255.0, 1.0);
  EXPECT_NEAR(double(p & 0xFF), t.panel.b * 128.0 / 255.0, 1.0);
  // Every pixel, text, shapes and shadow included: no channel above its alpha.
  for (int y = 0; y < r.height(); ++y)
    for (int x = 0; x < r.width(); ++x) {
      const uint32_t q = Px(r, x, y), a = Alpha(q);
      ASSERT_LE((q >> 16) & 0xFF, a) << x << "," << y;
      ASSERT_LE((q >> 8) & 0xFF, a) << x << "," << y;
      ASSERT_LE(q & 0xFF, a) << x << "," << y;
    }
}

TEST(MenuRender, RoundedCornersAndASoftShadow) {
  Menu menu = BuildPlaceholderMenu();
  const Theme t = DefaultTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  EXPECT_EQ(Alpha(Px(r, 0, 0)), 0u);                              // the buffer's corner
  EXPECT_EQ(Alpha(Px(r, r.width() - 1, r.height() - 1)), 0u);
  EXPECT_LT(Alpha(PanelPx(r, 0, 0)), t.panel_alpha);              // the panel's own corner is rounded off
  EXPECT_EQ(Alpha(PanelPx(r, m.panel_w / 2, m.panel_h / 2)), t.panel_alpha);
  for (const auto& [x, y] : {std::array<int, 2>{m.panel_w, m.panel_h / 2}, std::array<int, 2>{-1, m.panel_h / 2},
                             std::array<int, 2>{m.panel_w / 2, m.panel_h}}) {  // just outside the right, left, bottom edge
    const uint32_t a = Alpha(PanelPx(r, x, y));
    EXPECT_GT(a, 0u) << x << "," << y;
    EXPECT_LT(a, t.panel_alpha) << x << "," << y;
  }
  EXPECT_GT(Alpha(PanelPx(r, m.panel_w + 2, m.panel_h / 2)), Alpha(PanelPx(r, m.panel_w + m.shadow - 4, m.panel_h / 2)));
}

TEST(MenuRender, EmptyPageStillRendersAndSizeFollowsTheRowCount) {
  Menu menu = BuildPlaceholderMenu();
  menu.Activate();  // an empty "Self Menu" page
  ASSERT_EQ(menu.Current().items.size(), 0u);
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0));
  EXPECT_EQ(r.highlight_top(), -1);
  const Metrics& m = r.metrics();
  EXPECT_GT(NonPanel(r, OpaqueTheme().panel, m.pad, m.rows_y, m.panel_w / 2, m.rows_y + m.row_h), 20);  // "Coming soon"
  EXPECT_EQ(NonPanel(r, OpaqueTheme().panel, m.pad, m.desc_y + 4, m.panel_w - m.pad, m.footer_y), 0);  // empty box
  const int empty_h = r.height();
  menu.Back();
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0));
  EXPECT_LT(empty_h, r.height());
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 2.0));  // the buffer is re-created at another scale
  EXPECT_GT(r.width(), 500);
}

// Task 8c fix round 1: an Info row draws its text as the value; one with no text function draws no
// value (and does not crash).
TEST(MenuRender, InfoRowDrawsItsTextAndNothingWithoutOne) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  menu.AddAction(root, "A");
  menu.AddInfo(root, "B", [] { return std::string("MMMMMMMM"); });
  menu.AddInfo(root, "C", {});
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  auto value_px = [&](int row) {  // non-panel pixels in the right quarter of a row (value side only)
    return NonPanel(r, t.panel, m.panel_w * 3 / 4, m.rows_y + row * m.row_h, m.panel_w - 1, m.rows_y + (row + 1) * m.row_h);
  };
  EXPECT_GT(value_px(1), 20);
  EXPECT_EQ(value_px(2), 0);
}

// Task 9b: an action row with a text function draws it as its value (the XML pages' "Reload folder: files: 8");
// one without draws none.
TEST(MenuRender, ActionRowDrawsItsTextWhenItHasOne) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  menu.AddAction(root, "A");  // the cursor row (highlighted)
  const size_t b = menu.AddAction(root, "B");
  menu.AddAction(root, "C");
  Item withText = menu.GetPage(root).items[b];
  withText.text = [] { return std::string("MMMMMMMM"); };
  std::vector<Item> items = menu.GetPage(root).items;
  items[b] = withText;
  ASSERT_TRUE(menu.SetItems(root, items));
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  auto value_px = [&](int row) {
    return NonPanel(r, t.panel, m.panel_w * 3 / 4, m.rows_y + row * m.row_h, m.panel_w - 1, m.rows_y + (row + 1) * m.row_h);
  };
  EXPECT_GT(value_px(1), 20);
  EXPECT_EQ(value_px(2), 0);
}

// The description box shows the selected row in full: a long Info value wraps onto more lines there
// instead of being cut, and the box keeps its height whatever is in it.
TEST(MenuRender, ALongInfoValueIsReadableInTheDescriptionBox) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  menu.AddInfo(root, "Status", [] {
    return std::string("swapped to Jason's body model; the save made while swapped keeps the swapped model until "
                       "you switch back from this page");
  });
  menu.AddInfo(root, "Short", [] { return std::string("ok"); });
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  EXPECT_GE(m.desc_h, 3 * m.desc_px + m.desc_px);  // three lines and some padding, reserved
  const int line = m.desc_h / 4;
  auto lines_px = [&](int from, int to) {  // non-panel pixels between two quarter lines of the box
    return NonPanel(r, t.panel, m.pad, m.desc_y + 4 + from * line, m.panel_w - m.pad, m.desc_y + 4 + to * line);
  };
  EXPECT_GT(lines_px(0, 1), 20);  // the first line
  EXPECT_GT(lines_px(2, 3), 20);  // it wrapped: the long value goes on past the first line
  menu.Move(1);
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  EXPECT_GT(lines_px(0, 1), 20);
  EXPECT_EQ(lines_px(2, 3), 0);  // "Short: ok" is one line
  EXPECT_EQ(r.metrics().desc_h, m.desc_h);
}

TEST(MenuRender, HighlightSnapsWithoutATime) {
  Menu menu = BuildPlaceholderMenu();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0));
  const Metrics m = r.metrics();
  EXPECT_EQ(r.highlight_top(), m.shadow + m.rows_y);
  menu.Move(1);
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0));
  EXPECT_EQ(r.highlight_top(), m.shadow + m.rows_y + m.row_h);
  EXPECT_FALSE(r.animating());
}

TEST(MenuRender, HighlightSlidesWithATimeAndSettles) {
  Menu menu = BuildPlaceholderMenu();
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  const uint64_t t0 = 1'000'000;
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, t0));
  const Metrics m = r.metrics();
  const int row0 = m.shadow + m.rows_y, row1 = row0 + m.row_h;
  EXPECT_EQ(r.highlight_top(), row0);
  EXPECT_FALSE(r.animating());
  menu.Move(1);
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, t0 + 16));
  EXPECT_GT(r.highlight_top(), row0);  // between the rows
  EXPECT_LT(r.highlight_top(), row1);
  EXPECT_TRUE(r.animating());
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, t0 + 500));
  EXPECT_EQ(r.highlight_top(), row1);
  EXPECT_FALSE(r.animating());
  const int x = m.panel_w - m.inset - 6;
  EXPECT_EQ(PanelPx(r, x, RowMid(m, 0)), Opaque(t.panel));
  EXPECT_NE(PanelPx(r, x, RowMid(m, 1)), Opaque(t.panel));
  menu.Activate();  // into the (empty) Player Model Menu page: no highlight
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, t0 + 516));
  EXPECT_EQ(r.highlight_top(), -1);
  EXPECT_FALSE(r.animating());
  menu.Back();  // back on the root, cursor on row 1: there at once
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, t0 + 532));
  EXPECT_EQ(r.highlight_top(), row1);
  EXPECT_FALSE(r.animating());
}

TEST(MenuRender, HighlightSnapsOnAPageChange) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  const int sub = menu.AddPage("Sub");
  menu.AddAction(root, "A");
  menu.AddAction(root, "B");
  menu.AddSubmenu(root, "Sub", sub);
  menu.AddAction(sub, "X");
  menu.AddAction(sub, "Y");
  MenuRenderer r;
  const uint64_t t0 = 1'000;
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0, nullptr, t0));
  menu.Move(2);
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0, nullptr, t0 + 16));   // the slide starts
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0, nullptr, t0 + 500));  // and has settled
  const Metrics m = r.metrics();
  EXPECT_EQ(r.highlight_top(), m.shadow + m.rows_y + 2 * m.row_h);
  menu.Activate();  // the sub page, on its first row
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0, nullptr, t0 + 516));
  EXPECT_EQ(r.highlight_top(), m.shadow + m.rows_y);
  EXPECT_FALSE(r.animating());
}

TEST(MenuRender, TheOpenFadeRunsOnlyWithATime) {
  Menu menu = BuildPlaceholderMenu();
  const Theme t = DefaultTheme();
  MenuRenderer r;
  const uint64_t t0 = 5'000;
  r.StartFade(t0);
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, t0));
  const Metrics m = r.metrics();
  const int x = m.pad / 2, y = m.desc_y + m.desc_h / 2;
  EXPECT_GT(Alpha(PanelPx(r, x, y)), 0u);  // already on its way: no blank first frame
  EXPECT_LT(Alpha(PanelPx(r, x, y)), t.panel_alpha);
  EXPECT_TRUE(r.animating());
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, t0 + 500));
  EXPECT_EQ(Alpha(PanelPx(r, x, y)), t.panel_alpha);
  EXPECT_FALSE(r.animating());
  r.StartFade(t0 + 1000);
  ASSERT_TRUE(r.Render(menu, t, 1.0));  // no time: no fade
  EXPECT_EQ(Alpha(PanelPx(r, x, y)), t.panel_alpha);
  EXPECT_FALSE(r.animating());
}

TEST(MenuRender, AToggleSwitchShowsTheAccentOnlyWhenOn) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  menu.AddAction(root, "A");  // the cursor row
  menu.AddToggle(root, "On", true);
  menu.AddToggle(root, "Off", false);
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  const int x1 = m.panel_w - m.pad, x0 = x1 - 34;  // the switch, right-aligned at the text edge
  // The switch's own sunset gradient: the accent's start at its left end, its end at the right.
  auto accent_at = [&](int x) { return Lerp(t.highlight, t.highlight_to, (x + 0.5 - x0) / 34.0); };
  EXPECT_EQ(PanelPx(r, x0 + 5, RowMid(m, 1)), Opaque(accent_at(x0 + 5)));  // on: the track left of the knob
  EXPECT_EQ(PanelPx(r, x1 - 9, RowMid(m, 1)), Opaque(t.highlight_text)); // on: the knob, at the right
  int accent = 0;
  for (int x = x0; x < x1; ++x)
    for (int y = RowMid(m, 2) - 9; y < RowMid(m, 2) + 9; ++y)
      if (Near(PanelPx(r, x, y), accent_at(x), 24)) ++accent;
  EXPECT_EQ(accent, 0);                                                   // off: no accent at all
  EXPECT_NE(PanelPx(r, x1 - 5, RowMid(m, 2)), Opaque(t.panel));          // but a (grey) track is there
}

TEST(MenuRender, DisabledRowShowsATagAndSubpagesABreadcrumb) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  const int sub = menu.AddPage("Player Model Menu");
  menu.AddSubmenu(root, "Player Model Menu", sub);
  menu.AddAction(sub, "A");
  const size_t off = menu.AddToggle(sub, "Swap outfits too (not available on PC yet)", false);
  ASSERT_TRUE(menu.SetDisabled(sub, off, true));
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  const int title_y = m.header_h * 3 / 8, crumb_y = m.header_h * 3 / 4;
  const int root_crumb = NonHeader(r, t, m.pad, crumb_y - 4, m.panel_w - m.pad, crumb_y + 4);
  EXPECT_EQ(root_crumb, 0);  // the root has no breadcrumb
  menu.Activate();
  ASSERT_EQ(menu.PagePath(), (std::vector<int>{root, sub}));
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  EXPECT_GT(NonHeader(r, t, m.pad, title_y - 4, m.panel_w - m.pad, title_y + 4), 20);
  EXPECT_GT(NonHeader(r, t, m.pad, crumb_y - 4, m.panel_w - m.pad, crumb_y + 4), 10);
  // The disabled row: a tag on its right, where a toggle would have its switch.
  const int x1 = m.panel_w - m.pad;
  EXPECT_GT(NonPanel(r, t.panel, x1 - 30, m.rows_y + m.row_h, x1, m.rows_y + 2 * m.row_h), 20);
  EXPECT_NE(PanelPx(r, x1 - 34 + 5, RowMid(m, 1)), Opaque(t.highlight));  // no switch
}

// Fix round 1: a description longer than the box's 4 lines still renders, and no text leaves the box.
TEST(MenuRender, ADescriptionPastFourLinesStaysInItsBox) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  std::string longer;
  for (int i = 0; i < 40; ++i) longer += "the swapped body model stays until you switch back ";
  menu.AddInfo(root, "Status", [longer] { return longer; });
  menu.AddAction(root, "B");
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  EXPECT_GE(m.desc_h, 4 * m.desc_px + 2 * m.desc_px);  // four lines and padding, reserved
  // The box at scale 1 is [pad, desc_y + 8) .. (panel_w - pad, desc_y + desc_h - 6): around it, only panel.
  EXPECT_EQ(NonPanel(r, t.panel, 0, m.desc_y + 2, m.panel_w, m.desc_y + 8), 0);
  EXPECT_EQ(NonPanel(r, t.panel, 0, m.desc_y + m.desc_h - 6, m.panel_w, m.footer_y + 6), 0);
  EXPECT_EQ(NonPanel(r, t.panel, 0, m.desc_y + 2, m.pad, m.footer_y), 0);
  EXPECT_EQ(NonPanel(r, t.panel, m.panel_w - m.pad, m.desc_y + 2, m.panel_w, m.footer_y), 0);
  // And it is full: text down to its last line.
  EXPECT_GT(NonPanel(r, t.panel, m.pad, m.desc_y + m.desc_h - 26, m.panel_w - m.pad, m.desc_y + m.desc_h - 6), 20);
}

namespace {
// The rightmost non-panel pixel of a row's left half (its label), in panel x; -1 for none.
int LabelRight(const MenuRenderer& r, Rgb panel, int row) {
  const Metrics& m = r.metrics();
  int right = -1;
  for (int y = m.rows_y + row * m.row_h; y < m.rows_y + (row + 1) * m.row_h; ++y)
    for (int x = 0; x < m.panel_w / 2 + 60; ++x)
      if (PanelPx(r, x, y) != Opaque(panel)) right = std::max(right, x);
  return right;
}
}  // namespace

// Fix round 1: a disabled row loses only the port's "not available" suffix (English or translated); a unit in
// brackets stays.
TEST(MenuRender, ADisabledRowDropsOnlyTheNotAvailableSuffix) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  menu.AddAction(root, "A");                                                        // the cursor row
  const size_t unit = menu.AddSlider(root, "Blend time (s)", 1, 0, 5, 1);
  const size_t plain = menu.AddSlider(root, "Blend time", 1, 0, 5, 1);
  const size_t reason = menu.AddSlider(root, "Blend time (not available on PC yet)", 1, 0, 5, 1);
  const size_t ps5 = menu.AddSlider(root, "Blend time (PS5 only)", 1, 0, 5, 1);
  for (size_t i : {unit, plain, reason, ps5}) ASSERT_TRUE(menu.SetDisabled(root, i, true));
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const int plain_right = LabelRight(r, t.panel, 2);
  EXPECT_GT(LabelRight(r, t.panel, 1), plain_right + 10);  // "(s)" kept
  EXPECT_EQ(LabelRight(r, t.panel, 3), plain_right);
  EXPECT_EQ(LabelRight(r, t.panel, 4), plain_right);
  // Translated: the translated suffix goes too.
  const Language lang = Language::Parse(R"j({"Leonida": "Leonida", "Blend time": "Blend time",
                                            " (not available on PC yet)": " (noch nicht auf dem PC)"})j");
  ASSERT_EQ(lang.Label("Blend time (not available on PC yet)"), "Blend time (noch nicht auf dem PC)");
  ASSERT_TRUE(r.Render(menu, t, 1.0, &lang));
  EXPECT_EQ(LabelRight(r, t.panel, 3), plain_right);
}

// Fix round 1: every page shape at every scale renders, premultiplied.
TEST(MenuRender, RendersEveryPageShapeAtEveryScale) {
  const std::string huge(5000, 'W');
  Menu menu;
  const int root = menu.AddPage("Leonida");
  const int empty = menu.AddPage("Empty");
  const int one = menu.AddPage("One");
  const int many = menu.AddPage("Many");
  const int big = menu.AddPage("Big");
  for (int p : {empty, one, many, big}) menu.AddSubmenu(root, menu.GetPage(p).title, p);
  menu.AddToggle(one, "Only row", true);
  for (int i = 0; i < 40; ++i) menu.AddSlider(many, "Row " + std::to_string(i), i, 0, 40, 1);
  menu.AddInfo(big, huge, [huge] { return huge; });
  menu.AddList(big, huge, {huge, "b"}, 0);
  menu.AddSlider(big, huge, 1e9, 0, 2e9, 1);
  const Theme t = DefaultTheme();
  MenuRenderer r;
  for (int p = 0; p < 4; ++p) {
    if (p > 0) menu.Back();
    menu.Move(p == 0 ? 0 : 1);
    menu.Activate();
    if (p == 2) menu.Move(25);  // scrolled
    for (double scale : {0.6, 1.0, 2.0, 3.0}) {
      ASSERT_TRUE(r.Render(menu, t, scale)) << p << " " << scale;
      for (int y = 0; y < r.height(); ++y)
        for (int x = 0; x < r.width(); ++x) {
          const uint32_t q = Px(r, x, y), a = Alpha(q);
          ASSERT_TRUE(((q >> 16) & 0xFF) <= a && ((q >> 8) & 0xFF) <= a && (q & 0xFF) <= a)
              << p << " " << scale << " " << x << "," << y;
        }
    }
  }
}

TEST(MenuRender, NotAnimatingWhileTheCursorStays) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  menu.AddToggle(root, "A", false);
  menu.AddAction(root, "B");
  MenuRenderer r;
  const uint64_t t0 = 10'000;
  for (uint64_t dt : {0, 16, 32, 400}) {
    ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0, nullptr, t0 + dt));
    EXPECT_FALSE(r.animating()) << dt;
  }
  menu.Adjust(1);  // a value change, not a move
  ASSERT_TRUE(r.Render(menu, OpaqueTheme(), 1.0, nullptr, t0 + 416));
  EXPECT_FALSE(r.animating());
}

TEST(MenuRender, StartFadeFadesAgainAfterASettledFade) {
  Menu menu = BuildPlaceholderMenu();
  const Theme t = DefaultTheme();
  MenuRenderer r;
  r.StartFade(1'000);
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, 1'500));
  const Metrics m = r.metrics();
  const int x = m.pad / 2, y = m.desc_y + m.desc_h / 2;
  EXPECT_EQ(Alpha(PanelPx(r, x, y)), t.panel_alpha);
  EXPECT_FALSE(r.animating());
  r.StartFade(3'000);
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, 3'000));
  EXPECT_LT(Alpha(PanelPx(r, x, y)), t.panel_alpha);
  EXPECT_TRUE(r.animating());
  ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, 3'500));
  EXPECT_EQ(Alpha(PanelPx(r, x, y)), t.panel_alpha);
  EXPECT_FALSE(r.animating());
}

// ---- the preview (LEONIDA_MENU_PREVIEW=<file.png>): a sample menu over mid-grey, for a look before playing ----

namespace {

uint32_t Crc32(const std::string& s) {
  static const std::array<uint32_t, 256> table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t n = 0; n < 256; ++n) {
      uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[n] = c;
    }
    return t;
  }();
  uint32_t c = 0xFFFFFFFFu;
  for (unsigned char b : s) c = table[(c ^ b) & 0xFF] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}

void Be32(std::string& out, uint32_t v) {
  for (int shift = 24; shift >= 0; shift -= 8) out += char((v >> shift) & 0xFF);
}

void Chunk(std::string& out, const char* type, const std::string& data) {
  Be32(out, uint32_t(data.size()));
  const std::string body = std::string(type) + data;
  out += body;
  Be32(out, Crc32(body));
}

// An RGB PNG with no compression: zlib stored blocks.
std::string Png(int w, int h, const std::vector<uint8_t>& rgb) {
  std::string raw;
  for (int y = 0; y < h; ++y) {
    raw += char(0);  // filter: none
    raw.append(reinterpret_cast<const char*>(rgb.data()) + size_t(y) * size_t(w) * 3, size_t(w) * 3);
  }
  std::string z = "\x78\x01";
  for (size_t at = 0; at < raw.size() || at == 0;) {
    const size_t n = std::min<size_t>(65535, raw.size() - at);
    const bool last = at + n == raw.size();
    z += char(last ? 1 : 0);
    z += char(n & 0xFF);
    z += char(n >> 8);
    z += char(~n & 0xFF);
    z += char((~n >> 8) & 0xFF);
    z.append(raw, at, n);
    at += n;
    if (last) break;
  }
  uint32_t a = 1, b = 0;
  for (unsigned char c : raw) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }
  Be32(z, (b << 16) | a);
  std::string ihdr;
  Be32(ihdr, uint32_t(w));
  Be32(ihdr, uint32_t(h));
  ihdr += std::string("\x08\x02\x00\x00\x00", 5);  // 8-bit RGB, no interlace
  std::string png = "\x89PNG\r\n\x1a\n";
  Chunk(png, "IHDR", ihdr);
  Chunk(png, "IDAT", z);
  Chunk(png, "IEND", "");
  return png;
}

// Puts a premultiplied BGRA render over the canvas at (ox, oy).
void Composite(const MenuRenderer& r, std::vector<uint8_t>& rgb, int cw, int ox, int oy) {
  for (int y = 0; y < r.height(); ++y)
    for (int x = 0; x < r.width(); ++x) {
      const uint32_t p = Px(r, x, y), a = p >> 24;
      uint8_t* d = &rgb[(size_t(oy + y) * size_t(cw) + size_t(ox + x)) * 3];
      const uint32_t src[3] = {(p >> 16) & 0xFF, (p >> 8) & 0xFF, p & 0xFF};
      for (int k = 0; k < 3; ++k) d[k] = uint8_t(src[k] + d[k] * (255 - a) / 255);
    }
}

Menu SampleMenu(int* soft_swap_page) {
  Menu menu;
  const int root = menu.AddPage("Leonida");
  const int model = menu.AddPage("Player Model Menu");
  const int swap = menu.AddPage("Soft swap");
  const int adv = menu.AddPage("Advanced");
  menu.AddSubmenu(root, "Player Model Menu", model);
  menu.AddSubmenu(root, "Self Menu", menu.AddPage("Self Menu"));
  menu.AddToggle(root, "God mode", true);
  menu.AddSubmenu(model, "Soft swap", swap);
  menu.AddInfo(swap, "Status", [] {
    return std::string("Swapped: Lucia wears Jason's body model. Saving now keeps the swapped model; switch back "
                       "before you save");
  });
  menu.AddToggle(swap, "Keep the swap after death", true);
  menu.AddToggle(swap, "Show model names", false);
  menu.AddSlider(swap, "Blend time (s)", 2.5, 0, 10, 0.25, 0, false);
  menu.AddList(swap, "Protagonist", {"Lucia", "Jason"}, 0);
  const size_t off = menu.AddToggle(swap, "Swap outfits too (not available on PC yet)", false);
  menu.SetDisabled(swap, off, true);
  menu.AddSubmenu(swap, "Advanced", adv);
  menu.AddAction(swap, "Reload folder");
  menu.AddAction(adv, "A");
  if (soft_swap_page) *soft_swap_page = swap;
  return menu;
}

}  // namespace

namespace {

// The mood engine's frame for a mood, settled (after the blend), at a moment worth showing.
struct MoodShot {
  std::string name;
  MoodFrame frame;
};
MoodInputs Inputs(uint32_t weather, float rain, int hour, int wanted = 0, int health = 200) {
  MoodInputs in;
  in.weather_ok = in.rain_ok = true;
  in.weather = weather;
  in.rain = rain;
  in.hour = hour;
  in.wanted = wanted;
  in.health = health;
  in.max_health = 200;
  return in;
}
// Runs the engine at 60 Hz for 3 s, then until `pick` likes a frame (at most 60 s more).
template <class Pick>
MoodFrame Settle(const MoodInputs& in, bool flashing, Pick pick) {
  MoodEngine e;
  MoodFrame f;
  for (uint64_t t = 0; t < 63000; t += 16) {
    e.SetInputs(in, t);
    f = e.Update(t, EffectsLevel::Full, flashing);
    if (t >= 3000 && pick(f)) break;
  }
  return f;
}
std::vector<MoodShot> MoodShots() {
  constexpr uint32_t kSunny = 1632247697u, kClouds = 821931868u, kFog = 3592150529u, kRain = 1420204096u,
                     kThunder = 2082228755u;
  auto any = [](const MoodFrame&) { return true; };
  std::vector<MoodShot> out;
  out.push_back({"storm", Settle(Inputs(kThunder, 0.85f, 15), true, [](const MoodFrame& f) { return f.fx.lightning > 0.95; })});
  out.push_back({"rain", Settle(Inputs(kRain, 0.5f, 15), false, any)});
  out.push_back({"fog", Settle(Inputs(kFog, 0, 9), false, any)});
  out.push_back({"clouds", Settle(Inputs(kClouds, 0, 13), false, any)});
  out.push_back({"night", Settle(Inputs(kSunny, 0, 23), false, any)});
  out.push_back({"wanted1", Settle(Inputs(kSunny, 0, 13, 1), false, [](const MoodFrame& f) { return f.fx.wanted_phase > 0.1 && f.fx.wanted_phase < 0.15; })});
  out.push_back({"wanted5", Settle(Inputs(kSunny, 0, 13, 5), true, [](const MoodFrame& f) { return f.fx.wanted_phase > 0.85 && f.fx.wanted_phase < 0.9; })});
  out.push_back({"lowhealth", Settle(Inputs(kSunny, 0, 13, 0, 40), false, [](const MoodFrame& f) { return f.fx.pulse > 0.95; })});
  return out;
}

}  // namespace

static void WritePng(const std::filesystem::path& file, int w, int h, const std::vector<uint8_t>& rgb) {
  const std::string png = Png(w, h, rgb);
  std::ofstream f(file, std::ios::binary);
  ASSERT_TRUE(f.good()) << file.string();
  f.write(png.data(), std::streamsize(png.size()));
  ASSERT_TRUE(f.good());
}

// A sheet of the sample menu in one theme, over a mid-grey canvas with a pale band at the top (a bright sky behind
// the header, the hardest background for it).
static void WriteYoobeSheet(const std::filesystem::path& file, const Theme& t, const MenuEffects* fx = nullptr) {
  Menu root_menu = BuildPlaceholderMenu();
  MenuRenderer root;
  ASSERT_TRUE(root.Render(root_menu, t, 1.0, nullptr, std::nullopt, fx));
  int swap = 0;
  Menu menu = SampleMenu(&swap);
  menu.Activate();  // Player Model Menu
  menu.Activate();  // Soft swap, cursor on Status
  ASSERT_EQ(menu.CurrentPage(), swap);
  MenuRenderer status, toggle, slider;
  ASSERT_TRUE(status.Render(menu, t, 1.0, nullptr, std::nullopt, fx));
  menu.Move(1);  // Keep the swap after death (on)
  ASSERT_TRUE(toggle.Render(menu, t, 1.0, nullptr, std::nullopt, fx));
  menu.Move(2);  // the slider
  ASSERT_TRUE(slider.Render(menu, t, 1.0, nullptr, std::nullopt, fx));
  const int gap = 24;
  const int w = gap + 4 * (root.width() + gap);
  const int h = gap * 2 + std::max(root.height(), status.height());
  std::vector<uint8_t> rgb(size_t(w) * size_t(h) * 3, 128);
  for (int y = 0; y < gap + 80; ++y)
    for (int x = 0; x < w; ++x)
      for (int k = 0; k < 3; ++k) rgb[(size_t(y) * size_t(w) + size_t(x)) * 3 + size_t(k)] = 236;
  int x = gap;
  for (const MenuRenderer* r : {&root, &status, &toggle, &slider}) {
    Composite(*r, rgb, w, x, gap);
    x += r->width() + gap;
  }
  WritePng(file, w, h, rgb);
}

namespace {
Menu EffectsSample();
}  // namespace

// One frame of the storm: the root page and the Soft swap page (cursor on the toggle) side by side, at 1080p, over a
// dark backdrop like a night scene.
static void WriteStormFrame(const std::filesystem::path& file, const Theme& t, const MenuEffects& fx) {
  Menu root_menu = BuildPlaceholderMenu();
  MenuRenderer root, page;
  ASSERT_TRUE(root.Render(root_menu, t, 1.0, nullptr, std::nullopt, &fx));
  Menu menu = EffectsSample();
  ASSERT_TRUE(page.Render(menu, t, 1.0, nullptr, std::nullopt, &fx));
  const int gap = 24;
  const int w = gap + 2 * (root.width() + gap), h = gap * 2 + std::max(root.height(), page.height());
  std::vector<uint8_t> rgb(size_t(w) * size_t(h) * 3);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const size_t i = (size_t(y) * size_t(w) + size_t(x)) * 3;
      rgb[i] = uint8_t(38 + 20 * y / h);
      rgb[i + 1] = uint8_t(44 + 22 * y / h);
      rgb[i + 2] = uint8_t(56 + 18 * y / h);
    }
  Composite(root, rgb, w, gap, gap);
  Composite(page, rgb, w, gap + root.width() + gap, gap);
  WritePng(file, w, h, rgb);
}

// The storm in six frames: calm, the strike, the re-strike, the afterglow, a distant sheet flash, and the rain mood.
static void WriteStormSequence(const std::filesystem::path& dir) {
  MenuEffects calm;
  calm.time_s = 2.0;
  calm.rain = 1;
  calm.storm_rain = true;
  calm.clouds = 1;
  const Theme storm = MoodPalette(Mood::Storm);
  auto at = [&](uint64_t ms, bool sheet, uint32_t seed) {
    MenuEffects fx = calm;
    fx.time_s += ms / 1000.0;
    const StrikeLight l = LightAt(ms, true, sheet);
    fx.bolt_seed = seed;
    fx.sheet = sheet;
    fx.bolt = l.bolt;
    fx.sky = l.sky;
    fx.lightning = std::max(l.bolt, l.sky);
    return fx;
  };
  WriteStormFrame(dir / "yoobe-storm-1-calm.png", storm, calm);
  WriteStormFrame(dir / "yoobe-storm-2-strike.png", storm, at(20, false, 0x5EED1234u));
  WriteStormFrame(dir / "yoobe-storm-3-restrike.png", storm, at(120, false, 0x5EED1234u));
  WriteStormFrame(dir / "yoobe-storm-4-afterglow.png", storm, at(300, false, 0x5EED1234u));
  WriteStormFrame(dir / "yoobe-storm-5-sheet.png", storm, at(150, true, 0x0BADF00Du));
  MenuEffects rain;
  rain.time_s = 2.0;
  rain.rain = 0.8;
  rain.clouds = 0.55;
  WriteStormFrame(dir / "yoobe-storm-6-rain-only.png", MoodPalette(Mood::Rain), rain);
}

TEST(MenuRender, PngWriterMakesAValidHeader) {
  const std::string png = Png(2, 1, {255, 0, 0, 0, 255, 0});
  ASSERT_GT(png.size(), 8u + 25u);
  EXPECT_EQ(png.substr(0, 8), std::string("\x89PNG\r\n\x1a\n"));
  EXPECT_EQ(png.substr(12, 4), "IHDR");
  EXPECT_EQ(Crc32("IEND"), 0xAE426082u);  // the well-known CRC of an empty IEND chunk
}

// Renders the sample menu in three states side by side. Writes the PNG only when LEONIDA_MENU_PREVIEW names a
// file, so a normal test run writes nothing.
TEST(MenuRender, SampleMenuPreview) {
  int swap = 0;
  Menu menu = SampleMenu(&swap);
  menu.Activate();  // Player Model Menu
  menu.Activate();  // Soft swap, cursor on Status
  ASSERT_EQ(menu.CurrentPage(), swap);
  const Theme t = DefaultTheme();
  MenuRenderer a, b, c;
  ASSERT_TRUE(a.Render(menu, t, 1.0));
  menu.Move(5);  // the disabled row
  ASSERT_TRUE(b.Render(menu, t, 1.0));
  menu.Move(-2);  // the slider
  ASSERT_TRUE(c.Render(menu, t, 1.0));
  const char* out = std::getenv("LEONIDA_MENU_PREVIEW");
  if (!out || !*out) return;
  Menu root_menu = BuildPlaceholderMenu();
  MenuRenderer d;
  ASSERT_TRUE(d.Render(root_menu, t, 1.0));
  // A deep, empty page: the breadcrumb elides its middle; the row hint and an empty description box.
  Menu deep;
  int parent = deep.AddPage("Leonida");
  for (const char* title : {"Player Model Menu", "Soft swap", "Advanced options of the swap", "Body parts and outfits",
                            "Outfit slots for the second protagonist"}) {
    const int page = deep.AddPage(title);
    deep.AddSubmenu(parent, title, page);
    parent = page;
  }
  for (int i = 0; i < 5; ++i) deep.Activate();
  MenuRenderer e;
  ASSERT_TRUE(e.Render(deep, t, 1.0));
  // A Status that needs all 4 lines of the description box.
  Menu four;
  const int fp = four.AddPage("Soft swap");
  four.AddInfo(fp, "Status", [] {
    return std::string("Swapped: Lucia wears Jason's body model. The game built the swapped model and the outfit "
                       "slots. Saving now keeps the swapped model in the save; switch back from this page before "
                       "you save.");
  });
  four.AddToggle(fp, "Keep the swap after death", true);
  four.AddAction(fp, "Switch back");
  MenuRenderer g;
  ASSERT_TRUE(g.Render(four, t, 1.0));
  const int gap = 24;
  const int w = gap + 6 * (a.width() + gap);
  const int h = gap * 2 + std::max(a.height(), d.height());
  std::vector<uint8_t> rgb(size_t(w) * size_t(h) * 3, 128);
  int x = gap;
  for (const MenuRenderer* r : {&a, &b, &c, &g, &d, &e}) {
    Composite(*r, rgb, w, x, gap);
    x += r->width() + gap;
  }
  WritePng(std::filesystem::path(out), w, h, rgb);
  // The Yoobe look, one sheet per palette, beside the file named: the root page, then the Soft swap sample page
  // (a long Status, toggles, a slider, a list, a disabled row) with the cursor on the Status, a toggle and the slider.
  const std::filesystem::path dir = std::filesystem::path(out).parent_path();
  WriteYoobeSheet(dir / "yoobe-sunny.png", DefaultTheme());
  WriteYoobeSheet(dir / "yoobe-classic.png", PaletteTheme(Palette::Classic));
  // The live theme, one sheet per mood, as the engine gives it (Full effects, flashing on for the storm's frame).
  for (const MoodShot& shot : MoodShots()) {
    const MoodFrame f = shot.frame;
    WriteYoobeSheet(dir / ("yoobe-" + shot.name + ".png"), f.colours, &f.fx);
  }
  WriteStormSequence(dir);
}

// ======================= The live theme's effects =======================

namespace {

// Every effect at full strength, at once.
MenuEffects AllEffects(double time_s = 1.7) {
  MenuEffects fx;
  fx.time_s = time_s;
  fx.rain = 1;
  fx.storm_rain = true;
  fx.haze = 1;
  fx.clouds = 1;
  fx.bolt_seed = 0x5EED1234u;
  fx.bolt = 1;
  fx.sky = 1;
  fx.lightning = 1;
  fx.glow = 1;
  fx.wanted = 1;
  fx.wanted_phase = 0.3;
  fx.wanted_blue = 0.4;
  fx.pulse = 1;
  return fx;
}
// The Soft swap sample with the cursor on the toggle (an on switch on the pill, a slider, a list, a disabled row).
Menu EffectsSample() {
  int swap = 0;
  Menu menu = SampleMenu(&swap);
  menu.Activate();
  menu.Activate();
  menu.Move(1);
  return menu;
}
bool Premultiplied(const MenuRenderer& r) {
  for (int i = 0; i < r.width() * r.height(); ++i) {
    const uint32_t p = r.pixels()[i], a = p >> 24;
    if (((p >> 16) & 0xFF) > a || ((p >> 8) & 0xFF) > a || (p & 0xFF) > a) return false;
  }
  return true;
}

}  // namespace

// The rule: effects draw only behind the content or on the border. Every pixel that is not the plain panel or header
// background without effects (text, the pill, switches, slider fills, tags, lines) is the same with them.
TEST(MenuEffects, NeverTouchTextOrShapes) {
  for (const Mood mood : {Mood::Sunny, Mood::Clouds, Mood::Fog, Mood::Rain, Mood::Storm, Mood::Night}) {
    for (const uint8_t alpha : {uint8_t(255), uint8_t(240)}) {
      Theme t = MoodPalette(mood);
      t.panel_alpha = alpha;
      Menu menu = EffectsSample();
      MenuRenderer off, on;
      ASSERT_TRUE(off.Render(menu, t, 1.0));
      const MenuEffects fx = AllEffects();
      ASSERT_TRUE(on.Render(menu, t, 1.0, nullptr, std::nullopt, &fx));
      const Metrics& m = off.metrics();
      const uint32_t a = uint32_t(alpha) << 24;
      auto pm = [&](Rgb c) {  // a panel colour as the buffer holds it (premultiplied)
        auto ch = [&](uint8_t v) { return uint32_t(std::lround(v * alpha / 255.0)); };
        return a | (ch(c.r) << 16) | (ch(c.g) << 8) | ch(c.b);
      };
      int changed = 0, content = 0;
      for (int y = 0; y < off.height(); ++y)
        for (int x = 0; x < off.width(); ++x) {
          const uint32_t p0 = Px(off, x, y), p1 = Px(on, x, y);
          const int px = x - m.shadow, py = y - m.shadow;
          const bool inside = px >= 0 && py >= 0 && px < m.panel_w && py < m.panel_h;
          const uint32_t want = pm(py < m.header_h ? HeaderAt(t, (px + 0.5) / m.panel_w) : t.panel);
          auto near = [](uint32_t a0, uint32_t b0) {  // within the premultiply's rounding
            for (unsigned sh : {0u, 8u, 16u, 24u})
              if (std::abs(int((a0 >> sh) & 0xFF) - int((b0 >> sh) & 0xFF)) > 1) return false;
            return true;
          };
          const bool background = !inside || (p0 >> 24) != alpha || near(p0, want);
          if (!background) {
            ++content;
            EXPECT_EQ(p0, p1) << MoodName(mood) << " alpha " << int(alpha) << " at " << px << "," << py;
            if (p0 != p1) return;
          } else if (p0 != p1) {
            ++changed;
          }
        }
      EXPECT_GT(content, 2000);  // the text and shapes are there
      EXPECT_GT(changed, 2000);  // and the effects drew around them
      EXPECT_TRUE(Premultiplied(on)) << MoodName(mood);
    }
  }
}

namespace {

// The storm and the rain as the mood engine gives them (no haze, no night glow): calm, the strike, the gap, the
// re-strike, the afterglow, the soft bolt (Flashing effects off) and a sheet flash, over times that move the rain
// and its splashes.
struct StormCase {
  const char* name;
  MenuEffects fx;
};
std::vector<StormCase> StormCases(bool storm) {
  std::vector<StormCase> out;
  for (const double time : {0.13, 0.1985, 0.71, 0.8663, 1.37, 2.0535, 2.93, 2.9439}) {
    MenuEffects calm;
    calm.time_s = time;
    calm.rain = storm ? 1.0 : 0.8;
    calm.storm_rain = storm;
    calm.clouds = storm ? 1.0 : 0.55;
    out.push_back({"calm", calm});
    if (!storm) continue;
    struct Phase {
      const char* name;
      uint64_t ms;
      bool flashing, sheet;
    };
    for (const Phase ph : {Phase{"strike", 10, true, false}, Phase{"gap", 60, true, false},
                           Phase{"re-strike", 120, true, false}, Phase{"afterglow", 260, true, false},
                           Phase{"late glow", 380, true, false}, Phase{"soft bolt", 420, false, false},
                           Phase{"sheet", 200, true, true}}) {
      MenuEffects fx = calm;
      const StrikeLight l = LightAt(ph.ms, ph.flashing, ph.sheet);
      fx.bolt_seed = 0x5EED0000u + uint32_t(time * 100);
      fx.sheet = ph.sheet;
      fx.bolt = l.bolt;
      fx.sky = l.sky;
      fx.lightning = std::max(l.bolt, l.sky);
      out.push_back({ph.name, fx});
    }
    MenuEffects lit = calm;  // the brightest rain: a full sky light with no bolt (beyond any real strike)
    lit.bolt_seed = 0x5EED7777u;
    lit.sheet = true;
    lit.sky = 1;
    lit.lightning = 1;
    out.push_back({"lit rain", lit});
  }
  return out;
}

// Checks one theme at one scale over the storm (or rain) cases: content byte-identical, and within kHaloPx of text
// every background pixel keeps 4.5:1 against every text colour drawn on the panel. every_time: every phase at every
// time; otherwise each phase once, at a different time each (the splashes and drops still move from case to case).
// Returns the frames checked.
int CheckStormFrames(const Theme& t, double scale, bool storm, const char* label, bool every_time) {
  Theme t2 = t;
  t2.text = t2.dim = t2.highlight_text = t2.header_dim = Rgb{0x00, 0xFF, 0x00};
  Menu menu = EffectsSample();
  MenuRenderer off, green, probe;
  EXPECT_TRUE(off.Render(menu, t, scale));
  EXPECT_TRUE(green.Render(menu, t2, scale));
  const MenuEffects probe_fx = StormCases(storm).front().fx;
  EXPECT_TRUE(probe.Render(menu, t, scale, nullptr, std::nullopt, &probe_fx));
  const Metrics& m = off.metrics();
  const int R = int(std::floor(MenuRenderer::kHaloPx * m.scale));
  std::vector<uint8_t> near(size_t(m.panel_w) * size_t(m.panel_h), 0);
  int text = 0;
  for (int y = 0; y < m.panel_h; ++y)
    for (int x = 0; x < m.panel_w; ++x) {
      if (!probe.text_at(x + m.shadow, y + m.shadow)) continue;
      ++text;
      for (int dy = -R; dy <= R; ++dy)
        for (int dx = -R; dx <= R; ++dx) {
          const int qx = x + dx, qy = y + dy;
          if (dx * dx + dy * dy > R * R || qx < 0 || qy < 0 || qx >= m.panel_w || qy >= m.panel_h) continue;
          near[size_t(qy) * size_t(m.panel_w) + size_t(qx)] = 1;
        }
    }
  EXPECT_GT(text, 1000) << label;
  const Rgb texts[3] = {t.text, t.dim, FooterHintColour(t)};
  int frames = 0;
  const std::vector<StormCase> cases = StormCases(storm);
  const size_t times = size_t(std::count_if(cases.begin(), cases.end(),
                                            [](const StormCase& c) { return std::string(c.name) == "calm"; }));
  const size_t block = cases.size() / times;  // the phases at one time
  for (size_t ci = 0; ci < cases.size(); ++ci) {
    if (!every_time && ci / block != (ci % block) % times) continue;
    const StormCase& c = cases[ci];
    MenuRenderer r;
    EXPECT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &c.fx));
    double worst = 100;
    int changed = 0, near_changed = 0, wx = -1, wy = -1;
    for (int y = 0; y < m.panel_h; ++y)
      for (int x = 0; x < m.panel_w; ++x) {
        const uint32_t p0 = PanelPx(off, x, y), p1 = PanelPx(r, x, y);
        const bool green_differs = p0 != PanelPx(green, x, y);
        const bool background = p0 == Opaque(t.panel) || (y < m.header_h && !green_differs);
        if (!background && y >= m.header_h) {
          if (p0 != p1) {
            ADD_FAILURE() << label << " " << c.name << " t=" << c.fx.time_s << ": content changed at " << x << ","
                          << y;
            return frames;
          }
          continue;
        }
        if (p0 == p1) continue;
        ++changed;
        if (!near[size_t(y) * size_t(m.panel_w) + size_t(x)] || x < 5 || x >= m.panel_w - 5 || y >= m.panel_h - 5)
          continue;  // (the border ring is the border effect)
        ++near_changed;
        const Rgb col{uint8_t(p1 >> 16), uint8_t(p1 >> 8), uint8_t(p1)};
        for (const Rgb& tc : texts) {
          const double cr = ContrastRatio(tc, col);
          if (cr < worst) worst = cr, wx = x, wy = y;
        }
      }
    EXPECT_GT(changed, 500) << label << " " << c.name;
    if (std::string(c.name) != "calm") EXPECT_GT(near_changed, 0) << label << " " << c.name << " t=" << c.fx.time_s;
    EXPECT_GE(worst, 4.5) << label << " " << c.name << " t=" << c.fx.time_s << " at " << wx << "," << wy << " ("
                          << near_changed << " near pixels changed)";
    ++frames;
  }
  return frames;
}

}  // namespace

// The storm and rain moods as they really run (no haze, no glow: the look-up path), at every scale, over calm, the
// strike, the re-strike, the afterglow, the soft bolt, a sheet flash and the splashes: the content stays as it was
// and the text keeps 4.5:1 round it. Also with a user's light panel and dark text (the limit works both ways).
// Every phase at every time at 1080p; each phase once at the other scales and on the light panel.
TEST(MenuEffects, TheRealStormKeepsTheTextReadableAtEveryScale) {
  int frames = 0;
  for (const double scale : {0.6, 1.0, 1.33, 2.0}) {
    const bool every_time = scale == 1.0;
    for (const bool storm : {true, false}) {
      Theme t = MoodPalette(storm ? Mood::Storm : Mood::Rain);
      t.panel_alpha = 255;
      frames += CheckStormFrames(t, scale, storm, storm ? "storm" : "rain", every_time);
    }
    Theme light = MoodPalette(Mood::Storm);
    light.panel_alpha = 255;
    light.panel = Rgb{0xC8, 0xC2, 0xD6};
    light.text = Rgb{0x16, 0x12, 0x22};
    light.dim = Rgb{0x3A, 0x34, 0x4A};
    frames += CheckStormFrames(light, scale, true, "light panel", false);
  }
  EXPECT_GT(frames, 100);
}

// The storm and the rain as they run, redrawn over the cached frame (one renderer: the look-up path, the halo's last
// pass over the cached near pixels, the splashes' landing test), byte for byte the same as a full frame.
TEST(MenuEffects, TheStormsEffectsOnlyFramesMatchFullOnes) {
  for (const bool storm : {true, false}) {
    Theme t = MoodPalette(storm ? Mood::Storm : Mood::Rain);
    Menu menu = EffectsSample();
    MenuRenderer cached;
    const std::vector<StormCase> cases = StormCases(storm);
    ASSERT_TRUE(cached.Render(menu, t, 1.0, nullptr, std::nullopt, &cases.front().fx));
    EXPECT_FALSE(cached.effects_only());
    int checked = 0;
    for (const StormCase& c : cases) {
      ASSERT_TRUE(cached.Render(menu, t, 1.0, nullptr, std::nullopt, &c.fx));
      if (&c != &cases.front()) EXPECT_TRUE(cached.effects_only()) << c.name << " t=" << c.fx.time_s;
      MenuRenderer one;
      ASSERT_TRUE(one.Render(menu, t, 1.0, nullptr, std::nullopt, &c.fx));
      ASSERT_EQ(cached.width() * cached.height(), one.width() * one.height());
      EXPECT_EQ(0, std::memcmp(cached.pixels(), one.pixels(), size_t(one.width()) * one.height() * 4))
          << (storm ? "storm " : "rain ") << c.name << " t=" << c.fx.time_s;
      ++checked;
    }
    EXPECT_GE(checked, storm ? 72 : 8);
  }
}

// The bolt alone: every pixel it changes is panel background under the header (never text, a row's shape, the
// header band or outside the panel), it is bright at its core, and a new seed draws a new bolt.
TEST(MenuEffects, TheBoltStaysInThePanelBackground) {
  Theme t = MoodPalette(Mood::Storm);
  t.panel_alpha = 255;
  Menu menu = EffectsSample();
  MenuRenderer off;
  ASSERT_TRUE(off.Render(menu, t, 1.0));
  const Metrics& m = off.metrics();
  std::vector<uint32_t> first;
  for (const uint32_t seed : {1u, 0x5EED1234u, 0xC0FFEEu, 77u}) {
    MenuEffects fx;
    fx.bolt_seed = seed;
    fx.bolt = 1;
    fx.lightning = 1;
    MenuRenderer r;
    ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, std::nullopt, &fx));
    ASSERT_EQ(r.width(), off.width());
    int changed = 0, bright = 0;
    std::vector<uint32_t> px;
    for (int y = -m.shadow; y < m.panel_h + m.shadow; ++y)
      for (int x = -m.shadow; x < m.panel_w + m.shadow; ++x) {
        const uint32_t a = PanelPx(r, x, y), b = PanelPx(off, x, y);
        px.push_back(a);
        if (a == b) continue;
        ++changed;
        ASSERT_GE(x, 0) << seed;
        ASSERT_LT(x, m.panel_w) << seed;
        ASSERT_GE(y, m.header_h) << seed;
        ASSERT_LT(y, m.panel_h) << seed;
        ASSERT_EQ(b, Opaque(t.panel)) << seed << " at " << x << "," << y;  // only the plain panel background
        const Rgb c{uint8_t(a >> 16), uint8_t(a >> 8), uint8_t(a)};
        bright += RelativeLuminance(c) > 0.6;
      }
    EXPECT_GT(changed, 2000) << seed;
    EXPECT_GT(bright, 30) << seed;  // a bright near-white core
    if (first.empty()) first = px;
    else EXPECT_NE(px, first) << seed;
  }
}

// The text keeps 4.5:1 against the background round it, in every mood, with every effect at once (the bolt at its
// brightest included). The storm's light is bright only away from text: within MenuRenderer::kHaloPx of any glyph
// every background pixel keeps 4.5:1 against the dimmest text drawn on the panel, and on the header band (white
// text) it is left as it was. Text pixels are found by drawing the page twice with different text colours.
TEST(MenuEffects, TheTextKeepsItsContrastInEveryMood) {
  for (const Mood mood : {Mood::Sunny, Mood::Clouds, Mood::Fog, Mood::Rain, Mood::Storm, Mood::Night}) {
    Theme t = MoodPalette(mood);
    t.panel_alpha = 255;
    Theme t2 = t;
    t2.text = t2.dim = t2.highlight_text = t2.header_dim = Rgb{0x00, 0xFF, 0x00};
    Menu menu = EffectsSample();
    MenuRenderer off, green;
    ASSERT_TRUE(off.Render(menu, t, 1.0));
    ASSERT_TRUE(green.Render(menu, t2, 1.0));
    const Metrics& m = off.metrics();
    // The text as the renderer's halo sees it (what GDI drew over the shapes); checked against the pixels that
    // change with the text colours (which also holds shapes in the dim colour: chevrons, the scrollbar, the divider).
    MenuRenderer probe;
    const MenuEffects probe_fx = AllEffects(0.0);
    ASSERT_TRUE(probe.Render(menu, t, 1.0, nullptr, std::nullopt, &probe_fx));
    int coloured = 0, text = 0;
    for (int y = 0; y < m.panel_h; ++y)
      for (int x = 0; x < m.panel_w; ++x) {
        const bool c = PanelPx(off, x, y) != PanelPx(green, x, y);
        const bool tx = probe.text_at(x + m.shadow, y + m.shadow);
        coloured += c;
        text += tx;
        if (tx) EXPECT_TRUE(c) << x << "," << y;  // nothing else is taken for text
      }
    EXPECT_GT(text, coloured * 7 / 10);  // and the text is found
    // Pixels within kHaloPx of text.
    const int R = int(std::floor(MenuRenderer::kHaloPx * m.scale));
    std::vector<uint8_t> near(size_t(m.panel_w) * size_t(m.panel_h), 0);
    for (int y = 0; y < m.panel_h; ++y)
      for (int x = 0; x < m.panel_w; ++x) {
        if (!probe.text_at(x + m.shadow, y + m.shadow)) continue;
        for (int dy = -R; dy <= R; ++dy)
          for (int dx = -R; dx <= R; ++dx) {
            const int qx = x + dx, qy = y + dy;
            if (dx * dx + dy * dy > R * R || qx < 0 || qy < 0 || qx >= m.panel_w || qy >= m.panel_h) continue;
            near[size_t(qy) * size_t(m.panel_w) + size_t(qx)] = 1;
          }
      }
    ASSERT_GT(text, 2000);
    for (const double time : {0.0, 0.4, 1.3, 2.9}) {
      for (const bool sheet : {false, true}) {
        MenuRenderer r;
        MenuEffects fx = AllEffects(time);
        fx.sheet = sheet;
        fx.bolt_seed += uint32_t(time * 10);
        ASSERT_TRUE(r.Render(menu, t, 1.0, nullptr, std::nullopt, &fx));
        double worst = 100;
        int seen = 0, bright_far = 0;
        const int edge = 5;  // the border ring is the border effect, not a background behind text (NoTextIsNearTheBorderRing)
        for (int y = 0; y < m.panel_h - edge; ++y)
          for (int x = edge; x < m.panel_w - edge; ++x) {
            const uint32_t p = PanelPx(r, x, y);
            const Rgb c{uint8_t(p >> 16), uint8_t(p >> 8), uint8_t(p)};
            const bool is_near = near[size_t(y) * size_t(m.panel_w) + size_t(x)] != 0;
            if (y < m.header_h) {  // the header band: unchanged round its text
              if (is_near && y >= edge) EXPECT_EQ(p, PanelPx(off, x, y)) << MoodName(mood) << " " << x << "," << y;
              continue;
            }
            if (PanelPx(off, x, y) != Opaque(t.panel)) continue;  // only the rows' and description's background
            if (!is_near) {
              bright_far += RelativeLuminance(c) > 0.3;
              continue;
            }
            worst = std::min({worst, ContrastRatio(FooterHintColour(t), c), ContrastRatio(t.dim, c)});
            ++seen;
          }
        EXPECT_GT(seen, 5000);
        EXPECT_GE(worst, 4.5) << MoodName(mood) << " at " << time << (sheet ? " (sheet)" : "");
        if (!sheet) EXPECT_GT(bright_far, 50) << MoodName(mood) << " at " << time;  // the bolt itself is bright
      }
    }
  }
}

TEST(MenuEffects, NoTextIsNearTheBorderRing) {
  for (const double scale : {1.0, 1.5, 2.0}) {
    for (const bool root : {true, false}) {
      const Theme t = DefaultTheme();
      Theme t2 = t;
      t2.text = t2.dim = t2.highlight_text = t2.header_dim = Rgb{0x00, 0xFF, 0x00};
      Menu menu = EffectsSample();
      if (root) menu = SampleMenu(nullptr);
      MenuRenderer a, b;
      ASSERT_TRUE(a.Render(menu, t, scale));
      ASSERT_TRUE(b.Render(menu, t2, scale));
      const Metrics& m = a.metrics();
      const double s = m.scale, ring = 4 * s, rad = m.radius;
      const double hx = m.panel_w / 2.0, hy = m.panel_h / 2.0;
      double closest = 1e9;
      int text = 0;
      for (int y = 0; y < m.panel_h; ++y)
        for (int x = 0; x < m.panel_w; ++x) {
          if (PanelPx(a, x, y) == PanelPx(b, x, y)) continue;
          if (x >= m.panel_w - 7 * s) continue;  // the scrollbar
          ++text;
          // Distance inside the rounded edge (the panel's signed distance, negated).
          const double qx = std::abs(x + 0.5 - hx) - (hx - rad), qy = std::abs(y + 0.5 - hy) - (hy - rad);
          const double out = std::hypot(std::max(qx, 0.0), std::max(qy, 0.0)) + std::min(std::max(qx, qy), 0.0) - rad;
          closest = std::min(closest, -out);
        }
      ASSERT_GT(text, 500);
      std::printf("[ ring ] scale %.1f %s: the closest text pixel is %.1f px inside the edge (ring %.1f px)\n", s,
                  root ? "root" : "page", closest, ring);
      EXPECT_GE(closest, ring + 2) << "scale " << s;  // the ring and its one-pixel guard, with room to spare
    }
  }
}

TEST(MenuEffects, TheBorderGlowsOutsideThePanelAndStaysPremultiplied) {
  Theme t = DefaultTheme();
  Menu menu = EffectsSample();
  MenuRenderer off, on;
  ASSERT_TRUE(off.Render(menu, t, 1.0));
  MenuEffects fx;
  fx.wanted = 1;
  fx.wanted_phase = 0.25;
  fx.wanted_blue = 0;
  ASSERT_TRUE(on.Render(menu, t, 1.0, nullptr, std::nullopt, &fx));
  const Metrics& m = off.metrics();
  // Just outside the panel's edge, the glow is brighter than the plain shadow there, somewhere round it.
  int brighter = 0;
  for (int x = m.shadow + 30; x < m.shadow + m.panel_w - 30; ++x) {
    const uint32_t a0 = Px(off, x, m.shadow - 2), a1 = Px(on, x, m.shadow - 2);
    if ((a1 >> 24) > (a0 >> 24) + 20) ++brighter;
  }
  EXPECT_GT(brighter, 10);
  EXPECT_TRUE(Premultiplied(on));
}

// The effects' cost at 1080p: an average over many frames, printed (the report quotes it), with a loose bound.
// When only the effects move, the frame starts from the cached pixels before the effects: the same image as
// drawing everything again, and a change to the menu, the look or the highlight draws everything again.
TEST(MenuEffects, AnEffectsOnlyFrameIsTheSameAsAFullOne) {
  const double scale = ScaleForClient(1080);
  const Theme t = MoodPalette(Mood::Storm);
  Menu menu = EffectsSample();
  MenuRenderer cached, fresh;
  MenuEffects fx = AllEffects(1.0);
  ASSERT_TRUE(cached.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  EXPECT_FALSE(cached.effects_only());
  for (const double time : {1.25, 2.5, 4.0}) {
    fx = AllEffects(time);
    fx.wanted_phase = time / 3;
    ASSERT_TRUE(cached.Render(menu, t, scale, nullptr, std::nullopt, &fx));
    EXPECT_TRUE(cached.effects_only()) << time;
    MenuRenderer one;
    ASSERT_TRUE(one.Render(menu, t, scale, nullptr, std::nullopt, &fx));
    ASSERT_EQ(cached.width() * cached.height(), one.width() * one.height());
    EXPECT_EQ(0, std::memcmp(cached.pixels(), one.pixels(), size_t(one.width()) * one.height() * 4)) << time;
  }
  // A change: drawn again in full.
  menu.Move(1);
  ASSERT_TRUE(cached.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  EXPECT_FALSE(cached.effects_only());
  Theme other = t;
  other.panel = Rgb{0x20, 0x14, 0x38};  // the live theme's colours blending
  ASSERT_TRUE(cached.Render(menu, other, scale, nullptr, std::nullopt, &fx));
  EXPECT_FALSE(cached.effects_only());
  ASSERT_TRUE(cached.Render(menu, other, scale, nullptr, std::nullopt, &fx));
  EXPECT_TRUE(cached.effects_only());
  // While the highlight slides, every frame is drawn in full (and none of them is cached).
  menu.Move(1);
  ASSERT_TRUE(cached.Render(menu, other, scale, nullptr, 1000, &fx));
  ASSERT_TRUE(cached.Render(menu, other, scale, nullptr, 1016, &fx));
  EXPECT_FALSE(cached.effects_only());
  ASSERT_TRUE(cached.animating());
  ASSERT_TRUE(cached.Render(menu, other, scale, nullptr, 5000, &fx));  // settled: drawn in full, then cached
  EXPECT_FALSE(cached.effects_only());
  ASSERT_TRUE(cached.Render(menu, other, scale, nullptr, 5016, &fx));
  EXPECT_TRUE(cached.effects_only());
}

// Info rows stay live while only the effects move: their text() is read on every frame (some ask the game for a
// read), and a changed text draws the frame in full, the same as a fresh render.
TEST(MenuEffects, InfoRowsStayLiveOnEffectsOnlyFrames) {
  auto status = std::make_shared<std::string>("Wanted level: 0");
  auto clock = std::make_shared<std::string>("12:00");
  auto calls = std::make_shared<int>(0);
  Menu menu;
  const int root = menu.AddPage("Leonida");
  menu.AddInfo(root, "Wanted level", [status, calls] {
    ++*calls;
    return *status;
  });
  menu.AddToggle(root, "Never wanted", true);
  menu.AddInfo(root, "Console time", [clock] { return *clock; });
  const Theme t = MoodPalette(Mood::Rain);
  const double scale = ScaleForClient(1080);
  MenuEffects fx = AllEffects(1.0);
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  auto same_as_fresh = [&] {
    MenuRenderer one;
    if (!one.Render(menu, t, scale, nullptr, std::nullopt, &fx)) return false;
    return one.width() == r.width() && one.height() == r.height() &&
           std::memcmp(one.pixels(), r.pixels(), size_t(r.width()) * r.height() * 4) == 0;
  };

  // Nothing changed: effects only, byte-identical, and the lambda was still called.
  fx = AllEffects(1.5);
  int before = *calls;
  ASSERT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  EXPECT_TRUE(r.effects_only());
  EXPECT_GT(*calls, before);
  EXPECT_TRUE(same_as_fresh());

  // A text changes between two effects-only frames: drawn in full, with the new text.
  for (int frame = 0; frame < 3; ++frame) {
    fx = AllEffects(2.0 + frame * 0.016);
    before = *calls;
    ASSERT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &fx));
    EXPECT_TRUE(r.effects_only()) << frame;
    EXPECT_GT(*calls, before) << frame;
  }
  *status = "Wanted level: 3";
  fx = AllEffects(2.2);
  ASSERT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  EXPECT_FALSE(r.effects_only());
  EXPECT_TRUE(same_as_fresh());
  fx = AllEffects(2.3);
  ASSERT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  EXPECT_TRUE(r.effects_only());  // settled again on the new text
  EXPECT_TRUE(same_as_fresh());
  // A row off the cursor too.
  *clock = "12:01";
  ASSERT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  EXPECT_FALSE(r.effects_only());
  EXPECT_TRUE(same_as_fresh());

  // Closed and opened again after a change the texts do not show (the menu's own revision is the same): drawn in
  // full, never the old cached frame.
  ASSERT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  ASSERT_TRUE(r.effects_only());
  *status = "Wanted level: 5";
  r.StartFade(10000);
  ASSERT_TRUE(r.Render(menu, t, scale, nullptr, 10000 + 400, &fx));
  EXPECT_FALSE(r.effects_only());
  r.Invalidate();
  ASSERT_TRUE(r.Render(menu, t, scale, nullptr, std::nullopt, &fx));
  EXPECT_FALSE(r.effects_only());
  EXPECT_TRUE(same_as_fresh());
}

TEST(MenuEffects, CostPerFrameAt1080p) {
  const double scale = ScaleForClient(1080);
  const Theme t = MoodPalette(Mood::Storm);
  Theme t2 = t;
  t2.panel_alpha = uint8_t(t.panel_alpha - 1);  // alternated: every frame a full render
  Menu menu = EffectsSample();
  MenuRenderer plain, full, live;
  // The storm at full, mid-strike, with the police sweep and the pulse on the border (fog's haze and the night glow
  // never come with a storm).
  MenuEffects fx = AllEffects();
  fx.haze = 0;
  fx.glow = 0;
  constexpr int kFrames = 120;
  enum class Mode { Plain, Full, EffectsOnly };
  auto time = [&](MenuRenderer& r, Mode mode) {
    r.Render(menu, mode == Mode::Full ? t2 : t, scale, nullptr, std::nullopt, mode == Mode::Plain ? nullptr : &fx);  // warm
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kFrames; ++i) {
      fx.time_s = i / 60.0;
      fx.wanted_phase = std::fmod(i / 120.0, 1.0);
      const Theme& th = mode == Mode::Full && i % 2 ? t2 : t;
      r.Render(menu, th, scale, nullptr, std::nullopt, mode == Mode::Plain ? nullptr : &fx);
      if (mode == Mode::EffectsOnly) EXPECT_TRUE(r.effects_only());
      if (mode == Mode::Full) EXPECT_FALSE(r.effects_only());
    }
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kFrames;
  };
  time(plain, Mode::Plain);  // warm
  const double base = time(plain, Mode::Plain), all = time(full, Mode::Full), only = time(live, Mode::EffectsOnly);
  std::printf("[ effects ] 1080p (scale %.2f, %dx%d): %.3f ms a frame without effects, %.3f ms a full frame with all "
              "of them, %.3f ms a frame where only the effects move\n",
              scale, live.width(), live.height(), base, all, only);
  RecordProperty("full_ms", std::to_string(all));
  RecordProperty("effects_only_ms", std::to_string(only));
  EXPECT_LT(only, 4.0);  // the frames of a live theme at rest: measured about 1.4 ms (the report)
}

// The build-version label (build_info.h): its own line at the bottom-right of the footer, in the footer hints'
// colour, clear of the last row, the description box and the key hints.
TEST(MenuRender, TheVersionLabelFitsBelowTheHintsAndTouchesNothingElse) {
  for (const double scale : {0.6, 1.0, 1.5, 2.0}) {
    Menu menu = BuildPlaceholderMenu();
    const Theme t = OpaqueTheme();
    MenuRenderer r;
    ASSERT_TRUE(r.Render(menu, t, scale));
    const Metrics& m = r.metrics();
    // Geometry: the label's line is inside the footer, below the hints' line, inside the panel.
    EXPECT_GT(m.version_y, m.footer_y) << scale;
    EXPECT_LE(m.version_y + m.version_h, m.panel_h) << scale;
    EXPECT_EQ(m.panel_h, m.footer_y + m.footer_h) << scale;
    EXPECT_GE(m.version_y, m.footer_y + m.small_px + 2) << scale;  // below a hints line
    // Pixels: the label is drawn, in its own line, right-aligned at the text inset ...
    int left = m.panel_w, right = -1;
    for (int y = m.version_y; y < m.panel_h; ++y)
      for (int x = m.pad; x < m.panel_w - m.pad; ++x)  // (inside the text inset: the corners and the border are not it)
        if (PanelPx(r, x, y) != Opaque(t.panel)) {
          left = std::min(left, x);
          right = std::max(right, x);
        }
    EXPECT_LT(left, right) << scale;  // something was drawn
    EXPECT_GT(left, m.panel_w / 2) << scale;  // quiet corner: the right half only
    EXPECT_LT(right, m.panel_w - m.pad) << scale;
    // ... and the rows, the description box and the scrollbar are as before (nothing in the box's empty padding).
    EXPECT_EQ(NonPanel(r, t.panel, 0, m.desc_y + 2, m.pad, m.footer_y), 0) << scale;
    // The label has its whole line: the line above it (hints, counter) ends before it starts.
    int hints_bottom = -1;
    for (int y = m.footer_y; y < m.version_y; ++y)
      for (int x = 0; x < m.panel_w; ++x)
        if (PanelPx(r, x, y) != Opaque(t.panel)) hints_bottom = std::max(hints_bottom, y);
    EXPECT_LT(hints_bottom, m.version_y) << scale;
    // Its pixels are the footer hint colour's text (anti-aliased between it and the panel): none is brighter than text.
    const Rgb hint = FooterHintColour(t);
    int hot = 0;
    for (int y = m.version_y; y < m.panel_h; ++y)
      for (int x = left; x <= right; ++x) {
        const uint32_t p = PanelPx(r, x, y);
        if (RelativeLuminance({uint8_t(p >> 16), uint8_t(p >> 8), uint8_t(p)}) > RelativeLuminance(hint) + 0.01) ++hot;
      }
    EXPECT_EQ(hot, 0) << scale;
  }
}

TEST(MenuRender, TheVersionLabelDoesNotTouchTheLastRowOnAFullPage) {
  Menu menu = EffectsSample();
  const Theme t = OpaqueTheme();
  MenuRenderer r;
  ASSERT_TRUE(r.Render(menu, t, 1.0));
  const Metrics& m = r.metrics();
  EXPECT_GE(m.version_y, m.rows_y + m.rows * m.row_h);
  EXPECT_GE(m.version_y, m.desc_y + m.desc_h);
}
