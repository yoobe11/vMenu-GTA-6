// SPDX-License-Identifier: GPL-3.0-or-later
// Menu colours, position and the panel's geometry. Pure logic. Leonida keeps its theme in its own
// theme.cfg (CONFIG.md); the port reads the same choices from optional `menu*` keys of
// config/config.json, over a palette: the Yoobe "Sunset" look by default, or "Classic" (the menu-look blue).
// Task 9a: the file is read with the config module's JSON reader (json.h); saving keeps these keys verbatim.
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "json.h"

namespace leonida {

struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
  bool operator==(const Rgb&) const = default;
};

// The palettes the menu can be drawn in. Sunset is the Yoobe look (docs/superpowers/specs/2026-12-11-yoobe-look-design.md
// Part 2), the default; Classic is the menu-look blue (2026-12-10-menu-look-design.md). Phase 2's settings row
// ("Menu theme: Live / Sunset / Classic") picks one of these; the config.json colour keys then override single parts.
enum class Palette { Sunset, Classic };

// The default member values are the Sunset palette. Gradients run left to right across the panel's width; a part
// with no gradient has the same colour at both ends (Classic, or a user's colour key).
struct Theme {
  std::string title = "Yoobe Menu";
  Rgb header{0xCF, 0x26, 0x68};      // the header band: deep sunset pink ...
  Rgb header_to{0xB9, 0x47, 0x0F};   // ... to burnt orange (white text keeps >= 4.5:1 on all of it)
  Rgb panel{0x1A, 0x10, 0x30};       // deep plum / navy
  Rgb text{0xF1, 0xEA, 0xF7};
  Rgb dim{0xA4, 0x97, 0xBA};         // empty-page hint, description, footer
  Rgb header_dim{0xFF, 0xF0, 0xF5};  // the breadcrumb, on the header band
  Rgb highlight{0xFF, 0x4F, 0x8B};   // the accent (selected-row bar, switches, sliders, header line): sunset pink ...
  Rgb highlight_to{0xFF, 0x9A, 0x3D};  // ... to sunset orange
  Rgb highlight_text{0xFF, 0xFF, 0xFF};
  Rgb pill{0x9E, 0x2A, 0x62};        // the selected row's fill: a deep sunset pink ...
  Rgb pill_to{0xA1, 0x4A, 0x22};     // ... to rust (white text keeps >= 4.5:1 on all of it)
  uint8_t panel_alpha = 240;         // 0..255, 255 = opaque
  bool right = false;                // false: left corner (Leonida), true: right corner
  int margin = 24;                   // px from the corner at 1080p
  int rows = 16;                     // visible rows (Worldsmith's ROWS), 4..32
};

// A palette's theme (colours only differ; title, opacity, corner, margin and rows are the defaults).
Theme PaletteTheme(Palette p);
// The Sunset palette.
Theme DefaultTheme();

// a at t = 0, b at t = 1 (t clamped to 0..1), each channel rounded.
Rgb Lerp(Rgb a, Rgb b, double t);
// The header band's and the accent's colour at a fraction t of the panel's width (0 = left edge, 1 = right).
Rgb HeaderAt(const Theme& t, double frac);
Rgb AccentAt(const Theme& t, double frac);

// WCAG 2.x relative luminance (0 = black, 1 = white) and contrast ratio (1 to 21; 4.5 is the AA minimum for text).
double RelativeLuminance(Rgb c);
double ContrastRatio(Rgb a, Rgb b);

// Reads a JSON object and applies the keys it knows over the `base` palette, ignoring the rest (an unknown key is
// kept by the config module, so it is not an error here). Invalid JSON: the palette's theme. Keys, all optional:
//   menuTitle (string), menuHeaderColour, menuPanelColour, menuTextColour, menuHighlightColour
//   (strings "#RRGGBB"), menuOpacity (0..255), menuCorner ("left" | "right"), menuMargin (0..400),
//   menuRows (4..32). A bad value is skipped and the default kept; `problems` (if given) gets a line.
// A colour key wins over the palette for its one part: menuHeaderColour makes the header band that one colour
// (no gradient), menuHighlightColour the accent (switches, sliders, the header line, the selected row's bar and fill).
// The selected row's fill follows the accent as in the menu-look design (30% of it over the panel) when the user
// sets the accent, and always in Classic; Sunset keeps its own sunset fill otherwise.
Theme ParseTheme(std::string_view json, std::string* problems = nullptr, Palette base = Palette::Sunset);
Theme ThemeFromConfig(const json::Object& config, std::string* problems = nullptr, Palette base = Palette::Sunset);
// The keys above over any starting theme (a palette, or the live theme's blended colours): the same rules, the
// selected row's fill following a user's accent.
Theme ApplyThemeConfig(Theme base, const json::Object& config, std::string* problems = nullptr);
// The colour keys a user set (menuHeaderColour, menuPanelColour, menuTextColour, menuHighlightColour), read once
// (a malformed value is left out, as ThemeFromConfig keeps the default), and put over a theme's colours: the live
// theme's every frame, with the same rules as ThemeFromConfig and nothing allocated.
struct ColourKeys {
  std::optional<Rgb> header, panel, text, highlight;
};
ColourKeys ColourKeysFromConfig(const json::Object& config);
void ApplyColourKeys(Theme& t, const ColourKeys& keys);
// dst's colours become src's; its title, sizes and opacity stay.
void CopyColours(Theme& dst, const Theme& src);
// The colours of a and b mixed (f = 0: a, 1: b); everything else is a's.
Theme LerpColours(const Theme& a, const Theme& b, double f);
// The footer's key hints: a touch dimmer than `dim`, at least 4.5:1 on the panel in every palette and mood.
Rgb FooterHintColour(const Theme& t);
// Missing or unreadable file: the palette's theme.
Theme LoadTheme(const std::filesystem::path& config_json, std::string* problems = nullptr,
                Palette base = Palette::Sunset);

// Panel geometry in pixels for a given scale (client height / 1080, clamped to 0.6..3).
// The drawn buffer is the visible panel plus a shadow margin on every side: the panel's top-left is at
// (shadow, shadow) in the buffer. The panel's own parts, top to bottom, in panel coordinates:
//   header [0, header_h) | rows [rows_y, rows_y + rows * row_h) | description [desc_y, desc_y + desc_h)
//   | footer [footer_y, panel_h): the key hints and the position, then below them the version label
//   [version_y, version_y + version_h) at the bottom-right.
struct Metrics {
  int width = 0, height = 0;      // the buffer (panel + 2 * shadow)
  int panel_w = 0, panel_h = 0;   // the visible panel
  int shadow = 0;                 // the shadow margin on every side
  int radius = 0;                 // the panel's corner radius
  int header_h = 0, row_h = 0, desc_h = 0, footer_h = 0;
  int rows_y = 0, desc_y = 0, footer_y = 0;
  int version_y = 0, version_h = 0;  // the build-version label's line, the bottom line of the footer
  int pad = 0;                    // text inset from the panel's left and right edges
  int inset = 0;                  // the selected-row pill's inset from the panel's sides
  int font_px = 0, title_px = 0, small_px = 0, desc_px = 0;
  int rows = 0;  // rows drawn (at least 1)
  double scale = 1;
};
double ScaleForClient(int client_h);
Metrics ComputeMetrics(const Theme& t, double scale, size_t visible_items);

// Top-left of the buffer inside a client area of client_w x client_h: the visible panel keeps
// `margin` from its corner, so the buffer starts `shadow` before it (it can be negative: the shadow
// then runs off the client's edge).
struct Point {
  int x = 0, y = 0;
};
Point PanelOrigin(const Theme& t, const Metrics& m, int client_w, int client_h);

// How a row's text width is shared between its label (left) and its value (right), by measurement.
// The value gets the width it needs, up to the larger of ~55% of the room and what the label leaves
// free; the label gets the rest. label_w + gap + value_w never exceeds inner_w (no overlap); each side
// is ellipsized only if its text is wider than its share. A row with no value (value_w 0) gives the
// label all of inner_w.
struct RowSplit {
  int label_w = 0;  // the label's share, from the left edge
  int value_w = 0;  // the value's share, right-aligned at inner_w
};
RowSplit SplitRow(int inner_w, int gap, int label_w, int value_w);

}  // namespace leonida
