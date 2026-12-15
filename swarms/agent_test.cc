// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/agent.h"

#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "swarms/conversation.h"
#include "swarms/llm.h"
#include "swarms/message.h"
#include "swarms/status.h"
#include "swarms/testing/fake_llm.h"

namespace swarms {
namespace {

TEST(AgentTest, RunReturnsTheModelResponse) {
  FakeLlm llm;
  Agent writer({
      .agent_name = "Writer",
      .system_prompt = "You write clearly.",
      .model_name = "fake/Writer",
  });

  StatusOr<std::string> response = writer.Run("Draft a tagline.");
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(*response, "Writer output");

  const std::vector<CompletionRequest> requests = llm.requests();
  ASSERT_EQ(requests.size(), 1u);
  EXPECT_EQ(requests[0].messages,
            (std::vector<Message>{{"system", "You write clearly."},
                                  {"user", "Draft a tagline."}}));
}

TEST(AgentTest, RemembersEarlierTasks) {
  FakeLlm llm;
  Agent writer({.agent_name = "Writer", .model_name = "fake/Writer"});
  ASSERT_TRUE(writer.Run("First task").ok());
  ASSERT_TRUE(writer.Run("Second task").ok());

  // The agent's own turns go back to the model as "assistant" messages.
  EXPECT_EQ(llm.requests().back().messages,
            (std::vector<Message>{{"user", "First task"},
                                  {"assistant", "Writer output"},
                                  {"user", "Second task"}}));
  EXPECT_EQ(writer.memory().size(), 4u);

  writer.ClearMemory();
  EXPECT_TRUE(writer.memory().empty());
}

TEST(AgentTest, ClearMemoryKeepsTheSystemPrompt) {
  FakeLlm llm;
  Agent writer({
      .agent_name = "Writer",
      .system_prompt = "Be brief.",
      .model_name = "fake/Writer",
  });
  ASSERT_TRUE(writer.Run("Task").ok());
  writer.ClearMemory();
  ASSERT_EQ(writer.memory().size(), 1u);
  EXPECT_EQ(writer.memory().messages()[0].role, "system");
}

TEST(AgentTest, EachExtraLoopRefinesTheAnswer) {
  FakeLlm llm;
  Agent writer(
      {.agent_name = "Writer", .model_name = "fake/Writer", .max_loops = 3});
  ASSERT_TRUE(writer.Run("Task").ok());

  const std::vector<CompletionRequest> requests = llm.requests();
  ASSERT_EQ(requests.size(), 3u);
  EXPECT_EQ(requests[2].messages.size(), 5u);
  EXPECT_EQ(requests[2].messages.back().role, "user");
  EXPECT_EQ(writer.memory().CountMessagesByRole("Writer"), 3);
}

TEST(AgentTest, PassesSettingsToTheModel) {
  FakeLlm llm;
  Agent writer({
      .agent_name = "Writer",
      .model_name = "fake/Writer",
      .max_tokens = 128,
      .temperature = 0.3,
      .reasoning_effort = "high",
  });
  ASSERT_TRUE(writer.Run("Task").ok());
  const CompletionRequest request = llm.requests()[0];
  EXPECT_EQ(request.max_tokens, 128);
  EXPECT_EQ(request.temperature, 0.3);
  EXPECT_EQ(request.reasoning_effort, "high");
}

TEST(AgentTest, ErrorsNameTheAgent) {
  FakeLlm llm;
  llm.FailFor("Writer");
  Agent writer({.agent_name = "Writer", .model_name = "fake/Writer"});
  StatusOr<std::string> response = writer.Run("Task");
  EXPECT_EQ(response.status().code(), StatusCode::kUnavailable);
  EXPECT_NE(response.status().message().find("agent \"Writer\""),
            std::string::npos);
}

TEST(AgentTest, ARefusalIsAnError) {
  FakeLlm llm;
  llm.RefuseFor("Writer");
  Agent writer({.agent_name = "Writer", .model_name = "fake/Writer"});
  EXPECT_EQ(writer.Run("Task").status().code(),
            StatusCode::kFailedPrecondition);
}

TEST(AgentTest, MockResponseRunsOffline) {
  Agent agent({
      .agent_name = "Offline",
      .model_name = "gpt-4o-mini",
      .mock_response = "Pretend answer.",
  });
  StatusOr<std::string> response = agent.Run("Anything");
  ASSERT_TRUE(response.ok()) << response.status();
  EXPECT_EQ(*response, "Pretend answer.");
}

}  // namespace
}  // namespace swarms
