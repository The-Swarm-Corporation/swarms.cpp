// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/llm.h"

#include <stdlib.h>

#include <string>

#include "gtest/gtest.h"
#include "swarms/status.h"

namespace swarms {
namespace {

TEST(CompletionTest, MockResponseSkipsTheNetwork) {
  StatusOr<CompletionResponse> response = Completion({
      .model = "groq/llama-3.3-70b-versatile",
      .messages = {{"user", "Hi"}},
      .mock_response = "Approved.",
  });
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(response->content, "Approved.");
  EXPECT_EQ(response->provider, "groq");
  EXPECT_EQ(response->model, "llama-3.3-70b-versatile");
  EXPECT_EQ(response->finish_reason, "stop");
}

TEST(CompletionTest, RejectsModelsWithoutAProvider) {
  StatusOr<CompletionResponse> response =
      Completion({.model = "mystery-model", .messages = {{"user", "Hi"}}});
  EXPECT_EQ(response.status().code(), StatusCode::kInvalidArgument);
}

TEST(CompletionTest, RejectsEmptyMessages) {
  StatusOr<CompletionResponse> response = Completion({.model = "gpt-4o"});
  EXPECT_EQ(response.status().code(), StatusCode::kInvalidArgument);
}

TEST(CompletionTest, RejectsUnknownExplicitProvider) {
  StatusOr<CompletionResponse> response = Completion({
      .model = "gpt-4o",
      .messages = {{"user", "Hi"}},
      .provider = "nowhere",
  });
  EXPECT_EQ(response.status().code(), StatusCode::kInvalidArgument);
}

TEST(CompletionTest, MissingKeyIsUnauthenticated) {
  unsetenv("GROQ_API_KEY");
  StatusOr<CompletionResponse> response = Completion({
      .model = "groq/llama-3.3-70b-versatile",
      .messages = {{"user", "Hi"}},
  });
  EXPECT_EQ(response.status().code(), StatusCode::kUnauthenticated);
  EXPECT_NE(response.status().message().find("GROQ_API_KEY"),
            std::string::npos);
}

TEST(CompletionTest, UnreachableServerIsUnavailable) {
  // Port 9 (discard) on localhost is closed on any test machine.
  StatusOr<CompletionResponse> response = Completion({
      .model = "local-model",
      .messages = {{"user", "Hi"}},
      .api_base = "http://127.0.0.1:9/v1",
      .num_retries = 0,
      .timeout_seconds = 5,
  });
  EXPECT_EQ(response.status().code(), StatusCode::kUnavailable);
  EXPECT_NE(response.status().message().find("openai_like/local-model"),
            std::string::npos);
}

class CustomProviderTest : public testing::Test {
 protected:
  void SetUp() override {
    RegisterProvider(
        "echo",
        [this](
            const CompletionRequest& request) -> StatusOr<CompletionResponse> {
          last_model_ = request.model;
          CompletionResponse response;
          response.content = "echo: " + request.messages.back().content;
          response.finish_reason = "stop";
          return response;
        });
  }
  void TearDown() override { UnregisterProvider("echo"); }

  std::string last_model_;
};

TEST_F(CustomProviderTest, RoutesPrefixedModelsToTheHandler) {
  StatusOr<CompletionResponse> response =
      Completion({.model = "echo/tiny", .messages = {{"user", "ping"}}});
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(response->content, "echo: ping");
  EXPECT_EQ(last_model_, "tiny");
}

TEST_F(CustomProviderTest, RoutesExplicitProviderToTheHandler) {
  StatusOr<CompletionResponse> response = Completion({
      .model = "gpt-4o",
      .messages = {{"user", "pong"}},
      .provider = "echo",
  });
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(response->content, "echo: pong");
  EXPECT_EQ(last_model_, "gpt-4o");
}

TEST_F(CustomProviderTest, UnregisteredProviderIsGone) {
  UnregisterProvider("echo");
  StatusOr<CompletionResponse> response =
      Completion({.model = "echo/tiny", .messages = {{"user", "ping"}}});
  EXPECT_EQ(response.status().code(), StatusCode::kInvalidArgument);
}

}  // namespace
}  // namespace swarms
