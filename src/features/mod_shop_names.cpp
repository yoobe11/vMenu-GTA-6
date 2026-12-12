// SPDX-License-Identifier: GPL-3.0-or-later
// The mod shop's names (mod_shop_names.h).
#include "mod_shop_names.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>
#include <unordered_set>
#include <utility>

#include "leonida_tables/parts.h"

namespace leonida::features::mod_shop {

namespace lt = leonida_tables;

namespace {

// Joaat in two steps, so a shared prefix is hashed once.
uint32_t Feed(uint32_t h, std::string_view s) {
  for (const char ch : s) {
    h += uint8_t(std::tolower(uint8_t(ch)));
    h += h << 10;
    h ^= h >> 6;
  }
  return h;
}
uint32_t Finish(uint32_t h) {
  h += h << 3;
  h ^= h >> 11;
  h += h << 15;
  return h;
}

bool IsNumber(std::string_view w) {
  if (w.empty() || !std::isdigit(uint8_t(w[0]))) return false;
  size_t i = 0;
  while (i < w.size() && std::isdigit(uint8_t(w[i]))) ++i;
  return i == w.size() || (i + 1 == w.size() && std::isalpha(uint8_t(w[i])));
}

std::vector<std::string> Words(std::string_view s) {
  std::vector<std::string> out;
  std::string w;
  for (const char ch : s) {
    if (ch == '_' || ch == ' ') {
      if (!w.empty()) out.push_back(std::move(w));
      w.clear();
    } else {
      w += char(std::tolower(uint8_t(ch)));
    }
  }
  if (!w.empty()) out.push_back(std::move(w));
  return out;
}

// The words of Leonida's labels (damage meshes left out): car words (first), part words (second), shop tags (the
// words between the part word and the number).
struct Vocabulary {
  std::vector<std::string> cars, parts, tags;
};
const Vocabulary& Vocab() {
  static const Vocabulary v = [] {
    std::set<std::string> cars, parts, tags;
    for (const lt::VehiclePart& p : lt::kVehicleParts) {
      const std::vector<std::string> w = Words(p.label);
      if (w.size() < 2 || std::find(w.begin(), w.end(), "dmg") != w.end()) continue;
      cars.insert(w[0]);
      if (w.size() > 2) parts.insert(w[1]);
      for (size_t i = 2; i + 1 < w.size(); ++i)
        if (!IsNumber(w[i])) tags.insert(w[i]);
    }
    // Part words of slots the game has that Leonida's labels do not show (only used when a hash matches).
    for (const char* extra : {"skirt", "skirts", "diffuser", "mirror", "mirrors", "wing", "grille", "intake", "vents",
                              "arch", "arches", "fender", "lights", "badge", "plate", "rollcage", "cage", "bullbar",
                              "snorkel", "roofrack", "rack", "lightbar", "winch", "tailgate", "bed", "louvres",
                              "engine", "livery", "wrap", "decal", "horn", "tyre", "rim", "interior", "dash", "trim"})
      parts.insert(extra);
    Vocabulary out;
    out.cars.assign(cars.begin(), cars.end());
    out.parts.assign(parts.begin(), parts.end());
    out.tags.assign(tags.begin(), tags.end());
    return out;
  }();
  return v;
}

// Number endings as the game writes them: 1, 01, 01a, 1a, 01b (0..99).
const std::vector<std::string>& Numbers() {
  static const std::vector<std::string> n = [] {
    std::vector<std::string> out;
    char buf[8];
    for (int i = 0; i < 100; ++i) {
      std::snprintf(buf, sizeof buf, "%d", i);
      out.emplace_back(buf);
      out.push_back(std::string(buf) + "a");
      if (i < 10) {
        std::snprintf(buf, sizeof buf, "%02d", i);
        out.emplace_back(buf);
        out.push_back(std::string(buf) + "a");
        out.push_back(std::string(buf) + "b");
      } else {
        out.push_back(std::string(buf) + "b");
      }
    }
    return out;
  }();
  return n;
}

// Slot labels by slot hash. Leonida's own slot table (LeonidaLoader_v0.6.elf, 117 rows: hash + menu label, wheels,
// body, lights, paint and stickers, performance, interior, other), then slots it does not list, named here by hashing
// (in-game dump of 2026-12-11; the hashed name after each).
constexpr std::pair<uint32_t, const char*> kSlotLabels[] = {
    {0x5FBD8E4D, "Rims"},
    {0x85BE39BE, "Tyres"},
    {0xCD3C05E8, "Rear rims"},
    {0xCDAD26D9, "Rear tyres"},
    {0x814A6407, "Brakediscs"},
    {0xEE557CC2, "Brakediscs rear"},
    {0xE2F7859B, "Calipers"},
    {0xC98DBEA6, "Calipers rear"},
    {0xBB36E0EE, "Front rims"},
    {0x98B9B49A, "Calipers front"},
    {0x975AC445, "Wheels"},
    {0xF55A8915, "Spare wheels"},
    {0xD418625E, "Chassis"},
    {0x9BBFB64C, "Body kit"},
    {0x80116E55, "Exhaust"},
    {0xE7A4B1F5, "Front bumper"},
    {0xFF4FB4A6, "Roof attachments"},
    {0x8D48FD33, "Rear bumper"},
    {0x659DA09B, "Bonnet"},
    {0x8D608FF1, "Towing"},
    {0x8CB81681, "Spoiler"},
    {0x473DDC0C, "Splitter"},
    {0xE646752C, "Diffuser"},
    {0x5A4394AB, "Skirt splitter"},
    {0xB32AEA33, "Bumper front canards"},
    {0xA44B452A, "Roof scoops"},
    {0xBC96A7E5, "Roof"},
    {0x15C4CA9B, "Left wing"},
    {0x32418394, "Right wing"},
    {0xBA5DEDEE, "Intakes"},
    {0x7057084C, "Bullbars"},
    {0xDA2AA669, "Induction"},
    {0xF7DF3BD4, "Grill"},
    {0x47F5FA25, "Sidesteps"},
    {0x93F5716C, "Towhook"},
    {0x86795AFC, "Truckbed accessories"},
    {0x1C9DD6FE, "Truckbed"},
    {0xB55E9119, "Boot"},
    {0x11E06EAD, "Drag chute"},
    {0x170C3D78, "Wing mirrors"},
    {0x731D1927, "Skidplate"},
    {0x278DD8A3, "Fuel tank"},
    {0x626A2997, "Truckbed extras"},
    {0xF8B27977, "Bike mudguard front"},
    {0x707A6C65, "Roof accessories"},
    {0x5B2D3E8A, "Bike handguards"},
    {0xF9CD9857, "Sprocket"},
    {0x0B6BE600, "Bike forks"},
    {0xA0E3AB7F, "Skirts"},
    {0x487B1907, "Bike mudguard rear"},
    {0x06DEF7CD, "Bike windshield"},
    {0xF28477CE, "Bike handlebars"},
    {0x9233BA5E, "Aerial mounts"},
    {0x11480FE5, "Bike sumpguard"},
    {0xF77D2A3E, "Turret"},
    {0xEE6777A4, "Aerials"},
    {0x983BA8FD, "Bike rear extras"},
    {0x18729F39, "Boot accessories"},
    {0x5405652C, "Bumper rear accessories"},
    {0xD318B641, "Doors rear"},
    {0x0796D948, "Bonnet catches"},
    {0x7BD41E6F, "Bike sissybar"},
    {0x6E5E9918, "Roof extras"},
    {0x7570E9F7, "Bodyshell"},
    {0x87C4912B, "Doors"},
    {0x635872AA, "Bullbar extras"},
    {0x075AE741, "Main trim"},
    {0xEF9F3DC2, "Wings"},
    {0x7029E21B, "Bumper front accessories"},
    {0x3F347673, "Toolbox left"},
    {0xA8C0C98E, "Toolbox rear"},
    {0x139A5752, "Sidestep left"},
    {0xF3A7176C, "Sidestep rear"},
    {0x54376A3C, "Bike fairing rear"},
    {0x00137DC6, "Doors front"},
    {0xC62A212A, "Arch covers"},
    {0x8D0CF489, "Bonnet accessories"},
    {0x0AB3D718, "Heli body"},
    {0xBE7EF588, "Roof spoiler"},
    {0x253270AB, "Lights roof"},
    {0xBF7DCC43, "Windows"},
    {0x1E614435, "Lights front"},
    {0xA3F3538A, "Searchlight"},
    {0x3B15E7E2, "Sirens roofbar1"},
    {0x805D8F10, "Livery"},
    {0x2B768E01, "Badges sticker"},
    {0x574AC2CD, "Stickers windscreen rear"},
    {0xE9E16D84, "Stickers bumper rear"},
    {0xB341236F, "Stickers windows side"},
    {0x3F7F3587, "Badges"},
    {0x22C10B34, "Sticker"},
    {0xAE6293FD, "Stickers windscreen front"},
    {0x166CA9CA, "Stickers tailgate"},
    {0x8DEEC911, "Livery truckbed ext"},
    {0x1324C9DA, "Engine"},
    {0xE6DE018F, "Suspension"},
    {0xD2BA6A19, "Suspension rear"},
    {0x5DABD1FE, "Suspension front"},
    {0x3A25339A, "Brakes"},
    {0x03BC4FB4, "Transmission"},
    {0xCF237743, "Boost"},
    {0xBE7E6E4D, "Engine boat"},
    {0x74D5E091, "Steering"},
    {0x6E24E5B7, "Radio"},
    {0x75705483, "Interior rollcage"},
    {0x216993EA, "Interior"},
    {0xD628C6AD, "Interior accessories"},
    {0xF977AF0D, "Seats"},
    {0x41842DC9, "Interior extras"},
    {0xF225A922, "Cargo"},
    {0x3E34681F, "Horn"},
    {0xE3BFB1AC, "Rim colour"},
    {0x9377C44B, "Rim layout"},
    {0x69916BD7, "Rim finish"},
    {0x1B060A0C, "Paint type"},
    {0x45080836, "Respray"},
    {0xD2D6ADDC, "Body trim"},
    {0x080C1E2A, "Stickers door logos"},  // stickers_door_logos
    {0x6AE72F96, "Stickers windscreen sunstrip"},  // stickers_windscreen_sunstrip
    {0xF665AA7A, "Stickers body main"},  // stickers_body_main
    {0xAC89920D, "Interior props"},  // propset_interior
    {0x4ACFF0EB, "Seat props"},  // propset_interior_seat
    {0xFC3062EC, "Door props"},  // propset_interior_door
    {0xE6190438, "Plate base"},  // plate_base
    {0xA622A940, "Plate text"},  // plate_text
    {0x8C570222, "Tracker"},  // tracker
    {0x46268FEE, "Customizable liveries"},  // the user's in-game observation (2026-12-12): the game's own mod shop
                                            // names it so (paint stripes); its options stay unnamed
    // Named by the user from the in-game shop, 2026-12-13 (slot names only; per-option names come from research).
    {0xA4148D12, "Exhaust colour"},         // named by the user from the in-game shop, 2026-12-13
    {0xAD04B881, "Hood material"},          // named by the user from the in-game shop, 2026-12-13
    {0x0C11AE5A, "Front bumper material"},  // named by the user from the in-game shop, 2026-12-13
    {0x18EC47FB, "Rear bumper material"},   // named by the user from the in-game shop, 2026-12-13
    {0x0D18AAB9, "Mirror material"},        // named by the user from the in-game shop, 2026-12-13
    {0x138DFF3F, "Roof material"},          // named by the user from the in-game shop, 2026-12-13
    {0x1B5879F1, "Spoiler material"},       // named by the user from the in-game shop, 2026-12-13
    {0x2D2757FB, "Trim material"},          // named by the user from the in-game shop, 2026-12-13
};

// Slot words: confirmed on this build (the in-game log of 2026-12-11 and Worldsmith's slots) and plain candidates;
// a candidate is only ever shown when a slot's hash matches it.
constexpr std::pair<const char*, const char*> kSlotNames[] = {
    {"bumper_f", "Front bumper"},  {"bumper_r", "Rear bumper"}, {"spoiler", "Spoiler"},  {"bonnet", "Bonnet"},
    {"splitter", "Splitter"},      {"exhaust", "Exhaust"},      {"interior_rollcage", "Roll cage"},
    {"livery", "Livery"},          {"wheels", "Wheels"},        {"chassis", "Chassis"},  {"tracker", "Tracker"},
    {"plate_text", "Plate text"},  {"skirt", "Side skirts"},    {"skirts", "Side skirts"}, {"side_skirts", "Side skirts"},
    {"grill", "Grille"},           {"grille", "Grille"},        {"roof", "Roof"},        {"wing_l", "Left wing"},
    {"wing_r", "Right wing"},      {"wing", "Wing"},            {"mirrors", "Mirrors"},  {"seats", "Seats"},
    {"steering_wheel", "Steering wheel"}, {"stwheel", "Steering wheel"}, {"horn", "Horn"}, {"engine", "Engine"},
    {"diffuser", "Diffuser"},      {"fenders", "Fenders"},      {"arch_covers", "Arch covers"},
    {"roof_rack", "Roof rack"},    {"bullbar", "Bull bar"},     {"light_bar", "Light bar"}, {"snorkel", "Snorkel"},
    {"canopy", "Canopy"},          {"boot", "Boot"},            {"tailgate", "Tailgate"}, {"plate_holder", "Plate holder"},
    {"interior", "Interior"},      {"dashboard", "Dashboard"},  {"trim", "Trim"},        {"tyres", "Tyres"},
    {"wheels_rear", "Rear wheels"}, {"window_tint", "Window tint"}, {"neon", "Neon"},    {"lights", "Lights"},
    {"headlights", "Headlights"},  {"taillights", "Tail lights"}, {"mudflaps", "Mud flaps"}, {"mudguards", "Mudguards"},
    {"scoop", "Bonnet scoop"},     {"vents", "Vents"},          {"rollcage", "Roll cage"}, {"decals", "Decals"},
    {"stickers", "Stickers"},      {"badges", "Badges"},        {"plate", "Plate"},      {"exhausts", "Exhausts"},
};

const std::unordered_map<uint32_t, std::string>& SlotWords() {
  static const std::unordered_map<uint32_t, std::string> m = [] {
    std::unordered_map<uint32_t, std::string> out;
    for (const auto& [word, title] : kSlotNames) out.emplace(Joaat(word), word);
    for (const std::string& p : Vocab().parts)
      for (const char* suffix : {"", "_f", "_r", "_l", "s"}) {
        const std::string w = p + suffix;
        out.emplace(Joaat(w), w);
        out.emplace(Joaat("interior_" + w), "interior_" + w);
      }
    return out;
  }();
  return m;
}

}  // namespace

uint32_t Joaat(std::string_view s) { return Finish(Feed(0, s)); }

std::string PrettyName(std::string_view internal) {
  std::string out;
  bool start = true;
  for (const char ch : internal) {
    if (ch == '_' || ch == ' ') {
      if (!out.empty() && out.back() != ' ') out += ' ';
      start = true;
      continue;
    }
    out += start ? char(std::toupper(uint8_t(ch))) : ch;
    start = false;
  }
  return out;
}

NameParts SplitName(std::string_view name) {
  const std::vector<std::string> w = Words(name);
  NameParts p;
  if (w.empty()) return p;
  p.car = w[0];
  if (w.size() > 1) p.part = w[1];
  for (size_t i = 2; i < w.size(); ++i) {
    if (IsNumber(w[i])) break;
    p.tag += (p.tag.empty() ? "" : "_") + w[i];
  }
  return p;
}

std::string ShopName(int shop) {
  // Our names of the game's shops (constraints table, docs/mod-shop-shops-plan.md "Part names").
  static constexpr std::pair<int, const char*> kShops[] = {
      {0, "Rideout Customs"},
      {2, "Euroform Automotive"},
      {3, "Stockyard Speedshop (Ultimate Edition)"},
      {4, "Lowballers Customs"},
      {5, "Capri Classic"},
      {6, "Wasteland Off-Road"},
      {7, "Whisler Motorsport"},
      {9, "Coastal Auto Care (Ultimate Edition)"},
      {10, "Vice Auto Customs"},
      {11, "Any car shop (standard parts)"},
      {12, "Ledford"},
      {13, "Dirt Merchants"},
      {14, "Two Wheel Fury"},
      {16, "Any bike shop (standard parts)"},
      {40, "Vice Vinyl"},
      {41, "One-Eyed Willie's Auto Shop"},
  };
  for (const auto& [n, name] : kShops)
    if (n == shop) return name;
  return "Shop " + std::to_string(shop);
}

std::string_view SlotLabel(uint32_t slot) {
  for (const auto& [h, label] : kSlotLabels)
    if (h == slot) return label;
  return {};
}

std::string_view SlotWord(uint32_t slot) {
  const auto& m = SlotWords();
  const auto it = m.find(slot);
  return it == m.end() ? std::string_view() : std::string_view(it->second);
}

std::string PrettySlot(std::string_view word) {
  for (const auto& [w, title] : kSlotNames)
    if (word == w) return title;
  std::string s = PrettyName(word);
  for (size_t i = 1; i < s.size(); ++i) s[i] = char(std::tolower(uint8_t(s[i])));  // "Interior rollcage"
  return s;
}

std::unordered_map<uint32_t, std::string> RecoverNames(const std::vector<uint32_t>& items,
                                                       const std::vector<std::string>& known) {
  std::unordered_map<uint32_t, std::string> out;
  std::unordered_set<uint32_t> want(items.begin(), items.end());
  if (want.empty()) return out;
  const Vocabulary& v = Vocab();
  const std::vector<std::string>& nums = Numbers();
  // Every name `prefix + number`; true once every item is named.
  auto with_numbers = [&](const std::string& prefix) {
    const uint32_t h = Feed(0, prefix);
    for (const std::string& n : nums) {
      const uint32_t x = Finish(Feed(h, n));
      if (want.erase(x)) {
        out.emplace(x, prefix + n);
        if (want.empty()) return true;
      }
    }
    return false;
  };
  auto search = [&](const std::string& head) {  // head: "comet7_" or "" (parts every car shares)
    for (const std::string& p : v.parts) {
      const std::string hp = head + p + "_";
      if (with_numbers(hp)) return true;
      for (const std::string& t : v.tags)
        if (with_numbers(hp + t + "_")) return true;
    }
    return false;
  };
  // The car word: from the car's parts Leonida names, else the car words whose parts match a quick probe.
  std::vector<std::string> cars;
  for (const std::string& k : known) {
    const std::string c = SplitName(k).car;
    if (!c.empty() && std::find(cars.begin(), cars.end(), c) == cars.end()) cars.push_back(c);
  }
  if (cars.empty()) {
    for (const std::string& c : v.cars) {
      bool hit = false;
      for (const std::string& p : v.parts) {
        const uint32_t h = Feed(0, c + "_" + p + "_");
        for (const char* n : {"0", "1", "2", "00", "01", "02"})
          if (want.count(Finish(Feed(h, n)))) hit = true;
        if (hit) break;
      }
      if (hit) cars.push_back(c);
    }
  }
  for (const std::string& c : cars)
    if (search(c + "_")) return out;
  search("");
  return out;
}

}  // namespace leonida::features::mod_shop
