// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/agent.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "swarms/conversation.h"
#include "swarms/json.h"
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

TEST(AgentTest, RunsSingleToolCallLoop) {
  FakeLlm llm;
  const Json raw_blocks = Json::Array{
      Json::Object{{"type", "thinking"}, {"thinking", "Need weather."}},
      Json::Object{{"type", "tool_use"},
                   {"id", "call_1"},
                   {"name", "get_weather"},
                   {"input", Json::Object{{"city", "Tokyo"}}}},
  };
  llm.EnqueueResponse(
      "Assistant",
      CompletionResponse{
          .tool_calls = {{.id = "call_1",
                          .name = "get_weather",
                          .arguments = Json::Object{{"city", "Tokyo"}}}},
          .raw_content = raw_blocks,
          .finish_reason = "tool_calls",
      });
  llm.EnqueueResponse("Assistant",
                      CompletionResponse{.content = "Tokyo is 22C and sunny.",
                                         .finish_reason = "stop"});

  Tool get_weather{
      .name = "get_weather",
      .description = "Current weather for a city.",
      .parameters =
          Json::Object{
              {"type", "object"},
              {"properties",
               Json::Object{{"city", Json::Object{{"type", "string"}}}}},
              {"required", Json::Array{"city"}},
          },
      .handler = [](const Json& args) -> StatusOr<std::string> {
        return args["city"].AsString() + ": 22C sunny";
      },
  };
  Agent assistant({
      .agent_name = "Assistant",
      .model_name = "fake/Assistant",
      .tools = {get_weather},
  });

  StatusOr<std::string> reply = assistant.Run("What is the weather in Tokyo?");
  ASSERT_TRUE(reply.ok()) << reply.status();
  EXPECT_EQ(*reply, "Tokyo is 22C and sunny.");

  const std::vector<CompletionRequest> requests = llm.requests();
  ASSERT_EQ(requests.size(), 2u);
  ASSERT_EQ(requests[0].tools.size(), 1u);
  EXPECT_EQ(requests[0].tools[0].name, "get_weather");
  // Second request carries the assistant's preserved raw blocks and tool reply.
  ASSERT_EQ(requests[1].messages.size(), 3u);
  EXPECT_EQ(requests[1].messages[1].role, "assistant");
  EXPECT_EQ(requests[1].messages[1].raw_content, raw_blocks);
  EXPECT_EQ(requests[1].messages[2].role, "tool");
  EXPECT_EQ(requests[1].messages[2].tool_call_id, "call_1");
  EXPECT_EQ(requests[1].messages[2].content, "Tokyo: 22C sunny");
  EXPECT_FALSE(requests[1].messages[2].is_error);
}

TEST(AgentTest, RunsParallelToolCallsConcurrentlyInOrder) {
  FakeLlm llm;
  CompletionResponse parallel_calls;
  parallel_calls.finish_reason = "tool_calls";
  parallel_calls.tool_calls = {
      {.id = "call_1",
       .name = "lookup",
       .arguments = Json::Object{{"city", "Tokyo"}}},
      {.id = "call_2",
       .name = "lookup",
       .arguments = Json::Object{{"city", "Paris"}}},
  };
  llm.EnqueueResponse("Assistant", std::move(parallel_calls));
  llm.EnqueueResponse("Assistant", CompletionResponse{.content = "Got both.",
                                                      .finish_reason = "stop"});

  std::mutex mu;
  std::condition_variable cv;
  int arrived = 0;
  Tool lookup{
      .name = "lookup",
      .description = "Look up a city.",
      .handler = [&mu, &cv,
                  &arrived](const Json& args) -> StatusOr<std::string> {
        std::unique_lock<std::mutex> lock(mu);
        ++arrived;
        cv.notify_all();
        const bool concurrent = cv.wait_for(
            lock, std::chrono::seconds(5), [&arrived] { return arrived >= 2; });
        if (!concurrent) {
          return DeadlineExceededError("tools did not run concurrently");
        }
        return "weather:" + args["city"].AsString();
      },
  };
  Agent assistant({
      .agent_name = "Assistant",
      .model_name = "fake/Assistant",
      .tools = {lookup},
  });

  StatusOr<std::string> reply = assistant.Run("Compare Tokyo and Paris.");
  ASSERT_TRUE(reply.ok()) << reply.status();
  EXPECT_EQ(*reply, "Got both.");

  const std::vector<Message> second_messages = llm.requests()[1].messages;
  ASSERT_EQ(second_messages.size(), 4u);
  EXPECT_EQ(second_messages[2].tool_call_id, "call_1");
  EXPECT_EQ(second_messages[2].content, "weather:Tokyo");
  EXPECT_EQ(second_messages[3].tool_call_id, "call_2");
  EXPECT_EQ(second_messages[3].content, "weather:Paris");
}

TEST(AgentTest, ReportsToolErrorsAndUnknownToolsToTheModel) {
  FakeLlm llm;
  CompletionResponse failing_calls;
  failing_calls.finish_reason = "tool_calls";
  failing_calls.tool_calls = {
      {.id = "call_1", .name = "failing_tool", .arguments = Json::Object{}},
      {.id = "call_2", .name = "missing_tool", .arguments = Json::Object{}},
  };
  llm.EnqueueResponse("Assistant", std::move(failing_calls));
  llm.EnqueueResponse("Assistant",
                      CompletionResponse{.content = "Recovered from errors.",
                                         .finish_reason = "stop"});

  Tool failing_tool{
      .name = "failing_tool",
      .description = "Always fails.",
      .handler = [](const Json&) -> StatusOr<std::string> {
        return UnavailableError("backend offline");
      },
  };
  Agent assistant({
      .agent_name = "Assistant",
      .model_name = "fake/Assistant",
      .tools = {failing_tool},
  });

  StatusOr<std::string> reply = assistant.Run("Try both tools.");
  ASSERT_TRUE(reply.ok()) << reply.status();
  EXPECT_EQ(*reply, "Recovered from errors.");

  const std::vector<Message> second_messages = llm.requests()[1].messages;
  ASSERT_EQ(second_messages.size(), 4u);
  EXPECT_TRUE(second_messages[2].is_error);
  EXPECT_NE(second_messages[2].content.find("backend offline"),
            std::string::npos);
  EXPECT_TRUE(second_messages[3].is_error);
  EXPECT_NE(second_messages[3].content.find("missing_tool"), std::string::npos);
}

TEST(AgentTest, StopsAtMaxToolIterations) {
  FakeLlm llm;
  const CompletionResponse endless_call{
      .tool_calls = {{.id = "call_loop",
                      .name = "ping",
                      .arguments = Json::Object{}}},
      .finish_reason = "tool_calls",
  };
  llm.EnqueueResponse("Assistant", endless_call);
  llm.EnqueueResponse("Assistant", endless_call);
  llm.EnqueueResponse("Assistant", endless_call);

  int calls = 0;
  Tool ping{
      .name = "ping",
      .description = "Returns pong.",
      .handler = [&calls](const Json&) -> StatusOr<std::string> {
        ++calls;
        return std::string("pong");
      },
  };
  Agent assistant({
      .agent_name = "Assistant",
      .model_name = "fake/Assistant",
      .tools = {ping},
      .max_tool_iterations = 2,
  });

  StatusOr<std::string> reply = assistant.Run("Loop forever.");
  EXPECT_EQ(reply.status().code(), StatusCode::kResourceExhausted);
  EXPECT_EQ(calls, 2);
  EXPECT_EQ(llm.requests().size(), 3u);
}

TEST(AgentTest, ValidatesToolNames) {
  Agent empty_name({
      .agent_name = "Assistant",
      .model_name = "fake/Assistant",
      .tools = {{.name = ""}},
  });
  EXPECT_EQ(empty_name.Run("Task").status().code(),
            StatusCode::kInvalidArgument);

  Agent duplicate_name({
      .agent_name = "Assistant",
      .model_name = "fake/Assistant",
      .tools = {{.name = "dup"}, {.name = "dup"}},
  });
  EXPECT_EQ(duplicate_name.Run("Task").status().code(),
            StatusCode::kInvalidArgument);
}

}  // namespace
}  // namespace swarms
