// SPDX-License-Identifier: GPL-3.0-or-later
// Port of Leonida by AlexZero / goodfeelings (see CREDITS.md).
// Task 9b: Leonida v0.6's community XML files (reference/leonida-v0.6/XML_COMMUNITY.md, docs/leonida-features.md
// Part D): the safe reader / writer, the kinds, the samples in tests/data/xml/ and the folders.
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "config.h"
#include "xml_store.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

using namespace leonida::xml;
namespace fs = std::filesystem;

namespace {

std::string ReadAll(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

void WriteAll(const fs::path& p, std::string_view s) {
  fs::create_directories(p.parent_path());
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.write(s.data(), std::streamsize(s.size()));
}

fs::path FreshDir(const char* name) {
  static int n = 0;
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = fs::temp_directory_path() / (std::string(name) + "-" + std::to_string(tick) + "-" + std::to_string(++n));
  fs::create_directories(dir);
  return dir;
}

fs::path SampleDir() { return fs::path(LEONIDA_TEST_DATA) / "xml"; }

struct Sample {
  Kind kind;
  const char* file;  // under tests/data/xml/
};
const Sample kSamples[] = {
    {Kind::Teleports, "teleports/Test spot_by_Tester.xml"},
    {Kind::Outfits, "outfits/Test outfit_by_Tester.xml"},
    {Kind::Garage, "garage/Test car_by_Tester.xml"},
    {Kind::Favorites, "favorites/Test list_by_Tester.xml"},
    {Kind::SpoonerMaps, "spooner/maps/Test map_by_Tester.xml"},
    {Kind::SpoonerVehicles, "spooner/vehicles/Test build_by_Tester.xml"},
};

Limits LimitsFor(Kind k) {
  Limits l;
  l.max_bytes = Info(k).max_bytes;
  return l;
}

std::string Why(Kind k, std::string_view text) {
  std::string why;
  EXPECT_FALSE(ParseFile(k, text, &why)) << text;
  return why;
}

Error TreeError(std::string_view text, Limits l = {}) {
  Error e;
  EXPECT_FALSE(Parse(text, l, &e)) << text;
  return e;
}

}  // namespace

// ======================= the samples =======================

TEST(XmlStore, EverySampleReadsInAndWritesBackWithTheSameElementsAttributesAndValues) {
  for (const Sample& s : kSamples) {
    const std::string text = ReadAll(SampleDir() / s.file);
    ASSERT_FALSE(text.empty()) << s.file;
    Error err;
    const auto tree = Parse(text, LimitsFor(s.kind), &err);
    ASSERT_TRUE(tree) << s.file << ": " << err.Text();
    std::string why;
    ASSERT_TRUE(ParseFile(s.kind, text, &why)) << s.file << ": " << why;
    // Written back and read again: the same tree, and it is still a good file of its kind.
    const std::string out = Serialize(*tree, "written back by the test");
    const auto again = Parse(out, LimitsFor(s.kind), &err);
    ASSERT_TRUE(again) << s.file << ": " << err.Text() << "\n" << out;
    EXPECT_TRUE(SameTree(*tree, *again)) << s.file << "\n" << out;
    EXPECT_TRUE(ParseFile(s.kind, out, &why)) << s.file << ": " << why;
  }
}

TEST(XmlStore, UnknownAttributesAndElementsArePreservedOnAWriteBack) {
  const std::string text =
      "<Outfit version=\"1\" name=\"A\" author=\"B\" model=\"0x1\" futureAttr=\"x &amp; y\" zz=\"\">\n"
      "  <Item hash=\"0x2\" futureItemAttr=\"7\"/>\n  <FutureElement a=\"b\">some &lt;text&gt;</FutureElement>\n"
      "</Outfit>\n";
  Error err;
  const auto tree = Parse(text, {}, &err);
  ASSERT_TRUE(tree) << err.Text();
  ASSERT_EQ(tree->attrs.size(), 6u);
  EXPECT_EQ(tree->attrs[4].name, "futureAttr");
  EXPECT_EQ(tree->attrs[4].value, "x & y");
  EXPECT_EQ(tree->attrs[5].value, "");
  ASSERT_EQ(tree->children.size(), 2u);
  EXPECT_EQ(tree->children[1].text, "some <text>");
  const auto again = Parse(Serialize(*tree), {}, &err);
  ASSERT_TRUE(again) << err.Text();
  EXPECT_TRUE(SameTree(*tree, *again));
  EXPECT_EQ(*again->Get("futureAttr"), "x & y");
  EXPECT_EQ(*again->children[0].Get("futureItemAttr"), "7");
}

TEST(XmlStore, TheSamplesHaveTheirValues) {
  std::string why;
  {
    const auto c = ParseFile(Kind::Teleports, ReadAll(SampleDir() / kSamples[0].file), &why);
    ASSERT_TRUE(c) << why;
    const auto& locs = std::get<std::vector<Location>>(*c);
    ASSERT_EQ(locs.size(), 1u);
    EXPECT_EQ(locs[0].name, "Test spot");
    EXPECT_EQ(locs[0].author, "Tester");
    EXPECT_DOUBLE_EQ(locs[0].x, 123.45);
    EXPECT_DOUBLE_EQ(locs[0].y, -678.90);
    EXPECT_DOUBLE_EQ(locs[0].z, 12.0);
    EXPECT_DOUBLE_EQ(locs[0].heading, 270.0);
  }
  {
    const auto c = ParseFile(Kind::Outfits, ReadAll(SampleDir() / kSamples[1].file), &why);
    ASSERT_TRUE(c) << why;
    const Outfit& o = std::get<Outfit>(*c);
    EXPECT_EQ(o.name, "Test outfit");
    EXPECT_EQ(o.model, 0x0123456789ABCDEFull);
    ASSERT_TRUE(o.base);
    EXPECT_EQ(*o.base, 0x00C0FFEEu);
    ASSERT_EQ(o.items.size(), 3u);
    EXPECT_EQ(o.items[0].hash, 0x11111111u);
    EXPECT_EQ(o.items[0].variant, 0x22222222u);
    EXPECT_EQ(o.items[1].variant, 0u);  // missing = the default one
    EXPECT_EQ(o.items[2].variant, 0u);
  }
  {
    const auto c = ParseFile(Kind::Garage, ReadAll(SampleDir() / kSamples[2].file), &why);
    ASSERT_TRUE(c) << why;
    const Car& car = std::get<Car>(*c);
    EXPECT_EQ(car.model, 0x1111222233334444ull);
    EXPECT_EQ(car.neon, 3u);
    EXPECT_EQ(car.parts, (std::vector<uint32_t>{0x55555555, 0x66666666}));
    ASSERT_EQ(car.handling.size(), 3u);  // the F entry is the flag, not a setting
    EXPECT_EQ(car.handling[0].setting, 0);  // Engine power 2.50
    EXPECT_EQ(car.handling[0].value, 250);
    EXPECT_EQ(car.handling[1].setting, 6);  // Ride height -0.05
    EXPECT_EQ(car.handling[1].value, -5);
    EXPECT_EQ(car.handling[2].setting, 8);  // Top speed 80 %
    EXPECT_EQ(car.handling[2].value, 80);
    EXPECT_TRUE(car.handling_saved);
  }
  {
    const auto c = ParseFile(Kind::Favorites, ReadAll(SampleDir() / kSamples[3].file), &why);
    ASSERT_TRUE(c) << why;
    const Favorites& f = std::get<Favorites>(*c);
    EXPECT_EQ(f.name, "Test list");
    // "0x0123456789ABCDEF" and its decimal spelling 81985529216486895 are the same model.
    EXPECT_EQ(f.models, (std::vector<uint64_t>{0x0123456789ABCDEFull, 0x0123456789ABCDEFull}));
  }
  {
    const auto c = ParseFile(Kind::SpoonerMaps, ReadAll(SampleDir() / kSamples[4].file), &why);
    ASSERT_TRUE(c) << why;
    const SpoonerFile& m = std::get<SpoonerFile>(*c);
    EXPECT_EQ(m.name, "Test map");
    EXPECT_EQ(m.vehicles, 1u);
    EXPECT_EQ(m.objects, 1u);
    EXPECT_EQ(m.peds, 1u);
  }
  {
    const auto c = ParseFile(Kind::SpoonerVehicles, ReadAll(SampleDir() / kSamples[5].file), &why);
    ASSERT_TRUE(c) << why;
    const SpoonerFile& b = std::get<SpoonerFile>(*c);
    EXPECT_EQ(b.name, "Test build");
    EXPECT_EQ(b.vehicles, 1u);  // the build's car
    EXPECT_EQ(b.objects, 1u);
  }
}

// ======================= values =======================

TEST(XmlStore, NumbersAreDecimalOrHexAndALeadingZeroIsStillDecimal) {
  EXPECT_EQ(ParseUnsigned("0012", 32), 12u);
  EXPECT_EQ(ParseUnsigned("0x1A", 32), 0x1Au);
  EXPECT_EQ(ParseUnsigned("0X1a", 32), 0x1Au);
  EXPECT_EQ(ParseUnsigned(" 42 ", 32), 42u);
  EXPECT_EQ(ParseUnsigned("0xFFFFFFFF", 32), 0xFFFFFFFFu);
  EXPECT_FALSE(ParseUnsigned("0x100000000", 32));
  EXPECT_FALSE(ParseUnsigned("4294967296", 32));
  EXPECT_EQ(ParseUnsigned("18446744073709551615", 64), 0xFFFFFFFFFFFFFFFFull);
  EXPECT_FALSE(ParseUnsigned("18446744073709551616", 64));
  EXPECT_FALSE(ParseUnsigned("0x", 64));
  EXPECT_FALSE(ParseUnsigned("", 64));
  EXPECT_FALSE(ParseUnsigned("-1", 64));
  EXPECT_FALSE(ParseUnsigned("+1", 64));
  EXPECT_FALSE(ParseUnsigned("12abc", 64));
  EXPECT_FALSE(ParseUnsigned("0x12 34", 64));
  EXPECT_EQ(ParseNumber("-1155.7462"), -1155.7462);
  EXPECT_FALSE(ParseNumber("nan"));
  EXPECT_FALSE(ParseNumber("inf"));
  EXPECT_FALSE(ParseNumber("-INF"));
  EXPECT_FALSE(ParseNumber("1e999"));
  EXPECT_FALSE(ParseNumber("1.0x"));
  EXPECT_EQ(ParseBool("true"), true);
  EXPECT_EQ(ParseBool("0"), false);
  EXPECT_FALSE(ParseBool("yes"));
}

TEST(XmlStore, ShownTextReplacesBadUtf8AndCutsAt31BytesOnACharacterBoundary) {
  EXPECT_EQ(ShowText("Beach day"), "Beach day");
  EXPECT_EQ(ShowText("a\xFF" "b\xC3"), "a?b?");          // a stray byte and a truncated sequence
  EXPECT_EQ(ShowText("\xC0\xAF"), "??");                // an overlong form
  EXPECT_EQ(ShowText("\xED\xA0\x80"), "???");           // a surrogate
  EXPECT_EQ(ShowText(std::string(40, 'x')), std::string(31, 'x'));
  // 30 ASCII bytes, then a 2-byte character: it does not fit in 31 bytes, so it is cut whole.
  EXPECT_EQ(ShowText(std::string(30, 'x') + "\xC3\xA9"), std::string(30, 'x'));
  EXPECT_EQ(ShowText(std::string(29, 'x') + "\xC3\xA9"), std::string(29, 'x') + "\xC3\xA9");
}

TEST(XmlStore, FileNamePartsKeepOnlyLettersDigitsSpaceDashUnderscoreAndAtMost40) {
  EXPECT_EQ(FileNamePart("Beach day"), "Beach day");
  EXPECT_EQ(FileNamePart("a/b\\c:d*e?f.g"), "a_b_c_d_e_f_g");
  EXPECT_EQ(FileNamePart("x-y_z 1"), "x-y_z 1");
  EXPECT_EQ(FileNamePart("\xC3\xA9"), "__");  // one '_' per byte
  EXPECT_EQ(FileNamePart(std::string(50, 'a')), std::string(40, 'a'));
}

TEST(XmlStore, HandlingTagsDecodeAsXmlCommunityMdSays) {
  EXPECT_FALSE(DecodeHandling(0x55555555));
  EXPECT_FALSE(DecodeHandling(0xFEED0001));
  const auto engine = DecodeHandling(0xFEEC00FA);
  ASSERT_TRUE(engine);
  EXPECT_EQ(engine->setting, 0);
  EXPECT_EQ(engine->value, 250);
  const auto ride = DecodeHandling(0xFEEC6FFB);
  ASSERT_TRUE(ride);
  EXPECT_EQ(ride->setting, 6);
  EXPECT_EQ(ride->value, -5);
  const auto flag = DecodeHandling(0xFEECF001);
  ASSERT_TRUE(flag);
  EXPECT_EQ(flag->setting, 15);
  EXPECT_EQ(flag->value, 1);
  EXPECT_EQ(DecodeHandling(0xFEEC1800)->value, -2048);  // the 12-bit minimum
}

// ======================= the kinds' rules =======================

TEST(XmlStore, KindRulesRejectWhatTheLoaderRejects) {
  EXPECT_EQ(Why(Kind::Outfits, "<Vehicle model=\"1\"/>"), "no <Outfit>");
  EXPECT_EQ(Why(Kind::Garage, "<Outfit model=\"1\"/>"), "no <Vehicle>");
  EXPECT_EQ(Why(Kind::Favorites, "<Outfit/>"), "no <Favorites>");
  EXPECT_EQ(Why(Kind::SpoonerMaps, "<Map/>"), "no <SpoonerPlacements>");
  EXPECT_EQ(Why(Kind::Teleports, "<Teleports version=\"2\"/>"), "no <Location>");
  EXPECT_EQ(Why(Kind::Outfits, "<Outfit name=\"a\"/>"), "no model");
  EXPECT_EQ(Why(Kind::Outfits, "<Outfit model=\"0\"/>"), "bad model");
  EXPECT_EQ(Why(Kind::Outfits, "<Outfit model=\"1\" base=\"0x1FFFFFFFF\"/>"), "bad base");
  EXPECT_EQ(Why(Kind::Outfits, "<Outfit model=\"1\"><Item hash=\"0\"/></Outfit>"), "bad hash");
  EXPECT_EQ(Why(Kind::Outfits, "<Outfit model=\"1\"><Item variant=\"1\"/></Outfit>"), "bad hash");
  EXPECT_EQ(Why(Kind::Outfits, "<Outfit model=\"1\"><Item hash=\"0x100000000\"/></Outfit>"), "bad hash");
  EXPECT_EQ(Why(Kind::Outfits, "<Outfit model=\"1\"><Item hash=\"1\"></Item></Outfit>"),
            "an entry is not understood (hash, \"/>\")");
  EXPECT_EQ(Why(Kind::Garage, "<Vehicle model=\"1\" neon=\"11\"/>"), "bad neon");
  EXPECT_EQ(Why(Kind::Favorites, "<Favorites><Model hash=\"zz\"/></Favorites>"), "bad hash");
  EXPECT_EQ(Why(Kind::Teleports, "<Teleports><Location name=\"a\" x=\"1\" y=\"2\"/></Teleports>"),
            "a <Location> not understood");
  EXPECT_EQ(Why(Kind::Teleports, "<Teleports><Location x=\"99999\" y=\"2\" z=\"3\"/></Teleports>"),
            "the position is outside the map");
  EXPECT_EQ(Why(Kind::SpoonerVehicles, "<Vehicle name=\"a\"/>"), "bad model");
  // Comments, other attributes and other elements are ignored.
  std::string why;
  EXPECT_TRUE(ParseFile(Kind::Favorites,
                        "<!-- x --><Favorites a=\"b\"><Other/><Model hash=\"5\" c=\"d\"/><!-- y --></Favorites>", &why))
      << why;
}

TEST(XmlStore, EntryCountsAreCappedAsTheLoaderCapsThem) {
  auto many = [](const char* root, const char* attrs, const char* entry, size_t n) {
    std::string s = std::string("<") + root + attrs + ">";
    for (size_t i = 0; i < n; ++i) s += std::string("<") + entry + " hash=\"" + std::to_string(i + 1) + "\"/>";
    return s + "</" + root + ">";
  };
  std::string why;
  EXPECT_TRUE(ParseFile(Kind::Outfits, many("Outfit", " model=\"1\"", "Item", 255), &why)) << why;
  EXPECT_EQ(Why(Kind::Outfits, many("Outfit", " model=\"1\"", "Item", 256)), "too many entries");
  EXPECT_TRUE(ParseFile(Kind::Garage, many("Vehicle", " model=\"1\"", "Part", 250), &why)) << why;
  EXPECT_EQ(Why(Kind::Garage, many("Vehicle", " model=\"1\"", "Part", 251)), "too many Parts (250 per vehicle)");
  EXPECT_TRUE(ParseFile(Kind::Favorites, many("Favorites", "", "Model", 255), &why)) << why;
  EXPECT_EQ(Why(Kind::Favorites, many("Favorites", "", "Model", 256)), "too many entries");

  auto map = [](size_t objects, size_t peds, size_t cars) {
    std::string s = "<SpoonerPlacements name=\"m\">";
    auto add = [&](int type, size_t n) {
      for (size_t i = 0; i < n; ++i)
        s += "<Placement><ModelHash>0x5</ModelHash><Type>" + std::to_string(type) + "</Type></Placement>";
    };
    add(3, objects);
    add(1, peds);
    add(2, cars);
    return s + "</SpoonerPlacements>";
  };
  EXPECT_TRUE(ParseFile(Kind::SpoonerMaps, map(32, 32, 8), &why)) << why;
  EXPECT_EQ(Why(Kind::SpoonerMaps, map(33, 0, 0)), "too many objects (32)");
  EXPECT_EQ(Why(Kind::SpoonerMaps, map(0, 33, 0)), "too many peds (32)");
  EXPECT_EQ(Why(Kind::SpoonerMaps, map(0, 0, 9)), "too many vehicles (8)");
  EXPECT_EQ(Why(Kind::SpoonerMaps, map(32, 32, 9)), "too many entries (72)");
  std::string parts = "<SpoonerPlacements><Placement><ModelHash>1</ModelHash><Type>2</Type><VehicleProperties>";
  for (int i = 0; i < 251; ++i) parts += "<Part hash=\"7\"/>";
  EXPECT_EQ(Why(Kind::SpoonerMaps, parts + "</VehicleProperties></Placement></SpoonerPlacements>"),
            "too many Parts (250 per vehicle)");
  // Every <Part> under a <VehicleProperties> counts for the file, whatever the entry's Type.
  std::string file_parts = "<SpoonerPlacements>";
  for (int car = 0; car < 9; ++car) {
    file_parts += "<Placement><ModelHash>1</ModelHash><Type>" + std::string(car < 8 ? "2" : "3") +
                  "</Type><VehicleProperties>";
    for (int i = 0; i < (car < 8 ? 250 : 49); ++i) file_parts += "<Part hash=\"7\"/>";
    file_parts += "</VehicleProperties></Placement>";
  }
  EXPECT_EQ(Why(Kind::SpoonerMaps, file_parts + "</SpoonerPlacements>"), "too many Parts in the file (2048)");
}

// ======================= hostile input =======================

TEST(XmlStoreHostile, AFileOverItsKindsSizeIsNotRead) {
  std::string big = "<Favorites>";
  while (big.size() <= 0x10000) big += "<Model hash=\"1\"/><!-- padding padding padding padding padding -->";
  big += "</Favorites>";
  EXPECT_EQ(Why(Kind::Favorites, big), "over 64 KB");
  std::string map = "<SpoonerPlacements>";
  while (map.size() <= 0x60000) map += "<!-- padding padding padding padding padding padding padding padding -->";
  map += "</SpoonerPlacements>";
  EXPECT_EQ(Why(Kind::SpoonerMaps, map), "over 384 KB");
  std::string mid = "<SpoonerPlacements>";  // a map may be bigger than 64 KB
  while (mid.size() < 0x18000) mid += "<!-- pad -->";
  std::string why;
  EXPECT_TRUE(ParseFile(Kind::SpoonerMaps, mid + "</SpoonerPlacements>", &why)) << why;
}

TEST(XmlStoreHostile, DeepNestingIsRejectedWithoutRecursion) {
  std::string deep;
  for (int i = 0; i < 100000; ++i) deep += "<a>";
  Limits l;
  l.max_bytes = 1 << 20;
  const Error e = TreeError(deep, l);
  EXPECT_EQ(e.what, "nested too deep");
  EXPECT_EQ(e.line, 1);
  EXPECT_EQ(e.column, 1 + 16 * 3);  // the 17th start tag
}

TEST(XmlStoreHostile, DtdEntitiesAndCdataAreNeverExpanded) {
  const char* billion_laughs =
      "<?xml version=\"1.0\"?>\n<!DOCTYPE lolz [\n <!ENTITY lol \"lol\">\n <!ENTITY lol2 \"&lol;&lol;&lol;\">\n]>\n"
      "<Favorites name=\"&lol2;\"/>";
  const Error e = TreeError(billion_laughs);
  EXPECT_EQ(e.what, "<! (CDATA / DOCTYPE) is not understood");
  EXPECT_EQ(e.line, 2);
  EXPECT_EQ(e.column, 1);
  EXPECT_EQ(TreeError("<a><![CDATA[x]]></a>").what, "<! (CDATA / DOCTYPE) is not understood");
  EXPECT_EQ(TreeError("<!ENTITY x \"y\"><a/>").what, "<! (CDATA / DOCTYPE) is not understood");
  EXPECT_EQ(TreeError("<a b=\"&lol;\"/>").what, "an unknown entity");
  EXPECT_EQ(TreeError("<a b=\"&#0;\"/>").what, "a bad character reference");
  EXPECT_EQ(TreeError("<a b=\"&#xD800;\"/>").what, "a bad character reference");
  EXPECT_EQ(TreeError("<a b=\"&#x110000;\"/>").what, "a bad character reference");
  EXPECT_EQ(TreeError("<a b=\"&amp\"/>").what, "an unknown entity");
  Error err;
  const auto ok = Parse("<a b=\"&lt;&gt;&amp;&quot;&apos;&#65;&#x42;&#xE9;\">&#x1F600;</a>", {}, &err);
  ASSERT_TRUE(ok) << err.Text();
  EXPECT_EQ(*ok->Get("b"), "<>&\"'AB\xC3\xA9");
  EXPECT_EQ(ok->text, "\xF0\x9F\x98\x80");
}

TEST(XmlStoreHostile, BadUtf8IsKeptInValuesAndShownAsQuestionMarks) {
  std::string why;
  const auto c = ParseFile(Kind::Favorites, "<Favorites name=\"Gang \xFF\xFE members\" author=\"A\xC3\"/>", &why);
  ASSERT_TRUE(c) << why;
  EXPECT_EQ(ShowText(std::get<Favorites>(*c).name), "Gang ?? members");
  EXPECT_EQ(ShowText(std::get<Favorites>(*c).author), "A?");
}

TEST(XmlStoreHostile, TruncatedFilesAndBrokenMarkupAreRejectedWithTheirPosition) {
  EXPECT_EQ(TreeError("").what, "no root element");
  EXPECT_EQ(TreeError("   \n <!-- only a comment -->").what, "no root element");
  const Error open = TreeError("<Favorites>\n  <Model hash=\"1\"/>\n");
  EXPECT_EQ(open.what, "the root element is not closed");
  EXPECT_EQ(TreeError("<Favorites>\n  <Model hash=\"1").what, "a tag is not understood");
  EXPECT_EQ(TreeError("<a></b>").what, "an end tag is not understood");
  const Error end = TreeError("<a>\n</a >x</a>");
  EXPECT_EQ(end.what, "text after the root element");
  EXPECT_EQ(TreeError("<a/><b/>").what, "text after the root element");
  EXPECT_EQ(TreeError("<a><!-- x </a>").what, "a comment is not closed");
  EXPECT_EQ(TreeError("<?xml version=\"1.0\"").what, "<? is not closed");
  EXPECT_EQ(TreeError("<a b=c/>").what, "a tag is not understood");
  EXPECT_EQ(TreeError("<a b/>").what, "a tag is not understood");
  EXPECT_EQ(TreeError("<a b=\"1\"c=\"2\"/>").what, "a tag is not understood");
  EXPECT_EQ(TreeError("<1a/>").what, "a tag is not understood");
  EXPECT_EQ(TreeError("<a b=\"x<y\"/>").what, "a tag is not understood");
  EXPECT_EQ(TreeError("text<a/>").what, "text before the root element");
  const Error nul = TreeError(std::string("<a>\n x\0y</a>", 12));
  EXPECT_EQ(nul.what, "a NUL byte");
  EXPECT_EQ(nul.line, 2);
  EXPECT_EQ(nul.column, 3);
}

TEST(XmlStoreHostile, DuplicateAttributesRejectTheFile) {
  const Error e = TreeError("<Favorites name=\"a\" author=\"b\" name=\"c\"/>");
  EXPECT_EQ(e.what, "a duplicate attribute");
  EXPECT_EQ(e.column, 32);
}

TEST(XmlStoreHostile, SizeCapsOnCountsNamesAndValues) {
  Limits l;
  l.max_bytes = 1 << 22;
  std::string attrs = "<a";
  for (int i = 0; i < 33; ++i) attrs += " a" + std::to_string(i) + "=\"\"";
  EXPECT_EQ(TreeError(attrs + "/>", l).what, "too many attributes");
  EXPECT_EQ(TreeError("<" + std::string(65, 'a') + "/>", l).what, "a name is too long");
  EXPECT_EQ(TreeError("<a b=\"" + std::string(4097, 'x') + "\"/>", l).what, "a value is too long");
  EXPECT_EQ(TreeError("<a>" + std::string(4097, 'x') + "</a>", l).what, "a value is too long");
  std::string many = "<a>";
  for (int i = 0; i < 16384; ++i) many += "<b/>";
  EXPECT_EQ(TreeError(many + "</a>", l).what, "too many elements");
  Limits small;
  small.max_bytes = 10;
  EXPECT_EQ(TreeError("<a>          </a>", small).what, "over 10 bytes");
}

TEST(XmlStoreHostile, EveryTruncationAndRandomDamageOfTheSamplesIsHandled) {
  // Never a crash or a hang: every prefix of every sample, and 3000 randomly damaged copies, parse or are rejected.
  std::mt19937 rng(9);
  size_t rejected = 0, read = 0;
  for (const Sample& s : kSamples) {
    const std::string text = ReadAll(SampleDir() / s.file);
    for (size_t n = 0; n < text.size(); ++n) {
      std::string why;
      ParseFile(s.kind, std::string_view(text).substr(0, n), &why) ? ++read : ++rejected;
    }
    for (int i = 0; i < 500; ++i) {
      std::string damaged = text;
      const int hits = 1 + int(rng() % 4);
      for (int h = 0; h < hits; ++h) {
        const size_t at = rng() % damaged.size();
        switch (rng() % 3) {
          case 0: damaged[at] = char(rng() % 256); break;
          case 1: damaged.erase(at, 1 + rng() % 8); break;
          default: damaged.insert(at, 1, "<>&\"'/=!?\0\xFF"[rng() % 12]); break;
        }
        if (damaged.empty()) damaged = "<";
      }
      std::string why;
      if (ParseFile(s.kind, damaged, &why)) ++read;
      else {
        ++rejected;
        EXPECT_FALSE(why.empty());
      }
    }
  }
  EXPECT_GT(rejected, 0u);
  EXPECT_GT(read, 0u);
}

// ======================= the writers =======================

TEST(XmlStore, ALocationIsWrittenInTheLoadersLayout) {
  Location l{"Beach & \"sun\" <3", "AlexZero", -1155.746, 127.0, 2.0412, 90.04};
  const std::string text = WriteLocation(l);
  EXPECT_EQ(text,
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!-- Leonida saved location (XML_TELEPORTS.md). Share it: copy this file into /data/leonida/xml/teleports/ "
            "-->\n"
            "<Teleports version=\"2\">\n"
            "  <Location name=\"Beach &amp; &quot;sun&quot; &lt;3\" author=\"AlexZero\" x=\"-1155.75\" y=\"127.00\" "
            "z=\"2.04\" heading=\"90.0\"/>\n"
            "</Teleports>\n");
  std::string why;
  const auto c = ParseFile(Kind::Teleports, text, &why);
  ASSERT_TRUE(c) << why;
  const Location& back = std::get<std::vector<Location>>(*c).at(0);
  EXPECT_EQ(back.name, l.name);
  EXPECT_DOUBLE_EQ(back.x, -1155.75);
}

TEST(XmlStore, AnOutfitIsWrittenInTheLoadersLayout) {
  Outfit o;
  o.name = std::string(40, 'n');  // cut to 31 bytes
  o.author = "Tester";
  o.model = 0x95460BFDB3907738ull;
  o.base = 0x00C0FFEE;
  o.items = {{0x11111111, 0x22222222}};
  const std::string text = WriteOutfit(o);
  EXPECT_EQ(text,
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<!-- Leonida Outfit (XML_COMMUNITY.md). Share it: copy this file into /data/leonida/xml/outfits/ -->\n"
            "<Outfit version=\"1\" name=\"" + std::string(31, 'n') + "\" author=\"Tester\" model=\"0x95460BFDB3907738\" "
            "base=\"0x00C0FFEE\">\n"
            "  <Item hash=\"0x11111111\" variant=\"0x22222222\"/>\n"
            "</Outfit>\n");
  std::string why;
  const auto c = ParseFile(Kind::Outfits, text, &why);
  ASSERT_TRUE(c) << why;
  EXPECT_EQ(std::get<Outfit>(*c).model, o.model);
  o.base.reset();
  o.items.clear();
  EXPECT_NE(WriteOutfit(o).find("model=\"0x95460BFDB3907738\">\n</Outfit>\n"), std::string::npos);
}

// ======================= the folders =======================

TEST(XmlFolders, ListingIsSortedByFileNameAndSkipsDotFilesOtherFilesAndBadOnes) {
  const fs::path dir = FreshDir("xml-list");
  XmlFiles files(dir);
  const fs::path f = files.Folder(Kind::Favorites);
  EXPECT_EQ(f, dir / "xml" / "favorites");
  WriteAll(f / "b_by_x.xml", "<Favorites name=\"Second\" author=\"X\"><Model hash=\"1\"/></Favorites>");
  WriteAll(f / "a_by_x.xml", "<Favorites name=\"First\" author=\"X\"><Model hash=\"1\"/></Favorites>");
  WriteAll(f / "c_no_name.xml", "<Favorites><Model hash=\"1\"/></Favorites>");
  WriteAll(f / ".hidden.xml", "<Favorites name=\"Hidden\"/>");
  WriteAll(f / "notes.txt", "<Favorites name=\"Text\"/>");
  WriteAll(f / "bad1.xml", "<Favorites><Model hash=\"0\"/></Favorites>");
  WriteAll(f / "bad2.xml", "<Favorites>");
  fs::create_directories(f / "sub.xml");  // a folder named like a file
  const Listing l = files.List(Kind::Favorites);
  EXPECT_EQ(l.error, "");
  ASSERT_EQ(l.entries.size(), 3u);
  EXPECT_EQ(l.entries[0].name, "First");
  EXPECT_EQ(l.entries[1].name, "Second");
  EXPECT_EQ(l.entries[2].name, "c_no_name");  // no name: its file name
  EXPECT_EQ(l.entries[2].author, "");
  EXPECT_EQ(l.bad, 2u);
  EXPECT_EQ(l.first_bad, "bad1.xml: bad hash");
  EXPECT_EQ(l.not_shown, 0u);
}

TEST(XmlFolders, AMissingFolderListsNothingAndAFileOver64KbIsBad) {
  const fs::path dir = FreshDir("xml-missing");
  XmlFiles files(dir);
  const Listing none = files.List(Kind::Outfits);
  EXPECT_TRUE(none.entries.empty());
  EXPECT_EQ(none.bad, 0u);
  WriteAll(files.Folder(Kind::Outfits) / "big.xml", std::string(0x10001, ' '));
  const Listing big = files.List(Kind::Outfits);
  EXPECT_EQ(big.bad, 1u);
  EXPECT_EQ(big.first_bad, "big.xml: over 64 KB");
}

TEST(XmlFolders, OnlyTheFirst200FilesAreReadTheRestAreCounted) {
  const fs::path dir = FreshDir("xml-200");
  XmlFiles files(dir);
  for (int i = 0; i < 203; ++i) {
    char name[32];
    std::snprintf(name, sizeof name, "f%03d.xml", 202 - i);
    WriteAll(files.Folder(Kind::Favorites) / name, "<Favorites><Model hash=\"1\"/></Favorites>");
  }
  const Listing l = files.List(Kind::Favorites);
  ASSERT_EQ(l.entries.size(), 200u);
  EXPECT_EQ(l.entries.front().file, "f000.xml");
  EXPECT_EQ(l.entries.back().file, "f199.xml");
  EXPECT_EQ(l.not_shown, 3u);
}

TEST(XmlFolders, WriteNewNeverOverwritesAndWritesNothingForTheSameText) {
  const fs::path dir = FreshDir("xml-write");
  XmlFiles files(dir);
  const auto first = files.WriteNew(Kind::Teleports, "Beach day!", "Alex/Zero", "one");
  ASSERT_EQ(first.status, XmlFiles::Written::Status::Written) << first.error;
  EXPECT_EQ(first.path, files.Folder(Kind::Teleports) / "Beach day__by_Alex_Zero.xml");
  EXPECT_EQ(ReadAll(first.path), "one");
  const auto same = files.WriteNew(Kind::Teleports, "Beach day!", "Alex/Zero", "one");
  EXPECT_EQ(same.status, XmlFiles::Written::Status::Same);
  EXPECT_EQ(same.path, first.path);
  const auto second = files.WriteNew(Kind::Teleports, "Beach day!", "Alex/Zero", "two");
  ASSERT_EQ(second.status, XmlFiles::Written::Status::Written);
  EXPECT_EQ(second.path, files.Folder(Kind::Teleports) / "Beach day__by_Alex_Zero (2).xml");
  const auto third = files.WriteNew(Kind::Teleports, "Beach day!", "Alex/Zero", "three");
  EXPECT_EQ(third.path, files.Folder(Kind::Teleports) / "Beach day__by_Alex_Zero (3).xml");
  EXPECT_EQ(files.WriteNew(Kind::Teleports, "Beach day!", "Alex/Zero", "two").status, XmlFiles::Written::Status::Same);
  EXPECT_EQ(ReadAll(first.path), "one");  // never overwritten
  EXPECT_EQ(ReadAll(second.path), "two");
  // The write is atomic: no temp file is left behind.
  for (const auto& e : fs::directory_iterator(files.Folder(Kind::Teleports)))
    EXPECT_EQ(e.path().extension(), ".xml") << e.path();
  // A name starting with '.' would be ignored by the listing: it is written with '_'.
  const auto dot = files.WriteNew(Kind::Teleports, ".x", "a", "t");
  EXPECT_EQ(dot.path.filename(), "_x_by_a.xml");
}

TEST(XmlFolders, TheAuthorComesFromTeleportAuthorTxtAndIsNeverWritten) {
  const fs::path dir = FreshDir("xml-author");
  XmlFiles files(dir);
  EXPECT_EQ(files.Author(), "");
  WriteAll(dir / "xml" / "teleport_author.txt", "OldPlace\n");
  EXPECT_EQ(files.Author(), "OldPlace");
  WriteAll(dir / "config" / "teleport_author.txt", "  AlexZero \r\nsecond line\n");
  EXPECT_EQ(files.Author(), "AlexZero");
  WriteAll(dir / "config" / "teleport_author.txt", std::string(50, 'z'));
  EXPECT_EQ(files.Author(), std::string(31, 'z'));
}

TEST(XmlFolders, FoldersAreCreatedEmptyAndStrayTempsAreRemoved) {
  const fs::path dir = FreshDir("xml-folders");
  XmlFiles files(dir);
  files.CreateFolders();
  for (Kind k : kKinds) {
    EXPECT_TRUE(fs::is_directory(files.Folder(k)));
    EXPECT_TRUE(fs::is_empty(files.Folder(k)));
  }
  EXPECT_EQ(files.Folder(Kind::SpoonerMaps), dir / "xml" / "spooner" / "maps");
  WriteAll(files.Folder(Kind::Outfits) / "a_by_b.xml.tmp12345", "half");
  WriteAll(files.Folder(Kind::Outfits) / "a_by_b.xml.tmpX", "not ours");
  WriteAll(files.Folder(Kind::Outfits) / "keep.xml", "<Outfit/>");
  const auto lines = files.RemoveStrayTemps();
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_FALSE(fs::exists(files.Folder(Kind::Outfits) / "a_by_b.xml.tmp12345"));
  EXPECT_TRUE(fs::exists(files.Folder(Kind::Outfits) / "a_by_b.xml.tmpX"));
  EXPECT_TRUE(fs::exists(files.Folder(Kind::Outfits) / "keep.xml"));
}

TEST(XmlFolders, OldCfgFilesAreFoundAndLeftAlone) {
  const fs::path dir = FreshDir("xml-old");
  XmlFiles files(dir);
  EXPECT_TRUE(files.OldFiles().empty());
  WriteAll(dir / "config" / "outfits.cfg", "slots");
  WriteAll(dir / "garage.cfg", "old place");
  WriteAll(dir / "config" / "theme.cfg", "t");
  const auto found = files.OldFiles();
  std::vector<std::string> names;
  for (const auto& f : found) names.push_back(f.name);
  EXPECT_EQ(names, (std::vector<std::string>{"outfits.cfg", "garage.cfg", "theme.cfg"}));
  EXPECT_EQ(found[1].path, dir / "garage.cfg");
  EXPECT_EQ(ReadAll(dir / "config" / "outfits.cfg"), "slots");
}

// ======================= fix round 1 =======================

// I-1: a heading the float cast would turn into inf (or any heading past a full turn) never reaches the game.
TEST(XmlStore, AHeadingOutsideAFullTurnOrNotANumberRejectsTheLocation) {
  auto loc = [](const char* heading) {
    return std::string("<Teleports><Location x=\"1\" y=\"2\" z=\"3\" heading=\"") + heading + "\"/></Teleports>";
  };
  for (const char* bad : {"1e300", "-1e300", "360.5", "-361", "nan", "inf", "-inf", "1e39"})
    EXPECT_EQ(Why(Kind::Teleports, loc(bad)), "a <Location> not understood") << bad;
  for (const char* good : {"0", "359.9", "360", "-360", "-90.5"}) {
    std::string why;
    const auto c = ParseFile(Kind::Teleports, loc(good), &why);
    ASSERT_TRUE(c) << good << ": " << why;
    EXPECT_EQ(std::get<std::vector<Location>>(*c).front().heading, std::stod(good)) << good;
  }
}

// I-2: a file name that is not valid UTF-16 (a lone surrogate: NTFS allows it) is shown with U+FFFD, never throws.
TEST(XmlFolders, PathTextNeverThrowsAndShowsALoneSurrogateAsAReplacementCharacter) {
  EXPECT_EQ(leonida::PathText(fs::path(L"plain.xml")), "plain.xml");
  EXPECT_EQ(leonida::PathText(fs::path(L"caf\x00E9" L" \U0001F600.xml")), "caf\xC3\xA9 \xF0\x9F\x98\x80.xml");
  EXPECT_EQ(leonida::PathText(fs::path(std::wstring(L"a") + wchar_t(0xD800) + L"b")), "a\xEF\xBF\xBD" "b");
  EXPECT_EQ(leonida::PathText(fs::path(std::wstring(L"x") + wchar_t(0xDC00))), "x\xEF\xBF\xBD");
}

TEST(XmlFolders, AFileNameThatIsNotValidUtf16IsListedAndAStrayTempLikeThatIsRemoved) {
  const fs::path dir = FreshDir("xml-surrogate");
  XmlFiles files(dir);
  files.CreateFolders();
  const std::wstring lone(1, wchar_t(0xD800));
  const fs::path spot = files.Folder(Kind::Teleports) / (L"spot" + lone + L"_by_x.xml");
  const fs::path temp = files.Folder(Kind::Teleports) / (L"t" + lone + L"_by_x.xml.tmp42");
  for (const fs::path& p : {spot, temp}) {
    const HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    ASSERT_NE(h, INVALID_HANDLE_VALUE);
    const std::string text = "<Teleports><Location x=\"1\" y=\"2\" z=\"3\"/></Teleports>";
    DWORD put = 0;
    WriteFile(h, text.data(), DWORD(text.size()), &put, nullptr);
    CloseHandle(h);
  }
  Listing l;
  EXPECT_NO_THROW(l = files.List(Kind::Teleports));
  ASSERT_EQ(l.entries.size(), 1u);
  EXPECT_EQ(l.entries[0].file, "spot\xEF\xBF\xBD_by_x.xml");
  EXPECT_EQ(l.entries[0].path, spot);
  std::vector<std::string> lines;
  EXPECT_NO_THROW(lines = files.RemoveStrayTemps());
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_NE(lines[0].find("t\xEF\xBF\xBD_by_x.xml.tmp42"), std::string::npos) << lines[0];
  EXPECT_FALSE(fs::exists(temp));
  EXPECT_TRUE(fs::exists(spot));
}

// I-3: a page opening again parses only new or changed files; a read budget keeps one opening short.
TEST(XmlFolders, ASecondListingOfAnUnchangedFolderReadsNothing) {
  const fs::path dir = FreshDir("xml-cache");
  XmlFiles files(dir);
  const fs::path f = files.Folder(Kind::Favorites);
  WriteAll(f / "a.xml", "<Favorites name=\"A\"><Model hash=\"1\"/></Favorites>");
  WriteAll(f / "b.xml", "<Favorites name=\"B\"><Model hash=\"2\"/></Favorites>");
  WriteAll(f / "bad.xml", "<Favorites>");
  const Listing first = files.List(Kind::Favorites);
  EXPECT_EQ(first.read, 3u);
  const Listing again = files.List(Kind::Favorites);
  EXPECT_EQ(again.read, 0u);
  ASSERT_EQ(again.entries.size(), 2u);
  EXPECT_EQ(again.entries[0].name, "A");
  EXPECT_EQ(std::get<Favorites>(again.entries[1].content).models, std::vector<uint64_t>{2});
  EXPECT_EQ(again.bad, 1u);
  EXPECT_EQ(again.first_bad, first.first_bad);
  // A removed file leaves the listing; a new one is the only one read.
  fs::remove(f / "a.xml");
  WriteAll(f / "c.xml", "<Favorites name=\"C\"><Model hash=\"3\"/></Favorites>");
  const Listing third = files.List(Kind::Favorites);
  EXPECT_EQ(third.read, 1u);
  ASSERT_EQ(third.entries.size(), 2u);
  EXPECT_EQ(third.entries[0].name, "B");
  EXPECT_EQ(third.entries[1].name, "C");
}

TEST(XmlFolders, AChangedFileIsReadAgain) {
  const fs::path dir = FreshDir("xml-changed");
  XmlFiles files(dir);
  const fs::path p = files.Folder(Kind::Favorites) / "a.xml";
  WriteAll(p, "<Favorites name=\"Old\"><Model hash=\"1\"/></Favorites>");
  ASSERT_EQ(files.List(Kind::Favorites).entries.at(0).name, "Old");
  const auto when = fs::last_write_time(p);
  WriteAll(p, "<Favorites name=\"New\"><Model hash=\"1\"/></Favorites>");  // the same size
  fs::last_write_time(p, when + std::chrono::seconds(5));
  const Listing l = files.List(Kind::Favorites);
  EXPECT_EQ(l.read, 1u);
  ASSERT_EQ(l.entries.size(), 1u);
  EXPECT_EQ(l.entries[0].name, "New");
}

TEST(XmlFolders, AListingStopsReadingPastItsBudgetAndTheNextOneGoesOn) {
  const fs::path dir = FreshDir("xml-budget");
  XmlFiles files(dir);
  EXPECT_EQ(files.read_budget(), size_t(8) << 20);
  const std::string text = "<Favorites><Model hash=\"1\"/></Favorites>" + std::string(260, ' ');  // 300 bytes
  ASSERT_EQ(text.size(), 300u);
  for (const char* n : {"a.xml", "b.xml", "c.xml", "d.xml", "e.xml"}) WriteAll(files.Folder(Kind::Favorites) / n, text);
  files.set_read_budget(700);
  const Listing first = files.List(Kind::Favorites);  // reads while under 700 bytes: a, b, c
  EXPECT_EQ(first.read, 3u);
  EXPECT_EQ(first.entries.size(), 3u);
  EXPECT_EQ(first.not_read, 2u);
  EXPECT_EQ(first.entries.back().file, "c.xml");
  const Listing second = files.List(Kind::Favorites);
  EXPECT_EQ(second.read, 2u);
  EXPECT_EQ(second.not_read, 0u);
  ASSERT_EQ(second.entries.size(), 5u);
  EXPECT_EQ(second.entries.back().file, "e.xml");
}

// Task 10a I-3: WriteNew never replaces a file, even one that appears between its check and its write, and an
// existence check that fails counts as "taken", never as "free".
TEST(XmlFolders, AFileThatAppearsAfterTheCheckIsNotOverwritten) {
  const fs::path dir = FreshDir("xml-race");
  XmlFiles files(dir);
  const fs::path first = files.Folder(Kind::Teleports) / "Spot_by_Me.xml";
  WriteAll(first, "the user's file");
  // The check sees every name free, as if the user's file was created right after it looked.
  files.set_exists_check([](const fs::path&, std::error_code& ec) {
    ec.clear();
    return false;
  });
  const auto w = files.WriteNew(Kind::Teleports, "Spot", "Me", "mine");
  ASSERT_EQ(w.status, XmlFiles::Written::Status::Written) << w.error;
  EXPECT_EQ(w.path, files.Folder(Kind::Teleports) / "Spot_by_Me (2).xml");
  EXPECT_EQ(ReadAll(first), "the user's file");
  EXPECT_EQ(ReadAll(w.path), "mine");
  for (const auto& e : fs::directory_iterator(files.Folder(Kind::Teleports)))
    EXPECT_EQ(e.path().extension(), ".xml") << e.path();  // no temp left
}

TEST(XmlFolders, AnExistenceCheckErrorCountsAsTaken) {
  const fs::path dir = FreshDir("xml-exists-error");
  XmlFiles files(dir);
  const fs::path first = files.Folder(Kind::Teleports) / "Spot_by_Me.xml";
  files.set_exists_check([first](const fs::path& p, std::error_code& ec) {
    if (p == first) {
      ec = std::make_error_code(std::errc::permission_denied);
      return false;
    }
    return fs::exists(p, ec);
  });
  const auto w = files.WriteNew(Kind::Teleports, "Spot", "Me", "mine");
  ASSERT_EQ(w.status, XmlFiles::Written::Status::Written) << w.error;
  EXPECT_EQ(w.path, files.Folder(Kind::Teleports) / "Spot_by_Me (2).xml");
  EXPECT_FALSE(fs::exists(first));
  // Every check failing: no name is free, nothing is written.
  files.set_exists_check([](const fs::path&, std::error_code& ec) {
    ec = std::make_error_code(std::errc::io_error);
    return false;
  });
  const auto none = files.WriteNew(Kind::Teleports, "Other", "Me", "x");
  EXPECT_EQ(none.status, XmlFiles::Written::Status::Failed);
  EXPECT_FALSE(none.error.empty());
  EXPECT_FALSE(fs::exists(files.Folder(Kind::Teleports) / "Other_by_Me.xml"));
}
