// SPDX-License-Identifier: GPL-3.0-or-later
// Task 9a: Leonida v0.6's language.json (reference/leonida-v0.6/TRANSLATING.md).
#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

#include "lang.h"

using namespace leonida;
namespace fs = std::filesystem;

namespace {

fs::path Sample() { return fs::path(LEONIDA_TEST_DATA) / "language.json"; }

fs::path FreshFile(const char* name, std::string_view text) {
  static int n = 0;
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path dir = fs::temp_directory_path() / (std::string(name) + "-" + std::to_string(tick) + "-" + std::to_string(++n));
  fs::create_directories(dir);
  const fs::path p = dir / "language.json";
  std::ofstream f(p, std::ios::binary);
  f.write(text.data(), std::streamsize(text.size()));
  return p;
}

}  // namespace

TEST(Language, TheSampleLoadsByTheRules) {
  LanguageLoad st;
  const Language lang = Language::Load(Sample(), &st);
  ASSERT_EQ(st.status, LanguageLoad::Status::Loaded) << st.error;
  EXPECT_EQ(lang.Text("God mode"), "Modo dios");
  EXPECT_EQ(lang.Text("Vehicle Menu"), "Men\xC3\xBA de veh\xC3\xAD" "culos");
  EXPECT_EQ(lang.Text("Infinite ammo"), "Infinite ammo");                  // empty value: English
  EXPECT_EQ(lang.Text("Teleport to waypoint"), "Ir al marcador \"r\xC3\xA1pido\"");
  EXPECT_EQ(lang.Text("Leonida blue"), "Azul Leonida");                    // keeps the name
  EXPECT_EQ(lang.Text("Leonida: menu hidden"), "Leonida: menu hidden");    // drops the name: ignored
  EXPECT_EQ(lang.Text(" (next "), " (siguiente ");                         // spaces are part of it
  EXPECT_EQ(lang.Text("Not in the file"), "Not in the file");
  EXPECT_EQ(st.loaded, 6u);
  EXPECT_EQ(st.without_name, 1u);
  EXPECT_EQ(lang.size(), 6u);
  EXPECT_EQ(LanguageStatusText(st), "texts loaded: 6");
}

TEST(Language, MissingOrBadFileIsEnglishAndSaysWhy) {
  LanguageLoad st;
  Language lang = Language::Load(fs::temp_directory_path() / "no-such-leonida-dir" / "language.json", &st);
  EXPECT_EQ(st.status, LanguageLoad::Status::Missing);
  EXPECT_EQ(lang.size(), 0u);
  EXPECT_EQ(lang.Text("God mode"), "God mode");
  lang = Language::Load(FreshFile("leonida-lang-bad", "{\n\"God mode\": \"Modo dios\",\n}"), &st);
  EXPECT_EQ(st.status, LanguageLoad::Status::Invalid);
  EXPECT_EQ(lang.size(), 0u);  // nothing is loaded
  EXPECT_EQ(lang.Text("God mode"), "God mode");
  EXPECT_NE(st.error.find("line 3, column 1"), std::string::npos) << st.error;
  EXPECT_EQ(LanguageStatusText(st), "language.json is not valid JSON");
  const std::vector<std::string> lines = LanguageLogLines(st);
  ASSERT_FALSE(lines.empty());
  EXPECT_NE(lines[0].find("line 3, column 1"), std::string::npos) << lines[0];
}

TEST(Language, LimitsAndLaterDuplicates) {
  const std::string long_text(121, 'x');
  LanguageLoad st;
  const Language lang = Language::Parse(
      "{\"A\": \"one\", \"A\": \"two\", \"Long\": \"" + long_text + "\", \"Fits\": \"" + std::string(120, 'y') +
          "\", \"Tag\": \"<b>x</b>\", \"By AlexZero\": \"De AlexZero\", \"By goodfeelings\": \"De otro\"}",
      &st);
  EXPECT_EQ(lang.Text("A"), "two");
  EXPECT_EQ(lang.Text("Long"), "Long");  // over 120 bytes: English
  EXPECT_EQ(lang.Text("Fits"), std::string(120, 'y'));
  EXPECT_EQ(lang.Text("Tag"), "(b)x(/b)");  // the menu's text is HTML
  EXPECT_EQ(lang.Text("By AlexZero"), "De AlexZero");
  EXPECT_EQ(lang.Text("By goodfeelings"), "By goodfeelings");
  EXPECT_EQ(st.too_long, 1u);
  EXPECT_EQ(st.without_name, 1u);
}

TEST(Language, AFileOverOneMegabyteIsNotRead) {
  std::string big = "{\"God mode\": \"Modo dios\", \"pad\": \"";
  big += std::string(kLanguageFileMax, 'p');
  big += "\"}";
  LanguageLoad st;
  const Language lang = Language::Load(FreshFile("leonida-lang-big", big), &st);
  EXPECT_EQ(st.status, LanguageLoad::Status::TooBig);
  EXPECT_EQ(lang.Text("God mode"), "God mode");
}

TEST(Language, TheLoadedTextsStopAt128Kilobytes) {
  std::string json = "{";
  for (int i = 0; i < 2000; ++i) json += (i ? ",\"k" : "\"k") + std::to_string(i) + "\": \"" + std::string(100, 'v') + "\"";
  json += "}";
  LanguageLoad st;
  const Language lang = Language::Parse(json, &st);
  EXPECT_GT(st.over_budget, 0u);
  EXPECT_LT(lang.size(), 2000u);
  EXPECT_EQ(st.loaded, lang.size());
  EXPECT_LE(lang.bytes(), kLanguageTextsMax);
}

TEST(Language, ALabelWithThePortsSuffixIsTranslatedInParts) {
  const Language lang = Language::Parse(
      R"j({"God mode": "Modo dios", " (not available on PC yet)": " (no en PC)", "Radius (m)": "Radio (m)"})j");
  EXPECT_EQ(lang.Label("Radius (m)"), "Radio (m)");
  EXPECT_EQ(lang.Label("God mode (not available on PC yet)"), "Modo dios (no en PC)");
  EXPECT_EQ(lang.Label("God mode (PS5 only)"), "Modo dios (PS5 only)");
  EXPECT_EQ(lang.Label("Other (PS5 only)"), "Other (PS5 only)");
  EXPECT_EQ(lang.Label("God mode"), "Modo dios");
}

// Fix round 1 (M2): a translation that is not valid UTF-8 is dropped (English) and counted.
TEST(Language, InvalidUtf8IsDropped) {
  LanguageLoad st;
  const Language lang = Language::Parse("{\"A\": \"ok \xC3\xA9\", \"B\": \"bad \xC3\", \"C\": \"bad \xFF\", "
                                        "\"D\": \"overlong \xC0\xAF\", \"E\": \"surrogate \xED\xA0\x80\"}",
                                        &st);
  EXPECT_EQ(lang.Text("A"), "ok \xC3\xA9");
  EXPECT_EQ(lang.Text("B"), "B");
  EXPECT_EQ(lang.Text("C"), "C");
  EXPECT_EQ(lang.Text("D"), "D");
  EXPECT_EQ(lang.Text("E"), "E");
  EXPECT_EQ(st.bad_utf8, 4u);
  EXPECT_EQ(st.loaded, 1u);
}
