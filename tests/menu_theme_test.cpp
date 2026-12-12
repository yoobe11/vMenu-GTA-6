// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>

#include "mood.h"
#include "theme.h"

using namespace leonida;

TEST(MenuTheme, DefaultsWhenTheFileIsMissing) {
  std::string problems;
  const Theme t = LoadTheme("no-such-dir/config.json", &problems);
  EXPECT_EQ(t.title, "Yoobe Menu");
  EXPECT_EQ(t.header, DefaultTheme().header);
  EXPECT_FALSE(t.right);
  EXPECT_EQ(t.rows, 16);
  EXPECT_TRUE(problems.empty());
}

TEST(MenuTheme, TheSampleConfigHasNoMenuKeysSoDefaultsStay) {
  const Theme t = LoadTheme(std::filesystem::path(LEONIDA_TEST_DATA) / "config.json");
  EXPECT_EQ(t.header, DefaultTheme().header);
  EXPECT_EQ(t.panel_alpha, DefaultTheme().panel_alpha);
}

TEST(MenuTheme, OverridesAreAppliedAndUnknownKeysIgnored) {
  // The sample config's shape plus the menu keys.
  const char* json = R"({
    "godMode": true, "viewCameraFOV": 65, "unknownFutureKey": 7,
    "menuHeaderColour": "#c0392b", "menuHighlightColour": "00FF80",
    "menuOpacity": 200, "menuCorner": "right", "menuRows": 10, "menuMargin": 40,
    "menuTitle": "Leonida \u00b7 PC"
  })";
  std::string problems;
  const Theme t = ParseTheme(json, &problems);
  EXPECT_EQ(t.header, (Rgb{0xC0, 0x39, 0x2B}));
  EXPECT_EQ(t.header_to, t.header);  // a user's header colour is the whole band: no gradient
  EXPECT_EQ(t.highlight, (Rgb{0x00, 0xFF, 0x80}));
  EXPECT_EQ(t.highlight_to, t.highlight);  // and the accent too
  EXPECT_EQ(t.panel_alpha, 200);
  EXPECT_TRUE(t.right);
  EXPECT_EQ(t.rows, 10);
  EXPECT_EQ(t.margin, 40);
  EXPECT_EQ(t.title, "Leonida \xC2\xB7 PC");
  EXPECT_EQ(t.panel, DefaultTheme().panel);  // untouched
  EXPECT_TRUE(problems.empty()) << problems;
}

TEST(MenuTheme, BadValuesKeepTheDefaultAndAreReported) {
  std::string problems;
  const Theme t = ParseTheme(R"({"menuHeaderColour": "blue", "menuOpacity": 999, "menuRows": 1, "menuCorner": "middle"})",
                             &problems);
  EXPECT_EQ(t.header, DefaultTheme().header);
  EXPECT_EQ(t.panel_alpha, DefaultTheme().panel_alpha);
  EXPECT_EQ(t.rows, 16);
  EXPECT_FALSE(t.right);
  EXPECT_NE(problems.find("menuHeaderColour"), std::string::npos);
  EXPECT_NE(problems.find("menuOpacity"), std::string::npos);
  EXPECT_NE(problems.find("menuRows"), std::string::npos);
  EXPECT_NE(problems.find("menuCorner"), std::string::npos);
}

TEST(MenuTheme, GarbageJsonGivesDefaults) {
  std::string problems;
  const Theme t = ParseTheme("not json {", &problems);
  EXPECT_EQ(t.header, DefaultTheme().header);
  EXPECT_FALSE(problems.empty());
}

TEST(MenuTheme, MetricsAndOrigin) {
  const Theme t = DefaultTheme();
  EXPECT_DOUBLE_EQ(ScaleForClient(1080), 1.0);
  EXPECT_DOUBLE_EQ(ScaleForClient(100), 0.6);
  EXPECT_DOUBLE_EQ(ScaleForClient(99999), 3.0);
  const Metrics m = ComputeMetrics(t, 1.0, 40);
  EXPECT_EQ(m.rows, 16);  // capped at theme.rows
  EXPECT_EQ(m.panel_w, 440);
  EXPECT_EQ(m.row_h, 34);
  // Header, rows, description box and footer, top to bottom, with nothing overlapping.
  EXPECT_GE(m.rows_y, m.header_h);
  EXPECT_GE(m.desc_y, m.rows_y + 16 * m.row_h);
  EXPECT_EQ(m.footer_y, m.desc_y + m.desc_h);
  EXPECT_EQ(m.panel_h, m.footer_y + m.footer_h);
  // The buffer is the panel plus the shadow margin on every side.
  EXPECT_GT(m.shadow, 0);
  EXPECT_EQ(m.width, m.panel_w + 2 * m.shadow);
  EXPECT_EQ(m.height, m.panel_h + 2 * m.shadow);
  EXPECT_EQ(ComputeMetrics(t, 1.0, 0).rows, 1);  // an empty page still draws its hint row
  EXPECT_LT(ComputeMetrics(t, 1.0, 0).height, m.height);
  EXPECT_EQ(ComputeMetrics(t, 2.0, 40).panel_w, 880);
  // The visible panel keeps the margin from its corner; the buffer starts the shadow margin before it.
  const Point l = PanelOrigin(t, m, 1920, 1080);
  EXPECT_EQ(l.x + m.shadow, t.margin);
  EXPECT_EQ(l.y + m.shadow, t.margin);
  Theme r = t;
  r.right = true;
  EXPECT_EQ(PanelOrigin(r, m, 1920, 1080).x + m.shadow, 1920 - m.panel_w - t.margin);
}

TEST(MenuTheme, TheDefaultIsTheSunsetPalette) {
  const Theme t = DefaultTheme();
  EXPECT_EQ(t.title, "Yoobe Menu");
  EXPECT_EQ(t.header, (Rgb{0xCF, 0x26, 0x68}));     // deep sunset pink ...
  EXPECT_EQ(t.header_to, (Rgb{0xB9, 0x47, 0x0F}));  // ... to burnt orange
  EXPECT_EQ(t.panel, (Rgb{0x1A, 0x10, 0x30}));      // deep plum / navy
  EXPECT_EQ(t.highlight, (Rgb{0xFF, 0x4F, 0x8B}));
  EXPECT_EQ(t.highlight_to, (Rgb{0xFF, 0x9A, 0x3D}));
  EXPECT_EQ(t.pill, (Rgb{0x9E, 0x2A, 0x62}));
  EXPECT_EQ(t.pill_to, (Rgb{0xA1, 0x4A, 0x22}));
  EXPECT_EQ(t.text, (Rgb{0xF1, 0xEA, 0xF7}));
  EXPECT_EQ(t.dim, (Rgb{0xA4, 0x97, 0xBA}));
  EXPECT_EQ(t.panel_alpha, 240);
  EXPECT_EQ(PaletteTheme(Palette::Sunset).header, t.header);
}

// The menu-look colours, kept as data for Phase 2's "Menu theme: Classic".
TEST(MenuTheme, TheClassicPaletteIsTheMenuLookBlue) {
  const Theme t = PaletteTheme(Palette::Classic);
  EXPECT_EQ(t.panel, (Rgb{0x12, 0x15, 0x1B}));
  EXPECT_EQ(t.header, (Rgb{0x18, 0x1C, 0x24}));
  EXPECT_EQ(t.header_to, t.header);
  EXPECT_EQ(t.highlight, (Rgb{0x2E, 0x7B, 0xE0}));
  EXPECT_EQ(t.highlight_to, t.highlight);
  EXPECT_EQ(t.text, (Rgb{0xE8, 0xEA, 0xEE}));
  EXPECT_EQ(t.dim, (Rgb{0x8A, 0x90, 0x9C}));
  EXPECT_EQ(t.header_dim, t.dim);
  EXPECT_EQ(t.pill, (Rgb{0x1A, 0x34, 0x56}));  // 30% of the blue over the panel
  EXPECT_EQ(t.pill_to, t.pill);
  EXPECT_EQ(t.title, DefaultTheme().title);
  EXPECT_EQ(t.panel_alpha, 240);
}

TEST(MenuTheme, AColourKeyOverridesOnlyItsPartOfThePalette) {
  const Theme s = ParseTheme(R"({"menuPanelColour": "#101010"})");
  EXPECT_EQ(s.panel, (Rgb{0x10, 0x10, 0x10}));
  EXPECT_EQ(s.header, DefaultTheme().header);  // the rest stays Sunset
  EXPECT_EQ(s.header_to, DefaultTheme().header_to);
  EXPECT_EQ(s.highlight_to, DefaultTheme().highlight_to);
  EXPECT_EQ(s.pill, DefaultTheme().pill);  // Sunset's own selected-row fill stays
  // A user's accent: the selected row's fill follows it (the menu-look blend), over the final panel colour.
  const Theme u = ParseTheme(R"({"menuHighlightColour": "#00FF80", "menuPanelColour": "#000000"})");
  EXPECT_EQ(u.pill, Lerp(Rgb{0, 0, 0}, Rgb{0x00, 0xFF, 0x80}, 0.30));
  EXPECT_EQ(u.pill_to, u.pill);
  EXPECT_EQ(u.header, DefaultTheme().header);
  const Theme c = ParseTheme(R"({"menuHighlightColour": "#00FF80"})", nullptr, Palette::Classic);
  EXPECT_EQ(c.highlight, (Rgb{0x00, 0xFF, 0x80}));
  EXPECT_EQ(c.highlight_to, c.highlight);
  EXPECT_EQ(c.header, PaletteTheme(Palette::Classic).header);  // over Classic, the rest stays Classic
  EXPECT_EQ(ParseTheme(R"({"menuPanelColour": "#000000"})", nullptr, Palette::Classic).pill,
            Lerp(Rgb{0, 0, 0}, Rgb{0x2E, 0x7B, 0xE0}, 0.30));  // Classic's fill always follows panel and accent
  EXPECT_EQ(ParseTheme("not json", nullptr, Palette::Classic).panel, PaletteTheme(Palette::Classic).panel);
  EXPECT_EQ(LoadTheme("no-such-dir/config.json", nullptr, Palette::Classic).highlight, (Rgb{0x2E, 0x7B, 0xE0}));
}

TEST(MenuTheme, LerpAndTheGradients) {
  const Rgb a{0, 100, 200}, b{100, 200, 0};
  EXPECT_EQ(Lerp(a, b, 0), a);
  EXPECT_EQ(Lerp(a, b, 1), b);
  EXPECT_EQ(Lerp(a, b, 0.5), (Rgb{50, 150, 100}));
  EXPECT_EQ(Lerp(a, b, -3), a);  // clamped
  EXPECT_EQ(Lerp(a, b, 7), b);
  const Theme t = DefaultTheme();
  EXPECT_EQ(HeaderAt(t, 0), t.header);
  EXPECT_EQ(HeaderAt(t, 1), t.header_to);
  EXPECT_EQ(AccentAt(t, 0), t.highlight);
  EXPECT_EQ(AccentAt(t, 1), t.highlight_to);
}

TEST(MenuTheme, WcagContrast) {
  const Rgb black{0, 0, 0}, white{255, 255, 255};
  EXPECT_DOUBLE_EQ(RelativeLuminance(black), 0.0);
  EXPECT_NEAR(RelativeLuminance(white), 1.0, 1e-12);
  EXPECT_NEAR(ContrastRatio(black, white), 21.0, 1e-9);
  EXPECT_NEAR(ContrastRatio(white, black), 21.0, 1e-9);  // order does not matter
  EXPECT_DOUBLE_EQ(ContrastRatio(white, white), 1.0);
  // Known values: #777777 on white is 4.48:1 (just under AA), #767676 4.54:1 (just over).
  EXPECT_NEAR(ContrastRatio(Rgb{0x77, 0x77, 0x77}, white), 4.48, 0.01);
  EXPECT_NEAR(ContrastRatio(Rgb{0x76, 0x76, 0x76}, white), 4.54, 0.01);
  EXPECT_NEAR(RelativeLuminance(Rgb{255, 0, 0}), 0.2126, 1e-9);
}

// The title is white on the Sunset header band: at least 4.5:1 on every column of the band, also with the band
// at its default opacity over a white game frame (the worst background). The breadcrumb's tint is held to 4.5:1 on
// the opaque band, and the selected row's text to 4.5:1 on the pill.
TEST(MenuTheme, SunsetTextKeepsItsContrast) {
  const Theme t = DefaultTheme();
  const Rgb white{255, 255, 255};
  ASSERT_EQ(t.highlight_text, white);
  const int w = ComputeMetrics(t, 1.0, 16).panel_w;
  const double a = t.panel_alpha / 255.0;
  for (int x = 0; x < w; ++x) {
    const Rgb band = HeaderAt(t, (x + 0.5) / w);
    EXPECT_GE(ContrastRatio(t.highlight_text, band), 4.5) << x;
    auto over_white = [&](uint8_t v) { return uint8_t(std::lround(v * a + 255 * (1 - a))); };
    const Rgb seen{over_white(band.r), over_white(band.g), over_white(band.b)};
    EXPECT_GE(ContrastRatio(t.highlight_text, seen), 4.5) << x;
    EXPECT_GE(ContrastRatio(t.header_dim, band), 4.5) << x;
    const Rgb pill = Lerp(t.pill, t.pill_to, (x + 0.5) / w);
    EXPECT_GE(ContrastRatio(t.highlight_text, pill), 4.5) << x;
  }
  EXPECT_GE(ContrastRatio(t.text, t.panel), 7.0);
  EXPECT_GE(ContrastRatio(t.dim, t.panel), 4.5);
}

TEST(MenuTheme, SplitRowAShortValueLeavesTheLabelAllTheRoom) {
  const RowSplit s = SplitRow(400, 16, 120, 40);
  EXPECT_EQ(s.value_w, 40);
  EXPECT_EQ(s.label_w, 400 - 16 - 40);
}

TEST(MenuTheme, SplitRowCapsALongValue) {
  const RowSplit s = SplitRow(400, 16, 300, 1000);  // both long: the value gets about 55%
  EXPECT_EQ(s.value_w, (400 - 16) * 55 / 100);
  EXPECT_EQ(s.label_w, 400 - 16 - s.value_w);
  const RowSplit t = SplitRow(400, 16, 60, 1000);  // a short label: the value takes what the label leaves
  EXPECT_EQ(t.label_w, 60);
  EXPECT_EQ(t.value_w, 400 - 16 - 60);
}

TEST(MenuTheme, SplitRowWithNoValueGivesTheLabelEverything) {
  const RowSplit s = SplitRow(400, 16, 900, 0);
  EXPECT_EQ(s.label_w, 400);
  EXPECT_EQ(s.value_w, 0);
}

TEST(MenuTheme, SplitRowNeverOverlaps) {
  for (int inner : {0, 50, 200, 392})
    for (int label : {0, 10, 150, 390, 2000})
      for (int value : {1, 30, 150, 390, 2000}) {
        const RowSplit s = SplitRow(inner, 16, label, value);
        EXPECT_GE(s.label_w, 0);
        EXPECT_GE(s.value_w, 0);
        EXPECT_LE(s.value_w, value);  // never more than it needs
        if (inner >= 16) EXPECT_LE(s.label_w + 16 + s.value_w, inner) << inner << " " << label << " " << value;
        // Each side fits whole when both fit.
        if (label + 16 + value <= inner) {
          EXPECT_GE(s.label_w, label);
          EXPECT_EQ(s.value_w, value);
        }
      }
}

TEST(MenuTheme, ANulAfterANumberIsASyntaxError) {
  std::string problems;
  const std::string json("{\"menuRows\": 10\0}", 17);
  ParseTheme(json, &problems);
  EXPECT_NE(problems.find("not valid JSON"), std::string::npos) << problems;
}

// The live theme: the user's colour keys, read once, go over a mood's colours each frame, each over its own part.
TEST(MenuTheme, ColourKeysOverrideTheLiveThemesParts) {
  const auto obj = json::ParseObject(R"({"menuHighlightColour": "#2E7BE0", "menuPanelColour": "bad",
                                         "menuTextColour": "#FFFFFF", "menuTitle": "Mine"})");
  ASSERT_TRUE(obj);
  const ColourKeys keys = ColourKeysFromConfig(*obj);
  EXPECT_FALSE(keys.header);
  EXPECT_FALSE(keys.panel);  // malformed: left out, as ThemeFromConfig keeps the default
  ASSERT_TRUE(keys.text);
  ASSERT_TRUE(keys.highlight);
  Theme live = ThemeFromConfig(*obj);  // the title and sizes come from the start-up theme
  const Theme night = MoodPalette(Mood::Night);
  CopyColours(live, night);
  ApplyColourKeys(live, keys);
  EXPECT_EQ(live.title, "Mine");
  EXPECT_EQ(live.header, night.header);  // not set by the user: the mood's
  EXPECT_EQ(live.panel, night.panel);
  EXPECT_EQ(live.text, (Rgb{0xFF, 0xFF, 0xFF}));
  EXPECT_EQ(live.highlight, (Rgb{0x2E, 0x7B, 0xE0}));
  EXPECT_EQ(live.highlight_to, live.highlight);  // the whole accent: no gradient
  EXPECT_EQ(live.pill, Lerp(night.panel, live.highlight, 0.30));  // the fill follows the user's accent
  // The same keys through ThemeFromConfig give the same parts over Sunset.
  const Theme fixed = ThemeFromConfig(*obj);
  Theme sunset = PaletteTheme(Palette::Sunset);
  ApplyColourKeys(sunset, keys);
  EXPECT_EQ(sunset.highlight, fixed.highlight);
  EXPECT_EQ(sunset.pill, fixed.pill);
  EXPECT_EQ(sunset.text, fixed.text);
}
