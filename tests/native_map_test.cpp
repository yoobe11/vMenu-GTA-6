// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

#include "native_map.h"
#include "natives.h"
#include "game_image.h"

using namespace leonida;

namespace {
using Bytes = std::vector<uint8_t>;

void Put(Bytes& b, size_t off, std::initializer_list<uint8_t> v) { std::copy(v.begin(), v.end(), b.begin() + off); }
void Put64(Bytes& b, size_t off, uint64_t v) { std::memcpy(b.data() + off, &v, 8); }
void Put32(Bytes& b, size_t off, uint32_t v) { std::memcpy(b.data() + off, &v, 4); }

void AddRecord(Bytes& pdata, uint32_t begin, uint32_t end) {
  const size_t at = pdata.size();
  pdata.resize(at + 12);
  Put32(pdata, at, begin);
  Put32(pdata, at + 4, end);
  Put32(pdata, at + 8, 0);
}

// A handler shaped like PLAYER_PED_ID's: prologue, cmp [rcx+0x10],0, mov rsi,rcx, js rel8 to an
// error block `mov rax,[rsi]; movabs rcx, hash`.
void Rel8Handler(Bytes& code, size_t off, uint64_t hash) {
  Put(code, off, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78, 0x30});
  const size_t err = off + 16 + 0x30;
  Put(code, err, {0x48, 0x8B, 0x06, 0x48, 0xB9});
  Put64(code, err + 5, hash);
}

// The `0F 88 rel32` form, with the hash in r8 (49 B8) and a backwards target.
void Rel32Handler(Bytes& code, size_t off, size_t err, uint64_t hash) {
  Put(code, off, {0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00, 0x0F, 0x88});
  Put32(code, off + 10, static_cast<uint32_t>(static_cast<int32_t>(err) - static_cast<int32_t>(off + 14)));
  Put(code, err, {0x90, 0x90, 0x49, 0xB8});
  Put64(code, err + 4, hash);
}
}  // namespace

TEST(NativeMap, ParsesSyntheticHandlers) {
  constexpr uint32_t kText = 0x1000;
  Bytes code(0x800, 0xCC);
  Rel8Handler(code, 0x000, 0x1111111111111111);
  Rel32Handler(code, 0x100, 0x0C0, 0x2222222222222222);
  Put(code, 0x200, {0x48, 0x83, 0xEC, 0x28, 0x90, 0x90, 0x90, 0x90});  // no cmp [rcx+0x10]: not a handler
  Rel8Handler(code, 0x300, 0x3333333333333333);  // duplicate hash ...
  Rel8Handler(code, 0x400, 0x3333333333333333);  // ... both dropped
  Rel8Handler(code, 0x500, 0x4444444444444444);  // listed as only 8 bytes long: skipped
  Rel8Handler(code, 0x600, 0x5555555555555555);

  Bytes pdata;
  AddRecord(pdata, kText + 0x000, kText + 0x060);
  AddRecord(pdata, kText + 0x100, kText + 0x140);
  AddRecord(pdata, kText + 0x200, kText + 0x240);
  AddRecord(pdata, kText + 0x300, kText + 0x360);
  AddRecord(pdata, kText + 0x400, kText + 0x460);
  AddRecord(pdata, kText + 0x500, kText + 0x508);
  AddRecord(pdata, 0x9000, 0x9060);                // outside the code region
  AddRecord(pdata, kText + 0x7F0, kText + 0x900);  // runs past the end of the region
  AddRecord(pdata, kText + 0x600, kText + 0x660);
  pdata.push_back(0xAB);  // a trailing partial record is ignored

  ScanRegion regions[] = {{code, kText}};
  const auto map = ParseNativeHandlers(pdata, regions);
  EXPECT_EQ(map.size(), 3u);
  EXPECT_EQ(map.at(0x1111111111111111), kText + 0x000);
  EXPECT_EQ(map.at(0x2222222222222222), kText + 0x100);
  EXPECT_EQ(map.at(0x5555555555555555), kText + 0x600);
  EXPECT_FALSE(map.contains(0x3333333333333333));
  EXPECT_FALSE(map.contains(0x4444444444444444));
}

TEST(NativeMap, JsTargetOutsideCodeIsSkipped) {
  Bytes small(0x40, 0xCC);
  Put(small, 0, {0x83, 0x79, 0x10, 0x00, 0x78, 0x30});  // target 0x36 + 24 > 0x40
  Bytes pdata;
  AddRecord(pdata, 0x2000, 0x2020);
  ScanRegion regions[] = {{small, 0x2000}};
  EXPECT_TRUE(ParseNativeHandlers(pdata, regions).empty());
  EXPECT_TRUE(ParseNativeHandlers({}, regions).empty());
}

// The real darner image, read as a file (file layout: section raw offsets mapped to RVAs here).
TEST(NativeMap, NativeMap_RealImage) {
  const auto image = leonida::test::GameImagePath();
  if (!image) GTEST_SKIP() << leonida::test::kNoGameImage;
  const std::filesystem::path p = *image;
  std::ifstream f(p, std::ios::binary);
  ASSERT_TRUE(f);
  Bytes file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  auto rd32 = [&](size_t o) { uint32_t v = 0; std::memcpy(&v, file.data() + o, 4); return v; };
  auto rd16 = [&](size_t o) { uint16_t v = 0; std::memcpy(&v, file.data() + o, 2); return v; };
  ASSERT_GT(file.size(), 0x400u);
  const size_t pe = rd32(0x3C);
  ASSERT_EQ(rd32(pe), 0x00004550u);
  const size_t nsec = rd16(pe + 6);
  const size_t opt = pe + 24;
  const size_t sec = opt + rd16(pe + 20);
  const uint32_t pdata_rva = rd32(opt + 112 + 3 * 8), pdata_size = rd32(opt + 112 + 3 * 8 + 4);
  ASSERT_NE(pdata_rva, 0u);
  std::span<const uint8_t> pdata, text;
  uint32_t text_rva = 0;
  for (size_t i = 0; i < nsec; ++i) {
    const size_t h = sec + i * 40;
    const uint32_t vsize = rd32(h + 8), va = rd32(h + 12), rawsize = rd32(h + 16), raw = rd32(h + 20);
    const uint32_t len = std::min(rawsize, vsize);
    if (std::memcmp(file.data() + h, ".text", 6) == 0) {
      text = std::span<const uint8_t>(file).subspan(raw, len);
      text_rva = va;
    }
    if (pdata_rva >= va && pdata_rva + pdata_size <= va + len) {
      pdata = std::span<const uint8_t>(file).subspan(raw + (pdata_rva - va), pdata_size);
    }
  }
  ASSERT_FALSE(text.empty());
  ASSERT_FALSE(pdata.empty());
  ScanRegion regions[] = {{text, text_rva}};
  const auto map = ParseNativeHandlers(pdata, regions);
  std::cout << "[ native map ] " << map.size() << " handlers from " << pdata.size() / 12 << " functions\n";
  EXPECT_GT(map.size(), 1000u);
  EXPECT_LT(map.size(), 100000u);
  ASSERT_TRUE(map.contains(kPlayerPedId));
  EXPECT_EQ(map.at(kPlayerPedId), 0x4504480u);
  ASSERT_TRUE(map.contains(kGetEntityCoords));
  EXPECT_EQ(map.at(kGetEntityCoords), 0x3c09d00u);
  // The hook site: PLAYER_PED_ID handler +0x1a is `E8 rel32` to the native lock enter (game+0x4b40),
  // and its rel32 sits inside one aligned qword (handler+0x18), as CallSiteHook requires.
  const size_t site = 0x4504480u + 0x1a - text_rva;
  ASSERT_LT(site + 5, text.size());
  EXPECT_EQ(text[site], 0xE8);
  int32_t rel = 0;
  std::memcpy(&rel, &text[site + 1], 4);
  EXPECT_EQ(0x4504480u + 0x1a + 5 + rel, 0x4b40u);
  EXPECT_EQ((0x4504480u + 0x1b) / 8, (0x4504480u + 0x1e) / 8);
}
