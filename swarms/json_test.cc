// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/json.h"

#include <string>

#include "gtest/gtest.h"
#include "swarms/status.h"

namespace swarms {
namespace {

TEST(JsonTest, ParsesScalars) {
  EXPECT_TRUE(Json::Parse("null")->is_null());
  EXPECT_TRUE(Json::Parse("true")->AsBool());
  EXPECT_FALSE(Json::Parse("false")->AsBool());
  EXPECT_EQ(Json::Parse("-12")->AsInt(), -12);
  EXPECT_DOUBLE_EQ(Json::Parse("2.5e3")->AsDouble(), 2500.0);
  EXPECT_EQ(Json::Parse(R"("hi")")->AsString(), "hi");
}

TEST(JsonTest, ParsesNestedDocument) {
  StatusOr<Json> json = Json::Parse(R"(
      {"choices": [{"message": {"role": "assistant", "content": "4"}}],
       "usage": {"total_tokens": 9}})");
  ASSERT_TRUE(json.ok()) << json.status();
  EXPECT_EQ((*json)["choices"][0]["message"]["content"].AsString(), "4");
  EXPECT_EQ((*json)["usage"]["total_tokens"].AsInt(), 9);
  EXPECT_EQ((*json)["choices"].size(), 1u);
}

TEST(JsonTest, MissingValuesReadAsNull) {
  const Json json = Json::Object{{"a", 1}};
  EXPECT_TRUE(json["missing"].is_null());
  EXPECT_TRUE(json["a"]["deeper"].is_null());
  EXPECT_TRUE(json[3].is_null());
  EXPECT_EQ(json["missing"].AsString(), "");
  EXPECT_EQ(json["missing"].AsInt(), 0);
  EXPECT_FALSE(json.Contains("missing"));
  EXPECT_TRUE(json.Contains("a"));
}

TEST(JsonTest, DumpsCompactAndPretty) {
  const Json json = Json::Object{
      {"model", "gpt-4o"},
      {"max_tokens", 256},
      {"stream", false},
      {"tags", Json::Array{"a", nullptr}},
  };
  EXPECT_EQ(json.Dump(), R"({"model":"gpt-4o","max_tokens":256,"stream":false,)"
                         R"("tags":["a",null]})");
  EXPECT_EQ(Json(Json::Object{{"a", Json::Array{1}}}).Dump(2),
            "{\n  \"a\": [\n    1\n  ]\n}");
  EXPECT_EQ(Json(Json::Object{}).Dump(2), "{}");
}

TEST(JsonTest, FormatsNumbers) {
  EXPECT_EQ(Json(16000).Dump(), "16000");
  EXPECT_EQ(Json(-3).Dump(), "-3");
  EXPECT_EQ(Json(0.1).Dump(), "0.1");
  EXPECT_EQ(Json(1.5).Dump(), "1.5");
  EXPECT_EQ(Json(1e300).Dump(), "1e+300");
}

TEST(JsonTest, EscapesAndUnescapesStrings) {
  const std::string text = "quote\" backslash\\ newline\n tab\t bell\a";
  const std::string dumped = Json(text).Dump();
  EXPECT_EQ(dumped, R"("quote\" backslash\\ newline\n tab\t bell\u0007")");
  EXPECT_EQ(Json::Parse(dumped)->AsString(), text);
}

TEST(JsonTest, DecodesUnicodeEscapes) {
  EXPECT_EQ(Json::Parse(R"("é")")->AsString(), "\xC3\xA9");  // é
  EXPECT_EQ(Json::Parse(R"("🚀")")->AsString(),
            "\xF0\x9F\x9A\x80");  // U+1F680, a surrogate pair.
  EXPECT_EQ(Json::Parse(R"("\ud83d")")->AsString(), "\xEF\xBF\xBD");
  // Raw UTF-8 passes through untouched in both directions.
  EXPECT_EQ(Json::Parse("\"\xE2\x9C\x93\"")->AsString(), "\xE2\x9C\x93");
  EXPECT_EQ(Json("\xE2\x9C\x93").Dump(), "\"\xE2\x9C\x93\"");
}

TEST(JsonTest, RejectsMalformedInput) {
  for (const char* text :
       {"", "{", "[1,]", "{\"a\" 1}", "tru", "01", "1.", "-", "\"open",
        "{\"a\":1} extra", "\"bad \\x escape\"", "\"\x01\""}) {
    StatusOr<Json> json = Json::Parse(text);
    EXPECT_FALSE(json.ok()) << "accepted: " << text;
    if (!json.ok()) {
      EXPECT_EQ(json.status().code(), StatusCode::kInvalidArgument);
    }
  }
}

TEST(JsonTest, LimitsNestingDepth) {
  EXPECT_FALSE(Json::Parse(std::string(10000, '[')).ok());
  EXPECT_TRUE(Json::Parse(std::string(100, '[') + std::string(100, ']')).ok());
}

TEST(JsonTest, SetReplacesAndPushBackAppends) {
  Json json;
  json.Set("a", 1);
  json.Set("b", 2);
  json.Set("a", 3);
  EXPECT_EQ(json.Dump(), R"({"a":3,"b":2})");

  Json list;
  list.PushBack("x");
  list.PushBack(Json::Object{{"y", true}});
  EXPECT_EQ(list.Dump(), R"(["x",{"y":true}])");
}

TEST(JsonTest, RoundTripsThroughParse) {
  const Json original = Json::Object{
      {"text", "line\nbreak"},
      {"numbers", Json::Array{0, -1.25, 1e-7}},
      {"nested", Json::Object{{"ok", true}, {"none", nullptr}}},
  };
  StatusOr<Json> parsed = Json::Parse(original.Dump(2));
  ASSERT_TRUE(parsed.ok()) << parsed.status();
  EXPECT_EQ(*parsed, original);
}

}  // namespace
}  // namespace swarms
