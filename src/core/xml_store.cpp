// SPDX-License-Identifier: GPL-3.0-or-later
// Port of Leonida by AlexZero / goodfeelings (see CREDITS.md).
// Task 9b: Leonida v0.6's community XML files; see xml_store.h.
#include "xml_store.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <system_error>
#include <type_traits>

#include "config.h"

namespace leonida::xml {

namespace fs = std::filesystem;

// ======================= the tree =======================

const std::string* Element::Get(std::string_view attr) const {
  for (const Attr& a : attrs)
    if (a.name == attr) return &a.value;
  return nullptr;
}

const Element* Element::Child(std::string_view n) const {
  for (const Element& c : children)
    if (c.name == n) return &c;
  return nullptr;
}

bool SameTree(const Element& a, const Element& b) {
  if (a.name != b.name || a.text != b.text || a.attrs.size() != b.attrs.size() ||
      a.children.size() != b.children.size())
    return false;
  for (size_t i = 0; i < a.attrs.size(); ++i)
    if (a.attrs[i].name != b.attrs[i].name || a.attrs[i].value != b.attrs[i].value) return false;
  for (size_t i = 0; i < a.children.size(); ++i)
    if (!SameTree(a.children[i], b.children[i])) return false;  // depth is capped by the parser
  return true;
}

std::string Error::Text() const {
  if (line <= 0) return what;
  return "line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + what;
}

namespace {

bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool NameStart(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':'; }
bool NameChar(char c) { return NameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.'; }

std::string_view Trim(std::string_view s) {
  while (!s.empty() && IsSpace(s.front())) s.remove_prefix(1);
  while (!s.empty() && IsSpace(s.back())) s.remove_suffix(1);
  return s;
}

void AppendUtf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out += char(cp);
  } else if (cp < 0x800) {
    out += char(0xC0 | (cp >> 6));
    out += char(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += char(0xE0 | (cp >> 12));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
  } else {
    out += char(0xF0 | (cp >> 18));
    out += char(0x80 | ((cp >> 12) & 0x3F));
    out += char(0x80 | ((cp >> 6) & 0x3F));
    out += char(0x80 | (cp & 0x3F));
  }
}

class Parser {
 public:
  Parser(std::string_view s, const Limits& l, Error* err) : s_(s), l_(l), err_(err) {}

  std::optional<Element> Run() {
    if (s_.size() >= 3 && s_.substr(0, 3) == "\xEF\xBB\xBF") s_.remove_prefix(3);
    if (s_.size() > l_.max_bytes) return Fail(0, "over " + std::to_string(l_.max_bytes) + " bytes", false);
    if (const void* nul = std::memchr(s_.data(), 0, s_.size()))
      return Fail(size_t(static_cast<const char*>(nul) - s_.data()), "a NUL byte");
    while (i_ < s_.size()) {
      if (s_[i_] != '<') {
        if (!Text()) return std::nullopt;
        continue;
      }
      if (Starts("<!--")) {
        const size_t end = s_.find("-->", i_ + 4);
        if (end == std::string_view::npos) return Fail(i_, "a comment is not closed");
        i_ = end + 3;
      } else if (Starts("<!")) {
        return Fail(i_, "<! (CDATA / DOCTYPE) is not understood");
      } else if (Starts("<?")) {
        const size_t end = s_.find("?>", i_ + 2);
        if (end == std::string_view::npos) return Fail(i_, "<? is not closed");
        i_ = end + 2;
      } else if (Starts("</")) {
        if (!EndTag()) return std::nullopt;
      } else if (!StartTag()) {
        return std::nullopt;
      }
    }
    if (!open_.empty()) return Fail(s_.size(), "the root element is not closed");
    if (!root_) return Fail(s_.size(), "no root element");
    return std::move(root_);
  }

 private:
  bool Starts(std::string_view p) const { return s_.substr(i_, p.size()) == p; }

  std::nullopt_t Fail(size_t at, std::string what, bool with_position = true) {
    if (err_) {
      err_->what = std::move(what);
      err_->line = err_->column = 0;
      if (with_position) {
        at = std::min(at, s_.size());
        err_->line = 1;
        size_t line_start = 0;
        for (size_t k = 0; k < at; ++k)
          if (s_[k] == '\n') {
            ++err_->line;
            line_start = k + 1;
          }
        err_->column = int(at - line_start) + 1;
      }
    }
    return std::nullopt;
  }

  // Decodes the five predefined entities and character references of `raw` (which starts at `pos`) into `out`.
  bool Decode(std::string_view raw, size_t pos, std::string& out) {
    for (size_t k = 0; k < raw.size(); ++k) {
      const char c = raw[k];
      if (c != '&') {
        out += c;
        continue;
      }
      const size_t semi = raw.find(';', k + 1);
      const std::string_view ent = semi == std::string_view::npos || semi - k > 12 ? std::string_view()
                                                                                    : raw.substr(k + 1, semi - k - 1);
      if (!ent.empty() && ent[0] == '#') {
        const bool hex = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X');
        const std::string_view digits = ent.substr(hex ? 2 : 1);
        uint32_t cp = 0;
        const auto r = std::from_chars(digits.data(), digits.data() + digits.size(), cp, hex ? 16 : 10);
        if (digits.empty() || r.ec != std::errc() || r.ptr != digits.data() + digits.size() || cp == 0 ||
            cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
          Fail(pos + k, "a bad character reference");
          return false;
        }
        AppendUtf8(out, cp);
      } else if (ent == "amp") {
        out += '&';
      } else if (ent == "lt") {
        out += '<';
      } else if (ent == "gt") {
        out += '>';
      } else if (ent == "quot") {
        out += '"';
      } else if (ent == "apos") {
        out += '\'';
      } else {
        Fail(pos + k, "an unknown entity");
        return false;
      }
      k = semi;
    }
    return true;
  }

  bool Text() {
    const size_t start = i_;
    size_t end = s_.find('<', i_);
    if (end == std::string_view::npos) end = s_.size();
    const std::string_view raw = s_.substr(start, end - start);
    i_ = end;
    const bool blank = Trim(raw).empty();
    if (open_.empty()) {
      if (blank) return true;
      Fail(start + raw.find_first_not_of(" \t\r\n"),
           root_ ? "text after the root element" : "text before the root element");
      return false;
    }
    Element& top = open_.back();
    if (blank && top.text.empty()) return true;  // indentation between children
    if (raw.size() > l_.max_value || top.text.size() + raw.size() > l_.max_value) {
      Fail(start, "a value is too long");
      return false;
    }
    return Decode(raw, start, top.text);
  }

  // Reads a name at i_; empty (and nothing consumed) if there is none.
  std::string_view Name() {
    if (i_ >= s_.size() || !NameStart(s_[i_])) return {};
    const size_t start = i_;
    while (i_ < s_.size() && NameChar(s_[i_])) ++i_;
    return s_.substr(start, i_ - start);
  }

  bool SkipSpace() {
    const size_t start = i_;
    while (i_ < s_.size() && IsSpace(s_[i_])) ++i_;
    return i_ > start;
  }

  bool StartTag() {
    const size_t tag = i_;
    if (root_ && open_.empty()) {
      Fail(tag, "text after the root element");
      return false;
    }
    if (open_.size() >= l_.max_depth) {
      Fail(tag, "nested too deep");
      return false;
    }
    if (++elements_ > l_.max_elements) {
      Fail(tag, "too many elements");
      return false;
    }
    ++i_;
    const std::string_view name = Name();
    if (name.empty()) {
      Fail(tag, "a tag is not understood");
      return false;
    }
    if (name.size() > l_.max_name) {
      Fail(tag + 1, "a name is too long");
      return false;
    }
    Element el;
    el.name = std::string(name);
    PositionOf(tag, el);
    for (;;) {
      const bool spaced = SkipSpace();
      if (i_ >= s_.size()) {
        Fail(tag, "a tag is not understood");
        return false;
      }
      if (s_[i_] == '/') {
        if (i_ + 1 >= s_.size() || s_[i_ + 1] != '>') {
          Fail(i_, "a tag is not understood");
          return false;
        }
        i_ += 2;
        el.self_closing = true;
        Close(std::move(el));
        return true;
      }
      if (s_[i_] == '>') {
        ++i_;
        open_.push_back(std::move(el));
        return true;
      }
      const size_t at = i_;
      const std::string_view an = spaced ? Name() : std::string_view();
      if (an.empty()) {
        Fail(at, "a tag is not understood");
        return false;
      }
      if (an.size() > l_.max_name) {
        Fail(at, "a name is too long");
        return false;
      }
      SkipSpace();
      if (i_ >= s_.size() || s_[i_] != '=') {
        Fail(at, "a tag is not understood");
        return false;
      }
      ++i_;
      SkipSpace();
      if (i_ >= s_.size() || (s_[i_] != '"' && s_[i_] != '\'')) {
        Fail(at, "a tag is not understood");
        return false;
      }
      const char quote = s_[i_++];
      const size_t vstart = i_;
      const size_t vend = s_.find(quote, vstart);
      if (vend == std::string_view::npos) {
        Fail(at, "a tag is not understood");
        return false;
      }
      const std::string_view raw = s_.substr(vstart, vend - vstart);
      if (raw.find('<') != std::string_view::npos) {
        Fail(vstart + raw.find('<'), "a tag is not understood");
        return false;
      }
      if (raw.size() > l_.max_value) {
        Fail(vstart, "a value is too long");
        return false;
      }
      i_ = vend + 1;
      for (const Attr& a : el.attrs)
        if (a.name == an) {
          Fail(at, "a duplicate attribute");
          return false;
        }
      if (el.attrs.size() >= l_.max_attrs) {
        Fail(at, "too many attributes");
        return false;
      }
      Attr a;
      a.name = std::string(an);
      if (!Decode(raw, vstart, a.value)) return false;
      el.attrs.push_back(std::move(a));
    }
  }

  bool EndTag() {
    const size_t tag = i_;
    i_ += 2;
    const std::string_view name = Name();
    SkipSpace();
    if (name.empty() || i_ >= s_.size() || s_[i_] != '>' || open_.empty() || open_.back().name != name) {
      Fail(tag, "an end tag is not understood");
      return false;
    }
    ++i_;
    Element el = std::move(open_.back());
    open_.pop_back();
    el.text = std::string(Trim(el.text));
    Close(std::move(el));
    return true;
  }

  void Close(Element el) {
    if (open_.empty()) root_ = std::move(el);
    else open_.back().children.push_back(std::move(el));
  }

  void PositionOf(size_t at, Element& el) {
    // Line counting is incremental: elements come in file order.
    for (; counted_ < at; ++counted_)
      if (s_[counted_] == '\n') {
        ++line_;
        line_start_ = counted_ + 1;
      }
    el.line = line_;
    el.column = int(at - line_start_) + 1;
  }

  std::string_view s_;
  const Limits& l_;
  Error* err_;
  size_t i_ = 0;
  size_t elements_ = 0;
  std::vector<Element> open_;  // the elements not closed yet, root first (an explicit stack: no recursion)
  std::optional<Element> root_;
  size_t counted_ = 0, line_start_ = 0;
  int line_ = 1;
};

void WriteElement(std::string& out, const Element& el, const std::string& indent) {
  out += indent + "<" + el.name;
  for (const Attr& a : el.attrs) out += " " + a.name + "=\"" + Escape(a.value) + "\"";
  if (el.children.empty() && el.text.empty()) {
    out += "/>\n";
    return;
  }
  if (el.children.empty()) {
    out += ">" + Escape(el.text) + "</" + el.name + ">\n";
    return;
  }
  out += ">\n";
  const std::string inner = indent + "  ";
  if (!el.text.empty()) out += inner + Escape(el.text) + "\n";
  for (const Element& c : el.children) WriteElement(out, c, inner);
  out += indent + "</" + el.name + ">\n";
}

}  // namespace

std::optional<Element> Parse(std::string_view text, const Limits& limits, Error* err) {
  return Parser(text, limits, err).Run();
}

std::string Escape(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      default: out += c;
    }
  }
  return out;
}

std::string Serialize(const Element& root, std::string_view comment) {
  std::string out = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
  if (!comment.empty()) {
    std::string c(comment);
    for (size_t p; (p = c.find("--")) != std::string::npos;) c.replace(p, 2, "- -");
    out += "<!-- " + c + " -->\n";
  }
  WriteElement(out, root, "");
  return out;
}

// ======================= values =======================

std::optional<uint64_t> ParseUnsigned(std::string_view s, int bits) {
  s = Trim(s);
  int base = 10;
  if (s.size() >= 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
    base = 16;
    s.remove_prefix(2);
  }
  if (s.empty() || s[0] == '+' || s[0] == '-') return std::nullopt;
  uint64_t v = 0;
  const auto r = std::from_chars(s.data(), s.data() + s.size(), v, base);
  if (r.ec != std::errc() || r.ptr != s.data() + s.size()) return std::nullopt;
  if (bits < 64 && v >> bits) return std::nullopt;
  return v;
}

std::optional<double> ParseNumber(std::string_view s) {
  s = Trim(s);
  if (s.empty()) return std::nullopt;
  double v = 0;
  const auto r = std::from_chars(s.data(), s.data() + s.size(), v, std::chars_format::general);
  if (r.ec != std::errc() || r.ptr != s.data() + s.size() || !std::isfinite(v)) return std::nullopt;
  return v;
}

std::optional<bool> ParseBool(std::string_view s) {
  s = Trim(s);
  if (s == "true" || s == "1") return true;
  if (s == "false" || s == "0") return false;
  return std::nullopt;
}

namespace {
// The length of the valid UTF-8 character at s[i], or 0 if the bytes there are not one.
size_t Utf8Len(std::string_view s, size_t i) {
  const auto b = [&](size_t k) -> uint8_t { return i + k < s.size() ? uint8_t(s[i + k]) : uint8_t(0); };
  const auto cont = [&](size_t k, uint8_t lo = 0x80, uint8_t hi = 0xBF) { return b(k) >= lo && b(k) <= hi; };
  const uint8_t c = b(0);
  if (c < 0x80) return 1;
  if (c >= 0xC2 && c <= 0xDF) return cont(1) ? 2 : 0;
  if (c == 0xE0) return cont(1, 0xA0) && cont(2) ? 3 : 0;
  if ((c >= 0xE1 && c <= 0xEC) || c == 0xEE || c == 0xEF) return cont(1) && cont(2) ? 3 : 0;
  if (c == 0xED) return cont(1, 0x80, 0x9F) && cont(2) ? 3 : 0;
  if (c == 0xF0) return cont(1, 0x90) && cont(2) && cont(3) ? 4 : 0;
  if (c >= 0xF1 && c <= 0xF3) return cont(1) && cont(2) && cont(3) ? 4 : 0;
  if (c == 0xF4) return cont(1, 0x80, 0x8F) && cont(2) && cont(3) ? 4 : 0;
  return 0;
}
}  // namespace

std::string ShowText(std::string_view raw, size_t max_bytes) {
  std::string out;
  for (size_t i = 0; i < raw.size();) {
    const size_t n = Utf8Len(raw, i);
    const std::string_view ch = n ? raw.substr(i, n) : std::string_view("?");
    if (out.size() + ch.size() > max_bytes) break;
    out += ch;
    i += n ? n : 1;
  }
  return out;
}

std::string FileNamePart(std::string_view s) {
  std::string out;
  for (char c : s) {
    if (out.size() >= 40) break;
    const bool keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' ||
                      c == '-' || c == '_';
    out += keep ? c : '_';
  }
  return out;
}

// ======================= the kinds =======================

const KindInfo& Info(Kind k) {
  static const KindInfo kInfo[] = {
      {Kind::Teleports, L"teleports", "teleports", "Teleports", 0x10000},
      {Kind::Outfits, L"outfits", "outfits", "Outfit", 0x10000},
      {Kind::Garage, L"garage", "garage", "Vehicle", 0x10000},
      {Kind::Favorites, L"favorites", "favorites", "Favorites", 0x10000},
      {Kind::SpoonerMaps, L"spooner\\maps", "spooner/maps", "SpoonerPlacements", 0x60000},
      {Kind::SpoonerVehicles, L"spooner\\vehicles", "spooner/vehicles", "Vehicle", 0x60000},
  };
  return kInfo[size_t(k)];
}

bool InsideMap(double x, double y, double z) {
  return x >= -12000 && x <= 12000 && y >= -12000 && y <= 12000 && z >= -200 && z <= 3000;
}

std::optional<HandlingTag> DecodeHandling(uint32_t part) {
  if ((part & kHandlingTagMask) != kHandlingTag) return std::nullopt;
  HandlingTag t;
  t.setting = int((part >> 12) & 0xF);
  const int v = int(part & 0xFFF);
  t.value = v >= 0x800 ? v - 0x1000 : v;
  return t;
}

namespace {

constexpr char kBadEntry[] = "an entry is not understood (hash, \"/>\")";

std::string Attr0(const Element& e, std::string_view a) {
  const std::string* v = e.Get(a);
  return v ? *v : std::string();
}

// An entry element: self-closing, nothing inside (XML_COMMUNITY.md "Each entry must be a self-closing element").
bool PlainEntry(const Element& e) { return e.self_closing && e.children.empty() && e.text.empty(); }

bool Model(const Element& root, uint64_t* out, std::string* why) {
  const std::string* m = root.Get("model");
  if (!m) {
    *why = "no model";
    return false;
  }
  const auto v = ParseUnsigned(*m, 64);
  if (!v || *v == 0) {
    *why = "bad model";
    return false;
  }
  *out = *v;
  return true;
}

// Every <Entry hash=.../> child: its hash (bits wide, not 0). False (and why) on a bad one.
template <typename Fn>
bool Entries(const Element& root, std::string_view entry, int bits, Fn&& each, std::string* why) {
  for (const Element& c : root.children) {
    if (c.name != entry) continue;
    if (!PlainEntry(c)) {
      *why = kBadEntry;
      return false;
    }
    const std::string* h = c.Get("hash");
    const auto v = h ? ParseUnsigned(*h, bits) : std::nullopt;
    if (!v || *v == 0) {
      *why = "bad hash";
      return false;
    }
    if (!each(c, *v)) return false;
  }
  return true;
}

std::optional<Content> ParseOutfit(const Element& root, std::string* why) {
  Outfit o;
  o.name = Attr0(root, "name");
  o.author = Attr0(root, "author");
  if (!Model(root, &o.model, why)) return std::nullopt;
  if (const std::string* b = root.Get("base")) {
    const auto v = ParseUnsigned(*b, 32);
    if (!v) {
      *why = "bad base";
      return std::nullopt;
    }
    if (*v != 0) o.base = uint32_t(*v);
  }
  size_t n = 0;
  const bool ok = Entries(
      root, "Item", 32,
      [&](const Element& c, uint64_t h) {
        if (++n > kMaxOutfitItems) {
          *why = "too many entries";
          return false;
        }
        OutfitItem it{uint32_t(h), 0};
        if (const std::string* var = c.Get("variant")) {
          const auto v = ParseUnsigned(*var, 32);
          if (!v) {
            *why = "bad variant";
            return false;
          }
          it.variant = uint32_t(*v);
        }
        (it.hash >= kTagItemFirst && it.hash <= kTagItemLast ? o.tags : o.items).push_back(it);
        return true;
      },
      why);
  if (!ok) return std::nullopt;
  return o;
}

std::optional<Content> ParseCar(const Element& root, std::string* why) {
  Car car;
  car.name = Attr0(root, "name");
  car.author = Attr0(root, "author");
  if (!Model(root, &car.model, why)) return std::nullopt;
  if (const std::string* n = root.Get("neon")) {
    const auto v = ParseUnsigned(*n, 32);
    if (!v || *v > 10) {
      *why = "bad neon";
      return std::nullopt;
    }
    car.neon = unsigned(*v);
  }
  size_t n = 0;
  const bool ok = Entries(
      root, "Part", 32,
      [&](const Element&, uint64_t h) {
        if (++n > kMaxCarParts) {
          *why = "too many Parts (250 per vehicle)";
          return false;
        }
        if (const auto tag = DecodeHandling(uint32_t(h))) {
          if (tag->setting == 15) car.handling_saved = true;
          else if (tag->setting <= 8) car.handling.push_back(*tag);
        } else {
          car.parts.push_back(uint32_t(h));
        }
        return true;
      },
      why);
  if (!ok) return std::nullopt;
  return car;
}

std::optional<Content> ParseFavorites(const Element& root, std::string* why) {
  Favorites f;
  f.name = Attr0(root, "name");
  f.author = Attr0(root, "author");
  const bool ok = Entries(
      root, "Model", 64,
      [&](const Element&, uint64_t h) {
        if (f.models.size() >= kMaxFavoriteModels) {
          *why = "too many entries";
          return false;
        }
        f.models.push_back(h);
        return true;
      },
      why);
  if (!ok) return std::nullopt;
  return f;
}

std::optional<Content> ParseTeleports(const Element& root, std::string* why) {
  if (root.name != "Teleports") {
    *why = "the root element is not understood";
    return std::nullopt;
  }
  std::vector<Location> out;
  for (const Element& c : root.children) {
    if (c.name != "Location") continue;
    if (out.size() >= 255) {
      *why = "too many entries";
      return std::nullopt;
    }
    Location l;
    l.name = Attr0(c, "name");
    l.author = Attr0(c, "author");
    const std::string *x = c.Get("x"), *y = c.Get("y"), *z = c.Get("z"), *h = c.Get("heading");
    const auto vx = x ? ParseNumber(*x) : std::nullopt;
    const auto vy = y ? ParseNumber(*y) : std::nullopt;
    const auto vz = z ? ParseNumber(*z) : std::nullopt;
    const auto vh = h ? ParseNumber(*h) : std::optional<double>(0.0);
    // A heading past a full turn is refused, not wrapped (fix round 1, I-1): 1e300 would turn into inf on the cast
    // to float, and the loader's writer only ever writes 0..360 ("%.1f").
    if (!vx || !vy || !vz || !vh || std::fabs(*vh) > 360.0) {
      *why = "a <Location> not understood";
      return std::nullopt;
    }
    if (!InsideMap(*vx, *vy, *vz)) {
      *why = "the position is outside the map";
      return std::nullopt;
    }
    l.x = *vx;
    l.y = *vy;
    l.z = *vz;
    l.heading = *vh;
    out.push_back(std::move(l));
  }
  if (out.empty()) {
    *why = "no <Location>";
    return std::nullopt;
  }
  return out;
}

// Counts a Spooner entry (a <Placement>, a build's root car or one of its attachments) and its car parts.
struct SpoonerCount {
  SpoonerFile f;
  size_t entries = 0, parts = 0;
  void Entry(const Element& e) {
    ++entries;
    const Element* t = e.Child("Type");
    const auto type = t ? ParseUnsigned(t->text, 32) : std::nullopt;
    if (type == 1u) ++f.peds;
    else if (type == 2u) ++f.vehicles;
    else if (type == 3u) ++f.objects;  // any other Type is a bad entry, left out when loading
  }
  bool Parts(const Element& e, std::string* why) {
    for (const Element& vp : e.children) {
      if (vp.name != "VehicleProperties") continue;
      size_t n = 0;
      for (const Element& p : vp.children)
        if (p.name == "Part") ++n;
      if (n > kMaxCarParts) {
        *why = "too many Parts (250 per vehicle)";
        return false;
      }
      parts += n;
    }
    return true;
  }
  bool Check(std::string* why) const {
    if (entries > kMaxSpoonerEntries) *why = "too many entries (72)";
    else if (f.objects > kMaxSpoonerObjects) *why = "too many objects (32)";
    else if (f.peds > kMaxSpoonerPeds) *why = "too many peds (32)";
    else if (f.vehicles > kMaxSpoonerVehicles) *why = "too many vehicles (8)";
    else if (parts > kMaxFileParts) *why = "too many Parts in the file (2048)";
    else return true;
    return false;
  }
};

std::optional<Content> ParseSpoonerMap(const Element& root, std::string* why) {
  SpoonerCount c;
  c.f.name = Attr0(root, "name");
  c.f.author = Attr0(root, "author");
  for (const Element& p : root.children) {
    if (p.name != "Placement") continue;
    c.Entry(p);
    if (!c.Parts(p, why)) return std::nullopt;
  }
  if (!c.Check(why)) return std::nullopt;
  return c.f;
}

std::optional<Content> ParseSpoonerBuild(const Element& root, std::string* why) {
  SpoonerCount c;
  c.f.name = Attr0(root, "name");
  c.f.author = Attr0(root, "author");
  const Element* m = root.Child("ModelHash");
  const auto model = m ? ParseUnsigned(m->text, 64) : std::nullopt;
  if (!model || *model == 0) {
    *why = "bad model";
    return std::nullopt;
  }
  ++c.entries;  // the build's car
  ++c.f.vehicles;
  if (!c.Parts(root, why)) return std::nullopt;
  if (const Element* list = root.Child("SpoonerAttachments"))
    for (const Element& a : list->children) {
      if (a.name != "Attachment") continue;
      c.Entry(a);
      if (!c.Parts(a, why)) return std::nullopt;
    }
  if (!c.Check(why)) return std::nullopt;
  return c.f;
}

}  // namespace

std::optional<Content> ParseFile(Kind k, std::string_view text, std::string* why) {
  std::string scratch;
  if (!why) why = &scratch;
  const KindInfo& info = Info(k);
  if (text.size() > info.max_bytes) {
    *why = info.max_bytes == 0x10000 ? "over 64 KB" : "over 384 KB";
    return std::nullopt;
  }
  Limits l;
  l.max_bytes = info.max_bytes;
  Error err;
  const auto root = Parse(text, l, &err);
  if (!root) {
    *why = err.Text();
    return std::nullopt;
  }
  if (k == Kind::Teleports) return ParseTeleports(*root, why);
  if (root->name != info.root) {
    *why = std::string("no <") + info.root + ">";
    return std::nullopt;
  }
  switch (k) {
    case Kind::Outfits: return ParseOutfit(*root, why);
    case Kind::Garage: return ParseCar(*root, why);
    case Kind::Favorites: return ParseFavorites(*root, why);
    case Kind::SpoonerMaps: return ParseSpoonerMap(*root, why);
    case Kind::SpoonerVehicles: return ParseSpoonerBuild(*root, why);
    default: return std::nullopt;
  }
}

namespace {
std::string Printf(const char* fmt, ...) {
  char buf[128];
  va_list ap;
  va_start(ap, fmt);
  const int n = std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  return n > 0 ? std::string(buf, std::min(size_t(n), sizeof buf - 1)) : std::string();
}
}  // namespace

std::string WriteLocation(const Location& l) {
  // The loader's tx_new: the header, then " x="%.2f" y="%.2f" z="%.2f"" and " heading="%.1f"" (Part D).
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<!-- Leonida saved location (XML_TELEPORTS.md). Share it: copy this file into /data/leonida/xml/teleports/ "
         "-->\n<Teleports version=\"2\">\n  <Location name=\"" +
         Escape(ShowText(l.name)) + "\" author=\"" + Escape(ShowText(l.author)) + "\"" +
         Printf(" x=\"%.2f\" y=\"%.2f\" z=\"%.2f\"", l.x, l.y, l.z) + Printf(" heading=\"%.1f\"", l.heading) +
         "/>\n</Teleports>\n";
}

std::string WriteOutfit(const Outfit& o) {
  // The loader's community header (menu kind, folder, root), then model="0x%016llX", base="0x%08X" and the
  // items "  <Item hash="0x%08X" variant="0x%08X"/>" (Part D).
  std::string s = std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n") +
                  "<!-- Leonida Outfit (XML_COMMUNITY.md). Share it: copy this file into /data/leonida/xml/" +
                  Info(Kind::Outfits).folder_u8 + "/ -->\n<Outfit version=\"1\" name=\"" + Escape(ShowText(o.name)) +
                  "\" author=\"" + Escape(ShowText(o.author)) + "\"" +
                  Printf(" model=\"0x%016llX\"", static_cast<unsigned long long>(o.model));
  if (o.base) s += Printf(" base=\"0x%08X\"", unsigned(*o.base));
  s += ">\n";
  for (const auto* list : {&o.items, &o.tags})
    for (const OutfitItem& it : *list)
      s += Printf("  <Item hash=\"0x%08X\" variant=\"0x%08X\"/>\n", unsigned(it.hash), unsigned(it.variant));
  return s + "</Outfit>\n";
}

// ======================= the folders =======================

namespace {

std::string U8(const fs::path& p) { return PathText(p); }  // never throws (config.h)

bool EndsWithXml(const std::string& name) {
  if (name.size() < 4) return false;
  std::string ext = name.substr(name.size() - 4);
  for (char& c : ext) c = char(std::tolower(uint8_t(c)));
  return ext == ".xml";
}

// A listed file: its names shown (ShowText; a file without `name` shows its file name) and what it holds.
FileEntry MakeEntry(const fs::path& path, const std::string& file, Content content) {
  FileEntry e;
  e.path = path;
  e.file = file;
  std::string raw_name, raw_author;
  std::visit(
      [&](const auto& c) {
        using T = std::decay_t<decltype(c)>;
        if constexpr (std::is_same_v<T, std::vector<Location>>) {
          raw_name = c.front().name;
          raw_author = c.front().author;
        } else {
          raw_name = c.name;
          raw_author = c.author;
        }
      },
      content);
  e.name = ShowText(raw_name.empty() ? file.substr(0, file.size() - 4) : raw_name);
  e.author = ShowText(raw_author);
  e.content = std::move(content);
  return e;
}

const char* const kOldFiles[] = {"outfits.cfg", "garage.cfg", "theme.cfg", "layout.cfg", "vipatch.cfg"};

}  // namespace

XmlFiles::XmlFiles(fs::path data_dir) : data_dir_(std::move(data_dir)) {}

fs::path XmlFiles::Folder(Kind k) const { return data_dir_ / L"xml" / Info(k).folder; }

void XmlFiles::CreateFolders() const {
  std::error_code ec;
  for (Kind k : kKinds) fs::create_directories(Folder(k), ec);
}

Listing XmlFiles::List(Kind k) {
  Listing out;
  auto& cache = cache_[size_t(k)];
  const fs::path dir = Folder(k);
  std::error_code ec;
  if (!fs::is_directory(dir, ec)) {
    cache.clear();
    return out;
  }
  struct Found {
    std::string name;
    fs::path path;
    std::uintmax_t size = 0;
    fs::file_time_type time;
    std::string stat_error;  // the size or time could not be read
  };
  std::vector<Found> found;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    Found f;
    f.name = U8(it->path().filename());
    if (f.name.empty() || f.name[0] == '.' || !EndsWithXml(f.name)) continue;
    std::error_code fec;
    if (!it->is_regular_file(fec)) continue;
    f.path = it->path();
    f.size = it->file_size(fec);  // from the directory listing on Windows: no extra file access
    if (!fec) f.time = it->last_write_time(fec);
    if (fec) f.stat_error = fec.message();
    found.push_back(std::move(f));
  }
  if (ec) out.error = "cannot list " + U8(dir) + " (" + ec.message() + ")";
  std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
    return a.name != b.name ? a.name < b.name : a.path < b.path;  // two names can show the same (U+FFFD)
  });
  if (found.size() > kMaxListed) {
    out.not_shown = found.size() - kMaxListed;
    found.resize(kMaxListed);
  }
  const KindInfo& info = Info(k);
  std::map<fs::path, Cached> next;  // the files of this listing: the cache drops removed ones
  size_t spent = 0;
  for (Found& f : found) {
    const std::string& name = f.name;
    const fs::path& path = f.path;
    const Cached* got = nullptr;
    if (f.stat_error.empty()) {
      const auto c = cache.find(path);
      if (c != cache.end() && c->second.size == f.size && c->second.time == f.time)
        got = &next.emplace(path, std::move(c->second)).first->second;
    }
    if (!got) {
      if (f.stat_error.empty() && f.size <= info.max_bytes && spent >= read_budget_) {
        ++out.not_read;  // past the budget: the next listing reads it
        continue;
      }
      Cached c;
      c.size = f.size;
      c.time = f.time;
      std::optional<Content> content;
      bool keep = f.stat_error.empty();
      if (!f.stat_error.empty()) {
        c.why = "cannot read it (" + f.stat_error + ")";
      } else if (f.size > info.max_bytes) {
        c.why = info.max_bytes == 0x10000 ? "over 64 KB" : "over 384 KB";
      } else {
        spent += size_t(f.size);
        ++out.read;
        bool missing = false;
        const auto text = ReadSmallFile(path, info.max_bytes, &missing, &c.why);
        if (text) {
          content = ParseFile(k, *text, &c.why);
        } else {
          keep = false;  // could not be read now: tried again next time
          if (missing) c.why = "it is no longer in the folder";
        }
      }
      if (content) c.entry = MakeEntry(path, name, std::move(*content));
      got = keep ? &next.emplace(path, std::move(c)).first->second : nullptr;
      if (!got) {
        if (out.bad++ == 0) out.first_bad = name + ": " + c.why;
        continue;
      }
    }
    if (!got->entry) {
      if (out.bad++ == 0) out.first_bad = name + ": " + got->why;
      continue;
    }
    out.entries.push_back(*got->entry);
  }
  cache = std::move(next);
  return out;
}

XmlFiles::Written XmlFiles::WriteNew(Kind k, std::string_view name, std::string_view author,
                                     std::string_view text) const {
  Written w;
  const fs::path dir = Folder(k);
  std::error_code ec;
  fs::create_directories(dir, ec);
  const std::string base = FileNamePart(name) + "_by_" + FileNamePart(author);
  for (int n = 1; n < 1000; ++n) {
    const std::string file = n == 1 ? base + ".xml" : base + " (" + std::to_string(n) + ").xml";
    const fs::path p = dir / fs::path(file);  // ASCII only (FileNamePart)
    ec.clear();
    const bool there = exists_ ? exists_(p, ec) : fs::exists(p, ec);
    if (ec) continue;  // cannot tell: taken, never "free"
    if (there) {
      bool missing = false;
      std::string why;
      const auto held = ReadSmallFile(p, Info(k).max_bytes, &missing, &why);
      if (held && *held == text) {
        w.status = Written::Status::Same;
        w.path = p;
        return w;
      }
      continue;  // taken: never overwritten
    }
    std::string error;
    bool taken = false;
    if (!WriteFileNew(p, text, &error, &taken)) {
      if (taken) continue;  // it appeared after the check: never replaced, try the next name
      w.error = error;
      return w;
    }
    w.status = Written::Status::Written;
    w.path = p;
    return w;
  }
  w.error = "no free file name for " + base;
  return w;
}

std::string XmlFiles::Author() const {
  for (const fs::path& p : {data_dir_ / L"config" / L"teleport_author.txt", data_dir_ / L"xml" / L"teleport_author.txt"}) {
    bool missing = false;
    std::string why;
    const auto text = ReadSmallFile(p, 4096, &missing, &why);
    if (!text) continue;
    std::string_view line(*text);
    if (line.size() >= 3 && line.substr(0, 3) == "\xEF\xBB\xBF") line.remove_prefix(3);
    line = line.substr(0, line.find_first_of("\r\n"));
    const std::string shown = ShowText(Trim(line));
    if (!shown.empty()) return shown;
  }
  return "";
}

std::vector<std::string> XmlFiles::RemoveStrayTemps() const {
  std::vector<std::string> lines;
  for (Kind k : kKinds) {
    std::error_code ec;
    const fs::path dir = Folder(k);
    if (!fs::is_directory(dir, ec)) continue;
    std::vector<fs::path> stray;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
      const std::wstring name = it->path().filename().wstring();  // the wide name: any name matches, none throws
      const size_t tag = name.rfind(L".xml.tmp");
      if (tag == std::wstring::npos || tag + 8 >= name.size() ||
          name.find_first_not_of(L"0123456789", tag + 8) != std::wstring::npos)
        continue;
      std::error_code fec;
      if (it->is_regular_file(fec)) stray.push_back(it->path());
    }
    for (const fs::path& p : stray) {
      fs::remove(p, ec);
      lines.push_back(ec ? "xml: could not remove " + U8(p) + " (" + ec.message() + ")"
                         : "xml: removed " + U8(p) + " (a temp file left half-written by a crash)");
    }
  }
  return lines;
}

std::vector<XmlFiles::OldFile> XmlFiles::OldFiles() const {
  std::vector<OldFile> out;
  for (const char* name : kOldFiles)
    for (const fs::path& p : {data_dir_ / L"config" / name, data_dir_ / name}) {
      std::error_code ec;
      if (fs::is_regular_file(p, ec)) out.push_back(OldFile{name, p});
    }
  return out;
}

}  // namespace leonida::xml
