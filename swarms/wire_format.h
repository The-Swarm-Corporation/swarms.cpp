// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// Translation between `CompletionRequest`/`CompletionResponse` and the two
// HTTP dialects the router speaks. Pure functions with no I/O, so they are
// tested without a network.

#ifndef SWARMS_WIRE_FORMAT_H_
#define SWARMS_WIRE_FORMAT_H_

#include <string_view>

#include "swarms/json.h"
#include "swarms/llm.h"
#include "swarms/status.h"

namespace swarms {

// Builds an OpenAI Chat Completions request body. `provider` decides how the
// token limit is spelled: OpenAI itself takes `max_completion_tokens`, every
// compatible server takes `max_tokens`. Includes tool schemas and serializes
// assistant tool calls and "tool" result messages when present.
Json BuildOpenAiRequestBody(const CompletionRequest& request,
                            std::string_view provider, std::string_view model);

// Reads an OpenAI Chat Completions response body, including any `tool_calls`.
StatusOr<CompletionResponse> ParseOpenAiResponseBody(const Json& body);

// Builds an Anthropic Messages request body. System messages move to the
// top-level `system` field, consecutive messages from the same role are
// joined, tool results for an assistant turn are grouped into one "user"
// message of `tool_result` blocks, and assistant `raw_content` blocks are
// preserved unchanged.
Json BuildAnthropicRequestBody(const CompletionRequest& request,
                               std::string_view model);

// Reads an Anthropic Messages response body. Text blocks are joined into
// `content`, `tool_use` blocks populate `tool_calls`, `raw_content` keeps the
// raw content blocks, and `stop_reason` maps to an OpenAI-style
// `finish_reason`.
StatusOr<CompletionResponse> ParseAnthropicResponseBody(const Json& body);

// True for Claude models that accept server-side refusal fallbacks, which
// the router enables for them so a declined request is retried on a
// fallback model instead of failing.
bool UsesAnthropicRefusalFallback(std::string_view model);

// Maps an HTTP error status and its body to a `Status`, extracting the
// provider's error message when the body carries one.
Status StatusFromHttpError(int http_status, std::string_view body);

// True for failures worth retrying: rate limits, server errors and
// connection failures.
bool IsRetryableError(const Status& status);

}  // namespace swarms

#endif  // SWARMS_WIRE_FORMAT_H_
