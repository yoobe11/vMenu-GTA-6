// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <string>
#include <vector>

#include "pe.h"
#include "version.h"

using namespace leonida;

namespace {
constexpr std::array<uint8_t, 16> kGuid = {0xBA, 0x12, 0x69, 0x2A, 0x4F, 0xEB, 0x7F, 0x42,
                                           0x4C, 0x4C, 0x44, 0x20, 0x50, 0x44, 0x42, 0x2E};

template <class T>
void Put(std::vector<uint8_t>& v, size_t off, T x) {
  std::memcpy(v.data() + off, &x, sizeof x);
}

// Minimal mapped PE32+ with one debug entry (type 2 RSDS).
std::vector<uint8_t> MakeImage(uint32_t size_of_image, uint32_t age, bool codeview_type = true) {
  std::vector<uint8_t> v(0x2000, 0);
  Put<uint16_t>(v, 0, 0x5A4D);
  Put<uint32_t>(v, 0x3c, 0x80);
  Put<uint32_t>(v, 0x80, 0x00004550);
  Put<uint16_t>(v, 0x80 + 6, 2);                        // NumberOfSections
  Put<uint16_t>(v, 0x80 + 20, 0xF0);                    // SizeOfOptionalHeader
  const size_t opt = 0x80 + 24;
  Put<uint16_t>(v, opt, 0x20B);
  Put<uint32_t>(v, opt + 56, size_of_image);
  Put<uint32_t>(v, opt + 108, 16);                      // NumberOfRvaAndSizes
  Put<uint32_t>(v, opt + 112 + 3 * 8, 0x1800);          // exception dir (.pdata) RVA
  Put<uint32_t>(v, opt + 112 + 3 * 8 + 4, 0x24);        // size
  Put<uint32_t>(v, opt + 112 + 6 * 8, 0x1000);          // debug dir RVA
  Put<uint32_t>(v, opt + 112 + 6 * 8 + 4, 28);          // size
  const size_t sec = 0x80 + 24 + 0xF0;                  // section table
  std::memcpy(v.data() + sec, ".text", 5);
  Put<uint32_t>(v, sec + 8, 0x500);   Put<uint32_t>(v, sec + 12, 0x1000); Put<uint32_t>(v, sec + 36, 0x60000020);
  Put<uint32_t>(v, sec + 40 + 8, 0x300); Put<uint32_t>(v, sec + 40 + 12, 0x2000); Put<uint32_t>(v, sec + 40 + 36, 0xC0000040);
  Put<uint32_t>(v, 0x1000 + 12, codeview_type ? 2u : 1u);
  Put<uint32_t>(v, 0x1000 + 16, 24);
  Put<uint32_t>(v, 0x1000 + 20, 0x1100);                // AddressOfRawData
  Put<uint32_t>(v, 0x1100, 0x53445352);                 // RSDS
  std::memcpy(v.data() + 0x1104, kGuid.data(), 16);
  Put<uint32_t>(v, 0x1114, age);
  return v;
}

ReadFn Reader(const std::vector<uint8_t>& img) {
  return [&img](uint32_t rva, void* dst, size_t n) {
    if (size_t(rva) + n > img.size()) return false;
    std::memcpy(dst, img.data() + rva, n);
    return true;
  };
}
}  // namespace

TEST(Pe, ReadsSizeGuidAge) {
  auto img = MakeImage(0x0B06D000, 1);
  auto id = ReadPeIdentity(Reader(img));
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(id->size_of_image, 0x0B06D000u);
  EXPECT_EQ(id->guid, kGuid);
  EXPECT_EQ(id->age, 1u);
  auto b = IdentifyBuild(id->size_of_image, id->guid, id->age);
  ASSERT_TRUE(b);
  EXPECT_EQ(*b, "1.0.2.1");
}

TEST(Pe, RejectsNonPeAndUnreadable) {
  auto img = MakeImage(0x1000, 1);
  img[0] = 'X';
  EXPECT_FALSE(ReadPeIdentity(Reader(img)));
  EXPECT_FALSE(ReadPeIdentity([](uint32_t, void*, size_t) { return false; }));
}

TEST(Pe, RejectsMissingCodeViewEntry) {
  auto img = MakeImage(0x1000, 1, false);
  EXPECT_FALSE(ReadPeIdentity(Reader(img)));
}

TEST(Pe, RejectsBadRsdsMagic) {
  auto img = MakeImage(0x1000, 1);
  img[0x1100] = 'X';
  EXPECT_FALSE(ReadPeIdentity(Reader(img)));
}

TEST(Pe, ReadsSectionsAndExecutableFlag) {
  auto img = MakeImage(0x3000, 1);
  auto s = ReadPeSections(Reader(img));
  ASSERT_TRUE(s);
  ASSERT_EQ(s->size(), 2u);
  EXPECT_EQ((*s)[0].rva, 0x1000u);
  EXPECT_EQ((*s)[0].virtual_size, 0x500u);
  EXPECT_TRUE((*s)[0].executable());
  EXPECT_FALSE((*s)[1].executable());
}

TEST(Pe, ReadsSectionNames) {
  auto img = MakeImage(0x3000, 1);
  auto s = ReadPeSections(Reader(img));
  ASSERT_TRUE(s);
  EXPECT_EQ(std::string((*s)[0].name.data(), 5), ".text");
  EXPECT_EQ((*s)[1].name[0], 0);
}

TEST(Pe, ReadsExceptionDirectory) {
  auto img = MakeImage(0x3000, 1);
  auto d = ReadPeDirectory(Reader(img), 3);
  ASSERT_TRUE(d);
  EXPECT_EQ(d->rva, 0x1800u);
  EXPECT_EQ(d->size, 0x24u);
  EXPECT_FALSE(ReadPeDirectory(Reader(img), 5));   // empty entry
  EXPECT_FALSE(ReadPeDirectory(Reader(img), 16));  // out of range
  Put<uint32_t>(img, 0x80 + 24 + 108, 3);          // only 3 directories present
  EXPECT_FALSE(ReadPeDirectory(Reader(img), 3));
}

TEST(Pe, SectionsRejectUnreadableTable) {
  auto img = MakeImage(0x3000, 1);
  img.resize(0x100);  // table lies past the readable bytes
  EXPECT_FALSE(ReadPeSections(Reader(img)));
}
