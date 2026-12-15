// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/providers.h"

#include <stdlib.h>

#include <string>

#include "gtest/gtest.h"
#include "swarms/status.h"

namespace swarms {
namespace {

struct RouteCase {
  std::string model;
  std::string provider;
  std::string provider_model;
};

class ResolveModelTest : public testing::TestWithParam<RouteCase> {};

TEST_P(ResolveModelTest, RoutesToProvider) {
  const RouteCase& route_case = GetParam();
  StatusOr<ModelRoute> route = ResolveModel(route_case.model);
  ASSERT_TRUE(route.ok()) << route.status();
  EXPECT_EQ(route->provider->name, route_case.provider);
  EXPECT_EQ(route->model, route_case.provider_model);
}

INSTANTIATE_TEST_SUITE_P(
    ModelStrings, ResolveModelTest,
    testing::Values(
        RouteCase{"gpt-4o-mini", "openai", "gpt-4o-mini"},
        RouteCase{"o3-mini", "openai", "o3-mini"},
        RouteCase{"openai/gpt-4o", "openai", "gpt-4o"},
        RouteCase{"claude-opus-5-5", "anthropic", "claude-opus-5-5"},
        RouteCase{"anthropic/claude-haiku-5-5", "anthropic",
                  "claude-haiku-5-5"},
        RouteCase{"gemini-2.5-flash", "gemini", "gemini-2.5-flash"},
        RouteCase{"grok-4", "xai", "grok-4"},
        RouteCase{"deepseek-chat", "deepseek", "deepseek-chat"},
        RouteCase{"mistral-large-latest", "mistral", "mistral-large-latest"},
        RouteCase{"groq/llama-3.3-70b-versatile", "groq",
                  "llama-3.3-70b-versatile"},
        RouteCase{"openrouter/anthropic/claude-sonnet-4.6", "openrouter",
                  "anthropic/claude-sonnet-4.6"},
        RouteCase{"together/meta-llama/Llama-3.3-70B", "together_ai",
                  "meta-llama/Llama-3.3-70B"},
        RouteCase{"ollama/llama3", "ollama", "llama3"}));

TEST(ResolveModelTest, RejectsUnknownModels) {
  EXPECT_EQ(ResolveModel("my-model").status().code(),
            StatusCode::kInvalidArgument);
  EXPECT_EQ(ResolveModel("nowhere/my-model").status().code(),
            StatusCode::kInvalidArgument);
  EXPECT_EQ(ResolveModel("").status().code(), StatusCode::kInvalidArgument);
}

TEST(FindProviderTest, FindsAliases) {
  ASSERT_NE(FindProvider("google"), nullptr);
  EXPECT_EQ(FindProvider("google")->name, "gemini");
  EXPECT_EQ(FindProvider("vllm")->name, "hosted_vllm");
  EXPECT_EQ(FindProvider("anthropic")->wire_format, WireFormat::kAnthropic);
  EXPECT_EQ(FindProvider("groq")->wire_format, WireFormat::kOpenAi);
  EXPECT_EQ(FindProvider("nope"), nullptr);
}

TEST(ResolveBaseUrlTest, PrefersExplicitThenEnvironmentThenDefault) {
  const ProviderSpec& ollama = *FindProvider("ollama");
  unsetenv("OLLAMA_API_BASE");
  EXPECT_EQ(*ResolveBaseUrl(ollama, ""), "http://localhost:11434/v1");

  setenv("OLLAMA_API_BASE", "http://gpu-box:11434/", 1);
  EXPECT_EQ(*ResolveBaseUrl(ollama, ""), "http://gpu-box:11434/v1");
  EXPECT_EQ(*ResolveBaseUrl(ollama, "http://proxy/v1/"), "http://proxy/v1");
  unsetenv("OLLAMA_API_BASE");
}

TEST(ResolveBaseUrlTest, RequiresAnEndpointForSelfHostedServers) {
  unsetenv("HOSTED_VLLM_API_BASE");
  StatusOr<std::string> url = ResolveBaseUrl(*FindProvider("vllm"), "");
  EXPECT_EQ(url.status().code(), StatusCode::kInvalidArgument);
}

TEST(ResolveApiKeyTest, PrefersExplicitThenEnvironmentThenDefault) {
  const ProviderSpec& groq = *FindProvider("groq");
  unsetenv("GROQ_API_KEY");
  EXPECT_EQ(ResolveApiKey(groq, ""), "");
  setenv("GROQ_API_KEY", "from-env", 1);
  EXPECT_EQ(ResolveApiKey(groq, ""), "from-env");
  EXPECT_EQ(ResolveApiKey(groq, "explicit"), "explicit");
  unsetenv("GROQ_API_KEY");

  EXPECT_EQ(ResolveApiKey(*FindProvider("ollama"), ""), "ollama");
}

}  // namespace
}  // namespace swarms
