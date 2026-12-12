// SPDX-License-Identifier: GPL-3.0-or-later
// Mask checks (read-only). See mask_probe.h; the layouts are docs/character-mask-map.md section 1. Credit: worldsmith
// by worldsmithh and the worldsmith contributors (GPL-3.0-or-later), outfit.rs APPEARANCE / KIT_DEF / worn / tags.
#include "mask_probe.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "leonida_tables/models.h"
#include "player_model.h"

namespace leonida::features::mask_probe {

namespace {
// Offsets from the map (section 1). All reads are 4 or 8 bytes through the guarded memory interface.
constexpr uintptr_t kPedHandle = 0x9c, kPedInfo = 0x20, kInfoKey = 0x60, kInfoKitType = 0x264;
constexpr uintptr_t kRecItems = 0x160, kRecChunks = 0x168, kRecTagGroups = 0x2d0, kRecTags = 0x2d8;
constexpr uintptr_t kItemSize = 0x28, kItemResolved = 0, kItemKit = 8, kResolvedSlot = 0x54;
constexpr uintptr_t kPoolBase = 0x70, kPoolStride = 0x78;
constexpr uintptr_t kTagGroupSize = 0x90, kTagEntries = 0x10;
constexpr uintptr_t kKitTableSize = 0x30, kKitDefs = 0x10, kKitGroupCount = 0x18, kKitGroups = 0x20, kKitReady = 0x28;
constexpr uintptr_t kKitGroupSize = 0xd0, kKitEntries = 0x10, kKitEntrySize = 12, kKitDefSize = 0x58;
constexpr uintptr_t kDefParent = 4, kDefVariantCount = 0xc, kDefVariants = 0x10, kDefSlot = 0x18;
constexpr uintptr_t kVariantSize = 0xb8, kVariantAssets = 8;
constexpr uint32_t kMaxKitGroups = 1u << 20, kMaxVariants = 1024;
constexpr uint32_t kHandleTypeMask = 0x3e0000, kHandleTypeBits = 0x60000, kHandleIndexMask = 0x1ffff;

std::string Fmt(const char* f, auto... args) {
  char buf[512];
  std::snprintf(buf, sizeof buf, f, args...);
  return buf;
}
unsigned long long U(uint64_t v) { return static_cast<unsigned long long>(v); }

std::string ModelName(uint64_t key) {
  for (const auto& m : leonida_tables::kModels)
    if (m.model == key) return m.label;
  return {};
}
}  // namespace

const char* SlotName(uint32_t slot) {
  switch (slot) {
    case kSlotHeads: return "heads";
    case kSlotBodyUppers: return "bodyuppers";
    case kSlotBodyUpper: return "bodyupper";
    case kSlotBodyLowers: return "bodylowers";
    case kSlotBodyLower: return "bodylower";
    case kSlotBodyGenitals: return "bodygenitals";
    default: return nullptr;
  }
}

MaskTargets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base) {
  auto one = [&](const std::optional<uintptr_t>& load) -> std::optional<uintptr_t> {
    if (!load) return std::nullopt;
    const auto data = RipTarget(regions, *load, sig::kSoftSwapRipDispAt, sig::kSoftSwapRipLen);
    if (!data) return std::nullopt;
    return base + *data;
  };
  MaskTargets t;
  t.appearance_stride = one(a.appearance_stride);
  t.appearance_map = one(a.appearance_map);
  t.appearance_pool = one(a.appearance_pool);
  t.kit_table = one(a.kit_table);
  return t;
}

namespace {
std::string Join(const std::vector<const char*>& names) {
  std::string s;
  for (const char* n : names) s += (s.empty() ? "" : ", ") + std::string(n);
  return s.empty() ? s : s + " not found";
}
std::string AppearanceMissing(const MaskTargets& t) {
  std::vector<const char*> v;
  if (!t.appearance_stride) v.push_back("appearance_stride");
  if (!t.appearance_map) v.push_back("appearance_map");
  if (!t.appearance_pool) v.push_back("appearance_pool");
  return Join(v);
}
}  // namespace

std::string MissingTargets(const MaskTargets& t) {
  std::vector<const char*> v;
  if (!t.appearance_stride) v.push_back("appearance_stride");
  if (!t.appearance_map) v.push_back("appearance_map");
  if (!t.appearance_pool) v.push_back("appearance_pool");
  if (!t.kit_table) v.push_back("kit_table");
  return Join(v);
}

namespace {
class ReadOnlyMemory : public GameMemory {
 public:
  explicit ReadOnlyMemory(std::shared_ptr<GameMemory> inner) : inner_(std::move(inner)) {}
  std::optional<uint64_t> Read(uintptr_t at, int width) override { return inner_ ? inner_->Read(at, width) : std::nullopt; }
  bool IsWritableData(uintptr_t, int) override { return false; }
  bool Cas(uintptr_t, int, uint64_t, uint64_t) override { return false; }

 private:
  std::shared_ptr<GameMemory> inner_;
};
}  // namespace

std::shared_ptr<GameMemory> ReadOnlyView(std::shared_ptr<GameMemory> inner) {
  return std::make_shared<ReadOnlyMemory>(std::move(inner));
}

void MaskProbe::Attach(std::shared_ptr<GameMemory> mem, const SwapTargets& soft, const MaskTargets& mask) {
  std::lock_guard lock(mu_);
  mem_ = mem ? ReadOnlyView(std::move(mem)) : nullptr;
  soft_ = soft;
  mask_ = mask;
}

std::string MaskProbe::UnavailableLooks() const {
  std::lock_guard lock(mu_);
  if (!mem_) return "not attached (the game's data is looked for when the core starts on the game)";
  return AppearanceMissing(mask_);
}

std::string MaskProbe::UnavailableWatch() const {
  std::lock_guard lock(mu_);
  if (!mem_) return "not attached (the game's data is looked for when the core starts on the game)";
  return soft_.local_player ? std::string() : std::string("local_player not found");
}

std::string MaskProbe::UnavailableInfos() const {
  std::lock_guard lock(mu_);
  if (!mem_) return "not attached (the game's data is looked for when the core starts on the game)";
  std::vector<const char*> v;
  if (!soft_.model_map) v.push_back("model_map");
  if (!soft_.model_map_count) v.push_back("model_map_count");
  if (!soft_.model_info_table) v.push_back("model_info_table");
  if (!soft_.model_info_bits) v.push_back("model_info_bits");
  if (!soft_.model_info_stride) v.push_back("model_info_stride");
  return Join(v);
}

// ---- guarded reads (every one is a read through the memory interface; nothing is written) ----

std::optional<uint32_t> MaskProbe::ReadU32(uintptr_t at) const {
  if (!mem_) return std::nullopt;
  const auto v = mem_->Read(at, 4);
  if (!v) return std::nullopt;
  return static_cast<uint32_t>(*v);
}
std::optional<uint64_t> MaskProbe::ReadU64(uintptr_t at) const {
  if (!mem_) return std::nullopt;
  return mem_->Read(at, 8);
}
std::optional<uintptr_t> MaskProbe::ReadPtr(uintptr_t at) const {
  const auto v = ReadU64(at);
  if (!v || *v < 0x10000) return std::nullopt;  // null and small values are never data
  return static_cast<uintptr_t>(*v);
}

uintptr_t MaskProbe::PlayerPed() const {
  std::lock_guard lock(mu_);
  if (!soft_.local_player) return 0;
  const auto p = ReadPtr(*soft_.local_player);
  return p ? *p : 0;
}

std::optional<uint32_t> MaskProbe::KitType(uintptr_t info) const {
  const auto v = ReadU32(info + kInfoKitType);
  if (!v) return std::nullopt;
  return *v != kKitTypeMarker ? 1u : 0u;
}

// The appearance lookup (map section 1), as reads. `why` gets "<what> unreadable" or "no record".
std::optional<uintptr_t> MaskProbe::AppearanceOf(uintptr_t handle_in, std::string* why) const {
  const uint32_t h = static_cast<uint32_t>(handle_in);
  if ((h & kHandleTypeMask) != kHandleTypeBits) {
    *why = "no record";
    return std::nullopt;
  }
  const auto stride = ReadU32(*mask_.appearance_stride);
  if (!stride) { *why = "appearance stride unreadable"; return std::nullopt; }
  const auto map = ReadPtr(*mask_.appearance_map);
  if (!map) { *why = "appearance map unreadable"; return std::nullopt; }
  const uint32_t idx = (h & kHandleIndexMask) * *stride + 7;
  const uintptr_t at = *map + static_cast<uintptr_t>(idx) * 2;
  const auto word = ReadU32(at & ~uintptr_t{3});  // the u16 lies inside its aligned dword
  if (!word) { *why = "appearance slot unreadable"; return std::nullopt; }
  const uint32_t slot = (at & 2) ? (*word >> 16) : (*word & 0xffff);
  if (slot == 0xffff) { *why = "no record"; return std::nullopt; }
  const auto pool = ReadPtr(*mask_.appearance_pool);
  if (!pool) { *why = "appearance pool unreadable"; return std::nullopt; }
  const auto base = ReadU64(*pool + kPoolBase);
  const auto step = ReadU64(*pool + kPoolStride);
  if (!base || !step) { *why = "appearance pool unreadable"; return std::nullopt; }
  const uint64_t rec = static_cast<uint64_t>(slot) * *step + *base;
  if (rec < 0x10000) { *why = "no record"; return std::nullopt; }
  return static_cast<uintptr_t>(rec);
}

std::optional<MaskProbe::Item> MaskProbe::ReadItem(uintptr_t rec, size_t i) const {
  const auto chunk = ReadPtr(rec + kRecChunks + (i / 3) * 8);
  if (!chunk) return std::nullopt;
  const uintptr_t item = *chunk + (i % 3) * kItemSize;
  const auto resolved = ReadPtr(item + kItemResolved);
  const auto kitrec = ReadPtr(item + kItemKit);
  if (!resolved || !kitrec) return std::nullopt;
  const auto slot = ReadU32(*resolved + kResolvedSlot);
  const auto kit = ReadU32(*kitrec);
  const auto var = ReadU32(*kitrec + 4);
  if (!slot || !kit || !var) return std::nullopt;
  return Item{*slot, *kit, *var};
}

// The kit definition lookup (map section 1): a hash table of 16-slot groups; control byte = kit & 0x7f (0x80 = empty),
// group = (kit >> 7) & (groups - 1), probing on to the next group until one has an empty slot.
std::optional<uintptr_t> MaskProbe::KitDef(uint32_t type, uint32_t kit, bool* capped) const {
  if (!mask_.kit_table) return std::nullopt;
  const auto tables = ReadPtr(*mask_.kit_table);
  if (!tables) return std::nullopt;
  const uintptr_t tab = *tables + static_cast<uintptr_t>(type & 0xff) * kKitTableSize;
  const auto ready = ReadU32(tab + kKitReady);
  const auto count = ReadU32(tab + kKitGroupCount);
  const auto groups = ReadPtr(tab + kKitGroups);
  const auto defs = ReadPtr(tab + kKitDefs);
  if (!ready || (*ready & 0xff) != 1 || !count || !groups || !defs) return std::nullopt;
  if (*count == 0 || *count > kMaxKitGroups || (*count & (*count - 1)) != 0) return std::nullopt;
  const uint32_t mask = *count - 1;
  const uint8_t ctrl = static_cast<uint8_t>(kit & 0x7f);
  uint32_t g = (kit >> 7) & mask;
  for (uint32_t probe = 0; probe < *count; ++probe, g = (g + 1) & mask) {
    if (probe >= kMaxKitProbeGroups) {  // a damaged table must not stall the script thread
      if (capped) *capped = true;
      return std::nullopt;
    }
    const uintptr_t grp = *groups + static_cast<uintptr_t>(g) * kKitGroupSize;
    const auto lo = ReadU64(grp), hi = ReadU64(grp + 8);
    if (!lo || !hi) return std::nullopt;
    bool empty = false;
    for (int i = 0; i < 16; ++i) {
      const uint8_t c = static_cast<uint8_t>((i < 8 ? *lo >> (8 * i) : *hi >> (8 * (i - 8))) & 0xff);
      if (c == 0x80) empty = true;
      if (c != ctrl) continue;
      const uintptr_t entry = grp + kKitEntries + static_cast<uintptr_t>(i) * kKitEntrySize;
      const auto key = ReadU32(entry);
      if (!key || *key != kit) continue;
      const auto index = ReadU32(entry + 4);
      if (!index) return std::nullopt;
      return *defs + static_cast<uintptr_t>(*index) * kKitDefSize;
    }
    if (empty) return std::nullopt;
  }
  return std::nullopt;
}

void MaskProbe::DumpKitDef(const std::string& label, uint32_t type, const Item& item,
                           std::vector<std::string>* out) const {
  bool capped = false;
  const auto def = KitDef(type, item.kit, &capped);
  if (!def) {
    out->push_back(Fmt("mask check: %s: kit 0x%08x definition not found%s", label.c_str(), item.kit,
                       capped ? " (probe cap)" : ""));
    return;
  }
  const auto slot = ReadU32(*def + kDefSlot);
  const auto parent = ReadU32(*def + kDefParent);
  const auto count = ReadU32(*def + kDefVariantCount);
  if (!slot || !parent || !count) {
    out->push_back(Fmt("mask check: %s: kit 0x%08x definition unreadable", label.c_str(), item.kit));
    return;
  }
  out->push_back(Fmt("mask check: %s: kit 0x%08x def slot 0x%08x parent 0x%08x variants %u", label.c_str(), item.kit,
                     *slot, *parent, *count));
  // The chosen variant: in the kit itself, else in its parents (the game's own variant lookup walks them).
  uintptr_t cur = *def;
  uint32_t cur_kit = item.kit;
  for (size_t step = 0; step <= kMaxVariantWalk; ++step) {
    const auto n = ReadU32(cur + kDefVariantCount);
    const auto vars = ReadPtr(cur + kDefVariants);
    if (!n || (*n != 0 && !vars)) {
      out->push_back(Fmt("mask check: %s: kit 0x%08x variant list unreadable", label.c_str(), cur_kit));
      return;
    }
    if (vars) {
      for (uint32_t v = 0; v < std::min(*n, kMaxVariants); ++v) {
        const uintptr_t at = *vars + static_cast<uintptr_t>(v) * kVariantSize;
        const auto id = ReadU32(at);
        if (!id) {
          out->push_back(Fmt("mask check: %s: kit 0x%08x variant 0x%08x unreadable (variant id at index %u)",
                             label.c_str(), cur_kit, item.variant, v));
          return;
        }
        if (*id != item.variant) continue;
        const auto a0 = ReadU64(at + kVariantAssets), a1 = ReadU64(at + kVariantAssets + 8),
                   a2 = ReadU64(at + kVariantAssets + 16), a3 = ReadU64(at + kVariantAssets + 24);
        if (!a0 || !a1 || !a2 || !a3) {
          out->push_back(Fmt("mask check: %s: variant 0x%08x unreadable", label.c_str(), item.variant));
          return;
        }
        const std::string where = step ? Fmt(" (in parent kit 0x%08x)", cur_kit) : std::string();
        out->push_back(Fmt("mask check: %s: variant 0x%08x%s assets 0x%016llx 0x%016llx 0x%016llx 0x%016llx",
                           label.c_str(), item.variant, where.c_str(), U(*a0), U(*a1), U(*a2), U(*a3)));
        return;
      }
    }
    const auto parent_kit = ReadU32(cur + kDefParent);
    if (!parent_kit || *parent_kit == 0) break;
    const auto next = KitDef(type, *parent_kit, &capped);
    if (!next) {
      if (capped) {
        out->push_back(Fmt("mask check: %s: parent kit 0x%08x not found (probe cap)", label.c_str(), *parent_kit));
        return;
      }
      break;
    }
    cur = *next;
    cur_kit = *parent_kit;
  }
  out->push_back(Fmt("mask check: %s: variant 0x%08x not in the kit or its parents", label.c_str(), item.variant));
}

void MaskProbe::DumpOne(const PedRef& ref, std::vector<std::string>* out) const {
  const std::string& L = ref.label;
  uint32_t handle = ref.handle;
  if (handle == 0 && ref.ped == 0) {
    out->push_back(Fmt("mask check: %s: skipped, no handle and no ped pointer", L.c_str()));
    return;
  }
  if (handle == 0) {
    const auto h = ReadU32(ref.ped + kPedHandle);
    if (!h) {
      out->push_back(Fmt("mask check: %s: ped handle unreadable", L.c_str()));
      return;
    }
    handle = *h;
  }
  // Header: the ped pointer, its model info and key, and the name when the tables know it.
  std::string head = Fmt("mask check: %s: handle 0x%08x", L.c_str(), handle);
  uint32_t type = kKitTypeNormal;
  if (ref.ped == 0) {
    head += " ped unknown (a handle gives the look, not the model info)";
  } else {
    head += Fmt(" ped 0x%llx", U(ref.ped));
    const auto info = ReadPtr(ref.ped + kPedInfo);
    if (!info) {
      head += " info unreadable";
    } else {
      head += Fmt(" info 0x%llx", U(*info));
      const auto key = ReadU64(*info + kInfoKey);
      if (key) {
        head += Fmt(" model 0x%016llx", U(*key));
        if (const std::string name = ModelName(*key); !name.empty()) head += " (" + name + ")";
      } else {
        head += " model unreadable";
      }
      if (const auto t = KitType(*info)) type = *t;
    }
  }
  out->push_back(head);
  if (ref.has_script)
    out->push_back(Fmt("mask check: %s: script handle 0x%llx:0x%llx, +0x9c handle 0x%08x, low 32 bits %s", L.c_str(),
                       U(ref.script_lo), U(ref.script_hi), handle,
                       static_cast<uint32_t>(ref.script_lo) == handle ? "equal" : "differ"));
  if (!mask_.appearance_stride || !mask_.appearance_map || !mask_.appearance_pool) {
    out->push_back(Fmt("mask check: %s: appearance lookup targets not found", L.c_str()));
    return;
  }
  std::string why;
  const auto rec = AppearanceOf(handle, &why);
  if (!rec) {
    if (why == "no record")
      out->push_back(Fmt("mask check: %s: no appearance record for handle 0x%08x", L.c_str(), handle));
    else
      out->push_back(Fmt("mask check: %s: %s", L.c_str(), why.c_str()));
    return;
  }
  out->push_back(Fmt("mask check: %s: kit type %u%s", L.c_str(), type,
                     ref.ped == 0 ? " (assumed: no model info)" : ""));
  const auto count = ReadU32(*rec + kRecItems);
  if (!count) {
    out->push_back(Fmt("mask check: %s: appearance item count unreadable", L.c_str()));
  } else {
    out->push_back(Fmt("mask check: %s: appearance items %u", L.c_str(), *count));
    if (*count > kMaxItems)
      out->push_back(Fmt("mask check: %s: item list cut at %zu of %u", L.c_str(), kMaxItems, *count));
    bool no_kits_said = false;
    for (size_t i = 0; i < std::min<size_t>(*count, kMaxItems); ++i) {
      const auto item = ReadItem(*rec, i);
      if (!item) {
        out->push_back(Fmt("mask check: %s: item %zu unreadable", L.c_str(), i));
        continue;
      }
      const char* name = SlotName(item->slot);
      out->push_back(Fmt("mask check: %s: item %zu slot 0x%08x%s%s%s kit 0x%08x variant 0x%08x", L.c_str(), i,
                         item->slot, name ? " (" : "", name ? name : "", name ? ")" : "", item->kit, item->variant));
      // The definition and the variant record: for "heads" and for any slot the doc does not name.
      if (item->slot == kSlotHeads || !name) {
        if (mask_.kit_table) {
          DumpKitDef(L, type, *item, out);
        } else if (!no_kits_said) {
          out->push_back(Fmt("mask check: %s: kit definitions not shown (kit_table not found)", L.c_str()));
          no_kits_said = true;
        }
      }
    }
  }
  // The tag groups (0x90 bytes each: 16 control bytes, then 16 key/value pairs of u32).
  const auto groups = ReadU32(*rec + kRecTagGroups);
  const auto tags = ReadPtr(*rec + kRecTags);
  if (!groups || (*groups != 0 && !tags)) {
    out->push_back(Fmt("mask check: %s: tags unreadable", L.c_str()));
    return;
  }
  out->push_back(Fmt("mask check: %s: tag groups %u", L.c_str(), *groups));
  if (*groups > kMaxTagGroups)
    out->push_back(Fmt("mask check: %s: tag groups cut at %zu of %u", L.c_str(), kMaxTagGroups, *groups));
  for (size_t g = 0; g < std::min<size_t>(*groups, kMaxTagGroups); ++g) {
    const uintptr_t grp = *tags + g * kTagGroupSize;
    const auto lo = ReadU64(grp), hi = ReadU64(grp + 8);
    if (!lo || !hi) {
      out->push_back(Fmt("mask check: %s: tags group %zu unreadable", L.c_str(), g));
      continue;
    }
    std::string line = Fmt("mask check: %s: tags group %zu:", L.c_str(), g);
    bool any = false;
    for (int i = 0; i < 16; ++i) {
      const uint8_t c = static_cast<uint8_t>((i < 8 ? *lo >> (8 * i) : *hi >> (8 * (i - 8))) & 0xff);
      if (c >= 0x80) continue;
      const auto key = ReadU32(grp + kTagEntries + static_cast<uintptr_t>(i) * 8);
      const auto val = ReadU32(grp + kTagEntries + static_cast<uintptr_t>(i) * 8 + 4);
      if (!key || !val) {
        line += " (entry unreadable)";
        continue;
      }
      line += Fmt(" 0x%08x=0x%08x%s", *key, *val, *key == kTagTone ? " (tone)" : "");
      any = true;
    }
    if (!any) line += " (empty)";
    out->push_back(line);
  }
}

std::vector<std::string> MaskProbe::DumpLooks(const std::vector<PedRef>& peds) {
  std::lock_guard lock(mu_);
  std::vector<std::string> out;
  if (!mem_) {
    out.push_back("mask check: look dump unavailable: not attached");
    return out;
  }
  for (const PedRef& p : peds) DumpOne(p, &out);
  return out;
}

std::vector<std::string> MaskProbe::DumpModelInfos() {
  std::lock_guard lock(mu_);
  std::vector<std::string> out;
  if (!mem_) {
    out.push_back("mask check: model info dump unavailable: not attached");
    return out;
  }
  const std::pair<const char*, uint64_t> models[] = {{"Lucia", soft_swap::ProtagonistKey(soft_swap::kLucia)},
                                                     {"Mandy", kPlayAsModels[0].key},
                                                     {"Jason", soft_swap::ProtagonistKey(soft_swap::kJason)}};
  for (const auto& [name, key] : models) {
    const auto slot = soft_swap::FindMapSlot(*mem_, soft_, key);
    const auto info = slot ? soft_swap::ModelInfo(*mem_, soft_, slot->value) : std::nullopt;
    if (!info) {
      out.push_back(Fmt("mask check: model info %s (key 0x%016llx): not loaded", name, U(key)));
      continue;
    }
    out.push_back(Fmt("mask check: model info %s (key 0x%016llx): info 0x%llx", name, U(key), U(*info)));
    for (size_t off = 0; off < kInfoDumpBytes; off += 16) {
      const auto lo = ReadU64(*info + off), hi = ReadU64(*info + off + 8);
      if (!lo || !hi) {
        out.push_back(Fmt("mask check: model info %s +0x%04zx unreadable", name, off));
        continue;
      }
      std::string row = Fmt("mask check: model info %s +0x%04zx:", name, off);
      for (int i = 0; i < 16; ++i) {
        const uint64_t w = i < 8 ? *lo : *hi;
        row += Fmt(" %02x", static_cast<unsigned>((w >> (8 * (i % 8))) & 0xff));
      }
      out.push_back(row);
    }
  }
  return out;
}

// ---- P2 ----

std::string MaskProbe::WatchState(const Flags& flags) const {
  uintptr_t ped = 0;
  if (soft_.local_player)
    if (const auto p = ReadPtr(*soft_.local_player)) ped = *p;
  std::string s = Fmt("ped=0x%llx", U(ped));
  std::string handle = "n/a", info = "n/a", model = "n/a", heads = "n/a", hair = "n/a", items = "n/a";
  if (ped != 0) {
    const auto h = ReadU32(ped + kPedHandle);
    if (h) handle = Fmt("0x%x", *h);
    if (const auto i = ReadPtr(ped + kPedInfo)) {
      info = Fmt("0x%llx", U(*i));
      if (const auto k = ReadU64(*i + kInfoKey)) model = Fmt("0x%llx", U(*k));
    }
    std::string why;
    if (h && mask_.appearance_stride && mask_.appearance_map && mask_.appearance_pool) {
      if (const auto rec = AppearanceOf(*h, &why)) {
        if (const auto n = ReadU32(*rec + kRecItems)) {
          items = Fmt("%u", *n);
          bool got_heads = false, got_hair = false;
          for (size_t i = 0; i < std::min<size_t>(*n, kMaxItems) && !(got_heads && got_hair); ++i) {
            const auto item = ReadItem(*rec, i);
            if (!item) continue;
            if (item->slot == kSlotHeads && !got_heads) {
              heads = Fmt("0x%x", item->kit);
              got_heads = true;
            } else if (!SlotName(item->slot) && !got_hair) {
              hair = Fmt("0x%x", item->kit);  // the first slot the doc does not name: the hair candidate
              got_hair = true;
            }
          }
        }
      }
    }
  }
  s += " handle=" + handle + " info=" + info + " model=" + model + " heads=" + heads + " hair=" + hair +
       " items=" + items;
  s += Fmt(" dead=%d arrested=%d loading=%d switching=%d", flags.dead, flags.arrested, flags.loading, flags.switching);
  return s;
}

void MaskProbe::WatchStart() {
  std::lock_guard lock(mu_);
  watching_ = true;
  have_state_ = false;
  last_state_.clear();
  logged_at_.clear();
  suppressed_ = 0;
  last_change_ms_ = 0;
}

std::vector<std::string> MaskProbe::WatchPoll(const Flags& flags, uint64_t now_ms) {
  std::lock_guard lock(mu_);
  std::vector<std::string> out;
  if (!watching_ || !mem_) return out;
  const std::string state = WatchState(flags);
  // Quiet again after a capped burst: one summary line.
  if (suppressed_ > 0 && now_ms >= last_change_ms_ + kWatchQuietMs) {
    out.push_back(Fmt("mask check: %zu changes not logged; now: %s", suppressed_, state.c_str()));
    suppressed_ = 0;
    last_state_ = state;  // the summary carries the settled state: it is not logged again
    logged_at_.clear();
    last_change_ms_ = now_ms;
    return out;
  }
  if (have_state_ && state == last_state_) return out;
  const bool first = !have_state_;
  have_state_ = true;
  last_state_ = state;
  last_change_ms_ = now_ms;
  while (!logged_at_.empty() && logged_at_.front() + kWatchQuietMs <= now_ms) logged_at_.pop_front();
  if (logged_at_.size() >= kWatchMaxLinesPerSecond) {
    ++suppressed_;
    return out;
  }
  logged_at_.push_back(now_ms);
  out.push_back(std::string("mask check: ") + (first ? "watch on: " : "change: ") + state);
  return out;
}

std::vector<std::string> MaskProbe::WatchStop() {
  std::lock_guard lock(mu_);
  std::vector<std::string> out;
  if (!watching_) return out;
  if (suppressed_ > 0)
    out.push_back(Fmt("mask check: %zu changes not logged; last: %s", suppressed_, last_state_.c_str()));
  out.push_back("mask check: watch off");
  watching_ = false;
  have_state_ = false;
  suppressed_ = 0;
  logged_at_.clear();
  return out;
}

MaskProbe& ProcessProbe() {
  static MaskProbe probe;
  return probe;
}

}  // namespace leonida::features::mask_probe
