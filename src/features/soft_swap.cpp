// SPDX-License-Identifier: GPL-3.0-or-later
// Soft swap engine: see soft_swap.h and docs/soft-swap-map.md. Pure logic (no Windows calls, no LogFile): the real
// memory and the LogFile adapter live in soft_swap_win.cpp (leonida-win).
#include "soft_swap.h"

#include <cinttypes>
#include <cstdio>

#include "leonida_tables/models.h"

namespace leonida::features::soft_swap {

namespace {

// Leonida's menu table 0xea750 records 0 and 1, the same keys as the model list's first two rows.
constexpr uint64_t kKeys[2] = {leonida_tables::kModels[0].model, leonida_tables::kModels[1].model};
static_assert(kKeys[0] == 0x6B13B6B43F959856ull, "Lucia's key (map: menu table 0xea750 index 0)");
static_assert(kKeys[1] == 0xFBF1DAE41545B75Dull, "Jason's key (map: menu table 0xea750 index 1)");
constexpr const char* kNames[2] = {"Lucia", "Jason"};

// The map's layout (docs/soft-swap-map.md, "On Xbox 1.0.2.1").
constexpr uintptr_t kBucketSize = 0x58;
constexpr uintptr_t kBucketCount = 0x0c;    // u32 entry count
constexpr uintptr_t kBucketKeys = 0x10;     // pointer to the u64 keys
constexpr uintptr_t kBucketValues = 0x20;   // pointer to the u32 values
constexpr uintptr_t kBucketPending = 0x2c;  // u32 count of the second list
constexpr uintptr_t kBucketList = 0x30;     // pointer to the second list (u32 values)
constexpr uint32_t kIndexMask = 0x3fffff;   // a map value's model index; kIndexMask itself = none
constexpr uintptr_t kPedInfo = 0x20;        // ped -> model info
constexpr uintptr_t kInfoKey = 0x60;        // model info -> u64 model key
// No bucket of a 10007-bucket map holds this many entries; a larger count is garbage, and the lookup gives up.
constexpr uint32_t kMaxEntries = 4096;
// An undo looks the protagonist's slot up this many times before it leaves T1 alone.
constexpr int kUndoLookups = 3;

bool ValidIndex(int i) { return i == kLucia || i == kJason; }

// The first target not resolved, by its Addresses name; nullptr when all are.
const char* MissingTarget(const SwapTargets& t) {
  const std::pair<const std::optional<uintptr_t>*, const char*> targets[] = {
      {&t.model_map, "model_map"},
      {&t.model_map_count, "model_map_count"},
      {&t.model_info_table, "model_info_table"},
      {&t.model_info_bits, "model_info_bits"},
      {&t.model_info_stride, "model_info_stride"},
      {&t.local_player, "local_player"}};
  for (const auto& [target, name] : targets)
    if (!*target) return name;
  return nullptr;
}

std::string Hex(uint64_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%" PRIx64, v);
  return buf;
}

void Log(const LogFn& log, const std::string& text) {
  if (log) log(text);
}

// The field's name in later lines: `what` up to its ": " ("map slot <key>", "info <info> +0x60").
std::string Label(const FieldWrite& f) {
  const size_t colon = f.what.find(": ");
  return colon == std::string::npos ? f.what : f.what.substr(0, colon);
}

std::optional<uint64_t> ReadPtr(GameMemory& mem, uintptr_t at) {
  const auto v = mem.Read(at, 8);
  if (!v || *v == 0) return std::nullopt;
  return v;
}

bool Writable(GameMemory& mem, const FieldWrite& f) {
  return (f.width == 4 || f.width == 8) && f.at % static_cast<uintptr_t>(f.width) == 0 &&
         (f.width == 8 || (f.old_value >> 32 == 0 && f.new_value >> 32 == 0)) && mem.IsWritableData(f.at, f.width);
}

}  // namespace

uint64_t ProtagonistKey(int i) { return ValidIndex(i) ? kKeys[i] : 0; }
const char* ProtagonistName(int i) { return ValidIndex(i) ? kNames[i] : "?"; }

// --- Journal ---------------------------------------------------------------------------------------------------

void Journal::Clear() {
  fields_.clear();
  reported_.clear();
}

bool Journal::Apply(GameMemory& mem, std::span<const FieldWrite> writes, std::string* why, const LogFn& log) {
  std::string reason;
  auto fail = [&](std::string r) {
    if (why) *why = std::move(r);
    return false;
  };
  if (!fields_.empty()) return fail(std::string(kAlreadyOn));
  if (writes.empty()) return fail("nothing to write");
  for (const auto& w : writes)
    if (!Writable(mem, w)) return fail(Label(w) + ": not writable data");
  for (size_t k = 0; k < writes.size(); ++k) {
    const auto& w = writes[k];
    if (mem.Cas(w.at, w.width, w.old_value, w.new_value)) {
      Log(log, "soft swap ON: " + w.what);
      continue;
    }
    const auto cur = mem.Read(w.at, w.width);
    reason = Label(w) + (cur ? " is " + Hex(*cur) + ", not " + Hex(w.old_value) : std::string(": cannot be read")) +
             ": nothing written";
    // Put back what this call wrote, in reverse order. A put-back CAS that fails means the game changed that field
    // in between: our value may stay there. It is logged, but not journaled (the journal stays empty, so nothing
    // will undo it later); the game rebuilds the map and the infos on the next start.
    for (size_t b = k; b-- > 0;) {
      const auto& u = writes[b];
      if (mem.Cas(u.at, u.width, u.new_value, u.old_value))
        Log(log, "soft swap ON: " + Label(u) + " put back to " + Hex(u.old_value));
      else
        Log(log, "soft swap ON: " + Label(u) + " could not be put back to " + Hex(u.old_value));
    }
    return fail(reason);
  }
  fields_.assign(writes.begin(), writes.end());
  reported_.assign(fields_.size(), false);
  return true;
}

std::string Journal::Reassert(GameMemory& mem, const LogFn& log, const FieldCheck& check) {
  std::string status;
  auto note = [&](const std::string& s) {
    if (status.empty()) status = s;
  };
  for (size_t k = 0; k < fields_.size(); ++k) {
    FieldWrite& f = fields_[k];
    const std::string refused = check ? check(f) : std::string();
    const auto cur = mem.Read(f.at, f.width);
    if (cur && *cur == f.new_value) {
      reported_[k] = false;
      continue;
    }
    if (!refused.empty()) {
      note(refused);
      continue;
    }
    if (!cur) {
      note(Label(f) + ": cannot be read");
      continue;
    }
    if (*cur == f.old_value) {
      if (!Writable(mem, f) || !mem.Cas(f.at, f.width, f.old_value, f.new_value)) note(Label(f) + ": not written");
      continue;
    }
    if (!reported_[k]) {
      Log(log, "soft swap: " + Label(f) + " is " + Hex(*cur) + ", not ours (" + Hex(f.new_value) +
                   ") or the original (" + Hex(f.old_value) + "): left alone");
      reported_[k] = true;
    }
    note(Label(f) + " changed by the game: left alone");
  }
  return status;
}

size_t Journal::Undo(GameMemory& mem, const LogFn& log, const FieldCheck& check) {
  size_t restored = 0;
  for (size_t k = fields_.size(); k-- > 0;) {
    FieldWrite& f = fields_[k];
    if (check) {
      const std::string refused = check(f);
      if (!refused.empty()) {
        Log(log, "soft swap undo: " + Label(f) + ": left alone (" + refused + ")");
        continue;
      }
    }
    if (Writable(mem, f) && mem.Cas(f.at, f.width, f.new_value, f.old_value)) {
      Log(log, "soft swap undo: " + Label(f) + ": " + Hex(f.new_value) + " -> " + Hex(f.old_value));
      ++restored;
      continue;
    }
    const auto cur = mem.Read(f.at, f.width);
    if (cur && *cur == f.old_value) {
      Log(log, "soft swap undo: " + Label(f) + " is already " + Hex(f.old_value));
      ++restored;
    } else if (cur) {
      Log(log, "soft swap undo: " + Label(f) + " is " + Hex(*cur) + ", not ours (" + Hex(f.new_value) +
                   "): left alone");
    } else {
      Log(log, "soft swap undo: " + Label(f) + ": cannot be read: left alone");
    }
  }
  fields_.clear();
  reported_.clear();
  return restored;
}

// --- Targets and the game's lookup -----------------------------------------------------------------------------

SwapTargets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base) {
  auto one = [&](const std::optional<uintptr_t>& load) -> std::optional<uintptr_t> {
    if (!load) return std::nullopt;
    const auto data = RipTarget(regions, *load, sig::kSoftSwapRipDispAt, sig::kSoftSwapRipLen);
    if (!data) return std::nullopt;
    return base + *data;
  };
  SwapTargets t;
  t.model_map = one(a.model_map);
  t.model_map_count = one(a.model_map_count);
  t.model_info_table = one(a.model_info_table);
  t.model_info_bits = one(a.model_info_bits);
  t.model_info_stride = one(a.model_info_stride);
  t.local_player = one(a.local_player);
  return t;
}

std::optional<MapSlot> FindMapSlot(GameMemory& mem, const SwapTargets& t, uint64_t key) {
  // The game's map lookup (docs/soft-swap-map.md, "On Xbox 1.0.2.1"): key 0 and count 0 find nothing.
  if (!t.model_map || !t.model_map_count || key == 0) return std::nullopt;
  const auto count = mem.Read(*t.model_map_count, 4);
  if (!count || *count == 0) return std::nullopt;
  const uintptr_t bucket = *t.model_map + kBucketSize * static_cast<uintptr_t>(key % *count);
  const auto n = mem.Read(bucket + kBucketCount, 4);
  if (!n || *n == 0 || *n > kMaxEntries) return std::nullopt;
  const auto keys = ReadPtr(mem, bucket + kBucketKeys);
  const auto values = ReadPtr(mem, bucket + kBucketValues);
  if (!keys || !values) return std::nullopt;
  for (uint64_t k = 0; k < *n; ++k) {
    const auto found = mem.Read(static_cast<uintptr_t>(*keys + 8 * k), 8);
    if (!found) return std::nullopt;
    if (*found != key) continue;
    const uintptr_t slot = static_cast<uintptr_t>(*values + 4 * k);
    const auto value = mem.Read(slot, 4);
    if (!value) return std::nullopt;
    // The game may regrow the bucket's arrays while we read: if the bucket count, the key array, the value array or
    // this key changed since, the slot found may not be the key's any more. Treat it as not found (a later call
    // retries).
    if (mem.Read(*t.model_map_count, 4) != count || ReadPtr(mem, bucket + kBucketKeys) != keys ||
        ReadPtr(mem, bucket + kBucketValues) != values || mem.Read(static_cast<uintptr_t>(*keys + 8 * k), 8) != found)
      return std::nullopt;
    return MapSlot{bucket, slot, static_cast<uint32_t>(*value)};
  }
  return std::nullopt;
}

std::optional<uintptr_t> ModelInfo(GameMemory& mem, const SwapTargets& t, uint32_t value) {
  // The lookup's tail (docs/soft-swap-map.md, "On Xbox 1.0.2.1"): the index's bit (byte index / 8, bit index % 8),
  // then table + index * stride.
  if (!t.model_info_bits || !t.model_info_table || !t.model_info_stride) return std::nullopt;
  const uint32_t index = value & kIndexMask;
  if (index == kIndexMask) return std::nullopt;
  const auto bits = ReadPtr(mem, *t.model_info_bits);
  if (!bits) return std::nullopt;
  const uintptr_t byte_at = static_cast<uintptr_t>(*bits) + index / 8;
  const uintptr_t word_at = byte_at & ~uintptr_t{3};  // the same page: pages are 4-aligned
  const auto word = mem.Read(word_at, 4);
  if (!word || !((*word >> ((byte_at - word_at) * 8 + index % 8)) & 1)) return std::nullopt;
  const auto table = ReadPtr(mem, *t.model_info_table);
  const auto stride = mem.Read(*t.model_info_stride, 4);
  if (!table || !stride || *stride == 0) return std::nullopt;
  const uint32_t offset = index * static_cast<uint32_t>(*stride);  // imul ecx: 32 bits, as the game
  const auto info = ReadPtr(mem, static_cast<uintptr_t>(*table) + offset);
  if (!info) return std::nullopt;
  return static_cast<uintptr_t>(*info);
}

std::string BodyNotReady(GameMemory& mem, const SwapTargets& t, uintptr_t protagonist_bucket, uintptr_t body_bucket,
                         uint32_t body_value) {
  const uint32_t index = body_value & kIndexMask;
  const uintptr_t buckets[2] = {protagonist_bucket, body_bucket};
  for (int b = 0; b < 2; ++b) {
    if (b == 1 && body_bucket == protagonist_bucket) break;
    const auto n = mem.Read(buckets[b] + kBucketPending, 4);
    if (!n || *n > kMaxEntries) return std::string(kBusy);
    if (*n == 0) continue;
    const auto list = ReadPtr(mem, buckets[b] + kBucketList);
    if (!list) return std::string(kBusy);
    for (uint64_t k = 0; k < *n; ++k) {
      const auto entry = mem.Read(static_cast<uintptr_t>(*list + 4 * k), 4);
      if (!entry || (static_cast<uint32_t>(*entry) & kIndexMask) == index) return std::string(kBusy);
    }
  }
  if (!ModelInfo(mem, t, body_value)) return std::string(kBusy);
  return {};
}

// --- PlanSwap --------------------------------------------------------------------------------------------------

PlanResult PlanSwap(GameMemory& mem, const SwapTargets& t, int protagonist, const OtherSwap* other) {
  PlanResult r;
  auto refuse = [](std::string_view reason) {
    PlanResult out;
    out.reason = std::string(reason);
    out.error = std::string(kRefusedPrefix) + out.reason;
    return out;
  };
  if (!ValidIndex(protagonist)) return refuse("no such protagonist");
  if (const char* missing = MissingTarget(t)) return refuse(std::string(missing) + " not found");

  // R0 / R14: no player ped. R2: no body info, or its key is 0.
  const auto ped = ReadPtr(mem, *t.local_player);
  if (!ped) return refuse(kBusy);
  const auto info_read = ReadPtr(mem, static_cast<uintptr_t>(*ped) + kPedInfo);
  if (!info_read) return refuse(kNoPlayerPed);
  const uintptr_t info = static_cast<uintptr_t>(*info_read);
  const auto key_read = ReadPtr(mem, info + kInfoKey);
  if (!key_read) return refuse(kNoPlayerPed);
  const uint64_t key = *key_read;

  // R13: Lucia's and Jason's real infos, through the map, before any T1 write (or the other swap's, kept from
  // before its own T1).
  if (other) {
    r.real = other->real;
  } else {
    for (int j = 0; j < 2; ++j) {
      const auto slot = FindMapSlot(mem, t, kKeys[j]);
      const auto real = slot ? ModelInfo(mem, t, slot->value) : std::nullopt;
      r.real.info[j] = real ? *real : 0;
    }
  }
  // R3: the body is Lucia or Jason (the substitute for info +0x68).
  for (int j = 0; j < 2; ++j)
    if (r.real.info[j] != 0 && r.real.info[j] == info) return refuse(kChangeModelFirst);
  // R4: the other protagonist plays this body already.
  if (other && other->body_info == info)
    return refuse(protagonist == kLucia ? kAlreadyPlaysJason : kAlreadyPlaysLucia);
  // R5: renamed to a protagonist's key, yet not a protagonist's real info.
  if (key == kKeys[0] || key == kKeys[1]) return refuse(kBodyRenamed);
  // R7: the protagonist's real info is not found (the port's stand-in for "no protagonist ped").
  if (r.real.info[protagonist] == 0) return refuse(protagonist == kLucia ? kLuciaNotFound : kJasonNotFound);
  // R8: the protagonist's or the body's map slot.
  const auto prot = FindMapSlot(mem, t, kKeys[protagonist]);
  const auto body = FindMapSlot(mem, t, key);
  if (!prot || !body) return refuse(kNotInModelMap);
  // Port: the body's map value must lead back to this very body, or T1 and T2 would name two different models.
  if (const auto back = ModelInfo(mem, t, body->value); back && *back != info) return refuse(kNotInModelMap);
  // R12: the body is ready (pending in neither bucket's second list) and its value resolves.
  if (const std::string busy = BodyNotReady(mem, t, prot->bucket, body->bucket, body->value); !busy.empty())
    return refuse(busy);

  r.body_key = key;
  r.body_value = body->value;
  r.body_info = info;
  r.protagonist_bucket = prot->bucket;
  r.body_bucket = body->bucket;
  r.writes.push_back({prot->slot, 4, prot->value, body->value,
                      "map slot " + Hex(kKeys[protagonist]) + ": " + Hex(prot->value) + " -> " + Hex(body->value),
                      FieldKind::kMapSlot});
  r.writes.push_back({info + kInfoKey, 8, key, kKeys[protagonist],
                      "info " + Hex(info) + " +0x60: " + Hex(key) + " -> " + Hex(kKeys[protagonist]),
                      FieldKind::kInfoKey});
  return r;
}

std::string CheckField(GameMemory& mem, const SwapTargets& t, int protagonist, const PlanResult& plan, FieldWrite& f,
                       bool reassert) {
  if (!ValidIndex(protagonist)) return "no such protagonist";
  switch (f.kind) {
    case FieldKind::kMapSlot: {
      // T1: where the protagonist's slot is now (the game may have regrown the bucket's value array). An undo tries
      // the lookup a few times (a regrow under it gives "not found" once) before it leaves the field alone.
      std::optional<MapSlot> prot;
      for (int attempt = 0; attempt < (reassert ? 1 : kUndoLookups) && !prot; ++attempt)
        prot = FindMapSlot(mem, t, kKeys[protagonist]);
      if (!prot) return "the map slot is not found";
      f.at = prot->slot;
      if (!reassert) return {};
      // The body is still the one journaled: its key has the same map value, and that value leads to the same info
      // (as T2's check below). Otherwise T1 would point the protagonist at another model than the renamed one.
      const auto body = FindMapSlot(mem, t, plan.body_key);
      if (!body || body->value != plan.body_value) return std::string(kBodyLeftTheMap);
      if (const auto at = ModelInfo(mem, t, plan.body_value); !at || *at != plan.body_info)
        return std::string(kBodyLeftTheMap);
      // R12 before every re-assertion.
      return BodyNotReady(mem, t, prot->bucket, body->bucket, plan.body_value);
    }
    case FieldKind::kInfoKey: {
      // T2. The undo guard (R13): never on a protagonist's real info.
      const uintptr_t info = f.at - kInfoKey;
      if (info == plan.real.info[0] || info == plan.real.info[1]) return "a protagonist's real info";
      // The body must still be in the map at this info (it was not unregistered and its memory reused).
      const auto body = FindMapSlot(mem, t, plan.body_key);
      const auto at = body ? ModelInfo(mem, t, body->value) : std::nullopt;
      if (!at || *at != info) return std::string(kBodyLeftTheMap);
      return {};
    }
    case FieldKind::kOther:
      break;
  }
  return {};
}

// --- SoftSwap --------------------------------------------------------------------------------------------------

bool SoftSwap::Attach(std::shared_ptr<GameMemory> mem, const SwapTargets& t) {
  std::lock_guard lock(mu_);
  if (rec_[0].active || rec_[1].active) return false;
  mem_ = std::move(mem);
  targets_ = t;
  return true;
}

FieldCheck SoftSwap::CheckFor(int protagonist, bool reassert) {
  return [this, protagonist, reassert](FieldWrite& f) -> std::string {
    return CheckField(*mem_, targets_, protagonist, rec_[protagonist].plan, f, reassert);
  };
}

std::string SoftSwap::SwitchOn(int protagonist, const LogFn& log, std::optional<uint64_t> expect_body) {
  std::lock_guard lock(mu_);
  if (!ValidIndex(protagonist)) return "no such protagonist";
  Record& rec = rec_[protagonist];
  auto refused = [&](std::string reason) {
    Log(log, std::string(kRefusedPrefix) + reason);
    rec.status = reason;
    return reason;
  };
  // R1.
  if (rec.active) return refused(std::string(kAlreadyOn));
  if (!mem_) {
    const char* missing = MissingTarget(targets_);
    return refused(missing ? std::string(missing) + " not found" : std::string("game memory not found"));
  }
  const Record& other_rec = rec_[1 - protagonist];
  OtherSwap other;
  if (other_rec.active) {
    other.body_info = other_rec.plan.body_info;
    other.real = other_rec.plan.real;
  }
  PlanResult plan = PlanSwap(*mem_, targets_, protagonist, other_rec.active ? &other : nullptr);
  if (!plan.error.empty()) return refused(plan.reason);
  if (expect_body && plan.body_key != *expect_body) return refused(std::string(kNotTheChosenBody));  // nothing written
  Log(log, std::string("soft swap ON: ") + kNames[protagonist] + " " + Hex(kKeys[protagonist]) + " -> body " +
               Hex(plan.body_key));
  std::string why;
  if (!rec.journal.Apply(*mem_, plan.writes, &why, log)) return refused(why);
  rec.active = true;
  rec.plan = std::move(plan);
  rec.tick_status.clear();
  rec.last_watch.clear();
  rec.status = std::string("ON for ") + kNames[protagonist] + ": now load a save";
  return rec.status;
}

size_t SoftSwap::UndoLocked(int protagonist, const LogFn& log) {
  Record& rec = rec_[protagonist];
  const size_t total = rec.journal.fields().size();
  size_t restored = 0;
  if (mem_)
    restored = rec.journal.Undo(*mem_, log, CheckFor(protagonist, false));
  else
    rec.journal.Clear();  // cannot happen (Attach is refused while on); never leave a stale journal behind
  Log(log, std::string("soft swap undo: ") + kNames[protagonist] + ": " + std::to_string(restored) + " of " +
               std::to_string(total) + " fields restored");
  rec.active = false;
  rec.plan = PlanResult{};
  rec.tick_status.clear();
  rec.last_watch.clear();
  if (restored < total) {
    const size_t left = total - restored;
    rec.status = std::string(kNames[protagonist]) + " off: " + std::to_string(left) +
                 (left == 1 ? " field" : " fields") + " left (restart the game)";
  } else {
    rec.status = std::string(kNames[protagonist]) + " off (load your save)";
  }
  return restored;
}

std::string SoftSwap::SwitchOff(int protagonist, const LogFn& log) {
  std::lock_guard lock(mu_);
  if (!ValidIndex(protagonist)) return "no such protagonist";
  Record& rec = rec_[protagonist];
  if (!rec.active) {
    Log(log, std::string("soft swap off: ") + kNames[protagonist] + " was not on");
    rec.status = std::string(kWasNotOn);
    return rec.status;
  }
  UndoLocked(protagonist, log);
  return rec.status;
}

std::string SoftSwap::Tick(const LogFn& log) {
  std::lock_guard lock(mu_);
  if (!mem_ || !(rec_[0].active || rec_[1].active)) return {};
  // Leonida skips the swap's tick while PLAYER_PED_ID gives no ped (menu 0xf92-0xf99); here, a null player (R14).
  if (!targets_.local_player || !ReadPtr(*mem_, *targets_.local_player)) return {};
  std::string status;
  for (int i = 0; i < 2; ++i) {
    Record& rec = rec_[i];
    if (!rec.active) continue;
    rec.tick_status = rec.journal.Reassert(*mem_, log, CheckFor(i, true));
    if (status.empty()) status = rec.tick_status;
  }
  return status;
}

void SoftSwap::UndoAll(const LogFn& log) noexcept {
  try {
    std::lock_guard lock(mu_);
    for (int i = 0; i < 2; ++i) {
      if (!rec_[i].active) continue;
      Log(log, "soft swap: menu reload / unload, undoing it");
      UndoLocked(i, log);
    }
  } catch (...) {
    // Nothing to do: a failed lock or allocation leaves the game data as it is.
  }
}

void SoftSwap::Shutdown(const LogFn& log) noexcept {
  try {
    std::lock_guard lock(mu_);
    for (int i = 0; i < 2; ++i) {
      if (!rec_[i].active) continue;
      Log(log, "soft swap: menu reload / unload, undoing it");
      UndoLocked(i, log);
    }
    mem_.reset();  // under the same lock: no switch-on can slip in between the undo and the detach
  } catch (...) {
    // Nothing to do: a failed lock or allocation leaves the game data as it is.
  }
}

bool SoftSwap::active(int protagonist) const {
  std::lock_guard lock(mu_);
  return ValidIndex(protagonist) && rec_[protagonist].active;
}

std::optional<uint64_t> SoftSwap::body_key(int protagonist) const {
  std::lock_guard lock(mu_);
  if (!ValidIndex(protagonist) || !rec_[protagonist].active) return std::nullopt;
  return rec_[protagonist].plan.body_key;
}

std::optional<bool> SoftSwap::PlayerIsBody(int protagonist) const {
  try {
    std::lock_guard lock(mu_);
    if (!ValidIndex(protagonist) || !mem_ || !rec_[protagonist].active || !targets_.local_player) return std::nullopt;
    const auto ped = ReadPtr(*mem_, *targets_.local_player);
    if (!ped) return false;  // no ped: not the body
    const auto raw = mem_->Read(static_cast<uintptr_t>(*ped) + kPedInfo, 8);
    if (!raw) return std::nullopt;
    return *raw == rec_[protagonist].plan.body_info;
  } catch (...) {
    return std::nullopt;
  }
}

std::string SoftSwap::Watch(int protagonist) {
  try {
    std::lock_guard lock(mu_);
    if (!ValidIndex(protagonist) || !mem_ || !rec_[protagonist].active) return {};
    Record& rec = rec_[protagonist];
    // The player's body info, its key and the protagonist's map slot value: reads only.
    uint64_t info = 0;
    std::optional<uint64_t> key, slot;
    const char* name = "none";
    if (targets_.local_player) {
      if (const auto ped = ReadPtr(*mem_, *targets_.local_player)) {
        if (const auto i = ReadPtr(*mem_, static_cast<uintptr_t>(*ped) + kPedInfo)) {
          info = *i;
          key = mem_->Read(static_cast<uintptr_t>(info) + kInfoKey, 8);
          if (info == rec.plan.real.info[protagonist])
            name = protagonist == kLucia ? "Lucia's own" : "Jason's own";
          else if (info == rec.plan.body_info)
            name = "the body";
          else
            name = "other";
        }
      }
    }
    if (const auto s = FindMapSlot(*mem_, targets_, kKeys[protagonist])) slot = s->value;
    auto show = [](const std::optional<uint64_t>& v) { return v ? Hex(*v) : std::string("?"); };
    const std::string line = "soft swap watch: player info " + (info ? Hex(info) : std::string("?")) + " (" + name +
                             ") key " + show(key) + ", " + kNames[protagonist] + "'s slot " + show(slot);
    if (line == rec.last_watch) return {};
    rec.last_watch = line;
    return line;
  } catch (...) {
    return {};
  }
}

std::string SoftSwap::status(int protagonist) const {
  std::lock_guard lock(mu_);
  if (!ValidIndex(protagonist)) return {};
  const Record& rec = rec_[protagonist];
  return rec.tick_status.empty() ? rec.status : rec.tick_status;
}

SoftSwap& ProcessSwap() {
  static SoftSwap swap;
  return swap;
}

}  // namespace leonida::features::soft_swap
