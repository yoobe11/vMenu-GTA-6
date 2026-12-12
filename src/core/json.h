// SPDX-License-Identifier: GPL-3.0-or-later
// A small JSON reader / writer for Leonida v0.6's flat files (config.json, language.json). Pure logic.
//  - Reads one JSON object (RFC 8259; a UTF-8 BOM is skipped). Values at the top level are typed (bool, number,
//    string, null); arrays and objects are checked and kept as their source text. A later duplicate key replaces
//    the earlier one (TRANSLATING.md: "the later one counts"). An error gives the line and column (1-based,
//    columns in bytes), as Leonida's loader logs it.
//  - Writes the object sorted by key, 2-space indent (CONFIG.md). A value read from a file is written back as its
//    exact source text, so a key the writer does not set comes back verbatim.
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace leonida::json {

enum class Type { Null, Bool, Number, String, Array, Object };

struct Value {
  Type type = Type::Null;
  bool boolean = false;  // Bool
  double number = 0;     // Number
  std::string string;    // String: the decoded UTF-8 text
  std::string raw;       // the value's exact source text; empty for a value made in code

  static Value Bool(bool b);
  static Value Number(double n);
  static Value String(std::string s);
};

struct Member {
  std::string key;
  Value value;
};

class Object {
 public:
  const Value* Find(std::string_view key) const;
  // Replaces the key's value (keeping its place) or appends it.
  void Set(std::string key, Value v);
  bool Erase(std::string_view key);
  const std::vector<Member>& members() const { return members_; }
  size_t size() const { return members_.size(); }

 private:
  std::vector<Member> members_;  // keys are unique
  std::unordered_map<std::string, size_t> index_;  // key -> its place in members_ (a big file parses in linear time)
};

// Numbers outside the double range (valid JSON): read as 0 (below) or the largest double (above), and counted.
struct ParseInfo {
  size_t out_of_range = 0;
};

struct ParseError {
  size_t line = 0, column = 0;
  std::string what;
  std::string Text() const;  // "line L, column C: what"
};

// Nullopt (and `err` filled) if `text` is not exactly one JSON object.
std::optional<Object> ParseObject(std::string_view text, ParseError* err = nullptr, ParseInfo* info = nullptr);

// "{\n  \"a\": 1,\n  \"b\": true\n}\n", keys sorted bytewise; an empty object is "{}\n".
std::string Serialize(const Object& obj);

// A whole number as an integer ("60"), anything else in the shortest form that reads back the same ("0.25").
std::string FormatNumber(double n);
// A JSON string literal: quotes, backslash and control characters escaped.
std::string Quote(std::string_view s);

}  // namespace leonida::json
