// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8 (NativeDB rows): Misc Menu > View & Camera > Camera > Camera shake and Shake amount, ported with
// SHAKE_GAMEPLAY_CAM / STOP_GAMEPLAY_CAM_SHAKING and Leonida's call arguments (docs/leonida-features.md Part F,
// Part G), over a fake queue and a fake invoker; and the greyed reasons Task 8 rewrote for the Misc, Debug,
// Consumables, IPL and Game Mods menus (each names Leonida's calls and the NativeDB entries that are missing).
#include <gtest/gtest.h>

#include <bit>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "consumables.h"
#include "debug.h"
#include "game_mods.h"
#include "invoke.h"
#include "ipl.h"
#include "misc.h"
#include "natives.h"
#include "registry.h"

using namespace leonida;
using namespace leonida::features;

namespace {

// The NativeDB entries, written out here as an independent check of src/features/hashes.h.
constexpr uint64_t kShakeGameplayCam = 0xAFADFAD6264CE4B9;        // SHAKE_GAMEPLAY_CAM, corroborated, argc 2
constexpr uint64_t kStopGameplayCamShaking = 0x6F049A061F21BC2D;  // STOP_GAMEPLAY_CAM_SHAKING, corroborated, argc 1
// Leonida's shake table, menu.elf 0xd4e28 (two u32): Hand, Drunk.
constexpr uint64_t kHand = 0xEC6AA82D;
constexpr uint64_t kDrunk = 0x38208C89;

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
};
std::vector<Recorded>* g_calls = nullptr;
std::set<uint64_t> g_refuse;  // hashes the fake invoker refuses (recorded, returns false)

bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&)[detail::kRetSlots]) noexcept {
  if (g_calls) g_calls->push_back({hash, std::vector<uint64_t>(args.slots(), args.slots() + args.count())});
  return !g_refuse.count(hash);
}

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }

struct Rig {
  std::vector<Recorded> calls;
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};

  Rig() {
    g_refuse.clear();
    g_calls = &calls;
    SetInvoker(&Invoker);
  }
  ~Rig() {
    SetInvoker(nullptr);
    g_calls = nullptr;
    g_refuse.clear();
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  int Id(std::string_view label, std::string_view page = {}) {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    return id;
  }
  const std::string& Why(std::string_view label, std::string_view page = {}) {
    return reg.row(Id(label, page)).unavailable;
  }
  void List(size_t index) {
    Change c;
    c.id = Id("Camera shake", "Camera");
    c.kind = ItemKind::List;
    c.index = index;
    reg.OnChange(c);
    Pump();
  }
  void Amount(double value) {
    Change c;
    c.id = Id("Shake amount", "Camera");
    c.kind = ItemKind::Slider;
    c.value = value;
    reg.OnChange(c);
    Pump();
  }
};

Recorded Shake(uint64_t name, float amount) { return {kShakeGameplayCam, {name, F(amount * 0.1f)}}; }
Recorded Stop() { return {kStopGameplayCamShaking, {1}}; }

void ExpectCalls(const std::vector<Recorded>& got, const std::vector<Recorded>& want) {
  ASSERT_EQ(got.size(), want.size());
  for (size_t i = 0; i < want.size(); ++i) {
    EXPECT_EQ(got[i].hash, want[i].hash) << i;
    EXPECT_EQ(got[i].slots, want[i].slots) << i;  // every slot, exactly argc of them
  }
}

bool Has(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

}  // namespace

// ======================= Camera shake and Shake amount =======================

TEST(MiscCameraShake, RowsAreAvailableWithLeonidasShapes) {
  Rig r;
  AddMiscMenu(r.reg);
  const RowSpec& list = r.reg.row(r.Id("Camera shake", "Camera"));
  EXPECT_TRUE(list.available());
  EXPECT_EQ(list.options, (std::vector<std::string>{"Off", "Hand", "Drunk"}));
  EXPECT_EQ(list.init.index, 0u);
  EXPECT_FALSE(list.runs_on_cross);
  EXPECT_FALSE(list.tick);  // nothing per frame: the port sends only on a change
  const RowSpec& amount = r.reg.row(r.Id("Shake amount", "Camera"));
  EXPECT_TRUE(amount.available());
  EXPECT_EQ(amount.min, 1);
  EXPECT_EQ(amount.max, 30);
  EXPECT_EQ(amount.init.value, 10);  // menu.elf .data 0x11a06c = 10
  EXPECT_FALSE(amount.slider_ticks);
}

TEST(MiscCameraShake, HandAndDrunkSendLeonidasShakeNameAndAmountTimesATenth) {
  Rig r;
  AddMiscMenu(r.reg);
  r.List(1);  // Hand, at the default amount 10: menu 0x99b1b, a0 = table[0], a1 = float(10) * 0.1f
  ExpectCalls(r.calls, {Shake(kHand, 10)});
  EXPECT_EQ(r.calls[0].slots[1], F(10.0f * 0.1f));
  r.calls.clear();
  r.List(2);  // Drunk: the running shake changed, so Leonida stops it first (menu 0x99ac0, a0 = 1)
  ExpectCalls(r.calls, {Stop(), Shake(kDrunk, 10)});
  EXPECT_FALSE(r.reg.AnyTicking());
}

TEST(MiscCameraShake, AmountChangeWhileShakingRestartsWithTheNewIntensity) {
  Rig r;
  AddMiscMenu(r.reg);
  r.List(1);
  r.calls.clear();
  r.Amount(30);
  ExpectCalls(r.calls, {Stop(), Shake(kHand, 30)});
  EXPECT_EQ(r.calls[1].slots[1], F(30.0f * 0.1f));
  r.calls.clear();
  r.Amount(7);
  ExpectCalls(r.calls, {Stop(), Shake(kHand, 7)});
  EXPECT_EQ(r.calls[1].slots[1], F(7.0f * 0.1f));
  r.calls.clear();
  r.Amount(7);  // the same value again: nothing changed, nothing is sent
  EXPECT_TRUE(r.calls.empty());
}

TEST(MiscCameraShake, AmountWhileOffSendsNothingAndIsUsedByTheNextShake) {
  Rig r;
  AddMiscMenu(r.reg);
  r.Amount(25);
  r.Amount(3);
  EXPECT_TRUE(r.calls.empty());
  r.List(2);
  ExpectCalls(r.calls, {Shake(kDrunk, 3)});
}

TEST(MiscCameraShake, OffStopsOnlyAShakeThisSessionStarted) {
  Rig r;
  AddMiscMenu(r.reg);
  r.List(0);  // Off with nothing started: no stop
  EXPECT_TRUE(r.calls.empty());
  Change file;  // a settings load at Off (the rows have no config key; the registry path is the same)
  file.id = r.Id("Camera shake", "Camera");
  file.kind = ItemKind::List;
  file.index = 0;
  r.reg.ApplyFromFile(file);
  r.Pump();
  EXPECT_TRUE(r.calls.empty());
  r.List(1);
  r.List(0);
  ExpectCalls(r.calls, {Shake(kHand, 10), Stop()});
  r.calls.clear();
  r.List(0);  // already stopped
  EXPECT_TRUE(r.calls.empty());
}

TEST(MiscCameraShake, ResetAllStopsTheShakeTheSessionStartedAndCountsIt) {
  Rig r;
  AddMiscMenu(r.reg);
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // nothing started: nothing sent
  EXPECT_TRUE(r.calls.empty());
  r.Amount(12);
  r.List(2);
  r.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);  // the list (the slider is a setting and is kept)
  ExpectCalls(r.calls, {Stop()});
  EXPECT_EQ(r.reg.Value(r.Id("Shake amount", "Camera")).value, 12);
  r.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.calls.empty());
}

TEST(MiscCameraShake, ARefusedShakeIsNotRememberedSoOffSendsNoStop) {
  Rig r;
  AddMiscMenu(r.reg);
  g_refuse.insert(kShakeGameplayCam);
  r.List(1);
  ExpectCalls(r.calls, {Shake(kHand, 10)});  // sent, refused
  r.calls.clear();
  r.List(0);
  EXPECT_TRUE(r.calls.empty());  // nothing this session started
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.calls.empty());
  g_refuse.clear();
  r.List(2);  // the next pick shakes as usual
  ExpectCalls(r.calls, {Shake(kDrunk, 10)});
}

TEST(MiscCameraShake, ARefusedStopKeepsTheShakeAndResetTriesAgain) {
  Rig r;
  AddMiscMenu(r.reg);
  r.List(1);
  r.calls.clear();
  g_refuse.insert(kStopGameplayCamShaking);
  r.List(2);  // the stop is refused: the Hand shake still runs, so no Drunk shake is started on top of it
  ExpectCalls(r.calls, {Stop()});
  r.calls.clear();
  g_refuse.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);  // still engaged: the stop is sent again
  ExpectCalls(r.calls, {Stop()});
  r.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.calls.empty());
}

TEST(MiscCameraShake, OnlyTheShakeRowsAndTimeWhileMenuIsOpenAreAvailableInTheMiscMenu) {
  Rig r;
  AddMiscMenu(r.reg);
  std::vector<std::string> available;
  for (size_t id = 1; id <= r.reg.size(); ++id)
    if (r.reg.row(int(id)).available()) available.push_back(r.reg.row(int(id)).label);
  EXPECT_EQ(available, (std::vector<std::string>{"Camera shake", "Shake amount", "Time while menu is open"}));
}

// ======================= Greyed reasons (Task 8) =======================

TEST(MiscNativeDbReasons, CameraRowsNameLeonidasCallsAndTheMissingNatives) {
  Rig r;
  AddMiscMenu(r.reg);
  for (const char* label : {"FOV (50 = game)", "Reset FOV"}) {
    EXPECT_TRUE(Has(r.Why(label), "0x7560b")) << label;      // Leonida's own camera function, a memory write
    EXPECT_TRUE(Has(r.Why(label), "SET_CAM_FOV")) << label;  // the trusted FOV setter is a scripted camera's
  }
  EXPECT_TRUE(Has(r.Why("Driving camera"), "0x101c40"));
  EXPECT_TRUE(Has(r.Why("Driving camera"), "0x7560b"));
  // Each camera row's own links (rows.tsv): the shared teardown, plus its placement / helper calls; no handler is
  // tied to a trusted native.
  for (const char* label : {"Top-down cam (up = aim, red line)", "Wardrobe cam (on foot, frozen)", "Orbit cam (360)"}) {
    EXPECT_TRUE(Has(r.Why(label, "Camera"), "0x99d69")) << label;
    EXPECT_TRUE(Has(r.Why(label, "Camera"), "tied to a trusted NativeDB entry")) << label;
  }
  const std::string& top = r.Why("Top-down cam (up = aim, red line)", "Camera");
  EXPECT_TRUE(Has(top, "ps5:0x6b1a190 argc 6 (menu 0x9e22d, 0x9e5c4, high data"));  // through Top-down height
  EXPECT_TRUE(Has(top, "ps5:0x6b18c30 argc 2 (menu 0x9e304"));
  EXPECT_TRUE(Has(top, "ps5:0x6b1a040 argc 6 (menu 0x9e32f"));
  const std::string& wardrobe = r.Why("Wardrobe cam (on foot, frozen)", "Camera");
  EXPECT_TRUE(Has(wardrobe, "ps5:0x6b5d2e0 argc 3 (menu 0x5c618"));
  EXPECT_TRUE(Has(wardrobe, "GET_ENTITY_COORDS (menu 0x5e8e0"));
  const std::string& orbit = r.Why("Orbit cam (360)", "Camera");
  EXPECT_TRUE(Has(orbit, "helper 0x9ae18"));
  EXPECT_TRUE(Has(orbit, "ps5:0x6b1a040 argc 6 (menu 0x9ae8e"));
  EXPECT_TRUE(Has(orbit, "ps5:0x6b18540 argc 2 (menu 0x9aeb5"));
  EXPECT_TRUE(Has(orbit, "ps5:0x6cd0b30 argc 0 (menu 0x9aed0"));
  EXPECT_FALSE(Has(orbit, "linked low only"));  // its helper links are medium
  EXPECT_TRUE(Has(r.Why("Free cam (Square: land there)", "Camera"), "CREATE_CAMERA"));  // unchanged, still true
  EXPECT_TRUE(Has(r.Why("Clear effect", "Post Effects Camera Menu"), "CLEAR_TIMECYCLE_MODIFIER"));
  EXPECT_TRUE(Has(r.Why("Clear effect", "Post Effects Camera Menu"), "ANIMPOSTFX_STOP_ALL"));
  for (const char* label : {"Screen effects", "Camera & grading", "Fog & haze"})
    EXPECT_TRUE(Has(r.Why(label, "Post Effects Camera Menu"), "SET_TRANSITION_TIMECYCLE_MODIFIER")) << label;
}

TEST(MiscNativeDbReasons, ScreenEffectsAndPhotoEffectsNameLeonidasCalls) {
  Rig r;
  AddMiscMenu(r.reg);
  EXPECT_TRUE(Has(r.Why("No vignette", "Screen Effects"), "0x30e46"));
  EXPECT_TRUE(Has(r.Why("No vignette", "Screen Effects"), "fixed address"));
  for (const char* label : {"No depth of field", "No dark edges", "No lens flare"})
    EXPECT_TRUE(Has(r.Why(label, "Screen Effects"), "0x47705")) << label;  // Leonida's game-code patch mask
  EXPECT_TRUE(Has(r.Why("Night vision", "Screen Effects"), "0x8655eac1"));
  EXPECT_TRUE(Has(r.Why("Night vision", "Screen Effects"), "SET_TRANSITION_TIMECYCLE_MODIFIER"));
  EXPECT_TRUE(Has(r.Why("Night vision goggles", "Screen Effects"), "0x6b80860"));  // its only links are low
  for (const char* label : {"Exposure", "Contrast", "Chromatic aberration"}) {
    EXPECT_TRUE(Has(r.Why(label, "Effects Menu"), "0xfa0f0")) << label;
    // menu 0x52f3 is a join of three handlers
    EXPECT_TRUE(Has(r.Why(label, "Effects Menu"), "ps5:0x6b88a90 argc 1, ps5:0x6b8acb0 argc 2 or ps5:0x6b8b510 argc 3"))
        << label;
  }
}

TEST(MiscNativeDbReasons, EspOverlayAndViPatchesReasonsAreTrue) {
  Rig r;
  AddMiscMenu(r.reg);
  EXPECT_TRUE(Has(r.Why("NPC ESP", "ESP"), "GET_PED_NEARBY_PEDS"));
  EXPECT_TRUE(Has(r.Why("NPC ESP", "ESP"), "verified-high"));
  EXPECT_TRUE(Has(r.Why("Ped model names", "ESP"), "0xe0ece80"));
  EXPECT_TRUE(Has(r.Why("Vehicle names", "ESP"), "0xdc27180"));
  EXPECT_TRUE(Has(r.Why("Vehicle names", "ESP"), "GET_PED_NEARBY_VEHICLES"));
  EXPECT_TRUE(Has(r.Why("Object model hashes", "ESP"), "0xeb99520"));
  for (const char* label : {"FPS", "Frame time (ms)"}) {
    EXPECT_TRUE(Has(r.Why(label, "Overlay Menu"), "0x18e2f4")) << label;
    EXPECT_TRUE(Has(r.Why(label, "Overlay Menu"), "GET_FRAME_TIME")) << label;
  }
  // The VI-Patches No Vignette reason named a hash from the rejected PS5-to-Xbox order alignment (Part B).
  const std::string& vignette = r.Why("No Vignette", "VI-Patches Menu");
  EXPECT_FALSE(Has(vignette, "0x8D8F3FA93F9BF140 (its"));
  EXPECT_TRUE(Has(vignette, "ps5:0x6b80110"));
  EXPECT_TRUE(Has(vignette, "rejected"));
  // No reason states a hash that came from that alignment as Leonida's native.
  for (size_t id = 1; id <= r.reg.size(); ++id)
    for (const char* h : {"0x7B825B109C4BF96D", "0xBF720201793E14A2", "0x108DEA55A83574A6"})
      EXPECT_FALSE(Has(r.reg.row(int(id)).unavailable, h)) << r.reg.row(int(id)).label;
}

TEST(DebugNativeDbReasons, NotificationSoundAndTextureRowsNameTheMissingNatives) {
  Rig r;
  AddDebugMenu(r.reg);
  for (const char* label : {"Help text", "Toast", "Objective text", "Clear help and objective"}) {
    EXPECT_TRUE(Has(r.Why(label, "Notification Menu"), "_SHOW_OBJECTIVE_TEXT")) << label;
    EXPECT_TRUE(Has(r.Why(label, "Notification Menu"), "0x4335")) << label;
  }
  EXPECT_TRUE(Has(r.Why("Action (plays a sound)", "Preview"), "PLAY_SOUND_FRONTEND"));
  EXPECT_TRUE(Has(r.Why("Sounds", "Debug Menu"), "PLAY_SOUND_FRONTEND"));
  for (const char* label : {"Blips", "Images", "Animated"})
    EXPECT_TRUE(Has(r.Why(label, "Textures"), "DRAW_SPRITE")) << label;
  EXPECT_TRUE(Has(r.Why("NPC ESP", "ESP"), "GET_PED_NEARBY_PEDS"));  // the same ESP page as the Misc Menu's
}

TEST(ConsumablesNativeDbReasons, ItemsNameLeonidasGiveCallsAndTheSavedInventory) {
  Rig r;
  AddConsumablesMenu(r.reg);
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const std::string& why = r.reg.row(int(id)).unavailable;
    const std::string& label = r.reg.row(int(id)).label;
    EXPECT_TRUE(Has(why, "VI_GIVE_ITEM_TO_PED_ASYNC")) << label;
    EXPECT_TRUE(Has(why, "0x68eef")) << label;
    EXPECT_TRUE(Has(why, "saved")) << label;
  }
  EXPECT_TRUE(Has(r.Why("Body Armor"), "vest"));
}

TEST(IplNativeDbReasons, PlacesNameLeonidasMapDataCallsAndTheUntrustedEntries) {
  Rig r;
  AddIplMenu(r.reg);
  for (const char* label : {"Street Trash III", "UFO mothership", "Jason's crash pad"}) {
    EXPECT_TRUE(Has(r.Why(label), "REQUEST_IPL_HASH")) << label;
    EXPECT_TRUE(Has(r.Why(label), "guide-order-conflict")) << label;
    EXPECT_TRUE(Has(r.Why(label), "0x6909")) << label;
  }
  EXPECT_TRUE(Has(r.Why("All IPLs"), "REQUEST_IPL_HASH"));
}

TEST(GameModsNativeDbReasons, RadioRowsNameTheTrustedRadioEntries) {
  Rig r;
  AddGameModsMenu(r.reg);
  for (const char* label : {"Radio on foot (headphones)", "Volume (%)", "Shuffle"})
    EXPECT_TRUE(Has(r.Why(label), "SKIP_RADIO_FORWARD")) << label;
}
