// src/bench/json_util.hpp — tiny JSON reader/writer helpers. Owner: A (WP-0 Starter).
// Used to read build_info.json / e0_report.json and to write manifests; no third-party library
// (07 §4). Not a general-purpose JSON library: numbers are kept as their source text.
#pragma once

#include <string>
#include <vector>

namespace cpulp::bench {

struct JsonValue {
  enum class Type { kNull, kBool, kNumber, kString, kArray, kObject };
  Type type = Type::kNull;
  bool boolean = false;
  std::string text;                      // string value, or number source text
  std::vector<JsonValue> items;          // array items, or object values
  std::vector<std::string> keys;         // object keys (parallel to items)

  const JsonValue* get(const std::string& key) const;   // object member or nullptr
  // Dotted path lookup, e.g. "candidate.binary_sha256".
  const JsonValue* path(const std::string& dotted) const;
  bool is_string() const { return type == Type::kString; }
};

bool parse_json(const std::string& text, JsonValue* out, std::string* error);
bool read_text_file(const std::string& path, std::string* out, std::string* error);
std::string json_escape(const std::string& s);      // without surrounding quotes
std::string json_quote(const std::string& s);       // "..." with escapes

}  // namespace cpulp::bench
