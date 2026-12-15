// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/providers.h"

#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

#include "swarms/status.h"

namespace swarms {
namespace {

// Provider names, endpoints and key variables match RouteHub's table.
constexpr ProviderSpec kProviders[] = {
    {.name = "openai",
     .base_url = "https://api.openai.com/v1",
     .key_envs = {"OPENAI_API_KEY"},
     .base_envs = {"OPENAI_BASE_URL", "OPENAI_API_BASE"}},
    {.name = "anthropic",
     .base_url = "https://api.anthropic.com",
     .key_envs = {"ANTHROPIC_API_KEY"},
     .base_envs = {"ANTHROPIC_BASE_URL", "ANTHROPIC_API_BASE"},
     .wire_format = WireFormat::kAnthropic},
    {.name = "gemini",
     .base_url = "https://generativelanguage.googleapis.com/v1beta/openai",
     .key_envs = {"GEMINI_API_KEY", "GOOGLE_API_KEY"},
     .base_envs = {"GEMINI_API_BASE"}},
    {.name = "groq",
     .base_url = "https://api.groq.com/openai/v1",
     .key_envs = {"GROQ_API_KEY"},
     .base_envs = {"GROQ_API_BASE"}},
    {.name = "xai",
     .base_url = "https://api.x.ai/v1",
     .key_envs = {"XAI_API_KEY"},
     .base_envs = {"XAI_API_BASE"}},
    {.name = "deepseek",
     .base_url = "https://api.deepseek.com/v1",
     .key_envs = {"DEEPSEEK_API_KEY"},
     .base_envs = {"DEEPSEEK_API_BASE"}},
    {.name = "openrouter",
     .base_url = "https://openrouter.ai/api/v1",
     .key_envs = {"OPENROUTER_API_KEY", "OR_API_KEY"},
     .base_envs = {"OPENROUTER_API_BASE"}},
    {.name = "together_ai",
     .base_url = "https://api.together.xyz/v1",
     .key_envs = {"TOGETHERAI_API_KEY", "TOGETHER_API_KEY"},
     .base_envs = {"TOGETHERAI_API_BASE"}},
    {.name = "mistral",
     .base_url = "https://api.mistral.ai/v1",
     .key_envs = {"MISTRAL_API_KEY"},
     .base_envs = {"MISTRAL_API_BASE"}},
    {.name = "cohere",
     .base_url = "https://api.cohere.ai/compatibility/v1",
     .key_envs = {"COHERE_API_KEY", "CO_API_KEY"}},
    {.name = "fireworks_ai",
     .base_url = "https://api.fireworks.ai/inference/v1",
     .key_envs = {"FIREWORKS_API_KEY", "FIREWORKS_AI_API_KEY"},
     .base_envs = {"FIREWORKS_API_BASE"}},
    {.name = "perplexity",
     .base_url = "https://api.perplexity.ai",
     .key_envs = {"PERPLEXITYAI_API_KEY", "PERPLEXITY_API_KEY"}},
    {.name = "cerebras",
     .base_url = "https://api.cerebras.ai/v1",
     .key_envs = {"CEREBRAS_API_KEY"}},
    {.name = "deepinfra",
     .base_url = "https://api.deepinfra.com/v1/openai",
     .key_envs = {"DEEPINFRA_API_KEY"}},
    {.name = "nvidia_nim",
     .base_url = "https://integrate.api.nvidia.com/v1",
     .key_envs = {"NVIDIA_NIM_API_KEY"},
     .base_envs = {"NVIDIA_NIM_API_BASE"}},
    {.name = "huggingface",
     .base_url = "https://router.huggingface.co/v1",
     .key_envs = {"HF_TOKEN", "HUGGINGFACE_API_KEY"}},
    {.name = "ollama",
     .base_url = "http://localhost:11434/v1",
     .base_envs = {"OLLAMA_API_BASE"},
     .default_key = "ollama",
     .base_suffix = "/v1"},
    {.name = "lm_studio",
     .base_url = "http://localhost:1234/v1",
     .key_envs = {"LM_STUDIO_API_KEY"},
     .base_envs = {"LM_STUDIO_API_BASE"},
     .default_key = "lm-studio"},
    {.name = "hosted_vllm",
     .key_envs = {"HOSTED_VLLM_API_KEY"},
     .base_envs = {"HOSTED_VLLM_API_BASE"},
     .default_key = "EMPTY"},
    {.name = "openai_like",
     .key_envs = {"OPENAI_LIKE_API_KEY"},
     .base_envs = {"OPENAI_LIKE_API_BASE"},
     .default_key = "EMPTY"},
};

struct Alias {
  std::string_view alias;
  std::string_view provider;
};

// Other spellings litellm accepts for the same endpoints.
constexpr Alias kAliases[] = {
    {"together", "together_ai"},
    {"fireworks", "fireworks_ai"},
    {"nvidia", "nvidia_nim"},
    {"google", "gemini"},
    {"x-ai", "xai"},
    {"vllm", "hosted_vllm"},
    {"ollama_chat", "ollama"},
    {"custom_openai", "openai_like"},
    {"cohere_chat", "cohere"},
};

struct BareNameRule {
  std::string_view prefix;
  std::string_view provider;
};

// Model-name prefixes that identify a provider without an explicit prefix.
constexpr BareNameRule kBareNameRules[] = {
    {"gpt-", "openai"},        {"o1", "openai"},
    {"o3", "openai"},          {"o4", "openai"},
    {"chatgpt-", "openai"},    {"claude-", "anthropic"},
    {"gemini-", "gemini"},     {"gemma-", "gemini"},
    {"grok-", "xai"},          {"deepseek-", "deepseek"},
    {"mistral-", "mistral"},   {"codestral", "mistral"},
    {"magistral-", "mistral"}, {"ministral-", "mistral"},
    {"pixtral-", "mistral"},   {"devstral-", "mistral"},
    {"command-", "cohere"},
};

// Returns the value of environment variable `name`, or "" when unset.
std::string_view GetEnv(std::string_view name) {
  if (name.empty()) return {};
  const char* value = std::getenv(std::string(name).c_str());
  return value == nullptr ? std::string_view() : std::string_view(value);
}

std::string StripTrailingSlashes(std::string_view url) {
  while (!url.empty() && url.back() == '/') url.remove_suffix(1);
  return std::string(url);
}

}  // namespace

const ProviderSpec* FindProvider(std::string_view name) {
  for (const Alias& alias : kAliases) {
    if (alias.alias == name) {
      name = alias.provider;
      break;
    }
  }
  for (const ProviderSpec& provider : kProviders) {
    if (provider.name == name) return &provider;
  }
  return nullptr;
}

StatusOr<ModelRoute> ResolveModel(std::string_view model) {
  if (model.empty()) return InvalidArgumentError("model must not be empty");
  const size_t slash = model.find('/');
  if (slash != std::string_view::npos) {
    const ProviderSpec* provider = FindProvider(model.substr(0, slash));
    if (provider != nullptr) {
      return ModelRoute{provider, std::string(model.substr(slash + 1))};
    }
  }
  for (const BareNameRule& rule : kBareNameRules) {
    if (model.starts_with(rule.prefix)) {
      return ModelRoute{FindProvider(rule.provider), std::string(model)};
    }
  }
  return InvalidArgumentError(
      "cannot tell which provider serves \"" + std::string(model) +
      "\"; prefix it with one, as in \"openai/" + std::string(model) +
      "\", or set api_base for an OpenAI-compatible server");
}

StatusOr<std::string> ResolveBaseUrl(const ProviderSpec& provider,
                                     std::string_view api_base) {
  if (!api_base.empty()) return StripTrailingSlashes(api_base);
  for (std::string_view variable : provider.base_envs) {
    const std::string_view value = GetEnv(variable);
    if (value.empty()) continue;
    std::string url = StripTrailingSlashes(value);
    if (!provider.base_suffix.empty() && !url.ends_with(provider.base_suffix)) {
      url += provider.base_suffix;
    }
    return url;
  }
  if (!provider.base_url.empty()) return std::string(provider.base_url);
  std::string message = "provider \"" + std::string(provider.name) +
                        "\" has no default endpoint; set api_base";
  if (!provider.base_envs[0].empty()) {
    message += " or " + std::string(provider.base_envs[0]);
  }
  return InvalidArgumentError(std::move(message));
}

std::string ResolveApiKey(const ProviderSpec& provider,
                          std::string_view api_key) {
  if (!api_key.empty()) return std::string(api_key);
  for (std::string_view variable : provider.key_envs) {
    const std::string_view value = GetEnv(variable);
    if (!value.empty()) return std::string(value);
  }
  return std::string(provider.default_key);
}

}  // namespace swarms
