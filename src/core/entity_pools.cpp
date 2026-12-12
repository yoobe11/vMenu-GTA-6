// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (game.rs, esp.rs, spawn.rs, shape.rs, scriptthread.rs)
// The entity pools' logic (entity_pools.h): Worldsmith's pool reads (game.rs player ped lookup, esp.rs and spawn.rs
// pool walks), its handle -> pointer search (a walk comparing handle_of, scriptthread.rs) and ENTITY_FROM_ID
// (shape.rs), with the slot re-checked before use.
#include "entity_pools.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace leonida::pools {

namespace {

template <class T>
std::optional<T> Rd(Source& s, uintptr_t at) {
  T v{};
  if (!s.Read(at, &v, sizeof v)) return std::nullopt;
  return v;
}

bool IsKind(uint32_t type) {
  return type == uint32_t(Kind::Vehicle) || type == uint32_t(Kind::Ped) || type == uint32_t(Kind::Object);
}

}  // namespace

Targets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base) {
  auto data = [&](const std::optional<uintptr_t>& f, int disp_at, int len) -> uintptr_t {
    const auto at = f ? RipTarget(regions, *f, disp_at, len) : std::nullopt;
    return at ? base + *at : 0;
  };
  Targets t;
  t.entity_pools = data(a.entity_pools, sig::kModShopRipDispAt, sig::kModShopRipLen);
  t.ped_pool = data(a.ped_pool, sig::kPoolRipDispAt, sig::kPoolRipLen);
  t.entity_pool_records = data(a.entity_pool_records, sig::kPoolRipDispAt, sig::kPoolRipLen);
  return t;
}

void EntityPools::Attach(std::shared_ptr<Source> src, Targets t) {
  std::lock_guard lock(mutex_);
  src_ = std::move(src);
  t_ = t;
  ++epoch_;
  cache_.clear();
}

EntityPools::State EntityPools::Snapshot() {
  std::lock_guard lock(mutex_);
  return {src_, t_, epoch_};
}

std::optional<Pool> EntityPools::PoolIn(Source& s, const Targets& t, Kind k) {
  uint64_t at = 0;
  if (t.entity_pools) at = Rd<uint64_t>(s, t.entity_pools + uintptr_t(k) * 8).value_or(0);
  if (!PtrOk(at) && k == Kind::Ped && t.ped_pool) at = Rd<uint64_t>(s, t.ped_pool).value_or(0);
  if (!PtrOk(at)) return std::nullopt;
  uint8_t h[0x34];
  if (!s.Read(uintptr_t(at), h, sizeof h)) return std::nullopt;
  auto u32 = [&](size_t o) {
    uint32_t v = 0;
    std::memcpy(&v, h + o, 4);
    return v;
  };
  auto u64 = [&](size_t o) {
    uint64_t v = 0;
    std::memcpy(&v, h + o, 8);
    return v;
  };
  const Pool p{uintptr_t(u64(0)), u32(0x8), u32(0xc), uintptr_t(u64(0x28)), u32(0x30)};
  if (!PtrOk(p.storage) || !PtrOk(p.flags) || p.elem == 0 || p.capacity == 0 || p.occupied == 0) return std::nullopt;
  return p;
}

std::optional<uint32_t> EntityPools::LiveFlag(Source& s, const Pool& p, uintptr_t entity) {
  if (entity < p.storage || (entity - p.storage) % p.elem != 0) return std::nullopt;
  const uint64_t i = (entity - p.storage) / p.elem;
  if (i >= std::min(p.capacity, kMaxSlots)) return std::nullopt;
  const auto f = Rd<uint32_t>(s, p.flags + uintptr_t(i) * 4);
  if (!f || (*f & p.occupied) != p.occupied) return std::nullopt;
  return f;
}

void EntityPools::Walk(Source& s, const Pool& p, const std::function<bool(uintptr_t, uint32_t)>& fn) {
  std::vector<uint32_t> flags(std::min(p.capacity, kMaxSlots));
  if (flags.empty() || !s.Read(p.flags, flags.data(), flags.size() * sizeof(uint32_t))) return;
  for (size_t i = 0; i < flags.size(); ++i) {
    if ((flags[i] & p.occupied) != p.occupied) continue;
    if (!fn(p.storage + i * p.elem, flags[i])) return;
  }
}

std::optional<Pool> EntityPools::PoolOf(Kind k) {
  const State st = Snapshot();
  return st.src ? PoolIn(*st.src, st.t, k) : std::nullopt;
}

bool EntityPools::IsLive(Kind k, uintptr_t entity) {
  const State st = Snapshot();
  if (!st.src) return false;
  const auto p = PoolIn(*st.src, st.t, k);
  return p && LiveFlag(*st.src, *p, entity).has_value();
}

void EntityPools::ForEach(Kind k, const std::function<bool(uintptr_t entity)>& fn) {
  const State st = Snapshot();
  if (!st.src) return;
  if (const auto p = PoolIn(*st.src, st.t, k)) Walk(*st.src, *p, [&](uintptr_t e, uint32_t) { return fn(e); });
}

std::optional<EntityHandle> EntityPools::HandleOf(uintptr_t entity) {
  const State st = Snapshot();
  if (!st.src || !PtrOk(entity)) return std::nullopt;
  return st.src->HandleOf(entity);
}

uintptr_t EntityPools::FromHandle(Kind k, EntityHandle h) {
  if (h == EntityHandle{}) return 0;
  const State st = Snapshot();
  if (!st.src) return 0;
  const auto p = PoolIn(*st.src, st.t, k);
  if (!p) return 0;
  const std::pair<uint64_t, uint64_t> key{h.lo, h.hi};
  std::optional<Cached> hit;
  {
    std::lock_guard lock(mutex_);
    if (const auto it = cache_.find(key); it != cache_.end()) hit = it->second;
  }
  if (hit) {
    const auto f = LiveFlag(*st.src, *p, hit->entity);
    if (f && (*f & kGenerationMask) == hit->generation && st.src->HandleOf(hit->entity) == h) return hit->entity;
    std::lock_guard lock(mutex_);
    cache_.erase(key);
  }
  uintptr_t found = 0;
  uint32_t generation = 0;
  Walk(*st.src, *p, [&](uintptr_t e, uint32_t flag) {
    if (st.src->HandleOf(e) != h) return true;
    found = e;
    generation = flag & kGenerationMask;
    return false;
  });
  if (!found) return 0;
  std::lock_guard lock(mutex_);
  if (epoch_ != st.epoch) return found;  // re-attached meanwhile: do not cache into the new state
  if (cache_.size() > kCacheMax) cache_.clear();
  cache_[key] = {found, generation};
  return found;
}

uintptr_t EntityPools::FromId(uint32_t id) {
  const uint32_t type = TypeOfId(id);
  if (!IsKind(type)) return 0;
  const State st = Snapshot();
  if (!st.src) return 0;
  const auto p = PoolIn(*st.src, st.t, Kind(type));
  if (!p) return 0;
  const uintptr_t e = st.src->FromId(id);
  return e && LiveFlag(*st.src, *p, e) ? e : 0;
}

EntityPools& ProcessPools() {
  static EntityPools pools;
  return pools;
}

}  // namespace leonida::pools
