// SPDX-License-Identifier: GPL-3.0-or-later
// First-bytes detection, and the call-site hook chained with a Worldsmith-style entry patch on the
// same function (a fake PLAYER_PED_ID handler built in an executable page), in both load orders.
#include <gtest/gtest.h>
#include <windows.h>

#include <MinHook.h>

#include <atomic>
#include <cstring>
#include <string>
#include <vector>

#include "callsite_hook.h"
#include "code_patch.h"
#include "native_queue.h"
#include "natives.h"
#include "patch_bytes.h"
#include "script_gate.h"

using namespace leonida;

// --- ClassifyEntry on synthetic prologues ---

TEST(PatchBytes, OriginalPrologueIsUnpatched) {
  const uint8_t b[16] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78, 0x37};
  const EntryInfo e = ClassifyEntry(b, 0x140000000);
  EXPECT_EQ(e.kind, EntryKind::Unpatched);
  EXPECT_FALSE(e.patched());
  EXPECT_FALSE(e.target);
}

TEST(PatchBytes, JmpRel32IsPatched) {
  // Worldsmith's vmhook: E9 rel32, 2 NOPs, original 8th byte.
  const uint8_t b[16] = {0xE9, 0xFB, 0xFF, 0xFF, 0x7F, 0x90, 0x90, 0x83};
  const EntryInfo e = ClassifyEntry(b, 0x1000);
  EXPECT_EQ(e.kind, EntryKind::JmpRel32);
  EXPECT_TRUE(e.patched());
  EXPECT_EQ(*e.target, 0x1000u + 5 + 0x7FFFFFFBu);
  const uint8_t back[16] = {0xE9, 0xF0, 0xFF, 0xFF, 0xFF};
  EXPECT_EQ(*ClassifyEntry(back, 0x1000).target, 0x1000u + 5 - 0x10);
}

TEST(PatchBytes, CallRel32IsRecognisedButNotAnEntryPatch) {
  const uint8_t b[16] = {0xE8, 0x10, 0x00, 0x00, 0x00};
  const EntryInfo e = ClassifyEntry(b, 0x2000);
  EXPECT_EQ(e.kind, EntryKind::CallRel32);
  EXPECT_FALSE(e.patched());
  EXPECT_EQ(*e.target, 0x2015u);
}

TEST(PatchBytes, ShortJmpAndAbsoluteForms) {
  const uint8_t rel8[16] = {0xEB, 0xFE};
  EXPECT_EQ(ClassifyEntry(rel8, 0x3000).kind, EntryKind::JmpRel8);
  EXPECT_EQ(*ClassifyEntry(rel8, 0x3000).target, 0x3000u);

  uint8_t abs[16] = {0xFF, 0x25, 0, 0, 0, 0};
  const uint64_t to = 0x7FF612345678;
  std::memcpy(abs + 6, &to, 8);
  EXPECT_EQ(ClassifyEntry(abs, 0x4000).kind, EntryKind::JmpAbsRip);
  EXPECT_EQ(*ClassifyEntry(abs, 0x4000).target, to);

  uint8_t mov[16] = {0x48, 0xB8};
  std::memcpy(mov + 2, &to, 8);
  mov[10] = 0xFF;
  mov[11] = 0xE0;
  EXPECT_EQ(ClassifyEntry(mov, 0x4000).kind, EntryKind::MovRaxJmp);
  EXPECT_EQ(*ClassifyEntry(mov, 0x4000).target, to);
  mov[11] = 0xD0;  // mov rax, imm64; call rax: not a jump
  EXPECT_EQ(ClassifyEntry(mov, 0x4000).kind, EntryKind::Unpatched);
}

TEST(PatchBytes, TooFewBytesIsUnpatched) {
  const uint8_t b[3] = {0xE9, 0x00, 0x00};
  EXPECT_EQ(ClassifyEntry(b, 0).kind, EntryKind::Unpatched);
  EXPECT_EQ(ClassifyEntry({}, 0).kind, EntryKind::Unpatched);
}

// --- In-process chaining ---

namespace {
std::vector<std::string> g_order;
void* g_lock_arg = nullptr;
using LockFn = void (*)(void*);
LockFn g_prev1 = nullptr;
LockFn g_prev2 = nullptr;
using HandlerFn = void (*)(void*);
HandlerFn g_mh_orig = nullptr;

void FakeLockEnter(void* lock) {
  g_order.push_back("lock");
  g_lock_arg = lock;
}
void FakeWsTick() { g_order.push_back("ws"); }
void LeonidaDetour(void* lock) {
  g_prev1(lock);  // the lock enter first, then Leonida's own work
  g_order.push_back("leonida");
}
void SecondDetour(void* lock) {
  g_prev2(lock);
  g_order.push_back("second");
}
void MhDetour(void* ctx) {
  g_order.push_back("minhook");
  g_mh_orig(ctx);
}

constexpr uint8_t kPrologue[8] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83};

void Put(uint8_t* p, std::initializer_list<uint8_t> b) { std::memcpy(p, b.begin(), b.size()); }
void Put64(uint8_t* p, uint64_t v) { std::memcpy(p, &v, 8); }

// A fake PLAYER_PED_ID handler with the real layout up to the lock call at +0x1a, plus a fake lock
// helper and a Worldsmith-shaped entry trampoline, in one RWX page.
struct FakeGame {
  uint8_t* page = nullptr;
  FakeGame() {
    page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    std::memset(page, 0xCC, 0x1000);
    uint8_t* h = page;
    Put(h, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30});  // push rsi; push rdi; push rbx; sub rsp,0x30
    Put(h + 0x07, {0x83, 0x79, 0x10, 0x00});              // cmp dword [rcx+0x10],0
    Put(h + 0x0b, {0x48, 0x89, 0xCE, 0x90, 0x90});        // mov rsi,rcx; (js replaced by nops)
    Put(h + 0x10, {0x48, 0x8D, 0x3D, 0, 0, 0, 0});        // lea rdi,[rip]  (the "lock")
    Put(h + 0x17, {0x48, 0x89, 0xF9});                    // mov rcx,rdi
    const int32_t rel = 0x200 - (0x1a + 5);
    h[0x1a] = 0xE8;                                       // call lock_thunk
    std::memcpy(h + 0x1b, &rel, 4);
    Put(h + 0x1f, {0x48, 0x8B, 0x46, 0x08});                    // mov rax,[rsi+8]  (ctx->ret)
    Put(h + 0x23, {0x48, 0xC7, 0x00, 0x77, 0x00, 0x00, 0x00});  // mov qword [rax], 0x77
    Put(h + 0x2a, {0x48, 0x83, 0xC4, 0x30, 0x5B, 0x5F, 0x5E, 0xC3});  // add rsp,0x30; pop x3; ret
    // lock thunk: jmp [rip] -> FakeLockEnter
    Put(page + 0x200, {0xFF, 0x25, 0, 0, 0, 0});
    Put64(page + 0x206, reinterpret_cast<uint64_t>(&FakeLockEnter));
    // Worldsmith-shaped trampoline: save rcx, call the tick, replay the 7-byte prologue, jump back.
    uint8_t* t = page + 0x300;
    Put(t, {0x51, 0x48, 0x83, 0xEC, 0x20, 0x48, 0xB8});  // push rcx; sub rsp,0x20; mov rax, imm64
    Put64(t + 7, reinterpret_cast<uint64_t>(&FakeWsTick));
    Put(t + 15, {0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20, 0x59});  // call rax; add rsp,0x20; pop rcx
    Put(t + 22, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30});  // replayed prologue
    Put(t + 29, {0xFF, 0x25, 0, 0, 0, 0});
    Put64(t + 35, reinterpret_cast<uint64_t>(h + 7));
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
  }
  ~FakeGame() { VirtualFree(page, 0, MEM_RELEASE); }
  uintptr_t site() const { return reinterpret_cast<uintptr_t>(page + 0x1a); }

  // Worldsmith's vmhook::patch: refuse unless the 8 entry bytes are the expected prologue, then one
  // atomic 8-byte store of E9 rel32 + 2 NOPs + the original 8th byte.
  bool WsPatch() {
    if (std::memcmp(page, kPrologue, 8) != 0) return false;
    uint8_t b[8];
    std::memcpy(b, kPrologue, 8);
    const int32_t rel = 0x300 - 5;
    b[0] = 0xE9;
    std::memcpy(b + 1, &rel, 4);
    b[5] = b[6] = 0x90;
    uint64_t v;
    std::memcpy(&v, b, 8);
    reinterpret_cast<std::atomic<uint64_t>*>(page)->store(v);
    return true;
  }
  void WsRemove() {
    uint64_t v;
    std::memcpy(&v, kPrologue, 8);
    reinterpret_cast<std::atomic<uint64_t>*>(page)->store(v);
  }
  void Call() {
    uint64_t args[4] = {}, ret[4] = {};
    NativeCtx ctx{args, ret, 0, 4};
    g_order.clear();
    reinterpret_cast<HandlerFn>(page)(&ctx);
    EXPECT_EQ(ret[0], 0x77u);
  }
};
}  // namespace

TEST(CallSiteHook, LeonidaFirstThenWorldsmith_BothRun) {
  FakeGame g;
  CallSiteHook hook;
  std::string err;
  ASSERT_TRUE(hook.Install(g.site(), reinterpret_cast<const void*>(&LeonidaDetour), &err)) << err;
  EXPECT_EQ(hook.previous(), reinterpret_cast<uintptr_t>(g.page + 0x200));
  g_prev1 = reinterpret_cast<LockFn>(hook.previous());
  EXPECT_EQ(std::memcmp(g.page, kPrologue, 8), 0);  // entry untouched ...
  ASSERT_TRUE(g.WsPatch());                          // ... so Worldsmith's expected-bytes check passes
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"ws", "lock", "leonida"}));
  EXPECT_EQ(g_lock_arg, g.page + 0x17);  // rcx reached the real callee intact
  EXPECT_EQ(hook.Remove(), CallSiteHook::Removed::Restored);
  EXPECT_EQ(hook.Remove(), CallSiteHook::Removed::NotInstalled);  // idempotent
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"ws", "lock"}));
  g.WsRemove();
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"lock"}));
}

TEST(CallSiteHook, WorldsmithFirstThenLeonida_BothRun_AnyRemovalOrder) {
  FakeGame g;
  ASSERT_TRUE(g.WsPatch());
  EXPECT_TRUE(ClassifyEntry({g.page, 16}, reinterpret_cast<uintptr_t>(g.page)).patched());  // detected
  CallSiteHook hook;
  std::string err;
  ASSERT_TRUE(hook.Install(g.site(), reinterpret_cast<const void*>(&LeonidaDetour), &err)) << err;
  g_prev1 = reinterpret_cast<LockFn>(hook.previous());
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"ws", "lock", "leonida"}));
  g.WsRemove();  // Worldsmith unloads first: it restores only its own 8 bytes
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"lock", "leonida"}));
  EXPECT_EQ(hook.Remove(), CallSiteHook::Removed::Restored);
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"lock"}));
}

TEST(CallSiteHook, LaterHookOnSameSiteChainsAndEarlierCanStillLeave) {
  // E.g. a leaked earlier Leonida core still owns the site when a new one starts.
  FakeGame g;
  CallSiteHook first, second;
  std::string err;
  ASSERT_TRUE(first.Install(g.site(), reinterpret_cast<const void*>(&LeonidaDetour), &err)) << err;
  g_prev1 = reinterpret_cast<LockFn>(first.previous());
  ASSERT_TRUE(second.Install(g.site(), reinterpret_cast<const void*>(&SecondDetour), &err)) << err;
  EXPECT_EQ(second.previous(), first.stub());
  g_prev2 = reinterpret_cast<LockFn>(second.previous());
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"lock", "leonida", "second"}));
  // The first one leaves while chained under the second: its stub becomes a pass-through.
  EXPECT_EQ(first.Remove(), CallSiteHook::Removed::LeftChained);
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"lock", "second"}));
  EXPECT_EQ(second.Remove(), CallSiteHook::Removed::Restored);
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"lock"}));  // through first's pass-through stub
}

TEST(CallSiteHook, RefusesNonCallSite) {
  FakeGame g;
  CallSiteHook hook;
  std::string err;
  EXPECT_FALSE(hook.Install(reinterpret_cast<uintptr_t>(g.page), reinterpret_cast<const void*>(&LeonidaDetour), &err));
  EXPECT_FALSE(err.empty());
  EXPECT_FALSE(hook.installed());
  EXPECT_EQ(hook.Remove(), CallSiteHook::Removed::NotInstalled);
}

// --- 16-byte code CAS and call sites whose rel32 needs a 16-aligned block ---

TEST(Rel32Block, PicksQwordThen16Block) {
  constexpr auto c1 = Rel32Block(0x336879);
  static_assert(c1.has_value() && c1->at == 0x336878 && c1->size == 8);
  const auto c2 = Rel32Block(0x9d9d15);
  ASSERT_TRUE(c2.has_value());
  EXPECT_EQ(c2->at, 0x9d9d10u);
  EXPECT_EQ(c2->size, 16u);
  const auto c3 = Rel32Block(0x22a2374);
  ASSERT_TRUE(c3.has_value());
  EXPECT_EQ(c3->at, 0x22a2370u);
  EXPECT_EQ(c3->size, 16u);
  EXPECT_FALSE(Rel32Block(0x100D).has_value());  // its rel32 crosses 0x1010
}

TEST(CasCode128, SwapsOnlyOnMatchAndRefusesMisaligned) {
  auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READ));
  ASSERT_NE(page, nullptr);
  const uintptr_t at = reinterpret_cast<uintptr_t>(page);
  const Code128 zero{};
  const Code128 a{0x1122334455667788ull, 0x99AABBCCDDEEFF00ull};
  const Code128 b{0x0102030405060708ull, 0x090A0B0C0D0E0F10ull};
  EXPECT_TRUE(CasCode128(at, zero, a));  // match: swaps
  Code128 now;
  std::memcpy(&now, page, 16);
  EXPECT_EQ(now.lo, a.lo);
  EXPECT_EQ(now.hi, a.hi);
  EXPECT_FALSE(CasCode128(at, b, zero));  // mismatch: untouched
  std::memcpy(&now, page, 16);
  EXPECT_EQ(now.lo, a.lo);
  EXPECT_EQ(now.hi, a.hi);
  EXPECT_FALSE(CasCode128(at + 8, Code128{a.hi, 0}, b));  // not 16-aligned
  std::memcpy(&now, page, 16);
  EXPECT_EQ(now.lo, a.lo);
  EXPECT_EQ(now.hi, a.hi);
  MEMORY_BASIC_INFORMATION mbi{};
  ASSERT_NE(VirtualQuery(page, &mbi, sizeof mbi), 0u);
  EXPECT_EQ(mbi.Protect, static_cast<DWORD>(PAGE_EXECUTE_READ));  // the protection is restored
  VirtualFree(page, 0, MEM_RELEASE);
}

namespace {
using VoidFn = void (*)();
VoidFn g_c3_prev1 = nullptr;
VoidFn g_c3_prev2 = nullptr;
void C3Callee() { g_order.push_back("callee"); }
void C3Detour() {
  g_order.push_back("detour");
  g_c3_prev1();
}
void C3SecondDetour() {
  g_order.push_back("second");
  g_c3_prev2();
}

// A C3-shaped caller `sub rsp,0x28; call callee; mov al,1; add rsp,0x28; ret` (16 bytes) at a 16-aligned
// offset, so its rel32 (caller+5..+8) crosses the 8-byte boundary at caller+8 but stays in one 16-byte block.
// The callee is a `jmp [rip]` thunk to C3Callee.
struct FakeC3 {
  uint8_t* page = nullptr;
  uint8_t* caller = nullptr;
  explicit FakeC3(size_t caller_offset = 0x100) {
    page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    std::memset(page, 0xCC, 0x1000);
    caller = page + caller_offset;
    uint8_t* e8 = caller + 4;
    Put(caller, {0x48, 0x83, 0xEC, 0x28});  // sub rsp,0x28
    e8[0] = 0xE8;
    const int32_t rel = static_cast<int32_t>((page + 0x200) - (e8 + 5));
    std::memcpy(e8 + 1, &rel, 4);
    Put(e8 + 5, {0xB0, 0x01, 0x48, 0x83, 0xC4, 0x28, 0xC3});  // mov al,1; add rsp,0x28; ret
    Put(page + 0x200, {0xFF, 0x25, 0, 0, 0, 0});
    Put64(page + 0x206, reinterpret_cast<uint64_t>(&C3Callee));
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
  }
  ~FakeC3() { VirtualFree(page, 0, MEM_RELEASE); }
  FakeC3(const FakeC3&) = delete;
  FakeC3& operator=(const FakeC3&) = delete;
  uintptr_t site() const { return reinterpret_cast<uintptr_t>(caller + 4); }
  void Call() {
    g_order.clear();
    EXPECT_TRUE(reinterpret_cast<bool (*)()>(caller)());
  }
};
}  // namespace

TEST(CallSiteHook, InstallsAndRestoresARel32Straddling8InOne16Block) {
  FakeC3 g;
  ASSERT_EQ(reinterpret_cast<uintptr_t>(g.caller) % 16, 0u);
  uint8_t before[16];
  std::memcpy(before, g.caller, 16);
  CallSiteHook hook;
  std::string err;
  ASSERT_TRUE(hook.Install(g.site(), reinterpret_cast<const void*>(&C3Detour), &err)) << err;
  EXPECT_EQ(hook.previous(), reinterpret_cast<uintptr_t>(g.page + 0x200));
  g_c3_prev1 = reinterpret_cast<VoidFn>(hook.previous());
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"detour", "callee"}));
  EXPECT_EQ(hook.Remove(), CallSiteHook::Removed::Restored);
  EXPECT_EQ(std::memcmp(g.caller, before, 16), 0);
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"callee"}));
}

TEST(CallSiteHook, RefusesRel32Crossing16Block) {
  // The E8 at offset 0xD of a 16-aligned block: its rel32 (0xE..0x11) crosses into the next block.
  FakeC3 g(0x100 + 0xD - 4);
  ASSERT_EQ(g.site() % 16, 0xDu);
  uint8_t before[32];
  std::memcpy(before, g.caller, sizeof before);
  CallSiteHook hook;
  std::string err;
  EXPECT_FALSE(hook.Install(g.site(), reinterpret_cast<const void*>(&C3Detour), &err));
  EXPECT_NE(err.find("16-byte block"), std::string::npos) << err;
  EXPECT_FALSE(hook.installed());
  EXPECT_EQ(std::memcmp(g.caller, before, sizeof before), 0);
}

TEST(CallSiteHook, LeftChainedOn16BlockWhenTheBlockChanged) {
  FakeC3 g;
  CallSiteHook first, second;
  std::string err;
  ASSERT_TRUE(first.Install(g.site(), reinterpret_cast<const void*>(&C3Detour), &err)) << err;
  g_c3_prev1 = reinterpret_cast<VoidFn>(first.previous());
  ASSERT_TRUE(second.Install(g.site(), reinterpret_cast<const void*>(&C3SecondDetour), &err)) << err;
  EXPECT_EQ(second.previous(), first.stub());
  g_c3_prev2 = reinterpret_cast<VoidFn>(second.previous());
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"second", "detour", "callee"}));
  EXPECT_EQ(first.Remove(), CallSiteHook::Removed::LeftChained);
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"second", "callee"}));  // first's stub is a pass-through
  EXPECT_EQ(second.Remove(), CallSiteHook::Removed::Restored);
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"callee"}));
}

// The production detour (gate::Detour) on the fake handler: the tick runs BEFORE the lock enter,
// and a job that calls the hooked native itself does not recurse into the tick, and gets its value.
namespace {
int g_ticks = 0;
uint64_t g_job_result = 0;
void TestTick() noexcept {
  ++g_ticks;
  g_order.push_back("tick");
  Pump();
}
}  // namespace

TEST(ScriptGate, PumpRunsBeforeLockAndJobCallingHookedNativeDoesNotRecurse) {
  FakeGame g;
  ASSERT_TRUE(g.WsPatch());  // with Worldsmith's entry hook in place too
  CallSiteHook hook;
  std::string err;
  gate::SetTick(&TestTick);
  gate::SetOpen(true);
  ASSERT_TRUE(hook.Install(g.site(), reinterpret_cast<const void*>(&gate::Detour), &err, &gate::previous)) << err;
  SetNativeTable({{kPlayerPedId, reinterpret_cast<NativeHandler>(g.page)}});
  g_ticks = 0;
  g_job_result = 0;
  bool pumping_in_job = false;
  Enqueue([&] {
    pumping_in_job = gate::Pumping();
    g_job_result = Invoke<uint64_t>(kPlayerPedId);  // re-enters the hooked call site
  });
  g.Call();  // "the game" calls PLAYER_PED_ID
  EXPECT_EQ(g_ticks, 1);  // the inner pass skipped the tick
  EXPECT_TRUE(pumping_in_job);
  EXPECT_EQ(g_job_result, 0x77u);  // the native still returned its value
  // outer: ws, tick (-> job: ws, lock of the inner call), then the outer lock
  EXPECT_EQ(g_order, (std::vector<std::string>{"ws", "tick", "ws", "lock", "lock"}));
  EXPECT_FALSE(gate::Pumping());
  g.Call();  // the next frame: tick again, empty queue
  EXPECT_EQ(g_order, (std::vector<std::string>{"ws", "tick", "lock"}));
  gate::SetOpen(false);
  g.Call();
  EXPECT_EQ(g_order, (std::vector<std::string>{"ws", "lock"}));
  EXPECT_EQ(hook.Remove(), CallSiteHook::Removed::Restored);
  EXPECT_EQ(gate::InFlight(), 0);
  ClearNativeTable();
  gate::SetTick(nullptr);
}

// Why Leonida does not hook the entry with MinHook (ruling 2): MinHook chains fine over a jmp
// another mod already put there, but when Leonida goes first it rewrites the entry bytes, and
// Worldsmith (which checks the 8 entry bytes before patching) then refuses to hook.
TEST(MinHookEntry, ChainsOverPrePatchedJmpButBlocksALaterWorldsmith) {
  const MH_STATUS init = MH_Initialize();
  ASSERT_TRUE(init == MH_OK || init == MH_ERROR_ALREADY_INITIALIZED);
  {
    FakeGame g;
    ASSERT_TRUE(g.WsPatch());
    ASSERT_EQ(MH_CreateHook(g.page, reinterpret_cast<LPVOID>(&MhDetour), reinterpret_cast<LPVOID*>(&g_mh_orig)), MH_OK);
    ASSERT_EQ(MH_EnableHook(g.page), MH_OK);
    g.Call();
    EXPECT_EQ(g_order, (std::vector<std::string>{"minhook", "ws", "lock"}));  // chained
    ASSERT_EQ(MH_RemoveHook(g.page), MH_OK);
    g.Call();
    EXPECT_EQ(g_order, (std::vector<std::string>{"ws", "lock"}));
  }
  {
    FakeGame g;
    ASSERT_EQ(MH_CreateHook(g.page, reinterpret_cast<LPVOID>(&MhDetour), reinterpret_cast<LPVOID*>(&g_mh_orig)), MH_OK);
    ASSERT_EQ(MH_EnableHook(g.page), MH_OK);
    EXPECT_FALSE(g.WsPatch());  // Worldsmith would log "unexpected bytes; not hooking"
    ASSERT_EQ(MH_RemoveHook(g.page), MH_OK);
  }
  if (init == MH_OK) MH_Uninitialize();
}
