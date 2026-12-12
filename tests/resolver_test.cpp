// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "addresses.h"
#include "resolver.h"
#include "script_task.h"
#include "game_image.h"

using namespace leonida;

namespace {
using Bytes = std::vector<uint8_t>;

// Concrete bytes for an IDA pattern; wildcards become `fill`.
Bytes Concrete(const char* pattern, uint8_t fill = 0xCC) {
  Bytes out;
  std::istringstream ss(pattern);
  std::string tok;
  while (ss >> tok) out.push_back(tok[0] == '?' ? fill : static_cast<uint8_t>(std::stoul(tok, nullptr, 16)));
  return out;
}

void Put(Bytes& img, size_t off, const Bytes& b) { std::memcpy(img.data() + off, b.data(), b.size()); }
}  // namespace

TEST(Resolver, FindUnique_OneMatchReturnsOffset) {
  Bytes img(64, 0x00);
  Put(img, 20, {0xDE, 0xAD, 0xBE, 0xEF});
  EXPECT_EQ(FindUnique(img, "DE AD BE EF"), 20u);
}

TEST(Resolver, FindUnique_ZeroMatchesIsNullopt) {
  Bytes img(64, 0x00);
  EXPECT_FALSE(FindUnique(img, "DE AD BE EF"));
}

TEST(Resolver, FindUnique_TwoMatchesIsNullopt) {
  Bytes img(64, 0x00);
  Put(img, 5, {0xDE, 0xAD});
  Put(img, 40, {0xDE, 0xAD});
  EXPECT_FALSE(FindUnique(img, "DE AD"));
}

TEST(Resolver, FindUnique_OverlappingMatchesCountAsTwo) {
  Bytes img(16, 0x00);
  EXPECT_FALSE(FindUnique(img, "00 00"));
}

TEST(Resolver, FindUnique_WildcardsMatchAnyByte) {
  Bytes img(64, 0x11);
  Put(img, 10, {0xAA, 0x01, 0xBB, 0x02, 0xCC});
  EXPECT_EQ(FindUnique(img, "AA ?? BB ? CC"), 10u);
  EXPECT_FALSE(FindUnique(img, "AA ?? BB ?? DD"));
}

TEST(Resolver, FindUnique_LeadingWildcard) {
  Bytes img(32, 0x00);
  Put(img, 8, {0x77, 0xAA, 0xBB});
  EXPECT_EQ(FindUnique(img, "?? AA BB"), 8u);
}

TEST(Resolver, FindUnique_PatternAtVeryEndOfBuffer) {
  Bytes img(32, 0x00);
  Put(img, 28, {0xDE, 0xAD, 0xBE, 0xEF});
  EXPECT_EQ(FindUnique(img, "DE AD BE EF"), 28u);
}

TEST(Resolver, FindUnique_PatternAtVeryStartOfBuffer) {
  Bytes img(32, 0x00);
  Put(img, 0, {0xDE, 0xAD});
  EXPECT_EQ(FindUnique(img, "DE AD"), 0u);
}

TEST(Resolver, FindUnique_PatternLongerThanImage) {
  Bytes img = {0xDE, 0xAD};
  EXPECT_FALSE(FindUnique(img, "DE AD BE"));
}

TEST(Resolver, FindUnique_MalformedPatternIsNullopt) {
  Bytes img(32, 0x00);
  EXPECT_FALSE(FindUnique(img, "ZZ 00"));
  EXPECT_FALSE(FindUnique(img, "0"));
  EXPECT_FALSE(FindUnique(img, "000"));
  EXPECT_FALSE(FindUnique(img, "00 ???"));
  EXPECT_FALSE(FindUnique(img, ""));
  EXPECT_FALSE(FindUnique(img, "   "));
  EXPECT_FALSE(FindUnique(img, "?? ??"));
}

TEST(Resolver, FindUnique_EmptyImage) {
  EXPECT_FALSE(FindUnique({}, "00"));
  EXPECT_FALSE(FindUnique({}, "??"));
}

namespace {
struct Slot {
  const char* sig;
  size_t off;
  std::optional<uintptr_t> Addresses::*field;
};
Bytes SyntheticImage(std::vector<Slot>& slots, size_t skip_index) {
  Bytes img(0x2000, 0x90);
  for (size_t i = 0; i < slots.size(); ++i) {
    if (i == skip_index) continue;
    Put(img, slots[i].off, Concrete(slots[i].sig));
  }
  return img;
}
std::vector<Slot> AllSlots() {
  return {{sig::kScriptTick, 0x100, &Addresses::script_tick},
          {sig::kPadButton, 0x300, &Addresses::pad_button},
          {sig::kPadTrigger, 0x500, &Addresses::pad_trigger},
          {sig::kPadStick, 0x700, &Addresses::pad_stick},
          {sig::kNativeLockEnter, 0x900, &Addresses::native_lock_enter},
          {sig::kNativeLockLeave, 0xB00, &Addresses::native_lock_leave},
          {sig::kTaskPin, 0xD00, &Addresses::task_pin},
          {sig::kTaskUnpin, 0xF00, &Addresses::task_unpin}};
}
}  // namespace

TEST(Resolver, Resolver_AllSignaturesResolveToTheirOffsets) {
  auto slots = AllSlots();
  Bytes img = SyntheticImage(slots, slots.size());
  Addresses a = ResolveAll(img);
  for (auto& s : slots) {
    ASSERT_TRUE((a.*s.field).has_value()) << s.sig;
    EXPECT_EQ(*(a.*s.field), s.off);
  }
}

TEST(Resolver, Resolver_MissingSignatureDisablesOnlyItsFeature) {
  const size_t n = AllSlots().size();
  for (size_t missing = 0; missing < n; ++missing) {
    auto slots = AllSlots();
    Bytes img = SyntheticImage(slots, missing);
    Addresses a = ResolveAll(img);
    int engaged = 0;
    for (size_t i = 0; i < slots.size(); ++i) {
      bool has = (a.*slots[i].field).has_value();
      EXPECT_EQ(has, i != missing) << "slot " << i << " missing " << missing;
      engaged += has;
    }
    EXPECT_EQ(engaged, int(n) - 1);
  }
}

TEST(Resolver, Resolver_EmptyImageResolvesNothing) {
  Addresses a = ResolveAll({});
  EXPECT_FALSE(a.script_tick || a.pad_button || a.pad_trigger || a.pad_stick || a.native_lock_enter ||
               a.native_lock_leave || a.task_pin || a.task_unpin);
}

// Reads the darner image from disk when present. The image is stored in file layout, so
// section raw offsets are mapped back to RVAs here (test only) before checking Part A's RVAs' uniqueness.
TEST(Resolver, Resolver_RealImageAllSignaturesUnique) {
  const auto image = leonida::test::GameImagePath();
  if (!image) GTEST_SKIP() << leonida::test::kNoGameImage;
  const std::filesystem::path p = *image;
  std::ifstream f(p, std::ios::binary);
  ASSERT_TRUE(f);
  Bytes file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  Addresses a = ResolveAll(file);
  EXPECT_TRUE(a.script_tick) << "script_tick";
  EXPECT_TRUE(a.pad_button) << "pad_button";
  EXPECT_TRUE(a.pad_trigger) << "pad_trigger";
  EXPECT_TRUE(a.pad_stick) << "pad_stick";
  EXPECT_TRUE(a.native_lock_enter) << "native_lock_enter";
  EXPECT_TRUE(a.native_lock_leave) << "native_lock_leave";
  EXPECT_TRUE(a.task_pin) << "task_pin";
  EXPECT_TRUE(a.task_unpin) << "task_unpin";
  // Convert file offsets to RVAs through the PE section table (test only; Part A states RVAs).
  auto rd32 = [&](size_t o) { uint32_t v = 0; std::memcpy(&v, file.data() + o, 4); return v; };
  auto rd16 = [&](size_t o) { uint16_t v = 0; std::memcpy(&v, file.data() + o, 2); return v; };
  ASSERT_GT(file.size(), 0x400u);
  const size_t pe = rd32(0x3C);
  ASSERT_EQ(rd32(pe), 0x00004550u);
  const size_t nsec = rd16(pe + 6);
  const size_t sec = pe + 24 + rd16(pe + 20);
  auto to_rva = [&](uintptr_t off) -> uintptr_t {
    for (size_t i = 0; i < nsec; ++i) {
      const size_t h = sec + i * 40;
      const uint32_t vsize = rd32(h + 8), va = rd32(h + 12), rawsize = rd32(h + 16), raw = rd32(h + 20);
      if (off >= raw && off < raw + std::min(rawsize, vsize)) return va + (off - raw);
    }
    return ~uintptr_t{0};
  };
  // RVAs documented in docs/leonida-features.md Part A (evidence for the signatures, not used by src).
  if (a.script_tick) EXPECT_EQ(to_rva(*a.script_tick), 0x4504480u);
  if (a.pad_button) EXPECT_EQ(to_rva(*a.pad_button), 0x439eeb0u);
  if (a.pad_trigger) EXPECT_EQ(to_rva(*a.pad_trigger), 0x439eef0u);
  if (a.pad_stick) EXPECT_EQ(to_rva(*a.pad_stick), 0x1fec90u);
  if (a.native_lock_enter) EXPECT_EQ(to_rva(*a.native_lock_enter), 0x4b40u);
  if (a.native_lock_leave) EXPECT_EQ(to_rva(*a.native_lock_leave), 0x4d9dab0u);
  // Task 8s: Worldsmith's script-task PIN / UNPIN (scriptspawn.rs:9-10, image + 0x0381_A110 / 0x0205_D410).
  if (a.task_pin) EXPECT_EQ(to_rva(*a.task_pin), 0x381a110u);
  if (a.task_unpin) EXPECT_EQ(to_rva(*a.task_unpin), 0x205d410u);
  // Task 8d: the start check passes on the real image (calls decoded at the functions' RVAs).
  if (a.task_pin && a.task_unpin && a.native_lock_enter) {
    ASSERT_LE(*a.task_unpin + leonida::features::task_check::kBytes, file.size());
    ASSERT_LE(*a.task_pin + leonida::features::task_check::kBytes, file.size());
    EXPECT_EQ(leonida::features::CheckTaskFunctions(file.data() + *a.task_pin, leonida::features::task_check::kBytes,
                                                    to_rva(*a.task_pin), file.data() + *a.task_unpin,
                                                    leonida::features::task_check::kBytes, to_rva(*a.task_unpin),
                                                    to_rva(*a.native_lock_enter)),
              "");
  }
}

// In game, darner rewrites the image's thread-local reads `mov r64, gs:[0x58]` (65 48 8B ?? 25 58 00 00 00, about
// 50 000 of them) in memory, so the live bytes there are not the file's. loader.log on 2026-12-08: native_lock_enter,
// task_pin and task_unpin (the three signatures holding such a read) missed; the five others resolved. The signatures
// must therefore not depend on those nine bytes. This rewrites every such read in a copy of the real image to another
// nine bytes and checks that every signature still resolves, at the same RVA, and that the start check still passes.
TEST(Resolver, Resolver_RealImageWithTlsReadsRewrittenStillResolves) {
  const auto image = leonida::test::GameImagePath();
  if (!image) GTEST_SKIP() << leonida::test::kNoGameImage;
  const std::filesystem::path p = *image;
  std::ifstream f(p, std::ios::binary);
  ASSERT_TRUE(f);
  Bytes file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  const Addresses before = ResolveAll(file);
  // `call rel32; nop dword [rax+0]`: same length, none of the original bytes kept.
  static constexpr uint8_t kRewrite[9] = {0xE8, 0x11, 0x22, 0x33, 0x44, 0x0F, 0x1F, 0x40, 0x00};
  size_t rewritten = 0;
  for (size_t i = 0; i + 9 <= file.size(); ++i) {
    const uint8_t* b = file.data() + i;
    if (b[0] == 0x65 && b[1] == 0x48 && b[2] == 0x8B && b[4] == 0x25 && b[5] == 0x58 && b[6] == 0 && b[7] == 0 &&
        b[8] == 0) {
      std::memcpy(file.data() + i, kRewrite, sizeof kRewrite);
      ++rewritten;
      i += 8;
    }
  }
  ASSERT_GT(rewritten, 1000u);
  const Addresses a = ResolveAll(file);
  EXPECT_EQ(a.script_tick, before.script_tick) << "script_tick";
  EXPECT_EQ(a.pad_button, before.pad_button) << "pad_button";
  EXPECT_EQ(a.pad_trigger, before.pad_trigger) << "pad_trigger";
  EXPECT_EQ(a.pad_stick, before.pad_stick) << "pad_stick";
  EXPECT_EQ(a.native_lock_enter, before.native_lock_enter) << "native_lock_enter";
  EXPECT_EQ(a.native_lock_leave, before.native_lock_leave) << "native_lock_leave";
  EXPECT_EQ(a.task_pin, before.task_pin) << "task_pin";
  EXPECT_EQ(a.task_unpin, before.task_unpin) << "task_unpin";
  ASSERT_TRUE(a.task_pin && a.task_unpin && a.native_lock_enter);
  // .text is the first section and starts at file offset 0x400 / RVA 0x1000 in this image.
  auto to_rva = [](uintptr_t off) { return off - 0x400 + 0x1000; };
  EXPECT_EQ(to_rva(*a.native_lock_enter), 0x4b40u);
  EXPECT_EQ(leonida::features::CheckTaskFunctions(file.data() + *a.task_pin, leonida::features::task_check::kBytes,
                                                  to_rva(*a.task_pin), file.data() + *a.task_unpin,
                                                  leonida::features::task_check::kBytes, to_rva(*a.task_unpin),
                                                  to_rva(*a.native_lock_enter)),
            "");
}

TEST(Resolver, FindUniqueAcross_OffsetsAreImageRvas) {
  std::vector<uint8_t> a(32, 0), b(32, 0);
  b[5] = 0xAA; b[6] = 0xBB;
  ScanRegion regions[] = {{a, 0x1000}, {b, 0x2000}};
  auto r = FindUniqueAcross(regions, "AA BB");
  ASSERT_TRUE(r);
  EXPECT_EQ(*r, 0x2005u);
}

TEST(Resolver, FindUniqueAcross_MatchInTwoRegionsIsNotUnique) {
  std::vector<uint8_t> a(32, 0), b(32, 0);
  a[1] = 0xAA; a[2] = 0xBB;
  b[5] = 0xAA; b[6] = 0xBB;
  ScanRegion regions[] = {{a, 0x1000}, {b, 0x2000}};
  EXPECT_FALSE(FindUniqueAcross(regions, "AA BB"));
  // two matches inside one region are not unique either
  a[10] = 0xAA; a[11] = 0xBB;
  ScanRegion one[] = {{a, 0}};
  EXPECT_FALSE(FindUniqueAcross(one, "AA BB"));
}
