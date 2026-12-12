// SPDX-License-Identifier: GPL-3.0-or-later
#include "theme.h"

#include "config.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>

namespace leonida {

namespace {

std::optional<Rgb> ParseColour(const std::string& s) {
  size_t i = (!s.empty() && s[0] == '#') ? 1 : 0;
  if (s.size() - i != 6) return std::nullopt;
  unsigned v = 0;
  const auto r = std::from_chars(s.data() + i, s.data() + s.size(), v, 16);
  if (r.ec != std::errc() || r.ptr != s.data() + s.size()) return std::nullopt;
  return Rgb{uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
}

void Note(std::string* problems, const std::string& key, const char* why) {
  if (!problems) return;
  *problems += "menu theme: " + key + ": " + why + "\n";
}

}  // namespace

Rgb Lerp(Rgb a, Rgb b, double t) {
  t = std::clamp(t, 0.0, 1.0);
  auto m = [&](uint8_t x, uint8_t y) { return uint8_t(std::lround(x + (double(y) - x) * t)); };
  return Rgb{m(a.r, b.r), m(a.g, b.g), m(a.b, b.b)};
}

// The menu-look design's selected-row fill: a darker blend of the accent.
namespace {
Rgb ClassicPill(const Theme& t) { return Lerp(t.panel, t.highlight, 0.30); }
}  // namespace

Theme PaletteTheme(Palette p) {
  Theme t;  // Sunset
  if (p == Palette::Classic) {  // the menu-look design's colours (2026-12-10-menu-look-design.md)
    t.header = t.header_to = Rgb{0x18, 0x1C, 0x24};
    t.panel = Rgb{0x12, 0x15, 0x1B};
    t.text = Rgb{0xE8, 0xEA, 0xEE};
    t.dim = t.header_dim = Rgb{0x8A, 0x90, 0x9C};
    t.highlight = t.highlight_to = Rgb{0x2E, 0x7B, 0xE0};  // "Leonida blue"
    t.highlight_text = Rgb{0xFF, 0xFF, 0xFF};
    t.pill = t.pill_to = ClassicPill(t);
  }
  return t;
}

Theme DefaultTheme() { return PaletteTheme(Palette::Sunset); }

Rgb HeaderAt(const Theme& t, double frac) { return Lerp(t.header, t.header_to, frac); }
Rgb AccentAt(const Theme& t, double frac) { return Lerp(t.highlight, t.highlight_to, frac); }

double RelativeLuminance(Rgb c) {
  auto lin = [](uint8_t v) {
    const double s = v / 255.0;
    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * lin(c.r) + 0.7152 * lin(c.g) + 0.0722 * lin(c.b);
}

double ContrastRatio(Rgb a, Rgb b) {
  const double la = RelativeLuminance(a), lb = RelativeLuminance(b);
  return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

Theme ThemeFromConfig(const json::Object& obj, std::string* problems, Palette base) {
  Theme t = ApplyThemeConfig(PaletteTheme(base), obj, problems);
  if (base == Palette::Classic) t.pill = t.pill_to = ClassicPill(t);  // Classic's fill follows panel and accent
  return t;
}

Theme ApplyThemeConfig(Theme t, const json::Object& obj, std::string* problems) {
  bool accent_set = false;
  for (const json::Member& m : obj.members()) {
    const std::string& key = m.key;
    const json::Value& v = m.value;
    auto colour = [&](Rgb& dst) {
      const auto c = v.type == json::Type::String ? ParseColour(v.string) : std::nullopt;
      if (c) dst = *c; else Note(problems, key, "expected \"#RRGGBB\", kept the default");
    };
    auto integer = [&](int lo, int hi, auto&& set) {
      if (v.type == json::Type::Number && v.number >= lo && v.number <= hi) set(int(std::lround(v.number)));
      else Note(problems, key, ("expected a number from " + std::to_string(lo) + " to " + std::to_string(hi) + ", kept the default").c_str());
    };
    if (key == "menuTitle") {
      if (v.type == json::Type::String && !v.string.empty() && v.string.size() <= 64) t.title = v.string;
      else Note(problems, key, "expected a short string, kept the default");
    } else if (key == "menuHeaderColour") {  // the whole band: no gradient
      colour(t.header);
      t.header_to = t.header;
    } else if (key == "menuPanelColour") colour(t.panel);
    else if (key == "menuTextColour") colour(t.text);
    else if (key == "menuHighlightColour") {  // the whole accent: no gradient
      colour(t.highlight);
      t.highlight_to = t.highlight;
      accent_set = true;
    }
    else if (key == "menuOpacity") integer(0, 255, [&](int n) { t.panel_alpha = uint8_t(n); });
    else if (key == "menuMargin") integer(0, 400, [&](int n) { t.margin = n; });
    else if (key == "menuRows") integer(4, 32, [&](int n) { t.rows = n; });
    else if (key == "menuCorner") {
      if (v.type == json::Type::String && (v.string == "left" || v.string == "right")) t.right = v.string == "right";
      else Note(problems, key, "expected \"left\" or \"right\", kept the default");
    }
  }
  if (accent_set) t.pill = t.pill_to = ClassicPill(t);  // after the panel's key too
  return t;
}

ColourKeys ColourKeysFromConfig(const json::Object& obj) {
  ColourKeys k;
  for (const json::Member& m : obj.members()) {
    if (m.value.type != json::Type::String) continue;
    if (m.key == "menuHeaderColour") k.header = ParseColour(m.value.string);
    else if (m.key == "menuPanelColour") k.panel = ParseColour(m.value.string);
    else if (m.key == "menuTextColour") k.text = ParseColour(m.value.string);
    else if (m.key == "menuHighlightColour") k.highlight = ParseColour(m.value.string);
  }
  return k;
}

void ApplyColourKeys(Theme& t, const ColourKeys& k) {
  if (k.header) t.header = t.header_to = *k.header;
  if (k.panel) t.panel = *k.panel;
  if (k.text) t.text = *k.text;
  if (k.highlight) {
    t.highlight = t.highlight_to = *k.highlight;
    t.pill = t.pill_to = ClassicPill(t);
  }
}

void CopyColours(Theme& dst, const Theme& src) {
  dst.header = src.header;
  dst.header_to = src.header_to;
  dst.panel = src.panel;
  dst.text = src.text;
  dst.dim = src.dim;
  dst.header_dim = src.header_dim;
  dst.highlight = src.highlight;
  dst.highlight_to = src.highlight_to;
  dst.highlight_text = src.highlight_text;
  dst.pill = src.pill;
  dst.pill_to = src.pill_to;
}

Theme LerpColours(const Theme& a, const Theme& b, double f) {
  Theme t = a;
  t.header = Lerp(a.header, b.header, f);
  t.header_to = Lerp(a.header_to, b.header_to, f);
  t.panel = Lerp(a.panel, b.panel, f);
  t.text = Lerp(a.text, b.text, f);
  t.dim = Lerp(a.dim, b.dim, f);
  t.header_dim = Lerp(a.header_dim, b.header_dim, f);
  t.highlight = Lerp(a.highlight, b.highlight, f);
  t.highlight_to = Lerp(a.highlight_to, b.highlight_to, f);
  t.highlight_text = Lerp(a.highlight_text, b.highlight_text, f);
  t.pill = Lerp(a.pill, b.pill, f);
  t.pill_to = Lerp(a.pill_to, b.pill_to, f);
  return t;
}

Rgb FooterHintColour(const Theme& t) { return Lerp(t.dim, t.panel, 0.10); }

Theme ParseTheme(std::string_view text, std::string* problems, Palette base) {
  json::ParseError err;
  const auto obj = json::ParseObject(text, &err);
  if (!obj) {
    if (problems) *problems += "menu theme: config.json is not valid JSON (" + err.Text() + "): default theme\n";
    return PaletteTheme(base);
  }
  return ThemeFromConfig(*obj, problems, base);
}

Theme LoadTheme(const std::filesystem::path& file, std::string* problems, Palette base) {
  bool missing = false;
  std::string why;
  const auto text = ReadSmallFile(file, kConfigFileMax, &missing, &why);
  if (!text) {
    if (!missing && problems) *problems += "menu theme: config.json " + why + ": default theme\n";
    return PaletteTheme(base);
  }
  return ParseTheme(*text, problems, base);
}

double ScaleForClient(int client_h) { return std::clamp(client_h / 1080.0, 0.6, 3.0); }

Metrics ComputeMetrics(const Theme& t, double scale, size_t visible_items) {
  Metrics m;
  m.scale = scale;
  auto px = [&](double v) { return std::max(1, int(std::lround(v * scale))); };
  m.panel_w = px(440);
  m.shadow = px(16);
  m.radius = px(12);
  m.header_h = px(64);
  m.row_h = px(34);
  m.desc_h = px(96);   // four lines of the description font, and its padding
  m.footer_h = px(54);  // the hints' line (30) and the version label's (24, with the border ring's room below it)
  m.pad = px(24);
  m.inset = px(8);
  m.font_px = px(17);
  m.title_px = px(24);
  m.small_px = px(13);
  m.desc_px = px(15);
  m.rows = int(std::clamp<size_t>(visible_items, 1, size_t(t.rows)));
  m.rows_y = m.header_h + px(6);
  m.desc_y = m.rows_y + m.rows * m.row_h + px(6);
  m.footer_y = m.desc_y + m.desc_h;
  m.version_y = m.footer_y + px(30);
  m.panel_h = m.footer_y + m.footer_h;
  m.version_h = m.panel_h - m.version_y;
  m.width = m.panel_w + 2 * m.shadow;
  m.height = m.panel_h + 2 * m.shadow;
  return m;
}

Point PanelOrigin(const Theme& t, const Metrics& m, int client_w, int client_h) {
  const int margin = int(std::lround(t.margin * m.scale));
  Point p;  // the visible panel's corner first, as before the shadow, then the buffer's
  p.x = t.right ? std::max(0, client_w - m.panel_w - margin) : margin;
  p.y = std::min(margin, std::max(0, client_h - m.panel_h));
  p.x -= m.shadow;
  p.y -= m.shadow;
  return p;
}

RowSplit SplitRow(int inner_w, int gap, int label_w, int value_w) {
  RowSplit s;
  inner_w = std::max(0, inner_w);
  if (value_w <= 0) {
    s.label_w = inner_w;
    return s;
  }
  const int room = std::max(0, inner_w - std::max(0, gap));
  const int cap = room * 55 / 100;
  s.value_w = std::min(value_w, std::max(cap, room - std::max(0, label_w)));
  s.label_w = room - s.value_w;
  return s;
}

}  // namespace leonida
