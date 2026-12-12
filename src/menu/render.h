// SPDX-License-Identifier: GPL-3.0-or-later
// Draws the menu into a 32-bit top-down BGRA DIB (premultiplied alpha, ready for UpdateLayeredWindow).
// Drawing is separate from presenting so tests can render with no window.
// Design follows Worldsmith's overlay painting (worldsmith by worldsmithh, GPL-3.0-or-later;
// docs/worldsmith-architecture.md §6): a memory DC, CreateDIBSection, CreateFontW, DrawTextW.
// The menu-look redesign (docs/superpowers/specs/2026-12-10-menu-look-design.md): the shapes (the rounded
// panel, its shadow, the selected-row pill, switches, slider bars, the scrollbar) are drawn by this file into
// the DIB with anti-aliased coverage, then GDI draws the text over them; the alpha comes from the shapes' own
// coverage mask, as GDI text leaves alpha at 0.
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "lang.h"
#include "model.h"
#include "mood.h"
#include "theme.h"

namespace leonida {

class MenuRenderer {
 public:
  MenuRenderer();
  ~MenuRenderer();  // frees the DC, DIB and fonts: destroy on the thread that created it
  MenuRenderer(const MenuRenderer&) = delete;
  MenuRenderer& operator=(const MenuRenderer&) = delete;

  // Draws the current page of `menu` into a buffer sized by ComputeMetrics. Scrolls the menu's visible
  // window (Menu::Visible). False if GDI failed (nothing usable to present).
  // `lang` (Task 9a, language.json): page titles, row labels, list options, On / Off and status texts
  // are drawn translated where it has them; the menu's name (theme.title) never is.
  // `now_ms` (any steady millisecond clock): the highlight slides to a new row and the open-fade runs on
  // it. Without it everything snaps (no motion, deterministic pixels: the tests).
  // `fx` (the live theme, mood.h): background effects drawn after everything else, but only on pixels that are
  // still the plain panel or header background (and not next to anything drawn), or on the panel's border: never
  // over text, the selected-row pill, switches, slider fills or any other shape. They are held below the
  // brightness that keeps the dimmest text at 4.5:1.
  // When only the effects move (the same menu revision, page, scale, language, look and a settled highlight as the
  // last full render with effects, and no StartFade since), the frame starts from that render's pixels before its
  // effects instead of drawing everything again. Every visible row with a text() (Info and Action rows) is still read
  // on such a frame, as layout reads it; if one differs from what the cached frame shows, everything is drawn again.
  bool Render(Menu& menu, const Theme& theme, double scale, const Language* lang = nullptr,
              std::optional<uint64_t> now_ms = std::nullopt, const MenuEffects* fx = nullptr);
  // The menu opened: the panel fades in from `now_ms` (only renders given a time show it).
  // It also drops the effects' cached frame (a reopened menu is drawn in full).
  void StartFade(uint64_t now_ms);
  // Drops the effects' cached frame: the next Render draws everything.
  void Invalidate() { fx_cached_ = false; }
  // True while something moves: render again (with a later time) even if the menu did not change.
  bool animating() const { return animating_; }

  int width() const { return w_; }
  int height() const { return h_; }
  const uint32_t* pixels() const { return bits_; }  // 0xAARRGGBB, premultiplied; width()*height()
  void* dc() const { return dc_; }                  // the memory DC (an HDC), for UpdateLayeredWindow
  const Metrics& metrics() const { return m_; }
  // The top of the selected-row highlight's row slot as last drawn, in buffer pixels (-1: none, an empty page).
  int highlight_top() const { return hl_top_; }
  // The storm's light (the bolt, its glow, the lit clouds, the raindrops) is held to the text-contrast brightness
  // within kHaloPx of any text (times the scale), rising to full by kHaloPx + kHaloRampPx.
  static constexpr double kHaloPx = 4, kHaloRampPx = 5;
  // After a render with effects: whether the buffer pixel (x, y) is text, as the effects' halo sees it (what GDI drew
  // over the shapes). Tests.
  bool text_at(int x, int y) const {
    return x >= 0 && y >= 0 && x < w_ && y < h_ && dist_.size() == size_t(w_) * size_t(h_) &&
           dist_[size_t(y) * size_t(w_) + size_t(x)] == 0;
  }
  // The last Render only redrew the effects over the cached frame (tests, the cost measure).
  bool effects_only() const { return effects_only_; }

 private:
  bool EnsureBuffer(int w, int h);
  bool EnsureFonts(const Metrics& m);
  void ReleaseFonts();
  void Release();
  double HighlightY(int page, size_t depth, double scale, double target, std::optional<uint64_t> now_ms);
  // `fresh`: the frame was just drawn, so content_/guard_ are worked out again (else they are the cached frame's).
  void ApplyEffects(const Theme& theme, const MenuEffects& fx, double pill_y, bool fresh);
  void BuildBorder(double ring, double reach);
  void BuildStrike(const MenuEffects& fx);
  void BuildClouds();
  // The open-fade, the alpha mask and the premultiply: the last step of every frame.
  void Finish(std::optional<uint64_t> now_ms, bool moving);
  struct RowPlan;  // render.cpp: one visible row's layout

  void* dc_ = nullptr;          // HDC
  void* dib_ = nullptr;         // HBITMAP
  void* old_bmp_ = nullptr;
  void* font_ = nullptr;        // HFONT: rows
  void* bold_font_ = nullptr;   // the selected row's label
  void* title_font_ = nullptr;
  void* small_font_ = nullptr;  // breadcrumb, footer, tags
  void* desc_font_ = nullptr;   // the description box
  uint32_t* bits_ = nullptr;
  std::vector<uint8_t> mask_;   // per-pixel alpha of the shapes (panel, shadow); sized with the buffer
  std::vector<uint32_t> header_px_;  // the header band's colour per buffer column (its gradient); reused
  // The effects' work buffers, sized with the buffer and reused (nothing is allocated per frame): content_ marks
  // pixels that are not plain background, guard_ the same grown by a pixel (where no effect may draw).
  std::vector<uint8_t> content_, guard_;
  std::vector<float> haze_row_, haze_col_;
  // The last full render with effects, before its effects: its pixels and mask (sized with the buffer), and what it
  // showed. Valid while fx_cached_.
  std::vector<uint32_t> pre_bits_;
  std::vector<uint8_t> pre_mask_;
  size_t fx_rows_ = 0;  // the cached frame's visible rows (rows_[0..fx_rows_) hold their layout and texts)
  struct FxKey {
    const Menu* menu = nullptr;
    uint64_t revision = 0;
    int page = -1;
    size_t depth = 0;
    double scale = 0;
    const Language* lang = nullptr;
    double pill_y = -1;
  } fx_key_;
  Theme fx_theme_;
  bool fx_cached_ = false;
  bool effects_only_ = false;
  // The border effect's pixels for one buffer size: index, weight (the ring's fade inside, the glow's outside),
  // round position (0..1) and flags (1: outside the edge, 2: in the panel's rows, where the guard applies).
  struct BorderPx {
    uint32_t i;
    float w, u;
    uint8_t flags;
  };
  std::vector<BorderPx> border_px_;
  // The storm. shapes_: the frame before its text; halo_: 0 within kHaloPx of text, 255 from kHaloPx + kHaloRampPx
  // (dist_ is its work buffer); all sized with the buffer.
  std::vector<uint32_t> shapes_;
  std::vector<uint8_t> halo_, dist_;
  // The strike's bolt: its pixels (index, core and glow weights) and the sky glow's column and row factors, built
  // once per strike and size (strike_key_); bolt_core_/bolt_glow_ are work maps over the panel only (made at the first
  // strike), zero outside the last bolt, whose map indices bolt_touched_ holds. shapes_, halo_ and dist_ too are made
  // only when effects are drawn.
  struct BoltPx {
    uint32_t i;
    float core, glow;
  };
  std::vector<BoltPx> bolt_px_;
  std::vector<BoltSeg> bolt_segs_;
  std::vector<size_t> bolt_touched_;
  std::vector<float> bolt_core_, bolt_glow_, sky_col_, sky_row_;
  double strike_key_[6] = {-1, -1, -1, -1, -1, -1};
  // The clouds' tileable texture (built once) and this frame's column and row indices into it, two layers.
  static constexpr int kCloudTile = 256;
  std::vector<uint8_t> cloud_;
  // (cloud_w*: the sub-texel position, 0..255, for the bilinear sample, so the drift is smooth at any scale.)
  std::vector<int> cloud_cx_, cloud_cx2_, cloud_cy_, cloud_cy2_, cloud_wx_, cloud_wx2_, cloud_wy_, cloud_wy2_;
  // The bolt's work buffers (BuildBolt), kept from strike to strike.
  BoltWork bolt_work_;
  // The body background pixels within kHaloPx of text (halo_ 0), each frame held to the text's contrast.
  std::vector<uint32_t> near_px_;
  // This frame's background colours by cloud density (64) and sky light (32), far from text and near it.
  std::vector<uint32_t> lut_far_, lut_near_;
  double border_key_[4] = {};  // width, height, scale, radius the list was built for
  // Reused text buffers (no allocation per frame once they have grown).
  std::vector<RowPlan> rows_;
  std::wstring wtmp_, hints_, desc_, cut_, version_w_;
  int w_ = 0, h_ = 0;
  double font_scale_ = 0;       // the scale the fonts were made for
  Metrics m_;

  // Motion.
  bool hl_valid_ = false;
  int hl_page_ = -1;
  size_t hl_depth_ = 0;
  double hl_scale_ = 0;
  double hl_from_ = 0, hl_to_ = 0;  // panel y of the highlight's row slot
  uint64_t hl_start_ = 0;
  std::optional<uint64_t> last_ms_;
  bool fading_ = false;
  uint64_t fade_start_ = 0;
  bool animating_ = false;
  int hl_top_ = -1;
};

}  // namespace leonida
