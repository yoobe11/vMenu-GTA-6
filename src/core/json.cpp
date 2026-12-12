// SPDX-License-Identifier: GPL-3.0-or-later
#include "json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>

namespace leonida::json {

Value Value::Bool(bool b) {
  Value v;
  v.type = Type::Bool;
  v.boolean = b;
  return v;
}

Value Value::Number(double n) {
  Value v;
  v.type = Type::Number;
  v.number = n;
  return v;
}

Value Value::String(std::string s) {
  Value v;
  v.type = Type::String;
  v.string = std::move(s);
  return v;
}

const Value* Object::Find(std::string_view key) const {
  const auto it = index_.find(std::string(key));
  return it == index_.end() ? nullptr : &members_[it->second].value;
}

void Object::Set(std::string key, Value v) {
  const auto it = index_.find(key);
  if (it != index_.end()) {
    members_[it->second].value = std::move(v);
    return;
  }
  index_.emplace(key, members_.size());
  members_.push_back(Member{std::move(key), std::move(v)});
}

bool Object::Erase(std::string_view key) {
  const auto it = index_.find(std::string(key));
  if (it == index_.end()) return false;
  members_.erase(members_.begin() + std::ptrdiff_t(it->second));
  index_.clear();
  for (size_t i = 0; i < members_.size(); ++i) index_.emplace(members_[i].key, i);
  return true;
}

std::string ParseError::Text() const {
  return "line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + what;
}

namespace {

constexpr int kMaxDepth = 64;  // nested arrays / objects inside a value

bool BelowRange(std::string_view t);

class Parser {
 public:
  Parser(std::string_view s, ParseInfo* info) : s_(s), info_(info) {}

  std::optional<Object> Run(ParseError* err) {
    if (s_.substr(0, 3) == "\xEF\xBB\xBF") i_ = 3;  // a UTF-8 BOM (Notepad writes one)
    Object obj;
    Ws();
    if (!Eat('{')) return Fail(err, "expected '{' (the file must be one JSON object)");
    Ws();
    if (!Eat('}')) {
      for (;;) {
        Ws();
        if (Peek() != '"') return Fail(err, "expected a key in quotes");
        std::string key;
        if (!String(key)) return Fail(err, why_);
        Ws();
        if (!Eat(':')) return Fail(err, "expected ':' after the key");
        Ws();
        Value v;
        if (!Top(v)) return Fail(err, why_);
        obj.Set(std::move(key), std::move(v));
        Ws();
        if (Eat(',')) continue;
        if (Eat('}')) break;
        return Fail(err, "expected ',' or '}'");
      }
    }
    Ws();
    if (i_ != s_.size()) return Fail(err, "unexpected text after the object");
    return obj;
  }

 private:
  std::optional<Object> Fail(ParseError* err, const std::string& what) {
    if (err) {
      err->line = 1;
      err->column = 1;
      for (size_t k = 0; k < i_ && k < s_.size(); ++k) {
        if (s_[k] == '\n') {
          ++err->line;
          err->column = 1;
        } else {
          ++err->column;
        }
      }
      err->what = what;
    }
    return std::nullopt;
  }
  bool Bad(const char* why) {
    why_ = why;
    return false;
  }
  char Peek() const { return i_ < s_.size() ? s_[i_] : '\0'; }
  bool AtEnd() const { return i_ >= s_.size(); }
  bool Eat(char c) {
    if (AtEnd() || s_[i_] != c) return false;
    ++i_;
    return true;
  }
  void Ws() {
    while (!AtEnd() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r')) ++i_;
  }
  bool Word(std::string_view w) {
    if (s_.substr(i_, w.size()) != w) return Bad("bad value (expected true, false, null, a number, a string, [ or {)");
    i_ += w.size();
    return true;
  }

  // A top-level value: typed, with its source text.
  bool Top(Value& v) {
    const size_t b = i_;
    const char c = Peek();
    bool ok = false;
    if (c == '"') {
      v.type = Type::String;
      ok = String(v.string);
    } else if (c == 't') {
      v.type = Type::Bool;
      v.boolean = true;
      ok = Word("true");
    } else if (c == 'f') {
      v.type = Type::Bool;
      ok = Word("false");
    } else if (c == 'n') {
      v.type = Type::Null;
      ok = Word("null");
    } else if (c == '-' || (c >= '0' && c <= '9')) {
      v.type = Type::Number;
      ok = Number(v.number);
    } else if (c == '[' || c == '{') {
      v.type = c == '[' ? Type::Array : Type::Object;
      ok = Nested(0);
    } else {
      return Bad("bad value (expected true, false, null, a number, a string, [ or {)");
    }
    if (ok) v.raw = std::string(s_.substr(b, i_ - b));
    return ok;
  }

  // Any value, checked only (inside an array or object).
  bool Any(int depth) {
    const char c = Peek();
    if (c == '"') {
      std::string t;
      return String(t);
    }
    if (c == 't') return Word("true");
    if (c == 'f') return Word("false");
    if (c == 'n') return Word("null");
    if (c == '-' || (c >= '0' && c <= '9')) {
      double d;
      return Number(d);
    }
    if (c == '[' || c == '{') return Nested(depth + 1);
    return Bad("bad value (expected true, false, null, a number, a string, [ or {)");
  }

  bool Nested(int depth) {
    if (depth >= kMaxDepth) return Bad("nested too deep");
    const bool arr = Peek() == '[';
    const char close = arr ? ']' : '}';
    ++i_;
    Ws();
    if (Eat(close)) return true;
    for (;;) {
      Ws();
      if (!arr) {
        if (Peek() != '"') return Bad("expected a key in quotes");
        std::string k;
        if (!String(k)) return false;
        Ws();
        if (!Eat(':')) return Bad("expected ':' after the key");
        Ws();
      }
      if (!Any(depth)) return false;
      Ws();
      if (Eat(',')) continue;
      if (Eat(close)) return true;
      return Bad(arr ? "expected ',' or ']'" : "expected ',' or '}'");
    }
  }

  bool Digits() {
    const size_t b = i_;
    while (!AtEnd() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
    return i_ > b;
  }

  bool Number(double& out) {
    const size_t b = i_;
    Eat('-');
    if (Peek() == '0') {
      ++i_;
      if (Peek() >= '0' && Peek() <= '9') return Bad("bad number (no leading zeros)");
    } else if (!Digits()) {
      return Bad("bad number");
    }
    if (Eat('.') && !Digits()) return Bad("bad number (digits must follow '.')");
    if (Peek() == 'e' || Peek() == 'E') {
      ++i_;
      if (Peek() == '+' || Peek() == '-') ++i_;
      if (!Digits()) return Bad("bad number (digits must follow the exponent)");
    }
    const auto r = std::from_chars(s_.data() + b, s_.data() + i_, out);
    if (r.ec == std::errc::result_out_of_range) {  // valid JSON: read as 0 or the largest double, and counted
      const bool neg = s_[b] == '-';
      out = BelowRange(s_.substr(b, i_ - b)) ? (neg ? -0.0 : 0.0)
                                             : (neg ? -std::numeric_limits<double>::max() : std::numeric_limits<double>::max());
      if (info_) ++info_->out_of_range;
      return true;
    }
    if (r.ec != std::errc() || r.ptr != s_.data() + i_) return Bad("bad number");
    return true;
  }

  static void Utf8(std::string& o, uint32_t cp) {
    if (cp < 0x80) {
      o += char(cp);
    } else if (cp < 0x800) {
      o += char(0xC0 | (cp >> 6));
      o += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      o += char(0xE0 | (cp >> 12));
      o += char(0x80 | ((cp >> 6) & 0x3F));
      o += char(0x80 | (cp & 0x3F));
    } else {
      o += char(0xF0 | (cp >> 18));
      o += char(0x80 | ((cp >> 12) & 0x3F));
      o += char(0x80 | ((cp >> 6) & 0x3F));
      o += char(0x80 | (cp & 0x3F));
    }
  }

  bool Hex4(uint32_t& cp) {
    if (i_ + 4 > s_.size()) return Bad("bad \\u escape");
    unsigned v = 0;
    const auto r = std::from_chars(s_.data() + i_, s_.data() + i_ + 4, v, 16);
    if (r.ec != std::errc() || r.ptr != s_.data() + i_ + 4) return Bad("bad \\u escape");
    i_ += 4;
    cp = v;
    return true;
  }

  bool String(std::string& o) {
    ++i_;  // the opening quote
    while (!AtEnd()) {
      const char c = s_[i_];
      if (c == '"') {
        ++i_;
        return true;
      }
      if (static_cast<unsigned char>(c) < 0x20) return Bad("a control character in a string (write it as \\n, \\t or \\uXXXX)");
      ++i_;
      if (c != '\\') {
        o += c;
        continue;
      }
      if (AtEnd()) break;
      const char e = s_[i_++];
      switch (e) {
        case '"': o += '"'; break;
        case '\\': o += '\\'; break;
        case '/': o += '/'; break;
        case 'b': o += '\b'; break;
        case 'f': o += '\f'; break;
        case 'n': o += '\n'; break;
        case 'r': o += '\r'; break;
        case 't': o += '\t'; break;
        case 'u': {
          uint32_t cp = 0;
          if (!Hex4(cp)) return false;
          if (cp >= 0xD800 && cp <= 0xDBFF) {  // a high surrogate: its low half must follow
            uint32_t lo = 0;
            if (s_.substr(i_, 2) != "\\u") return Bad("a lone surrogate in a \\u escape");
            i_ += 2;
            if (!Hex4(lo)) return false;
            if (lo < 0xDC00 || lo > 0xDFFF) return Bad("a lone surrogate in a \\u escape");
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            return Bad("a lone surrogate in a \\u escape");
          }
          Utf8(o, cp);
          break;
        }
        default:
          --i_;
          return Bad("bad escape in a string");
      }
    }
    return Bad("a string is not closed");
  }

  std::string_view s_;
  ParseInfo* info_;
  size_t i_ = 0;
  std::string why_;
};

// A number from_chars found out of the double range: is it below (true) or above it? The decimal exponent of its
// first non-zero digit decides (a JSON number's grammar is already checked).
bool BelowRange(std::string_view t) {
  size_t k = t[0] == '-' ? 1 : 0;
  long long int_digits = 0, first = 0;  // first: exponent of the first non-zero digit + 1
  bool found = false;
  for (; k < t.size() && t[k] >= '0' && t[k] <= '9'; ++k, ++int_digits)
    if (!found && t[k] != '0') {
      found = true;
      first = -int_digits;  // fixed up below once the integer part's length is known
    }
  if (found) first += int_digits;
  if (k < t.size() && t[k] == '.') {
    long long frac = 0;
    for (++k; k < t.size() && t[k] >= '0' && t[k] <= '9'; ++k, ++frac)
      if (!found && t[k] != '0') {
        found = true;
        first = -frac;
      }
  }
  long long exp = 0;
  if (k < t.size() && (t[k] == 'e' || t[k] == 'E')) {
    ++k;
    const bool neg = k < t.size() && t[k] == '-';
    if (k < t.size() && (t[k] == '-' || t[k] == '+')) ++k;
    for (; k < t.size(); ++k) exp = std::min(exp * 10 + (t[k] - '0'), 100000000LL);
    if (neg) exp = -exp;
  }
  return first + exp <= 0;
}

}  // namespace

std::optional<Object> ParseObject(std::string_view text, ParseError* err, ParseInfo* info) {
  if (info) *info = ParseInfo{};
  return Parser(text, info).Run(err);
}

std::string FormatNumber(double n) {
  if (!std::isfinite(n)) return "0";
  if (n == std::trunc(n) && std::fabs(n) < 1e15) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(n));
    return buf;
  }
  char buf[64];
  const auto r = std::to_chars(buf, buf + sizeof buf, n);
  return std::string(buf, r.ptr);
}

std::string Quote(std::string_view s) {
  std::string o = "\"";
  for (const char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      case '\b': o += "\\b"; break;
      case '\f': o += "\\f"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", unsigned(static_cast<unsigned char>(c)));
          o += buf;
        } else {
          o += c;
        }
    }
  }
  return o + "\"";
}

namespace {
std::string Text(const Value& v) {
  if (!v.raw.empty()) return v.raw;
  switch (v.type) {
    case Type::Bool: return v.boolean ? "true" : "false";
    case Type::Number: return FormatNumber(v.number);
    case Type::String: return Quote(v.string);
    case Type::Array: return "[]";
    case Type::Object: return "{}";
    default: return "null";
  }
}
}  // namespace

std::string Serialize(const Object& obj) {
  if (obj.size() == 0) return "{}\n";
  std::vector<const Member*> sorted;
  for (const Member& m : obj.members()) sorted.push_back(&m);
  std::sort(sorted.begin(), sorted.end(), [](const Member* a, const Member* b) { return a->key < b->key; });
  std::string o = "{\n";
  for (size_t k = 0; k < sorted.size(); ++k) {
    o += "  " + Quote(sorted[k]->key) + ": " + Text(sorted[k]->value);
    o += k + 1 < sorted.size() ? ",\n" : "\n";
  }
  return o + "}\n";
}

}  // namespace leonida::json
