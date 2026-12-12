// SPDX-License-Identifier: GPL-3.0-or-later
// Soft swap targets (docs/soft-swap-map.md, "On Xbox 1.0.2.1"): the signatures, the RIP decode, and on the real
// image (when present) the cross-check against Worldsmith's RVAs.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "addresses.h"
#include "resolver.h"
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

// One field of Addresses, the signature that finds it and the load's place inside that signature.
struct SoftField {
  const char* name;
  const char* sig;
  uintptr_t at;
  std::optional<uintptr_t> Addresses::*field;
};
std::vector<SoftField> SoftFields() {
  return {{"model_map_count", sig::kSoftSwapModelByHash, sig::kSoftSwapMapCountAt, &Addresses::model_map_count},
          {"model_map", sig::kSoftSwapModelByHash, sig::kSoftSwapMapAt, &Addresses::model_map},
          {"model_info_bits", sig::kSoftSwapModelInfo, sig::kSoftSwapInfoBitsAt, &Addresses::model_info_bits},
          {"model_info_table", sig::kSoftSwapModelInfo, sig::kSoftSwapInfoTableAt, &Addresses::model_info_table},
          {"model_info_stride", sig::kSoftSwapModelInfo, sig::kSoftSwapInfoStrideAt, &Addresses::model_info_stride},
          {"local_player", sig::kSoftSwapLocalPlayer, sig::kSoftSwapLocalPlayerAt, &Addresses::local_player}};
}
const char* const kSoftSigs[] = {sig::kSoftSwapModelByHash, sig::kSoftSwapModelInfo, sig::kSoftSwapLocalPlayer};
constexpr size_t kSoftPlant[] = {0x100, 0x600, 0xA00};  // where each signature is planted in the synthetic image
}  // namespace

TEST(Addresses, SoftSwapSignaturesResolveOnSyntheticImage) {
  Bytes img(0x2000, 0x90);
  for (size_t i = 0; i < std::size(kSoftSigs); ++i) Put(img, kSoftPlant[i], Concrete(kSoftSigs[i]));
  const Addresses a = ResolveAll(img);
  for (const auto& f : SoftFields()) {
    const size_t sig_index = std::find(std::begin(kSoftSigs), std::end(kSoftSigs), f.sig) - std::begin(kSoftSigs);
    ASSERT_LT(sig_index, std::size(kSoftSigs)) << f.name;
    ASSERT_TRUE((a.*f.field).has_value()) << f.name;
    EXPECT_EQ(*(a.*f.field), kSoftPlant[sig_index] + f.at) << f.name;
  }
}

TEST(Addresses, SoftSwapSignatureTwiceIsNotFound) {
  for (size_t twice = 0; twice < std::size(kSoftSigs); ++twice) {
    Bytes img(0x2000, 0x90);
    for (size_t i = 0; i < std::size(kSoftSigs); ++i) Put(img, kSoftPlant[i], Concrete(kSoftSigs[i]));
    Put(img, 0x1400, Concrete(kSoftSigs[twice]));
    const Addresses a = ResolveAll(img);
    for (const auto& f : SoftFields()) {
      EXPECT_EQ((a.*f.field).has_value(), f.sig != kSoftSigs[twice]) << f.name << " (twice: " << twice << ")";
    }
  }
}

TEST(Addresses, SoftSwapEmptyImageResolvesNothing) {
  const Addresses a = ResolveAll({});
  for (const auto& f : SoftFields()) EXPECT_FALSE((a.*f.field).has_value()) << f.name;
}

TEST(Addresses, RipTargetDecodesTheDisplacement) {
  // mov rax, [rip + disp] = 48 8B 05 disp32 (7 bytes); the target is the instruction's end + disp.
  Bytes code(0x40, 0x90);
  const int32_t fwd = 0x1234, back = -0x30;
  Put(code, 0x10, {0x48, 0x8B, 0x05});
  std::memcpy(code.data() + 0x13, &fwd, 4);
  Put(code, 0x20, {0x48, 0x8B, 0x05});
  std::memcpy(code.data() + 0x23, &back, 4);
  const ScanRegion regions[] = {{std::span<const uint8_t>(code.data(), 0x8), 0x1000},
                                {std::span<const uint8_t>(code.data() + 0x8, code.size() - 0x8), 0x5008}};
  // Offsets are image offsets: byte 0x10 of `code` sits at 0x5010.
  EXPECT_EQ(RipTarget(regions, 0x5010, 3, 7), std::optional<uintptr_t>(0x5017 + 0x1234));
  EXPECT_EQ(RipTarget(regions, 0x5020, 3, 7), std::optional<uintptr_t>(0x5027 - 0x30));
  // Not inside any region, or the displacement runs past its region's end: nullopt.
  EXPECT_EQ(RipTarget(regions, 0x3000, 3, 7), std::nullopt);
  EXPECT_EQ(RipTarget(regions, 0x1006, 3, 7), std::nullopt);
  EXPECT_EQ(RipTarget(regions, 0x5008 + code.size() - 0x8 - 5, 3, 7), std::nullopt);
  // A target below the image start: nullopt.
  const int32_t under = -0x6000;
  std::memcpy(code.data() + 0x13, &under, 4);
  EXPECT_EQ(RipTarget(regions, 0x5010, 3, 7), std::nullopt);
  // Bad geometry: nullopt.
  EXPECT_EQ(RipTarget(regions, 0x5010, -1, 7), std::nullopt);
  EXPECT_EQ(RipTarget(regions, 0x5010, 3, 6), std::nullopt);
}

// Mask checks (docs/character-mask-map.md section 1): the appearance lookup is found through its caller's call and
// accepted only if the call's target has the expected body (the game holds a byte-identical twin elsewhere).
namespace {
constexpr size_t kMaskCaller = 0x100, kMaskBody = 0x400, kMaskTwin = 0x800, kMaskKit = 0xC00, kMaskKitBody = 0x1000,
                 kMaskKitCaller = 0x1200;

// A kit wrapper at `at` whose jump lands on `target`.
void PutKitWrapper(Bytes& img, size_t at, size_t target) {
  Put(img, at, Concrete(sig::kMaskKitDef));
  const int32_t disp = static_cast<int32_t>(target) - static_cast<int32_t>(at + sig::kMaskKitJumpAt + 5);
  std::memcpy(img.data() + at + sig::kMaskKitJumpAt + 1, &disp, 4);
}
// The variant lookup at `at`, calling `target`.
void PutKitCaller(Bytes& img, size_t at, size_t target) {
  Put(img, at, Concrete(sig::kMaskKitCaller));
  const int32_t disp = static_cast<int32_t>(target) - static_cast<int32_t>(at + sig::kMaskKitCallAt + 5);
  std::memcpy(img.data() + at + sig::kMaskKitCallAt + 1, &disp, 4);
}

Bytes MaskImage(size_t call_target) {
  Bytes img(0x2000, 0x90);
  Put(img, kMaskCaller, Concrete(sig::kMaskAppearanceCaller));
  const int32_t disp = static_cast<int32_t>(call_target) - static_cast<int32_t>(kMaskCaller + sig::kMaskCallAt + 5);
  std::memcpy(img.data() + kMaskCaller + sig::kMaskCallAt + 1, &disp, 4);
  Put(img, kMaskBody, Concrete(sig::kMaskAppearanceBody));
  Put(img, kMaskTwin, Concrete(sig::kMaskAppearanceBody));  // the twin: same bytes, nobody calls it from the caller
  Put(img, kMaskKitBody, Concrete(sig::kMaskKitLookupBody));
  PutKitWrapper(img, kMaskKit, kMaskKitBody);
  PutKitCaller(img, kMaskKitCaller, kMaskKit);
  PutKitWrapper(img, 0x1400, kMaskKitBody);  // a look-alike wrapper of another table: nobody calls it from the caller
  return img;
}
}  // namespace

TEST(Addresses, MaskSignaturesResolveOnSyntheticImage) {
  const Addresses a = ResolveAll(MaskImage(kMaskBody));
  ASSERT_TRUE(a.appearance_stride && a.appearance_map && a.appearance_pool && a.kit_table);
  EXPECT_EQ(*a.appearance_stride, kMaskBody + sig::kMaskAppearanceStrideAt);
  EXPECT_EQ(*a.appearance_map, kMaskBody + sig::kMaskAppearanceMapAt);
  EXPECT_EQ(*a.appearance_pool, kMaskBody + sig::kMaskAppearancePoolAt);
  EXPECT_EQ(*a.kit_table, kMaskKit + sig::kMaskKitTableAt);
}

TEST(Addresses, MaskAppearanceFollowsTheCallNotTheTwin) {
  const Addresses a = ResolveAll(MaskImage(kMaskTwin));  // the caller calls the other copy: that one is used
  ASSERT_TRUE(a.appearance_stride);
  EXPECT_EQ(*a.appearance_stride, kMaskTwin + sig::kMaskAppearanceStrideAt);
}

TEST(Addresses, MaskAppearanceNeedsTheExpectedBodyAtTheCallTarget) {
  Bytes img = MaskImage(kMaskBody);
  img[kMaskBody + 5] ^= 0xFF;  // a byte inside the cmp: not the lookup any more
  Addresses a = ResolveAll(img);
  EXPECT_FALSE(a.appearance_stride || a.appearance_map || a.appearance_pool);
  EXPECT_TRUE(a.kit_table.has_value());  // the kit table is independent
  a = ResolveAll(MaskImage(0x1800));  // calls into padding
  EXPECT_FALSE(a.appearance_stride.has_value());
}

TEST(Addresses, MaskKitWrapperIsFoundThroughItsCallerAndCheckedByItsJump) {
  Bytes img = MaskImage(kMaskBody);
  Addresses a = ResolveAll(img);
  ASSERT_TRUE(a.kit_table.has_value());  // a look-alike wrapper exists too: the caller's target is used
  EXPECT_EQ(*a.kit_table, kMaskKit + sig::kMaskKitTableAt);
  Bytes bad_body = img;
  bad_body[kMaskKitBody + 4] ^= 0xFF;  // the jump lands on something else
  EXPECT_FALSE(ResolveAll(bad_body).kit_table.has_value());
  Bytes bad_wrapper = img;
  PutKitCaller(bad_wrapper, kMaskKitCaller, 0x1800);  // the caller calls padding, not a wrapper
  EXPECT_FALSE(ResolveAll(bad_wrapper).kit_table.has_value());
}

TEST(Addresses, MaskSignaturesTwiceAreNotFound) {
  Bytes img = MaskImage(kMaskBody);
  Put(img, 0x1400, Concrete(sig::kMaskAppearanceCaller));
  EXPECT_FALSE(ResolveAll(img).appearance_stride.has_value());
  img = MaskImage(kMaskBody);
  PutKitCaller(img, 0x1600, kMaskKit);  // a second caller: the signature is not unique
  const Addresses a = ResolveAll(img);
  EXPECT_FALSE(a.kit_table.has_value());
  EXPECT_TRUE(a.appearance_stride.has_value());
  EXPECT_FALSE(ResolveAll({}).kit_table.has_value());
}

// The darner image (file layout), loaded once per test: the executable sections are cut out at their RVAs, as the
// game's regions are (game.h). nullopt if LEONIDA_GAME_IMAGE is unset or the file is not a PE image.
namespace {
struct RealImage {
  Bytes file;
  std::vector<ScanRegion> regions;  // views into `file` (a move keeps them valid; do not copy)
};
std::optional<RealImage> LoadRealImage() {
  const auto image = leonida::test::GameImagePath();
  if (!image) return std::nullopt;
  std::ifstream fin(*image, std::ios::binary);
  if (!fin) return std::nullopt;
  RealImage out;
  out.file.assign(std::istreambuf_iterator<char>(fin), std::istreambuf_iterator<char>());
  const Bytes& file = out.file;
  auto rd32 = [&](size_t o) { uint32_t v = 0; std::memcpy(&v, file.data() + o, 4); return v; };
  auto rd16 = [&](size_t o) { uint16_t v = 0; std::memcpy(&v, file.data() + o, 2); return v; };
  if (file.size() <= 0x400u) return std::nullopt;
  const size_t pe = rd32(0x3C);
  if (pe + 24 > file.size() || rd32(pe) != 0x00004550u) return std::nullopt;
  const size_t nsec = rd16(pe + 6);
  const size_t sec = pe + 24 + rd16(pe + 20);
  if (sec + nsec * 40 > file.size()) return std::nullopt;
  for (size_t i = 0; i < nsec; ++i) {
    const size_t h = sec + i * 40;
    const uint32_t vsize = rd32(h + 8), va = rd32(h + 12), rawsize = rd32(h + 16), raw = rd32(h + 20);
    if (!(rd32(h + 36) & 0x20000000u)) continue;  // IMAGE_SCN_MEM_EXECUTE
    if (size_t(raw) + std::min(rawsize, vsize) > file.size()) return std::nullopt;
    out.regions.push_back({std::span<const uint8_t>(file.data() + raw, std::min(rawsize, vsize)), va});
  }
  if (out.regions.empty()) return std::nullopt;
  return out;
}
}  // namespace

// On the real image each signature matches once and each decoded target equals Worldsmith's RVA (spawn.rs:322-337
// and build.rs:30; docs/worldsmith-architecture.md:150, :426). Evidence only: src/ holds no RVA.
TEST(Addresses, SoftSwapRealImageMatchesWorldsmith) {
  if (!leonida::test::GameImagePath()) GTEST_SKIP() << leonida::test::kNoGameImage;
  const std::optional<RealImage> img = LoadRealImage();
  ASSERT_TRUE(img.has_value()) << "LEONIDA_GAME_IMAGE is not a PE image with executable sections";
  const std::vector<ScanRegion>& regions = img->regions;
  const Addresses a = ResolveAllRegions(regions);
  auto data = [&](const std::optional<uintptr_t>& f) -> std::optional<uintptr_t> {
    if (!f) return std::nullopt;
    return RipTarget(regions, *f, sig::kSoftSwapRipDispAt, sig::kSoftSwapRipLen);
  };
  // The functions the signatures sit in: Worldsmith's model_by_hash (spawn.rs:333) and its tail-called helper.
  ASSERT_TRUE(a.model_map && a.model_map_count && a.model_info_table && a.model_info_bits && a.model_info_stride &&
              a.local_player);
  EXPECT_EQ(*a.model_map_count - sig::kSoftSwapMapCountAt, 0xbf810u);
  EXPECT_EQ(*a.model_info_bits - sig::kSoftSwapInfoBitsAt, 0x4e929d0u);
  EXPECT_EQ(data(a.model_map), std::optional<uintptr_t>(0x76d5cd0u));          // read in Worldsmith's model_by_hash
  EXPECT_EQ(data(a.model_map_count), std::optional<uintptr_t>(0x76d5cd4u));    // the map + 4
  EXPECT_EQ(data(a.model_info_table), std::optional<uintptr_t>(0x76d5c98u));   // spawn.rs:325
  EXPECT_EQ(data(a.model_info_bits), std::optional<uintptr_t>(0x76d5cc0u));    // spawn.rs:323
  EXPECT_EQ(data(a.model_info_stride), std::optional<uintptr_t>(0x76d5ca0u));  // the table + 8
  EXPECT_EQ(data(a.local_player), std::optional<uintptr_t>(0xab56e38u));       // build.rs:30 local_player
  // model_by_hash ends in `jmp rel32` to the model-info helper, 0xde bytes into its signature.
  const uintptr_t jmp_at = *a.model_map_count - sig::kSoftSwapMapCountAt + 0xde;
  EXPECT_EQ(RipTarget(regions, jmp_at, 1, 5), std::optional<uintptr_t>(*a.model_info_bits - sig::kSoftSwapInfoBitsAt));

  // Mask checks: on this build the lookup is the function the caller calls, and the kit table is the one the doc
  // names (docs/character-mask-map.md section 1; worldsmith outfit.rs APPEARANCE 0x050a16e0, KIT_DEF 0x00065fb0).
  EXPECT_TRUE(a.kit_table.has_value());
  ASSERT_TRUE(a.appearance_stride && a.appearance_map && a.appearance_pool && a.kit_table);
  EXPECT_EQ(*a.appearance_stride - sig::kMaskAppearanceStrideAt, 0x50a16e0u);
  EXPECT_EQ(*a.kit_table - sig::kMaskKitTableAt, 0x65fb0u);  // the wrapper the variant lookup calls
  EXPECT_EQ(data(a.appearance_stride), std::optional<uintptr_t>(0xabbeeccu));
  EXPECT_EQ(data(a.appearance_map), std::optional<uintptr_t>(0xabbeed8u));
  EXPECT_EQ(data(a.appearance_pool), std::optional<uintptr_t>(0xabbeee8u));
  EXPECT_EQ(data(a.kit_table), std::optional<uintptr_t>(0xab566c0u));
}

// Entity pools (docs/ws-phase1-plumbing-map.md section 2, "New signatures"): ENTITY_FROM_ID (a function entry),
// PED_POOL and ENTITY_POOL_RECORDS (RIP-relative loads).
namespace {
struct PoolField {
  const char* name;
  const char* sig;
  uintptr_t at;
  std::optional<uintptr_t> Addresses::*field;
};
std::vector<PoolField> PoolFields() {
  return {{"entity_from_id", sig::kPoolEntityFromId, 0, &Addresses::entity_from_id},
          {"ped_pool", sig::kPoolPedPool, sig::kPoolPedPoolAt, &Addresses::ped_pool},
          {"entity_pool_records", sig::kPoolEntityRecords, sig::kPoolEntityRecordsAt, &Addresses::entity_pool_records}};
}
constexpr size_t kPoolPlant[] = {0x100, 0x600, 0xA00};
}  // namespace

TEST(Addresses, PoolSignaturesResolveOnSyntheticImage) {
  Bytes img(0x2000, 0x90);
  const auto fields = PoolFields();
  for (size_t i = 0; i < fields.size(); ++i) Put(img, kPoolPlant[i], Concrete(fields[i].sig));
  const Addresses a = ResolveAll(img);
  for (size_t i = 0; i < fields.size(); ++i) {
    ASSERT_TRUE((a.*fields[i].field).has_value()) << fields[i].name;
    EXPECT_EQ(*(a.*fields[i].field), kPoolPlant[i] + fields[i].at) << fields[i].name;
  }
  EXPECT_FALSE(ResolveAll({}).entity_from_id.has_value());
}

TEST(Addresses, PoolSignatureTwiceIsNotFound) {
  const auto fields = PoolFields();
  for (size_t twice = 0; twice < fields.size(); ++twice) {
    Bytes img(0x2000, 0x90);
    for (size_t i = 0; i < fields.size(); ++i) Put(img, kPoolPlant[i], Concrete(fields[i].sig));
    Put(img, 0x1400, Concrete(fields[twice].sig));
    const Addresses a = ResolveAll(img);
    for (size_t i = 0; i < fields.size(); ++i)
      EXPECT_EQ((a.*fields[i].field).has_value(), i != twice) << fields[i].name << " (twice: " << twice << ")";
  }
}

TEST(Addresses, PoolSignaturesRealImageMatchTheMap) {
  if (!leonida::test::GameImagePath()) GTEST_SKIP() << leonida::test::kNoGameImage;
  const std::optional<RealImage> img = LoadRealImage();
  ASSERT_TRUE(img.has_value()) << "LEONIDA_GAME_IMAGE is not a PE image with executable sections";
  const Addresses a = ResolveAllRegions(img->regions);
  ASSERT_TRUE(a.entity_from_id && a.ped_pool && a.entity_pool_records);
  EXPECT_EQ(*a.entity_from_id, 0x4d9fa40u);
  EXPECT_EQ(*a.ped_pool - sig::kPoolPedPoolAt, 0x3c7c30u);  // the function the map names
  EXPECT_EQ(RipTarget(img->regions, *a.ped_pool, sig::kPoolRipDispAt, sig::kPoolRipLen),
            std::optional<uintptr_t>(0xabb6918u));
  EXPECT_EQ(RipTarget(img->regions, *a.entity_pool_records, sig::kPoolRipDispAt, sig::kPoolRipLen),
            std::optional<uintptr_t>(0xabbf3b0u));
}

// Game thread (docs/ws-phase1-plumbing-map.md section 1, option C): the game-thread function is found 8 bytes into
// it (its first 8 bytes are the ones Worldsmith patches), and each of its three direct callers by its own signature.
namespace {
struct GameThreadField {
  const char* name;
  const char* sig;
  std::optional<uintptr_t> Addresses::*field;
  uintptr_t plant;  // where the signature is planted in the synthetic image
  uintptr_t want;   // the field it gives
};
std::vector<GameThreadField> GameThreadFields() {
  return {{"game_thread_fn", sig::kGameThreadBody, &Addresses::game_thread_fn, 0x108, 0x108 - sig::kGameThreadBodyBack},
          {"game_thread_site1", sig::kGameThreadCaller1, &Addresses::game_thread_site1, 0x600,
           0x600 + sig::kGameThreadCaller1At},
          {"game_thread_site2", sig::kGameThreadCaller2, &Addresses::game_thread_site2, 0xA00,
           0xA00 + sig::kGameThreadCaller2At},
          {"game_thread_site3", sig::kGameThreadCaller3, &Addresses::game_thread_site3, 0xE00,
           0xE00 + sig::kGameThreadCaller3At}};
}
}  // namespace

TEST(Addresses, GameThreadSignaturesResolveOnSyntheticImage) {
  EXPECT_EQ(sig::kGameThreadBodyBack, 8u);
  EXPECT_EQ(sig::kGameThreadCaller1At, 0x1fu);
  EXPECT_EQ(sig::kGameThreadCaller2At, 0x55u);
  EXPECT_EQ(sig::kGameThreadCaller3At, 0x04u);
  Bytes img(0x2000, 0x90);
  const auto fields = GameThreadFields();
  for (const auto& f : fields) Put(img, f.plant, Concrete(f.sig));
  const Addresses a = ResolveAll(img);
  for (const auto& f : fields) {
    ASSERT_TRUE((a.*f.field).has_value()) << f.name;
    EXPECT_EQ(*(a.*f.field), f.want) << f.name;
  }
  // Each site is an E8 in its caller's pattern.
  for (const auto& f : fields) {
    if (f.field != &Addresses::game_thread_fn) EXPECT_EQ(img[f.want], 0xE8) << f.name;
  }
  // A body match less than 8 bytes into the image has no function before it.
  Bytes low(0x200, 0x90);
  Put(low, 0x4, Concrete(sig::kGameThreadBody));
  EXPECT_FALSE(ResolveAll(low).game_thread_fn.has_value());
  EXPECT_FALSE(ResolveAll({}).game_thread_site1.has_value());
}

TEST(Addresses, GameThreadSignatureTwiceIsNotFound) {
  const auto fields = GameThreadFields();
  for (size_t twice = 0; twice < fields.size(); ++twice) {
    Bytes img(0x2000, 0x90);
    for (const auto& f : fields) Put(img, f.plant, Concrete(f.sig));
    Put(img, 0x1400, Concrete(fields[twice].sig));
    const Addresses a = ResolveAll(img);
    for (size_t i = 0; i < fields.size(); ++i)
      EXPECT_EQ((a.*fields[i].field).has_value(), i != twice) << fields[i].name << " (twice: " << twice << ")";
  }
}

TEST(Addresses, GameThreadSignaturesRealImageMatchTheMap) {
  if (!leonida::test::GameImagePath()) GTEST_SKIP() << leonida::test::kNoGameImage;
  const std::optional<RealImage> img = LoadRealImage();
  ASSERT_TRUE(img.has_value()) << "LEONIDA_GAME_IMAGE is not a PE image with executable sections";
  const Addresses a = ResolveAllRegions(img->regions);
  ASSERT_TRUE(a.game_thread_fn && a.game_thread_site1 && a.game_thread_site2 && a.game_thread_site3);
  EXPECT_EQ(*a.game_thread_fn, 0x51f20f0u);  // Worldsmith's GAMETHREAD_SITE (old public gamethread.rs:9)
  EXPECT_EQ(*a.game_thread_site1, 0x336879u);
  EXPECT_EQ(*a.game_thread_site2, 0x9d9d15u);
  EXPECT_EQ(*a.game_thread_site3, 0x22a2374u);
  for (const uintptr_t site : {*a.game_thread_site1, *a.game_thread_site2, *a.game_thread_site3})
    EXPECT_EQ(RipTarget(img->regions, site, 1, 5), std::optional<uintptr_t>(0x51f20f0u)) << std::hex << site;
}

// Inventory transactions (docs/ws-phase1-plumbing-map.md section 3, "Signatures"; worldsmith by worldsmithh,
// garage.rs, wallet.rs, spawn.rs). Function entries are match + 0, except INV_SUBMIT_TXN, whose signature starts 8
// bytes in (Worldsmith hooks its entry); INV_NO_TXN is a load inside INV_ADD_ITEMS_CHECKED's match; ITEM_DB a load.
namespace {
struct InvField {
  const char* name;
  const char* sig;
  std::optional<uintptr_t> Addresses::*field;
  intptr_t delta;  // field = the signature's match + delta
};
std::vector<InvField> InvFields() {
  return {{"inventory_get", sig::kInvInventoryGet, &Addresses::inventory_get, 0},
          {"inv_begin_txn", sig::kInvBeginTxn, &Addresses::inv_begin_txn, 0},
          {"inv_op_init", sig::kInvOpInit, &Addresses::inv_op_init, 0},
          {"inv_txn_add", sig::kInvTxnAdd, &Addresses::inv_txn_add, 0},
          {"inv_op_drop", sig::kInvOpDrop, &Addresses::inv_op_drop, 0},
          {"inv_submit_txn", sig::kInvSubmitTxn, &Addresses::inv_submit_txn, -intptr_t(sig::kInvSubmitTxnBack)},
          {"inv_txn_remove", sig::kInvTxnRemove, &Addresses::inv_txn_remove, 0},
          {"inv_add_items_checked", sig::kInvAddItemsChecked, &Addresses::inv_add_items_checked, 0},
          {"inv_no_txn", sig::kInvAddItemsChecked, &Addresses::inv_no_txn, intptr_t(sig::kInvNoTxnAt)},
          {"item_def", sig::kInvItemDef, &Addresses::item_def, 0},
          {"item_db", sig::kInvItemDb, &Addresses::item_db, intptr_t(sig::kInvItemDbAt)},
          {"money_cash_now", sig::kInvMoneyCashNow, &Addresses::money_cash_now, 0},
          {"money_bank_now", sig::kInvMoneyBankNow, &Addresses::money_bank_now, 0}};
}
// The distinct signatures (INV_NO_TXN shares INV_ADD_ITEMS_CHECKED's), each planted at its own place.
std::vector<const char*> InvSigs() {
  std::vector<const char*> out;
  for (const auto& f : InvFields())
    if (std::find(out.begin(), out.end(), f.sig) == out.end()) out.push_back(f.sig);
  return out;
}
size_t InvPlant(size_t i) { return 0x100 + i * 0x200; }
Bytes InvImage() {
  Bytes img(0x3000, 0x90);
  const auto sigs = InvSigs();
  for (size_t i = 0; i < sigs.size(); ++i) Put(img, InvPlant(i), Concrete(sigs[i]));
  return img;
}
size_t InvPlantOf(const char* s) {
  const auto sigs = InvSigs();
  return InvPlant(size_t(std::find(sigs.begin(), sigs.end(), s) - sigs.begin()));
}
}  // namespace

TEST(Addresses, InventorySignaturesResolveOnSyntheticImage) {
  EXPECT_EQ(sig::kInvSubmitTxnBack, 8u);
  EXPECT_EQ(sig::kInvNoTxnAt, 0x09u);
  EXPECT_EQ(sig::kInvNoTxnDispAt, 2);
  EXPECT_EQ(sig::kInvNoTxnLen, 6);
  EXPECT_EQ(sig::kInvItemDbAt, 0x00u);
  EXPECT_EQ(sig::kInvRipDispAt, 3);
  EXPECT_EQ(sig::kInvRipLen, 7);
  ASSERT_EQ(InvSigs().size(), 12u);
  const Addresses a = ResolveAll(InvImage());
  for (const auto& f : InvFields()) {
    ASSERT_TRUE((a.*f.field).has_value()) << f.name;
    EXPECT_EQ(*(a.*f.field), uintptr_t(intptr_t(InvPlantOf(f.sig)) + f.delta)) << f.name;
  }
  // INV_NO_TXN's load is `mov eax, [rip + d]` (8B 05) inside the INV_ADD_ITEMS_CHECKED pattern.
  const Bytes img = InvImage();
  EXPECT_EQ(img[*a.inv_no_txn], 0x8B);
  EXPECT_EQ(img[*a.inv_no_txn + 1], 0x05);
  // A submit match less than 8 bytes into the image has no entry before it.
  Bytes low(0x200, 0x90);
  Put(low, 0x4, Concrete(sig::kInvSubmitTxn));
  EXPECT_FALSE(ResolveAll(low).inv_submit_txn.has_value());
  const Addresses none = ResolveAll({});
  for (const auto& f : InvFields()) EXPECT_FALSE((none.*f.field).has_value()) << f.name;
}

TEST(Addresses, InventorySignatureTwiceIsNotFound) {
  const auto sigs = InvSigs();
  for (const char* twice : sigs) {
    Bytes img = InvImage();
    Put(img, 0x2A00, Concrete(twice));
    const Addresses a = ResolveAll(img);
    for (const auto& f : InvFields())
      EXPECT_EQ((a.*f.field).has_value(), f.sig != twice) << f.name << " (twice: " << twice << ")";
  }
}

TEST(Addresses, InventorySignaturesRealImageMatchTheMap) {
  if (!leonida::test::GameImagePath()) GTEST_SKIP() << leonida::test::kNoGameImage;
  const std::optional<RealImage> img = LoadRealImage();
  ASSERT_TRUE(img.has_value()) << "LEONIDA_GAME_IMAGE is not a PE image with executable sections";
  const Addresses a = ResolveAllRegions(img->regions);
  ASSERT_TRUE(a.inventory_get && a.inv_begin_txn && a.inv_op_init && a.inv_txn_add && a.inv_op_drop &&
              a.inv_submit_txn && a.inv_txn_remove && a.inv_add_items_checked && a.inv_no_txn && a.item_def &&
              a.item_db && a.money_cash_now && a.money_bank_now);
  EXPECT_EQ(*a.inventory_get, 0x50ab0d0u);
  EXPECT_EQ(*a.inv_begin_txn, 0x2ec2410u);
  EXPECT_EQ(*a.inv_op_init, 0x2eba520u);
  EXPECT_EQ(*a.inv_txn_add, 0x15a4f20u);
  EXPECT_EQ(*a.inv_op_drop, 0xbfe920u);
  EXPECT_EQ(*a.inv_submit_txn, 0xdaaba0u);  // Worldsmith's hooked entry; its signature starts 8 bytes in
  EXPECT_EQ(*a.inv_txn_remove, 0x1d82990u);
  EXPECT_EQ(*a.inv_add_items_checked, 0x11fc930u);
  EXPECT_EQ(RipTarget(img->regions, *a.inv_no_txn, sig::kInvNoTxnDispAt, sig::kInvNoTxnLen),
            std::optional<uintptr_t>(0xab3cd80u));
  EXPECT_EQ(*a.item_def, 0xb1ed80u);
  EXPECT_EQ(RipTarget(img->regions, *a.item_db, sig::kInvRipDispAt, sig::kInvRipLen),
            std::optional<uintptr_t>(0xabb75a0u));
  EXPECT_EQ(*a.money_cash_now, 0xb7c9e0u);
  EXPECT_EQ(*a.money_bank_now, 0xb7c910u);
}
