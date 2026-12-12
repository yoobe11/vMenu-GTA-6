// SPDX-License-Identifier: GPL-3.0-or-later
// Task 1c: the low-level pad gate (layer 2). The scan on synthetic bytes and on the real darner image, the stubs as
// real machine code calling C++ fake writers, and engage / release on a fake "game function" that calls its writers
// through E8 rel32 sites (thunks inside the same page stand in for the game's writers).
#include <gtest/gtest.h>
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "addresses.h"
#include "code_patch.h"
#include "pad_gate.h"
#include "resolver.h"
#include "game_image.h"

using namespace leonida;
using namespace leonida::pad_gate;

namespace {

using Bytes = std::vector<uint8_t>;

void PutCall(Bytes& img, size_t off, uintptr_t region_rva, uintptr_t target_rva) {
  img[off] = 0xE8;
  const int32_t rel = static_cast<int32_t>(static_cast<int64_t>(target_rva) - static_cast<int64_t>(region_rva + off + 5));
  std::memcpy(img.data() + off + 1, &rel, 4);
}

constexpr uintptr_t kRegionRva = 0x10000;
const Writers kFakeWriters{kRegionRva + 0x2800, kRegionRva + 0x2900, kRegionRva + 0x2A00};

// 14 button, 2 trigger, 1 stick calls, 0x20 apart from offset 0x100, plus a call elsewhere that is not a writer.
Bytes SyntheticCode(size_t buttons = 14, size_t triggers = 2, size_t sticks = 1) {
  Bytes img(0x3000, 0x90);
  size_t off = 0x100;
  for (size_t i = 0; i < buttons; ++i, off += 0x20) PutCall(img, off, kRegionRva, kFakeWriters.button);
  for (size_t i = 0; i < triggers; ++i, off += 0x20) PutCall(img, off, kRegionRva, kFakeWriters.trigger);
  for (size_t i = 0; i < sticks; ++i, off += 0x20) PutCall(img, off, kRegionRva, kFakeWriters.stick);
  PutCall(img, 0x40, kRegionRva, kRegionRva + 0x2B00);  // some other function
  return img;
}

FoundSites Scan(const Bytes& img) {
  const ScanRegion r{img, kRegionRva};
  return FindSites(std::span<const ScanRegion>(&r, 1), kFakeWriters);
}

}  // namespace

TEST(PadGate, FindSites_Synthetic) {
  {
    const Bytes img = SyntheticCode();
    const FoundSites f = Scan(img);
    ASSERT_EQ(f.refused, "");
    ASSERT_EQ(f.sites.size(), 17u);
    for (size_t i = 0; i < 17; ++i) {
      EXPECT_EQ(f.sites[i].at, kRegionRva + 0x100 + i * 0x20) << i;
      EXPECT_EQ(f.sites[i].kind, i < 14 ? Kind::Button : i < 16 ? Kind::Trigger : Kind::Stick) << i;
    }
  }
  {  // one call missing
    const FoundSites f = Scan(SyntheticCode(13, 2, 1));
    EXPECT_NE(f.refused, "");
    EXPECT_TRUE(f.sites.empty());
  }
  {  // one extra
    const FoundSites f = Scan(SyntheticCode(14, 3, 1));
    EXPECT_NE(f.refused, "");
    EXPECT_TRUE(f.sites.empty());
  }
  {  // one outside the 0x1000-byte window
    Bytes img = SyntheticCode(14, 2, 0);
    PutCall(img, 0x100 + 0x1000, kRegionRva, kFakeWriters.stick);
    const FoundSites f = Scan(img);
    EXPECT_NE(f.refused, "");
    EXPECT_TRUE(f.sites.empty());
  }
  {  // split over two regions (the image's executable sections): still one image-wide set
    const Bytes img = SyntheticCode();
    const ScanRegion two[] = {{std::span<const uint8_t>(img).first(0x180), kRegionRva},
                              {std::span<const uint8_t>(img).subspan(0x180), kRegionRva + 0x180}};
    const FoundSites f = FindSites(two, kFakeWriters);
    EXPECT_EQ(f.refused, "");
    EXPECT_EQ(f.sites.size(), 17u);
  }
  {  // a writer that is 0 (did not resolve) is never matched
    const Bytes img = SyntheticCode();
    const ScanRegion r{img, kRegionRva};
    EXPECT_NE(FindSites(std::span<const ScanRegion>(&r, 1), Writers{kFakeWriters.button, kFakeWriters.trigger, 0}).refused,
              "");
  }
}

// The darner image from disk (file layout): .text is mapped back to its RVA through the section table, as in
// tests/resolver_test.cpp. The RVAs below were measured on this image (they appear only in this test).
TEST(PadGate, FindSites_RealImage) {
  const auto image = leonida::test::GameImagePath();
  if (!image) GTEST_SKIP() << leonida::test::kNoGameImage;
  const std::filesystem::path p = *image;
  std::ifstream f(p, std::ios::binary);
  ASSERT_TRUE(f);
  const Bytes file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  auto rd32 = [&](size_t o) { uint32_t v = 0; std::memcpy(&v, file.data() + o, 4); return v; };
  auto rd16 = [&](size_t o) { uint16_t v = 0; std::memcpy(&v, file.data() + o, 2); return v; };
  ASSERT_GT(file.size(), 0x400u);
  const size_t pe = rd32(0x3C);
  ASSERT_EQ(rd32(pe), 0x00004550u);
  const size_t nsec = rd16(pe + 6);
  const size_t sec = pe + 24 + rd16(pe + 20);
  std::vector<ScanRegion> code;
  for (size_t i = 0; i < nsec; ++i) {
    const size_t h = sec + i * 40;
    const uint32_t vsize = rd32(h + 8), va = rd32(h + 12), rawsize = rd32(h + 16), raw = rd32(h + 20);
    const uint32_t chars = rd32(h + 36);
    if (!(chars & IMAGE_SCN_MEM_EXECUTE)) continue;
    ASSERT_LE(size_t{raw} + std::min(rawsize, vsize), file.size());
    code.push_back({std::span<const uint8_t>(file.data() + raw, std::min(rawsize, vsize)), va});
  }
  ASSERT_FALSE(code.empty());
  const Addresses a = ResolveAllRegions(code);
  ASSERT_TRUE(a.pad_button && a.pad_trigger && a.pad_stick);
  EXPECT_EQ(*a.pad_button, 0x439eeb0u);
  EXPECT_EQ(*a.pad_trigger, 0x439eef0u);
  EXPECT_EQ(*a.pad_stick, 0x1fec90u);

  const FoundSites found = FindSites(code, Writers{*a.pad_button, *a.pad_trigger, *a.pad_stick});
  ASSERT_EQ(found.refused, "");
  const std::vector<uintptr_t> want = {0x7a4339, 0x7a4350, 0x7a4364, 0x7a4378, 0x7a438c, 0x7a43a0,
                                       0x7a43b4, 0x7a43cb, 0x7a43e2, 0x7a43f6, 0x7a440a, 0x7a4421,
                                       0x7a4438, 0x7a444e, 0x7a4494, 0x7a44dd, 0x7a4671};
  ASSERT_EQ(found.sites.size(), want.size());
  size_t straddle8 = 0;
  for (size_t i = 0; i < want.size(); ++i) {
    EXPECT_EQ(found.sites[i].at, want[i]) << i;
    EXPECT_EQ(found.sites[i].kind, i < 14 ? Kind::Button : i < 16 ? Kind::Trigger : Kind::Stick) << i;
    // The image base is 64 KiB aligned, so RVA alignment is address alignment.
    EXPECT_FALSE(CrossesCacheLine(want[i] + 1, 4)) << i;
    if ((want[i] + 1) / 8 != (want[i] + 4) / 8) ++straddle8;
  }
  EXPECT_EQ(straddle8, 7u);  // why CallSiteHook's 8-byte CAS cannot be used here
}

// --- the stubs, as real machine code ---

namespace {

struct Call {
  Kind kind;
  void* pad;
  uint32_t index;
  uint32_t pressed;
  float v1, v2, v3;
};
std::vector<Call> g_calls;

__declspec(noinline) void FakeButton(void* pad, uint32_t index, uint32_t pressed) {
  g_calls.push_back({Kind::Button, pad, index, pressed, 0, 0, 0});
}
// The game's trigger writer also takes xmm3 and a stack argument; both must pass through untouched.
__declspec(noinline) void FakeTrigger(void* pad, uint32_t index, float value, float a4, float a5) {
  g_calls.push_back({Kind::Trigger, pad, index, 0, value, a4, a5});
}
__declspec(noinline) void FakeStick(void* pad, float x, float y) {
  g_calls.push_back({Kind::Stick, pad, 0, 0, x, y, 0});
}

using ButtonFn = void (*)(void*, uint32_t, uint32_t);
using TriggerFn = void (*)(void*, uint32_t, float, float, float);
using StickFn = void (*)(void*, float, float);

struct StubPage {
  uintptr_t code = 0;
  StubPage() {
    code = reinterpret_cast<uintptr_t>(VirtualAlloc(nullptr, kGateBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    const Kind kinds[] = {Kind::Button, Kind::Trigger, Kind::Stick};
    const uintptr_t writers[] = {reinterpret_cast<uintptr_t>(&FakeButton), reinterpret_cast<uintptr_t>(&FakeTrigger),
                                 reinterpret_cast<uintptr_t>(&FakeStick)};
    ok = WriteGateCode(code, kinds, writers) && SealCode(code, 0x1000, 0x1000);
  }
  ~StubPage() { VirtualFree(reinterpret_cast<void*>(code), 0, MEM_RELEASE); }
  void SetDeadline(uint64_t v) { *reinterpret_cast<volatile uint64_t*>(code + kDeadlineAt) = v; }
  void CallAll(void* pad) {
    g_calls.clear();
    reinterpret_cast<ButtonFn>(StubAt(code, 0))(pad, 7, 0x400);
    reinterpret_cast<TriggerFn>(StubAt(code, 1))(pad, 1, 0.75f, 0.5f, 4.0f);
    reinterpret_cast<StickFn>(StubAt(code, 2))(pad, 0.25f, -0.5f);
  }
  bool ok = false;
};

}  // namespace

TEST(PadGate, Stub_ZeroesWhileDeadlineInFuture) {
  StubPage s;
  ASSERT_TRUE(s.ok);
  EXPECT_EQ(std::memcmp(reinterpret_cast<const void*>(s.code), kMagic, 8), 0);
  EXPECT_EQ(*reinterpret_cast<const uint64_t*>(s.code + kCountAt), 3u);
  EXPECT_EQ(*reinterpret_cast<const uintptr_t*>(s.code + kWritersAt + 8), reinterpret_cast<uintptr_t>(&FakeTrigger));
  int pad = 0;
  s.SetDeadline(InterruptTime() + 10 * kHold);
  s.CallAll(&pad);
  ASSERT_EQ(g_calls.size(), 3u);
  EXPECT_EQ(g_calls[0].pad, &pad);
  EXPECT_EQ(g_calls[0].index, 7u);
  EXPECT_EQ(g_calls[0].pressed, 0u);  // r8d zeroed
  EXPECT_EQ(g_calls[1].pad, &pad);
  EXPECT_EQ(g_calls[1].index, 1u);
  EXPECT_EQ(g_calls[1].v1, 0.0f);  // xmm2 zeroed
  EXPECT_EQ(g_calls[1].v2, 0.5f);  // xmm3 and the stack argument untouched
  EXPECT_EQ(g_calls[1].v3, 4.0f);
  EXPECT_EQ(g_calls[2].pad, &pad);
  EXPECT_EQ(g_calls[2].v1, 0.0f);  // xmm1 and xmm2 zeroed
  EXPECT_EQ(g_calls[2].v2, 0.0f);
}

TEST(PadGate, Stub_PassesThroughAfterDeadline) {
  StubPage s;
  ASSERT_TRUE(s.ok);
  int pad = 0;
  for (const uint64_t deadline : {uint64_t{0}, InterruptTime() - 1}) {
    s.SetDeadline(deadline);
    s.CallAll(&pad);
    ASSERT_EQ(g_calls.size(), 3u);
    EXPECT_EQ(g_calls[0].pad, &pad);
    EXPECT_EQ(g_calls[0].index, 7u);
    EXPECT_EQ(g_calls[0].pressed, 0x400u);
    EXPECT_EQ(g_calls[1].index, 1u);
    EXPECT_EQ(g_calls[1].v1, 0.75f);
    EXPECT_EQ(g_calls[1].v2, 0.5f);
    EXPECT_EQ(g_calls[1].v3, 4.0f);
    EXPECT_EQ(g_calls[2].v1, 0.25f);
    EXPECT_EQ(g_calls[2].v2, -0.5f);
  }
}

// --- engage / release on a fake game function ---

namespace {

uint32_t F32(float f) { return std::bit_cast<uint32_t>(f); }

// One RWX page: a function `void f(void* pad)` that calls two button writers, one trigger writer and one stick writer
// through E8 rel32, like the game's pad update; the "writers" are jmp [rip] thunks at the end of the page that go on to
// the C++ fakes. The first button call's rel32 straddles an 8-byte boundary.
struct FakeGame {
  uint8_t* page = nullptr;
  size_t at = 0;
  std::vector<Site> sites;
  Writers writers;
  Bytes original;

  // `buttons` / `triggers`: 2 / 1 by default; 14 / 2 gives the game's 14 / 2 / 1 shape for the scan.
  explicit FakeGame(bool cross_cache_line = false, uint32_t buttons = 2, uint32_t triggers = 1) {
    page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    std::memset(page, 0xCC, 0x1000);
    writers = {Thunk(0xE00, &FakeButton), Thunk(0xE10, &FakeTrigger), Thunk(0xE20, &FakeStick)};
    Emit({0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x89, 0xCB});  // push rbx; sub rsp,0x30; mov rbx,rcx
    for (uint32_t i = 2; i < 2 + buttons; ++i) {
      Emit({0x48, 0x89, 0xD9});                       // mov rcx,rbx
      Emit({0xBA}), Emit32(i);                        // mov edx,i
      Emit({0x41, 0xB8}), Emit32(1);                  // mov r8d,1
      CallSite(Kind::Button, i == 2 ? 6 : 0, cross_cache_line && i == 3);
    }
    for (uint32_t t = 0; t < triggers; ++t) {
      Emit({0x48, 0x89, 0xD9}), Emit({0xBA}), Emit32(1);           // mov rcx,rbx; mov edx,1
      Emit({0xB8}), Emit32(F32(0.75f)), Emit({0xC5, 0xF9, 0x6E, 0xD0});  // vmovd xmm2,eax
      Emit({0xB8}), Emit32(F32(0.5f)), Emit({0xC5, 0xF9, 0x6E, 0xD8});   // vmovd xmm3,eax
      Emit({0xC7, 0x44, 0x24, 0x20}), Emit32(F32(4.0f));                 // mov dword [rsp+0x20], 4.0f
      CallSite(Kind::Trigger, 7, false);
    }
    Emit({0x48, 0x89, 0xD9});
    Emit({0xB8}), Emit32(F32(0.25f)), Emit({0xC5, 0xF9, 0x6E, 0xC8});  // vmovd xmm1,eax
    Emit({0xB8}), Emit32(F32(-0.5f)), Emit({0xC5, 0xF9, 0x6E, 0xD0});  // vmovd xmm2,eax
    CallSite(Kind::Stick, 2, false);
    Emit({0x48, 0x83, 0xC4, 0x30, 0x5B, 0xC3});  // add rsp,0x30; pop rbx; ret
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    original = Snapshot();
  }
  ~FakeGame() { VirtualFree(page, 0, MEM_RELEASE); }

  uintptr_t Thunk(size_t off, const void* to) {
    const uint8_t jmp[6] = {0xFF, 0x25, 0, 0, 0, 0};
    std::memcpy(page + off, jmp, 6);
    const uint64_t abs = reinterpret_cast<uintptr_t>(to);
    std::memcpy(page + off + 6, &abs, 8);
    return reinterpret_cast<uintptr_t>(page + off);
  }
  void Emit(std::initializer_list<uint8_t> b) {
    std::memcpy(page + at, b.begin(), b.size());
    at += b.size();
  }
  void Emit32(uint32_t v) {
    std::memcpy(page + at, &v, 4);
    at += 4;
  }
  // NOPs until the rel32 sits at `rel_mod8` within its qword (and inside one cache line, unless asked to cross one).
  void CallSite(Kind kind, size_t rel_mod8, bool cross_line) {
    for (;;) {
      const uintptr_t rel = reinterpret_cast<uintptr_t>(page + at + 1);
      if (cross_line ? CrossesCacheLine(rel, 4) : (rel % 8 == rel_mod8 && !CrossesCacheLine(rel, 4))) break;
      Emit({0x90});
    }
    const uintptr_t site = reinterpret_cast<uintptr_t>(page + at);
    const uintptr_t to = writers.of(kind);
    Emit({0xE8}), Emit32(static_cast<uint32_t>(static_cast<int32_t>(static_cast<int64_t>(to) - static_cast<int64_t>(site + 5))));
    sites.push_back({site, kind});
  }
  Bytes Snapshot() const { return Bytes(page, page + 0x1000); }
  uintptr_t Target(size_t i) const {
    int32_t rel;
    std::memcpy(&rel, reinterpret_cast<const void*>(sites[i].at + 1), 4);
    return sites[i].at + 5 + rel;
  }
  void Repoint(size_t i, uintptr_t to) {
    const int32_t rel = static_cast<int32_t>(static_cast<int64_t>(to) - static_cast<int64_t>(sites[i].at + 5));
    std::memcpy(reinterpret_cast<void*>(sites[i].at + 1), &rel, 4);
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
  }
  void Run(void* pad) {
    g_calls.clear();
    reinterpret_cast<void (*)(void*)>(page)(pad);
  }
};

// What the fake writers received from one Run: as written (gated == false) or with the values zeroed.
void ExpectRun(const void* pad, bool gated) {
  ASSERT_EQ(g_calls.size(), 4u);
  for (const Call& c : g_calls) EXPECT_EQ(c.pad, pad);
  EXPECT_EQ(g_calls[0].kind, Kind::Button);
  EXPECT_EQ(g_calls[0].index, 2u);
  EXPECT_EQ(g_calls[0].pressed, gated ? 0u : 1u);
  EXPECT_EQ(g_calls[1].index, 3u);
  EXPECT_EQ(g_calls[1].pressed, gated ? 0u : 1u);
  EXPECT_EQ(g_calls[2].kind, Kind::Trigger);
  EXPECT_EQ(g_calls[2].index, 1u);
  EXPECT_EQ(g_calls[2].v1, gated ? 0.0f : 0.75f);
  EXPECT_EQ(g_calls[2].v2, 0.5f);
  EXPECT_EQ(g_calls[2].v3, 4.0f);
  EXPECT_EQ(g_calls[3].kind, Kind::Stick);
  EXPECT_EQ(g_calls[3].v1, gated ? 0.0f : 0.25f);
  EXPECT_EQ(g_calls[3].v2, gated ? 0.0f : -0.5f);
}

uint64_t Future() { return InterruptTime() + kHold; }

}  // namespace

TEST(PadGate, Engage_RewritesAndReleaseRestores) {
  FakeGame g;
  ASSERT_EQ(g.sites.size(), 4u);
  EXPECT_NE((g.sites[0].at + 1) / 8, (g.sites[0].at + 4) / 8);  // a rel32 straddling an 8-byte boundary
  int pad = 0;
  g.Run(&pad);
  ExpectRun(&pad, false);

  PadGate gate;
  ASSERT_EQ(gate.Configure(g.sites, g.writers), "");
  EXPECT_FALSE(gate.engaged());
  EXPECT_EQ(gate.memory(), 0u);  // nothing allocated before the first engage
  ASSERT_EQ(gate.Engage(Future()), PadGate::Engaged::On);
  EXPECT_TRUE(gate.engaged());
  EXPECT_EQ(gate.site_count(), 4u);
  const uintptr_t mem = gate.memory();
  ASSERT_NE(mem, 0u);
  for (size_t i = 0; i < g.sites.size(); ++i) EXPECT_EQ(g.Target(i), StubAt(mem, i)) << i;
  g.Run(&pad);
  ExpectRun(&pad, true);
  EXPECT_EQ(gate.Engage(Future()), PadGate::Engaged::AlreadyOn);

  // The dead-man switch: a deadline in the past lets everything through with the calls still re-pointed.
  gate.Refresh(InterruptTime() - 1);
  g.Run(&pad);
  ExpectRun(&pad, false);
  gate.Refresh(Future());
  g.Run(&pad);
  ExpectRun(&pad, true);

  const PadGate::Released r = gate.Release();
  EXPECT_TRUE(r.was_on);
  EXPECT_EQ(r.restored, 4u);
  EXPECT_EQ(r.left, 0u);
  EXPECT_FALSE(gate.engaged());
  EXPECT_EQ(g.Snapshot(), g.original);  // byte for byte
  g.Run(&pad);
  ExpectRun(&pad, false);
  EXPECT_FALSE(gate.Release().was_on);  // idempotent

  // The next open reuses the same memory.
  ASSERT_EQ(gate.Engage(Future()), PadGate::Engaged::On);
  EXPECT_EQ(gate.memory(), mem);
  g.Run(&pad);
  ExpectRun(&pad, true);
  EXPECT_EQ(gate.Release().restored, 4u);
  EXPECT_EQ(g.Snapshot(), g.original);
}

TEST(PadGate, Engage_AllOrNothing) {
  int pad = 0;
  {  // a site re-pointed elsewhere (another mod's stub)
    FakeGame g;
    const uintptr_t foreign = g.Thunk(0xE80, &FakeTrigger);
    g.Repoint(2, foreign);
    const Bytes before = g.Snapshot();
    PadGate gate;
    ASSERT_EQ(gate.Configure(g.sites, g.writers), "");
    std::string why;
    EXPECT_EQ(gate.Engage(Future(), &why), PadGate::Engaged::Foreign);
    EXPECT_NE(why, "");
    EXPECT_FALSE(gate.engaged());
    EXPECT_EQ(g.Snapshot(), before);  // no site changed
    g.Run(&pad);
    ExpectRun(&pad, false);
    EXPECT_FALSE(gate.Release().was_on);
    EXPECT_EQ(g.Snapshot(), before);
  }
  {  // a site that is no longer an E8 call
    FakeGame g;
    const uintptr_t last = g.sites.back().at;
    reinterpret_cast<uint8_t*>(last)[0] = 0xE9;
    const Bytes before = g.Snapshot();
    PadGate gate;
    ASSERT_EQ(gate.Configure(g.sites, g.writers), "");
    EXPECT_EQ(gate.Engage(Future()), PadGate::Engaged::Foreign);
    EXPECT_EQ(g.Snapshot(), before);
  }
}

TEST(PadGate, Release_LeavesForeignSiteAlone) {
  FakeGame g;
  PadGate gate;
  ASSERT_EQ(gate.Configure(g.sites, g.writers), "");
  ASSERT_EQ(gate.Engage(Future()), PadGate::Engaged::On);
  const uintptr_t foreign = g.Thunk(0xE80, &FakeTrigger);
  g.Repoint(2, foreign);  // another mod takes the trigger call after us
  const PadGate::Released r = gate.Release();
  EXPECT_TRUE(r.was_on);
  EXPECT_EQ(r.restored, 3u);
  EXPECT_EQ(r.left, 1u);
  EXPECT_EQ(g.Target(2), foreign);  // as that mod left it
  for (size_t i : {0u, 1u, 3u}) EXPECT_EQ(g.Target(i), g.writers.of(g.sites[i].kind)) << i;
}

TEST(PadGate, Engage_RecoversPreviousLoadStubs) {
  FakeGame g;
  int pad = 0;
  PadGate earlier;  // an earlier core that never released (crashed or unloaded while engaged)
  ASSERT_EQ(earlier.Configure(g.sites, g.writers), "");
  ASSERT_EQ(earlier.Engage(Future()), PadGate::Engaged::On);

  PadGate now;
  ASSERT_EQ(now.Configure(g.sites, g.writers), "");
  ASSERT_EQ(now.Engage(Future()), PadGate::Engaged::On);
  ASSERT_NE(now.memory(), earlier.memory());
  for (size_t i = 0; i < g.sites.size(); ++i) EXPECT_EQ(g.Target(i), StubAt(now.memory(), i)) << i;
  g.Run(&pad);
  ExpectRun(&pad, true);
  const PadGate::Released r = now.Release();
  EXPECT_EQ(r.restored, 4u);
  EXPECT_EQ(g.Snapshot(), g.original);  // the real writers, not the earlier stubs
  g.Run(&pad);
  ExpectRun(&pad, false);
  // The earlier gate no longer owns any site: it leaves them alone.
  const PadGate::Released e = earlier.Release();
  EXPECT_EQ(e.restored, 0u);
  EXPECT_EQ(e.left, 4u);
  EXPECT_EQ(g.Snapshot(), g.original);
}

TEST(PadGate, Engage_RefusesEarlierStubOfAnotherWriter) {
  FakeGame g;
  PadGate earlier;
  ASSERT_EQ(earlier.Configure(g.sites, g.writers), "");
  ASSERT_EQ(earlier.Engage(Future()), PadGate::Engaged::On);
  ASSERT_EQ(earlier.Release().restored, 4u);
  // The first button call now points at the earlier load's trigger stub: a magic page, but not this site's writer.
  g.Repoint(0, StubAt(earlier.memory(), 2));
  const Bytes before = g.Snapshot();
  PadGate now;
  ASSERT_EQ(now.Configure(g.sites, g.writers), "");
  EXPECT_EQ(now.Engage(Future()), PadGate::Engaged::Foreign);
  EXPECT_EQ(g.Snapshot(), before);
}

TEST(PadGate, Refuse_CacheLineStraddle) {
  FakeGame g(/*cross_cache_line=*/true);
  ASSERT_TRUE(CrossesCacheLine(g.sites[1].at + 1, 4));
  PadGate gate;
  EXPECT_NE(gate.Configure(g.sites, g.writers), "");
  EXPECT_EQ(gate.Engage(Future()), PadGate::Engaged::Unavailable);
  EXPECT_EQ(g.Snapshot(), g.original);
  // The helper refuses it on its own too.
  int32_t rel;
  std::memcpy(&rel, reinterpret_cast<const void*>(g.sites[1].at + 1), 4);
  EXPECT_FALSE(CasCode32(g.sites[1].at + 1, static_cast<uint32_t>(rel), 0));
  EXPECT_EQ(g.Snapshot(), g.original);
}

TEST(PadGate, Shutdown_ReleasesAndRefusesUntilConfigured) {
  FakeGame g;
  PadGate gate;
  EXPECT_EQ(gate.Engage(Future()), PadGate::Engaged::Unavailable);  // not configured
  ASSERT_EQ(gate.Configure(g.sites, g.writers), "");
  ASSERT_EQ(gate.Engage(Future()), PadGate::Engaged::On);
  EXPECT_NE(gate.Configure(g.sites, g.writers), "");  // refused while engaged
  EXPECT_TRUE(gate.engaged());
  const PadGate::Released r = gate.Shutdown();
  EXPECT_TRUE(r.was_on);
  EXPECT_EQ(r.restored, 4u);
  EXPECT_EQ(g.Snapshot(), g.original);
  EXPECT_EQ(gate.Engage(Future()), PadGate::Engaged::Unavailable);
  EXPECT_EQ(g.Snapshot(), g.original);
  ASSERT_EQ(gate.Configure(g.sites, g.writers), "");
  EXPECT_EQ(gate.Engage(Future()), PadGate::Engaged::On);
  EXPECT_EQ(gate.Release().restored, 4u);
}

TEST(PadGate, ReleaseDue_NoButtonHeldOrOneSecondAfterClose) {
  EXPECT_TRUE(ReleaseDue(0, 5000, 5000));       // released at once when nothing is held
  EXPECT_FALSE(ReleaseDue(0x2000, 5000, 5000));  // B (that closed the menu) still held
  EXPECT_FALSE(ReleaseDue(0x2000, 5999, 5000));
  EXPECT_TRUE(ReleaseDue(0x2000, 6000, 5000));   // 1 s after close at the latest
  EXPECT_TRUE(ReleaseDue(0, 5500, 5000));         // let go
}

// --- Fix round 1 (review I1, M2, M3) ---

TEST(PadGate, FindSites_EarlierLoadStubsCountAsTheirWriter) {
  Bytes img = SyntheticCode();
  // Two sites re-pointed at "stubs" of an earlier load (out of the region); the classifier names their writers.
  constexpr uintptr_t kStubButton = 0x900000, kStubStick = 0x900040, kOther = 0x900080;
  PutCall(img, 0x100 + 3 * 0x20, kRegionRva, kStubButton);
  PutCall(img, 0x100 + 16 * 0x20, kRegionRva, kStubStick);
  PutCall(img, 0x60, kRegionRva, kOther);  // a stub-shaped target that is not a Leonida stub
  const StubWriterFn classify = [](uintptr_t t) -> uintptr_t {
    return t == kStubButton ? kFakeWriters.button : t == kStubStick ? kFakeWriters.stick : 0;
  };
  const ScanRegion r{img, kRegionRva};
  const FoundSites f = FindSites(std::span<const ScanRegion>(&r, 1), kFakeWriters, classify);
  ASSERT_EQ(f.refused, "");
  ASSERT_EQ(f.sites.size(), 17u);
  EXPECT_EQ(f.sites[3].at, kRegionRva + 0x100 + 3 * 0x20);
  EXPECT_EQ(f.sites[3].kind, Kind::Button);
  EXPECT_EQ(f.sites[16].kind, Kind::Stick);
  EXPECT_NE(Scan(img).refused, "");  // without the classifier they are missing (13 / 2 / 0)
}

namespace {

// InstallPadGate over a 14 / 2 / 1 fake game: the "image" is the fake page (base = page, RVA = offset).
struct CoreFixture {
  FakeGame g{false, 14, 2};
  std::filesystem::path dir = std::filesystem::temp_directory_path() / "leonida-pad-gate-test";
  ScanRegion region;
  Addresses a;
  CoreFixture() {
    std::filesystem::create_directories(dir);
    std::filesystem::remove(dir / "loader.log");
    region = {std::span<const uint8_t>(g.page, 0x1000), 0};
    a.pad_button = g.writers.button - base();
    a.pad_trigger = g.writers.trigger - base();
    a.pad_stick = g.writers.stick - base();
  }
  ~CoreFixture() { StopPadGate(); }
  uintptr_t base() const { return reinterpret_cast<uintptr_t>(g.page); }
  void Install() { InstallPadGate(LogFile(dir), base(), std::span<const ScanRegion>(&region, 1), a); }
  std::string Log() const {
    std::ifstream f(dir / "loader.log");
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  }
};

}  // namespace

TEST(PadGate, InstallPadGate_CountsEarlierLoadStubs) {
  CoreFixture c;
  ASSERT_EQ(c.g.sites.size(), 17u);
  PadGate earlier;  // an earlier core kept loaded with its gate on: all 17 sites point at its stubs
  ASSERT_EQ(earlier.Configure(c.g.sites, c.g.writers), "");
  ASSERT_EQ(earlier.Engage(Future()), PadGate::Engaged::On);
  for (size_t i = 0; i < 17; ++i) ASSERT_EQ(c.g.Target(i), StubAt(earlier.memory(), i));

  c.Install();
  EXPECT_NE(c.Log().find("pad: gate ready (17 call sites"), std::string::npos) << c.Log();
  EXPECT_EQ(CoreGate().site_count(), 17u);
  std::string why;
  ASSERT_EQ(EngageCoreGate(Future(), &why), PadGate::Engaged::On) << why;
  for (size_t i = 0; i < 17; ++i) EXPECT_EQ(c.g.Target(i), StubAt(CoreGate().memory(), i)) << i;
  int pad = 0;
  c.g.Run(&pad);
  ASSERT_EQ(g_calls.size(), 17u);
  for (const Call& call : g_calls) EXPECT_EQ(call.pressed, 0u);
  const PadGate::Released r = StopPadGate();
  EXPECT_TRUE(r.was_on);
  EXPECT_EQ(r.restored, 17u);
  EXPECT_EQ(c.g.Snapshot(), c.g.original);  // the real writers
}

TEST(PadGate, InstallPadGate_ForeignAtStartScansAgainOnALaterOpen) {
  CoreFixture c;
  const uintptr_t foreign = c.g.Thunk(0xE80, &FakeButton);
  const Bytes pristine = c.g.Snapshot();  // the original code plus that mod's thunk
  c.g.Repoint(5, foreign);  // another mod's gate holds a site while the core starts
  c.Install();
  EXPECT_NE(c.Log().find("scanning again when the menu opens"), std::string::npos) << c.Log();
  EXPECT_EQ(c.Log().find("pad: gate ready"), std::string::npos);
  EXPECT_EQ(CoreGate().site_count(), 0u);

  const Bytes held = c.g.Snapshot();
  std::string why;
  EXPECT_EQ(EngageCoreGate(Future(), &why), PadGate::Engaged::Foreign);  // still held at this open
  EXPECT_NE(why.find("13 / 2 / 1"), std::string::npos) << why;
  EXPECT_EQ(c.g.Snapshot(), held);

  c.g.Repoint(5, c.g.writers.button);  // the other mod released its gate
  ASSERT_EQ(c.g.Snapshot(), pristine);
  ASSERT_EQ(EngageCoreGate(Future(), &why), PadGate::Engaged::On) << why;  // the next open
  EXPECT_NE(c.Log().find("pad: gate ready (17 call sites"), std::string::npos) << c.Log();
  for (size_t i = 0; i < 17; ++i) EXPECT_EQ(c.g.Target(i), StubAt(CoreGate().memory(), i)) << i;

  EXPECT_EQ(StopPadGate().restored, 17u);
  EXPECT_EQ(c.g.Snapshot(), pristine);
  EXPECT_EQ(EngageCoreGate(Future(), &why), PadGate::Engaged::Unavailable);  // no engage or rescan after the stop
  EXPECT_EQ(c.g.Snapshot(), pristine);
}

// Final review M1: only missing calls (no count above 14 / 2 / 1, at least one below) can be another mod's stubs, so
// only they are scanned again later; extra calls or calls spread outside one window are not.
TEST(PadGate, ConfigureFromScan_RetriesOnlyWhenCallsAreMissing) {
  struct Case {
    const char* what;
    size_t buttons, triggers, sticks;
    bool spread;  // one stick call outside the 0x1000-byte window
    bool retry;
  };
  const Case cases[] = {
      {"one button missing", 13, 2, 1, false, true},  {"the stick missing", 14, 2, 0, false, true},
      {"all missing", 0, 0, 0, false, true},          {"one trigger extra", 14, 3, 1, false, false},
      {"one button extra", 15, 2, 1, false, false},   {"one missing, one extra", 13, 3, 1, false, false},
      {"spread out", 14, 2, 0, true, false},
  };
  for (const Case& k : cases) {
    Bytes img = SyntheticCode(k.buttons, k.triggers, k.sticks);
    if (k.spread) PutCall(img, 0x100 + 0x1000, kRegionRva, kFakeWriters.stick);
    const FoundSites f = Scan(img);
    EXPECT_NE(f.refused, "") << k.what;
    EXPECT_EQ(f.missing, k.retry) << k.what;
    // The plan's base is a page of 0xCC bytes: the classifier finds no earlier-load stub there.
    std::vector<uint8_t> blank(0x20000, 0xCC);
    const ScanPlan plan{reinterpret_cast<uintptr_t>(blank.data()), {ScanRegion{img, kRegionRva}}, kFakeWriters};
    PadGate gate;
    const Configured c = ConfigureFromScan(gate, plan);
    EXPECT_NE(c.why, "") << k.what;
    EXPECT_EQ(c.retry, k.retry) << k.what;
    EXPECT_EQ(gate.site_count(), 0u) << k.what;
  }
}

TEST(PadGate, InstallPadGate_ExtraCallsAreUnavailableForTheLoadWithoutARescan) {
  CoreFixture c;
  // A 15th button call in the scanned code: not something another mod's stubs explain.
  const uintptr_t extra = c.base() + 0xD00;
  const Bytes before = c.g.Snapshot();
  c.g.page[0xD00] = 0xE8;
  const int32_t rel = static_cast<int32_t>(static_cast<int64_t>(c.g.writers.button) - static_cast<int64_t>(extra + 5));
  std::memcpy(c.g.page + 0xD01, &rel, 4);
  c.Install();
  EXPECT_NE(c.Log().find("pad: gate unavailable: the game's pad update is not as expected: 15 / 2 / 1 button / "
                         "trigger / stick calls (expected 14 / 2 / 1); the menu blocks the game's controls per frame "
                         "only"),
            std::string::npos)
      << c.Log();
  EXPECT_EQ(c.Log().find("scanning again"), std::string::npos) << c.Log();
  EXPECT_EQ(CoreGate().site_count(), 0u);

  // Even once the code is as expected again, no open scans again: the gate stays unavailable for this load.
  std::memcpy(c.g.page + 0xD00, before.data() + 0xD00, 5);
  ASSERT_EQ(c.g.Snapshot(), before);
  std::string why;
  EXPECT_EQ(EngageCoreGate(Future(), &why), PadGate::Engaged::Unavailable);
  EXPECT_EQ(EngageCoreGate(Future(), &why), PadGate::Engaged::Unavailable);
  EXPECT_EQ(CoreGate().site_count(), 0u);
  EXPECT_EQ(c.g.Snapshot(), before);
  const std::string log = c.Log();
  EXPECT_EQ(log.find("pad: gate ready"), std::string::npos) << log;
  const size_t first = log.find("pad: gate unavailable");
  ASSERT_NE(first, std::string::npos);
  EXPECT_EQ(log.find("pad: gate unavailable", first + 1), std::string::npos) << "logged once: " << log;
}

TEST(PadGate, Engage_UnreadableSiteIsFailedNotForeign) {
  // Two pages reserved, only the first committed: a "site" in the second cannot be read.
  auto* mem = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x2000, MEM_RESERVE, PAGE_NOACCESS));
  ASSERT_NE(mem, nullptr);
  ASSERT_NE(VirtualAlloc(mem, 0x1000, MEM_COMMIT, PAGE_EXECUTE_READWRITE), nullptr);
  const uintptr_t writer = reinterpret_cast<uintptr_t>(mem + 0x100);
  PadGate gate;
  ASSERT_EQ(gate.Configure({{reinterpret_cast<uintptr_t>(mem + 0x1010), Kind::Button}}, Writers{writer, writer, writer}),
            "");
  std::string why;
  EXPECT_EQ(gate.Engage(Future(), &why), PadGate::Engaged::Failed);
  EXPECT_NE(why.find("cannot read"), std::string::npos) << why;
  EXPECT_FALSE(gate.engaged());
  VirtualFree(mem, 0, MEM_RELEASE);
}

// --- the driver's decisions (GateDriver) ---

namespace {
using Act = GateDriver::Act;
constexpr uint16_t kB = 0x2000;
}  // namespace

TEST(PadGateDriver, RefusalIsTriedOncePerOpen) {
  GateDriver d;
  EXPECT_EQ(d.Step(0, true, true, 0, false), Act::Engage);
  d.Engaged(PadGate::Engaged::Foreign);
  for (uint64_t t = 16; t < 2000; t += 16) ASSERT_EQ(d.Step(t, true, true, 0, false), Act::None) << t;
  EXPECT_EQ(d.Step(2000, true, false, 0, false), Act::None);  // hidden is not closed: still refused
  EXPECT_EQ(d.Step(2016, true, true, 0, false), Act::None);
  EXPECT_EQ(d.Step(2032, false, false, 0, false), Act::None);  // closed
  EXPECT_EQ(d.Step(2048, true, true, 0, false), Act::Engage);  // the next open tries again
  d.Engaged(PadGate::Engaged::On);
  EXPECT_EQ(d.Step(2064, true, true, 0, true), Act::Refresh);
}

TEST(PadGateDriver, ReleaseOnceNoButtonIsHeldAfterClose) {
  GateDriver d;
  EXPECT_EQ(d.Step(0, true, true, 0, false), Act::Engage);
  d.Engaged(PadGate::Engaged::On);
  EXPECT_EQ(d.Step(16, true, true, kB, true), Act::Refresh);
  EXPECT_EQ(d.Step(32, false, false, 0, true), Act::Release);  // closed, nothing held: at once
  EXPECT_EQ(d.Step(48, false, false, 0, false), Act::None);
}

TEST(PadGateDriver, HeldButtonReleasesOneSecondAfterClose) {
  GateDriver d;
  d.Step(0, true, true, 0, false);
  d.Engaged(PadGate::Engaged::On);
  EXPECT_EQ(d.Step(1000, false, false, kB, true), Act::None);  // the button that closed it is still down
  EXPECT_EQ(d.Step(1500, false, false, kB, true), Act::None);
  EXPECT_EQ(d.Step(1999, false, false, kB, true), Act::None);
  EXPECT_EQ(d.Step(2000, false, false, kB, true), Act::Release);
}

TEST(PadGateDriver, ReopenWhileClosingKeepsTheGateAndRestartsTheClock) {
  GateDriver d;
  d.Step(0, true, true, 0, false);
  d.Engaged(PadGate::Engaged::On);
  EXPECT_EQ(d.Step(100, false, false, kB, true), Act::None);  // closing
  EXPECT_EQ(d.Step(600, true, true, kB, true), Act::Refresh);  // reopened before the release: stays on
  EXPECT_EQ(d.Step(800, false, false, kB, true), Act::None);   // closed again at 800
  EXPECT_EQ(d.Step(1500, false, false, kB, true), Act::None);  // 1 s counts from 800, not from 100
  EXPECT_EQ(d.Step(1800, false, false, kB, true), Act::Release);
}

TEST(PadGateDriver, HiddenThenVisibleReleasesThenEngagesAgain) {
  GateDriver d;
  d.Step(0, true, true, 0, false);
  d.Engaged(PadGate::Engaged::On);
  EXPECT_EQ(d.Step(16, true, false, 0, true), Act::Release);  // open but off screen (cutscene): the game gets the pad
  EXPECT_EQ(d.Step(32, true, false, 0, false), Act::None);
  EXPECT_EQ(d.Step(48, true, true, 0, false), Act::Engage);  // back on screen, not refused
}
