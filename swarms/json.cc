// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/json.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

#include "swarms/status.h"

namespace swarms {
namespace {

// Deep enough for any real API payload, shallow enough to keep a hostile
// document from overflowing the stack.
constexpr int kMaxDepth = 256;

// Shared empty values returned by the read accessors. They are leaked on
// purpose: the style guide forbids non-trivially-destructible statics.
const Json& NullJson() {
  static const Json* const kNull = new Json();
  return *kNull;
}
const std::string& EmptyString() {
  static const std::string* const kEmpty = new std::string();
  return *kEmpty;
}
const Json::Array& EmptyArray() {
  static const Json::Array* const kEmpty = new Json::Array();
  return *kEmpty;
}
const Json::Object& EmptyObject() {
  static const Json::Object* const kEmpty = new Json::Object();
  return *kEmpty;
}

void AppendUtf8(uint32_t code_point, std::string* out) {
  if (code_point < 0x80) {
    out->push_back(static_cast<char>(code_point));
  } else if (code_point < 0x800) {
    out->push_back(static_cast<char>(0xC0 | (code_point >> 6)));
    out->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else if (code_point < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | (code_point >> 12)));
    out->push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (code_point >> 18)));
    out->push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
  }
}

void AppendEscaped(std::string_view text, std::string* out) {
  out->push_back('"');
  for (char c : text) {
    switch (c) {
      case '"':
        out->append("\\\"");
        break;
      case '\\':
        out->append("\\\\");
        break;
      case '\b':
        out->append("\\b");
        break;
      case '\f':
        out->append("\\f");
        break;
      case '\n':
        out->append("\\n");
        break;
      case '\r':
        out->append("\\r");
        break;
      case '\t':
        out->append("\\t");
        break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buffer[8];
          std::snprintf(buffer, sizeof(buffer), "\\u%04x",
                        static_cast<unsigned int>(c));
          out->append(buffer);
        } else {
          out->push_back(c);
        }
    }
  }
  out->push_back('"');
}

// Formats a double with the shortest precision that round-trips, using the
// classic locale so a user's locale can never turn "1.5" into "1,5".
void AppendNumber(double value, std::string* out) {
  if (!std::isfinite(value)) {
    out->append("null");  // JSON has no NaN or infinity.
    return;
  }
  if (value == std::trunc(value) && std::fabs(value) < 1e15) {
    out->append(std::to_string(static_cast<int64_t>(value)));
    return;
  }
  for (int precision : {15, 17}) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(precision) << value;
    std::istringstream check(stream.str());
    check.imbue(std::locale::classic());
    double round_trip = 0.0;
    check >> round_trip;
    if (round_trip == value || precision == 17) {
      out->append(stream.str());
      return;
    }
  }
}

void AppendNewline(int indent, int depth, std::string* out) {
  if (indent < 0) return;
  out->push_back('\n');
  out->append(static_cast<size_t>(indent * depth), ' ');
}

void DumpTo(const Json& value, int indent, int depth, std::string* out) {
  switch (value.type()) {
    case Json::Type::kNull:
      out->append("null");
      return;
    case Json::Type::kBool:
      out->append(value.AsBool() ? "true" : "false");
      return;
    case Json::Type::kNumber:
      AppendNumber(value.AsDouble(), out);
      return;
    case Json::Type::kString:
      AppendEscaped(value.AsString(), out);
      return;
    case Json::Type::kArray: {
      if (value.items().empty()) {
        out->append("[]");
        return;
      }
      out->push_back('[');
      bool first = true;
      for (const Json& item : value.items()) {
        if (!first) out->push_back(',');
        first = false;
        AppendNewline(indent, depth + 1, out);
        DumpTo(item, indent, depth + 1, out);
      }
      AppendNewline(indent, depth, out);
      out->push_back(']');
      return;
    }
    case Json::Type::kObject: {
      if (value.members().empty()) {
        out->append("{}");
        return;
      }
      out->push_back('{');
      bool first = true;
      for (const auto& [key, member] : value.members()) {
        if (!first) out->push_back(',');
        first = false;
        AppendNewline(indent, depth + 1, out);
        AppendEscaped(key, out);
        out->append(indent < 0 ? ":" : ": ");
        DumpTo(member, indent, depth + 1, out);
      }
      AppendNewline(indent, depth, out);
      out->push_back('}');
      return;
    }
  }
}

// A recursive-descent parser for RFC 8259 JSON.
class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}

  Parser(const Parser&) = delete;
  Parser& operator=(const Parser&) = delete;

  StatusOr<Json> ParseDocument() {
    StatusOr<Json> value = ParseValue(0);
    if (!value.ok()) return value;
    SkipWhitespace();
    if (pos_ != text_.size()) return Error("unexpected trailing characters");
    return value;
  }

 private:
  Status Error(std::string_view what) const {
    return InvalidArgumentError("JSON parse error at offset " +
                                std::to_string(pos_) + ": " +
                                std::string(what));
  }

  void SkipWhitespace() {
    while (pos_ < text_.size() &&
           (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' ||
            text_[pos_] == '\r')) {
      ++pos_;
    }
  }

  bool ConsumeLiteral(std::string_view literal) {
    if (text_.substr(pos_, literal.size()) != literal) return false;
    pos_ += literal.size();
    return true;
  }

  StatusOr<Json> ParseValue(int depth) {
    if (depth > kMaxDepth) return Error("document nested too deeply");
    SkipWhitespace();
    if (pos_ >= text_.size()) return Error("unexpected end of input");
    switch (text_[pos_]) {
      case '{':
        return ParseObject(depth);
      case '[':
        return ParseArray(depth);
      case '"': {
        StatusOr<std::string> text = ParseString();
        if (!text.ok()) return text.status();
        return Json(*std::move(text));
      }
      case 't':
        if (ConsumeLiteral("true")) return Json(true);
        return Error("invalid literal");
      case 'f':
        if (ConsumeLiteral("false")) return Json(false);
        return Error("invalid literal");
      case 'n':
        if (ConsumeLiteral("null")) return Json();
        return Error("invalid literal");
      default:
        return ParseNumber();
    }
  }

  StatusOr<Json> ParseObject(int depth) {
    ++pos_;  // '{'
    Json object = Json::Object{};
    SkipWhitespace();
    if (pos_ < text_.size() && text_[pos_] == '}') {
      ++pos_;
      return object;
    }
    while (true) {
      SkipWhitespace();
      if (pos_ >= text_.size() || text_[pos_] != '"') {
        return Error("expected a string key");
      }
      StatusOr<std::string> key = ParseString();
      if (!key.ok()) return key.status();
      SkipWhitespace();
      if (pos_ >= text_.size() || text_[pos_] != ':') {
        return Error("expected ':' after object key");
      }
      ++pos_;
      StatusOr<Json> member = ParseValue(depth + 1);
      if (!member.ok()) return member;
      object.Set(*std::move(key), *std::move(member));
      SkipWhitespace();
      if (pos_ >= text_.size()) return Error("unterminated object");
      if (text_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (text_[pos_] == '}') {
        ++pos_;
        return object;
      }
      return Error("expected ',' or '}' in object");
    }
  }

  StatusOr<Json> ParseArray(int depth) {
    ++pos_;  // '['
    Json array = Json::Array{};
    SkipWhitespace();
    if (pos_ < text_.size() && text_[pos_] == ']') {
      ++pos_;
      return array;
    }
    while (true) {
      StatusOr<Json> item = ParseValue(depth + 1);
      if (!item.ok()) return item;
      array.PushBack(*std::move(item));
      SkipWhitespace();
      if (pos_ >= text_.size()) return Error("unterminated array");
      if (text_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (text_[pos_] == ']') {
        ++pos_;
        return array;
      }
      return Error("expected ',' or ']' in array");
    }
  }

  // Reads four hex digits at the current position.
  StatusOr<uint32_t> ParseHex4() {
    if (pos_ + 4 > text_.size()) return Error("truncated \\u escape");
    uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = text_[pos_++];
      value <<= 4;
      if (c >= '0' && c <= '9') {
        value |= static_cast<uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        value |= static_cast<uint32_t>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        value |= static_cast<uint32_t>(c - 'A' + 10);
      } else {
        return Error("invalid hex digit in \\u escape");
      }
    }
    return value;
  }

  StatusOr<std::string> ParseString() {
    ++pos_;  // Opening quote.
    std::string out;
    while (true) {
      if (pos_ >= text_.size()) return Error("unterminated string");
      const char c = text_[pos_++];
      if (c == '"') return out;
      if (static_cast<unsigned char>(c) < 0x20) {
        return Error("unescaped control character in string");
      }
      if (c != '\\') {
        out.push_back(c);
        continue;
      }
      if (pos_ >= text_.size()) return Error("unterminated escape");
      const char escape = text_[pos_++];
      switch (escape) {
        case '"':
        case '\\':
        case '/':
          out.push_back(escape);
          break;
        case 'b':
          out.push_back('\b');
          break;
        case 'f':
          out.push_back('\f');
          break;
        case 'n':
          out.push_back('\n');
          break;
        case 'r':
          out.push_back('\r');
          break;
        case 't':
          out.push_back('\t');
          break;
        case 'u': {
          StatusOr<uint32_t> unit = ParseHex4();
          if (!unit.ok()) return unit.status();
          uint32_t code_point = *unit;
          const bool high_surrogate =
              code_point >= 0xD800 && code_point <= 0xDBFF;
          const bool low_surrogate =
              code_point >= 0xDC00 && code_point <= 0xDFFF;
          if (high_surrogate && text_.substr(pos_, 2) == "\\u") {
            pos_ += 2;
            StatusOr<uint32_t> low = ParseHex4();
            if (!low.ok()) return low.status();
            if (*low >= 0xDC00 && *low <= 0xDFFF) {
              code_point =
                  0x10000 + ((code_point - 0xD800) << 10) + (*low - 0xDC00);
            } else {
              // Unpaired high surrogate followed by an ordinary escape.
              AppendUtf8(0xFFFD, &out);
              code_point = *low;
            }
          } else if (high_surrogate || low_surrogate) {
            code_point = 0xFFFD;  // Unpaired surrogate.
          }
          AppendUtf8(code_point, &out);
          break;
        }
        default:
          return Error("invalid escape character");
      }
    }
  }

  StatusOr<Json> ParseNumber() {
    const size_t start = pos_;
    auto consume_digits = [this] {
      const size_t digits_start = pos_;
      while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
        ++pos_;
      }
      return pos_ - digits_start;
    };
    if (pos_ < text_.size() && text_[pos_] == '-') ++pos_;
    if (pos_ < text_.size() && text_[pos_] == '0') {
      ++pos_;
    } else if (consume_digits() == 0) {
      return Error("invalid value");
    }
    bool is_integer = true;
    if (pos_ < text_.size() && text_[pos_] == '.') {
      ++pos_;
      is_integer = false;
      if (consume_digits() == 0) return Error("expected digits after '.'");
    }
    if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
      ++pos_;
      is_integer = false;
      if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
        ++pos_;
      }
      if (consume_digits() == 0) return Error("expected exponent digits");
    }
    const std::string_view literal = text_.substr(start, pos_ - start);
    if (is_integer) {
      int64_t integer = 0;
      const auto [end, error] = std::from_chars(
          literal.data(), literal.data() + literal.size(), integer);
      if (error == std::errc() && end == literal.data() + literal.size()) {
        return Json(integer);
      }
      // Too large for int64_t: fall through to floating point.
    }
    std::istringstream stream{std::string(literal)};
    stream.imbue(std::locale::classic());
    double value = 0.0;
    stream >> value;
    if (stream.fail()) return Error("number out of range");
    return Json(value);
  }

  std::string_view text_;
  size_t pos_ = 0;
};

}  // namespace

Json::Json(const char* value)
    : type_(Type::kString), string_(value == nullptr ? "" : value) {}

Json::Json(std::string value)
    : type_(Type::kString), string_(std::move(value)) {}

Json::Json(std::string_view value) : type_(Type::kString), string_(value) {}

Json::Json(Array values) : type_(Type::kArray), array_(std::move(values)) {}

Json::Json(Object members)
    : type_(Type::kObject), object_(std::move(members)) {}

StatusOr<Json> Json::Parse(std::string_view text) {
  Parser parser(text);
  return parser.ParseDocument();
}

std::string Json::Dump(int indent) const {
  std::string out;
  DumpTo(*this, indent, 0, &out);
  return out;
}

const std::string& Json::AsString() const {
  return is_string() ? string_ : EmptyString();
}

const Json::Array& Json::items() const {
  return is_array() ? array_ : EmptyArray();
}

const Json::Object& Json::members() const {
  return is_object() ? object_ : EmptyObject();
}

size_t Json::size() const {
  if (is_array()) return array_.size();
  if (is_object()) return object_.size();
  return 0;
}

bool Json::Contains(std::string_view key) const {
  if (!is_object()) return false;
  for (const auto& [name, unused] : object_) {
    if (name == key) return true;
  }
  return false;
}

const Json& Json::operator[](std::string_view key) const {
  if (!is_object()) return NullJson();
  for (const auto& [name, value] : object_) {
    if (name == key) return value;
  }
  return NullJson();
}

const Json& Json::operator[](size_t index) const {
  if (!is_array() || index >= array_.size()) return NullJson();
  return array_[index];
}

void Json::Set(std::string key, Json value) {
  if (!is_object()) *this = Json(Object{});
  for (auto& [name, member] : object_) {
    if (name == key) {
      member = std::move(value);
      return;
    }
  }
  object_.emplace_back(std::move(key), std::move(value));
}

void Json::PushBack(Json value) {
  if (!is_array()) *this = Json(Array{});
  array_.push_back(std::move(value));
}

bool operator==(const Json& a, const Json& b) {
  if (a.type_ != b.type_) return false;
  switch (a.type_) {
    case Json::Type::kNull:
      return true;
    case Json::Type::kBool:
      return a.bool_ == b.bool_;
    case Json::Type::kNumber:
      return a.number_ == b.number_;
    case Json::Type::kString:
      return a.string_ == b.string_;
    case Json::Type::kArray:
      return a.array_ == b.array_;
    case Json::Type::kObject:
      return a.object_ == b.object_;
  }
  return false;
}

}  // namespace swarms
