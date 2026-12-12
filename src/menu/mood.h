// SPDX-License-Identifier: GPL-3.0-or-later
// The live theme (docs/superpowers/specs/2026-12-11-yoobe-look-design.md Part 3), pure logic: what the game is doing
// (a snapshot the script thread reads, menu/overlay.cpp) becomes a mood, the mood a palette and a set of background
// effects, blended over time. The renderer draws the effects (render.h, MenuEffects) only behind the content or on
// the border: never over text, the selected-row pill, switches or slider fills.
//
// Moods, by priority: wanted > low health (< 30%) > storm > rain / fog / clouds > night (21:00 to 05:00) > sunny.
// The first two are border effects (the red and blue police sweep, the red pulse); the rest (the "ambient" mood)
// choose the colours and the background effects. So a wanted player in a storm sees the storm's colours and rain,
// with the police sweep on the border.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "theme.h"

namespace leonida {

// ---- inputs ----

// What the script thread read (features/mood_read.h), each with whether its read worked.
struct MoodInputs {
  bool weather_ok = false;
  uint32_t weather = 0;   // the weather the game is in or heading to (0x09D5557CAEFDE2C9; see hashes.h)
  bool rain_ok = false;
  float rain = 0;         // GET_RAIN_LEVEL, 0..1
  int hour = -1;          // GET_CLOCK_HOURS, 0..23; -1 unknown
  int wanted = 0;         // stars, 0..6
  // The player's; max 0: unknown. The plain fraction health / max is used: no death floor (like V's 100 of 200) is
  // assumed, as neither the port nor Worldsmith shows one (both kill with health 0: features/self.cpp "Suicide",
  // Worldsmith world.rs:47); docs/in-game-checks.md has the check.
  int health = 0, max_health = 0;
  // GET_VEHICLE_PED_IS_USING is not null: in a vehicle, and also while getting in or out of one. Read about once a
  // second (menu/overlay.cpp). Not used by a mood yet.
  bool in_vehicle = false;
};

enum class WeatherClass { Sunny, Clouds, Fog, Rain, Storm };

// Leonida's 14 weather hashes (features/world.h kLeonidaWeathers) and Worldsmith's thunderstorm read-back
// 0xfa4d667f by class; an unknown (or unread) hash falls back on the rain level: above 0.5 storm, above 0.05 rain,
// else sunny. A known dry weather with rain above 0.25 is on its way to rain: rain.
// `prev` (the last reading's class): each rain threshold has a hysteresis of kRainHysteresis, so a level hovering on
// one does not flap the class: the class goes up only above the threshold + it, and down only below the threshold -
// it. Without `prev` the plain thresholds.
inline constexpr double kRainHysteresis = 0.03;
WeatherClass ClassifyWeather(const MoodInputs& in, std::optional<WeatherClass> prev = std::nullopt);

enum class Mood { Sunny, Clouds, Fog, Rain, Storm, Night, LowHealth, Wanted };
inline constexpr size_t kMoodCount = 8;
const char* MoodName(Mood m);  // "sunny", "clouds", ... (the preview files, the log)

// The top mood by the priority above.
Mood ChooseMood(const MoodInputs& in);
// The mood that picks the colours: ChooseMood without wanted and low health.
Mood AmbientMood(const MoodInputs& in);
// The player's health as a fraction of the maximum (1 when unknown).
double HealthFraction(const MoodInputs& in);

// Low health is below 30% of the maximum, critical (the faster pulse) below 15%, each with a hysteresis of 3% of
// the maximum, as the rain's.
inline constexpr double kLowHealth = 0.30, kCriticalHealth = 0.15, kHealthHysteresis = 0.03;

// What one snapshot means, with the hysteresis over the last reading (`prev`; none: the plain thresholds).
struct MoodReading {
  WeatherClass weather = WeatherClass::Sunny;
  bool low_health = false, critical = false;
};
MoodReading ReadMood(const MoodInputs& in, const std::optional<MoodReading>& prev = std::nullopt);
// ChooseMood / AmbientMood for a reading.
Mood ChooseMood(const MoodInputs& in, const MoodReading& r);
Mood AmbientMood(const MoodInputs& in, const MoodReading& r);

// The colours of an ambient mood (Sunny, Clouds, Fog, Rain, Storm, Night): the Sunset palette made cooler and
// greyer for clouds, fog and rain, darker for a storm, and neon pink / cyan on a darker panel at night. Every one keeps
// the Sunset palette's contrast rules (white on the header band and the pill, text on the panel: at least 4.5:1).
// Wanted and LowHealth give Sunny's.
Theme MoodPalette(Mood m);

// ---- settings (the Settings Menu rows, features/settings.h) ----

enum class ThemeMode { Live, Sunset, Classic };   // "Menu theme"
enum class EffectsLevel { Full, Subtle, Off };    // "Theme effects": Off keeps the mood colours, with no motion

// ---- the effects for one frame (the renderer draws them) ----

struct MenuEffects {
  double time_s = 0;      // motion clock (seconds; frozen when there is no motion)
  // Behind the rows and the description (panel background pixels only).
  double rain = 0;        // raindrops, 0..1 (strength)
  bool storm_rain = false;  // the storm's rain (RainFor): denser, longer, faster drops, with splashes
  double haze = 0;        // fog haze, 0..1
  double clouds = 0;      // dark clouds drifting behind the rows (storm 1, rain about half), 0..1
  // Lightning: a bolt drawn behind the rows, a new shape for every strike (BuildBolt from `bolt_seed`), and the light
  // round it. `lightning` is the larger of the two (the strike's overall light).
  uint32_t bolt_seed = 0; // the strike's shape; 0: none yet
  double bolt = 0;        // the channel's brightness now, 0..1 (0 for a sheet flash)
  double sky = 0;         // the clouds lit round the bolt (or a distant sheet flash), 0..1
  bool sheet = false;     // a distant sheet flash: a faint glow behind the clouds, no bolt
  double bolt_width = 1;  // 1, or thinner (Subtle)
  double lightning = 0;
  double glow = 0;        // night: a soft glow around the selected row, 0..1
  // On the border.
  double wanted = 0;      // the police sweep's strength, 0..1
  double wanted_phase = 0;  // where the sweep is, 0..1 around the panel
  double wanted_blue = 0.5;  // the red / blue balance, 0 red .. 1 blue (alternates while flashing effects are on)
  double pulse = 0;       // the low-health red border at this instant, 0..1
  bool any() const {
    return rain > 0 || haze > 0 || clouds > 0 || bolt > 0 || sky > 0 || lightning > 0 || glow > 0 || wanted > 0 ||
           pulse > 0;
  }
};

// ---- rain ----

// One layer of raindrops (lengths, speeds and spacing in pixels at scale 1). Each lane (`spacing` apart) carries
// a drop with the chance `share`; each drop varies its length, speed and brightness round these.
struct RainLayer {
  double spacing, len_min, len_max, speed, alpha, share;
  int per_lane;  // drops in each lane (each its own length, speed, brightness and place)
};
// The two parallax layers and the wind: far drops short, faint and slower; near drops longer, brighter and faster.
// The storm's are denser and faster with a stronger wind than the rain mood's.
struct RainSpec {
  double slant;  // x per y: the wind
  RainLayer back, front;  // far and near (not "far" / "near": windows.h macros)
};
RainSpec RainFor(bool storm);
// About how many drops a layer shows across a panel `width_px` wide at `scale`.
double RainDropCount(const RainLayer& layer, double width_px, double scale);

// ---- the bolt ----

// One straight piece of a bolt, in panel pixels; `half_width` is the core's half width, `bright` 0..1.
struct BoltSeg {
  float x0, y0, x1, y1, half_width, bright;
};
// A seeded bolt for a panel area (x 0..w, y top..bottom): a jagged main channel from just above `top` (it comes
// from behind the header) down at a random x, made by midpoint displacement, and 1 to 3 thinner forking branches.
// The same seed gives the same bolt. `out` is cleared and reused. `scale`: the menu's (widths and detail).
void BuildBolt(uint32_t seed, double w, double top, double bottom, double scale, std::vector<BoltSeg>& out);
// The same, with the work buffers kept by the caller (reused from strike to strike: no allocation once grown).
struct BoltPoint {
  double x, y;
};
struct BoltWork {
  std::vector<BoltPoint> main, pts, tmp, sub;
};
void BuildBolt(uint32_t seed, double w, double top, double bottom, double scale, std::vector<BoltSeg>& out,
               BoltWork& work);

// ---- lightning ----

// A strike's light at `since_ms` after it: the bolt's brightness and the sky's.
// - flashing: a quick strike, a short dark gap, a re-strike on the same path, then an afterglow fading by ~0.55 s.
// - not flashing: one soft rise and fall over ~0.3 s, lower (no flicker, no re-strike).
// - sheet: no bolt, a faint glow behind the clouds.
struct StrikeLight {
  double bolt = 0, sky = 0;
};
StrikeLight LightAt(uint64_t since_ms, bool flashing, bool sheet);
inline constexpr uint64_t kStrikeMs = 1200;  // every strike's light is gone by then

// A seeded scheduler: a strike every 4 to 12 s (the same seed gives the same strikes, shapes and sheet flashes).
// Times must not go backwards.
class LightningScheduler {
 public:
  explicit LightningScheduler(uint32_t seed = 0x59'4F'4F'42) : seed_(seed), state_(seed ? seed : 1) {}
  void Start(uint64_t now_ms);  // the first strike 4 to 12 s from now
  // The light at `now_ms` (max of the bolt's and the sky's).
  double Brightness(uint64_t now_ms, bool flashing);
  // The last strike at `now_ms`: its light, its shape's seed (0 before the first) and whether it is a sheet flash
  // (about one strike in four).
  StrikeLight Light(uint64_t now_ms, bool flashing);
  uint32_t strike_seed() const { return strike_seed_; }
  bool sheet() const { return sheet_; }
  uint64_t next_strike() const { return next_; }
  uint64_t last_strike() const { return last_; }
  bool started() const { return started_; }
  static constexpr uint64_t kMinGapMs = 4000, kMaxGapMs = 12000;

 private:
  uint64_t Gap();
  uint32_t seed_, state_;
  bool started_ = false;
  uint64_t next_ = 0, last_ = 0;
  bool struck_ = false;
  uint32_t strike_seed_ = 0;
  bool sheet_ = false;
};


// ---- the engine: inputs -> blended colours and effects ----

struct MoodFrame {
  Theme colours;       // the blended mood palette (the user's colour keys are applied over it by the caller)
  MenuEffects fx;
  Mood mood = Mood::Sunny;          // the top mood now (the target)
  Mood ambient = Mood::Sunny;
  bool animating = false;           // something moves: draw again next frame
};

class MoodEngine {
 public:
  static constexpr uint64_t kBlendMs = 1500;  // moods blend over this
  static constexpr uint64_t kStaleMs = 1000;  // older inputs fade back to the default mood

  explicit MoodEngine(uint32_t seed = 0x59'4F'4F'42) : seed_(seed), lightning_(seed) {}
  // A new snapshot, read at `at_ms` (same clock as Update's).
  void SetInputs(const MoodInputs& in, uint64_t at_ms);
  // The frame at `now_ms` (never earlier than the last call).
  MoodFrame Update(uint64_t now_ms, EffectsLevel level, bool flashing);
  // The menu opened again, or the live theme was chosen again: the next Update snaps to the target with no blend
  // from an old one; until the first read made after the reset arrives (for at most kGraceMs), the last inputs count
  // as fresh however old (the mood the menu closed with, never a dip to sunny); and that first read snaps too.
  void Reset(uint64_t now_ms);
  static constexpr uint64_t kGraceMs = 2000;

 private:
  struct Target {
    Theme colours;
    double rain = 0, haze = 0, glow = 0, storm = 0, clouds = 0;
    double wanted = 0, wanted_speed = 0;  // strength 0..1, sweeps per second
    double health = 0, pulse_hz = 0;      // strength 0..1
    bool storm_rain = false;
  };
  static Target TargetFor(const MoodInputs& in, const MoodReading& r, bool fresh);
  static Target Mix(const Target& a, const Target& b, double f);

  MoodInputs inputs_;
  bool have_inputs_ = false;
  uint64_t inputs_at_ = 0, grace_until_ = 0, reset_at_ = 0;
  bool snap_pending_ = false;            // Reset: the first read after it snaps
  std::optional<MoodReading> reading_;   // the last snapshot's reading (the thresholds' hysteresis)
  bool primed_ = false, blend_done_ = true;
  Target from_, to_, cur_;
  uint64_t blend_start_ = 0, last_ms_ = 0;
  Mood mood_ = Mood::Sunny, ambient_ = Mood::Sunny;
  double phase_ = 0, pulse_phase_ = 0, motion_s_ = 0, strobe_phase_ = 0;
  uint32_t seed_;
  LightningScheduler lightning_;
};

}  // namespace leonida
