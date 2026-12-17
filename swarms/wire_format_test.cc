// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/wire_format.h"

#include <utility>

#include "gtest/gtest.h"
#include "swarms/json.h"
#include "swarms/llm.h"
#include "swarms/message.h"
#include "swarms/status.h"

namespace swarms {
namespace {

CompletionRequest MakeRequest() {
  return {
      .model = "ignored",
      .messages = {{"system", "Be brief."},
                   {"user", "Hi"},
                   {"assistant", "Hello!"},
                   {"user", "What is 2 + 2?"}},
  };
}

TEST(OpenAiWireFormatTest, BuildsChatCompletionsBody) {
  CompletionRequest request = MakeRequest();
  request.max_tokens = 64;
  request.temperature = 0.2;
  request.reasoning_effort = "low";

  const Json body = BuildOpenAiRequestBody(request, "groq", "llama-3.3");
  EXPECT_EQ(body["model"].AsString(), "llama-3.3");
  ASSERT_EQ(body["messages"].size(), 4u);
  EXPECT_EQ(body["messages"][0]["role"].AsString(), "system");
  EXPECT_EQ(body["messages"][3]["content"].AsString(), "What is 2 + 2?");
  EXPECT_EQ(body["max_tokens"].AsInt(), 64);
  EXPECT_FALSE(body.Contains("max_completion_tokens"));
  EXPECT_DOUBLE_EQ(body["temperature"].AsDouble(), 0.2);
  EXPECT_EQ(body["reasoning_effort"].AsString(), "low");
}

TEST(OpenAiWireFormatTest, OpenAiUsesMaxCompletionTokens) {
  CompletionRequest request = MakeRequest();
  request.max_tokens = 64;
  const Json body = BuildOpenAiRequestBody(request, "openai", "gpt-4o");
  EXPECT_EQ(body["max_completion_tokens"].AsInt(), 64);
  EXPECT_FALSE(body.Contains("max_tokens"));
}

TEST(OpenAiWireFormatTest, OmitsUnsetOptions) {
  const Json body = BuildOpenAiRequestBody(MakeRequest(), "openai", "gpt-4o");
  EXPECT_FALSE(body.Contains("max_completion_tokens"));
  EXPECT_FALSE(body.Contains("temperature"));
  EXPECT_FALSE(body.Contains("reasoning_effort"));
}

TEST(OpenAiWireFormatTest, ExtraBodyOverridesFields) {
  CompletionRequest request = MakeRequest();
  request.extra_body = Json::Object{{"seed", 7}, {"model", "override"}};
  const Json body = BuildOpenAiRequestBody(request, "openai", "gpt-4o");
  EXPECT_EQ(body["seed"].AsInt(), 7);
  EXPECT_EQ(body["model"].AsString(), "override");
}

TEST(OpenAiWireFormatTest, ParsesResponse) {
  const Json body = *Json::Parse(R"({
      "id": "chatcmpl-1", "model": "gpt-4o",
      "choices": [{"index": 0, "finish_reason": "stop",
                   "message": {"role": "assistant", "content": "4"}}],
      "usage": {"prompt_tokens": 20, "completion_tokens": 1,
                "total_tokens": 21}})");
  StatusOr<CompletionResponse> response = ParseOpenAiResponseBody(body);
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(response->id, "chatcmpl-1");
  EXPECT_EQ(response->content, "4");
  EXPECT_EQ(response->finish_reason, "stop");
  EXPECT_EQ(response->usage.prompt_tokens, 20);
  EXPECT_EQ(response->usage.completion_tokens, 1);
  EXPECT_EQ(response->usage.total_tokens, 21);
}

TEST(OpenAiWireFormatTest, RejectsResponseWithoutChoices) {
  const Json body = *Json::Parse(R"({"choices": []})");
  EXPECT_FALSE(ParseOpenAiResponseBody(body).ok());
}

TEST(OpenAiWireFormatTest, SerializesToolsAndToolHistory) {
  CompletionRequest request;
  request.model = "gpt-4o";
  request.tools = {{
      .name = "get_weather",
      .description = "Current weather for a city.",
      .parameters =
          Json::Object{
              {"type", "object"},
              {"properties",
               Json::Object{{"city", Json::Object{{"type", "string"}}}}},
              {"required", Json::Array{"city"}},
          },
      .strict = true,
  }};
  Message assistant_turn;
  assistant_turn.role = "assistant";
  assistant_turn.tool_calls = {
      {.id = "call_1",
       .name = "get_weather",
       .arguments = Json::Object{{"city", "Tokyo"}}},
      {.id = "call_2",
       .name = "get_weather",
       .arguments = Json::Object{{"city", "Paris"}}},
  };
  request.messages = {
      {"user", "Weather in Tokyo and Paris?"},
      std::move(assistant_turn),
      {.role = "tool", .content = "22C sunny", .tool_call_id = "call_1"},
      {.role = "tool",
       .content = "Error: service unavailable",
       .tool_call_id = "call_2",
       .is_error = true},
  };

  const Json body = BuildOpenAiRequestBody(request, "openai", "gpt-4o");
  ASSERT_EQ(body["tools"].size(), 1u);
  EXPECT_EQ(body["tools"][0]["type"].AsString(), "function");
  EXPECT_EQ(body["tools"][0]["function"]["name"].AsString(), "get_weather");
  EXPECT_TRUE(body["tools"][0]["function"]["strict"].AsBool());
  EXPECT_FALSE(body.Contains("tool_choice"));

  ASSERT_EQ(body["messages"].size(), 4u);
  const Json& assistant_msg = body["messages"][1];
  EXPECT_EQ(assistant_msg["role"].AsString(), "assistant");
  EXPECT_TRUE(assistant_msg["content"].is_null());
  ASSERT_EQ(assistant_msg["tool_calls"].size(), 2u);
  EXPECT_EQ(assistant_msg["tool_calls"][0]["id"].AsString(), "call_1");
  EXPECT_EQ(
      *Json::Parse(
          assistant_msg["tool_calls"][0]["function"]["arguments"].AsString()),
      Json(Json::Object{{"city", "Tokyo"}}));
  EXPECT_EQ(body["messages"][2]["role"].AsString(), "tool");
  EXPECT_EQ(body["messages"][2]["tool_call_id"].AsString(), "call_1");
  EXPECT_EQ(body["messages"][2]["content"].AsString(), "22C sunny");
  EXPECT_EQ(body["messages"][3]["tool_call_id"].AsString(), "call_2");
}

TEST(OpenAiWireFormatTest, ParsesSingleAndParallelToolCalls) {
  const Json body = *Json::Parse(R"({
      "id": "chatcmpl-tools", "model": "gpt-4o",
      "choices": [{"index": 0, "finish_reason": "tool_calls",
                   "message": {
                     "role": "assistant", "content": null,
                     "tool_calls": [
                       {"id": "call_1", "type": "function",
                        "function": {
                          "name": "get_weather",
                          "arguments": "{\"city\":\"New \\\"York\\\"\"}"
                        }},
                       {"id": "call_2", "type": "function",
                        "function": {"name": "get_weather",
                                     "arguments": "{\"city\":\"Tokyo\"}"}}
                     ]}}],
      "usage": {"prompt_tokens": 12, "completion_tokens": 8,
                "total_tokens": 20}})");
  StatusOr<CompletionResponse> response = ParseOpenAiResponseBody(body);
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(response->finish_reason, "tool_calls");
  ASSERT_EQ(response->tool_calls.size(), 2u);
  EXPECT_EQ(response->tool_calls[0].id, "call_1");
  EXPECT_EQ(response->tool_calls[0].name, "get_weather");
  EXPECT_EQ(response->tool_calls[0].arguments["city"].AsString(),
            "New \"York\"");
  EXPECT_EQ(response->tool_calls[1].id, "call_2");
  EXPECT_EQ(response->tool_calls[1].arguments["city"].AsString(), "Tokyo");
}

TEST(OpenAiWireFormatTest, RejectsMalformedToolArguments) {
  const Json body = *Json::Parse(R"({
      "id": "chatcmpl-bad", "model": "gpt-4o",
      "choices": [{"index": 0, "finish_reason": "tool_calls",
                   "message": {
                     "role": "assistant", "content": null,
                     "tool_calls": [
                       {"id": "call_1", "type": "function",
                        "function": {"name": "get_weather",
                                     "arguments": "{not json"}}
                     ]}}]})");
  EXPECT_FALSE(ParseOpenAiResponseBody(body).ok());
}

TEST(AnthropicWireFormatTest, BuildsMessagesBody) {
  CompletionRequest request = MakeRequest();
  request.messages.insert(request.messages.begin() + 1,
                          {"system", "Use metric units."});
  request.messages.push_back({"Researcher", "Consider base 10."});
  request.temperature = 0.7;

  const Json body = BuildAnthropicRequestBody(request, "claude-haiku-5-5");
  EXPECT_EQ(body["model"].AsString(), "claude-haiku-5-5");
  EXPECT_EQ(body["max_tokens"].AsInt(), 16000);
  EXPECT_EQ(body["system"].AsString(), "Be brief.\n\nUse metric units.");
  EXPECT_FALSE(body.Contains("temperature"));
  EXPECT_FALSE(body.Contains("output_config"));
  EXPECT_FALSE(body.Contains("fallbacks"));

  // The trailing "Researcher" turn joins the user turn before it.
  const Json& messages = body["messages"];
  ASSERT_EQ(messages.size(), 3u);
  EXPECT_EQ(messages[0]["role"].AsString(), "user");
  EXPECT_EQ(messages[1]["role"].AsString(), "assistant");
  EXPECT_EQ(messages[2]["role"].AsString(), "user");
  EXPECT_EQ(messages[2]["content"].AsString(),
            "What is 2 + 2?\n\nConsider base 10.");
}

TEST(AnthropicWireFormatTest, MapsEffortAndMaxTokens) {
  CompletionRequest request = MakeRequest();
  request.max_tokens = 1024;
  request.reasoning_effort = "minimal";
  const Json body = BuildAnthropicRequestBody(request, "claude-haiku-5-5");
  EXPECT_EQ(body["max_tokens"].AsInt(), 1024);
  EXPECT_EQ(body["output_config"]["effort"].AsString(), "low");
}

TEST(AnthropicWireFormatTest, EnablesRefusalFallbacksWhereSupported) {
  const Json body = BuildAnthropicRequestBody(MakeRequest(), "claude-opus-5-5");
  EXPECT_EQ(body["fallbacks"].AsString(), "default");
  EXPECT_TRUE(UsesAnthropicRefusalFallback("claude-sonnet-5-5"));
  EXPECT_FALSE(UsesAnthropicRefusalFallback("claude-haiku-5-5"));
}

TEST(AnthropicWireFormatTest, ParsesResponse) {
  const Json body = *Json::Parse(R"({
      "id": "msg_1", "type": "message", "model": "claude-opus-5-5",
      "content": [{"type": "thinking", "thinking": ""},
                  {"type": "text", "text": "2 + 2 "},
                  {"type": "text", "text": "= 4"}],
      "stop_reason": "end_turn",
      "usage": {"input_tokens": 10, "cache_read_input_tokens": 5,
                "cache_creation_input_tokens": 1, "output_tokens": 7}})");
  StatusOr<CompletionResponse> response = ParseAnthropicResponseBody(body);
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(response->id, "msg_1");
  EXPECT_EQ(response->content, "2 + 2 = 4");
  EXPECT_EQ(response->finish_reason, "stop");
  EXPECT_EQ(response->usage.prompt_tokens, 16);
  EXPECT_EQ(response->usage.completion_tokens, 7);
  EXPECT_EQ(response->usage.total_tokens, 23);
}

TEST(AnthropicWireFormatTest, MapsStopReasons) {
  for (const auto& [stop_reason, finish_reason] :
       {std::pair{"max_tokens", "length"}, std::pair{"tool_use", "tool_calls"},
        std::pair{"refusal", "content_filter"}}) {
    Json body =
        Json::Object{{"content", Json::Array{}}, {"stop_reason", stop_reason}};
    EXPECT_EQ(ParseAnthropicResponseBody(body)->finish_reason, finish_reason);
  }
}

TEST(AnthropicWireFormatTest, ParsesToolUseAndPreservesThinkingBlocks) {
  const Json body = *Json::Parse(R"({
      "id": "msg_tools", "type": "message", "model": "claude-opus-5-5",
      "content": [
        {"type": "thinking", "thinking": "Check both cities.",
         "signature": "sig-123"},
        {"type": "text", "text": "Checking weather..."},
        {"type": "tool_use", "id": "toolu_1", "name": "get_weather",
         "input": {"city": "Tokyo"}},
        {"type": "tool_use", "id": "toolu_2", "name": "get_weather",
         "input": {"city": "Paris"}}
      ],
      "stop_reason": "tool_use",
      "usage": {"input_tokens": 20, "output_tokens": 15}})");
  StatusOr<CompletionResponse> response = ParseAnthropicResponseBody(body);
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(response->content, "Checking weather...");
  EXPECT_EQ(response->finish_reason, "tool_calls");
  ASSERT_EQ(response->tool_calls.size(), 2u);
  EXPECT_EQ(response->tool_calls[0].id, "toolu_1");
  EXPECT_EQ(response->tool_calls[0].name, "get_weather");
  EXPECT_EQ(response->tool_calls[0].arguments["city"].AsString(), "Tokyo");
  EXPECT_EQ(response->tool_calls[1].id, "toolu_2");
  EXPECT_EQ(response->tool_calls[1].arguments["city"].AsString(), "Paris");
  EXPECT_EQ(response->raw_content, body["content"]);
}

TEST(AnthropicWireFormatTest, SerializesToolsRawBlocksAndGroupedToolResults) {
  const Json raw_blocks = Json::Array{
      Json::Object{{"type", "thinking"},
                   {"thinking", "Check both cities."},
                   {"signature", "sig-123"}},
      Json::Object{{"type", "tool_use"},
                   {"id", "toolu_1"},
                   {"name", "get_weather"},
                   {"input", Json::Object{{"city", "Tokyo"}}}},
      Json::Object{{"type", "tool_use"},
                   {"id", "toolu_2"},
                   {"name", "get_weather"},
                   {"input", Json::Object{{"city", "Paris"}}}},
  };
  CompletionRequest request;
  request.model = "claude-opus-5-5";
  request.tools = {{
      .name = "get_weather",
      .description = "Current weather for a city.",
      .parameters =
          Json::Object{
              {"type", "object"},
              {"properties",
               Json::Object{{"city", Json::Object{{"type", "string"}}}}},
              {"required", Json::Array{"city"}},
          },
      .strict = true,
  }};
  Message assistant_turn;
  assistant_turn.role = "assistant";
  assistant_turn.tool_calls = {
      {.id = "toolu_1",
       .name = "get_weather",
       .arguments = Json::Object{{"city", "Tokyo"}}},
      {.id = "toolu_2",
       .name = "get_weather",
       .arguments = Json::Object{{"city", "Paris"}}},
  };
  assistant_turn.raw_content = raw_blocks;
  request.messages = {
      {"user", "Weather in Tokyo and Paris?"},
      std::move(assistant_turn),
      {.role = "tool", .content = "22C sunny", .tool_call_id = "toolu_1"},
      {.role = "tool",
       .content = "Error: NOT_FOUND: unknown city",
       .tool_call_id = "toolu_2",
       .is_error = true},
  };

  const Json body = BuildAnthropicRequestBody(request, "claude-opus-5-5");
  ASSERT_EQ(body["tools"].size(), 1u);
  EXPECT_EQ(body["tools"][0]["name"].AsString(), "get_weather");
  EXPECT_EQ(body["tools"][0]["input_schema"]["type"].AsString(), "object");
  EXPECT_TRUE(body["tools"][0]["strict"].AsBool());
  EXPECT_FALSE(body.Contains("tool_choice"));

  // Assistant turn preserves raw blocks verbatim, and both tool results are
  // grouped into a single user message.
  ASSERT_EQ(body["messages"].size(), 3u);
  EXPECT_EQ(body["messages"][1]["role"].AsString(), "assistant");
  EXPECT_EQ(body["messages"][1]["content"], raw_blocks);

  const Json& result_turn = body["messages"][2];
  EXPECT_EQ(result_turn["role"].AsString(), "user");
  ASSERT_EQ(result_turn["content"].size(), 2u);
  EXPECT_EQ(result_turn["content"][0]["type"].AsString(), "tool_result");
  EXPECT_EQ(result_turn["content"][0]["tool_use_id"].AsString(), "toolu_1");
  EXPECT_EQ(result_turn["content"][0]["content"].AsString(), "22C sunny");
  EXPECT_FALSE(result_turn["content"][0].Contains("is_error"));
  EXPECT_EQ(result_turn["content"][1]["type"].AsString(), "tool_result");
  EXPECT_EQ(result_turn["content"][1]["tool_use_id"].AsString(), "toolu_2");
  EXPECT_TRUE(result_turn["content"][1]["is_error"].AsBool());
}

TEST(StatusFromHttpErrorTest, MapsCodesAndExtractsMessages) {
  const Status unauthenticated = StatusFromHttpError(
      401, R"({"type": "error", "error": {"type": "authentication_error",
                                          "message": "invalid x-api-key"}})");
  EXPECT_EQ(unauthenticated.code(), StatusCode::kUnauthenticated);
  EXPECT_EQ(unauthenticated.message(), "HTTP 401: invalid x-api-key");

  EXPECT_EQ(StatusFromHttpError(400, "").code(), StatusCode::kInvalidArgument);
  EXPECT_EQ(StatusFromHttpError(403, "").code(), StatusCode::kPermissionDenied);
  EXPECT_EQ(StatusFromHttpError(404, "").code(), StatusCode::kNotFound);
  EXPECT_EQ(StatusFromHttpError(429, "").code(),
            StatusCode::kResourceExhausted);
  EXPECT_EQ(StatusFromHttpError(500, "").code(), StatusCode::kInternal);
  EXPECT_EQ(StatusFromHttpError(529, "").code(), StatusCode::kUnavailable);
  EXPECT_EQ(StatusFromHttpError(502, "Bad Gateway").message(),
            "HTTP 502: Bad Gateway");
}

TEST(IsRetryableErrorTest, RetriesOnlyTransientFailures) {
  EXPECT_TRUE(IsRetryableError(ResourceExhaustedError("")));
  EXPECT_TRUE(IsRetryableError(UnavailableError("")));
  EXPECT_TRUE(IsRetryableError(InternalError("")));
  EXPECT_FALSE(IsRetryableError(InvalidArgumentError("")));
  EXPECT_FALSE(IsRetryableError(UnauthenticatedError("")));
  EXPECT_FALSE(IsRetryableError(DeadlineExceededError("")));
}

}  // namespace
}  // namespace swarms
