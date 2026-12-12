// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f3: the Misc Menu; see misc.h. Credit: worldsmith by worldsmithh (GPL-3.0-or-later).
#include "misc.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "hashes.h"
#include "invoke.h"
#include "rows.h"
#include "self.h"

namespace leonida::features {

namespace {

using namespace rows;

const char* const kDynamic =
    "Leonida builds this page at run time from its own tables, which are not extracted";
const char* const kOnline = "online features are not part of the PC port yet";

// ---- View & Camera ----
// Task 8 (NativeDB rows): the reasons below name Leonida's calls (menu.elf addresses; reference/leonida-calls) and the
// NativeDB entries that are missing or not trusted.
const char* const kFovHook =
    "Leonida sets the field of view through a game camera object's function table, which it copies and points at "
    "its own function 0x7560b (menu 0x203f6-0x2043d); that function writes the camera's field of view from var "
    "0x119468 (menu 0x75621-0x7566e), a game-code redirection and memory write the port does not do; the trusted "
    "SET_CAM_FOV (0x77262BD6D89991A6, argc 2) sets a scripted camera's field of view, not the gameplay camera's";
const char* const kDrivingCam =
    "Leonida's driving camera is an offset from its table menu 0x101c40 (12-byte records, read at menu "
    "0x756ab-0x756d1) that its own function 0x7560b blends into the game camera (menu 0x75796-0x757d1), the same "
    "function-table redirection as FOV (memory writes the port does not do); no trusted NativeDB entry sets the "
    "vehicle camera view (SET_FOLLOW_VEHICLE_CAM_VIEW_MODE has no entry)";
const char* const kFreeCam =
    "its scripted-camera natives are named in Worldsmith (toggles.rs:1018-1027 free_cam: CREATE_CAMERA, "
    "SET_CAM_ACTIVE, RENDER_SCRIPT_CAMS, SET_CAM_COORD, SET_CAM_ROT, DESTROY_CAM, SET_FOCUS_POS_AND_VEL, CLEAR_FOCUS) "
    "but its own controls (stick flight, Square to land there) are not ported yet";
// Per row, from reference/leonida-calls/rows.tsv. A PS5 handler is not a name: none of these handlers is tied to a
// trusted NativeDB entry, so all three rows stay greyed.
#define LEONIDA_CAM_TEARDOWN                                                                               \
  "the call data ties Leonida's shared camera teardown to this row (menu 0x99d69 ps5:0x6b18ac0 and menu " \
  "0x99da7 ps5:0x6b19270, argc 2: its camera var 0x162758, 0)"
const char* const kTopDownCam = LEONIDA_CAM_TEARDOWN
    ", and its placement and activation through Top-down height: ps5:0x6b1a190 argc 6 (menu 0x9e22d, 0x9e5c4, high "
    "data: a0 = the camera, a4 = float(Top-down height)), ps5:0x6b18c30 argc 2 (menu 0x9e304: the camera, 1), "
    "ps5:0x6b1a040 argc 6 (menu 0x9e32f: 1, 0, 0, 1, 0, 0) and ps5:0x6b1a4d0 argc 1 (menu 0x9e5e1: 2), high path, and "
    "ps5:0x6b18860 / 0x6b19430 with argc ?{5 | 4} (menu 0x9e24a, 0x9e60e); none of these handlers is tied to a trusted "
    "NativeDB entry";
const char* const kWardrobeCam = LEONIDA_CAM_TEARDOWN
    " and, when on, helper calls (medium): ps5:0x6b5d2e0 argc 3 (menu 0x5c618: the player ped, 1) and "
    "GET_ENTITY_COORDS (menu 0x5e8e0, a position read); the calls that create and place its camera are linked low "
    "only (not evidence), and none of ps5:0x6b18ac0, 0x6b19270 or 0x6b5d2e0 is tied to a trusted NativeDB entry";
const char* const kOrbitCam = LEONIDA_CAM_TEARDOWN
    " and helper 0x9ae18 (medium, off and on): the same teardown (menu 0x9ae57, 0x9ae75), ps5:0x6b1a040 argc 6 (menu "
    "0x9ae8e: 0, 0, 0, 1, 0, 0), ps5:0x6b18540 argc 2 (menu 0x9aeb5: the camera, 1) and ps5:0x6cd0b30 argc 0 (menu "
    "0x9aed0); none of these handlers is tied to a trusted NativeDB entry";
#undef LEONIDA_CAM_TEARDOWN
const char* const kClearEffect =
    "Leonida's effect request var 0x13ff2c goes to ps5:0x6b87970 argc 1 (menu 0x504d, a0 = var 0x13ff2c, high data); "
    "the clear joins at menu 0x506a, where it calls ps5:0x6b84040 argc 0 or, on the other path, ps5:0x6b88150 argc 1 "
    "(1.0f); two trusted argc-0 clears fit ps5:0x6b84040 (CLEAR_TIMECYCLE_MODIFIER, ANIMPOSTFX_STOP_ALL), so argc "
    "does not pick one, the other two handlers are not identified, and the effects it clears are not available on PC "
    "yet";
const char* const kPostFx =
    "the picked effect goes to ps5:0x6b87970 argc 1 (menu 0x504d, a0 = var 0x13ff2c), and no trusted NativeDB entry "
    "starts a screen effect with one argument (ANIMPOSTFX_PLAY and SET_TIMECYCLE_MODIFIER have no entry; the trusted "
    "SET_TRANSITION_TIMECYCLE_MODIFIER takes 2)";
const char* const kFirstPerson =
    "Worldsmith's first person asks the game's camera through functions at fixed addresses (toggles.rs:500-510 "
    "request_view: CAM_SETTINGS, CAM_REQUEST_VIEW), which the port does not call (no hard-coded addresses); no "
    "native forces the view (SET_FOLLOW_VEHICLE_CAM_VIEW_MODE and SET_FOLLOW_PED_CAM_VIEW_MODE have no NativeDB "
    "entry)";

// ---- Screen Effects ----
const char* const kVignette =
    "Leonida's call is ps5:0x6b80110 argc 1 (menu 0x30e46, a0 = ?{0 | 1}, high path off/on), which no trusted "
    "NativeDB entry matches (none sets a vignette), and the toggle is also packed into its game-code patch mask "
    "(menu 0x47711); Worldsmith's vignette control patches the game's timecycle code at a fixed address "
    "(toggles.rs:533-620), which the port does not do (no hard-coded addresses)";
const char* const kScreenPatch =
    "Leonida applies it as a game-code patch: the toggle is packed into its patch mask with the VI-Patches flags "
    "(menu 0x47705-0x47790) and written into the game (menu 0x4730a-0x4733a), which the port does not do (no "
    "game-code patching in the first PC release); no trusted NativeDB entry switches it";
const char* const kNightVision =
    "the call data ties only its off path (menu 0x9622d, high path off: ps5:0x6b84040 argc 0 or ps5:0x6b88150 argc 1 "
    "(1.0f), two handlers at one join); its on path (read by hand, not a source) starts effect 0x8655eac1 through "
    "ps5:0x6b87970 argc 1 (menu 0x96202), and no trusted NativeDB entry starts an effect by name with one argument "
    "(SET_TIMECYCLE_MODIFIER has no entry, SET_TRANSITION_TIMECYCLE_MODIFIER takes 2, and the argc-1 "
    "SET_TIMECYCLE_MODIFIER_STRENGTH / SET_TRANSITION_OUT_OF_TIMECYCLE_MODIFIER take a float); GET_USINGNIGHTVISION "
    "is inferred-medium (untrusted)";
const char* const kGoggles =
    "the call data links this row only low (handlers ps5:0x6b80860 and ps5:0x6b1cd30, no call site linked), which "
    "is not evidence; no trusted NativeDB entry switches night-vision goggles";

// ---- Effects Menu ----
const char* const kPhotoFx =
    "Leonida reads the 13 values as one array (var 0x118f70, menu 0x50de, 0x51b3, 0x5309) and walks its effect-id "
    "table menu 0xfa0f0, calling ps5:0x6b8b430 argc 1 (menu 0x519a), ps5:0x6b88760 argc 1 (menu 0x520e) and "
    "ps5:0x6b8b510 argc 3 (menu 0x529d) and, at the join menu 0x52f3, ps5:0x6b88a90 argc 1, ps5:0x6b8acb0 argc 2 or "
    "ps5:0x6b8b510 argc 3; the call data links no row to these calls, and no trusted NativeDB "
    "entry sets a photo-mode effect";

// ---- ESP ----
#define LEONIDA_ESP_DRAW                                                                                          \
  "; it draws with ps5:0x6b7f960 argc 10 (helper 0x5b60f), not identified on this build (the only trusted draw "  \
  "entry is DRAW_LIGHT_WITH_RANGE: no line, box or text); Worldsmith's esp.rs reads the pools and the camera from " \
  "memory at fixed offsets too (walk :130-154, camera :107-113) and names only GET_SCREEN_COORD_FROM_WORLD_COORD "  \
  "(0x3374F13934AF2850, esp.rs:36); not ported"
const char* const kEspPeds =
    "draws over nearby NPCs: Leonida walks the game's ped pool in memory (menu 0x238c0-0x238fc: the count at pool "
    "+0xc, up to 0xfff entries, through helper 0x5b322); the trusted GET_PED_NEARBY_PEDS (0x8173B594DC070A03, "
    "corroborated) is not verified-high, so it cannot stand in for that memory read" LEONIDA_ESP_DRAW;
const char* const kEspPedNames =
    "names nearby NPCs' models: Leonida reads the game's ped pool from memory (PS5 address 0xe0ece80 through its "
    "guarded read helper 0x5b09c, menu 0x25625, read by hand), a fixed-address read the port does not do; the trusted "
    "GET_PED_NEARBY_PEDS is not verified-high, so it cannot stand in for it" LEONIDA_ESP_DRAW;
const char* const kEspCars =
    "draws over nearby vehicles: Leonida reads the game's vehicle pool from memory (PS5 address 0xdc27180 through its "
    "guarded read helper 0x5b09c, menu 0x25643, read by hand), a fixed-address read the port does not do; the trusted "
    "GET_PED_NEARBY_VEHICLES (0x05DEF27D30079634, corroborated) is not verified-high, so it cannot stand in for "
    "it" LEONIDA_ESP_DRAW;
const char* const kEspObjects =
    "draws over nearby objects: Leonida reads the game's object pool from memory (PS5 address 0xeb99520 through its "
    "guarded read helper 0x5b09c, menu 0x2566a, read by hand), a fixed-address read the port does not do; no trusted "
    "NativeDB entry lists nearby objects (GET_CLOSEST_OBJECT_OF_TYPE finds one object of a given model)" LEONIDA_ESP_DRAW;
#undef LEONIDA_ESP_DRAW
const char* const kEspSetting = "a setting of NPC ESP, which is not available on PC yet";

// ---- Overlay Menu ----
const char* const kFrame =
    "Leonida measures the frame in its own draw loop from its own timestamps (menu 0x50f02-0x50f84 writes var "
    "0x18e2f4; shown at menu 0x51e5c), and the PC port has no on-screen overlay outside the menu window yet (the "
    "window hides when the menu closes); the port's script tick follows the game's PLAYER_PED_ID calls, not its "
    "frames, and GET_FRAME_TIME (0xEB31C3C7A18DFDD6, verified-high) is a candidate once that overlay exists";
const char* const kSensor =
    "read from the PS5's own hardware sensor (Leonida's loader helper); the PC port has no sensor source";

// ---- VI-Patches Menu (project ruling: no game-code patching in the first PC release) ----
const char* const kPs5Only = "PS5-only patch; not applicable on PC";
const char* const kGamePatch = "needs a game-code patch (not in the first PC release)";
const char* const kViVignette =
    "Leonida's call is ps5:0x6b80110 argc 1 (menu 0x30e46, a0 = ?{0 | 1}), a PS5 handler no trusted NativeDB entry "
    "matches (the hash once given for it came from the rejected PS5-to-Xbox order alignment, Part B, and is not a "
    "source), and Worldsmith's own vignette control patches the timecycle code at a fixed address "
    "(toggles.rs:533-620)";
const char* const kViFirstPerson =
    "no native forces the first-person view: Worldsmith's first person calls game camera functions at fixed "
    "addresses (toggles.rs:500-510 request_view) and names camera natives only to read or restore the view "
    "(IS_IN_GAMEPLAY_CAM_VIEW_MODE, CLEAR_GAMEPLAY_CAM_SCRIPT_STATE, SET_GAMEPLAY_CAM_BASE_VIEW_MODE, toggles.rs:127-129)";

// ---- Camera shake (Task 8, ported) ----
// Leonida's shake table, menu.elf .rodata 0xd4e28 (two u32, indexed by the list value - 1): Hand, Drunk. (They equal
// joaat("HAND_SHAKE") and joaat("DRUNK_SHAKE"): corroboration only; the source is the table.)
constexpr uint32_t kShakeNames[2] = {0xEC6AA82D, 0x38208C89};

struct ShakeState {
  size_t list = 0;          // Camera shake: 0 Off, 1 Hand, 2 Drunk
  double amount = 10;       // Shake amount, menu.elf .data 0x11a06c = 10
  uint32_t applied = 0;     // the shake this session started and has not stopped (0: none)
  double applied_amount = 0;
};

// Leonida's per-frame camera-shake step (menu 0x99a58-0x99b5b), sent here on a change only:
//   want = list ? table[list - 1] : 0; changed = want != last || amount != last amount;
//   last != 0 && changed  -> ps5:0x6b1cd30 argc 1, a0 = 1            (menu 0x99ac0)
//   want != 0 && changed  -> ps5:0x6b1a130 argc 2, a0 = want, a1 = float(amount) * 0.1f   (menu 0x99b1b)
void SyncShake(ShakeState& s) {
  const uint32_t want = (s.list >= 1 && s.list <= 2) ? kShakeNames[s.list - 1] : 0;
  if (s.applied != 0 && (want != s.applied || s.amount != s.applied_amount)) {
    // A refused stop leaves the shake as this session knows it (still running) and nothing else is sent now. The stop
    // is tried again by a later change of Camera shake or Shake amount that differs from the shake still running, and
    // by ResetAll only while the list is not Off: ResetAll skips a list that is Off. So a stop refused during ResetAll
    // (which stores the list as Off before this stop runs), or after the list was set to Off, is not retried by a
    // later ResetAll.
    if (!TryCall<uint64_t>(hash::STOP_GAMEPLAY_CAM_SHAKING, uint32_t{1})) return;
    s.applied = 0;
  }
  if (want != 0 && s.applied == 0) {
    // Only a shake that reached the game is remembered, so Off / reset stop only what this session started.
    if (!TryCall<uint64_t>(hash::SHAKE_GAMEPLAY_CAM, want, static_cast<float>(static_cast<int>(s.amount)) * 0.1f))
      return;
    s.applied = want;
    s.applied_amount = s.amount;
  }
}

}  // namespace

void AddEspRows(FeatureRegistry& reg, const std::vector<std::string>& esp) {
  const std::vector<std::string> colours = {"White", "Red", "Green", "Blue", "Yellow", "Pink", "Cyan", "Orange",
                                            "Black"};  // menu.elf 0xc0d50, 9 entries (a = 8 << 32)
  auto toggle = [&](const char* label, bool on, const char* why) {
    RowSpec s = Row(esp, label, ItemKind::Toggle);
    s.init.on = on;  // menu.elf .data (bss rows are off)
    reg.Add(Off(std::move(s), why));
  };
  toggle("NPC ESP", false, kEspPeds);
  // ---- Names ----
  toggle("Ped model names", false, kEspPedNames);
  toggle("Vehicle names", false, kEspCars);
  toggle("Object model hashes", false, kEspObjects);
  // ---- Parts ----
  toggle("Snap lines", true, kEspSetting);
  reg.Add(Off(List(esp, "Snap line from", {"Top", "Centre", "Bottom"}, 0), kEspSetting));
  toggle("Box", true, kEspSetting);
  toggle("Skeleton", true, kEspSetting);
  toggle("Head circle", true, kEspSetting);
  // ---- Info above head ----
  toggle("Distance (m)", true, kEspSetting);
  toggle("Health bar", true, kEspSetting);
  toggle("Model name", true, kEspSetting);
  toggle("Model hash", false, kEspSetting);
  toggle("Relationship & status", false, kEspSetting);
  toggle("Weapon in hand", false, kEspSetting);
  toggle("Vehicle", false, kEspSetting);
  // ---- Look ----
  reg.Add(Off(List(esp, "Snap line colour", colours, 0), kEspSetting));
  reg.Add(Off(List(esp, "Box colour", colours, 1), kEspSetting));
  reg.Add(Off(List(esp, "Skeleton colour", colours, 0), kEspSetting));
  reg.Add(Off(Slider(esp, "Line thickness (px)", 1, 6, 1, 2), kEspSetting));
  // ---- Filter ----
  toggle("Animals too", false, kEspSetting);
  toggle("Dead NPCs too", false, kEspSetting);
  toggle("Only NPCs on screen", true, kEspSetting);
  reg.Add(Off(Slider(esp, "Max distance (m)", 10, 500, 10, 100), kEspSetting));
  reg.Add(Off(Slider(esp, "Max NPCs drawn", 1, 16, 1, 10), kEspSetting));
  // ---- Sync ----
  toggle("Anchor to the world", true, kEspSetting);
  // menu.elf t = 0x1000003: the raw 0..30, default 10, as recorded.
  reg.Add(Off(Slider(esp, "Lag compensation (frames)", 0, 30, 1, 10), kEspSetting));
}

void AddViPatchesRows(FeatureRegistry& reg, const std::vector<std::string>& vi) {
  // The PS5-only patches never apply on PC: they say so in their label too (" (PS5 only)").
  auto ps5 = [&](RowSpec s) {
    s = Off(std::move(s), kPs5Only);
    s.disabled_suffix = std::string(kPs5OnlySuffix);
    reg.Add(std::move(s));
  };
  // menu.elf records 0xcd080-0xcd4c0. Lists: t = 0x4 (value lists), options from the c arrays; every variable is
  // in bss, so every row starts on its first option / off.
  // ---- PS5-only patches ----
  ps5(List(vi, "FPS", {"Game", "40 FPS", "60 FPS", "Unlock FPS"}, 0));  // 0xccfc0, var 0x14ea28
  ps5(List(vi, "Resolution (restart)", {"Game", "1080p", "720p"}, 0));  // 0xccfe0
  ps5(List(vi, "PS5 Pro preset (restart)", {"Game", "PS5 preset with TAA", "PS5 preset with PSSR"}, 0));  // 0xcd000
  ps5(List(vi, "Ultrawide (restart)", {"Off", "21:9", "32:9"}, 0));  // 0xcd020
  ps5(Row(vi, "Skip intro logos (restart)", ItemKind::Toggle));
  // ---- Game-code patches ----
  reg.Add(Off(List(vi, "Weather fix", {"Weather fix", "Weather fix Classic", "Off"}, 0), kGamePatch));  // 0xcd040
  reg.Add(Off(Row(vi, "No Bloom", ItemKind::Toggle), kGamePatch));
  // No Dark Edges, No Vignette, No depth of field and No lens flare are the Screen Effects rows' variables (0x184f24,
  // 0x154564, 0x184f20, 0x184f28) and First person is the Self Menu's (0x153634). All are unavailable, so the copies
  // are not linked (RowSpec::shared) and carry no config key; a later port of either copy must share them.
  reg.Add(Off(Row(vi, "No Dark Edges", ItemKind::Toggle), kGamePatch));
  reg.Add(Off(Row(vi, "No Motion Blur", ItemKind::Toggle), kGamePatch));
  reg.Add(Off(Row(vi, "No Vignette", ItemKind::Toggle), std::string(kGamePatch) + "; " + kViVignette));
  reg.Add(Off(Row(vi, "No depth of field", ItemKind::Toggle), kGamePatch));
  reg.Add(Off(Row(vi, "No lens flare", ItemKind::Toggle), kGamePatch));
  reg.Add(Off(Row(vi, "First person", ItemKind::Toggle), std::string(kGamePatch) + "; " + kViFirstPerson));
  reg.Add(Off(Row(vi, "Freecam (R3 + Left)", ItemKind::Toggle), kGamePatch));
  reg.Add(Off(List(vi, "Lucia replaced by", {"Off", "Mandy", "Vicky"}, 0), kGamePatch));  // 0xcd060
  reg.Add(Off(Row(vi, "No clothing (restart, Down + R3)", ItemKind::Toggle), kGamePatch));
  reg.Add(Off(Row(vi, "Uncensored", ItemKind::Toggle), kGamePatch));
  ps5(Row(vi, "Close game fix", ItemKind::Toggle));  // PS5-only (project ruling)
}

void AddMiscMenu(FeatureRegistry& reg) {
  const Path root{"Misc Menu"};
  const Path view{"Misc Menu", "View & Camera"};
  const Path cam{"Misc Menu", "View & Camera", "Camera"};
  const Path post{"Misc Menu", "View & Camera", "Post Effects Camera Menu"};
  const Path screen{"Misc Menu", "Screen Effects"};
  const Path fx{"Misc Menu", "Effects Menu"};
  const Path vice{"Misc Menu", "ViceOnline Menu"};
  const Path session{"Misc Menu", "ViceOnline Menu", "Session options"};
  const Path overlay{"Misc Menu", "Overlay Menu"};

  // ---- View & Camera ----
  reg.Add(Off(Slider(view, "FOV (50 = game)", 30, 120, 5, 50, "viewCameraFOV"), kFovHook));
  reg.Add(Off(Row(view, "Reset FOV", ItemKind::Action),
              std::string(kFovHook) + "; Reset FOV sets var 0x119468 back to 50 (menu 0x201ee) for that function"));
  // Camera
  reg.Add(Off(Row(cam, "Free cam (Square: land there)", ItemKind::Toggle), kFreeCam));
  reg.Add(Off(Row(cam, "Top-down cam (up = aim, red line)", ItemKind::Toggle),
              std::string(kTopDownCam) + "; its aim control and red line are not ported"));
  reg.Add(Off(Slider(cam, "Top-down height (m)", 5, 200, 5, 20),
              "a setting of Top-down cam, which is not available on PC yet"));
  reg.Add(Off(Row(cam, "Wardrobe cam (on foot, frozen)", ItemKind::Toggle), kWardrobeCam));
  reg.Add(Off(Row(cam, "Orbit cam (360)", ItemKind::Toggle), kOrbitCam));
  reg.Add(Off(Slider(cam, "Orbit distance (m, no collision)", 2, 30, 1, 6),
              "a setting of Orbit cam, which is not available on PC yet"));
  reg.Add(Off(Slider(cam, "Orbit speed (deg/s)", -90, 90, 5, 20),
              "a setting of Orbit cam, which is not available on PC yet"));
  // Camera shake and Shake amount (Task 8, ported with Leonida's call arguments, docs/leonida-features.md Part G).
  // Leonida's calls (reference/leonida-calls): Leonida call at menu 0x99b1b, ps5:0x6b1a130 argc 2, arg 0 = the
  // shake name from its table menu 0xd4e28 (Hand 0xEC6AA82D, Drunk 0x38208C89), arg 1 = float(Shake amount) * 0.1f
  // (constant menu 0xd39a0 = 0.1f) - high data for both rows; Leonida call at menu 0x99ac0, ps5:0x6b1cd30 argc 1,
  // arg 0 = 1 - high path (value 1) for Shake amount. Read by hand on those tied calls (values only): arg 0 is the
  // table entry only while the list is not Off (var 0x182c44 != 0), and the stop runs only when a shake was started
  // and the name or the amount changed (menu 0x99a58-0x99ab9).
  // Natives: SHAKE_GAMEPLAY_CAM (int shakeName, float intensity) [nativedb corroborated; argc 2; void] and
  // STOP_GAMEPLAY_CAM_SHAKING (BOOL p0) [nativedb corroborated; argc 1; void]; neither is Worldsmith-named.
  // Same-shape trusted siblings: void (int, float) argc 2 - SET_TRANSITION_TIMECYCLE_MODIFIER (a timecycle grade by
  // name, not a shake), NETWORK_SPAWN_CONFIG_SET_TUNING_FLOAT (a network spawn tuning value by hash),
  // SET_PARTICLE_FX_LOOPED_FAR_CLIP_DIST / _SCALE / _ALPHA (a particle handle), START_PETROL_TRAIL_DECALS,
  // SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER and SET_AIR_DRAG_MULTIPLIER_FOR_PLAYERS_VEHICLE (a player); the CAM entries
  // of that shape take a camera handle, and SHAKE_CAM is argc 3. Leonida's arg 0 is a shake name from its shake table
  // and its call sits in its camera step, so of these only SHAKE_GAMEPLAY_CAM fits the row.
  // void argc 1 (one cell) in CAM / PAD: STOP_GAMEPLAY_CAM_SHAKING (BOOL); STOP_CONTROL_SHAKE (int control) stops a
  // pad's vibration, not the camera, and Leonida's stop sits in its camera-shake step right before it shakes the camera
  // again, so it is not chosen; DETACH_CAM and STOP_CAM_POINTING take a Cam (a scripted camera; Leonida passes 1);
  // SET_GAMEPLAY_CAM_SHAKE_AMPLITUDE takes a float; STOP_CAM_SHAKING is argc 2. The other trusted void (BOOL) argc-1
  // entries (PRINTBOOL, SET_GAME_PAUSED, SET_RANDOM_TRAINS, SET_NO_LOADING_SCREEN, ...) are not camera entries.
  // Camera shake's Off reuses Shake amount's stop: rows.tsv links the stop at menu 0x99ac0 to Shake amount only (high
  // path, value 1); its tie to the list row is the shared step (menu 0x99a58-0x99ab9), read by hand.
  // Partial port, disclosed: Leonida also calls ps5:0x6b1c0a0 argc 0 before each new shake, between the stop and the
  // shake (menu 0x99ae2, result ignored; the shake's arguments are set up from menu 0x99ae7) and, every 30 frames
  // while a shake is on, calls it again and re-shakes when bit 0 of its result is 0 (menu 0x99b22-0x99b4c, counter
  // var 0x11a348); that handler is linked only low (IS_GAMEPLAY_CAM_SHAKING fits it
  // by shape only), so the port omits both: it sends the shake once per change and does not restart a shake the game
  // ended by itself. Leonida runs the step only while its in-game stamp var 0x11a398 is set (menu 0x9991a); the
  // port's script thread stands in for it (the registry runs only there, in game). Off (and Leonida's own reset,
  // menu 0x3eac9-0x3eae5, which zeroes var 0x182c44) stops only a shake this session started; a refused call
  // changes nothing the session remembers. No config keys (Part C has none for these rows).
  {
    auto st = std::make_shared<ShakeState>();
    RowSpec s = List(cam, "Camera shake", {"Off", "Hand", "Drunk"}, 0);
    s.apply = [st](const RowValue& v) {
      st->list = v.index;
      SyncShake(*st);
    };
    s.engaged = [st] { return st->applied != 0; };
    reg.Add(std::move(s));
    // menu.elf t = 0x1000003: the raw 1..30, default 10, as recorded. A setting: kept by ResetAll.
    RowSpec a = Slider(cam, "Shake amount", 1, 30, 1, 10);
    a.apply = [st](const RowValue& v) {
      st->amount = v.value;
      SyncShake(*st);
    };
    reg.Add(std::move(a));
  }
  // Post Effects Camera Menu: the three submenus open Leonida's run-time page 0x23 (placeholders until ported).
  reg.Add(Off(Row(post, "Clear effect", ItemKind::Action), kClearEffect));
  for (const char* p : {"Screen effects", "Camera & grading", "Fog & haze"})
    reg.Add(Off(Row(post, p, ItemKind::Action), std::string(kDynamic) + "; " + kPostFx));
  // ---- Gameplay camera ----
  reg.Add(Off(List(view, "Driving camera", {"Off", "Close", "Far", "Very far", "Low & wide"}, 0,
                   "viewCameraDrivingCamera"),
              kDrivingCam));
  reg.Add(Off(Row(view, "First person in vehicles (?)", ItemKind::Toggle, "viewCameraFirstPersonInVehicles"),
              kFirstPerson));

  // ---- Screen Effects ----
  reg.Add(Off(Row(screen, "No vignette", ItemKind::Toggle, "noVignette"), kVignette));
  for (auto [label, key] : {std::pair{"No depth of field", "noDepthOfField"}, std::pair{"No dark edges", "noDarkEdges"},
                            std::pair{"No lens flare", "noLensFlare"}})
    reg.Add(Off(Row(screen, label, ItemKind::Toggle, key), kScreenPatch));
  reg.Add(Off(Row(screen, "Night vision", ItemKind::Toggle, "screenEffectsNightVision"), kNightVision));
  reg.Add(Off(Row(screen, "Night vision goggles", ItemKind::Toggle, "screenEffectsNightVisionGoggles"), kGoggles));

  // ---- Effects Menu (photo mode's 13 effect sliders; menu.elf a = min | max << 32, b = step) ----
  reg.Add(Off(Row(fx, "Reset defaults", ItemKind::Action), "resets the effect sliders below, which are not available on PC yet"));
  struct Fx {
    const char* label;
    double min, max, step, init;
  };
  for (const Fx& f : {Fx{"Exposure", -100, 100, 2, 0}, Fx{"Contrast", -100, 100, 2, 0}, Fx{"Highlights", -100, 100, 2, 0},
                      Fx{"Shadows", 0, 100, 1, 50}, Fx{"Saturation", 0, 100, 1, 50}, Fx{"Sharpness", 0, 100, 1, 0},
                      Fx{"Grain", 0, 100, 1, 0}, Fx{"Temperature", -100, 100, 2, 0}, Fx{"Tint", -100, 100, 2, 0},
                      Fx{"Gamma", 0, 100, 1, 50}, Fx{"Lens flare", 0, 100, 1, 50}, Fx{"Bloom", 0, 100, 1, 50},
                      Fx{"Chromatic aberration", 0, 100, 1, 0}})
    reg.Add(Off(Slider(fx, f.label, f.min, f.max, f.step, f.init), kPhotoFx));

  // ---- ESP ----
  AddEspRows(reg, {"Misc Menu", "ESP"});

  // ---- ViceOnline Menu (project ruling: not in the first release; no network code) ----
  auto online = [&](const Path& p, const char* label, ItemKind kind, bool on = false) {
    RowSpec s = Row(p, label, kind);
    s.init.on = on;  // menu.elf .data (bss rows are off)
    reg.Add(Off(std::move(s), kOnline));
  };
  online(vice, "!!!READ THIS!!!", ItemKind::Action);  // a run-time page (0xe5) in Leonida
  // ---- Session ----
  online(vice, "Status", ItemKind::Info);
  online(vice, "Create session (name, password)", ItemKind::Action);
  online(vice, "Join session (ID, password)", ItemKind::Action);
  online(vice, "Leave session", ItemKind::Action);
  online(vice, "Session name", ItemKind::Info);
  online(vice, "Session ID (give it to friends)", ItemKind::Info);
  // ---- Chat ----
  online(vice, "Send message", ItemKind::Action);
  // ---- Players ----
  online(vice, "Host", ItemKind::Info);
  online(vice, "Player 1", ItemKind::Info);
  online(vice, "Player 2", ItemKind::Info);
  // ---- You ----
  online(vice, "Nickname", ItemKind::Info);
  online(vice, "Change nickname", ItemKind::Action);
  online(vice, "Use console name", ItemKind::Action);
  // ---- Options: Session options ----
  online(session, "Host the world", ItemKind::Toggle, true);
  online(session, "Sync area (peds + traffic)", ItemKind::Toggle, true);
  reg.Add(Off(Slider(session, "Shared world up to (m)", 100, 1000, 50, 500), kOnline));
  online(session, "Friendly fire", ItemKind::Toggle);
  online(session, "Teleport to player", ItemKind::Action);
  online(session, "Bring player here", ItemKind::Action);
  online(session, "Accept teleport requests", ItemKind::Toggle, true);
  online(session, "Show name tag", ItemKind::Toggle, true);
  online(session, "Show map blip", ItemKind::Toggle, true);
  online(session, "Share waypoint", ItemKind::Toggle, true);
  online(session, "Status bar (top of the screen)", ItemKind::Toggle, true);
  online(session, "Player", ItemKind::Info);
  online(session, "Player fps / version", ItemKind::Info);
  online(session, "Debug overlay", ItemKind::Toggle);
  online(session, "Sync engine (set by the session)", ItemKind::Toggle);
  // ---- Privacy ----
  online(vice, "Sessions are not listed", ItemKind::Info);
  online(vice, "Your IP address", ItemKind::Info);

  // ---- VI-Patches Menu (Task 8g) ----
  AddViPatchesRows(reg, {"Misc Menu", "VI-Patches Menu"});

  // ---- Mission Replay (a run-time page in Leonida; placeholder until ported) ----
  reg.Add(Off(Row(root, "Mission Replay", ItemKind::Action),
              std::string(kDynamic) + " (its mission list); and a replay changes story progress while the game "
                                      "autosaves, and the port makes no save changes"));

  // ---- Overlay Menu ----
  reg.Add(Off(Row(overlay, "FPS", ItemKind::Toggle), kFrame));
  reg.Add(Off(Row(overlay, "Frame time (ms)", ItemKind::Toggle), kFrame));
  reg.Add(Off(Row(overlay, "CPU temperature", ItemKind::Toggle), kSensor));
  reg.Add(Off(Row(overlay, "GPU temperature", ItemKind::Toggle), kSensor));
  reg.Add(Off(Row(overlay, "Fan speed", ItemKind::Toggle), kSensor));
  reg.Add(Off(List(overlay, "Temperature unit", {"Celsius", "Fahrenheit"}, 0),
              "a setting of the temperature rows, which are not available on PC yet"));

  // ---- Time while menu is open (ported: self.h) ----
  reg.Add(TimeWhileMenuOpenRow(root));
}

}  // namespace leonida::features
