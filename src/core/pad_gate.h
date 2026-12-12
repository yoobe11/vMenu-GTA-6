// SPDX-License-Identifier: GPL-3.0-or-later
// Layer 2 of the pad input gate (docs/worldsmith-architecture.md §5, "Pad input gate"; worldsmith by worldsmithh,
// GPL-3.0-or-later). While the menu is open the game's pad-state update still writes the controller into the game's
// pad: 17 `call rel32` sites in one function call three writers (14 button, 2 trigger, 1 left stick). The gate
// re-points those calls at small stubs that zero the value argument while a deadline (KUSER_SHARED_DATA interrupt
// time) is in the future, then jump on to the real writer. The deadline is the dead-man switch: the core pushes it
// 3 s ahead every frame while the menu is on screen, so if the core stalls or dies the game gets the pad back within
// 3 s with the calls still re-pointed. Release puts every call back that still points at our stub.
//
// This is the one sanctioned exception to "no game-code patching beyond the PLAYER_PED_ID call-site swap" (Task 1c).
// Safety: the sites are found by scan (no addresses in the source), each is checked to be `E8` + its writer (or a
// stub of an earlier Leonida load) before anything is written, all-or-nothing; every rel32 is swapped with one
// `lock cmpxchg` inside one cache line; the gate memory is never freed (a game thread may be inside a stub).
#pragma once
#include <cstdint>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "addresses.h"
#include "log.h"
#include "resolver.h"

namespace leonida::pad_gate {

// The writer a site calls, which decides the register(s) its stub zeroes. Measured on build 1.0.2.1 (the darner
// image of tests/resolver_test.cpp), matching Worldsmith:
//   Button  (pad*, edx index, r8d pressed): the call sites load r8d with `and r8d, mask`; the writer starts
//           `mov eax,1; shlx eax,eax,edx; test r8d,r8d; je ...` -> zero r8d.
//   Trigger (pad*, edx index, xmm2 value, xmm3, [rsp+0x20]): the sites load xmm2 from xmm6 / xmm7; the writer
//           starts `push rsi; push rdi; sub rsp,0x28; vmovaps xmm0,xmm2` (xmm2 is the value it passes on) -> zero xmm2.
//   Stick   (pad*, xmm1 x, xmm2 y): the site loads xmm1 / xmm2 from the pad block; the writer keeps them with
//           `vmovaps xmm7,xmm1` ... `vmovaps xmm6,xmm2` -> zero xmm1 and xmm2.
enum class Kind : uint8_t { Button, Trigger, Stick };

struct Site {
  uintptr_t at = 0;  // the E8 byte
  Kind kind = Kind::Button;
};

struct Writers {
  uintptr_t button = 0, trigger = 0, stick = 0;
  uintptr_t of(Kind k) const { return k == Kind::Button ? button : k == Kind::Trigger ? trigger : stick; }
};

constexpr size_t kButtonSites = 14, kTriggerSites = 2, kStickSites = 1;
constexpr uintptr_t kSiteWindow = 0x1000;  // all sites lie in one window of this many bytes

struct FoundSites {
  std::vector<Site> sites;  // ascending; empty when refused
  std::string refused;      // why, or empty
  // Refused only because calls are missing: no count above 14 / 2 / 1 and at least one below. Only then can another
  // mod's gate explain it (its stubs stand in for the missing calls), so only then is a later scan worth it.
  bool missing = false;
};
// For a call target that is a stub of an earlier Leonida load's gate, the writer that stub leads to; else 0. Target
// and writer are in the same address space as FindSites' `writers`.
using StubWriterFn = std::function<uintptr_t(uintptr_t target)>;
// Pure (apart from `stub_writer`). Every `E8 rel32` in the regions (bytes + RVA) whose target is one of the writers
// (RVAs), or, through `stub_writer`, an earlier load's stub for one of them (that load crashed or was kept loaded with
// its gate on). Accepted only if there are exactly 14 / 2 / 1 of them and all lie within one kSiteWindow-byte window;
// the sites are RVAs.
FoundSites FindSites(std::span<const ScanRegion> regions, const Writers& writers, const StubWriterFn& stub_writer = {});

// The writer recorded for `target` (absolute) if it is stub i of a Leonida gate page (magic header, i < count), else
// 0. Fault-safe (ReadProcessMemory). Cheap for most targets: only a 64-aligned target past the header is read.
uintptr_t LeonidaStubWriter(uintptr_t target);

// The KUSER_SHARED_DATA interrupt time (100 ns units since boot) at 0x7FFE0008, the clock the stubs read.
uint64_t InterruptTime();
constexpr uint64_t kHold = 3ull * 10'000'000;  // the deadline is pushed this far ahead (3 s)
constexpr uint64_t kReleaseAfterMs = 1000;

// Pure. The menu stopped being on screen at `closed_at_ms` with the gate on: release once no XInput button is held
// (so the button that closed the menu does not reach the game), or kReleaseAfterMs after close at the latest.
bool ReleaseDue(uint16_t held_buttons, uint64_t now_ms, uint64_t closed_at_ms);

// Gate memory: kGateBytes from AllocNear. The first page holds code (RX once written): the magic, the stub count,
// one original-writer address per stub, then one stub per site. The second page (RW) holds the 8-aligned deadline,
// stored every frame without a VirtualProtect; the stubs read it RIP-relatively (it is 4 KiB away).
inline constexpr char kMagic[8] = {'L', 'E', 'O', 'P', 'A', 'D', 'G', '1'};
constexpr size_t kMaxStubs = 32;
constexpr uintptr_t kCountAt = 0x08, kWritersAt = 0x10, kStubsAt = 0x200, kStubSize = 0x40;
constexpr uintptr_t kDeadlineAt = 0x1000, kGateBytes = 0x2000;
static_assert(kWritersAt + kMaxStubs * 8 <= kStubsAt && kStubsAt + kMaxStubs * kStubSize <= kDeadlineAt);

inline uintptr_t StubAt(uintptr_t code, size_t i) { return code + kStubsAt + i * kStubSize; }
// Writes the header and the stubs (stub i zeroes for kinds[i] and jumps to writers[i]) into the writable first page
// at `code`; the deadline is read from code + kDeadlineAt. False if the counts are wrong.
bool WriteGateCode(uintptr_t code, std::span<const Kind> kinds, std::span<const uintptr_t> writers);

class PadGate {
 public:
  PadGate() = default;
  PadGate(const PadGate&) = delete;
  PadGate& operator=(const PadGate&) = delete;

  // Absolute addresses. Checks what can be checked without touching the code (count, every rel32 inside one cache
  // line, every writer within rel32 reach of its site). "" when usable, else why (and the gate stays unusable).
  // Refused while engaged.
  std::string Configure(std::vector<Site> sites, const Writers& writers);

  enum class Engaged {
    On,           // every site now calls its stub
    AlreadyOn,    // the deadline was refreshed
    Foreign,      // a site is not E8 + its writer or an earlier Leonida stub (another mod), or changed while
                  // patching: nothing is patched
    Failed,       // a call site could not be read, or no gate memory near the game's code: nothing is patched
    Unavailable,  // not configured, or shut down
  };
  // All-or-nothing. Allocates and writes the gate memory on the first call and reuses it afterwards. `why` gets
  // details for Foreign / Failed.
  Engaged Engage(uint64_t deadline, std::string* why = nullptr);
  // Pushes the deadline (no effect unless engaged).
  void Refresh(uint64_t deadline);

  struct Released {
    bool was_on = false;
    size_t restored = 0;  // sites put back to their writer
    size_t left = 0;      // sites someone else re-pointed after us, left as they are
  };
  // Deadline 0 first, then each site back to its writer if it still points at our stub.
  Released Release();
  // Release, and refuse to engage until the next Configure (CoreStop).
  Released Shutdown();

  bool engaged() const;
  size_t site_count() const;
  uintptr_t memory() const;  // the gate's code page, 0 before the first engage

 private:
  Released ReleaseLocked();

  mutable std::mutex m_;
  std::vector<Site> sites_;
  Writers writers_;
  bool stopped_ = false;
  bool engaged_ = false;
  uintptr_t page_ = 0;               // never freed
  std::vector<uintptr_t> page_for_;  // the writer each stub of page_ jumps to
  std::vector<Kind> page_kinds_;
};

// What a scan needs, kept so it can be repeated: the game's executable regions (valid while the image is mapped), its
// base and the writers' RVAs.
struct ScanPlan {
  uintptr_t base = 0;
  std::vector<ScanRegion> regions;
  Writers writers;  // RVAs
};
struct Configured {
  std::string why;     // "" when the gate is configured
  bool retry = false;  // calls were missing (FoundSites::missing; another mod may hold them): scan again later
  uintptr_t first = 0, last = 0;  // RVAs of the first and last site, when configured
};
// Scans the plan's regions (earlier-load stubs count as their writer's sites) and configures `gate` with the absolute
// sites. Reads game memory; the scan runs over every executable byte, so never call it every frame.
Configured ConfigureFromScan(PadGate& gate, const ScanPlan& plan);

// The core's gate (one per core load).
PadGate& CoreGate();

// CoreStart: scans the game's executable regions and configures CoreGate. Logs once why the gate is unavailable (a
// writer did not resolve, a site cannot be patched safely, or the scan found extra calls or calls spread outside one
// window); the menu then relies on layer 1 only, and nothing is scanned again in this load. If the scan was refused
// only because calls were missing (FoundSites::missing, e.g. Worldsmith's gate held the sites at start) the plan is
// kept and EngageCoreGate scans again.
void InstallPadGate(const LogFile& log, uintptr_t base, std::span<const ScanRegion> regions, const Addresses& a);
// Script thread; the driver calls it at most once per menu open. Repeats a start scan that missed calls first (calls
// missing again is Foreign, with the scan's reason; any other refusal logs once and makes the gate unavailable for the
// load), then engages CoreGate.
PadGate::Engaged EngageCoreGate(uint64_t deadline, std::string* why);
// RemoveInput (CoreStop / reload), any thread: drops the kept plan and shuts CoreGate down, serialised with
// EngageCoreGate so no engage or rescan can follow it.
PadGate::Released StopPadGate();

// The gate's driver as a pure state machine (input.cpp runs it each script tick). While the menu is open and on screen
// (the condition of layer 1): Engage once per open, Refresh while engaged. Once it is not: Release when no button is
// held, kReleaseAfterMs after it left the screen at the latest. A refused engage is not retried until the menu has
// been closed (hidden is not closed) and opened again.
class GateDriver {
 public:
  enum class Act { None, Engage, Refresh, Release };
  Act Step(uint64_t now_ms, bool open, bool visible, uint16_t held_buttons, bool engaged);
  // After Act::Engage: anything but On / AlreadyOn marks this open as refused.
  void Engaged(PadGate::Engaged result);
  void Reset() { *this = GateDriver(); }

 private:
  bool refused_ = false;
  bool closing_ = false;
  uint64_t closed_at_ = 0;
};

}  // namespace leonida::pad_gate
