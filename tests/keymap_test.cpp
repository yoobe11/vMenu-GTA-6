// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "joaat.h"
#include "keymap.h"

using namespace leonida;

TEST(Joaat, KnownValues) {
  EXPECT_EQ(Joaat(""), 0u);
  EXPECT_EQ(Joaat("a"), 0xca2e9442u);
  EXPECT_EQ(Joaat("slotid_vehicle_0"), 0x2255fa35u);  // Worldsmith's own test value
  EXPECT_EQ(Joaat("INPUT_FRONTEND_UP"), 0xe38afc21u);
  EXPECT_NE(Joaat("input_frontend_up"), Joaat("INPUT_FRONTEND_UP"));  // case is kept, as in Worldsmith
}

TEST(KeyMapParse, DefaultsWhenEmpty) {
  const auto r = ParseKeyMap("");
  EXPECT_TRUE(r.problems.empty());
  EXPECT_EQ(r.map.vk[size_t(Action::Open)], 0x76);  // F7
  EXPECT_EQ(r.map.vk[size_t(Action::Up)], 0x26);
  EXPECT_EQ(r.map.vk[size_t(Action::Select)], 0x0D);
  EXPECT_EQ(r.map.vk[size_t(Action::Back)], 0x08);
  EXPECT_EQ(r.map.pad_hold, 0x0080);
  EXPECT_EQ(r.map.pad_press, 0x0008);
}

TEST(KeyMapParse, RebindOverridesDefault) {
  const auto r = ParseKeyMap("key_open=79\r\nkey_select=0x20\n# comment\n\n  key_up = 57 \n");
  EXPECT_TRUE(r.problems.empty());
  EXPECT_EQ(r.map.vk[size_t(Action::Open)], 0x79);
  EXPECT_EQ(r.map.vk[size_t(Action::Select)], 0x20);
  EXPECT_EQ(r.map.vk[size_t(Action::Up)], 0x57);
  EXPECT_EQ(r.map.vk[size_t(Action::Down)], 0x28);  // untouched
}

TEST(KeyMapParse, BadLinesKeepDefaultsAndAreReported) {
  const auto r = ParseKeyMap("key_open=zz\nkey_down=\nbogus=1\nno equals here\nkey_left=1FF\nkey_right=0\n");
  EXPECT_EQ(r.problems.size(), 6u);
  EXPECT_EQ(r.map.vk[size_t(Action::Open)], 0x76);
  EXPECT_EQ(r.map.vk[size_t(Action::Down)], 0x28);
  EXPECT_EQ(r.map.vk[size_t(Action::Left)], 0x25);
  EXPECT_EQ(r.map.vk[size_t(Action::Right)], 0x27);
}

TEST(KeyMapParse, WorldsmithKeysAreRefused) {
  for (const char* v : {"77", "75", "74", "7a", "7b"}) {
    const auto r = ParseKeyMap(std::string("key_open=") + v + "\n");
    EXPECT_EQ(r.problems.size(), 1u) << v;
    EXPECT_EQ(r.map.vk[size_t(Action::Open)], 0x76) << v;
  }
}

TEST(KeyMapParse, DuplicateBindingsFallBackToDefault) {
  const auto r = ParseKeyMap("key_up=28\n");  // 28 is Down's default
  EXPECT_FALSE(r.problems.empty());
  EXPECT_EQ(r.map.vk[size_t(Action::Up)], 0x26);
}

TEST(KeyMapParse, PadChordRebind) {
  const auto r = ParseKeyMap("pad_hold=200\npad_press=1\n");
  EXPECT_TRUE(r.problems.empty());
  EXPECT_EQ(r.map.pad_hold, 0x200);
  EXPECT_EQ(r.map.pad_press, 0x1);
  const auto bad = ParseKeyMap("pad_hold=0\npad_press=10000\n");
  EXPECT_EQ(bad.problems.size(), 2u);
  EXPECT_EQ(bad.map.pad_hold, 0x0080);
}

TEST(Repeater, EdgeThenDelayThenRepeat) {
  Repeater r;
  EXPECT_TRUE(r.Update(true, 1000, true));
  EXPECT_FALSE(r.Update(true, 1100, true));
  EXPECT_FALSE(r.Update(true, 1299, true));
  EXPECT_TRUE(r.Update(true, 1300, true));
  EXPECT_FALSE(r.Update(true, 1399, true));
  EXPECT_TRUE(r.Update(true, 1400, true));
  EXPECT_FALSE(r.Update(false, 1410, true));
  EXPECT_TRUE(r.Update(true, 1420, true));  // a fresh press is an edge again
}

TEST(Repeater, NoRepeatWhenDisabled) {
  Repeater r;
  EXPECT_TRUE(r.Update(true, 0, false));
  EXPECT_FALSE(r.Update(true, 5000, false));
}

TEST(InputMachine, KeyboardEdgeAndRepeat) {
  InputMachine m{KeyMap::Defaults()};
  RawInput in;
  in.keys[size_t(Action::Down)] = true;
  m.Update(in, 0);
  EXPECT_TRUE(m.Pressed(Action::Down));
  m.Update(in, 100);
  EXPECT_FALSE(m.Pressed(Action::Down));
  m.Update(in, 300);
  EXPECT_TRUE(m.Pressed(Action::Down));
  in.keys[size_t(Action::Open)] = true;  // Open never repeats
  m.Update(in, 310);
  EXPECT_TRUE(m.Pressed(Action::Open));
  m.Update(in, 2000);
  EXPECT_FALSE(m.Pressed(Action::Open));
}

TEST(InputMachine, PadNavigates) {
  InputMachine m{KeyMap::Defaults()};
  RawInput in;
  in.pad = kPadDpadUp;
  m.Update(in, 0);
  EXPECT_TRUE(m.Pressed(Action::Up));
  in.pad = kPadA;
  m.Update(in, 10);
  EXPECT_TRUE(m.Pressed(Action::Select));
  in.pad = kPadB;
  m.Update(in, 20);
  EXPECT_TRUE(m.Pressed(Action::Back));
  EXPECT_FALSE(m.Pressed(Action::Select));
}

TEST(InputMachine, ChordR3PlusRightFiresOnceAndDoesNotNavigate) {
  InputMachine m{KeyMap::Defaults()};
  RawInput in;
  in.pad = kPadR3;
  m.Update(in, 0);
  EXPECT_FALSE(m.Pressed(Action::QuickCombo));
  in.pad = kPadR3 | kPadDpadRight;
  m.Update(in, 10);
  EXPECT_TRUE(m.Pressed(Action::QuickCombo));
  EXPECT_FALSE(m.Pressed(Action::Right));  // the chord's D-pad press is not navigation
  m.Update(in, 20);
  EXPECT_FALSE(m.Pressed(Action::QuickCombo));
  in.pad = kPadDpadRight;  // D-pad alone is navigation, not the chord
  m.Update(in, 400);
  EXPECT_FALSE(m.Pressed(Action::QuickCombo));
  EXPECT_TRUE(m.Pressed(Action::Right));
}

TEST(EdgeLatch, TwoEdgesBetweenReadsAreBothSeen) {
  EdgeLatch l;
  l.Add(1u << size_t(Action::Up));
  l.Add(1u << size_t(Action::Select));
  EXPECT_EQ(l.Take(), (1u << size_t(Action::Up)) | (1u << size_t(Action::Select)));
  EXPECT_EQ(l.Take(), 0u);
}

TEST(InputMachine, RightAloneNeverOpens) {
  InputMachine m{KeyMap::Defaults()};
  RawInput in;
  in.pad = kPadDpadRight;
  m.Update(in, 0);
  EXPECT_FALSE(m.Pressed(Action::QuickCombo));
}

TEST(InputMachine, ReboundKeyMapIsUsedByCaller) {
  const auto r = ParseKeyMap("pad_hold=200\npad_press=1\n");  // RB + D-pad up
  InputMachine m{r.map};
  RawInput in;
  in.pad = 0x200 | 0x1;
  m.Update(in, 0);
  EXPECT_TRUE(m.Pressed(Action::QuickCombo));
}

// Security review (Task 10a): settings.txt is read with a size cap, like config.json and language.json.
namespace {
std::filesystem::path KeyMapDir(const char* name) {
  const auto dir = std::filesystem::temp_directory_path() / "leonida-keymap-test" / name;
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  return dir;
}
}  // namespace

TEST(KeyMapLoad, MissingFileGivesDefaultsAndOneNote) {
  const auto dir = KeyMapDir("missing");
  const ParseResult r = LoadKeyMap(dir / "settings.txt");
  EXPECT_EQ(r.map.vk, KeyMap::Defaults().vk);
  ASSERT_EQ(r.problems.size(), 1u);
  EXPECT_EQ(r.problems[0], "no settings.txt, using the default keys");
}

TEST(KeyMapLoad, ReadsAndParsesTheFile) {
  const auto dir = KeyMapDir("ok");
  std::ofstream(dir / "settings.txt", std::ios::binary) << "key_open=0x79\n";
  const ParseResult r = LoadKeyMap(dir / "settings.txt");
  EXPECT_EQ(r.map.vk[size_t(Action::Open)], 0x79);
  EXPECT_TRUE(r.problems.empty());
}

TEST(KeyMapLoad, AnOversizedFileIsNotReadAndDefaultsAreKept) {
  const auto dir = KeyMapDir("big");
  {
    std::ofstream f(dir / "settings.txt", std::ios::binary);
    f << "key_open=0x79\n" << std::string(kSettingsFileMax, '#');
  }
  const ParseResult r = LoadKeyMap(dir / "settings.txt");
  EXPECT_EQ(r.map.vk, KeyMap::Defaults().vk);  // not even the first line is applied
  ASSERT_EQ(r.problems.size(), 1u);
  EXPECT_NE(r.problems[0].find("settings.txt"), std::string::npos);
  EXPECT_NE(r.problems[0].find("not read"), std::string::npos);
  EXPECT_NE(r.problems[0].find("default keys"), std::string::npos);
}
