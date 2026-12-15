// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// The provider table and model-string routing behind `swarms::Completion`.
//
// A model string names its provider with a prefix, the same way RouteHub and
// litellm spell them:
//
//   "groq/llama-3.3-70b-versatile"   -> provider "groq"
//   "openrouter/anthropic/claude-x"  -> provider "openrouter"
//   "ollama/llama3"                  -> provider "ollama"
//
// Well-known bare names need no prefix: "gpt-*", "o1*", "o3*", "o4*" go to
// OpenAI, "claude-*" to Anthropic, "gemini-*" to Gemini, "grok-*" to xAI,
// "deepseek-*" to DeepSeek, "mistral-*" to Mistral and "command-*" to Cohere.

#ifndef SWARMS_PROVIDERS_H_
#define SWARMS_PROVIDERS_H_

#include <array>
#include <string>
#include <string_view>

#include "swarms/status.h"

namespace swarms {

// The HTTP dialect a provider speaks.
enum class WireFormat {
  kOpenAi,     // POST {base}/chat/completions
  kAnthropic,  // POST {base}/v1/messages
};

// How to reach one provider. Instances live in a constant table.
struct ProviderSpec {
  std::string_view name;
  // Default API base URL. Empty when the user must supply one.
  std::string_view base_url;
  // Environment variables holding the API key, in priority order.
  std::array<std::string_view, 3> key_envs;
  // Environment variables overriding the base URL, in priority order.
  std::array<std::string_view, 2> base_envs;
  WireFormat wire_format = WireFormat::kOpenAi;
  // Key sent when none is configured, for local servers that ignore it.
  std::string_view default_key;
  // Path appended to a base URL from `base_envs` when it is missing.
  std::string_view base_suffix;
};

// The provider and provider-side model id a model string resolves to.
struct ModelRoute {
  const ProviderSpec* provider = nullptr;
  std::string model;
};

// Returns the provider named `name` or one of its aliases ("together",
// "google", "vllm", ...), or nullptr when there is none.
const ProviderSpec* FindProvider(std::string_view name);

// Resolves `model` to a provider and model id. Returns INVALID_ARGUMENT when
// the model has no known provider prefix and no recognizable bare name.
StatusOr<ModelRoute> ResolveModel(std::string_view model);

// Returns the base URL to call: `api_base` when set, else the first set
// variable of `provider.base_envs`, else the provider default, without a
// trailing slash. Returns INVALID_ARGUMENT when none is available.
StatusOr<std::string> ResolveBaseUrl(const ProviderSpec& provider,
                                     std::string_view api_base);

// Returns the API key to send: `api_key` when set, else the first set
// variable of `provider.key_envs`, else `provider.default_key`. Returns an
// empty string when no key is available.
std::string ResolveApiKey(const ProviderSpec& provider,
                          std::string_view api_key);

}  // namespace swarms

#endif  // SWARMS_PROVIDERS_H_
