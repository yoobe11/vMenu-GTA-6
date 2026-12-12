// SPDX-License-Identifier: GPL-3.0-or-later
#include "render.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <span>
#include <string>
#include <string_view>

#include "build_info.h"
#include "registry.h"

namespace leonida {

namespace {

constexpr double kSlideMs = 120;  // the highlight's slide to a new row
constexpr double kFadeMs = 120;   // the open-fade
constexpr uint64_t kFrameMs = 16; // a motion starts at most one frame before the render that first sees it

COLORREF Col(Rgb c) { return RGB(c.r, c.g, c.b); }

// a at t = 0, b at t = 1 (theme.h's Lerp).
Rgb Mix(Rgb a, Rgb b, double t) { return Lerp(a, b, t); }

uint32_t Packed(Rgb c) { return (uint32_t{c.r} << 16) | (uint32_t{c.g} << 8) | c.b; }

double Clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

// Everything of a theme that the drawing uses.
bool SameLook(const Theme& a, const Theme& b) {
  return a.title == b.title && a.header == b.header && a.header_to == b.header_to && a.panel == b.panel &&
         a.text == b.text && a.dim == b.dim && a.header_dim == b.header_dim && a.highlight == b.highlight &&
         a.highlight_to == b.highlight_to && a.highlight_text == b.highlight_text && a.pill == b.pill &&
         a.pill_to == b.pill_to && a.panel_alpha == b.panel_alpha && a.rows == b.rows;
}
double EaseOut(double p) { return 1 - (1 - p) * (1 - p) * (1 - p); }

std::wstring Wide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  if (n <= 0) return std::wstring(s.begin(), s.end());
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return w;
}

// Wide into a buffer that keeps its room between frames (no allocation once it has grown). `append`: after what
// is there.
void WideInto(const std::string& s, std::wstring& out, bool append = false) {
  if (!append) out.clear();
  if (s.empty()) return;
  const size_t at = out.size();
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  if (n <= 0) {
    out.append(s.begin(), s.end());
    return;
  }
  out.resize(at + size_t(n));
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), out.data() + at, n);
}

// The English text, or its translation when a language file has one.
std::string Tr(const Language* lang, const std::string& s) { return lang ? std::string(lang->Text(s)) : s; }

std::string RowLabel(const Item& it, const Language* lang) { return lang ? lang->Label(it.label) : it.label; }

bool EndsWith(std::string_view s, std::string_view tail) {
  return !tail.empty() && s.size() > tail.size() && s.substr(s.size() - tail.size()) == tail;
}

// A disabled row's label without the port's "not available" reason (features::kUnavailableSuffix, kPs5OnlySuffix),
// English or translated: the row shows an "n/a" tag instead and the description box the whole label. Any other
// bracketed part (a unit: "Blend time (s)") stays.
std::string ShortLabel(const Item& it, const Language* lang) {
  for (const std::string_view sfx : {features::kUnavailableSuffix, features::kPs5OnlySuffix}) {
    if (!EndsWith(it.label, sfx)) continue;
    const std::string head = it.label.substr(0, it.label.size() - sfx.size());
    if (!lang) return head;
    const std::string full = lang->Label(it.label);
    for (const std::string_view t : {lang->Text(sfx), sfx})
      if (EndsWith(full, t)) return full.substr(0, full.size() - t.size());
    return lang->Label(head);
  }
  return RowLabel(it, lang);
}

std::string Number(const Item& it, double v) {
  char buf[48];
  if (it.integer) std::snprintf(buf, sizeof buf, "%d", int(std::lround(v)));
  else std::snprintf(buf, sizeof buf, "%.2f", v);
  return buf;
}

std::string ItemText(const Item& it, const Language* lang) { return it.text ? Tr(lang, it.text()) : std::string(); }

// The description box: the row's whole label and its whole value or state.
std::string Describe(const Item& it, const Language* lang) {
  std::string s = RowLabel(it, lang);
  if (it.disabled) return s;
  std::string v;
  switch (it.kind) {
    case ItemKind::Toggle: v = Tr(lang, it.on ? "On" : "Off"); break;
    case ItemKind::Slider: v = Number(it, it.value); break;
    case ItemKind::List:
      if (it.index < it.options.size())
        v = Tr(lang, it.options[it.index]) + "  (" + std::to_string(it.index + 1) + " / " +
            std::to_string(it.options.size()) + ")";
      break;
    case ItemKind::Info:
    case ItemKind::Action: v = ItemText(it, lang); break;
    default: break;
  }
  return v.empty() ? s : s + ": " + v;
}

int TextWidth(HDC dc, const std::wstring& w) {
  SIZE sz{};
  if (w.empty() || !GetTextExtentPoint32W(dc, w.c_str(), int(w.size()), &sz)) return 0;
  return int(sz.cx);
}

void DrawLine(HDC dc, const std::wstring& w, RECT r, UINT align) {
  if (w.empty() || r.right <= r.left) return;
  DrawTextW(dc, w.c_str(), int(w.size()), &r, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
}

// Signed distance from (px, py) to a rounded rectangle (negative inside).
double SdRound(double px, double py, double x0, double y0, double x1, double y1, double r) {
  const double hw = (x1 - x0) / 2, hh = (y1 - y0) / 2;
  r = std::clamp(r, 0.0, std::min(hw, hh));
  const double qx = std::abs(px - (x0 + x1) / 2) - (hw - r);
  const double qy = std::abs(py - (y0 + y1) / 2) - (hh - r);
  const double ox = std::max(qx, 0.0), oy = std::max(qy, 0.0);
  return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0) - r;
}

// The straight (not premultiplied) colour pixels while the shapes are drawn; coordinates are the panel's.
struct Canvas {
  uint32_t* px = nullptr;
  int w = 0, h = 0;
  double ox = 0, oy = 0;  // the panel's top-left in the buffer

  void Blend(int x, int y, Rgb c, double a) {
    if (a <= 0 || x < 0 || y < 0 || x >= w || y >= h) return;
    a = std::min(a, 1.0);
    uint32_t& p = px[size_t(y) * size_t(w) + size_t(x)];
    auto ch = [&](unsigned shift, uint8_t to) {
      const double from = double((p >> shift) & 0xFFu);
      return uint32_t(std::lround(from + (double(to) - from) * a)) << shift;
    };
    p = ch(16, c.r) | ch(8, c.g) | ch(0, c.b);
  }
  // An anti-aliased rounded rectangle.
  void Round(double x0, double y0, double x1, double y1, double r, Rgb c, double opacity = 1) {
    RoundGradient(x0, y0, x1, y1, r, c, c, x0, x1, opacity);
  }
  // The same, filled with a left-to-right gradient: colour a at panel x gx0, b at gx1 (clamped outside them).
  void RoundGradient(double x0, double y0, double x1, double y1, double r, Rgb a, Rgb b, double gx0, double gx1,
                     double opacity = 1) {
    if (x1 <= x0 || y1 <= y0 || opacity <= 0) return;
    x0 += ox, x1 += ox, y0 += oy, y1 += oy, gx0 += ox, gx1 += ox;
    const int ix0 = std::max(0, int(std::floor(x0))), ix1 = std::min(w, int(std::ceil(x1)));
    const int iy0 = std::max(0, int(std::floor(y0))), iy1 = std::min(h, int(std::ceil(y1)));
    const bool flat = a == b || gx1 <= gx0;
    for (int x = ix0; x < ix1; ++x) {
      const Rgb c = flat ? a : Lerp(a, b, (x + 0.5 - gx0) / (gx1 - gx0));
      for (int y = iy0; y < iy1; ++y) {
        const double cov = Clamp01(0.5 - SdRound(x + 0.5, y + 0.5, x0, y0, x1, y1, r));
        Blend(x, y, c, cov * opacity);
      }
    }
  }
  void Circle(double cx, double cy, double r, Rgb c, double opacity = 1) {
    Round(cx - r, cy - r, cx + r, cy + r, r, c, opacity);
  }
  // A chevron centred at (cx, cy), pointing right (dir 1) or left (dir -1): two strokes with round ends, as one
  // shape (their joint is not blended twice).
  void Chevron(double cx, double cy, double half_h, double half_w, double stroke, int dir, Rgb c) {
    cx += ox, cy += oy;
    const double tip = cx + dir * half_w, back = cx - dir * half_w;
    const double pad = stroke + 1;
    const int ix0 = std::max(0, int(std::floor(cx - half_w - pad))), ix1 = std::min(w, int(std::ceil(cx + half_w + pad)));
    const int iy0 = std::max(0, int(std::floor(cy - half_h - pad))), iy1 = std::min(h, int(std::ceil(cy + half_h + pad)));
    auto seg = [](double qx, double qy, double ax, double ay, double bx, double by) {
      const double vx = bx - ax, vy = by - ay;
      const double t = Clamp01(((qx - ax) * vx + (qy - ay) * vy) / (vx * vx + vy * vy));
      const double dx = qx - ax - vx * t, dy = qy - ay - vy * t;
      return std::sqrt(dx * dx + dy * dy);
    };
    for (int y = iy0; y < iy1; ++y)
      for (int x = ix0; x < ix1; ++x) {
        const double qx = x + 0.5, qy = y + 0.5;
        const double d = std::min(seg(qx, qy, back, cy - half_h, tip, cy), seg(qx, qy, tip, cy, back, cy + half_h));
        Blend(x, y, c, Clamp01(0.5 - (d - stroke / 2)));
      }
  }
};

HFONT MakeFont(int px, int weight) {
  return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                     CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

// The breadcrumb: "Yoobe Menu > Player Model Menu > Soft swap" (with U+203A), eliding middle parts
// ("Yoobe Menu > ... > Soft swap") while it is wider than max_w. Past that DrawText ellipsizes its end.
std::wstring Breadcrumb(HDC dc, const std::vector<std::wstring>& parts, int max_w) {
  static const std::wstring sep = L"  \u203A  ";
  auto join = [&](size_t keep_last) {  // the first part, then the last keep_last parts
    std::wstring s = parts[0];
    if (keep_last + 1 < parts.size()) s += sep + L"\u2026";
    for (size_t i = parts.size() - keep_last; i < parts.size(); ++i) s += sep + parts[i];
    return s;
  };
  if (parts.empty()) return {};
  std::wstring s = join(parts.size() - 1);
  for (size_t keep = parts.size() - 1; keep > 1 && TextWidth(dc, s) > max_w;) s = join(--keep);
  return s;
}

// What a row draws on its right side.
enum class ValueKind { None, Text, Switch, Slider, Tag, List, Chevron };

}  // namespace

struct MenuRenderer::RowPlan {
  const Item* it = nullptr;
  int y = 0;  // panel y of the row's top
  bool sel = false;
  std::wstring label;
  HFONT label_font = nullptr;
  Rgb label_col;
  RECT label_rc{};
  ValueKind vk = ValueKind::None;
  std::wstring vtext;  // Text: the value; Slider: the number; Tag: the tag
  HFONT vfont = nullptr;
  Rgb vcol;
  int vx0 = 0, vx1 = 0;  // the value's share (panel x)
  int num_w = 0;         // Slider: the number column
  bool track = false;    // Slider: room for the track
  bool dyn = false;      // Info / Action with a text(): `raw` is what it read
  std::string raw;
};

MenuRenderer::MenuRenderer() { dc_ = CreateCompatibleDC(nullptr); }

MenuRenderer::~MenuRenderer() {
  Release();
  if (dc_) DeleteDC(static_cast<HDC>(dc_));
}

void MenuRenderer::ReleaseFonts() {
  for (void** f : {&font_, &bold_font_, &title_font_, &small_font_, &desc_font_}) {
    if (*f) DeleteObject(static_cast<HGDIOBJ>(*f));
    *f = nullptr;
  }
  font_scale_ = 0;
}

void MenuRenderer::Release() {
  HDC dc = static_cast<HDC>(dc_);
  if (dc && old_bmp_) SelectObject(dc, static_cast<HGDIOBJ>(old_bmp_));
  old_bmp_ = nullptr;
  if (dib_) DeleteObject(static_cast<HGDIOBJ>(dib_));
  dib_ = nullptr;
  bits_ = nullptr;
  w_ = h_ = 0;
  ReleaseFonts();
}

bool MenuRenderer::EnsureBuffer(int w, int h) {
  HDC dc = static_cast<HDC>(dc_);
  if (!dc || w <= 0 || h <= 0) return false;
  if (dib_ && w == w_ && h == h_) return true;
  if (old_bmp_) SelectObject(dc, static_cast<HGDIOBJ>(old_bmp_));
  old_bmp_ = nullptr;
  if (dib_) DeleteObject(static_cast<HGDIOBJ>(dib_));
  dib_ = nullptr;
  bits_ = nullptr;
  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  bmi.bmiHeader.biWidth = w;
  bmi.bmiHeader.biHeight = -h;  // top-down
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!bmp || !bits) {
    if (bmp) DeleteObject(bmp);
    w_ = h_ = 0;
    return false;
  }
  old_bmp_ = SelectObject(dc, bmp);
  dib_ = bmp;
  bits_ = static_cast<uint32_t*>(bits);
  w_ = w;
  h_ = h;
  mask_.assign(size_t(w) * size_t(h), 0);
  content_.assign(size_t(w) * size_t(h), 0);
  guard_.assign(size_t(w) * size_t(h), 0);
  pre_bits_.assign(size_t(w) * size_t(h), 0);
  pre_mask_.assign(size_t(w) * size_t(h), 0);
  // The effects' buffers: made again at the next frame with effects (none while they are off).
  std::vector<uint32_t>().swap(shapes_);
  std::vector<uint8_t>().swap(halo_);
  std::vector<uint8_t>().swap(dist_);
  std::vector<float>().swap(bolt_core_);
  std::vector<float>().swap(bolt_glow_);
  bolt_touched_.clear();
  bolt_px_.clear();
  near_px_.clear();
  std::fill(std::begin(strike_key_), std::end(strike_key_), -1.0);
  for (auto* v : {&cloud_cx_, &cloud_cx2_, &cloud_wx_, &cloud_wx2_}) v->assign(size_t(w), 0);
  for (auto* v : {&cloud_cy_, &cloud_cy2_, &cloud_wy_, &cloud_wy2_}) v->assign(size_t(h), 0);
  fx_cached_ = false;
  return true;
}

bool MenuRenderer::EnsureFonts(const Metrics& m) {
  if (font_ && bold_font_ && title_font_ && small_font_ && desc_font_ && m.scale == font_scale_) return true;
  ReleaseFonts();
  font_ = MakeFont(m.font_px, FW_NORMAL);
  bold_font_ = MakeFont(m.font_px, FW_SEMIBOLD);
  title_font_ = MakeFont(m.title_px, FW_SEMIBOLD);
  small_font_ = MakeFont(m.small_px, FW_NORMAL);
  desc_font_ = MakeFont(m.desc_px, FW_NORMAL);
  font_scale_ = m.scale;
  return font_ && bold_font_ && title_font_ && small_font_ && desc_font_;
}

void MenuRenderer::StartFade(uint64_t now_ms) {
  fx_cached_ = false;  // hidden -> shown: whatever changed meanwhile is drawn
  fading_ = true;
  fade_start_ = now_ms;
}

double MenuRenderer::HighlightY(int page, size_t depth, double scale, double target, std::optional<uint64_t> now) {
  const bool snap = !now || !hl_valid_ || page != hl_page_ || depth != hl_depth_ || scale != hl_scale_;
  hl_valid_ = true;
  hl_page_ = page;
  hl_depth_ = depth;
  hl_scale_ = scale;
  if (snap) {
    hl_from_ = hl_to_ = target;
    hl_start_ = now.value_or(0);
    return target;
  }
  auto at = [&](uint64_t t) {
    const double p = t <= hl_start_ ? 0.0 : Clamp01(double(t - hl_start_) / kSlideMs);
    return hl_from_ + (hl_to_ - hl_from_) * EaseOut(p);
  };
  if (target != hl_to_) {
    // The slide starts at the last frame (at most one frame back), so the render that first sees the move
    // already shows motion; it starts from wherever the highlight was then.
    const uint64_t prev = last_ms_ && *last_ms_ <= *now ? *last_ms_ : *now;
    const uint64_t start = *now - std::min<uint64_t>(*now - prev, kFrameMs);
    hl_from_ = at(start);
    hl_to_ = target;
    hl_start_ = start;
  }
  const double y = at(*now);
  if (*now - hl_start_ >= uint64_t(kSlideMs)) hl_from_ = hl_to_;  // settled
  return y;
}

bool MenuRenderer::Render(Menu& menu, const Theme& theme, double scale, const Language* lang,
                          std::optional<uint64_t> now_ms, const MenuEffects* fx) {
  if (menu.PageCount() == 0) return false;
  const Page& page = menu.Current();
  const Metrics m = ComputeMetrics(theme, scale, page.items.size());
  if (!EnsureBuffer(m.width, m.height) || !EnsureFonts(m)) return false;
  m_ = m;

  // ---- only the effects move: start from the last full render's pixels before its effects ----
  const bool want_fx = fx && fx->any();
  const bool same_frame = fx_cached_ && fx_key_.menu == &menu && fx_key_.revision == menu.revision() &&
                          fx_key_.page == menu.CurrentPage() && fx_key_.depth == menu.Depth() &&
                          fx_key_.scale == scale && fx_key_.lang == lang && SameLook(fx_theme_, theme);
  // The rows' texts (text() lambdas, some of which ask the game for a read) are read on every frame, as a full
  // render reads them: one that changed draws the frame in full.
  bool texts_same = true;
  if (want_fx && same_frame) {
    for (size_t i = 0; i < fx_rows_; ++i) {
      const RowPlan& r = rows_[i];
      if (r.dyn && r.it->text && r.it->text() != r.raw) texts_same = false;
    }
  }
  if (want_fx && same_frame && texts_same) {
    std::memcpy(bits_, pre_bits_.data(), pre_bits_.size() * sizeof(uint32_t));
    std::memcpy(mask_.data(), pre_mask_.data(), pre_mask_.size());
    ApplyEffects(theme, *fx, fx_key_.pill_y, false);
    effects_only_ = true;
    Finish(now_ms, false);
    return true;
  }
  effects_only_ = false;
  fx_cached_ = false;

  const Window win = menu.Visible(size_t(m.rows));
  HDC dc = static_cast<HDC>(dc_);
  HFONT font = static_cast<HFONT>(font_), bold = static_cast<HFONT>(bold_font_);
  HFONT title_font = static_cast<HFONT>(title_font_), small_f = static_cast<HFONT>(small_font_);
  HFONT desc_font = static_cast<HFONT>(desc_font_);
  const double s = m.scale;
  auto px = [&](double v) { return std::max(1, int(std::lround(v * s))); };
  const int pw = m.panel_w, ph = m.panel_h;
  const int inner_w = pw - 2 * m.pad;
  const Rgb accent = theme.highlight, accent_to = theme.highlight_to;
  // The selected row's fill (theme.h): a gradient across the panel like the header band's.
  const Rgb pill = theme.pill, pill_to = theme.pill_to;
  auto pill_at = [&](double x) { return Mix(pill, pill_to, x / pw); };
  const Rgb faint = Mix(theme.panel, theme.dim, 0.22);

  // ---- layout (measures only; nothing is drawn yet) ----
  HGDIOBJ old_font = SelectObject(dc, font);
  if (rows_.size() < win.count) rows_.resize(win.count);
  const std::span<RowPlan> rows(rows_.data(), win.count);
  const int sw_w = px(34), sw_h = px(18), track_w = px(76), vgap = px(8);
  const int chev_w = px(7), chev_gap = px(8);  // a chevron's box, and its gap to a list's value
  const double chev_hh = 4.5 * s, chev_hw = 2.25 * s, chev_stroke = std::max(1.2, 1.7 * s);
  for (size_t i = 0; i < win.count; ++i) {
    const size_t idx = win.first + i;
    const Item& it = page.items[idx];
    RowPlan& r = rows[i];
    {  // a fresh plan that keeps its strings' room
      std::wstring label = std::move(r.label), vtext = std::move(r.vtext);
      std::string raw = std::move(r.raw);
      r = RowPlan{};
      r.label = std::move(label);
      r.vtext = std::move(vtext);
      r.vtext.clear();
      r.raw = std::move(raw);
      r.raw.clear();
    }
    r.it = &it;
    r.y = m.rows_y + int(i) * m.row_h;
    r.sel = idx == page.cursor;
    WideInto(it.disabled ? ShortLabel(it, lang) : RowLabel(it, lang), r.label);
    r.label_font = r.sel ? bold : font;
    r.label_col = it.disabled ? (r.sel ? Mix(theme.dim, theme.text, 0.45) : theme.dim)
                              : (r.sel ? theme.highlight_text : theme.text);
    const Rgb on_sel = theme.highlight_text;
    int need = 0;
    r.vfont = font;
    if (it.disabled) {
      r.vk = ValueKind::Tag;
      WideInto(Tr(lang, "n/a"), r.vtext);
      r.vfont = small_f;
      SelectObject(dc, small_f);
      need = TextWidth(dc, r.vtext) + px(14);
      r.vcol = theme.dim;
    } else {
      SelectObject(dc, font);
      switch (it.kind) {
        case ItemKind::Toggle:
          r.vk = ValueKind::Switch;
          need = sw_w;
          break;
        case ItemKind::Slider: {
          r.vk = ValueKind::Slider;
          WideInto(Number(it, it.value), r.vtext);
          r.num_w = TextWidth(dc, r.vtext);
          for (const double v : {it.min, it.max}) {
            WideInto(Number(it, v), wtmp_);
            r.num_w = std::max(r.num_w, TextWidth(dc, wtmp_));
          }
          need = track_w + vgap + r.num_w;
          r.vcol = r.sel ? on_sel : theme.text;
          break;
        }
        case ItemKind::List:  // "< value >", the arrows drawn as chevrons
          if (it.index < it.options.size()) {
            r.vk = ValueKind::List;
            WideInto(Tr(lang, it.options[it.index]), r.vtext);
            r.vcol = r.sel ? on_sel : theme.text;
            need = TextWidth(dc, r.vtext) + 2 * (chev_w + chev_gap);
          }
          break;
        case ItemKind::Submenu:
          r.vk = ValueKind::Chevron;
          r.vcol = r.sel ? on_sel : theme.dim;
          need = chev_w;
          break;
        case ItemKind::Info:
        case ItemKind::Action:
          r.dyn = bool(it.text);
          if (r.dyn) {  // the text as read, kept: an effects-only frame reads it again and compares
            r.raw = it.text();
            WideInto(Tr(lang, r.raw), r.vtext);
          }
          if (!r.vtext.empty()) r.vk = ValueKind::Text;
          r.vcol = r.sel ? on_sel : theme.dim;
          break;
        default: break;
      }
      if (r.vk == ValueKind::Text) need = TextWidth(dc, r.vtext);
    }
    SelectObject(dc, r.label_font);
    const RowSplit split = SplitRow(inner_w, r.vk == ValueKind::None ? 0 : px(16), TextWidth(dc, r.label), need);
    r.label_rc = {m.pad, r.y, m.pad + split.label_w, r.y + m.row_h};
    r.vx1 = pw - m.pad;
    r.vx0 = r.vx1 - split.value_w;
    if (r.vk == ValueKind::Slider) {  // the number first; the track only where it still fits
      r.num_w = std::min(r.num_w, split.value_w);
      r.track = split.value_w - r.num_w - vgap >= px(24);
    }
  }

  // ---- shapes: the panel, its shadow and the alpha mask ----
  Canvas c{bits_, m.width, m.height, double(m.shadow), double(m.shadow)};
  {
    const double A = theme.panel_alpha / 255.0;
    const double shadow_peak = 0.5 * A, blur = 0.9 * m.shadow, drop = std::max(1.0, 3 * s);
    const double x0 = m.shadow, y0 = m.shadow, x1 = x0 + pw, y1 = y0 + ph, rad = m.radius;
    // The header band's colour for each buffer column: its gradient runs across the panel's width.
    header_px_.resize(size_t(m.width));
    for (int x = 0; x < m.width; ++x) header_px_[size_t(x)] = Packed(HeaderAt(theme, (x + 0.5 - x0) / pw));
    const uint32_t body = Packed(theme.panel);
    for (int y = 0; y < m.height; ++y) {
      const double cy = y + 0.5;
      const bool in_header = cy - y0 < m.header_h;
      const bool inner_row = cy > y0 + rad + 1 && cy < y1 - rad - 1;
      for (int x = 0; x < m.width; ++x) {
        const size_t i = size_t(y) * size_t(m.width) + size_t(x);
        const uint32_t fill = in_header ? header_px_[size_t(x)] : body;
        const double cx = x + 0.5;
        if (inner_row && cx > x0 + 1 && cx < x1 - 1) {  // well inside: the panel as it is
          bits_[i] = fill;
          mask_[i] = theme.panel_alpha;
          continue;
        }
        const double cov = Clamp01(0.5 - SdRound(cx, cy, x0, y0, x1, y1, rad));
        double sh = 0;
        if (cov < 1) {
          const double t = Clamp01(SdRound(cx, cy - drop, x0, y0, x1, y1, rad) / blur);
          sh = shadow_peak * (1 - t) * (1 - t);
        }
        const double a = cov * A + (1 - cov) * sh;  // the panel over its (black) shadow
        const double k = a > 0 ? cov * A / a : 0;     // the straight colour: the panel's share of it
        const uint32_t r = uint32_t(std::lround(((fill >> 16) & 0xFF) * k));
        const uint32_t g = uint32_t(std::lround(((fill >> 8) & 0xFF) * k));
        const uint32_t b = uint32_t(std::lround((fill & 0xFF) * k));
        bits_[i] = (r << 16) | (g << 8) | b;
        mask_[i] = uint8_t(std::lround(a * 255));
      }
    }
  }

  // The header's accent line. A sunset (gradient) accent runs in full across; a flat one (Classic, a user's colour)
  // is full on the left third, then fades towards the right, as in the menu-look design.
  {
    const int y0 = m.header_h - px(2);
    const double solid = accent == accent_to ? pw / 3.0 : double(pw);
    for (int y = y0; y < m.header_h; ++y)
      for (int x = 0; x < pw; ++x)
        c.Blend(x + m.shadow, y + m.shadow, AccentAt(theme, (x + 0.5) / pw),
                x < solid ? 1.0 : 1.0 - 0.85 * (x - solid) / (pw - solid));
  }

  // The selected row's pill, sliding between rows when given a time.
  hl_top_ = -1;
  double pill_y = -1;  // panel y of the highlight's row slot, for the night glow
  bool moving = false;
  if (win.count > 0) {
    const double target = m.rows_y + double(page.cursor - win.first) * m.row_h;
    const double y = HighlightY(menu.CurrentPage(), menu.Depth(), scale, target, now_ms);
    moving = hl_from_ != hl_to_;
    hl_top_ = int(std::lround(y)) + m.shadow;
    pill_y = y;
    const double gap = 2 * s;
    c.RoundGradient(m.inset, y + gap, pw - m.inset, y + m.row_h - gap, 8 * s, pill, pill_to, 0, pw);
    c.Round(m.inset + 5 * s, y + 9 * s, m.inset + 8 * s, y + m.row_h - 9 * s, 1.5 * s, accent);
  } else {
    hl_valid_ = false;
  }

  // Switches, slider bars, tags.
  for (const RowPlan& r : rows) {
    const double cy = r.y + m.row_h / 2.0;
    const Rgb under = r.sel ? pill_at((r.vx0 + r.vx1) / 2.0) : theme.panel;
    switch (r.vk) {
      case ValueKind::Switch: {
        const bool on = r.it->on;
        const double x1 = r.vx1, x0 = x1 - sw_w, hh = sw_h / 2.0;
        if (on) c.RoundGradient(x0, cy - hh, x1, cy + hh, hh, accent, accent_to, x0, x1);
        else c.Round(x0, cy - hh, x1, cy + hh, hh, Mix(under, theme.dim, 0.45));
        const double kr = hh - 2.5 * s;
        c.Circle(on ? x1 - hh : x0 + hh, cy, kr, on ? theme.highlight_text : Mix(theme.dim, theme.text, 0.55));
        break;
      }
      case ValueKind::Slider: {
        if (!r.track) break;
        const Item& it = *r.it;
        const double lo = std::min(it.min, it.max), hi = std::max(it.min, it.max);
        const double frac = hi > lo ? Clamp01((it.value - lo) / (hi - lo)) : 0.0;
        const double tx1 = r.vx1 - r.num_w - vgap, tx0 = std::max(double(r.vx0), tx1 - track_w);
        const double th = std::max(2.0, 4 * s), kr = 6 * s;
        c.Round(tx0, cy - th / 2, tx1, cy + th / 2, th / 2, Mix(under, theme.dim, 0.35));
        const double kx = tx0 + kr + (tx1 - tx0 - 2 * kr) * frac;
        c.RoundGradient(tx0, cy - th / 2, kx, cy + th / 2, th / 2, accent, accent_to, tx0, tx1);
        c.Circle(kx, cy, kr, theme.highlight_text);
        break;
      }
      case ValueKind::List: {
        const Rgb arrows = r.sel ? theme.highlight_text : theme.dim;
        c.Chevron(r.vx0 + chev_w / 2.0, cy, chev_hh, chev_hw, chev_stroke, -1, arrows);
        c.Chevron(r.vx1 - chev_w / 2.0, cy, chev_hh, chev_hw, chev_stroke, 1, arrows);
        break;
      }
      case ValueKind::Chevron:
        c.Chevron(r.vx1 - chev_w / 2.0, cy, chev_hh, chev_hw, chev_stroke, 1, r.vcol);
        break;
      case ValueKind::Tag: {
        const double th = m.small_px + 6 * s;
        c.Round(r.vx0, cy - th / 2, r.vx1, cy + th / 2, th / 2, Mix(under, theme.dim, 0.22));
        break;
      }
      default: break;
    }
  }

  // The scrollbar, when the page has more rows than fit.
  if (page.items.size() > size_t(m.rows)) {
    const double x1 = pw - 3 * s, x0 = x1 - 3 * s;
    const double top = m.rows_y + 2 * s, bottom = m.rows_y + m.rows * m.row_h - 2 * s, area = bottom - top;
    const double n = double(page.items.size()), shown = double(m.rows);
    const double thumb = std::max(double(m.row_h), area * shown / n);
    const double t0 = top + (area - thumb) * double(win.first) / (n - shown);
    c.Round(x0, top, x1, bottom, 1.5 * s, faint, 0.6);
    c.Round(x0, t0, x1, t0 + thumb, 1.5 * s, theme.dim, 0.85);
  }

  // The description box's divider.
  c.Round(m.pad, m.desc_y, pw - m.pad, m.desc_y + std::max(1.0, s), 0, faint);

  // ---- text (GDI), over the shapes ----
  // With effects, the frame before its text: what GDI changes after this is text (the effects' halo round it).
  if (want_fx) {
    const size_t n = size_t(w_) * size_t(h_);
    if (shapes_.size() != n) {
      shapes_.assign(n, 0);
      halo_.assign(n, 255);
      dist_.assign(n, 255);
    }
    std::memcpy(shapes_.data(), bits_, n * sizeof(uint32_t));
  }
  SetBkMode(dc, TRANSPARENT);
  auto at = [&](int x0, int y0, int x1, int y1) { return RECT{x0 + m.shadow, y0 + m.shadow, x1 + m.shadow, y1 + m.shadow}; };

  // Header: the title, and under it the path to this page.
  const std::wstring title = Wide(menu.Depth() == 0 ? theme.title : Tr(lang, page.title));
  SelectObject(dc, title_font);
  SetTextColor(dc, Col(theme.highlight_text));
  if (menu.Depth() == 0) {
    DrawLine(dc, title, at(m.pad, 0, pw - m.pad, m.header_h - px(2)), DT_LEFT);
  } else {
    DrawLine(dc, title, at(m.pad, px(7), pw - m.pad, px(39)), DT_LEFT);
    std::vector<std::wstring> parts;
    const std::vector<int>& path = menu.PagePath();
    for (size_t i = 0; i < path.size(); ++i)
      parts.push_back(Wide(i == 0 ? theme.title : Tr(lang, menu.GetPage(path[i]).title)));
    SelectObject(dc, small_f);
    SetTextColor(dc, Col(theme.header_dim));
    DrawLine(dc, Breadcrumb(dc, parts, inner_w), at(m.pad, px(38), pw - m.pad, m.header_h - px(6)), DT_LEFT);
  }

  // Rows.
  if (win.count == 0) {
    SelectObject(dc, font);
    SetTextColor(dc, Col(theme.dim));
    DrawLine(dc, Wide(Tr(lang, "Coming soon")), at(m.pad, m.rows_y, pw - m.pad, m.rows_y + m.row_h), DT_LEFT);
  }
  for (const RowPlan& r : rows) {
    SelectObject(dc, r.label_font);
    SetTextColor(dc, Col(r.label_col));
    DrawLine(dc, r.label, at(r.label_rc.left, r.label_rc.top, r.label_rc.right, r.label_rc.bottom), DT_LEFT);
    if (r.vk == ValueKind::Text || r.vk == ValueKind::Slider || r.vk == ValueKind::Tag || r.vk == ValueKind::List) {
      SelectObject(dc, r.vfont);
      SetTextColor(dc, Col(r.vcol));
      if (r.vk == ValueKind::Tag) {
        DrawLine(dc, r.vtext, at(r.vx0, r.y, r.vx1, r.y + m.row_h), DT_CENTER);
      } else if (r.vk == ValueKind::List) {
        DrawLine(dc, r.vtext, at(r.vx0 + chev_w + chev_gap, r.y, r.vx1 - chev_w - chev_gap, r.y + m.row_h), DT_CENTER);
      } else if (r.vk == ValueKind::Slider) {
        DrawLine(dc, r.vtext, at(r.vx1 - r.num_w, r.y, r.vx1, r.y + m.row_h), DT_RIGHT);
      } else {
        DrawLine(dc, r.vtext, at(r.vx0, r.y, r.vx1, r.y + m.row_h), DT_RIGHT);
      }
    }
  }

  // The description box: the selected row in full, word-wrapped in up to 4 lines. Measured (DT_CALCRECT): too
  // long for the box's font, it takes the next smaller one; too long for that too, it is cut with an ellipsis.
  if (const Item* cur = menu.CursorItem()) {
    std::wstring& d = desc_;
    WideInto(Describe(*cur, lang), d);
    const RECT box = at(m.pad, m.desc_y + px(8), pw - m.pad, m.desc_y + m.desc_h - px(6));
    constexpr UINT kFlags = DT_LEFT | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX;
    auto fits = [&](const std::wstring& t) {
      RECT q = box;
      q.bottom = q.top + 1'000'000;
      DrawTextW(dc, t.c_str(), int(t.size()), &q, kFlags | DT_CALCRECT);
      return q.bottom <= box.bottom && q.right <= box.right;
    };
    SelectObject(dc, desc_font);
    if (!fits(d)) {
      SelectObject(dc, small_f);
      if (!fits(d)) {  // the longest start of it that fits with an ellipsis
        size_t lo = 0, hi = d.size();
        auto cut = [&](size_t n) -> const std::wstring& {  // into cut_: reused, no allocation per try
          if (n > 0 && n < d.size() && IS_HIGH_SURROGATE(d[n - 1])) --n;
          cut_.assign(d, 0, n);
          while (!cut_.empty() && cut_.back() == L' ') cut_.pop_back();
          cut_ += L'\u2026';
          return cut_;
        };
        while (lo < hi) {
          const size_t mid = (lo + hi + 1) / 2;
          if (fits(cut(mid))) lo = mid; else hi = mid - 1;
        }
        cut(lo);
        d.swap(cut_);
      }
    }
    SetTextColor(dc, Col(Mix(theme.dim, theme.text, 0.25)));
    RECT rc = box;
    DrawTextW(dc, d.c_str(), int(d.size()), &rc, kFlags);
  }

  // Footer: the key hints and the position.
  SelectObject(dc, small_f);
  int counter_w = 0;
  if (!page.items.empty()) {
    char pos[48];
    std::snprintf(pos, sizeof pos, "%zu / %zu", page.cursor + 1, page.items.size());
    const std::wstring w = Wide(pos);
    counter_w = TextWidth(dc, w);
    SetTextColor(dc, Col(theme.dim));
    DrawLine(dc, w, at(m.pad, m.footer_y, pw - m.pad, m.version_y), DT_RIGHT);
  }
  std::wstring& hints = hints_;
  hints.assign(L"\u2191\u2193 ");
  WideInto(Tr(lang, "move"), hints, true);
  hints += L"     \u2190\u2192 ";
  WideInto(Tr(lang, "change"), hints, true);
  hints += L"     \u23CE ";
  WideInto(Tr(lang, "select"), hints, true);
  SetTextColor(dc, Col(FooterHintColour(theme)));
  DrawLine(dc, hints, at(m.pad, m.footer_y, pw - m.pad - counter_w - px(12), m.version_y), DT_LEFT);
  // The build-version label: the footer's bottom line, bottom-right, in the hints' colour (readable in every mood).
  if (version_w_.empty()) WideInto(BuildVersionText(), version_w_);  // once; the text never changes
  DrawLine(dc, version_w_, at(m.pad, m.version_y, pw - m.pad, ph - px(6)), DT_RIGHT);
  SelectObject(dc, old_font);
  GdiFlush();

  // ---- the live theme's effects: behind the content (background pixels only) and on the border ----
  if (want_fx) {
    if (!moving) {  // kept, so the frames where only the effects move start from here
      std::memcpy(pre_bits_.data(), bits_, pre_bits_.size() * sizeof(uint32_t));
      std::memcpy(pre_mask_.data(), mask_.data(), pre_mask_.size());
      fx_key_ = {&menu, menu.revision(), menu.CurrentPage(), menu.Depth(), scale, lang, pill_y};
      fx_theme_ = theme;
      fx_rows_ = win.count;
      fx_cached_ = true;
    }
    ApplyEffects(theme, *fx, pill_y, true);
  }
  Finish(now_ms, moving);
  return true;
}

void MenuRenderer::Finish(std::optional<uint64_t> now_ms, bool moving) {
  const Metrics& m = m_;
  // ---- alpha: the shapes' mask (GDI text left it at 0), faded in, premultiplied ----
  double fade = 1;
  if (!now_ms) {
    fading_ = false;
  } else if (fading_) {
    const double p = *now_ms < fade_start_ ? 0.0 : Clamp01(double(*now_ms - fade_start_ + kFrameMs) / kFadeMs);
    fade = EaseOut(p);
    if (p >= 1) fading_ = false;
  }
  const uint32_t f = uint32_t(std::lround(fade * 255));
  const size_t n = size_t(m.width) * size_t(m.height);
  for (size_t i = 0; i < n; ++i) {
    const uint32_t a = f == 255 ? mask_[i] : (mask_[i] * f + 127) / 255;
    const uint32_t p = bits_[i];
    const uint32_t r = ((p >> 16) & 0xFF) * a / 255, g = ((p >> 8) & 0xFF) * a / 255, b = (p & 0xFF) * a / 255;
    bits_[i] = (a << 24) | (r << 16) | (g << 8) | b;
  }
  if (now_ms) last_ms_ = now_ms;
  animating_ = moving || fading_;
}

// ---- the live theme's effects ----

namespace {

uint32_t Hash32(int32_t v) {
  uint32_t x = uint32_t(v) * 0x9E3779B1u;
  x ^= x >> 15;
  x *= 0x85EBCA77u;
  x ^= x >> 13;
  return x;
}

// A colour as floats, for the per-pixel blends (no rounding until it is packed).
struct Fc {
  float r, g, b;
};
Fc F(Rgb c) { return {float(c.r), float(c.g), float(c.b)}; }
// The clouds' density steps: the texture's 0..255 to 0..kCloudSteps-1 through a soft threshold.
constexpr int kCloudSteps = 64;
const std::array<uint8_t, 256>& CloudSteps() {
  static const auto table = [] {
    std::array<uint8_t, 256> t{};
    for (int r = 0; r < 256; ++r) {
      const double k = std::clamp((r / 255.0 - 0.28) / 0.55, 0.0, 1.0);
      t[size_t(r)] = uint8_t(std::lround((kCloudSteps - 1) * k * k * (3 - 2 * k)));
    }
    return t;
  }();
  return table;
}
Fc F(uint32_t p) { return {float((p >> 16) & 0xFF), float((p >> 8) & 0xFF), float(p & 0xFF)}; }
Fc Mixf(Fc a, Fc b, float t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t}; }
uint32_t Pack(Fc c) {
  auto q = [](float v) { return uint32_t(std::clamp(v, 0.0f, 255.0f) + 0.5f); };
  return (q(c.r) << 16) | (q(c.g) << 8) | q(c.b);
}

// Where (dx, dy) from the panel's centre lies round it, 0..1 (a "diamond angle": monotonic like atan2, no trig).
double RoundPosition(double dx, double dy) {
  const double ax = std::abs(dx), ay = std::abs(dy);
  if (ax + ay == 0) return 0;
  double a;
  if (dy >= 0) a = dx >= 0 ? dy / (ax + ay) : 1 + ax / (ax + ay);
  else a = dx < 0 ? 2 + ay / (ax + ay) : 3 + ax / (ax + ay);
  return a / 4;
}

// A lobe 1 at `centre` falling smoothly to 0 three tenths of a turn away (no trig).
double Lobe(double u, double centre) {
  double d = std::abs(u - centre);
  d -= std::floor(d);
  if (d > 0.5) d = 1 - d;
  const double k = std::max(0.0, 1 - d / 0.3);
  return k * k * (3 - 2 * k);
}

}  // namespace

void MenuRenderer::ApplyEffects(const Theme& theme, const MenuEffects& fx, double pill_y, bool fresh) {
  const Metrics& m = m_;
  const int W = m.width, sh = m.shadow, pw = m.panel_w, ph = m.panel_h;
  const double s = m.scale;
  const uint32_t body = Packed(theme.panel);
  const uint8_t full = theme.panel_alpha;
  const size_t uw = size_t(W);

  if (fresh) {
    // 1. Content: inside the panel, any pixel that is not its plain background (text, shapes, lines).
    for (int y = sh; y < sh + ph; ++y) {
      const bool hdr = (y - sh) + 0.5 < m.header_h;
      uint8_t* c = &content_[size_t(y) * uw];
      const uint32_t* b = &bits_[size_t(y) * uw];
      const uint8_t* a = &mask_[size_t(y) * uw];
      for (int x = sh; x < sh + pw; ++x) c[x] = uint8_t(a[x] == full && b[x] != (hdr ? header_px_[size_t(x)] : body));
    }
    // 2. The guard for the sharp effects (raindrops, the bolt's core, the border): content grown by one pixel, so
    // nothing sharp touches a glyph's edge or a shape's rim. guard_ holds the horizontal growth; the vertical is
    // read on the fly. The smooth fields use the content itself.
    for (int y = sh; y < sh + ph; ++y) {
      const uint8_t* c = &content_[size_t(y) * uw];
      uint8_t* g = &guard_[size_t(y) * uw];
      for (int x = sh; x < sh + pw; ++x) g[x] = uint8_t(c[x - 1] | c[x] | c[x + 1]);
    }
    // 3. The text's halo: how far each pixel is from text (what GDI drew over the shapes), by a 3-4 chamfer
    // distance. Within kHaloPx the storm's light stays as dim as the text contrast allows; it rises to full by
    // kHaloPx + kHaloRampPx. dist_ is 255 outside the panel (EnsureBuffer), so the borders need no checks.
    for (int y = sh; y < sh + ph; ++y) {
      const size_t row = size_t(y) * uw;
      for (int x = sh; x < sh + pw; ++x) {
        const size_t i = row + size_t(x);
        dist_[i] = mask_[i] != 0 && bits_[i] != shapes_[i] ? 0 : 255;
      }
    }
    auto relax = [&](size_t i, size_t j, int add) {
      const int v = dist_[j] + add;
      if (v < dist_[i]) dist_[i] = uint8_t(v);
    };
    for (int y = sh; y < sh + ph; ++y)
      for (int x = sh; x < sh + pw; ++x) {
        const size_t i = size_t(y) * uw + size_t(x);
        if (!dist_[i]) continue;
        relax(i, i - 1, 3);
        relax(i, i - uw, 3);
        relax(i, i - uw - 1, 4);
        relax(i, i - uw + 1, 4);
      }
    // Half a pixel of margin: the chamfer distance can read up to ~5% over the true one.
    const double r0 = 3 * (kHaloPx + 0.5) * s, r1 = 3 * (kHaloPx + 0.5 + kHaloRampPx) * s;
    for (int y = sh + ph - 1; y >= sh; --y)
      for (int x = sh + pw - 1; x >= sh; --x) {
        const size_t i = size_t(y) * uw + size_t(x);
        if (dist_[i]) {
          relax(i, i + 1, 3);
          relax(i, i + uw, 3);
          relax(i, i + uw + 1, 4);
          relax(i, i + uw - 1, 4);
        }
        halo_[i] = uint8_t(std::lround(255 * std::clamp((dist_[i] - r0) / (r1 - r0), 0.0, 1.0)));
      }
  }
  const uint8_t* content = content_.data();
  const uint8_t* guard = guard_.data();
  const uint8_t* halo = halo_.data();
  auto free_px = [&](size_t i) { return !content[i] && mask_[i] == full; };
  if (fresh) {  // the body's background pixels nearest the text, for the last step's limit
    near_px_.clear();
    for (int y = sh + m.header_h; y < sh + ph; ++y)
      for (int x = sh; x < sh + pw; ++x) {
        const size_t i = size_t(y) * uw + size_t(x);
        if (halo[i] == 0 && free_px(i)) near_px_.push_back(uint32_t(i));
      }
  }
  auto clear_px = [&](size_t i) { return !(guard[i - uw] | guard[i] | guard[i + uw]) && mask_[i] == full; };

  // 4. How bright the background may get. The steady fields (the fog's haze, the night glow) stay everywhere under
  // the brightness that keeps the dimmest text drawn on the panel at 4.5:1, as before. The storm's light (the
  // clouds' lit parts, the bolt, its sky glow, the raindrops) is drawn in full away from text; within kHaloPx of
  // any glyph it is held to that same brightness (on the header band, where the text is white, to nothing).
  const Rgb haze_c{0xC8, 0xC0, 0xD8}, rain_c{0xB0, 0xC2, 0xF2}, rain_lit{0xEE, 0xF0, 0xFF};
  const Rgb cloud_lit{0x4C, 0x46, 0x6E}, sky_c{0x8C, 0x84, 0xE8}, glow_bolt{0x9E, 0x92, 0xFF}, core_c{0xF8, 0xF6, 0xFF};
  // The background luminances that keep 4.5:1 against every text colour drawn on the panel: under the text lighter
  // than the panel, over the text darker than it (a user's light panel). Never narrower than the panel itself.
  const double lp = RelativeLuminance(theme.panel);
  double lmin = 0, lmax = 1;
  for (const Rgb tc : {theme.text, theme.dim, FooterHintColour(theme)}) {
    const double lt = RelativeLuminance(tc);
    if (lt >= lp) lmax = std::min(lmax, (lt + 0.05) / 4.5 - 0.05);
    else lmin = std::max(lmin, 4.5 * (lt + 0.05) - 0.05);
  }
  lmin = std::min(lmin, lp), lmax = std::max(lmax, lp);
  const Rgb glow_c = RelativeLuminance(theme.highlight) > RelativeLuminance(theme.highlight_to) ? theme.highlight
                                                                                               : theme.highlight_to;
  double hk = 0.17 * fx.haze, gk = 0.30 * fx.glow;
  const double ck = 0.55 * fx.clouds, sk = 0.8 * fx.sky, ak = 0.07 * fx.sky, rk = std::min(1.0, fx.rain);
  const double bg = 0.85 * fx.bolt, bc = fx.bolt;
  auto in_band = [&](double l) { return l >= lmin && l <= lmax; };
  auto fit = [&](auto&& lum) {  // the largest f in 0..1 with lum(f) in the band
    if (in_band(lum(1.0))) return 1.0;
    if (!in_band(lum(0.0))) return 0.0;
    double lo = 0, hi = 1;
    for (int i = 0; i < 14; ++i) {
      const double mid = (lo + hi) / 2;
      (in_band(lum(mid)) ? lo : hi) = mid;
    }
    return lo;
  };
  auto steady = [&](double f) { return Lerp(Lerp(theme.panel, haze_c, hk * f), glow_c, gk * f); };
  const double fs = fit([&](double f) { return RelativeLuminance(steady(f)); });
  hk *= fs * 0.97, gk *= fs * 0.97;
  // The storm's light near text: every part at once, at its brightest (a drop at full over the bolt's core).
  const double fn = 0.97 * fit([&](double f) {
    Rgb c = steady(1.0 / 0.97);
    c = Lerp(c, cloud_lit, ck * f);
    c = Lerp(c, sky_c, std::min(1.0, (sk + ak) * f));
    c = Lerp(c, glow_bolt, bg * f);
    c = Lerp(c, core_c, bc * f);
    c = Lerp(c, rain_lit, rk * f);
    return RelativeLuminance(c);
  });
  const float fnf = float(fn);
  auto near_body = [&](size_t i) { return fnf + (1 - fnf) * halo[i] * (1.0f / 255.0f); };
  auto near_any = [&](size_t i, bool header) { return header ? halo[i] * (1.0f / 255.0f) : near_body(i); };

  // 5. Behind the rows and the description: clouds, the sky lit by the bolt, the fog's haze.
  const int y0 = sh + m.header_h, y1 = sh + ph;
  const bool haze = hk > 0.001, glow = gk > 0.001 && pill_y >= 0, clouds = ck > 0.001;
  const bool strike = fx.bolt_seed != 0 && (fx.bolt > 0.001 || fx.sky > 0.001);
  if (strike) BuildStrike(fx);
  const bool sky = strike && sk > 0.001;
  const Fc base = F(theme.panel);
  const Fc hz = F(haze_c), cl = F(cloud_lit), skc = F(sky_c);
  const Fc dark = F(Lerp(theme.panel, Rgb{0x04, 0x03, 0x0C}, 0.55));
  if (clouds) {  // two drifting layers of the cloud texture, the nearer one faster and finer
    if (cloud_.empty()) BuildClouds();
    const double t = fx.time_s;
    auto at = [](double u, int& cell, int& w) {  // a texture position: its texel and the 0..255 way to the next
      const double f = std::floor(u);
      cell = int(int64_t(f) & (kCloudTile - 1));
      w = std::min(255, int((u - f) * 256));
    };
    for (int x = sh; x < sh + pw; ++x) {
      at((x - sh) / s + t * 7.0, cloud_cx_[size_t(x)], cloud_wx_[size_t(x)]);
      at((x - sh) * 1.7 / s + t * 15.0 + 97, cloud_cx2_[size_t(x)], cloud_wx2_[size_t(x)]);
    }
    for (int y = y0; y < y1; ++y) {
      at((y - sh) / s + t * 1.3, cloud_cy_[size_t(y)], cloud_wy_[size_t(y)]);
      at((y - sh) * 1.7 / s - t * 2.1 + 41, cloud_cy2_[size_t(y)], cloud_wy2_[size_t(y)]);
    }
  }
  // The cloud density at a pixel, 0..kCloudSteps-1: the two layers sampled bilinearly, mixed 5:3, through a soft
  // threshold (shapes with soft edges). The same in both paths below, so a blend into or out of fog is smooth.
  const uint8_t* tile = cloud_.data();
  // A row of each layer, mixed between its two texel rows once per pixel row (the vertical half of the bilinear
  // sample); each pixel then mixes two texels of each (the horizontal half).
  struct CloudRow {
    uint16_t r1[kCloudTile + 1], r2[kCloudTile + 1];
  };
  auto cloud_row = [&](int y, CloudRow& r) {
    auto fill = [&](uint16_t* out, int c, int wy) {
      const uint8_t* a = tile + size_t(c) * kCloudTile;
      const uint8_t* b = tile + size_t((c + 1) & (kCloudTile - 1)) * kCloudTile;
      for (int x = 0; x < kCloudTile; ++x) out[x] = uint16_t(a[x] * (256 - wy) + b[x] * wy);
      out[kCloudTile] = out[0];  // the tile wraps
    };
    fill(r.r1, cloud_cy_[size_t(y)], cloud_wy_[size_t(y)]);
    fill(r.r2, cloud_cy2_[size_t(y)], cloud_wy2_[size_t(y)]);
  };
  const std::array<uint8_t, 256>& steps = CloudSteps();
  auto cloud_at = [&](const CloudRow& r, int x) {
    const int x1 = cloud_cx_[size_t(x)], w1 = cloud_wx_[size_t(x)];
    const int x2 = cloud_cx2_[size_t(x)], w2 = cloud_wx2_[size_t(x)];
    const int v1 = int((uint32_t(r.r1[x1]) * uint32_t(256 - w1) + uint32_t(r.r1[x1 + 1]) * uint32_t(w1)) >> 16);
    const int v2 = int((uint32_t(r.r2[x2]) * uint32_t(256 - w2) + uint32_t(r.r2[x2 + 1]) * uint32_t(w2)) >> 16);
    return int(steps[size_t((5 * v1 + 3 * v2) >> 3)]);
  };
  CloudRow crow{};
  if (!haze && (clouds || sky)) {
    // Clouds and the sky's light, by look-up: every colour this frame can give, by cloud density (64 steps) and sky
    // light (32 steps), far from text and near it; a pixel in the halo's ramp mixes the two.
    constexpr int kD = kCloudSteps, kQ = 32;
    lut_far_.resize(kD * kQ);
    lut_near_.resize(kD * kQ);
    const float ckf = float(ck), kdf = float(0.5 * fx.clouds), skf = float(sk), akf = float(ak);
    for (int di = 0; di < kD; ++di) {
      const float d = clouds ? float(di) / (kD - 1) : 0.5f;
      const Fc under = clouds ? Mixf(base, dark, kdf * (1 - d)) : base;
      const Fc far_c = Mixf(under, cl, ckf * d), near_c = Mixf(under, cl, ckf * d * fnf);
      for (int qi = 0; qi < kQ; ++qi) {
        const float amt = sky ? skf * (float(qi) / (kQ - 1)) * (0.3f + 0.7f * d) + akf : 0.f;
        lut_far_[size_t(di * kQ + qi)] = Pack(Mixf(far_c, skc, std::min(1.0f, amt)));
        lut_near_[size_t(di * kQ + qi)] = Pack(Mixf(near_c, skc, std::min(1.0f, amt * fnf)));
      }
    }
    for (int y = y0; y < y1; ++y) {
      const size_t row = size_t(y) * uw;
      const float qrow = sky ? sky_row_[size_t(y)] * (kQ - 1) : 0.f;
      if (clouds) cloud_row(y, crow);
      const CloudRow& cr = crow;
      for (int x = sh; x < sh + pw; ++x) {
        const size_t i = row + size_t(x);
        if (!free_px(i)) continue;
        const int di = clouds ? cloud_at(cr, x) : kD / 2;
        const int qi = sky ? int(sky_col_[size_t(x)] * qrow + 0.5f) : 0;
        const size_t k = size_t(di * kQ + qi);
        const uint32_t h = halo[i];
        if (h == 255) {
          bits_[i] = lut_far_[k];
        } else if (h == 0) {
          bits_[i] = lut_near_[k];
        } else {
          const uint32_t a = lut_near_[k], b = lut_far_[k];
          auto ch = [&](int sh8) {
            const int ca = int((a >> sh8) & 0xFF), cb = int((b >> sh8) & 0xFF);
            return uint32_t(ca + (cb - ca) * int(h) / 255) << sh8;
          };
          bits_[i] = ch(16) | ch(8) | ch(0);
        }
      }
    }
  } else if (haze || clouds || sky) {
    if (haze) {
      haze_row_.resize(size_t(m.height));
      haze_col_.resize(uw);
      for (int y = y0; y < y1; ++y) haze_row_[size_t(y)] = float(std::sin((y - sh) / (38.0 * s) + fx.time_s * 0.5));
      for (int x = sh; x < sh + pw; ++x) haze_col_[size_t(x)] = float(std::cos((x - sh) / (90.0 * s) - fx.time_s * 0.3));
    }
    const float hkf = float(hk), ckf = float(ck), kdf = float(0.5 * fx.clouds), skf = float(sk), akf = float(ak);
    for (int y = y0; y < y1; ++y) {
      const size_t row = size_t(y) * uw;
      const float hrow = haze ? haze_row_[size_t(y)] : 0.f;
      const float srow = sky ? sky_row_[size_t(y)] : 0.f;
      if (clouds) cloud_row(y, crow);
      const CloudRow& cr = crow;
      for (int x = sh; x < sh + pw; ++x) {
        const size_t i = row + size_t(x);
        if (!free_px(i)) continue;
        Fc c = base;
        const float wn = near_body(i);
        float d = 0.5f;
        if (clouds) {
          d = float(cloud_at(cr, x)) * (1.0f / (kCloudSteps - 1));
          c = Mixf(c, dark, kdf * (1 - d));  // the gaps between the clouds: darker
          c = Mixf(c, cl, ckf * d * wn);     // the clouds' bodies: a little lighter
        }
        if (sky) c = Mixf(c, skc, std::min(1.0f, (skf * sky_col_[size_t(x)] * srow * (0.3f + 0.7f * d) + akf) * wn));
        if (haze) c = Mixf(c, hz, hkf * (0.55f + 0.45f * hrow * haze_col_[size_t(x)]));
        bits_[i] = Pack(c);
      }
    }
  }
  if (glow) {  // night: a soft glow around the selected row's pill (its rounded rectangle, as drawn)
    const double gx0 = m.inset, gx1 = pw - m.inset, gy0 = pill_y + 2 * s, gy1 = pill_y + m.row_h - 2 * s;
    const double greach = 12 * s;
    const int ya = std::max(y0, int(sh + gy0 - greach)), yb = std::min(y1, int(std::ceil(sh + gy1 + greach)));
    for (int y = ya; y < yb; ++y) {
      const double py = y - sh + 0.5;
      const size_t row = size_t(y) * uw;
      for (int x = sh; x < sh + pw; ++x) {
        const size_t i = row + size_t(x);
        if (!free_px(i)) continue;
        const double px = x - sh + 0.5;
        const double d = SdRound(px, py, gx0, gy0, gx1, gy1, 8 * s);
        if (d <= 0 || d >= greach) continue;
        const double k = 1 - d / greach;
        bits_[i] = Pack(Mixf(F(bits_[i]), F(AccentAt(theme, px / pw)), float(gk * k * k)));
      }
    }
  }

  // 6. The bolt: a soft blue-violet glow round a thin near-white core, behind the rain.
  if (strike && fx.bolt > 0.001) {
    const Fc gb = F(glow_bolt), cc = F(core_c);
    const float bgf = float(bg), bcf = float(bc);
    for (const BoltPx& p : bolt_px_) {
      const size_t i = p.i;
      if (!free_px(i)) continue;
      const float wn = near_body(i);
      Fc c = Mixf(F(bits_[i]), gb, std::min(1.0f, bgf * p.glow * wn));
      if (p.core > 0 && clear_px(i)) c = Mixf(c, cc, std::min(1.0f, bcf * p.core * wn));
      bits_[i] = Pack(c);
    }
  }

  // 7. Raindrops: two parallax layers sharing the wind, each drop its own length, speed and brightness; they catch
  // the bolt's light. In a storm the near drops splash on the header's ledge and the panel's bottom edge.
  if (rk > 0.001) {
    const RainSpec spec = RainFor(fx.storm_rain);
    const double slant = spec.slant, hh = m.header_h;
    const Fc drop_c = Mixf(F(rain_c), F(rain_lit), float(std::min(1.0, fx.sky)));
    const float lit = float(1 + 0.8 * fx.sky);
    auto put = [&](double fxp, int py, float a) {  // anti-aliased across the two pixels the drop's x falls between
      if (a <= 0.002f || py < 0 || py >= ph) return;
      const int ix = int(std::floor(fxp));
      const float fr = float(fxp - ix);
      for (int k = 0; k < 2; ++k) {
        const int px = ix + k;
        if (px < 0 || px >= pw) continue;
        const size_t i = size_t(py + sh) * uw + size_t(px + sh);
        if (!clear_px(i)) continue;
        const float w = (k == 0 ? 1 - fr : fr) * a * near_any(i, py < hh);
        bits_[i] = Pack(Mixf(F(bits_[i]), drop_c, std::min(1.0f, w)));
      }
    };
    const RainLayer* layers[2] = {&spec.back, &spec.front};
    for (int li = 0; li < 2; ++li) {
      const RainLayer& L = *layers[li];
      const bool near_layer = li == 1, splashes = near_layer && fx.storm_rain;
      const double spacing = L.spacing * s;
      const int lo = int(std::floor(-slant * ph / spacing)) - 1, hi = int(std::ceil(pw / spacing)) + 1;
      const uint32_t share = uint32_t(L.share * 256);
      for (int lane = lo; lane <= hi; ++lane)
      for (int drop = 0; drop < L.per_lane; ++drop) {
        const uint32_t h = Hash32(lane * 8 + drop * 2 + li * 7919 + 1);
        if ((h & 0xFF) >= share) continue;
        const uint32_t h2 = Hash32(int32_t(h ^ 0x5BD1E995u));
        const double r1 = ((h >> 8) & 0xFF) / 255.0, r2 = ((h >> 16) & 0xFF) / 255.0, r3 = (h >> 24) / 255.0;
        const double r4 = (h2 & 0xFFFF) / 65535.0, r5 = (h2 >> 16) / 65535.0;
        const double speed = L.speed * s * (0.8 + 0.4 * r1);
        const double len = (L.len_min + (L.len_max - L.len_min) * r2) * s;
        const float alpha = float(L.alpha * (0.6 + 0.4 * r3) * rk) * lit;
        const double period = ph + len + ph * 0.3 * r4;
        const double head = std::fmod(r5 * period + speed * fx.time_s, period) - len;  // panel y of the drop's head
        const double lane_x = (lane + 0.5 * r3) * spacing;
        // Where it lands: some near drops on the header's ledge (above its accent line), the rest at the bottom.
        const bool on_ledge = splashes && (h2 & 3) == 0;
        const double hit = on_ledge ? hh - 4 * s : ph - 4 * s;
        // It ends and splashes only on clear background: not within any text's halo (the footer's hints, the
        // breadcrumbs); elsewhere it falls on past, dimmed near the text like every drop.
        bool lands = splashes;
        if (lands) {
          const int hy = int(hit) + sh;
          for (const double dxs : {-6.0, 0.0, 6.0}) {
            const int hx = int(std::floor(lane_x + slant * hit + dxs * s));
            if (hx < 0 || hx >= pw || halo[size_t(hy) * uw + size_t(hx + sh)] != 255) lands = false;
          }
        }
        const int ya = std::max(0, int(std::ceil(head - len)));
        const int yb = std::min(ph - 1, int(std::floor(lands ? std::min(head, hit) : head)));
        for (int y = ya; y <= yb; ++y) {
          const float tp = float((y - (head - len)) / len);  // 0 at the tail, 1 at the head
          put(lane_x + slant * y, y, alpha * tp * tp);
        }
        if (!lands) continue;
        const double since = (head - hit) / speed;  // seconds since it landed
        if (since < 0 || since >= 0.12) continue;
        const double p = since / 0.12, xh = lane_x + slant * hit;
        const double r = (1 + 3.5 * p) * s, up = 3.0 * s * std::sin(std::numbers::pi * p);
        const float a = alpha * float(1 - p) * 1.3f;
        put(xh - r, int(std::lround(hit - up)), a);
        put(xh + 0.8 * r, int(std::lround(hit - 0.8 * up)), a);
        if (p < 0.4) put(xh - 1, int(std::lround(hit)), a * 0.8f);
      }
    }
    // A few slow drops running down the glass, each a small bead with a faint trail.
    const int beads = fx.storm_rain ? 6 : 4;
    for (int b = 0; b < beads; ++b) {
      const uint32_t h = Hash32(b * 131 + 7);
      const double bx = (0.06 + 0.88 * ((h & 0xFFFF) / 65535.0)) * pw;
      const double v = (14 + 30 * ((h >> 16) & 0xFF) / 255.0) * s;
      const double period = ph * 1.5;
      const double by = std::fmod((h >> 24) / 255.0 * period + v * fx.time_s, period) - 0.25 * ph;
      if (by < hh + 4 * s || by > ph - 6 * s) continue;
      const double rad = 1.7 * s;
      for (int dy = -int(std::ceil(10 * s)); dy <= int(std::ceil(rad)); ++dy) {
        const int py = int(std::lround(by)) + dy;
        if (dy < -rad) {  // the trail above it
          put(bx - 0.5, py, float(0.18 * rk * (1 + dy / (10 * s))));
          continue;
        }
        for (int dx = -int(std::ceil(rad)); dx <= int(std::ceil(rad)); ++dx) {
          const double d = std::hypot(dx, dy) / rad;
          if (d < 1) put(bx + dx - 0.5, py, float(0.55 * rk * (1 - d * d)));
        }
      }
    }
  }

  // 8. The halo's guarantee: each background pixel within kHaloPx of text ends inside the contrast band, however
  // much the drops, splashes, beads, the bolt, the clouds and the gaps between them piled up on it (the weights
  // above fit each part, not their sum): one that does not is pulled back toward the panel's colour, just enough.
  // Away from text nothing changes.
  if (rk > 0.001 || clouds || strike || haze || glow) {
    static const auto kLin = [] {
      std::array<float, 256> t{};
      for (int v = 0; v < 256; ++v) {
        const double c = v / 255.0;
        t[size_t(v)] = float(c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4));
      }
      return t;
    }();
    auto lum = [&](uint32_t p) {
      return 0.2126f * kLin[(p >> 16) & 0xFF] + 0.7152f * kLin[(p >> 8) & 0xFF] + 0.0722f * kLin[p & 0xFF];
    };
    const float lo = lmin > 0 ? float(lmin) + 2e-4f : -1.0f, hi = float(lmax) - 2e-4f;
    const Fc pc = F(theme.panel);
    for (const uint32_t i : near_px_) {
      const uint32_t p = bits_[i];
      if (p == body) continue;
      const float l = lum(p);
      if (l >= lo && l <= hi) continue;
      const Fc c = F(p);
      float a = 0, b = 1;  // b: the panel's colour (in the band)
      for (int k = 0; k < 10; ++k) {
        const float mid = (a + b) / 2;
        const float lm = lum(Pack(Mixf(c, pc, mid)));
        (lm >= lo && lm <= hi ? b : a) = mid;
      }
      const uint32_t q = Pack(Mixf(c, pc, b));
      const float lq = lum(q);
      bits_[i] = lq >= lo && lq <= hi ? q : body;
    }
  }

  // 9. The border: the police sweep or the low-health pulse, a thin ring inside the edge and a glow outside it.
  const double strength = std::max(fx.wanted, fx.pulse);
  if (strength <= 0.001) return;
  const Fc red = F(Rgb{0xFF, 0x2A, 0x3A}), blue = F(Rgb{0x2A, 0x6B, 0xFF});
  const double ring = 4 * s, reach = std::max(4.0, 0.9 * sh);
  if (border_key_[0] != W || border_key_[1] != m.height || border_key_[2] != s || border_key_[3] != m.radius)
    BuildBorder(ring, reach);
  const bool wanted = fx.wanted > 0.001;
  for (const BorderPx& p : border_px_) {
    const size_t i = p.i;
    if ((p.flags & 2) && (guard[i - uw] | guard[i] | guard[i + uw])) continue;
    // The colour here: a red and a blue lobe chasing each other round the panel, or the pulse's red.
    Fc col = red;
    double a = fx.pulse;
    if (wanted) {
      const double wr = std::min(1.0, 2 * (1 - fx.wanted_blue) * Lobe(p.u, fx.wanted_phase));
      const double wb = std::min(1.0, 2 * fx.wanted_blue * Lobe(p.u, fx.wanted_phase + 0.5));
      const double aw = fx.wanted * (0.2 + 0.8 * std::max(wr, wb));
      if (aw > a) {
        col = Mixf(red, blue, float(wr + wb > 0 ? wb / (wr + wb) : fx.wanted_blue));
        a = aw;
      }
    }
    if (!(p.flags & 1)) {  // the ring, inside the edge (over the background only): full at the edge, fading inwards
      const float k = float(a) * p.w;
      if (k <= 0) continue;
      bits_[i] = Pack(Mixf(F(bits_[i]), col, k));
    } else {  // the glow, outside: over the shadow
      const float g = float(a) * p.w;
      const float m0 = mask_[i] / 255.0f;
      const float out = g + m0 * (1 - g);
      if (out <= 0) continue;
      const Fc under = F(bits_[i]);
      const float ku = m0 * (1 - g);
      bits_[i] = Pack({(col.r * g + under.r * ku) / out, (col.g * g + under.g * ku) / out, (col.b * g + under.b * ku) / out});
      mask_[i] = uint8_t(std::lround(out * 255));
    }
  }
}

// The strike's bolt and sky glow, built once per strike and buffer size (not per frame): the bolt's pieces
// (BuildBolt) rasterised into its pixels with a core weight (a thin anti-aliased line) and a glow weight (falling
// off over a few pixels), and the sky glow's column and row factors round it.
void MenuRenderer::BuildStrike(const MenuEffects& fx) {
  const Metrics& m = m_;
  const double s = m.scale, bw = std::clamp(fx.bolt_width, 0.3, 1.5);
  const double key[6] = {double(fx.bolt_seed), fx.sheet ? 1.0 : 0.0, bw, double(m.width), double(m.height), s};
  if (std::equal(std::begin(key), std::end(key), std::begin(strike_key_))) return;
  std::copy(std::begin(key), std::end(key), std::begin(strike_key_));
  const int W = m.width, sh = m.shadow, pw = m.panel_w, ph = m.panel_h, hh = m.header_h;
  const size_t uw = size_t(W);
  const size_t n = size_t(pw) * size_t(ph), upw = size_t(pw);
  if (bolt_core_.size() != n) {
    bolt_core_.assign(n, 0.f);
    bolt_glow_.assign(n, 0.f);
    bolt_touched_.clear();
  }
  for (const size_t j : bolt_touched_) bolt_core_[j] = bolt_glow_[j] = 0;  // the last bolt's pixels only
  bolt_px_.clear();
  bolt_segs_.clear();
  if (!fx.sheet) BuildBolt(fx.bolt_seed, pw, hh, ph, s, bolt_segs_, bolt_work_);
  const double reach = 7 * s * bw;
  std::vector<size_t>& touched = bolt_touched_;
  touched.clear();
  for (const BoltSeg& g : bolt_segs_) {
    const double hw = g.half_width * bw;
    const double xa = std::min(g.x0, g.x1) - reach, xb = std::max(g.x0, g.x1) + reach;
    const double ya = std::min(g.y0, g.y1) - reach, yb = std::max(g.y0, g.y1) + reach;
    const double dx = g.x1 - g.x0, dy = g.y1 - g.y0, l2 = std::max(1e-6, dx * dx + dy * dy);
    for (int y = std::max(hh, int(ya)); y < std::min(ph, int(std::ceil(yb))); ++y)
      for (int x = std::max(0, int(xa)); x < std::min(pw, int(std::ceil(xb))); ++x) {
        const double qx = x + 0.5 - g.x0, qy = y + 0.5 - g.y0;
        const double t = std::clamp((qx * dx + qy * dy) / l2, 0.0, 1.0);
        const double d = std::hypot(qx - t * dx, qy - t * dy);
        if (d >= reach) continue;
        const float core = float(std::clamp(hw + 0.6 - d, 0.0, 1.0) * g.bright);
        const double k = 1 - d / reach;
        const float glow = float(k * k * g.bright);
        const size_t j = size_t(y) * upw + size_t(x);
        if (bolt_core_[j] == 0 && bolt_glow_[j] == 0) touched.push_back(j);
        bolt_core_[j] = std::max(bolt_core_[j], core);
        bolt_glow_[j] = std::max(bolt_glow_[j], glow);
      }
  }
  bolt_px_.reserve(touched.size());
  for (const size_t j : touched)
    bolt_px_.push_back({uint32_t((j / upw + size_t(sh)) * uw + j % upw + size_t(sh)), bolt_core_[j], bolt_glow_[j]});
  // The sky round it: brightest at the top round the channel's start, falling off across and down. A sheet flash:
  // somewhere along the top, broad.
  double cx = 0;
  if (!bolt_segs_.empty()) {
    const size_t first = std::min<size_t>(bolt_segs_.size(), 12);
    for (size_t k = 0; k < first; ++k) cx += bolt_segs_[k].x0;
    cx /= double(first);
  } else {
    cx = (0.15 + 0.7 * double(Hash32(int32_t(fx.bolt_seed)) & 0xFFFF) / 65535.0) * pw;
  }
  const double wide = (fx.sheet ? 0.55 : 0.3) * pw;
  sky_col_.assign(uw, 0.f);
  sky_row_.assign(size_t(m.height), 0.f);
  for (int x = 0; x < pw; ++x) {
    const double u = (x + 0.5 - cx) / wide;
    sky_col_[size_t(x + sh)] = float(1 / (1 + u * u));
  }
  for (int y = hh; y < ph; ++y) {
    const double v = double(y - hh) / std::max(1, ph - hh);
    sky_row_[size_t(y + sh)] = float(fx.sheet ? 1 - 0.8 * v : 1 - 0.55 * v);
  }
}

// The clouds' texture: tileable value noise (four octaves), kCloudTile square, built once.
void MenuRenderer::BuildClouds() {
  cloud_.assign(size_t(kCloudTile) * kCloudTile, 0);
  std::vector<float> acc(cloud_.size(), 0.f);
  float lo = 1e9f, hi = -1e9f;
  double amp = 1;
  for (int oct = 0; oct < 4; ++oct, amp *= 0.5) {
    const int cells = 4 << oct, size = kCloudTile / cells;
    auto lattice = [&](int gx, int gy) {
      return float(Hash32(((gx % cells) * 977 + (gy % cells) * 131 + oct * 7919)) & 0xFFFF) / 65535.0f;
    };
    for (int y = 0; y < kCloudTile; ++y) {
      const int gy = y / size;
      float fy = float(y % size) / float(size);
      fy = fy * fy * (3 - 2 * fy);
      for (int x = 0; x < kCloudTile; ++x) {
        const int gx = x / size;
        float fxv = float(x % size) / float(size);
        fxv = fxv * fxv * (3 - 2 * fxv);
        const float a = lattice(gx, gy), b = lattice(gx + 1, gy), c = lattice(gx, gy + 1), d = lattice(gx + 1, gy + 1);
        const float v = (a + (b - a) * fxv) + ((c + (d - c) * fxv) - (a + (b - a) * fxv)) * fy;
        acc[size_t(y) * kCloudTile + size_t(x)] += float(amp) * v;
      }
    }
  }
  for (const float v : acc) lo = std::min(lo, v), hi = std::max(hi, v);
  for (size_t i = 0; i < acc.size(); ++i) cloud_[i] = uint8_t(std::lround(255 * (acc[i] - lo) / (hi - lo)));
}

// The border effect's pixels, once per buffer size: a thin ring inside the panel's rounded edge and a glow outside
// it over the shadow, each with its weight and its place round the panel (the police lobes' angle, without trig).
void MenuRenderer::BuildBorder(double ring, double reach) {
  const Metrics& m = m_;
  const int W = m.width, sh = m.shadow, pw = m.panel_w, ph = m.panel_h;
  border_px_.clear();
  const double bx0 = sh, by0 = sh, bx1 = sh + pw, by1 = sh + ph, rad = m.radius;
  const double cx = (bx0 + bx1) / 2, cy = (by0 + by1) / 2, hw = pw / 2.0, hh = ph / 2.0;
  const int ylo = std::max(0, int(by0 - reach)), yhi = std::min(m.height, int(std::ceil(by1 + reach)));
  const int xlo = std::max(0, int(bx0 - reach)), xhi = std::min(W, int(std::ceil(bx1 + reach)));
  const int edge = int(std::ceil(ring + rad + 2));
  for (int y = ylo; y < yhi; ++y) {
    const double qy = y + 0.5;
    const bool band = qy < by0 + edge || qy > by1 - edge;  // near the top or bottom: the whole row
    for (int x = xlo; x < xhi; ++x) {
      if (!band && x > bx0 + edge && x < bx1 - edge) {
        x = int(bx1 - edge);  // skip the middle of the row
        continue;
      }
      const double qx = x + 0.5;
      const double d = SdRound(qx, qy, bx0, by0, bx1, by1, rad);
      if (d > reach || d < -ring) continue;
      BorderPx p{};
      p.i = uint32_t(size_t(y) * size_t(W) + size_t(x));
      p.u = float(RoundPosition((qx - cx) / hw, (qy - cy) / hh));
      p.flags = uint8_t((d > 0 ? 1 : 0) | (y >= sh && y < sh + ph ? 2 : 0));
      if (d <= 0) {
        p.w = float(std::min(1.0, 2 * (1 + d / ring)));
        if (p.w <= 0) continue;
      } else {
        const double t = 1 - d / reach;
        p.w = float(0.85 * t * std::sqrt(t));
      }
      border_px_.push_back(p);
    }
  }
  border_key_[0] = W;
  border_key_[1] = m.height;
  border_key_[2] = m.scale;
  border_key_[3] = m.radius;
}

}  // namespace leonida
