// SPDX-License-Identifier: GPL-3.0-or-later
// Layer 2 of the pad input gate, see pad_gate.h. Design follows Worldsmith's padmenu engage / release (worldsmith by
// worldsmithh, GPL-3.0-or-later; docs/worldsmith-architecture.md §5); the stub machine code is Leonida's own.
#include "pad_gate.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <optional>
#include <unordered_map>

#include "code_patch.h"

namespace leonida::pad_gate {

namespace {

constexpr uintptr_t kInterruptTime = 0x7FFE0008;  // KUSER_SHARED_DATA.InterruptTime, 8-aligned

std::string Hex(uint64_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "0x%llx", static_cast<unsigned long long>(v));
  return buf;
}

bool SafeRead(uintptr_t addr, void* dst, size_t n) {
  SIZE_T got = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), dst, n, &got) && got == n;
}

int32_t Rel(uintptr_t site, uintptr_t to) {
  return static_cast<int32_t>(static_cast<int64_t>(to) - static_cast<int64_t>(site + 5));
}

// The deadline on the gate's RW page (8-aligned: it starts the page).
std::atomic_ref<uint64_t> Deadline(uintptr_t code) {
  return std::atomic_ref<uint64_t>(*reinterpret_cast<uint64_t*>(code + kDeadlineAt));
}

constexpr size_t kHeaderBytes = kWritersAt + kMaxStubs * 8;
using Header = std::array<uint8_t, kHeaderBytes>;

// Stub index of `target` within its page, if the offset is one a stub can have.
std::optional<size_t> StubIndex(uintptr_t target) {
  const uintptr_t off = target & 0xFFF;
  if (off < kStubsAt || (off - kStubsAt) % kStubSize != 0) return std::nullopt;
  return (off - kStubsAt) / kStubSize;
}

// The writer recorded for stub i in a page header (magic, i < count), else 0.
uintptr_t RecordedWriter(const Header& head, size_t i) {
  if (std::memcmp(head.data(), kMagic, 8) != 0) return 0;
  uint64_t count = 0, recorded = 0;
  std::memcpy(&count, head.data() + kCountAt, 8);
  if (count > kMaxStubs || i >= count) return 0;
  std::memcpy(&recorded, head.data() + kWritersAt + i * 8, 8);
  return static_cast<uintptr_t>(recorded);
}

// `target` is stub i of a gate page (ours, or one an earlier Leonida load left behind) whose recorded writer is
// `writer`.
bool IsLeonidaStub(uintptr_t target, uintptr_t writer) { return writer != 0 && LeonidaStubWriter(target) == writer; }

}  // namespace

uintptr_t LeonidaStubWriter(uintptr_t target) {
  const auto i = StubIndex(target);
  if (!i) return 0;
  Header head;
  if (!SafeRead(target & ~uintptr_t{0xFFF}, head.data(), head.size())) return 0;
  return RecordedWriter(head, *i);
}

FoundSites FindSites(std::span<const ScanRegion> regions, const Writers& writers, const StubWriterFn& stub_writer) {
  FoundSites out;
  size_t counts[3] = {};
  for (const ScanRegion& r : regions) {
    const uint8_t* const begin = r.bytes.data();
    const size_t n = r.bytes.size();
    if (n < 5) continue;
    const uint8_t* p = begin;
    const uint8_t* const last = begin + n - 5;  // the last place a whole E8 rel32 fits
    while (p <= last) {
      p = static_cast<const uint8_t*>(std::memchr(p, 0xE8, static_cast<size_t>(last - p) + 1));
      if (!p) break;
      const uintptr_t rva = r.rva + static_cast<uintptr_t>(p - begin);
      int32_t rel;
      std::memcpy(&rel, p + 1, 4);
      const uintptr_t target = rva + 5 + static_cast<int64_t>(rel);
      const bool direct = target == writers.button || target == writers.trigger || target == writers.stick;
      // An earlier load's stub counts as a call to the writer it leads to.
      const uintptr_t to = direct || !stub_writer ? target : stub_writer(target);
      for (const Kind k : {Kind::Button, Kind::Trigger, Kind::Stick}) {
        if (writers.of(k) != 0 && to == writers.of(k)) {
          out.sites.push_back({rva, k});
          ++counts[static_cast<size_t>(k)];
        }
      }
      ++p;
    }
  }
  std::sort(out.sites.begin(), out.sites.end(), [](const Site& a, const Site& b) { return a.at < b.at; });
  auto refuse = [&out](std::string why) {
    out.sites.clear();
    out.refused = std::move(why);
    return out;
  };
  if (counts[0] != kButtonSites || counts[1] != kTriggerSites || counts[2] != kStickSites) {
    out.missing = counts[0] <= kButtonSites && counts[1] <= kTriggerSites && counts[2] <= kStickSites;
    return refuse(std::to_string(counts[0]) + " / " + std::to_string(counts[1]) + " / " + std::to_string(counts[2]) +
                  " button / trigger / stick calls (expected " + std::to_string(kButtonSites) + " / " +
                  std::to_string(kTriggerSites) + " / " + std::to_string(kStickSites) + ")");
  }
  if (out.sites.back().at + 5 - out.sites.front().at > kSiteWindow) {
    return refuse("the calls are spread over image+" + Hex(out.sites.front().at) + " .. image+" +
                  Hex(out.sites.back().at) + ", not one function");
  }
  return out;
}

uint64_t InterruptTime() { return *reinterpret_cast<const volatile uint64_t*>(kInterruptTime); }

bool ReleaseDue(uint16_t held_buttons, uint64_t now_ms, uint64_t closed_at_ms) {
  return held_buttons == 0 || now_ms - closed_at_ms >= kReleaseAfterMs;
}

bool WriteGateCode(uintptr_t code, std::span<const Kind> kinds, std::span<const uintptr_t> writers) {
  if (kinds.size() != writers.size() || kinds.empty() || kinds.size() > kMaxStubs) return false;
  uint8_t* const page = reinterpret_cast<uint8_t*>(code);
  std::memset(page, 0xCC, kDeadlineAt);
  std::memcpy(page, kMagic, 8);
  const uint64_t count = kinds.size();
  std::memcpy(page + kCountAt, &count, 8);
  for (size_t i = 0; i < kinds.size(); ++i) {
    const uint64_t w = writers[i];
    std::memcpy(page + kWritersAt + i * 8, &w, 8);
  }
  for (size_t i = 0; i < kinds.size(); ++i) {
    // Uses only rax and the flags (volatile, and not argument registers), and the register(s) it zeroes; the
    // stack is untouched, so the writer sees the caller's frame exactly.
    //   mov rax, [0x7FFE0008]      ; interrupt time
    //   cmp rax, [rip + deadline]
    //   jae pass                   ; unsigned: deadline 0 always passes
    //   <zero the value register(s)>
    // pass:
    //   jmp [rip + writer slot]    ; the original writer, from the header
    const uintptr_t stub = StubAt(code, i);
    uint8_t* s = reinterpret_cast<uint8_t*>(stub);
    size_t at = 0;
    auto emit = [&](std::initializer_list<uint8_t> b) {
      std::memcpy(s + at, b.begin(), b.size());
      at += b.size();
    };
    auto emit32 = [&](int32_t v) {
      std::memcpy(s + at, &v, 4);
      at += 4;
    };
    emit({0x48, 0x8B, 0x04, 0x25, 0x08, 0x00, 0xFE, 0x7F});
    emit({0x48, 0x3B, 0x05});
    emit32(static_cast<int32_t>(static_cast<int64_t>(code + kDeadlineAt) - static_cast<int64_t>(stub + at + 4)));
    switch (kinds[i]) {
      case Kind::Button:
        emit({0x73, 0x03, 0x45, 0x31, 0xC0});  // jae +3; xor r8d, r8d
        break;
      case Kind::Trigger:
        emit({0x73, 0x04, 0xC5, 0xE8, 0x57, 0xD2});  // jae +4; vxorps xmm2, xmm2, xmm2
        break;
      case Kind::Stick:
        emit({0x73, 0x08, 0xC5, 0xF0, 0x57, 0xC9, 0xC5, 0xE8, 0x57, 0xD2});  // jae +8; vxorps xmm1; vxorps xmm2
        break;
    }
    emit({0xFF, 0x25});
    emit32(static_cast<int32_t>(static_cast<int64_t>(code + kWritersAt + i * 8) - static_cast<int64_t>(stub + at + 4)));
  }
  return true;
}

std::string PadGate::Configure(std::vector<Site> sites, const Writers& writers) {
  std::lock_guard lock(m_);
  if (engaged_) return "the gate is engaged";
  sites_.clear();
  if (sites.empty()) return "no pad call sites";
  if (sites.size() > kMaxStubs) return std::to_string(sites.size()) + " pad call sites (at most " +
                                       std::to_string(kMaxStubs) + ")";
  for (const Site& s : sites) {
    const uintptr_t w = writers.of(s.kind);
    if (w == 0) return "a pad writer is missing";
    if (CrossesCacheLine(s.at + 1, 4)) {
      return "the call at " + Hex(s.at) + " has its rel32 across a 64-byte cache line (it cannot be swapped atomically)";
    }
    if (!Reachable(s.at + 5, w)) return "the call at " + Hex(s.at) + " cannot reach its writer";
  }
  // The gate memory is reused only if its stubs are the ones these sites need (they never change once written).
  if (page_) {
    bool same = page_for_.size() == sites.size();
    for (size_t i = 0; same && i < sites.size(); ++i) {
      same = page_kinds_[i] == sites[i].kind && page_for_[i] == writers.of(sites[i].kind) &&
             Reachable(sites[i].at + 5, StubAt(page_, i));
    }
    if (!same) page_ = 0;  // left allocated: an earlier site may still lead into it
  }
  sites_ = std::move(sites);
  writers_ = writers;
  stopped_ = false;
  return "";
}

PadGate::Engaged PadGate::Engage(uint64_t deadline, std::string* why) {
  std::lock_guard lock(m_);
  auto say = [why](std::string s) {
    if (why) *why = std::move(s);
  };
  if (sites_.empty() || stopped_) return Engaged::Unavailable;
  if (engaged_) {
    Deadline(page_).store(deadline);
    return Engaged::AlreadyOn;
  }
  // 1. Every site must be E8 + its writer, or E8 + an earlier Leonida stub for that writer. Nothing written yet.
  std::vector<int32_t> seen(sites_.size());
  for (size_t i = 0; i < sites_.size(); ++i) {
    const Site& s = sites_[i];
    uint8_t b[5];
    if (!SafeRead(s.at, b, sizeof b)) {
      say("cannot read the call at " + Hex(s.at));
      return Engaged::Failed;
    }
    if (b[0] != 0xE8) {
      say("the call at " + Hex(s.at) + " is no longer a call (" + Hex(b[0]) + ")");
      return Engaged::Foreign;
    }
    std::memcpy(&seen[i], b + 1, 4);
    const uintptr_t target = s.at + 5 + static_cast<int64_t>(seen[i]);
    const uintptr_t writer = writers_.of(s.kind);
    if (target != writer && !IsLeonidaStub(target, writer)) {
      say("the call at " + Hex(s.at) + " points at " + Hex(target) + " instead of " + Hex(writer));
      return Engaged::Foreign;
    }
  }
  // 2. The gate memory, once per load: written while RW, then the code page RX; the deadline page stays RW.
  if (!page_) {
    const uintptr_t mem = AllocNear(sites_.front().at, kGateBytes);
    if (!mem) {
      say("no memory near the game's code for the gate");
      return Engaged::Failed;
    }
    bool reach = true;
    for (size_t i = 0; i < sites_.size(); ++i) reach = reach && Reachable(sites_[i].at + 5, StubAt(mem, i));
    std::vector<Kind> kinds;
    std::vector<uintptr_t> to;
    for (const Site& s : sites_) {
      kinds.push_back(s.kind);
      to.push_back(writers_.of(s.kind));
    }
    if (!reach || !WriteGateCode(mem, kinds, to) || !SealCode(mem, 0x1000, 0x1000)) {
      VirtualFree(reinterpret_cast<void*>(mem), 0, MEM_RELEASE);  // nothing points at it yet
      say("the gate memory is out of reach of the calls or cannot be made executable");
      return Engaged::Failed;
    }
    page_ = mem;
    page_kinds_ = std::move(kinds);
    page_for_ = std::move(to);
  }
  // 3. The deadline first, so each site is gated from the moment it points at its stub.
  Deadline(page_).store(deadline);
  // 4. One 32-bit CAS per site against the rel32 just checked; undo on the first failure.
  for (size_t i = 0; i < sites_.size(); ++i) {
    const uintptr_t at = sites_[i].at;
    if (!CasCode32(at + 1, static_cast<uint32_t>(seen[i]), static_cast<uint32_t>(Rel(at, StubAt(page_, i))))) {
      // An undo that fails is left as it is: either someone else re-pointed that site after us (theirs now), or it
      // still points at our stub, which passes straight through with the deadline 0 below and is recognised as ours
      // (IsLeonidaStub) and re-pointed on the next engage.
      for (size_t j = 0; j < i; ++j) {
        CasCode32(sites_[j].at + 1, static_cast<uint32_t>(Rel(sites_[j].at, StubAt(page_, j))),
                  static_cast<uint32_t>(seen[j]));
      }
      Deadline(page_).store(0);
      say("the call at " + Hex(at) + " changed while patching it");
      return Engaged::Foreign;
    }
  }
  engaged_ = true;
  return Engaged::On;
}

void PadGate::Refresh(uint64_t deadline) {
  std::lock_guard lock(m_);
  if (engaged_) Deadline(page_).store(deadline);
}

PadGate::Released PadGate::Release() {
  std::lock_guard lock(m_);
  return ReleaseLocked();
}

PadGate::Released PadGate::ReleaseLocked() {
  Released r;
  if (page_) Deadline(page_).store(0);  // from here every stub passes straight through, however the sites end up
  if (!engaged_) return r;
  r.was_on = true;
  for (size_t i = 0; i < sites_.size(); ++i) {
    const uintptr_t at = sites_[i].at;
    // Back to the writer (also where an earlier load's stub was) only if it still points at our stub.
    if (CasCode32(at + 1, static_cast<uint32_t>(Rel(at, StubAt(page_, i))),
                  static_cast<uint32_t>(Rel(at, writers_.of(sites_[i].kind))))) {
      ++r.restored;
    } else {
      ++r.left;
    }
  }
  engaged_ = false;
  return r;
}

PadGate::Released PadGate::Shutdown() {
  std::lock_guard lock(m_);  // one lock: no engage can slip in between the release and the stop
  stopped_ = true;
  return ReleaseLocked();
}

bool PadGate::engaged() const {
  std::lock_guard lock(m_);
  return engaged_;
}

size_t PadGate::site_count() const {
  std::lock_guard lock(m_);
  return sites_.size();
}

uintptr_t PadGate::memory() const {
  std::lock_guard lock(m_);
  return page_;
}

PadGate& CoreGate() {
  static PadGate gate;
  return gate;
}

Configured ConfigureFromScan(PadGate& gate, const ScanPlan& plan) {
  Configured out;
  // Earlier-load stubs live outside the image; their page headers are read once per page.
  std::unordered_map<uintptr_t, std::optional<Header>> pages;
  const uintptr_t base = plan.base;
  const StubWriterFn stub_writer = [&pages, base](uintptr_t target_rva) -> uintptr_t {
    const uintptr_t target = base + target_rva;
    const auto i = StubIndex(target);
    if (!i) return 0;
    const uintptr_t page = target & ~uintptr_t{0xFFF};
    auto it = pages.find(page);
    if (it == pages.end()) {
      Header head;
      it = pages.emplace(page, SafeRead(page, head.data(), head.size()) ? std::optional<Header>(head) : std::nullopt)
               .first;
    }
    const uintptr_t writer = it->second ? RecordedWriter(*it->second, *i) : 0;
    return writer ? writer - base : 0;
  };
  FoundSites found = FindSites(plan.regions, plan.writers, stub_writer);
  if (!found.refused.empty()) {
    gate.Configure({}, {});  // unusable until a scan succeeds
    out.why = "the game's pad update is not as expected: " + found.refused;
    out.retry = found.missing;  // extra calls, or calls spread out, are not another mod's stubs: no later scan
    return out;
  }
  out.first = found.sites.front().at;
  out.last = found.sites.back().at;
  for (Site& s : found.sites) s.at += base;
  out.why = gate.Configure(std::move(found.sites), Writers{base + plan.writers.button, base + plan.writers.trigger,
                                                           base + plan.writers.stick});
  return out;
}

namespace {
std::mutex g_core_m;                   // serialises InstallPadGate, EngageCoreGate and StopPadGate
std::optional<ScanPlan> g_retry_plan;  // the start scan missed calls: scan again on the next open
std::optional<LogFile> g_core_log;

void CoreNote(const std::string& s) noexcept {
  try {
    if (g_core_log) g_core_log->Write(s);
  } catch (...) {
  }
}

std::string ReadyLine(const Configured& c, size_t sites) {
  return "pad: gate ready (" + std::to_string(sites) + " call sites, image+" + Hex(c.first) + " .. image+" +
         Hex(c.last) + ")";
}

const char* const kLayer1Only = "; the menu blocks the game's controls per frame only";
}  // namespace

void InstallPadGate(const LogFile& log, uintptr_t base, std::span<const ScanRegion> regions, const Addresses& a) {
  std::lock_guard lock(g_core_m);
  PadGate& gate = CoreGate();
  g_retry_plan.reset();
  g_core_log = log;
  if (!a.pad_button || !a.pad_trigger || !a.pad_stick) {
    gate.Configure({}, {});
    log.Write(std::string("pad: gate unavailable: the pad writer signatures did not resolve") + kLayer1Only);
    return;
  }
  ScanPlan plan{base, std::vector<ScanRegion>(regions.begin(), regions.end()),
                Writers{*a.pad_button, *a.pad_trigger, *a.pad_stick}};
  const Configured c = ConfigureFromScan(gate, plan);
  if (c.why.empty()) {
    log.Write(ReadyLine(c, gate.site_count()));
  } else if (c.retry) {
    g_retry_plan = std::move(plan);
    log.Write("pad: gate not ready at start: " + c.why + "; scanning again when the menu opens");
  } else {
    log.Write("pad: gate unavailable: " + c.why + kLayer1Only);
  }
}

PadGate::Engaged EngageCoreGate(uint64_t deadline, std::string* why) {
  std::lock_guard lock(g_core_m);
  PadGate& gate = CoreGate();
  if (g_retry_plan) {
    const Configured c = ConfigureFromScan(gate, *g_retry_plan);
    if (!c.why.empty()) {
      if (why) *why = c.why;
      if (c.retry) return PadGate::Engaged::Foreign;  // still held: the driver logs it, the next open scans again
      g_retry_plan.reset();
      CoreNote("pad: gate unavailable: " + c.why + kLayer1Only);
      return PadGate::Engaged::Unavailable;
    }
    g_retry_plan.reset();
    CoreNote(ReadyLine(c, gate.site_count()));
  }
  return gate.Engage(deadline, why);
}

PadGate::Released StopPadGate() {
  std::lock_guard lock(g_core_m);
  g_retry_plan.reset();
  return CoreGate().Shutdown();
}

GateDriver::Act GateDriver::Step(uint64_t now_ms, bool open, bool visible, uint16_t held_buttons, bool engaged) {
  if (!open) refused_ = false;  // closed: the next open may try again
  if (open && visible) {
    closing_ = false;
    if (engaged) return Act::Refresh;
    return refused_ ? Act::None : Act::Engage;
  }
  if (!engaged) {
    closing_ = false;
    return Act::None;
  }
  if (!closing_) {
    closing_ = true;
    closed_at_ = now_ms;
  }
  if (!ReleaseDue(held_buttons, now_ms, closed_at_)) return Act::None;
  closing_ = false;
  return Act::Release;
}

void GateDriver::Engaged(PadGate::Engaged result) {
  if (result != PadGate::Engaged::On && result != PadGate::Engaged::AlreadyOn) refused_ = true;
}

}  // namespace leonida::pad_gate
