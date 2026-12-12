// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f2: the Fun Menu; see fun.h. Credit: worldsmith by worldsmithh (GPL-3.0-or-later).
#include "fun.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "hashes.h"
#include "invoke.h"
#include "natives.h"
#include "rows.h"
#include "script_task.h"
#include "self.h"

namespace leonida::features {

namespace {

using namespace rows;

const char* const kNoNative = "no native for it is identified on this build (Leonida's PS5 handlers are not mapped to hashes)";
const char* const kTodoMap =
    "Leonida does it without a native call the extraction could find (memory write or detour hook, Part C TODO-map)";
const char* const kPeds =
    "needs the nearby-ped search over the game's ped pool (Worldsmith's peds_near reads the pool from memory at fixed "
    "offsets); not ported";
const char* const kCars =
    "needs the nearby-vehicle search over the game's vehicle pool (memory at fixed offsets); not ported";
const char* const kAll =
    "needs the nearby-ped and nearby-vehicle searches over the game's entity pools (memory at fixed offsets); not "
    "ported";
const char* const kStrip =
    "needs the nearby-ped search (ped pool) and the model's outfit list, which Worldsmith reads at fixed addresses "
    "(outfit.rs); not ported";
// Task 7: reasons from Leonida's call sites (Part G).
const char* const kWaypointBlasts =
    "Leonida's blast (menu 0x9d6ad) has ADD_EXPLOSION_WITH_USER_VFX's call shape (type rand of 0, 5, 7 from menu "
    "0x102348; invisible for Invisible), but where it lands comes from its own waypoint read from memory (0x5cca6) and "
    "a ground probe, ps5:0x6d739e0 argc 4, not identified on this build (helper 0x9d37b)";
const char* const kLightning =
    "Leonida's strike is ps5:0x6b54b00 argc 9 (player, position, 33, 1.0f, 1, 0, 0.6f; menu 0x12f3d, 0x13194), whose "
    "only same-shape NativeDB entry, ADD_OWNED_EXPLOSION, is not trusted (guide-order-conflict); its flash, "
    "ps5:0x6bc8ac0 argc 0, matches FORCE_LIGHTNING_FLASH only by argc, which is no mapping";
const char* const kMeteors =
    "Leonida's meteors are entities it creates and follows in its own list (menu 0x155b40, read from memory) before "
    "its blast; their creation is not identified on this build";
const char* const kClearEffect =
    "Leonida's effect request var 0x13ff2c goes to ps5:0x6b87970 argc 1 (menu 0x504d, a0 = var 0x13ff2c, high data); "
    "the clear joins at menu 0x506a, where it calls ps5:0x6b84040 argc 0 or, on the other path, ps5:0x6b88150 argc 1 "
    "(1.0f); two trusted argc-0 clears fit ps5:0x6b84040 (CLEAR_TIMECYCLE_MODIFIER, ANIMPOSTFX_STOP_ALL), so argc "
    "does not pick one, the other two handlers are not identified, and the effects it clears (UFO effects) are not "
    "available on PC yet";
const char* const kFireworks =
    "Leonida's blast (menu 0x337a7-0x33845: every 12th frame, helper 0x6c95b to ps5:0x6b55d00 argc 8, type 21, "
    "damage 0.0f, audible, visible, no shake) has ADD_EXPLOSION_WITH_USER_VFX's call shape, but the call data links "
    "the row only low: its guard (var 0x1559dc at menu 0x337a7) was read by hand, which is not a source; and its base "
    "point is read with ps5:0x6b5d2e0 argc 3, not identified on this build";
const char* const kDrunk =
    "Leonida's drunk call, ps5:0x6c36950 argc 4 (menu 0x336f0; the call data has a0 / a1 `?`, a2 = var 0x1559d8 and "
    "a3 = ?{var 0x1559d8 | 1.0f}: the player and 1.0f are read by hand, ambiguous), has one same-shape NativeDB "
    "entry, _SET_PED_DRUNKNESS, which is not trusted (guide); its screen effect is a timecycle modifier "
    "(0x926b7772), and the NativeDB has no SET_TIMECYCLE_MODIFIER entry";
const char* const kDynamic =
    "Leonida builds this page at run time from its own tables, which are not extracted; its natives are not "
    "identified on this build";

// Task 7: the state the NativeDB rows below share (one per AddFunMenu).
struct FunState {
  size_t aura = 0;             // Light aura option (var 0x182c48)
  double aura_range = 6;       // Aura range m (var 0x11a068 = 6)
  uint32_t aura_frame = 0;     // the aura's frame counter (Leonida: var 0x11a348)
};

// Leonida's aura colours, menu 0x10234b (3 bytes each): White, Red, Blue, Green.
constexpr uint8_t kAuraColours[4][3] = {{255, 255, 255}, {255, 40, 40}, {40, 80, 255}, {40, 255, 80}};

// The player's position plus a local offset, through the refusal-aware read: nullopt without a player or
// when the read is refused (a refused read would be (0, 0, 0)).
std::optional<Vector3> PlayerPoint(EntityHandle ped, Vector3 offset) {
  if (IsNull(ped)) return std::nullopt;
  return TryCall<Vector3>(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, ped, offset);
}

}  // namespace

void AddFunMenu(FeatureRegistry& reg, PlayerModels* pm_in) {
  PlayerModels* pm = pm_in ? pm_in : &Models();
  const bool tasks = ScriptTasksAvailable();
  auto st = std::make_shared<FunState>();
  const Path root{"Fun Menu"};
  const Path chaos{"Fun Menu", "Chaos & zombies"};
  const Path nearby{"Fun Menu", "Nearby peds & vehicles"};
  const Path insanity{"Fun Menu", "Insanity"};
  const Path sky{"Fun Menu", "World & sky"};
  const Path ufo{"Fun Menu", "Alien & UFO"};

  // ---- Chaos & zombies ----
  reg.Add(Off(Row(chaos, "Chaos mode", ItemKind::Toggle), std::string(kTodoMap) + "; and " + kAll));
  reg.Add(Off(Slider(chaos, "Chaos every (s)", 5, 120, 5, 20), "a setting of Chaos mode, which is not available on PC yet"));
  reg.Add(Off(List(chaos, "Ped chaos", {"Off", "Riot", "Aggressive", "Purge"}, 0), kPeds));
  reg.Add(Off(Row(chaos, "Arm nearby peds", ItemKind::Action), kPeds));
  reg.Add(Off(Row(chaos, "Massacre", ItemKind::Toggle), kPeds));
  reg.Add(Off(Row(chaos, "Jump-around", ItemKind::Toggle), kPeds));
  reg.Add(Off(List(chaos, "Waypoint blasts", {"Off", "Visible", "Invisible"}, 0), kWaypointBlasts));
  reg.Add(Off(Row(chaos, "Lightning strike (aim)", ItemKind::Action), kLightning));
  reg.Add(Off(Row(chaos, "Lightning storm", ItemKind::Toggle), kLightning));
  reg.Add(Off(Row(chaos, "Zombie mode", ItemKind::Toggle), kPeds));
  reg.Add(Off(Slider(chaos, "Zombies", 1, 24, 1, 10), "a setting of Zombie mode, which is not available on PC yet"));

  // ---- Nearby peds & vehicles ----
  reg.Add(Off(Slider(nearby, "Nearby radius (m)", 5, 300, 5, 40),
              "a setting of the nearby rows below, which are not available on PC yet"));
  for (const char* label : {"Kill nearby peds", "Explode nearby peds", "Nearby peds into the sky",
                            "Knock down nearby peds", "Set nearby peds on fire"})
    reg.Add(Off(Row(nearby, label, ItemKind::Action), kPeds));
  // Task 7, Everyone flees (var 0x1559d4): Leonida calls ps5:0x6bc04f0 argc 2 at menu 0x33561 (high path(on)) with
  // the player ped (args at [rbp-0x1d0] from r15/r12; both paths into 0x3353d load the handle PLAYER_PED_ID wrote
  // through helper 0x5c598 at 0x31239; hand-read, the tool shows `?`), every frame of function 0x30dca while the
  // toggle is on. SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME [nativedb corroborated; argc 2] (Ped player). Its same-shape
  // trusted sibling SET_ALL_NEUTRAL_RANDOM_PEDS_FLEE_THIS_FRAME (0x8192C08DE98AD255, argc 2) is not chosen: the
  // row says everyone, not neutral peds only. A per-frame flag: Off sends nothing (Leonida has no off call);
  // without a player nothing is sent (Leonida skips 0x30dca then, 0x31240).
  {
    RowSpec s = Row(nearby, "Everyone flees", ItemKind::Toggle);
    s.apply = [](const RowValue&) {};
    s.tick = [] {
      const EntityHandle me = PlayerPed();
      if (!IsNull(me)) Call(hash::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME, me);
    };
    s.tick_ms = 0;
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(nearby, "Strip nearest ped (30 m)", ItemKind::Action), kStrip));
  reg.Add(Off(Row(nearby, "Strip nearby peds", ItemKind::Action), kStrip));
  reg.Add(Off(Row(nearby, "Strip everyone (loop)", ItemKind::Toggle), kStrip));
  for (const char* label : {"Explode nearby vehicles", "Launch nearby vehicles", "Kill nearby engines",
                            "Burst nearby tyres", "Set off car alarms"})
    reg.Add(Off(Row(nearby, label, ItemKind::Action), kCars));
  reg.Add(Off(Row(nearby, "Disco lights", ItemKind::Toggle), kCars));

  // ---- Insanity ----
  reg.Add(Off(Row(insanity, "Launch everything into the sky", ItemKind::Action), kAll));
  reg.Add(Off(Row(insanity, "Launch everything (loop)", ItemKind::Toggle), kAll));
  reg.Add(Off(Row(insanity, "Crazy traffic", ItemKind::Toggle), kCars));
  reg.Add(Off(Row(insanity, "Magnet mode", ItemKind::Toggle), kAll));
  reg.Add(Off(Row(insanity, "Pinball mode", ItemKind::Toggle), kAll));
  reg.Add(Off(List(insanity, "Blood & gore", {"Game", "No blood", "Extra gore"}, 0), kNoNative));

  // ---- World & sky ----
  reg.Add(Off(Row(sky, "No gravity (nearby)", ItemKind::Toggle), kAll));
  reg.Add(Off(Row(sky, "Meteor shower", ItemKind::Toggle), kMeteors));
  reg.Add(Off(Row(sky, "Fireworks", ItemKind::Toggle), kFireworks));
  reg.Add(Off(Row(sky, "Money rain", ItemKind::Toggle), kTodoMap));
  reg.Add(Off(Row(sky, "Black hole", ItemKind::Toggle), std::string(kTodoMap) + "; and " + kAll));
  reg.Add(Off(Slider(sky, "Black hole strength", 1, 10, 1, 5), "a setting of Black hole, which is not available on PC yet"));
  reg.Add(Off(Row(sky, "Black hole follows aim", ItemKind::Toggle),
              "a setting of Black hole, which is not available on PC yet"));

  // ---- Alien & UFO ----
  reg.Add(Off(Row(ufo, "Ufo Abduction Cattle", ItemKind::Action),
              std::string(kTodoMap) + "; its model is not named in Worldsmith's source"));
  // menu.elf t = 0x200320000, the same record as the Player Model Menu's Back to my character (swap.rs
  // back_to_me through the script tasks).
  {
    RowSpec s = Row(ufo, "Back to my character", ItemKind::Action);
    if (tasks) {
      s.apply = [pm](const RowValue&) { pm->BackToMe(); };
      reg.Add(std::move(s));
    } else {
      reg.Add(Off(std::move(s), std::string(kNoScriptTask)));
    }
  }
  reg.Add(Off(Row(ufo, "Fly UFO", ItemKind::Toggle),
              std::string(kNoNative) + "; and the UFO model is not named in Worldsmith's source"));
  reg.Add(Off(Row(ufo, "UFO effects", ItemKind::Action),
              std::string(kDynamic) + "; no screen-effect native is named in Worldsmith's source"));
  reg.Add(Off(Row(ufo, "Clear effect", ItemKind::Action), kClearEffect));

  // ---- Effects ----
  reg.Add(Off(Row(root, "Drunk mode", ItemKind::Toggle), kDrunk));
  reg.Add(SlowMotionRow(root));  // var 0x14ea68, shared with the Self Menu's row
  // Task 7, Light aura (var 0x182c48) and Aura range m (var 0x11a068): in function 0x99239 Leonida calls
  // ps5:0x6b80860 argc 7 at menu 0x99a53 (Light aura: high path(value 1); Aura range m: high data, a5 =
  // float(var 0x11a068)) with (x|y, z, r, g, b, float(range), 4.0f), every frame while the aura is not Off.
  // DRAW_LIGHT_WITH_RANGE [nativedb corroborated; argc 7] (pos, colorR, colorG, colorB, range, intensity). Its only
  // void same-shape trusted sibling, ADD_EXPLOSION (0x6256DACF8290A709, argc 7, Worldsmith), is not chosen: an
  // explosion, not a light, and Leonida passes three colour ints there; the other trusted entries with argc 7 and
  // cells [2,1,1,1,1,1] return a value and are searches, not draws (GET_CLOSEST_OBJECT_OF_TYPE,
  // GET_COORDS_OF_PROJECTILE_TYPE_WITHIN_DISTANCE, GET_CLOSEST_VEHICLE_NODE_WITH_HEADING). Colour (menu
  // 0x99950-0x999d0): White, Red, Blue, Green from the table at menu 0x10234b; Rainbow from helper 0x9bb39 (each
  // channel a 180-frame triangle wave of the frame counter, 0..255, green and blue leading by 60 and 120 frames:
  // they take counter + 60 and counter + 120); Strobe draws White only on the
  // frames with bit 3 of the counter set; Police is Red, Blue when bit 3 is set. Port behaviour, disclosed: the
  // position is GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS (player, 0, 0, 0.5) [verified-high; behaviour-checked:
  // entity position plus the matrix rows times the offset], where Leonida computes it from memory with helper
  // 0x5b296 (the ped's matrix times (0, 0, 0.5), menu 0xd3790, the offset also scaled by lanes of the matrix
  // that the native does not read); the counter is this row's own (one per frame it ticks), where Leonida's is
  // the menu's frame counter var 0x11a348, halved while var 0x14ea28 is set. A per-frame light: Off just stops
  // drawing; no player or a refused position read draws nothing. Leonida's guards before the draw: its in-game
  // stamp var 0x11a398 != 0 (menu 0x9991a; set once the game state is 3, menu 0x46ba6), which the port's script
  // thread stands in for (the registry ticks only there, in game), and a player object (menu 0x9993a), which the
  // port's null-player check stands in for.
  {
    RowSpec s = List(root, "Light aura", {"Off", "White", "Red", "Blue", "Green", "Rainbow", "Strobe", "Police"}, 0);
    s.apply = [st](const RowValue& v) { st->aura = v.index; };
    s.tick = [st] {
      const uint32_t c = ++st->aura_frame;
      uint32_t rgb[3] = {};
      if (st->aura == 5) {  // Rainbow, menu 0x9bb39
        for (uint32_t k = 0; k < 3; ++k) {
          const uint32_t rem = (c + 60 * k) % 180;
          rgb[k] = (rem < 90 ? rem : 180 - rem) * 255 / 90;
        }
      } else {
        if (st->aura == 6 && !(c & 8)) return;  // Strobe: a dark frame
        const size_t i = st->aura == 6 ? 0 : st->aura == 7 ? 1 + ((c >> 3) & 1) : st->aura - 1;
        if (i >= 4) return;
        for (int k = 0; k < 3; ++k) rgb[k] = kAuraColours[i][k];
      }
      const std::optional<Vector3> at = PlayerPoint(PlayerPed(), Vector3{0.0f, 0.0f, 0.5f});
      if (!at) return;
      Call(hash::DRAW_LIGHT_WITH_RANGE, *at, rgb[0], rgb[1], rgb[2], float(st->aura_range), 4.0f);
    };
    s.tick_ms = 0;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(root, "Aura range m", 1, 30, 1, 6);
    s.apply = [st](const RowValue& v) { st->aura_range = v.value; };  // a setting, read by Light aura's draw
    reg.Add(std::move(s));
  }
}

}  // namespace leonida::features
