// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// A RouteHub-style model router: one function reaches every major provider,
// and the model string alone picks which one.
//
//   swarms::StatusOr<swarms::CompletionResponse> response =
//       swarms::Completion({
//           .model = "claude-opus-5-5",
//           .messages = {{"user", "Summarize our Q3 risks in three bullets."}},
//       });
//   if (response.ok()) std::cout << response->content << "\n";
//
// Change the model string to change providers. The call and the response
// type stay the same:
//
//   .model = "gpt-4o-mini"
//   .model = "gemini/gemini-2.5-flash"
//   .model = "groq/llama-3.3-70b-versatile"
//   .model = "openrouter/anthropic/claude-sonnet-4.6"
//   .model = "ollama/llama3"
//
// Every provider except Anthropic is called through its OpenAI-compatible
// Chat Completions endpoint. Claude is called through Anthropic's native
// Messages API, and its response is translated to the same shape.
//
// There is no global configuration: keys, endpoints, retries and timeouts
// are fields of each request, falling back to the environment variables
// listed in swarms/providers.cc.

#ifndef SWARMS_LLM_H_
#define SWARMS_LLM_H_

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "swarms/json.h"
#include "swarms/message.h"
#include "swarms/status.h"

namespace swarms {

// Schema describing one tool a model may call.
struct ToolDefinition {
  std::string name;
  std::string description;
  // JSON Schema describing the arguments object (e.g. type: "object",
  // properties: {...}, required: [...]). When null, sent as an empty object
  // schema.
  Json parameters;
  // When true, requests provider-side strict schema validation.
  bool strict = false;
};

// One chat completion request. Only `model` and `messages` are required.
struct CompletionRequest {
  // A provider-prefixed model string, such as "groq/llama-3.3-70b-versatile",
  // or a well-known bare name, such as "gpt-4o" or "claude-opus-5-5".
  std::string model;
  // Roles are "system", "user", "assistant" and "tool".
  std::vector<Message> messages;
  // Tools the model may invoke. Empty disables tool calling.
  std::vector<ToolDefinition> tools;

  // Maximum tokens to generate. Unset uses the provider's default, except
  // for Anthropic, which requires a value and gets 16000.
  std::optional<int> max_tokens;
  // Sampling temperature. Unset uses the provider's default. Not sent to
  // Anthropic: current Claude models reject sampling parameters.
  std::optional<double> temperature;
  // "low", "medium", "high", ... Empty uses the provider's default. Sent as
  // `reasoning_effort` to OpenAI-compatible providers and as
  // `output_config.effort` to Anthropic.
  std::string reasoning_effort;

  // Per-request credentials and endpoint. Empty values fall back to the
  // provider's environment variables, then to its defaults.
  std::string api_key;
  std::string api_base;
  // Names the provider explicitly instead of inferring it from `model`,
  // like litellm's `custom_llm_provider`.
  std::string provider;

  // Extra "Name: value" header lines sent with the request.
  std::vector<std::string> extra_headers;
  // Members merged into the top level of the JSON request body, overriding
  // fields set above. Use it for provider options this struct does not name.
  Json extra_body;

  // Retries on rate limits (429), server errors (5xx) and connection
  // failures, with exponential backoff that honors `retry-after`.
  int num_retries = 2;
  double timeout_seconds = 600.0;
  // Prints the provider, model and timing of each attempt to stderr. Keys
  // and message content are never printed.
  bool verbose = false;

  // When set, returns this text as the response without any network call,
  // for tests and offline development.
  std::optional<std::string> mock_response;
};

// Token counts, in the same shape for every provider. `prompt_tokens`
// includes tokens read from or written to a prompt cache.
struct Usage {
  int prompt_tokens = 0;
  int completion_tokens = 0;
  int total_tokens = 0;
};

// A completed generation, normalized to OpenAI's chat-completion fields.
struct CompletionResponse {
  std::string id;
  // The model that served the request, as reported by the provider.
  std::string model;
  // The provider that served the request, such as "anthropic".
  std::string provider;
  // The generated text. May be empty when the model only requests tool calls.
  std::string content;
  // Tool calls requested by the model, in the order returned.
  std::vector<ToolCall> tool_calls;
  // Provider-native assistant content blocks (for Anthropic, the `content`
  // array including any thinking and tool_use blocks) to preserve across turns.
  Json raw_content;
  // "stop", "length", "tool_calls" or "content_filter" (the model declined).
  std::string finish_reason;
  Usage usage;
  // The provider's response body, for fields this struct does not carry.
  Json raw;
};

// Sends `request` to the provider its model string names and returns the
// normalized response. HTTP failures map to status codes the way RouteHub
// maps them to exceptions: 400 INVALID_ARGUMENT, 401 UNAUTHENTICATED,
// 403 PERMISSION_DENIED, 404 NOT_FOUND, 429 RESOURCE_EXHAUSTED,
// 503 and 529 UNAVAILABLE, other 5xx INTERNAL, timeout DEADLINE_EXCEEDED.
// A missing API key is UNAUTHENTICATED. Safe to call from many threads.
StatusOr<CompletionResponse> Completion(const CompletionRequest& request);

// Serves completions for a custom provider.
using CompletionHandler =
    std::function<StatusOr<CompletionResponse>(const CompletionRequest&)>;

// Routes model strings of the form "<name>/<model>" to `handler`, which
// receives the request with the "<name>/" prefix removed from `model`. Use
// it to plug in an in-process engine (llama.cpp, a test fake, ...) or to
// override a built-in provider. A later registration of the same name
// replaces the earlier one. Thread-safe.
void RegisterProvider(std::string_view name, CompletionHandler handler);

// Removes a provider registered with `RegisterProvider`. Thread-safe.
void UnregisterProvider(std::string_view name);

}  // namespace swarms

#endif  // SWARMS_LLM_H_
