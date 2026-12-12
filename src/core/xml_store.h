// SPDX-License-Identifier: GPL-3.0-or-later
// Port of Leonida by AlexZero / goodfeelings (see CREDITS.md).
// Task 9b: Leonida v0.6's community XML files (reference/leonida-v0.6/XML_COMMUNITY.md; docs/leonida-features.md
// Part D "Community XML"): saved locations, outfits, garage cars, model favorites, Object Spooner maps and vehicle
// builds, one file each, under <data_dir>\xml\<kind>\<name>_by_<author>.xml (the PC place of /data/leonida/xml/).
//
// The files are shared between players, so every byte is treated as hostile input. The reader is a small, strict,
// non-validating XML subset parser written for this format (no third-party library):
//  - no DTD and no entity definitions: `<!DOCTYPE`, `<!ENTITY`, `<![CDATA[` reject the file (Leonida's reason
//    "<! (CDATA / DOCTYPE) is not understood"); only the five predefined entities and numeric character references
//    are decoded, so nothing ever expands;
//  - caps on file size (Part D: 64 KB, 384 KB for the Spooner kinds), nesting depth, element count, attributes per
//    element, name length and value length; it is iterative (no recursion on the input's depth);
//  - a NUL byte, a duplicate attribute, a tag or end tag it does not understand, an unclosed comment / `<?` / root
//    element reject the file, with the line and column of the problem;
//  - bytes that are not valid UTF-8 are kept as they are inside values (Leonida shows them as `?`: ShowText).
// The writer produces Leonida's own layout (the loader's printf formats, Part D) for new files, and a generic
// 2-space layout for a parsed tree (Serialize: same elements, attributes in their order and values).
//
// Pure logic (std::filesystem). Nothing here runs by itself: the XML pages (features/xml_community.h) read the
// folders on the overlay thread and write a file only when a row is pressed. A file is never overwritten.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace leonida::xml {

// ---------------- the tree ----------------

struct Attr {
  std::string name;
  std::string value;  // entities decoded
};

struct Element {
  std::string name;
  std::vector<Attr> attrs;  // in file order (unknown ones included)
  std::vector<Element> children;
  std::string text;          // the character data directly inside, entities decoded, outer whitespace trimmed
  bool self_closing = false;  // written as <X .../>
  int line = 0, column = 0;   // where its start tag begins (1-based)

  const std::string* Get(std::string_view attr) const;  // null if absent
  const Element* Child(std::string_view name) const;    // the first child of that name, or null
};

// Same names, attributes (order and values), text and children; positions and self_closing are not compared.
bool SameTree(const Element& a, const Element& b);

struct Limits {
  size_t max_bytes = 0x10000;   // the file (Part D: cx_scan 0x10000 / 0x60000)
  size_t max_depth = 16;        // the deepest real layout (a vehicle build's attachment offsets) is 4
  size_t max_elements = 16384;  // a 384 KB Spooner map holds ~3000-4000
  size_t max_attrs = 32;        // per element
  size_t max_name = 64;         // element / attribute name bytes
  size_t max_value = 4096;      // an attribute value or an element's text, raw bytes
};

struct Error {
  int line = 0, column = 0;
  std::string what;  // Leonida's reason where it has one ("the root element is not closed", ...)
  std::string Text() const;  // "line L, column C: what" (or just "what" without a position)
};

// The whole document; nullopt (and `err`) if it breaks a rule above. A UTF-8 BOM is skipped.
std::optional<Element> Parse(std::string_view text, const Limits& limits, Error* err);
// `<?xml version="1.0" encoding="UTF-8"?>`, the comment if any, then the tree with a 2-space indent.
std::string Serialize(const Element& root, std::string_view comment = {});
// &amp; &lt; &gt; &quot; (attribute values and text).
std::string Escape(std::string_view s);

// ---------------- values ----------------

// XML_COMMUNITY.md: "decimal or 0x hex (a leading zero is still decimal: 0012 = 12)". Surrounding spaces are
// allowed; a sign, other characters, an empty value or a number wider than `bits` give nullopt.
std::optional<uint64_t> ParseUnsigned(std::string_view s, int bits);
// A finite decimal number (also nan / inf: nullopt, XML_COMMUNITY.md "Limits and checks").
std::optional<double> ParseNumber(std::string_view s);
// true / false / 1 / 0.
std::optional<bool> ParseBool(std::string_view s);
// What the menu shows of a name or author: bytes that are not valid UTF-8 become '?', then cut to `max_bytes`
// on a character boundary (XML_COMMUNITY.md: "up to 31 bytes (longer is cut)").
inline constexpr size_t kMaxShownBytes = 31;
std::string ShowText(std::string_view raw, size_t max_bytes = kMaxShownBytes);
// A part of a new file name: only A-Z a-z 0-9, space, '-' and '_' are kept (anything else becomes '_', one per
// byte), at most 40 characters.
std::string FileNamePart(std::string_view s);

// ---------------- the kinds ----------------

enum class Kind { Teleports, Outfits, Garage, Favorites, SpoonerMaps, SpoonerVehicles };
inline constexpr Kind kKinds[] = {Kind::Teleports, Kind::Outfits,     Kind::Garage,
                                  Kind::Favorites, Kind::SpoonerMaps, Kind::SpoonerVehicles};

struct KindInfo {
  Kind kind;
  const wchar_t* folder;  // under xml\ (Leonida's /data/leonida/xml/<folder>/)
  const char* folder_u8;  // the same, for log lines and the comment of a new file
  const char* root;       // the root element
  size_t max_bytes;       // over this the file is not read (Part D)
};
const KindInfo& Info(Kind k);

// Map bounds (XML_COMMUNITY.md "PositionRotation": about -12000..12000, height -200..3000).
bool InsideMap(double x, double y, double z);

struct Location {  // xml\teleports\ (<Teleports version="2"><Location .../>, the loader's tx_new)
  std::string name, author;
  double x = 0, y = 0, z = 0, heading = 0;
};

struct OutfitItem {
  uint32_t hash = 0, variant = 0;
};
inline constexpr uint32_t kTagItemFirst = 0xF0F10000, kTagItemLast = 0xF0F103FF;  // captured tag maps (v0.5b1+)
inline constexpr size_t kMaxOutfitItems = 255;
struct Outfit {
  std::string name, author;
  uint64_t model = 0;
  std::optional<uint32_t> base;
  std::vector<OutfitItem> items;  // clothes, hair, face... (tag-map items are not in here)
  std::vector<OutfitItem> tags;   // 0xF0F10000-0xF0F103FF: kept as one block, never edited
};

// <Part hash="0xFEECkvvv"/>: a menu setting of the car, not a part (XML_COMMUNITY.md).
inline constexpr uint32_t kHandlingTagMask = 0xFFFF0000, kHandlingTag = 0xFEEC0000;
struct HandlingTag {
  int setting = 0;  // 0-7 Handling slider (value x100), 8 Top speed %, 15 "handling saved"
  int value = 0;    // vvv, 12-bit two's complement
};
std::optional<HandlingTag> DecodeHandling(uint32_t part);
inline constexpr size_t kMaxCarParts = 250, kMaxFileParts = 2048;
struct Car {
  std::string name, author;
  uint64_t model = 0;
  unsigned neon = 0;  // 0 off, 1-10 the Neon underglow colours
  std::vector<uint32_t> parts;
  std::vector<HandlingTag> handling;
  bool handling_saved = false;  // the F entry
};

inline constexpr size_t kMaxFavoriteModels = 255;
struct Favorites {
  std::string name, author;
  std::vector<uint64_t> models;
};

// A Spooner map or vehicle build: what the list shows (nothing of it is spawned on PC).
inline constexpr size_t kMaxSpoonerEntries = 72, kMaxSpoonerObjects = 32, kMaxSpoonerPeds = 32,
                        kMaxSpoonerVehicles = 8;
struct SpoonerFile {
  std::string name, author;
  size_t objects = 0, peds = 0, vehicles = 0;
};

using Content = std::variant<std::vector<Location>, Outfit, Car, Favorites, SpoonerFile>;

// A file's text as its kind; nullopt and `why` (Leonida's reason, with the line and column for a tree error) if the
// file is not read. Names and authors are raw (decoded, not cut): ShowText them for the menu.
std::optional<Content> ParseFile(Kind k, std::string_view text, std::string* why);

// New files in Leonida's own layout (the loader's formats, Part D). Names and authors are cut to 31 bytes.
std::string WriteLocation(const Location& l);
std::string WriteOutfit(const Outfit& o);

// ---------------- the folders ----------------

inline constexpr size_t kMaxListed = 200;  // "Up to 200 files are listed per folder"

struct FileEntry {
  std::filesystem::path path;
  std::string file;          // the file name (UTF-8)
  std::string name, author;  // shown: ShowText; a file without `name` shows its file name
  Content content;
};

struct Listing {
  std::vector<FileEntry> entries;  // files read, sorted by file name
  size_t bad = 0;                  // skipped (counted)
  std::string first_bad;           // "<file>: <why>" for the log
  size_t not_shown = 0;            // files past the first 200
  size_t read = 0;                 // files read and parsed by this listing (the others came from the cache)
  size_t not_read = 0;             // files left for the next listing: past the read budget
  std::string error;               // the folder could not be listed
};

// Fix round 1 (I-3): one listing reads at most about this much, so opening a page never stalls the overlay thread
// for long (200 Spooner maps of 384 KB took ~1.6 s); the rest is read by the next opening or Reload folder.
inline constexpr size_t kReadBudget = size_t(8) << 20;

class XmlFiles {
 public:
  explicit XmlFiles(std::filesystem::path data_dir);

  const std::filesystem::path& data_dir() const { return data_dir_; }
  std::filesystem::path Folder(Kind k) const;
  // "The loader creates the folders." Empty folders only: no file is written.
  void CreateFolders() const;

  // The folder's *.xml files (names starting with '.' are ignored), sorted by name; the first 200 are listed.
  // A file is parsed once: the result is kept for its (path, size, last write time), so listing again parses only
  // new or changed files. One listing reads at most about read_budget() bytes (it stops once past it); the files
  // left are counted in `not_read` and read by the next listing. Overlay thread only.
  Listing List(Kind k);

  size_t read_budget() const { return read_budget_; }
  void set_read_budget(size_t bytes) { read_budget_ = bytes; }

  struct Written {
    enum class Status { Written, Same, Failed } status = Status::Failed;
    std::filesystem::path path;  // Written: the new file; Same: the file that already holds this text
    std::string error;           // Failed
  };
  // A new file <name>_by_<author>.xml (or " (2)", " (3)"... when taken): never overwrites. If one of those files
  // already holds exactly `text`, nothing is written (XML_COMMUNITY.md: "Saving the very same thing again under the
  // same name and author writes nothing"). The write is atomic and never replaces a file, even one that appears
  // after the name was checked (config.h WriteFileNew: flushed temp + a rename that refuses an existing file; the
  // next name is tried). A name whose existence check fails counts as taken.
  Written WriteNew(Kind k, std::string_view name, std::string_view author, std::string_view text) const;
  // Tests only: replaces the existence check WriteNew uses (default std::filesystem::exists).
  using ExistsFn = std::function<bool(const std::filesystem::path&, std::error_code&)>;
  void set_exists_check(ExistsFn f) { exists_ = std::move(f); }

  // The author Leonida starts its keyboard with ("the last author you typed; shared with Saved locations"):
  // config\teleport_author.txt, else xml\teleport_author.txt (its v0.5b place), first line; "" if none.
  // Read only: the PC port has no keyboard to type one, so it never writes this file.
  std::string Author() const;

  // At start: removes temp files a crash left half-written in the xml folders (WriteFileAtomic's
  // <name>.xml.tmp<digits>). One log line per file removed.
  std::vector<std::string> RemoveStrayTemps() const;

  // Leonida's other files that the PC port does not read (their formats are not mapped, Part E 6): the
  // ones found, each with what the port does with it. Nothing is moved, changed or deleted.
  struct OldFile {
    std::string name;  // e.g. "outfits.cfg"
    std::filesystem::path path;
  };
  std::vector<OldFile> OldFiles() const;

 private:
  struct Cached {
    std::uintmax_t size = 0;
    std::filesystem::file_time_type time;
    std::optional<FileEntry> entry;  // nullopt: a bad file
    std::string why;                 // a bad file: why
  };
  std::filesystem::path data_dir_;
  size_t read_budget_ = kReadBudget;
  ExistsFn exists_;
  std::array<std::map<std::filesystem::path, Cached>, std::size(kKinds)> cache_;  // per kind
};

}  // namespace leonida::xml
