// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8a: Leonida v0.6's Self Menu (labels, order, ranges and options from the v0.6 menu; config
// keys from CONFIG.md, docs/leonida-features.md Part C). Natives and their argument order follow
// Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; see hashes.h), or a trusted ScriptHook VI NativeDB
// entry (CC BY 4.0; hashes.h NativeDB section, docs/leonida-features.md Part F). Rows whose native is not
// identified with confidence on this build are registered unavailable, with the reason.
#include "self.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "hashes.h"
#include "invoke.h"
#include "joaat.h"
#include "noclip.h"
#include "rows.h"
#include "self_logic.h"
#include "teleport.h"

namespace leonida::features {

namespace {

using namespace rows;

// Script-thread state shared by rows that feed each other.
struct SelfState {
  double health_pct = 50;  // "Health (%)" feeds "Set health"
  double alpha_pct = 0;    // "Invisible alpha (%)" feeds "Invisible"
  bool invisible = false;
  size_t wet_option = 0;   // "Wet clothes up to (% of body)": its option number, re-applied by its tick
  // Whether this session has sent the row's "on" value (and not yet its "Off" value). Leonida sends Infinite breath's
  // off value only to a ped it set (applied flag var 0x14ea30, menu 0xa9da / 0xaa4f) and Wet clothes' "Off" call only
  // when the value changes to 0 (it keeps the last value in var 0x1843a8, menu 0x4081f / 0x408a9); so a row loaded
  // already off from saved settings, or switched off twice, sends nothing.
  bool breath_set = false;
  bool wet_set = false;
  // Phase 2 (ws2), from worldsmith by worldsmithh (toggles.rs): the same rule for the proof rows (one shared mask,
  // proofs_sent = the last mask sent was not 0), Stagger-proof, No fall damage and Fast health regen.
  bool bullet = false, fire = false, explosion = false;
  bool proofs_sent = false;
  bool stagger_set = false;
  bool fall_set = false;
  bool regen_set = false;
  // No clip (ws2, from worldsmith by worldsmithh (toggles.rs) fly / land): the entity held (frozen, no collision)
  // since the last landing and whether it is a car, the "No clip speed" pick, and the game timer at the last tick
  // (noclip_timed: there is one). Only a held entity is landed: off with nothing held sends nothing.
  std::optional<EntityHandle> noclip_held;
  bool noclip_car = false;
  float noclip_mps = kNoclipSpeedMps[1];
  bool noclip_timed = false;
  int32_t noclip_timer = 0;
};

// Reasons, shared by many rows.
const char* const kNoNative = "no native for it is identified on this build (Leonida's PS5 handlers are not mapped to hashes)";
const char* const kTodoMap =
    "Leonida does it without a native call the extraction could find (memory write or detour hook, Part C TODO-map)";
const char* const kFlight =
    "its natives are known (Worldsmith's fly / jetpack) but its own flight controls are not ported yet";
const char* const kPossess = "needs the nearest-ped search over the game's ped pool (not ported yet)";
// Rows whose only linked Leonida calls (docs/leonida-features.md Part G) are in one shared helper.
const char* const kHelper9a125 =
    "Leonida's only linked call is in helper menu 0x9a125 (Part G: ps5:0x6c3a1f0, argc 3, the ped and a value), "
    "which several Self rows share; no trusted native is identified for it";
const char* const kHelper9c351 =
    "Leonida's only linked call is in helper menu 0x9c351 (Part G: ps5:0x6b5b310, argc 4, arg 2 = 1, arg 3 = 1), "
    "which Jetpack shares; no trusted native is identified for it";

// Leonida's values (docs/leonida-features.md Part G, links of the rows' variables), each from the call cited.
// Infinite breath (var 0x14ea60): Leonida call at menu 0xa9c5, arg 2 = 0x47c35000 (100000.0f), high path(on);
// Leonida call at menu 0xaa4a, arg 2 = 0xbf800000 (-1.0f), high path(off/on), made once when the row goes off, to the
// ped it set. Native: SET_PED_MAX_TIME_UNDERWATER, not its same-shape trusted sibling SET_PED_MAX_TIME_IN_WATER
// 0xF99DEEC2BC37AE96 (corroborated, argc 3, (ped, float value)): the row is about breath under water, and Leonida's
// "Sink in water (infinite breath)" callback menu 0x9c2c1 (read by hand: menu 0x3fd11 hands it to helper 0x9c0a1 with
// that row's var 0x182344; Part G does not link it to a row) calls the same handler ps5:0x6c534c0 (menu 0x9c2db,
// argc 3) with the same 100000.0f / -1.0f pair.
constexpr float kBreathOn = 100000.0f;
constexpr float kBreathOff = -1.0f;
// Wet clothes up to (var 0x182330, its option number, CONFIG.md): Leonida call at menu 0x40874, arg 2 =
// float(var 0x182330) * 0.4975f (0x3efeb852), high data.
constexpr float kWetHeightPerOption = 0.4975f;

// A toggle that sets one per-ped flag native: (ped, on ? on_arg : off_arg), re-applied every 2 s.
RowSpec PedFlag(Path path, std::string label, std::string key, uint64_t native, bool on_arg) {
  RowSpec s = Row(std::move(path), std::move(label), ItemKind::Toggle, std::move(key));
  s.apply = [native, on_arg](const RowValue& v) {
    const EntityHandle ped = PlayerPed();
    if (!IsNull(ped)) Call(native, ped, v.on ? on_arg : !on_arg);
  };
  s.tick = [native, on_arg] {
    const EntityHandle ped = PlayerPed();
    if (!IsNull(ped)) Call(native, ped, on_arg);
  };
  s.tick_ms = kReapplyMs;
  return s;
}

void SetHealth(EntityHandle ped, uint32_t hp) { Call(hash::SET_ENTITY_HEALTH, ped, hp, 0, 0, 1, 1); }

// from worldsmith by worldsmithh (toggles.rs): Self > Health & body, phase 2. Each helper sends one row's "on" values
// (the row's apply and its 1 s tick) or its "off" values; none sends anything with no player ped.
void SendProofs(SelfState& st, EntityHandle ped) {
  const uint64_t mask = ProofMask(st.bullet, st.fire, st.explosion);
  if (mask == 0 && !st.proofs_sent) return;  // nothing set by this session, nothing to give back
  Call(hash::SET_ENTITY_PROOFS, ped, mask, 0);
  st.proofs_sent = mask != 0;
}

void StaggerOn(SelfState& st, EntityHandle ped) {
  Call(hash::SET_RAGDOLL_BLOCKING_FLAGS, ped, hash::kAllRagdollBlocks);
  Call(hash::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT, ped, false);
  st.stagger_set = true;
}

void FallOn(SelfState& st, EntityHandle ped) {
  const uint64_t player = PlayerIndex();
  Call(hash::SET_PLAYER_DEFENSE_TYPE_MODIFIER, player, hash::kFallDamageType, 0.0f);
  Call(hash::SET_PED_FALL_DAMAGE_SCALE, ped, -1.0f);
  st.fall_set = true;
}

void RegenOn(SelfState& st) {
  Call(hash::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER, PlayerIndex(), hash::kRegenMult);
  st.regen_set = true;
}

// from worldsmith by worldsmithh (toggles.rs): Self > Movement > No clip, phase 2.
// hold :1293-1296: frozen with no collision while held, unfrozen with collision when let go.
void NoclipHold(EntityHandle e, bool on) {
  Call(hash::FREEZE_ENTITY_POSITION, e, on);
  Call(hash::SET_ENTITY_COLLISION, e, !on, 0, 0);
}

// dims :1232-1237: the min corner's z of the entity's model (GET_MODEL_DIMENSIONS writes two packed vectors into our
// own buffers); nullopt when a call is refused.
std::optional<float> ModelMinZ(EntityHandle e) {
  // from worldsmith by worldsmithh (toggles.rs :1233-1235): the whole 64-bit key goes into GET_MODEL_DIMENSIONS
  const std::optional<uint64_t> model = TryCall<uint64_t>(hash::GET_ENTITY_MODEL, e);
  if (!model) return std::nullopt;
  uint64_t lo[2] = {}, hi[2] = {};
  if (!TryCall<uint64_t>(hash::GET_MODEL_DIMENSIONS, *model, &lo[0], &hi[0])) return std::nullopt;
  const float z = std::bit_cast<float>(static_cast<uint32_t>(lo[1]));
  if (!std::isfinite(z)) return std::nullopt;
  return z;
}

// fly :1298-1328, every script tick while on: the car in use, else the player; a different entity than the one held
// lets the old one go first. Held, turned to the camera's yaw and, with fly input and game time passed since the
// last tick (none on the first), moved along the camera at the picked speed.
void NoclipTick(SelfState& st) {
  const Carried c = CarriedEntity();
  if (IsNull(c.entity)) return;
  if (st.noclip_held && *st.noclip_held != c.entity) NoclipHold(*st.noclip_held, false);
  st.noclip_held = c.entity;
  st.noclip_car = c.car;
  NoclipHold(c.entity, true);
  const std::optional<Vector3> rot = TryCall<Vector3>(hash::GET_GAMEPLAY_CAM_ROT, 2);
  if (!rot) return;
  const float pitch = rot->x, yaw = rot->z;  // radians on this build
  Call(hash::SET_ENTITY_HEADING, c.entity, yaw);
  // The Drift pattern: the time since the last tick from the game's clock (a pause or two ticks in one frame: none).
  const int32_t timer = Call<int32_t>(hash::GET_GAME_TIMER);
  const int64_t gap_ms = st.noclip_timed ? int64_t{timer} - int64_t{st.noclip_timer} : 0;
  st.noclip_timer = timer;
  st.noclip_timed = true;
  if (gap_ms <= 0) return;
  // The step from the origin is the move; the entity's place is read only when there is one (input on some axis).
  const std::optional<V3> d = NoclipStep({}, pitch, yaw, LatestFlyInput(), st.noclip_mps, float(gap_ms) / 1000.0f);
  if (!d) return;
  const std::optional<Vector3> p = TryCall<Vector3>(kGetEntityCoords, c.entity, 0);
  if (!p) return;
  Call(hash::SET_ENTITY_COORDS_NO_OFFSET, c.entity, Vector3{p->x + d->x, p->y + d->y, p->z + d->z}, 0, 1, 1, -1.0f);
}

// land :1331-1350, on off and ResetAll: the held entity is let go and put on the ground below it (probed from 1 m
// above it, else from 1000 m), its model's depth plus 0.1 m up; a car is then set on its wheels. With no ground hit
// it is only let go, where it is. Nothing held: no call.
void NoclipLand(SelfState& st) {
  if (!st.noclip_held) return;
  const EntityHandle e = *st.noclip_held;
  const bool car = st.noclip_car;
  st.noclip_held.reset();
  st.noclip_car = false;
  st.noclip_timed = false;
  NoclipHold(e, false);
  const std::optional<Vector3> p = TryCall<Vector3>(kGetEntityCoords, e, 0);
  if (!p) return;
  std::optional<float> ground = GroundZ(p->x, p->y, p->z + 1.0f);
  if (!ground) ground = GroundZ(p->x, p->y, kNoclipGroundFromZ);
  if (!ground) return;
  Call(hash::SET_ENTITY_COORDS_NO_OFFSET, e, Vector3{p->x, p->y, NoclipLandZ(*ground, ModelMinZ(e))}, 0, 1, 1, -1.0f);
  if (car) Call(hash::SET_VEHICLE_ON_GROUND_PROPERLY, e, 0, 0, 0);
}

// Clean player / Auto-clean (NativeDB, Part F): each native takes only the ped (argc 2 = the 16-byte handle).
void ClearBloodAndDirt(EntityHandle ped) {
  Call(hash::CLEAR_PED_BLOOD_DAMAGE, ped);
  Call(hash::CLEAR_PED_ENV_DIRT, ped);
}

// Wet clothes up to: option n (1-4 = 25-100 % of the body) wets the ped up to n * 0.4975f (float math, as Leonida).
void SetWetHeight(EntityHandle ped, size_t option) {
  Call(hash::SET_PED_WETNESS_HEIGHT, ped, static_cast<float>(option) * kWetHeightPerOption);
}

void SetAlpha(EntityHandle ped, double pct) {
  Call(hash::SET_ENTITY_ALPHA, ped, uint32_t(std::lround(pct * 255.0 / 100.0)), 0);
}

// Leonida's slow-motion table (menu.elf 0xfb700), shared by Slow motion and Time while menu is open.
constexpr float kScale[] = {1.0f, 0.75f, 0.5f, 0.25f};

// Script-thread state of the time scale (Slow motion rows and Time while menu is open).
float g_time_scale = 1;     // the Slow motion rows' scale
bool g_menu_slow = false;   // Time while menu is open = Slow motion
float g_sent = 1;           // the last scale sent to the game
unsigned g_menu_ticks = 0;  // Time while menu is open: ticks since the last re-send

std::atomic<bool (*)()> g_menu_shown{nullptr};

bool MenuShown() {
  bool (*fn)() = g_menu_shown.load();
  return fn && fn();
}

// What the game should run at now.
float Effective() { return g_menu_slow && MenuShown() ? kScale[3] : g_time_scale; }

void SendScale(float scale) {
  Call(hash::SET_TIME_SCALE, scale);
  g_sent = scale;
}

}  // namespace

void SetMenuShownQuery(bool (*shown)()) { g_menu_shown.store(shown); }

RowSpec SlowMotionRow(std::vector<std::string> path) {
  RowSpec s = List(std::move(path), "Slow motion", {"Off", "75%", "50%", "25%"}, 0);
  s.shared = "slowMotion";  // var 0x14ea68: one value for both rows
  s.apply = [](const RowValue& v) {
    g_time_scale = kScale[v.index < 4 ? v.index : 0];
    SendScale(Effective());
  };
  s.tick = [] { SendScale(Effective()); };
  return s;
}

RowSpec TimeWhileMenuOpenRow(std::vector<std::string> path) {
  RowSpec s = List(std::move(path), "Time while menu is open", {"Off", "Slow motion"}, 0, "miscTimeWhileMenuIsOpen");
  s.apply = [](const RowValue& v) {
    g_menu_slow = v.index == 1;
    g_menu_ticks = 0;
    const float want = Effective();  // off: the Slow motion rows' own scale
    if (want != g_sent) SendScale(want);
  };
  s.tick = [] {
    const float want = Effective();
    if (want != g_sent || (want != 1.0f && ++g_menu_ticks % 10 == 0)) SendScale(want);
  };
  s.tick_ms = 100;
  s.engaged = [] { return g_sent != g_time_scale; };
  return s;
}

void AddSelfMenu(FeatureRegistry& reg) {
  auto st = std::make_shared<SelfState>();
  const Path self{"Self Menu"};
  const Path health{"Self Menu", "Health & body"};
  const Path move{"Self Menu", "Movement"};
  const Path abil{"Self Menu", "Abilities"};
  const Path walk{"Self Menu", "Abilities", "Walk on water / air, flight"};
  const Path body{"Self Menu", "Abilities", "Body, look, sound"};
  const Path stealth{"Self Menu", "Stealth & invisibility"};
  const Path possess{"Self Menu", "Possess, clone, forcefield"};

  // ---- Self Menu ----
  reg.Add(PedFlag(self, "God mode", "godMode", hash::SET_ENTITY_INVINCIBLE, true));
  {
    RowSpec s = Row(self, "Full heal", ItemKind::Action);
    s.apply = [](const RowValue&) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      const uint32_t max = Call<uint32_t>(hash::GET_PED_MAX_HEALTH, ped);
      if (max) SetHealth(ped, max);
    };
    reg.Add(std::move(s));
  }
  {
    // Worldsmith's refill (character.rs): the standard profile, then every zone that has a max.
    // It does not put a vest on (that needs a script task); with no vest nothing changes.
    RowSpec s = Row(self, "Refill armour", ItemKind::Action);
    s.apply = [](const RowValue&) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      Call(hash::SET_ARMOUR_PROFILE, ped, Joaat("standard_player_armour"));
      for (const uint64_t zone : {1, 0, 2, 3, 4, 5}) {
        const float max = Call<float>(hash::ARMOUR_ZONE_MAX, ped, zone);
        if (max > 0) Call(hash::SET_ARMOUR_ZONE_HEALTH, ped, max, zone);
      }
    };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(self, "First person (on foot)", ItemKind::Toggle, "selfFirstPerson"),
              "Worldsmith switches the view through a game camera function, not a native; no native is identified"));

  // ---- Health & body ----
  {
    // Health refilled whenever it drops (the ped still ragdolls and reacts, unlike God mode). Dead
    // (0) is left alone.
    RowSpec s = Row(health, "Infinite health (ragdoll)", ItemKind::Toggle, "infiniteHealth");
    s.apply = [](const RowValue&) {};
    s.tick = [] {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      const uint32_t hp = Call<uint32_t>(hash::GET_ENTITY_HEALTH, ped);
      const uint32_t max = Call<uint32_t>(hash::GET_PED_MAX_HEALTH, ped);
      if (hp > 0 && hp < max) SetHealth(ped, max);
    };
    s.tick_ms = 250;
    reg.Add(std::move(s));
  }
  reg.Add(PedFlag(health, "No ragdoll", "noRagdoll", hash::SET_PED_CAN_RAGDOLL, false));
  {
    // SET_PED_MAX_TIME_UNDERWATER (NativeDB, argc 3 = Leonida's calls at menu 0xa9c5 and 0xaa4a) with Leonida's on
    // and off values (kBreathOn / kBreathOff above; why not SET_PED_MAX_TIME_IN_WATER: there). Leonida sends the on
    // value once per ped; the port re-sends it every 2 s so it follows a new ped. The off value goes to the current
    // player, and only if this session sent the on value since the last off (SelfState::breath_set).
    RowSpec s = Row(health, "Infinite breath", ItemKind::Toggle, "infiniteBreath");
    s.apply = [st](const RowValue& v) {
      const EntityHandle ped = PlayerPed();
      if (v.on) {
        if (IsNull(ped)) return;
        Call(hash::SET_PED_MAX_TIME_UNDERWATER, ped, kBreathOn);
        st->breath_set = true;
        return;
      }
      if (st->breath_set && !IsNull(ped)) Call(hash::SET_PED_MAX_TIME_UNDERWATER, ped, kBreathOff);
      st->breath_set = false;
    };
    s.tick = [st] {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      Call(hash::SET_PED_MAX_TIME_UNDERWATER, ped, kBreathOn);
      st->breath_set = true;
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(health, "Health (%)", 5, 100, 5, 50, "healthBodyHealth");
    s.apply = [st](const RowValue& v) { st->health_pct = v.value; };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(health, "Set health", ItemKind::Action);
    s.apply = [st](const RowValue&) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      const uint32_t max = Call<uint32_t>(hash::GET_PED_MAX_HEALTH, ped);
      if (max) SetHealth(ped, uint32_t(std::lround(max * st->health_pct / 100.0)));
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(health, "Suicide", ItemKind::Action);
    s.apply = [](const RowValue&) {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) SetHealth(ped, 0);
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(health, "Infinite stamina", ItemKind::Toggle, "infiniteStamina");
    s.apply = [](const RowValue& v) {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) Call(hash::SET_PED_CONFIG_FLAG, ped, hash::kInfiniteStaminaFlag, v.on);
    };
    s.tick = [] {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) Call(hash::SET_PED_CONFIG_FLAG, ped, hash::kInfiniteStaminaFlag, true);
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(health, "Infinite focus", ItemKind::Toggle, "infiniteFocus");
    s.apply = [](const RowValue&) {};  // the meter is topped up by the tick; off leaves it to drain
    s.tick = [] {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) Call(hash::SET_SPECIAL_ABILITY_METER, ped, 0, 1.0f);
    };
    s.tick_ms = 500;
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(health, "Focus on any model", ItemKind::Toggle), kNoNative));
  {
    // Blood, dirt and wetness cleared at once (NativeDB CLEAR_PED_BLOOD_DAMAGE, CLEAR_PED_ENV_DIRT,
    // CLEAR_PED_WETNESS), each (ped), argc 2 = Leonida's calls at menu 0xa023, 0xa043 and 0xa053 (Part G, high path).
    // Not ported: Leonida's argc-4 call at menu 0xa033 (arg 2 = 17, arg 3 = 0) and, while Lock sweat is off, its
    // argc-2 call at menu 0xa071; no trusted native is identified for either.
    RowSpec s = Row(health, "Clean player", ItemKind::Action);
    s.apply = [](const RowValue&) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      ClearBloodAndDirt(ped);
      Call(hash::CLEAR_PED_WETNESS, ped);
    };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(health, "Lock sweat", ItemKind::Toggle, "healthBodyLockSweat"),
              "SET_PED_SWEAT (NativeDB) has argc 3, but Lock sweat's only linked Leonida call (Part G: menu 0xa071) "
              "has argc 2; the sweat calls it guards (menu 0xa0b7-0xa293) are a hand reading, not a linked call"));
  reg.Add(Off(Slider(health, "Sweat (%)", 0, 100, 10, 0, "healthBodySweat"),
              "Leonida applies it only while Lock sweat is on (CONFIG.md: moving it turns Lock sweat on; menu "
              "0xa0b7), and Lock sweat is not available"));
  {
    // SET_PED_WETNESS_HEIGHT (NativeDB, argc 3 = Leonida's call at menu 0x40874) at Leonida's height
    // (kWetHeightPerOption above), re-applied every second (Leonida: every 60 frames). "Off": CLEAR_PED_WETNESS
    // (argc 2 = Leonida's call at menu 0x4089e to ps5:0x6c3c380, the ped only). That this call is the "Off" one was
    // read from the disassembly, not from Part G (rows.tsv labels it "high path(value 1)"): at menu 0x40842 a value of
    // 0 jumps to 0x4088d, which sets up this call. Leonida makes it only when the value changes to 0 (last value in var
    // 0x1843a8); the port sends it only if this session wetted the player since the last Off (SelfState::wet_set), so
    // loading saved settings at Off does not dry a player wet from swimming. Not ported: the call Leonida makes after
    // the height (menu 0x4089e, argc 3, arg 2 = 1.0f); no trusted native is identified for it.
    RowSpec s = List(health, "Wet clothes up to (% of body)", {"Off", "25", "50", "75", "100"}, 0,
                     "healthBodyWetClothesUpTo");
    s.apply = [st](const RowValue& v) {
      st->wet_option = v.index;
      const EntityHandle ped = PlayerPed();
      if (v.index != 0) {
        if (IsNull(ped)) return;
        SetWetHeight(ped, v.index);
        st->wet_set = true;
        return;
      }
      if (st->wet_set && !IsNull(ped)) Call(hash::CLEAR_PED_WETNESS, ped);
      st->wet_set = false;
    };
    s.tick = [st] {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped) || st->wet_option == 0) return;
      SetWetHeight(ped, st->wet_option);
      st->wet_set = true;
    };
    s.tick_ms = 1000;
    reg.Add(std::move(s));
  }
  {
    // Blood and dirt cleared every 500 ms while on (CLEAR_PED_BLOOD_DAMAGE, CLEAR_PED_ENV_DIRT, argc 2). Leonida's
    // Auto-clean block (menu 0x408af-0x4090b, every 30 frames; Part G has only low links for it, the guard of var
    // 0x18232c was read by hand) calls ps5:0x6c43c40 (argc 2), ps5:0x6c55e90 (argc 4, 17, 0) and ps5:0x6c3c290
    // (argc 2): not the "Off" call of Wet clothes (ps5:0x6c3c380), so the port leaves wetness alone. The argc-4 call
    // is not ported (no trusted native is identified for it). Off gives nothing back (cleaning is not undone).
    RowSpec s = Row(health, "Auto-clean", ItemKind::Toggle, "healthBodyAutoClean");
    s.apply = [](const RowValue&) {};
    s.tick = [] {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) ClearBloodAndDirt(ped);
    };
    s.tick_ms = 500;
    reg.Add(std::move(s));
  }

  // ---- Health & body, phase 2 (from worldsmith by worldsmithh, toggles.rs) ----
  {
    // The three proofs share one SET_ENTITY_PROOFS mask: a row switched off sends the mask of the rest (0 once the last
    // is off, and only if this session sent a mask), and the 1 s tick re-asserts it.
    struct ProofRow {
      const char* label;
      const char* key;
      bool SelfState::*flag;
    };
    for (const ProofRow& pr : {ProofRow{"Bulletproof", "healthBodyBulletproof", &SelfState::bullet},
                               ProofRow{"Fireproof", "healthBodyFireproof", &SelfState::fire},
                               ProofRow{"Explosion-proof", "healthBodyExplosionProof", &SelfState::explosion}}) {
      RowSpec s = Row(health, pr.label, ItemKind::Toggle, pr.key);
      const auto flag = pr.flag;
      s.apply = [st, flag](const RowValue& v) {
        st.get()->*flag = v.on;
        const EntityHandle ped = PlayerPed();
        if (!IsNull(ped)) SendProofs(*st, ped);
      };
      s.tick = [st] {
        const EntityHandle ped = PlayerPed();
        if (!IsNull(ped)) SendProofs(*st, ped);
      };
      s.tick_ms = hash::kWsSlowTickMs;
      reg.Add(std::move(s));
    }
  }
  {
    RowSpec s = Row(health, "Stagger-proof", ItemKind::Toggle, "healthBodyStaggerProof");
    s.apply = [st](const RowValue& v) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      if (v.on) {
        StaggerOn(*st, ped);
        return;
      }
      if (!st->stagger_set) return;
      Call(hash::CLEAR_RAGDOLL_BLOCKING_FLAGS, ped, hash::kAllRagdollBlocks);
      Call(hash::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT, ped, true);
      st->stagger_set = false;
    };
    s.tick = [st] {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) StaggerOn(*st, ped);
    };
    s.tick_ms = hash::kWsSlowTickMs;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(health, "No fall damage", ItemKind::Toggle, "healthBodyNoFallDamage");
    s.apply = [st](const RowValue& v) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      if (v.on) {
        FallOn(*st, ped);
        return;
      }
      if (!st->fall_set) return;
      const uint64_t player = PlayerIndex();
      Call(hash::SET_PED_FALL_DAMAGE_SCALE, ped, hash::kFallScaleDefault);
      Call(hash::SET_PLAYER_DEFENSE_TYPE_MODIFIER, player, hash::kFallDamageType, 1.0f);
      st->fall_set = false;
    };
    s.tick = [st] {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) FallOn(*st, ped);
    };
    s.tick_ms = hash::kWsSlowTickMs;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(health, "Fast health regen", ItemKind::Toggle, "healthBodyFastHealthRegen");
    s.apply = [st](const RowValue& v) {
      if (IsNull(PlayerPed())) return;
      if (v.on) {
        RegenOn(*st);
        return;
      }
      if (!st->regen_set) return;
      Call(hash::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER, PlayerIndex(), 1.0f);
      st->regen_set = false;
    };
    s.tick = [st] {
      if (!IsNull(PlayerPed())) RegenOn(*st);
    };
    s.tick_ms = hash::kWsSlowTickMs;
    reg.Add(std::move(s));
  }

  // ---- Movement ----
  reg.Add(Off(Row(move, "Super jump", ItemKind::Toggle, "movementSuperJump"),
              "Leonida's calls under it (Part G: menu 0xa7e0 argc 2, 0xa867 argc 3, 0xa8cf argc 3, 0xa96b argc 4) are "
              "not identified with trusted natives, and the push it gives (menu 0xa96b, arg 3) is not determined"));
  reg.Add(Off(Slider(move, "Jump height", 1, 10, 1, 5, "movementJumpHeight"), kNoNative));
  reg.Add(Off(Row(move, "Super run", ItemKind::Toggle, "movementSuperRun"),
              "Worldsmith's fast run writes a game memory field, not a native; Leonida's calls under it (Part G: menu "
              "0xa355-0xa75b) are not identified with trusted natives and pass no determined speed"));
  reg.Add(Off(List(move, "Run speed", {"x2", "x3", "x4", "x5"}, 1, "movementRunSpeed"), kNoNative));
  {
    // Worldsmith's slow motion (toggles.rs): SET_TIME_SCALE every tick, 1.0 to restore.
    reg.Add(SlowMotionRow(move));
  }
  {
    // from worldsmith by worldsmithh (toggles.rs): fly every script tick while on, land on off and ResetAll (unload,
    // hot reload). The fly input (drive_input.h) is neutral while the menu is open, so the menu only holds the player.
    RowSpec s = Row(move, "No clip (L1/R1 down/up, L3 fast)", ItemKind::Toggle);
    s.apply = [st](const RowValue& v) {
      if (!v.on) NoclipLand(*st);  // on: the tick holds from the next script tick
    };
    s.tick = [st] { NoclipTick(*st); };
    s.tick_ms = 0;
    s.engaged = [st] { return st->noclip_held.has_value(); };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = List(move, "No clip speed", {"Slow", "Normal", "Fast", "Very fast", "Max"}, 1, "movementNoClipSpeed");
    s.apply = [st](const RowValue& v) {
      st->noclip_mps = kNoclipSpeedMps[std::min(v.index, std::size(kNoclipSpeedMps) - 1)];
    };
    s.engaged = [] { return false; };  // a setting, not a change of the game
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(move, "Walk through walls", ItemKind::Toggle), kTodoMap));

  // ---- Abilities ----
  reg.Add(Off(Row(abil, "Superman (R1 up, L1 down, L3 fast)", ItemKind::Toggle), kFlight));
  // Re-applied every 2 s so it follows the ped after a death or a character switch.
  reg.Add(PedFlag(abil, "Freeze position", "", hash::FREEZE_ENTITY_POSITION, true));
  reg.Add(Off(List(abil, "Fast swim", {"Off", "x2", "x3", "x4"}, 0, "abilitiesFastSwim"), kNoNative));
  reg.Add(Off(Row(abil, "Ragdoll now", ItemKind::Action), "no ragdoll-now native (SET_PED_TO_RAGDOLL) is identified"));
  reg.Add(Off(Row(abil, "Seatbelt", ItemKind::Toggle, "abilitiesSeatbelt"), kHelper9a125));
  reg.Add(Off(Row(abil, "Burn mode (fire-proof)", ItemKind::Toggle, "abilitiesBurnMode"),
              "START_ENTITY_FIRE and STOP_ENTITY_FIRE (NativeDB) have the argc of Leonida's calls (Part G: menu 0x40800, "
              "argc 5, 1.0f, 0, 0; menu 0x3fa9a, argc 4, 0, 0), but its fire-proofing call (helper menu 0x9bff6, "
              "ps5:0x6c554a0, argc 4) is not identified; set alight without it, the player would burn"));
  reg.Add(Off(List(walk, "Walk on", {"Off", "Water", "Air (R1 up, L1 down)"}, 0), kHelper9c351));
  reg.Add(Off(Row(walk, "Magic carpet (air + board)", ItemKind::Toggle), kHelper9c351));
  reg.Add(Off(Row(walk, "Jetpack (Superman keys)", ItemKind::Toggle), kFlight));
  reg.Add(Off(Row(walk, "Smash (lift, then slam)", ItemKind::Action), kNoNative));
  reg.Add(Off(Row(walk, "Psychokinesis (cars float round me)", ItemKind::Toggle),
              "Leonida's calls under it (Part G: menu 0x40ef0 argc 2, 0x40f46 argc 4, arguments not determined) are "
              "not identified with trusted natives"));
  reg.Add(Off(Row(walk, "Throw the floating cars", ItemKind::Action),
              "its only linked Leonida calls are the shared action helper menu 0x5c598's (Part G: PLAYER_PED_ID, "
              "ps5:0x6b5d2e0); the throw itself is in no call the extraction linked"));
  reg.Add(Off(Row(walk, "Sink in water (infinite breath)", ItemKind::Toggle), kNoNative));
  reg.Add(Off(Row(body, "Flash invisibility", ItemKind::Toggle, "bodyLookSoundFlashInvisibility"), kNoNative));
  reg.Add(Off(List(body, "Stance", {"Off", "Crouch", "Action mode"}, 0, "bodyLookSoundStance"), kHelper9a125));
  reg.Add(Off(Row(body, "Thin body (squeeze through gaps)", ItemKind::Toggle, "bodyLookSoundThinBody"), kHelper9a125));
  reg.Add(Off(Row(body, "Mute pain sounds", ItemKind::Toggle, "bodyLookSoundMutePainSounds"), kHelper9a125));
  reg.Add(Off(List(body, "Noise (?)", {"Off", "Silent", "25 %", "50 %", "75 %"}, 0, "bodyLookSoundNoise"),
              "Leonida's only linked call (Part G: helper menu 0x9c341) has an undetermined handler and argc "
              "(ps5:0x6bb7560 or ps5:0x6bb76e0, argc 1 or 2)"));
  reg.Add(Off(Row(body, "Keep model after death", ItemKind::Toggle, "bodyLookSoundKeepModelAfterDeath"), kNoNative));
  reg.Add(Off(Slider(body, "Damage pack #", 0, 1066, 1, 0),
              "APPLY_PED_DAMAGE_PACK (NativeDB) takes a damage-pack hash; which pack each number stands for is not sourced"));
  reg.Add(Off(Row(body, "Apply damage pack", ItemKind::Action),
              "APPLY_PED_DAMAGE_PACK (NativeDB) is named, but the pack for each Damage pack # and its damage and "
              "multiplier values are not sourced"));
  {
    // CLEAR_PED_BLOOD_DAMAGE (NativeDB), the player ped only: Leonida's one call for the row, menu 0x3edf3 (Part G,
    // high path of pending 0x11a3a0 == 259), argc 2 (PLAYER_PED_ID's result); no constants.
    RowSpec s = Row(body, "Clear blood", ItemKind::Action);
    s.apply = [](const RowValue&) {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) Call(hash::CLEAR_PED_BLOOD_DAMAGE, ped);
    };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(abil, "Ghost rider", ItemKind::Toggle, "abilitiesGhostRider"),
              "Leonida's linked calls are all inside helpers (Part G medium links: menu 0x9de55, 0x9b7db, 0x9df37), "
              "several with undetermined handlers or arguments; none is identified with a trusted native"));
  reg.Add(Off(CrossAction(List(abil, "Explode myself (deadly)",
                   {"Off", "Grenade", "Sticky bomb", "Molotov", "Big fire", "Hi-octane", "Car", "Plane", "Petrol pump",
                    "Train", "Tanker", "Truck", "Helicopter", "Boat", "Rocket", "Torpedo", "Dynamite", "Dynamite stack",
                    "Lightning", "Firework", "Gas canister", "Lantern", "Smoke", "Tear gas", "Steam", "Flame jet",
                    "Water jet", "Extinguisher", "Bird crap"},
                   0)),
              "ADD_EXPLOSION is known (Worldsmith) but not this build's explosion-type ids for Leonida's options"));
  reg.Add(Off(Row(abil, "Hulk: god, jump, punch", ItemKind::Toggle, "abilitiesHulkGodJumpPunch"), kTodoMap));

  // ---- Stealth & invisibility ----
  reg.Add(PedFlag(stealth, "Everyone ignores you", "stealthInvisibilityEveryoneIgnoresYou",
                  hash::SET_EVERYONE_IGNORE_PLAYER, true));
  reg.Add(Off(Row(stealth, "Undetectable (NPCs and police can't see you)", ItemKind::Toggle,
                  "stealthInvisibilityUndetectable"),
              kTodoMap));
  {
    // The ped drawn at "Invisible alpha (%)" (0 = not drawn), like Worldsmith's see-through toggle.
    RowSpec s = Row(stealth, "Invisible", ItemKind::Toggle, "stealthInvisibilityInvisible");
    s.apply = [st](const RowValue& v) {
      st->invisible = v.on;
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      if (v.on) SetAlpha(ped, st->alpha_pct);
      else Call(hash::RESET_ENTITY_ALPHA, ped);
    };
    s.tick = [st] {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) SetAlpha(ped, st->alpha_pct);
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(stealth, "Invisible alpha (%)", 0, 100, 10, 0, "stealthInvisibilityInvisibleAlpha");
    s.apply = [st](const RowValue& v) {
      st->alpha_pct = v.value;
      if (!st->invisible) return;
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) SetAlpha(ped, st->alpha_pct);
    };
    reg.Add(std::move(s));
  }

  // ---- Possess, clone, forcefield ----
  reg.Add(Off(List(possess, "Forcefield", {"Off", "Push", "Destroy", "Push + Destroy"}, 0, "possessCloneForcefieldForcefield"), kNoNative));
  reg.Add(Off(Slider(possess, "Possess radius (m)", 10, 500, 10, 150, "possessCloneForcefieldPossessRadius"), kPossess));
  reg.Add(Off(Row(possess, "Possess nearest ped", ItemKind::Action), kPossess));
  reg.Add(Off(Row(possess, "Return to my character", ItemKind::Action), kPossess));
  reg.Add(Off(Row(possess, "Hold Square to possess", ItemKind::Toggle, "possessCloneForcefieldHoldSquareToPossess"),
              kPossess));
  reg.Add(Off(Row(possess, "Clone yourself", ItemKind::Action), "no clone-ped native is identified"));
  reg.Add(Off(Row(possess, "Delete clones", ItemKind::Action), "no clone-ped native is identified"));
}

}  // namespace leonida::features
