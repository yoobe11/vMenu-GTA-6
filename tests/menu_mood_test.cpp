// SPDX-License-Identifier: GPL-3.0-or-later
// The live theme's pure logic (menu/mood.h): weather classes, the mood's priority, the blend, the seeded lightning,
// the border effects and the settings' levels; the palettes' contrast in every mood; the snapshot reader.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <string_view>
#include <vector>

#include "hashes.h"
#include "invoke.h"
#include "mood.h"
#include "mood_read.h"
#include "theme.h"
#include "world.h"

using namespace leonida;

namespace {

MoodInputs Weather(uint32_t hash, float rain = 0, int hour = 12) {
  MoodInputs in;
  in.weather_ok = true;
  in.weather = hash;
  in.rain_ok = true;
  in.rain = rain;
  in.hour = hour;
  in.health = in.max_health = 200;
  return in;
}
uint32_t Hash(const char* label) {
  for (const auto& w : features::kLeonidaWeathers)
    if (std::string_view(w.label) == label) return w.hash;
  ADD_FAILURE() << label;
  return 0;
}
constexpr uint32_t kUnknown = 0x12345678u;

}  // namespace

TEST(MenuMood, EveryLeonidaWeatherHasItsClass) {
  const std::pair<const char*, WeatherClass> want[] = {
      {"Sunny", WeatherClass::Sunny},  {"Clear", WeatherClass::Sunny},       {"Clouds", WeatherClass::Clouds},
      {"Overcast", WeatherClass::Clouds}, {"Dark overcast", WeatherClass::Clouds}, {"Misty", WeatherClass::Fog},
      {"Fog", WeatherClass::Fog},      {"Drizzle", WeatherClass::Rain},      {"Shower", WeatherClass::Rain},
      {"Rain", WeatherClass::Rain},    {"Thunder", WeatherClass::Storm},     {"Thunderstorm", WeatherClass::Storm},
      {"Hurricane", WeatherClass::Storm}, {"Sandstorm", WeatherClass::Storm}};
  ASSERT_EQ(std::size(want), std::size(features::kLeonidaWeathers));
  for (const auto& [label, cls] : want) EXPECT_EQ(ClassifyWeather(Weather(Hash(label))), cls) << label;
  EXPECT_EQ(ClassifyWeather(Weather(0xfa4d667fu)), WeatherClass::Storm);  // Worldsmith's thunderstorm read-back
}

TEST(MenuMood, AnUnknownWeatherFallsBackOnTheRainLevel) {
  EXPECT_EQ(ClassifyWeather(Weather(kUnknown, 0.0f)), WeatherClass::Sunny);
  EXPECT_EQ(ClassifyWeather(Weather(kUnknown, 0.049f)), WeatherClass::Sunny);
  EXPECT_EQ(ClassifyWeather(Weather(kUnknown, 0.06f)), WeatherClass::Rain);
  EXPECT_EQ(ClassifyWeather(Weather(kUnknown, 0.5f)), WeatherClass::Rain);
  EXPECT_EQ(ClassifyWeather(Weather(kUnknown, 0.51f)), WeatherClass::Storm);
  MoodInputs unread = Weather(Hash("Thunder"), 0.8f);
  unread.weather_ok = false;  // a refused read: the rain level alone
  EXPECT_EQ(ClassifyWeather(unread), WeatherClass::Storm);
  unread.rain_ok = false;
  EXPECT_EQ(ClassifyWeather(unread), WeatherClass::Sunny);
  // A dry weather turning to rain (the change between two weathers): rain.
  EXPECT_EQ(ClassifyWeather(Weather(Hash("Clouds"), 0.3f)), WeatherClass::Rain);
  EXPECT_EQ(ClassifyWeather(Weather(Hash("Clouds"), 0.2f)), WeatherClass::Clouds);
}

TEST(MenuMood, TheMoodFollowsThePriority) {
  MoodInputs in = Weather(Hash("Thunderstorm"), 0.9f, 23);
  in.wanted = 2;
  in.health = 10;
  EXPECT_EQ(ChooseMood(in), Mood::Wanted);  // wanted > low health
  in.wanted = 0;
  EXPECT_EQ(ChooseMood(in), Mood::LowHealth);  // low health > storm
  in.health = 200;
  EXPECT_EQ(ChooseMood(in), Mood::Storm);  // storm > night
  EXPECT_EQ(ChooseMood(Weather(Hash("Rain"), 0.4f, 23)), Mood::Rain);
  EXPECT_EQ(ChooseMood(Weather(Hash("Fog"), 0, 23)), Mood::Fog);
  EXPECT_EQ(ChooseMood(Weather(Hash("Overcast"), 0, 23)), Mood::Clouds);
  EXPECT_EQ(ChooseMood(Weather(Hash("Sunny"), 0, 23)), Mood::Night);  // night > sunny
  EXPECT_EQ(ChooseMood(Weather(Hash("Sunny"), 0, 12)), Mood::Sunny);
  // The border moods leave the colours to the weather and the clock.
  in.wanted = 3;
  EXPECT_EQ(AmbientMood(in), Mood::Storm);
}

TEST(MenuMood, NightIsNineInTheEveningToFiveInTheMorning) {
  for (int h = 0; h < 24; ++h)
    EXPECT_EQ(ChooseMood(Weather(Hash("Clear"), 0, h)), (h >= 21 || h < 5) ? Mood::Night : Mood::Sunny) << h;
  EXPECT_EQ(ChooseMood(Weather(Hash("Clear"), 0, -1)), Mood::Sunny);  // the clock not read
}

TEST(MenuMood, LowHealthIsBelowThirtyPercent) {
  MoodInputs in = Weather(Hash("Sunny"));
  in.max_health = 200;
  in.health = 60;
  EXPECT_EQ(ChooseMood(in), Mood::Sunny);  // exactly 30%
  in.health = 59;
  EXPECT_EQ(ChooseMood(in), Mood::LowHealth);
  in.health = 0;
  in.max_health = 0;  // not read: never low
  EXPECT_EQ(ChooseMood(in), Mood::Sunny);
}

// Every mood keeps the Sunset palette's contrast: white on the band and the pill, the breadcrumb on the band, text,
// dim, footer hints and the description on the panel. All at least 4.5:1.
TEST(MenuMood, EveryMoodPaletteKeepsTheContrast) {
  for (const Mood m : {Mood::Sunny, Mood::Clouds, Mood::Fog, Mood::Rain, Mood::Storm, Mood::Night}) {
    const Theme t = MoodPalette(m);
    for (int i = 0; i <= 100; ++i) {
      const double f = i / 100.0;
      EXPECT_GE(ContrastRatio(t.highlight_text, HeaderAt(t, f)), 4.5) << MoodName(m) << " band at " << f;
      EXPECT_GE(ContrastRatio(t.header_dim, HeaderAt(t, f)), 4.5) << MoodName(m) << " breadcrumb at " << f;
      EXPECT_GE(ContrastRatio(t.highlight_text, Lerp(t.pill, t.pill_to, f)), 4.5) << MoodName(m) << " pill at " << f;
      EXPECT_GE(ContrastRatio(t.text, Lerp(t.pill, t.pill_to, f)), 4.5) << MoodName(m) << " label on pill at " << f;
    }
    EXPECT_GE(ContrastRatio(t.text, t.panel), 4.5) << MoodName(m);
    EXPECT_GE(ContrastRatio(t.dim, t.panel), 4.5) << MoodName(m);
    EXPECT_GE(ContrastRatio(FooterHintColour(t), t.panel), 4.5) << MoodName(m);
    EXPECT_GE(ContrastRatio(Lerp(t.dim, t.text, 0.25), t.panel), 4.5) << MoodName(m);
    // The accent (switches, slider fills) stands out from the panel.
    EXPECT_GE(ContrastRatio(t.highlight, t.panel), 3.0) << MoodName(m);
    EXPECT_GE(ContrastRatio(t.highlight_to, t.panel), 3.0) << MoodName(m);
  }
  // Mid-blend too: any mix of two moods.
  const Mood all[] = {Mood::Sunny, Mood::Clouds, Mood::Fog, Mood::Rain, Mood::Storm, Mood::Night};
  for (const Mood a : all)
    for (const Mood b : all)
      for (const double f : {0.25, 0.5, 0.75}) {
        const Theme t = LerpColours(MoodPalette(a), MoodPalette(b), f);
        EXPECT_GE(ContrastRatio(t.dim, t.panel), 4.5) << MoodName(a) << "/" << MoodName(b);
        EXPECT_GE(ContrastRatio(FooterHintColour(t), t.panel), 4.5) << MoodName(a) << "/" << MoodName(b);
        for (int i = 0; i <= 10; ++i) {
          EXPECT_GE(ContrastRatio(t.highlight_text, HeaderAt(t, i / 10.0)), 4.5) << MoodName(a) << "/" << MoodName(b);
          EXPECT_GE(ContrastRatio(t.highlight_text, Lerp(t.pill, t.pill_to, i / 10.0)), 4.5);
        }
      }
}

TEST(MenuMood, FooterHintsReachFourAndAHalf) {
  for (const Palette p : {Palette::Sunset, Palette::Classic}) {
    const Theme t = PaletteTheme(p);
    EXPECT_GE(ContrastRatio(FooterHintColour(t), t.panel), 4.5);
  }
}

TEST(MenuMood, TheMoodsBlendOverOneAndAHalfSeconds) {
  MoodEngine e;
  e.SetInputs(Weather(Hash("Sunny")), 0);
  MoodFrame f = e.Update(0, EffectsLevel::Off, false);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Sunny).panel);  // the first frame snaps
  EXPECT_FALSE(f.animating);
  e.SetInputs(Weather(Hash("Thunder"), 0.9f), 1000);
  f = e.Update(1000, EffectsLevel::Off, false);
  EXPECT_EQ(f.mood, Mood::Storm);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Sunny).panel);  // the blend starts here
  EXPECT_TRUE(f.animating);
  e.SetInputs(Weather(Hash("Thunder"), 0.9f), 1700);
  f = e.Update(1750, EffectsLevel::Off, false);  // half way
  EXPECT_NE(f.colours.panel, MoodPalette(Mood::Sunny).panel);
  EXPECT_NE(f.colours.panel, MoodPalette(Mood::Storm).panel);
  EXPECT_TRUE(f.animating);
  e.SetInputs(Weather(Hash("Thunder"), 0.9f), 2400);
  f = e.Update(2499, EffectsLevel::Off, false);
  EXPECT_TRUE(f.animating);
  f = e.Update(2500, EffectsLevel::Off, false);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Storm).panel);
  EXPECT_EQ(f.colours.highlight, MoodPalette(Mood::Storm).highlight);
  EXPECT_FALSE(f.animating);  // Off: no motion once blended
  EXPECT_EQ(f.fx.rain, 0);
  EXPECT_EQ(f.fx.lightning, 0);
}

TEST(MenuMood, AStaleSnapshotFadesBackToTheDefault) {
  MoodEngine e;
  e.SetInputs(Weather(Hash("Fog")), 0);
  EXPECT_EQ(e.Update(0, EffectsLevel::Off, false).colours.panel, MoodPalette(Mood::Fog).panel);
  EXPECT_EQ(e.Update(1000, EffectsLevel::Off, false).mood, Mood::Fog);  // 1 s old: still fresh
  MoodFrame f = e.Update(1001, EffectsLevel::Off, false);               // older: back to the default
  EXPECT_EQ(f.mood, Mood::Sunny);
  EXPECT_TRUE(f.animating);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Fog).panel);
  f = e.Update(2501, EffectsLevel::Off, false);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Sunny).panel);
  // A read stamped just after the overlay's `now` counts as fresh.
  e.SetInputs(Weather(Hash("Fog")), 2600);
  EXPECT_EQ(e.Update(2590, EffectsLevel::Off, false).mood, Mood::Fog);
}

TEST(MenuMood, OpeningAgainShowsTheLastMoodAtOnce) {
  MoodEngine e;
  e.SetInputs(Weather(Hash("Rain"), 0.4f), 0);
  e.Update(0, EffectsLevel::Off, false);
  e.Reset(60000);  // the menu opened again a minute later: the last read is old
  MoodFrame f = e.Update(60000, EffectsLevel::Off, false);
  EXPECT_EQ(f.mood, Mood::Rain);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Rain).panel);  // no blend from sunny
  EXPECT_FALSE(f.animating);
  e.SetInputs(Weather(Hash("Rain"), 0.4f), 60250);  // the first new read agrees: nothing moves
  f = e.Update(60300, EffectsLevel::Off, false);
  EXPECT_FALSE(f.animating);
}

TEST(MenuMood, TheLightningIsSeededAndDeterministic) {
  LightningScheduler a(42), b(42), c(7);
  a.Start(0);
  b.Start(0);
  c.Start(0);
  EXPECT_EQ(a.next_strike(), b.next_strike());
  std::vector<uint64_t> sa, sb, sc;
  for (uint64_t t = 0; t <= 120000; t += 16) {
    EXPECT_EQ(a.Brightness(t, true), b.Brightness(t, true));
    c.Brightness(t, true);
    if (sa.empty() || sa.back() != a.last_strike()) sa.push_back(a.last_strike());
    if (sc.empty() || sc.back() != c.last_strike()) sc.push_back(c.last_strike());
  }
  ASSERT_GT(sa.size(), 10u);  // 4 to 12 s apart over 2 minutes
  for (size_t i = 2; i < sa.size(); ++i) {
    EXPECT_GE(sa[i] - sa[i - 1], LightningScheduler::kMinGapMs);
    EXPECT_LE(sa[i] - sa[i - 1], LightningScheduler::kMaxGapMs);
  }
  EXPECT_NE(sa, sc);  // another seed, other strikes
  EXPECT_GE(a.next_strike() - a.last_strike(), LightningScheduler::kMinGapMs);
}

TEST(MenuMood, LightningFlickersOnlyWithFlashingEffects) {
  // Flashing: the strike, a dark gap, the re-strike on the same path, an afterglow, all gone by kStrikeMs.
  EXPECT_EQ(LightAt(0, true, false).bolt, 1.0);
  EXPECT_LT(LightAt(60, true, false).bolt, 0.2);
  EXPECT_GT(LightAt(120, true, false).bolt, 0.8);
  EXPECT_GT(LightAt(300, true, false).sky, 0.1);  // the afterglow
  EXPECT_LT(LightAt(300, true, false).bolt, LightAt(150, true, false).bolt);
  EXPECT_EQ(LightAt(kStrikeMs, true, false).sky, 0.0);
  // Without: one slow rise (~0.4 s) and a slower fall (~0.8 s), lower, never a second rise (the bolt and the sky
  // alike), never a sharp step.
  for (const bool sheet : {false, true}) {
    double prev_b = 0, prev_s = 0, peak = 0;
    bool falling = false;
    for (uint64_t t = 0; t <= kStrikeMs; t += 5) {
      const StrikeLight l = LightAt(t, false, sheet);
      EXPECT_LE(l.bolt, 0.45);
      EXPECT_LE(l.sky, 0.35);
      peak = std::max(peak, std::max(l.bolt, l.sky));
      if (l.bolt < prev_b - 1e-9 || l.sky < prev_s - 1e-9) falling = true;
      if (falling) {
        EXPECT_LE(l.bolt, prev_b + 1e-9) << t;
        EXPECT_LE(l.sky, prev_s + 1e-9) << t;
      }
      EXPECT_LE(std::abs(l.bolt - prev_b), 0.03) << t;  // 5 ms apart: soft
      EXPECT_LE(std::abs(l.sky - prev_s), 0.03) << t;
      prev_b = l.bolt;
      prev_s = l.sky;
    }
    EXPECT_GT(peak, 0.25) << sheet;
    const double top = LightAt(400, false, sheet).sky;
    EXPECT_LT(LightAt(100, false, sheet).sky, 0.5 * top) << sheet;  // a slow rise
    EXPECT_GT(LightAt(800, false, sheet).sky, 0.2 * top) << sheet;  // and a slow fall
    EXPECT_EQ(LightAt(kStrikeMs, false, sheet).sky, 0.0);
  }
  // A sheet flash: no bolt at all, a faint sky.
  for (uint64_t t = 0; t < kStrikeMs; t += 10) {
    EXPECT_EQ(LightAt(t, true, true).bolt, 0.0);
    EXPECT_LE(LightAt(t, true, true).sky, 0.45);
  }
}

// Every strike gets a new shape from the seeded sequence; some are sheet flashes.
TEST(MenuMood, StrikesHaveTheirOwnShapesAndSomeAreSheets) {
  LightningScheduler a(42), b(42);
  std::vector<uint32_t> seeds;
  int sheets = 0;
  for (uint64_t t = 0; t <= 400000; t += 16) {
    a.Light(t, true);
    b.Light(t, true);
    EXPECT_EQ(a.strike_seed(), b.strike_seed());
    if (a.strike_seed() && (seeds.empty() || seeds.back() != a.strike_seed())) {
      seeds.push_back(a.strike_seed());
      sheets += a.sheet();
    }
  }
  ASSERT_GT(seeds.size(), 30u);
  EXPECT_GT(sheets, 2);
  EXPECT_LT(sheets, int(seeds.size()) / 2);
}

// The bolt: the same seed, the same bolt; a jagged channel with 1 to 3 forks, inside the area, thin.
TEST(MenuMood, TheBoltIsSeededJaggedAndForked) {
  std::vector<BoltSeg> a, b, c;
  BuildBolt(1234, 400, 60, 480, 1.0, a);
  BuildBolt(1234, 400, 60, 480, 1.0, b);
  BuildBolt(99, 400, 60, 480, 1.0, c);
  ASSERT_GT(a.size(), 40u);
  ASSERT_EQ(a.size(), b.size());
  for (size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(a[i].x0, b[i].x0);
    EXPECT_EQ(a[i].y1, b[i].y1);
  }
  bool differs = a.size() != c.size();
  for (size_t i = 0; !differs && i < a.size(); ++i) differs = a[i].x0 != c[i].x0;
  EXPECT_TRUE(differs);
  for (const uint32_t seed : {1u, 7u, 1234u, 0xDEADBEEFu, 0x594F4F42u}) {
    BuildBolt(seed, 400, 60, 480, 1.0, a);
    int thick = 0, forks = 0;
    double turns = 0;
    for (size_t i = 0; i < a.size(); ++i) {
      const BoltSeg& g = a[i];
      EXPECT_GE(g.x0, 1);
      EXPECT_LE(g.x0, 399);
      EXPECT_LE(g.y0, 480);
      EXPECT_GE(g.y0, 60 - 12);  // from just behind the header
      EXPECT_LE(g.half_width, 1.0f);  // the core: about 1 to 2 px at 1080p
      if (g.half_width > 0.6f) ++thick;
      if (i > 0 && (g.x0 != a[i - 1].x1 || g.y0 != a[i - 1].y1)) ++forks;  // a new piece starts elsewhere
      if (i > 0) {
        const double d0 = std::atan2(a[i - 1].y1 - a[i - 1].y0, a[i - 1].x1 - a[i - 1].x0);
        const double d1 = std::atan2(g.y1 - g.y0, g.x1 - g.x0);
        turns += std::abs(d1 - d0);
      }
    }
    EXPECT_GT(thick, 20) << seed;  // the main channel
    EXPECT_GE(forks, 1) << seed;
    EXPECT_LE(forks, 4) << seed;   // 1 to 3 forks, and maybe a fork of the first
    EXPECT_GT(turns / double(a.size()), 0.15) << seed;  // jagged, not straight
  }
}

// The rain's layers: the storm's are denser than the rain mood's; near drops are longer, faster and brighter.
TEST(MenuMood, TheRainLayersFollowTheMood) {
  const RainSpec storm = RainFor(true), rain = RainFor(false);
  for (const RainSpec* r : {&storm, &rain}) {
    EXPECT_GT(r->front.len_min, r->back.len_max);
    EXPECT_GT(r->front.speed, r->back.speed);
    EXPECT_GT(r->front.alpha, r->back.alpha);
  }
  for (const double scale : {1.0, 2.0}) {
    EXPECT_GT(RainDropCount(storm.back, 400 * scale, scale), 1.3 * RainDropCount(rain.back, 400 * scale, scale));
    EXPECT_GT(RainDropCount(storm.front, 400 * scale, scale), 1.3 * RainDropCount(rain.front, 400 * scale, scale));
  }
  EXPECT_GT(RainDropCount(storm.back, 400, 1), 40);
  EXPECT_GT(storm.slant, rain.slant);  // a stronger wind
}

namespace {
// Runs the engine at 60 Hz from `from` to `to` (ms) and gives every frame.
std::vector<MoodFrame> Frames(MoodEngine& e, const MoodInputs& in, uint64_t from, uint64_t to, EffectsLevel level,
                           bool flashing) {
  std::vector<MoodFrame> out;
  for (uint64_t t = from; t <= to; t += 16) {
    if (t % 240 < 16) e.SetInputs(in, t);  // a read every ~250 ms
    out.push_back(e.Update(t, level, flashing));
  }
  return out;
}
}  // namespace

TEST(MenuMood, AStormHasRainAndLightningOnlyTheBackgroundSees) {
  MoodEngine e(1234);
  const auto frames = Frames(e, Weather(Hash("Thunderstorm"), 0.8f), 0, 30000, EffectsLevel::Full, true);
  double most = 0;
  for (const MoodFrame& f : frames) {
    EXPECT_TRUE(f.animating);
    EXPECT_GT(f.fx.rain, 0.7);
    EXPECT_TRUE(f.fx.storm_rain);
    most = std::max(most, f.fx.lightning);
    EXPECT_EQ(f.fx.clouds, 1.0);
  }
  EXPECT_GT(most, 0.8);  // at least one strike in 30 s
  // Subtle: weaker and slower; Off: none at all.
  MoodEngine s(1234);
  for (const MoodFrame& f : Frames(s, Weather(Hash("Thunderstorm"), 0.8f), 0, 30000, EffectsLevel::Subtle, true)) {
    EXPECT_LE(f.fx.lightning, 0.5);
    EXPECT_LE(f.fx.rain, 0.5);
  }
  MoodEngine o(1234);
  const auto off = Frames(o, Weather(Hash("Thunderstorm"), 0.8f), 0, 10000, EffectsLevel::Off, true);
  for (const MoodFrame& f : off) {
    EXPECT_EQ(f.fx.lightning, 0);
    EXPECT_EQ(f.fx.rain, 0);
  }
  EXPECT_FALSE(off.back().animating);
  EXPECT_EQ(off.back().colours.panel, MoodPalette(Mood::Storm).panel);  // Off keeps the mood's colours
}

TEST(MenuMood, TheWantedSweepGrowsWithTheStarsAndFadesWhenTheyClear) {
  auto settled = [](int stars) {
    MoodEngine e;
    MoodInputs in = Weather(Hash("Sunny"));
    in.wanted = stars;
    return Frames(e, in, 0, 3000, EffectsLevel::Full, false);
  };
  const auto one = settled(1), five = settled(5);
  EXPECT_GT(one.back().fx.wanted, 0.4);
  EXPECT_GT(five.back().fx.wanted, one.back().fx.wanted);
  EXPECT_DOUBLE_EQ(five.back().fx.wanted, 1.0);
  auto distance = [](const std::vector<MoodFrame>& fr) {  // how far the sweep went over the last second
    double d = 0;
    for (size_t i = fr.size() - 62; i < fr.size(); ++i) {
      double step = fr[i].fx.wanted_phase - fr[i - 1].fx.wanted_phase;
      if (step < 0) step += 1;
      d += step;
    }
    return d;
  };
  EXPECT_GT(distance(five), 1.5 * distance(one));  // faster with more stars
  // Flashing off: the red and blue fade slowly (no jump between frames).
  for (size_t i = 1; i < five.size(); ++i) EXPECT_LE(std::abs(five[i].fx.wanted_blue - five[i - 1].fx.wanted_blue), 0.04);
  // The stars clear: it fades out over the blend, then stops.
  MoodEngine e;
  MoodInputs in = Weather(Hash("Sunny"));
  in.wanted = 3;
  Frames(e, in, 0, 3000, EffectsLevel::Full, false);
  in.wanted = 0;
  const auto gone = Frames(e, in, 3008, 6000, EffectsLevel::Full, false);
  EXPECT_GT(gone[10].fx.wanted, 0);
  EXPECT_LT(gone[10].fx.wanted, gone[0].fx.wanted);
  EXPECT_EQ(gone.back().fx.wanted, 0);
  EXPECT_FALSE(gone.back().animating);
}

TEST(MenuMood, FlashingPoliceLightsStayUnderThreeFlashesASecond) {
  MoodEngine e;
  MoodInputs in = Weather(Hash("Sunny"));
  in.wanted = 5;
  const auto fr = Frames(e, in, 0, 10000, EffectsLevel::Full, true);
  int changes = 0;
  for (size_t i = 100; i < fr.size(); ++i)
    if (fr[i].fx.wanted_blue != fr[i - 1].fx.wanted_blue) ++changes;
  const double seconds = double(fr.size() - 100) * 16 / 1000.0;
  EXPECT_GT(changes, 0);
  EXPECT_LE(changes / seconds / 2, 3.0);  // two changes a flash cycle
}

TEST(MenuMood, LowHealthPulsesAboutOnceASecondAndFasterBelowFifteen) {
  // Peaks a second after the blend, and the pulse's lowest and highest.
  struct Pulse {
    double hz, lo, hi;
  };
  auto pulse = [](int health, bool flashing) {
    MoodEngine e;
    MoodInputs in = Weather(Hash("Sunny"));
    in.health = health;
    const auto fr = Frames(e, in, 0, 12000, EffectsLevel::Full, flashing);
    int n = 0;
    Pulse p{0, 1, 0};
    for (size_t i = 200; i + 1 < fr.size(); ++i) {  // after the blend
      if (fr[i].fx.pulse > fr[i - 1].fx.pulse && fr[i].fx.pulse >= fr[i + 1].fx.pulse) ++n;
      p.lo = std::min(p.lo, fr[i].fx.pulse);
      p.hi = std::max(p.hi, fr[i].fx.pulse);
    }
    p.hz = n / ((fr.size() - 201) * 0.016);
    return p;
  };
  EXPECT_NEAR(pulse(50, true).hz, 1.0, 0.15);  // 25%: ~1 Hz
  EXPECT_GT(pulse(20, true).hz, 1.5);          // 10%: faster
  EXPECT_LE(pulse(20, true).hz, 2.0);
  // Flashing effects off: never faster than once a second, and a gentler swing (from 0.3..1 to 0.55..0.9).
  for (const int health : {50, 20}) {
    const Pulse calm = pulse(health, false), full = pulse(health, true);
    EXPECT_LE(calm.hz, 1.1) << health;
    EXPECT_LT(calm.hi - calm.lo, 0.6 * (full.hi - full.lo)) << health;
    EXPECT_GT(calm.lo, 0.5) << health;
  }
}

// A level hovering on a threshold does not flap the mood: ±0.03 on the rain, ±3% of the maximum on the health.
TEST(MenuMood, TheThresholdsHaveHysteresis) {
  const MoodInputs dry = Weather(kUnknown, 0.0f);
  auto rain = [&](float level) {
    MoodInputs in = dry;
    in.rain = level;
    return in;
  };
  // Rain at 0.05: up only above 0.08, down only below 0.02.
  std::optional<MoodReading> r = ReadMood(rain(0.0f));
  EXPECT_EQ(r->weather, WeatherClass::Sunny);
  for (const float level : {0.06f, 0.07f, 0.04f, 0.06f}) {
    r = ReadMood(rain(level), r);
    EXPECT_EQ(r->weather, WeatherClass::Sunny) << level;
  }
  r = ReadMood(rain(0.09f), r);
  EXPECT_EQ(r->weather, WeatherClass::Rain);
  for (const float level : {0.04f, 0.06f, 0.03f, 0.05f}) {
    r = ReadMood(rain(level), r);
    EXPECT_EQ(r->weather, WeatherClass::Rain) << level;
  }
  r = ReadMood(rain(0.01f), r);
  EXPECT_EQ(r->weather, WeatherClass::Sunny);
  // Storm at 0.5 and a known dry weather turning to rain at 0.25, the same way.
  r = ReadMood(rain(0.52f), ReadMood(rain(0.3f)));
  EXPECT_EQ(r->weather, WeatherClass::Rain);
  r = ReadMood(rain(0.54f), r);
  EXPECT_EQ(r->weather, WeatherClass::Storm);
  r = ReadMood(rain(0.48f), r);
  EXPECT_EQ(r->weather, WeatherClass::Storm);
  MoodInputs sunny = Weather(Hash("Sunny"), 0.27f);
  r = ReadMood(sunny, ReadMood(Weather(Hash("Sunny"), 0.1f)));
  EXPECT_EQ(r->weather, WeatherClass::Sunny);
  sunny.rain = 0.29f;
  r = ReadMood(sunny, r);
  EXPECT_EQ(r->weather, WeatherClass::Rain);
  sunny.rain = 0.23f;
  EXPECT_EQ(ReadMood(sunny, r).weather, WeatherClass::Rain);
  // Without a last reading: the plain thresholds.
  EXPECT_EQ(ReadMood(rain(0.06f)).weather, WeatherClass::Rain);

  // Health: low below 30% (in at 27%, out at 33%), critical below 15% (in at 12%, out at 18%).
  auto hp = [&](int h) {
    MoodInputs in = Weather(Hash("Sunny"));
    in.health = h;
    in.max_health = 100;
    return in;
  };
  r = ReadMood(hp(50));
  for (const int h : {29, 28, 31}) {
    r = ReadMood(hp(h), r);
    EXPECT_FALSE(r->low_health) << h;
  }
  r = ReadMood(hp(26), r);
  EXPECT_TRUE(r->low_health);
  for (const int h : {31, 32, 29}) {
    r = ReadMood(hp(h), r);
    EXPECT_TRUE(r->low_health) << h;
    EXPECT_EQ(ChooseMood(hp(h), *r), Mood::LowHealth);
  }
  r = ReadMood(hp(14), r);
  EXPECT_FALSE(r->critical);
  r = ReadMood(hp(11), r);
  EXPECT_TRUE(r->critical);
  r = ReadMood(hp(17), r);
  EXPECT_TRUE(r->critical);
  r = ReadMood(hp(19), r);
  EXPECT_FALSE(r->critical);
  r = ReadMood(hp(34), r);
  EXPECT_FALSE(r->low_health);

  // In the engine: a health hovering round 30% changes the mood (and its log line) once, not at every read.
  MoodEngine e;
  int changes = 0;
  Mood last = Mood::Sunny;
  const int hover[] = {31, 29, 31, 28, 30, 26, 31, 29, 32, 30, 29, 31};
  uint64_t t = 0;
  for (const int h : hover) {
    e.SetInputs(hp(h), t);
    const Mood m = e.Update(t, EffectsLevel::Full, true).mood;
    if (m != last) ++changes;
    last = m;
    t += 250;
  }
  EXPECT_EQ(changes, 1);
  EXPECT_EQ(last, Mood::LowHealth);
}

// After a Reset (the menu opened again, or Live chosen again), the first new read snaps: no blend from the mood the
// menu closed with, and no dip to sunny while it is awaited.
TEST(MenuMood, TheFirstReadAfterAResetSnaps) {
  MoodEngine e;
  e.SetInputs(Weather(Hash("Rain"), 0.4f), 0);
  e.Update(0, EffectsLevel::Full, true);
  e.Reset(60000);
  MoodFrame f = e.Update(60000, EffectsLevel::Full, true);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Rain).panel);
  // The read takes a while (a busy script thread): still the old mood, not sunny.
  f = e.Update(61200, EffectsLevel::Full, true);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Rain).panel);
  // The first new read: fog now. Snapped in the same frame.
  e.SetInputs(Weather(Hash("Fog")), 61250);
  f = e.Update(61260, EffectsLevel::Full, true);
  EXPECT_EQ(f.mood, Mood::Fog);
  EXPECT_EQ(f.colours.panel, MoodPalette(Mood::Fog).panel);
  // The next change blends as usual.
  e.SetInputs(Weather(Hash("Sunny")), 61500);
  f = e.Update(61510, EffectsLevel::Full, true);
  EXPECT_NE(f.colours.panel, MoodPalette(Mood::Sunny).panel);
  EXPECT_TRUE(f.animating);
  // The first read after a reset uses the plain thresholds, not the reading from before the menu closed: health at
  // 28% was low before (hysteresis keeps it low up to 33%), and 31% after a reopen is not.
  {
    MoodEngine h;
    MoodInputs in = Weather(Hash("Sunny"));
    in.max_health = 100;
    in.health = 28;
    h.SetInputs(in, 0);
    EXPECT_EQ(h.Update(0, EffectsLevel::Full, true).mood, Mood::LowHealth);
    in.health = 31;
    h.SetInputs(in, 250);
    EXPECT_EQ(h.Update(250, EffectsLevel::Full, true).mood, Mood::LowHealth);  // hysteresis
    h.Reset(5000);
    h.SetInputs(in, 5250);
    EXPECT_EQ(h.Update(5260, EffectsLevel::Full, true).mood, Mood::Sunny);
  }
  // With no read at all after a reset, the old inputs hold for kGraceMs, then fade back to the default.
  MoodEngine g;
  g.SetInputs(Weather(Hash("Fog")), 0);
  g.Update(0, EffectsLevel::Off, false);
  g.Reset(10000);
  EXPECT_EQ(g.Update(10000 + MoodEngine::kGraceMs - 16, EffectsLevel::Off, false).mood, Mood::Fog);
  EXPECT_EQ(g.Update(10000 + MoodEngine::kGraceMs + 16, EffectsLevel::Off, false).mood, Mood::Sunny);
}

TEST(MenuMood, NightGlowsAndFogHazes) {
  MoodEngine n;
  const auto night = Frames(n, Weather(Hash("Clear"), 0, 23), 0, 2000, EffectsLevel::Full, false);
  EXPECT_GT(night.back().fx.glow, 0.9);
  EXPECT_EQ(night.back().fx.rain, 0);
  EXPECT_FALSE(night.back().animating);  // a still glow: nothing to redraw
  MoodEngine f;
  const auto fog = Frames(f, Weather(Hash("Fog")), 0, 2000, EffectsLevel::Full, false);
  EXPECT_GT(fog.back().fx.haze, 0.9);
  EXPECT_TRUE(fog.back().animating);  // the haze drifts
  MoodEngine r;
  const auto rain = Frames(r, Weather(Hash("Drizzle"), 0.1f), 0, 2000, EffectsLevel::Full, false);
  EXPECT_GT(rain.back().fx.rain, 0.4);
  EXPECT_FALSE(rain.back().fx.storm_rain);
  MoodEngine s;
  const auto sunny = Frames(s, Weather(Hash("Sunny")), 0, 2000, EffectsLevel::Full, true);
  EXPECT_FALSE(sunny.back().fx.any());
  EXPECT_FALSE(sunny.back().animating);
}

// ---- the snapshot reader, with a fake game ----

namespace {
struct FakeWorld {
  bool refuse_weather = false;
  uint32_t weather = 0;
  float rain = 0;
  int32_t hour = 12;
  int32_t wanted = 0;
  uint32_t health = 200, max_health = 200;
  uint64_t car = 0;
  bool refuse_car = false;
  uint64_t ped = 0x55;
  std::vector<uint64_t> asked;
};
FakeWorld* g_world = nullptr;

bool WorldInvoker(uint64_t h, NativeArgs&, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  g_world->asked.push_back(h);
  if (h == features::hash::WEATHER_TYPE_HASH_READ) {
    if (g_world->refuse_weather) return false;
    ret[0] = uint64_t(int64_t(int32_t(g_world->weather)));  // the handler sign-extends (cdqe)
  } else if (h == features::hash::GET_RAIN_LEVEL) {
    ret[0] = std::bit_cast<uint32_t>(g_world->rain);
  } else if (h == features::hash::GET_CLOCK_HOURS) {
    ret[0] = uint64_t(int64_t(g_world->hour));
  } else if (h == features::hash::GET_PLAYER_WANTED_LEVEL) {
    ret[0] = uint64_t(int64_t(g_world->wanted));
  } else if (h == features::hash::GET_ENTITY_HEALTH) {
    ret[0] = g_world->health;
  } else if (h == features::hash::GET_PED_MAX_HEALTH) {
    ret[0] = g_world->max_health;
  } else if (h == features::hash::GET_VEHICLE_PED_IS_USING) {
    if (g_world->refuse_car) return false;
    ret[0] = g_world->car;
  } else if (h == kPlayerPedId) {
    ret[0] = g_world->ped;
    ret[1] = g_world->ped ? 0x66 : 0;
  }
  return true;
}
struct WorldRig {
  FakeWorld w;
  WorldRig() {
    g_world = &w;
    features::SetInvoker(&WorldInvoker);
  }
  ~WorldRig() {
    features::SetInvoker(nullptr);
    g_world = nullptr;
  }
};
}  // namespace

TEST(MenuMood, TheSnapshotReadsTheGame) {
  WorldRig r;
  r.w.weather = Hash("Thunderstorm");  // above 2^31: survives the sign extension
  r.w.rain = 0.7f;
  r.w.hour = 22;
  r.w.wanted = 3;
  r.w.health = 40;
  r.w.max_health = 200;
  r.w.car = 0x1234;
  const MoodInputs in = features::ReadMoodInputs();
  EXPECT_TRUE(in.weather_ok);
  EXPECT_EQ(in.weather, Hash("Thunderstorm"));
  EXPECT_TRUE(in.rain_ok);
  EXPECT_FLOAT_EQ(in.rain, 0.7f);
  EXPECT_EQ(in.hour, 22);
  EXPECT_EQ(in.wanted, 3);
  EXPECT_EQ(in.health, 40);
  EXPECT_EQ(in.max_health, 200);
  EXPECT_TRUE(in.in_vehicle);
  EXPECT_EQ(ChooseMood(in), Mood::Wanted);
  EXPECT_EQ(AmbientMood(in), Mood::Storm);
}

TEST(MenuMood, ARefusedOrOddReadIsUnknown) {
  WorldRig r;
  r.w.refuse_weather = true;
  r.w.rain = std::numeric_limits<float>::quiet_NaN();
  r.w.hour = 31;
  r.w.max_health = 0;
  const MoodInputs in = features::ReadMoodInputs();
  EXPECT_FALSE(in.weather_ok);
  EXPECT_FALSE(in.rain_ok);
  EXPECT_EQ(in.hour, -1);
  EXPECT_EQ(in.max_health, 0);
  EXPECT_EQ(ChooseMood(in), Mood::Sunny);
  // No player (a loading screen): only the world reads.
  r.w.ped = 0;
  r.w.asked.clear();
  features::ReadMoodInputs();
  EXPECT_EQ(std::count(r.w.asked.begin(), r.w.asked.end(), features::hash::GET_ENTITY_HEALTH), 0);
}

// The in-vehicle read: through TryCall (a refusal is "not in a vehicle"), and skipped when not asked for (the overlay
// reads it about once a second).
TEST(MenuMood, TheVehicleReadIsTriedAndCanBeSkipped) {
  WorldRig r;
  r.w.car = 0x1234;
  r.w.refuse_car = true;
  EXPECT_FALSE(features::ReadMoodInputs().in_vehicle);
  r.w.refuse_car = false;
  r.w.asked.clear();
  const MoodInputs skipped = features::ReadMoodInputs(false);
  EXPECT_FALSE(skipped.in_vehicle);
  EXPECT_EQ(std::count(r.w.asked.begin(), r.w.asked.end(), features::hash::GET_VEHICLE_PED_IS_USING), 0);
  EXPECT_EQ(skipped.health, 200);  // the rest is read as usual
  EXPECT_TRUE(features::ReadMoodInputs(true).in_vehicle);
}
