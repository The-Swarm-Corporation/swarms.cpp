// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/wire_format.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "swarms/json.h"
#include "swarms/llm.h"
#include "swarms/message.h"
#include "swarms/status.h"

namespace swarms {
namespace {

// Anthropic requires `max_tokens`; this is the default for requests that do
// not set one. It suits non-streaming calls on current Claude models.
constexpr int kAnthropicDefaultMaxTokens = 16000;

// Error bodies quoted in a status are cut to this many bytes.
constexpr size_t kMaxQuotedErrorBytes = 500;

void MergeExtraBody(const Json& extra_body, Json* body) {
  for (const auto& [key, value] : extra_body.members()) {
    body->Set(key, value);
  }
}

// Anthropic's effort levels are "low" through "max"; RouteHub also accepts
// "none" and "minimal", which map to the lowest level.
std::string AnthropicEffort(std::string_view reasoning_effort) {
  if (reasoning_effort == "none" || reasoning_effort == "minimal") {
    return "low";
  }
  return std::string(reasoning_effort);
}

std::string AnthropicFinishReason(std::string_view stop_reason) {
  if (stop_reason == "end_turn" || stop_reason == "stop_sequence" ||
      stop_reason == "pause_turn") {
    return "stop";
  }
  if (stop_reason == "max_tokens" ||
      stop_reason == "model_context_window_exceeded") {
    return "length";
  }
  if (stop_reason == "tool_use") return "tool_calls";
  if (stop_reason == "refusal") return "content_filter";
  return std::string(stop_reason);
}

}  // namespace

Json BuildOpenAiRequestBody(const CompletionRequest& request,
                            std::string_view provider, std::string_view model) {
  Json messages = Json::Array{};
  for (const Message& message : request.messages) {
    messages.PushBack(
        Json::Object{{"role", message.role}, {"content", message.content}});
  }
  Json body = Json::Object{{"model", model}, {"messages", std::move(messages)}};
  if (request.max_tokens.has_value()) {
    body.Set(provider == "openai" ? "max_completion_tokens" : "max_tokens",
             *request.max_tokens);
  }
  if (request.temperature.has_value()) {
    body.Set("temperature", *request.temperature);
  }
  if (!request.reasoning_effort.empty()) {
    body.Set("reasoning_effort", request.reasoning_effort);
  }
  MergeExtraBody(request.extra_body, &body);
  return body;
}

StatusOr<CompletionResponse> ParseOpenAiResponseBody(const Json& body) {
  const Json& choice = body["choices"][0];
  if (!choice.is_object()) {
    return UnknownError("response has no choices: " +
                        body.Dump().substr(0, kMaxQuotedErrorBytes));
  }
  CompletionResponse response;
  response.id = body["id"].AsString();
  response.model = body["model"].AsString();
  response.content = choice["message"]["content"].AsString();
  response.finish_reason = choice["finish_reason"].AsString();
  const Json& usage = body["usage"];
  response.usage.prompt_tokens = usage["prompt_tokens"].AsInt();
  response.usage.completion_tokens = usage["completion_tokens"].AsInt();
  response.usage.total_tokens =
      usage.Contains("total_tokens")
          ? usage["total_tokens"].AsInt()
          : response.usage.prompt_tokens + response.usage.completion_tokens;
  response.raw = body;
  return response;
}

Json BuildAnthropicRequestBody(const CompletionRequest& request,
                               std::string_view model) {
  std::string system;
  std::vector<Message> turns;
  for (const Message& message : request.messages) {
    if (message.role == "system") {
      if (!system.empty()) system += "\n\n";
      system += message.content;
      continue;
    }
    const std::string role = message.role == "assistant" ? "assistant" : "user";
    if (!turns.empty() && turns.back().role == role) {
      turns.back().content += "\n\n" + message.content;
    } else {
      turns.push_back({role, message.content});
    }
  }

  Json messages = Json::Array{};
  for (const Message& turn : turns) {
    messages.PushBack(
        Json::Object{{"role", turn.role}, {"content", turn.content}});
  }
  Json body = Json::Object{
      {"model", model},
      {"max_tokens", request.max_tokens.value_or(kAnthropicDefaultMaxTokens)},
  };
  if (!system.empty()) body.Set("system", system);
  body.Set("messages", std::move(messages));
  if (!request.reasoning_effort.empty()) {
    body.Set(
        "output_config",
        Json::Object{{"effort", AnthropicEffort(request.reasoning_effort)}});
  }
  if (UsesAnthropicRefusalFallback(model)) body.Set("fallbacks", "default");
  MergeExtraBody(request.extra_body, &body);
  return body;
}

StatusOr<CompletionResponse> ParseAnthropicResponseBody(const Json& body) {
  if (!body["content"].is_array()) {
    return UnknownError("response has no content: " +
                        body.Dump().substr(0, kMaxQuotedErrorBytes));
  }
  CompletionResponse response;
  response.id = body["id"].AsString();
  response.model = body["model"].AsString();
  for (const Json& block : body["content"].items()) {
    if (block["type"].AsString() == "text") {
      response.content += block["text"].AsString();
    }
  }
  response.finish_reason =
      AnthropicFinishReason(body["stop_reason"].AsString());
  const Json& usage = body["usage"];
  response.usage.prompt_tokens = usage["input_tokens"].AsInt() +
                                 usage["cache_creation_input_tokens"].AsInt() +
                                 usage["cache_read_input_tokens"].AsInt();
  response.usage.completion_tokens = usage["output_tokens"].AsInt();
  response.usage.total_tokens =
      response.usage.prompt_tokens + response.usage.completion_tokens;
  response.raw = body;
  return response;
}

bool UsesAnthropicRefusalFallback(std::string_view model) {
  return model == "claude-opus-5-5" || model == "claude-opus-5" ||
         model == "claude-sonnet-5-5" || model == "claude-fable-5-2" ||
         model == "claude-fable-5-1";
}

Status StatusFromHttpError(int http_status, std::string_view body) {
  std::string detail;
  if (StatusOr<Json> json = Json::Parse(body); json.ok()) {
    const Json& error = (*json)["error"];
    if (error["message"].is_string()) {
      detail = error["message"].AsString();
    } else if (error.is_string()) {
      detail = error.AsString();
    } else if ((*json)["message"].is_string()) {
      detail = (*json)["message"].AsString();
    }
  }
  if (detail.empty())
    detail = std::string(body.substr(0, kMaxQuotedErrorBytes));
  std::string message = "HTTP " + std::to_string(http_status);
  if (!detail.empty()) message += ": " + detail;

  switch (http_status) {
    case 400:
    case 413:
    case 422:
      return InvalidArgumentError(std::move(message));
    case 401:
      return UnauthenticatedError(std::move(message));
    case 403:
      return PermissionDeniedError(std::move(message));
    case 404:
      return NotFoundError(std::move(message));
    case 408:
      return DeadlineExceededError(std::move(message));
    case 429:
      return ResourceExhaustedError(std::move(message));
    case 502:
    case 503:
    case 504:
    case 529:  // Anthropic: overloaded.
      return UnavailableError(std::move(message));
    default:
      if (http_status >= 500) return InternalError(std::move(message));
      return UnknownError(std::move(message));
  }
}

bool IsRetryableError(const Status& status) {
  return status.code() == StatusCode::kResourceExhausted ||
         status.code() == StatusCode::kUnavailable ||
         status.code() == StatusCode::kInternal;
}

}  // namespace swarms
