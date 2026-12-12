// SPDX-License-Identifier: GPL-3.0-or-later
#include "mood.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "world.h"

namespace leonida {

namespace {

constexpr uint32_t kThunderstormReadBack = 0xfa4d667fu;  // Worldsmith's thunderstorm read-back (design Part 3)

// kLeonidaWeathers' rows by class, in its order: Sunny, Clear | Clouds, Overcast, Dark overcast | Misty, Fog |
// Drizzle, Shower, Rain | Thunder, Thunderstorm, Hurricane, Sandstorm.
constexpr WeatherClass kRowClass[14] = {
    WeatherClass::Sunny, WeatherClass::Sunny,  WeatherClass::Clouds, WeatherClass::Clouds, WeatherClass::Clouds,
    WeatherClass::Fog,   WeatherClass::Fog,    WeatherClass::Rain,   WeatherClass::Rain,   WeatherClass::Rain,
    WeatherClass::Storm, WeatherClass::Storm,  WeatherClass::Storm,  WeatherClass::Storm};

double Clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double Smooth(double p) { return p * p * (3 - 2 * p); }

}  // namespace

WeatherClass ClassifyWeather(const MoodInputs& in, std::optional<WeatherClass> prev) {
  const double rain = in.rain_ok ? double(in.rain) : 0.0;
  // Above `t`, with the hysteresis: a class that was already above it stays until rain drops below t - h.
  auto above = [&](double t, bool was_above) {
    if (!prev) return rain > t;
    return rain > (was_above ? t - kRainHysteresis : t + kRainHysteresis);
  };
  const bool was_rain = prev == WeatherClass::Rain || prev == WeatherClass::Storm;
  if (in.weather_ok) {
    if (in.weather == kThunderstormReadBack) return WeatherClass::Storm;
    for (size_t i = 0; i < std::size(features::kLeonidaWeathers); ++i) {
      if (features::kLeonidaWeathers[i].hash != in.weather) continue;
      const WeatherClass c = kRowClass[i];
      if ((c == WeatherClass::Sunny || c == WeatherClass::Clouds || c == WeatherClass::Fog) &&
          above(0.25, prev == WeatherClass::Rain))
        return WeatherClass::Rain;  // on its way to rain
      return c;
    }
  }
  if (above(0.5, prev == WeatherClass::Storm)) return WeatherClass::Storm;
  if (above(0.05, was_rain)) return WeatherClass::Rain;
  return WeatherClass::Sunny;
}

MoodReading ReadMood(const MoodInputs& in, const std::optional<MoodReading>& prev) {
  MoodReading r;
  r.weather = ClassifyWeather(in, prev ? std::optional(prev->weather) : std::nullopt);
  const double h = HealthFraction(in);
  auto below = [&](double t, bool was_below) {
    if (!prev) return h < t;
    return h < (was_below ? t + kHealthHysteresis : t - kHealthHysteresis);
  };
  r.low_health = below(kLowHealth, prev && prev->low_health);
  r.critical = r.low_health && below(kCriticalHealth, prev && prev->critical);
  return r;
}

const char* MoodName(Mood m) {
  switch (m) {
    case Mood::Sunny: return "sunny";
    case Mood::Clouds: return "clouds";
    case Mood::Fog: return "fog";
    case Mood::Rain: return "rain";
    case Mood::Storm: return "storm";
    case Mood::Night: return "night";
    case Mood::LowHealth: return "low-health";
    case Mood::Wanted: return "wanted";
  }
  return "sunny";
}

double HealthFraction(const MoodInputs& in) {
  if (in.max_health <= 0) return 1;
  return Clamp01(double(in.health) / double(in.max_health));
}

Mood AmbientMood(const MoodInputs& in) { return AmbientMood(in, ReadMood(in)); }

Mood AmbientMood(const MoodInputs& in, const MoodReading& r) {
  switch (r.weather) {
    case WeatherClass::Storm: return Mood::Storm;
    case WeatherClass::Rain: return Mood::Rain;
    case WeatherClass::Fog: return Mood::Fog;
    case WeatherClass::Clouds: return Mood::Clouds;
    case WeatherClass::Sunny: break;
  }
  if (in.hour >= 0 && (in.hour >= 21 || in.hour < 5)) return Mood::Night;
  return Mood::Sunny;
}

Mood ChooseMood(const MoodInputs& in) { return ChooseMood(in, ReadMood(in)); }

Mood ChooseMood(const MoodInputs& in, const MoodReading& r) {
  if (in.wanted > 0) return Mood::Wanted;
  if (r.low_health) return Mood::LowHealth;
  return AmbientMood(in, r);
}

Theme MoodPalette(Mood m) {
  Theme t = PaletteTheme(Palette::Sunset);
  auto set = [&](Rgb h0, Rgb h1, Rgb panel, Rgb a0, Rgb a1, Rgb p0, Rgb p1, Rgb dim, Rgb text, Rgb crumb) {
    t.header = h0, t.header_to = h1, t.panel = panel, t.highlight = a0, t.highlight_to = a1;
    t.pill = p0, t.pill_to = p1, t.dim = dim, t.text = text, t.header_dim = crumb;
  };
  switch (m) {
    case Mood::Clouds:  // a cooler, greyer sunset
      set({0xA8, 0x38, 0x6E}, {0x8F, 0x4B, 0x3E}, {0x19, 0x15, 0x30}, {0xE9, 0x73, 0x9F}, {0xE8, 0xA8, 0x77},
          {0x84, 0x34, 0x5F}, {0x7E, 0x4A, 0x3A}, {0xA4, 0x9C, 0xB8}, {0xEE, 0xEA, 0xF6}, {0xF5, 0xEE, 0xF6});
      break;
    case Mood::Rain:  // cooler still: mauve to slate indigo, a pink-to-sky accent
      set({0x8C, 0x3A, 0x7C}, {0x4E, 0x4E, 0x8E}, {0x13, 0x16, 0x30}, {0xE8, 0x68, 0x9E}, {0x7F, 0xB0, 0xE8},
          {0x74, 0x30, 0x6A}, {0x3E, 0x4C, 0x80}, {0x9C, 0xA2, 0xC0}, {0xEC, 0xEE, 0xF8}, {0xF2, 0xEE, 0xFA});
      break;
    case Mood::Fog:  // dusty and soft: pastel accent
      set({0x8E, 0x4D, 0x74}, {0x6E, 0x5E, 0x70}, {0x1C, 0x1A, 0x2C}, {0xEC, 0x9A, 0xB8}, {0xE6, 0xBE, 0x9A},
          {0x75, 0x40, 0x5F}, {0x64, 0x54, 0x5E}, {0xA8, 0xA2, 0xB8}, {0xF0, 0xEE, 0xF4}, {0xF6, 0xF0, 0xF4});
      break;
    case Mood::Storm:  // darker: deep wine to violet, an electric accent
      set({0x8A, 0x1F, 0x5E}, {0x5A, 0x2E, 0x6E}, {0x0E, 0x0A, 0x1C}, {0xFF, 0x5A, 0x9A}, {0xA8, 0x79, 0xFF},
          {0x7C, 0x20, 0x58}, {0x4E, 0x2C, 0x78}, {0xB8, 0xAE, 0xD6}, {0xF0, 0xEA, 0xF8}, {0xF8, 0xEE, 0xF6});
      break;
    case Mood::Night:  // a darker panel, neon pink and cyan
      set({0xA0, 0x1C, 0x74}, {0x2E, 0x3C, 0x98}, {0x0B, 0x08, 0x18}, {0xFF, 0x3F, 0xA4}, {0x34, 0xE0, 0xFF},
          {0x7E, 0x1C, 0x64}, {0x12, 0x50, 0x7A}, {0x9A, 0x90, 0xB8}, {0xF2, 0xEC, 0xFA}, {0xF8, 0xF0, 0xFA});
      break;
    default:
      break;  // Sunny (and the border moods' own colours)
  }
  return t;
}

// ---- lightning ----

uint64_t LightningScheduler::Gap() {
  // xorshift32: the same seed, the same gaps on every platform.
  state_ ^= state_ << 13;
  state_ ^= state_ >> 17;
  state_ ^= state_ << 5;
  return kMinGapMs + state_ % (kMaxGapMs - kMinGapMs + 1);
}

void LightningScheduler::Start(uint64_t now_ms) {
  state_ = seed_ ? seed_ : 1;
  started_ = true;
  struck_ = false;
  last_ = 0;
  next_ = now_ms + Gap();
}

namespace {
double Rise(double p) {
  p = Clamp01(p);
  return p * p * (3 - 2 * p);
}
// One soft rise over `up` ms and fall by `end` ms: monotonic up, then down.
double Soft(double t, double up, double end) {
  if (t < up) return Rise(t / up);
  return 1 - Rise((t - up) / (end - up));
}
}  // namespace

StrikeLight LightAt(uint64_t since_ms, bool flashing, bool sheet) {
  const double t = double(since_ms);
  StrikeLight l;
  if (t >= double(kStrikeMs)) return l;
  if (!flashing) {  // one slow rise (~0.4 s) and a slower fall (~0.8 s), lower: no flash, no flicker, no re-strike
    const double e = Soft(t, 400, double(kStrikeMs));
    l.bolt = sheet ? 0.0 : 0.45 * e;
    l.sky = (sheet ? 0.3 : 0.35) * e;
    return l;
  }
  if (sheet) {  // far away behind the clouds: no channel, a faint broad glow
    l.sky = 0.45 * Soft(t, 80, 520);
    return l;
  }
  if (t < 40) return {1.0, 1.0};    // the strike
  if (t < 90) return {0.08, 0.3};   // the channel goes dark for a moment
  if (t < 150) return {0.9, 0.85};  // the re-strike down the same path
  const double pb = Clamp01((t - 150) / 250), ps = Clamp01((t - 150) / 400);  // the afterglow
  l.bolt = 0.9 * (1 - pb) * (1 - pb);
  l.sky = 0.85 * (1 - ps) * (1 - ps);
  return l;
}

StrikeLight LightningScheduler::Light(uint64_t now_ms, bool flashing) {
  if (!started_) Start(now_ms);
  while (now_ms >= next_) {
    last_ = next_;
    struck_ = true;
    next_ = last_ + Gap();
    // The strike's shape and kind, from the same sequence.
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    strike_seed_ = state_ | 1u;
    sheet_ = (state_ >> 8) % 4 == 0;
  }
  if (!struck_) return {};
  return LightAt(now_ms - last_, flashing, sheet_);
}

double LightningScheduler::Brightness(uint64_t now_ms, bool flashing) {
  const StrikeLight l = Light(now_ms, flashing);
  return std::max(l.bolt, l.sky);
}

// ---- rain ----

RainSpec RainFor(bool storm) {
  if (storm) return {0.30, {6, 7, 12, 520, 0.45, 0.80, 4}, {13, 20, 36, 1000, 0.90, 0.65, 3}};
  return {0.14, {7, 6, 10, 330, 0.36, 0.55, 2}, {17, 14, 26, 620, 0.70, 0.45, 2}};
}

double RainDropCount(const RainLayer& layer, double width_px, double scale) {
  return width_px / (layer.spacing * std::max(scale, 0.1)) * layer.share * layer.per_lane;
}

// ---- the bolt ----

namespace {
struct BoltRng {
  uint32_t s;
  uint32_t Next() {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }
  double U() { return double(Next() >> 8) / 16777216.0; }
  double R(double a, double b) { return a + (b - a) * U(); }
};
using Pt = BoltPoint;
// A jagged line from a to b: midpoint displacement until every piece is shorter than `min_len`. Into `pts`.
void Jag(BoltRng& rng, Pt a, Pt b, double disp, double min_len, std::vector<Pt>& pts, std::vector<Pt>& tmp) {
  pts.assign({a, b});
  for (int level = 0; level < 12; ++level) {
    bool split = false;
    tmp.clear();
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
      const Pt p = pts[i], q = pts[i + 1];
      tmp.push_back(p);
      const double dx = q.x - p.x, dy = q.y - p.y, len = std::hypot(dx, dy);
      if (len > min_len) {
        const double off = rng.R(-disp, disp);
        tmp.push_back({(p.x + q.x) / 2 - dy / len * off, (p.y + q.y) / 2 + dx / len * off});
        split = true;
      }
    }
    tmp.push_back(pts.back());
    pts.swap(tmp);
    if (!split) break;
    disp *= 0.55;
  }
}
void Emit(const std::vector<Pt>& pts, double w, double bottom, float hw, float bright, std::vector<BoltSeg>& out) {
  const size_t n = pts.size();
  auto cx = [&](double x) { return float(std::clamp(x, 1.0, w - 1)); };
  auto cy = [&](double y) { return float(std::min(y, bottom)); };
  for (size_t i = 0; i + 1 < n; ++i) {
    const double t = double(i) / double(n - 1);  // thinner and dimmer towards the tip
    out.push_back({cx(pts[i].x), cy(pts[i].y), cx(pts[i + 1].x), cy(pts[i + 1].y), float(hw * (1 - 0.4 * t)),
                   float(bright * (1 - 0.3 * t))});
  }
}
}  // namespace

void BuildBolt(uint32_t seed, double w, double top, double bottom, double scale, std::vector<BoltSeg>& out) {
  BoltWork work;
  BuildBolt(seed, w, top, bottom, scale, out, work);
}

void BuildBolt(uint32_t seed, double w, double top, double bottom, double scale, std::vector<BoltSeg>& out,
               BoltWork& work) {
  out.clear();
  if (w < 8 || bottom - top < 8) return;
  BoltRng rng{seed ? seed : 1u};
  for (int i = 0; i < 3; ++i) rng.Next();
  const double s = std::max(scale, 0.25), h = bottom - top;
  const double min_len = 3 * s;
  // The main channel: from behind the header, down across most of the panel.
  const Pt a{rng.R(0.22, 0.78) * w, top - 10 * s};
  const Pt b{std::clamp(a.x + rng.R(-0.35, 0.35) * w, 0.08 * w, 0.92 * w), top + h * rng.R(0.72, 1.0)};
  const double len = std::hypot(b.x - a.x, b.y - a.y);
  std::vector<Pt>&main_pts = work.main, &pts = work.pts, &tmp = work.tmp, &sub = work.sub;
  Jag(rng, a, b, 0.2 * len, min_len, main_pts, tmp);
  Emit(main_pts, w, bottom, float(0.8 * s), 1.0f, out);
  // 1 to 3 forks, each leaving the channel at a random point and angling away from it; the first may fork again.
  const int forks = 1 + int(rng.Next() % 3);
  const double main_dir = std::atan2(b.y - a.y, b.x - a.x);
  for (int f = 0; f < forks; ++f) {
    const size_t at = size_t(rng.R(0.12, 0.62) * double(main_pts.size() - 1));
    const Pt p = main_pts[at];
    const double dir = main_dir + (rng.U() < 0.5 ? -1 : 1) * rng.R(0.35, 0.95);
    const double blen = len * rng.R(0.18, 0.42);
    Jag(rng, p, {p.x + std::cos(dir) * blen, p.y + std::sin(dir) * blen}, 0.25 * blen, min_len, pts, tmp);
    Emit(pts, w, bottom, float(0.5 * s), 0.7f, out);
    if (f == 0 && rng.U() < 0.6 && pts.size() > 3) {
      const Pt r = pts[pts.size() / 2];
      const double d2 = dir + (rng.U() < 0.5 ? -1 : 1) * rng.R(0.3, 0.8), l2 = blen * rng.R(0.35, 0.6);
      Jag(rng, r, {r.x + std::cos(d2) * l2, r.y + std::sin(d2) * l2}, 0.25 * l2, min_len, sub, tmp);
      Emit(sub, w, bottom, float(0.35 * s), 0.5f, out);
    }
  }
}

// ---- the engine ----

MoodEngine::Target MoodEngine::TargetFor(const MoodInputs& in, const MoodReading& r, bool fresh) {
  Target t;
  t.colours = MoodPalette(Mood::Sunny);
  if (!fresh) return t;
  const Mood ambient = AmbientMood(in, r);
  t.colours = MoodPalette(ambient);
  const double level = in.rain_ok ? Clamp01(in.rain) : 0.0;
  switch (ambient) {
    case Mood::Storm:
      t.storm = 1;
      t.clouds = 1;
      t.rain = 0.75 + 0.25 * level;
      t.storm_rain = true;
      break;
    case Mood::Rain:  // drizzle to downpour, under lighter clouds
      t.rain = 0.45 + 0.55 * level;
      t.clouds = 0.55;
      break;
    case Mood::Fog: t.haze = 1; break;
    case Mood::Night: t.glow = 1; break;
    default: break;
  }
  const Mood top = ChooseMood(in, r);
  if (top == Mood::Wanted) {
    const int stars = std::clamp(in.wanted, 1, 5);
    t.wanted = 0.45 + 0.11 * stars;          // 1 star 0.56 ... 5 stars 1.0
    t.wanted_speed = 0.15 + 0.09 * stars;    // sweeps per second: 0.24 ... 0.6
  } else if (top == Mood::LowHealth) {
    t.health = 1;
    t.pulse_hz = r.critical ? 1.8 : 1.0;
  }
  return t;
}

MoodEngine::Target MoodEngine::Mix(const Target& a, const Target& b, double f) {
  Target t;
  auto l = [&](double x, double y) { return x + (y - x) * f; };
  t.colours = LerpColours(a.colours, b.colours, f);
  t.rain = l(a.rain, b.rain);
  t.haze = l(a.haze, b.haze);
  t.glow = l(a.glow, b.glow);
  t.storm = l(a.storm, b.storm);
  t.clouds = l(a.clouds, b.clouds);
  t.wanted = l(a.wanted, b.wanted);
  t.wanted_speed = b.wanted > 0 ? (a.wanted > 0 ? l(a.wanted_speed, b.wanted_speed) : b.wanted_speed) : a.wanted_speed;
  t.health = l(a.health, b.health);
  t.pulse_hz = b.health > 0 ? b.pulse_hz : a.pulse_hz;
  t.storm_rain = b.rain > 0 ? b.storm_rain : a.storm_rain;
  return t;
}

namespace {
bool Same(const Rgb& a, const Rgb& b) { return a == b; }
bool SameTarget(const Theme& a, const Theme& b) {
  return Same(a.header, b.header) && Same(a.header_to, b.header_to) && Same(a.panel, b.panel) &&
         Same(a.highlight, b.highlight) && Same(a.highlight_to, b.highlight_to) && Same(a.pill, b.pill) &&
         Same(a.pill_to, b.pill_to) && Same(a.dim, b.dim) && Same(a.text, b.text);
}
}  // namespace

void MoodEngine::SetInputs(const MoodInputs& in, uint64_t at_ms) {
  inputs_ = in;
  inputs_at_ = at_ms;
  have_inputs_ = true;
  reading_ = ReadMood(in, reading_);
}

void MoodEngine::Reset(uint64_t now_ms) {
  primed_ = false;
  grace_until_ = now_ms + kGraceMs;
  reset_at_ = now_ms;
  snap_pending_ = true;
  reading_.reset();  // the first read after it uses the plain thresholds
  lightning_ = LightningScheduler(seed_);
}

MoodFrame MoodEngine::Update(uint64_t now_ms, EffectsLevel level, bool flashing) {
  if (primed_ && now_ms < last_ms_) now_ms = last_ms_;
  // The script thread stamps a read after the overlay took its `now`: a stamp ahead of now is fresh.
  const uint64_t age = inputs_at_ > now_ms ? 0 : now_ms - inputs_at_;
  // The first read made after a Reset: it snaps (below), and the grace for the old inputs ends.
  const bool first_new_read = snap_pending_ && have_inputs_ && inputs_at_ >= reset_at_;
  if (first_new_read) grace_until_ = 0;
  const bool fresh = have_inputs_ && (age <= kStaleMs || now_ms < grace_until_);
  // No reading yet, or none since a Reset: the old inputs with the plain thresholds.
  const MoodReading reading = reading_ ? *reading_ : ReadMood(inputs_);
  const Target target = TargetFor(inputs_, reading, fresh);
  MoodInputs none;
  mood_ = fresh ? ChooseMood(inputs_, reading) : ChooseMood(none);
  ambient_ = fresh ? AmbientMood(inputs_, reading) : AmbientMood(none);
  if (!primed_ || first_new_read) {
    from_ = to_ = cur_ = target;
    blend_start_ = last_ms_ = now_ms;
    blend_done_ = true;  // settled: no blend from an old target
    primed_ = true;
    if (first_new_read) snap_pending_ = false;
  }
  auto differs = [](const Target& a, const Target& b) {
    auto ne = [](double x, double y) { return std::abs(x - y) > 1e-3; };
    return !SameTarget(a.colours, b.colours) || ne(a.rain, b.rain) || ne(a.haze, b.haze) || ne(a.glow, b.glow) ||
           ne(a.storm, b.storm) || ne(a.clouds, b.clouds) || ne(a.wanted, b.wanted) || ne(a.wanted_speed, b.wanted_speed) ||
           ne(a.health, b.health) || ne(a.pulse_hz, b.pulse_hz);
  };
  if (differs(target, to_)) {  // a new target: blend to it from wherever the blend is now
    from_ = cur_;
    to_ = target;
    blend_start_ = now_ms;
    blend_done_ = false;
  }
  const double p = blend_done_ ? 1.0 : Clamp01(double(now_ms - blend_start_) / double(kBlendMs));
  if (p >= 1) blend_done_ = true;
  cur_ = p >= 1 ? to_ : Mix(from_, to_, Smooth(p));
  const bool blending = p < 1;

  const double dt = double(now_ms - last_ms_) / 1000.0;
  last_ms_ = now_ms;
  const bool off = level == EffectsLevel::Off;
  const double strength = level == EffectsLevel::Subtle ? 0.5 : 1.0;
  const double speed = level == EffectsLevel::Subtle ? 0.6 : 1.0;

  MoodFrame f;
  f.colours = cur_.colours;
  f.mood = mood_;
  f.ambient = ambient_;
  MenuEffects& fx = f.fx;
  const bool moving = !off && (cur_.rain > 0.005 || cur_.haze > 0.005 || cur_.storm > 0.005 || cur_.clouds > 0.005 || cur_.wanted > 0.005 ||
                               cur_.health > 0.005);
  if (moving) motion_s_ += dt * speed;
  fx.time_s = motion_s_;

  // Behind the content.
  fx.rain = off ? 0.0 : cur_.rain * strength;
  fx.storm_rain = cur_.storm_rain;
  fx.haze = cur_.haze * (off ? 0.6 : strength);
  fx.clouds = cur_.clouds * (off ? 0.6 : strength);
  fx.glow = cur_.glow * (off ? 0.6 : (level == EffectsLevel::Subtle ? 0.6 : 1.0));
  if (!off && cur_.storm > 0.005) {
    const bool flicker = flashing && level == EffectsLevel::Full;
    const StrikeLight l = lightning_.Light(now_ms, flicker);
    const double k = cur_.storm * strength;
    fx.bolt = l.bolt * k;
    fx.sky = l.sky * k;
    fx.bolt_seed = lightning_.strike_seed();
    fx.sheet = lightning_.sheet();
    fx.bolt_width = level == EffectsLevel::Subtle ? 0.7 : 1.0;
    fx.lightning = std::max(fx.bolt, fx.sky);
  } else if (cur_.storm <= 0.005) {
    if (lightning_.started()) lightning_ = LightningScheduler(seed_);  // the next storm schedules afresh
  }

  // On the border.
  if (cur_.wanted > 0.005) {
    if (off) {  // a still red / blue border: no motion
      fx.wanted = cur_.wanted * 0.6;
      fx.wanted_phase = 0.125;
      fx.wanted_blue = 0.5;
    } else {
      phase_ = std::fmod(phase_ + dt * cur_.wanted_speed * speed, 1.0);
      fx.wanted = cur_.wanted * strength;
      fx.wanted_phase = phase_;
      if (flashing && level == EffectsLevel::Full) {
        // Red and blue alternate, at most 2.5 times a second (under WCAG 2.3.1's three flashes a second).
        const double hz = std::min(2.5, 1.0 + 1.5 * cur_.wanted_speed);
        strobe_phase_ = std::fmod(strobe_phase_ + dt * hz, 1.0);
        fx.wanted_blue = strobe_phase_ < 0.5 ? 0.0 : 1.0;
      } else {  // a slow fade between red and blue
        strobe_phase_ = std::fmod(strobe_phase_ + dt * 0.3, 1.0);
        fx.wanted_blue = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * strobe_phase_);
      }
    }
  } else {
    phase_ = 0;
  }
  if (cur_.health > 0.005) {
    if (off) {
      fx.pulse = cur_.health * 0.5;
    } else {
      // Flashing effects off: at most once a second, and a gentler swing.
      const double hz = flashing ? cur_.pulse_hz : std::min(cur_.pulse_hz, 1.0);
      pulse_phase_ = std::fmod(pulse_phase_ + dt * hz, 1.0);
      const double wave = 0.5 - 0.5 * std::cos(2 * std::numbers::pi * pulse_phase_);
      fx.pulse = cur_.health * strength * (flashing ? 0.3 + 0.7 * wave : 0.55 + 0.35 * wave);
    }
  } else {
    pulse_phase_ = 0;
  }
  f.animating = blending || moving;
  return f;
}

}  // namespace leonida
