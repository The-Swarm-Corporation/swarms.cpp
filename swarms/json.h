// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// A small JSON value type, used to build provider requests and read their
// responses. It keeps swarms.cpp free of third-party dependencies apart from
// libcurl.
//
//   swarms::Json body = swarms::Json::Object{
//       {"model", "gpt-4o-mini"},
//       {"max_tokens", 256},
//   };
//   body.Set("stream", false);
//   std::string wire = body.Dump();
//
//   swarms::StatusOr<swarms::Json> parsed = swarms::Json::Parse(wire);
//   if (parsed.ok()) {
//     std::string model = (*parsed)["model"].AsString();
//   }
//
// Reading never fails: indexing a missing key or a value of the wrong type
// yields a null `Json`, and the `As*()` accessors return a zero value. Check
// `type()` or `Contains()` when absence matters.

#ifndef SWARMS_JSON_H_
#define SWARMS_JSON_H_

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "swarms/status.h"

namespace swarms {

// A JSON value: null, boolean, number, string, array or object. Objects keep
// their members in insertion order. Copyable and movable.
//
// The constructors are implicit so that nested values read like JSON
// literals; a C++ string, number or bool and the matching JSON value are
// interchangeable.
class Json {
 public:
  enum class Type { kNull, kBool, kNumber, kString, kArray, kObject };

  using Array = std::vector<Json>;
  using Object = std::vector<std::pair<std::string, Json>>;

  Json() = default;
  Json(std::nullptr_t) {}                                 // NOLINT
  Json(bool value) : type_(Type::kBool), bool_(value) {}  // NOLINT
  template <typename T>
    requires(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
  Json(T value)  // NOLINT(runtime/explicit)
      : type_(Type::kNumber), number_(static_cast<double>(value)) {}
  Json(const char* value);       // NOLINT(runtime/explicit)
  Json(std::string value);       // NOLINT(runtime/explicit)
  Json(std::string_view value);  // NOLINT(runtime/explicit)
  Json(Array values);            // NOLINT(runtime/explicit)
  Json(Object members);          // NOLINT(runtime/explicit)

  Json(const Json&) = default;
  Json& operator=(const Json&) = default;
  Json(Json&&) = default;
  Json& operator=(Json&&) = default;

  // Parses `text` as a single JSON document.
  static StatusOr<Json> Parse(std::string_view text);

  // Serializes the value. A negative `indent` produces compact output; a
  // non-negative one pretty-prints with that many spaces per level.
  std::string Dump(int indent = -1) const;

  Type type() const { return type_; }
  bool is_null() const { return type_ == Type::kNull; }
  bool is_bool() const { return type_ == Type::kBool; }
  bool is_number() const { return type_ == Type::kNumber; }
  bool is_string() const { return type_ == Type::kString; }
  bool is_array() const { return type_ == Type::kArray; }
  bool is_object() const { return type_ == Type::kObject; }

  // Typed reads. Each returns a zero value when the type does not match.
  bool AsBool() const { return is_bool() && bool_; }
  double AsDouble() const { return is_number() ? number_ : 0.0; }
  int AsInt() const { return is_number() ? static_cast<int>(number_) : 0; }
  const std::string& AsString() const;
  const Array& items() const;     // Array elements; empty otherwise.
  const Object& members() const;  // Object members; empty otherwise.

  // Number of array elements or object members; zero for scalars.
  size_t size() const;

  // Object lookup. `operator[]` returns a null value when `key` is missing.
  bool Contains(std::string_view key) const;
  const Json& operator[](std::string_view key) const;

  // Array lookup. Returns a null value when `index` is out of range.
  const Json& operator[](size_t index) const;

  // Sets `key` to `value`, replacing an existing member. A null value turns
  // into an empty object first; other non-object values are replaced.
  void Set(std::string key, Json value);

  // Appends `value`. A null value turns into an empty array first; other
  // non-array values are replaced.
  void PushBack(Json value);

  friend bool operator==(const Json& a, const Json& b);

 private:
  Type type_ = Type::kNull;
  bool bool_ = false;
  double number_ = 0.0;
  std::string string_;
  Array array_;
  Object object_;
};

}  // namespace swarms

#endif  // SWARMS_JSON_H_
