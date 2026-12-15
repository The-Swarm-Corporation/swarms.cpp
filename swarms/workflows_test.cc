// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// Tests for SequentialWorkflow, ConcurrentWorkflow and MixtureOfAgents.

#include <string>
#include <vector>

#include "gtest/gtest.h"
#include "swarms/agent.h"
#include "swarms/concurrent_workflow.h"
#include "swarms/conversation.h"
#include "swarms/llm.h"
#include "swarms/message.h"
#include "swarms/mixture_of_agents.h"
#include "swarms/sequential_workflow.h"
#include "swarms/status.h"
#include "swarms/testing/fake_llm.h"

namespace swarms {
namespace {

int CountOccurrences(const std::string& text, const std::string& part) {
  int count = 0;
  for (size_t pos = text.find(part); pos != std::string::npos;
       pos = text.find(part, pos + part.size())) {
    ++count;
  }
  return count;
}

// The text an agent's model received for its latest task.
std::string LastTaskSeenBy(const FakeLlm& llm, const std::string& id) {
  return llm.RequestsFor(id).back().messages.back().content;
}

class WorkflowTest : public ::testing::Test {
 protected:
  FakeLlm llm_;
  Agent a_{{.agent_name = "A", .model_name = "fake/A"}};
  Agent b_{{.agent_name = "B", .model_name = "fake/B"}};
  Agent c_{{.agent_name = "C", .model_name = "fake/C"}};
};

using SequentialWorkflowTest = WorkflowTest;

TEST_F(SequentialWorkflowTest, PassesTheHistoryDownTheChain) {
  SequentialWorkflow workflow({.agents = {&a_, &b_}});
  StatusOr<std::string> result = workflow.Run("Write a poem.");
  ASSERT_TRUE(result.ok()) << result.status();
  EXPECT_EQ(*result, "B output");

  EXPECT_EQ(LastTaskSeenBy(llm_, "A"), "user: Write a poem.");
  EXPECT_EQ(LastTaskSeenBy(llm_, "B"), "user: Write a poem.\n\nA: A output");
  EXPECT_EQ(
      workflow.conversation().messages(),
      (std::vector<Message>{
          {"user", "Write a poem."}, {"A", "A output"}, {"B", "B output"}}));
}

TEST_F(SequentialWorkflowTest, RepeatsTheChainForEachLoop) {
  SequentialWorkflow workflow(
      {.agents = {&a_, &b_}, .max_loops = 2, .output_type = OutputType::kAll});
  StatusOr<std::string> result = workflow.Run("Task");
  ASSERT_TRUE(result.ok()) << result.status();
  EXPECT_EQ(workflow.conversation().size(), 5u);
  EXPECT_EQ(*result, workflow.conversation().ToString());
}

TEST_F(SequentialWorkflowTest, StopsAtTheFirstFailure) {
  llm_.FailFor("A");
  SequentialWorkflow workflow({.agents = {&a_, &b_}});
  EXPECT_EQ(workflow.Run("Task").status().code(), StatusCode::kUnavailable);
  EXPECT_TRUE(llm_.RequestsFor("B").empty());
}

TEST_F(SequentialWorkflowTest, ValidatesItsConfig) {
  EXPECT_EQ(SequentialWorkflow({}).Run("Task").status().code(),
            StatusCode::kInvalidArgument);
  EXPECT_EQ(SequentialWorkflow({.agents = {&a_, nullptr}})
                .Run("Task")
                .status()
                .code(),
            StatusCode::kInvalidArgument);
  EXPECT_EQ(SequentialWorkflow({.agents = {&a_}, .max_loops = 0})
                .Run("Task")
                .status()
                .code(),
            StatusCode::kInvalidArgument);
}

TEST_F(SequentialWorkflowTest, EachRunStartsAFreshConversation) {
  SequentialWorkflow workflow({.agents = {&a_}});
  ASSERT_TRUE(workflow.Run("One").ok());
  ASSERT_TRUE(workflow.Run("Two").ok());
  EXPECT_EQ(workflow.conversation().size(), 2u);
}

using ConcurrentWorkflowTest = WorkflowTest;

TEST_F(ConcurrentWorkflowTest, RunsEveryAgentAtOnce) {
  llm_.RequireConcurrency(3);
  ConcurrentWorkflow workflow({.agents = {&a_, &b_, &c_}});
  StatusOr<std::string> result = workflow.Run("Assess the market.");
  ASSERT_TRUE(result.ok()) << result.status();

  // Every agent got the raw task, and results keep the agents' order.
  for (const std::string id : {"A", "B", "C"}) {
    EXPECT_EQ(LastTaskSeenBy(llm_, id), "Assess the market.");
  }
  EXPECT_EQ(workflow.conversation().messages(),
            (std::vector<Message>{{"user", "Assess the market."},
                                  {"A", "A output"},
                                  {"B", "B output"},
                                  {"C", "C output"}}));
  EXPECT_EQ(*result, workflow.conversation().ToString());
}

TEST_F(ConcurrentWorkflowTest, KeepsOtherResultsWhenOneAgentFails) {
  llm_.FailFor("B");
  ConcurrentWorkflow workflow({.agents = {&a_, &b_, &c_}});
  StatusOr<std::string> result = workflow.Run("Task");
  EXPECT_EQ(result.status().code(), StatusCode::kUnavailable);
  EXPECT_EQ(workflow.conversation().size(), 3u);
  EXPECT_EQ(workflow.conversation().CountMessagesByRole("B"), 0);
}

using MixtureOfAgentsTest = WorkflowTest;

TEST_F(MixtureOfAgentsTest, RefinesInLayersThenAggregates) {
  MixtureOfAgents moa({
      .agents = {&a_, &b_},
      .aggregator_agent = &c_,
      .layers = 2,
  });
  StatusOr<std::string> result = moa.Run("Should cities ban cars?");
  ASSERT_TRUE(result.ok()) << result.status();
  EXPECT_EQ(*result, "C output");

  // 1 task + 2 layers x 2 experts + 1 aggregate.
  EXPECT_EQ(moa.conversation().size(), 6u);
  EXPECT_EQ(llm_.RequestsFor("A").size(), 2u);
  EXPECT_EQ(llm_.RequestsFor("C").size(), 1u);

  // The second layer sees the first layer's answers.
  const std::string second_layer_task = LastTaskSeenBy(llm_, "A");
  EXPECT_EQ(CountOccurrences(second_layer_task, "A: A output"), 1);
  EXPECT_EQ(CountOccurrences(second_layer_task, "B: B output"), 1);

  // The aggregator sees the task and both layers.
  const std::string aggregator_task = LastTaskSeenBy(llm_, "C");
  EXPECT_EQ(CountOccurrences(aggregator_task, "user: Should cities ban cars?"),
            1);
  EXPECT_EQ(CountOccurrences(aggregator_task, "A: A output"), 2);
  EXPECT_EQ(CountOccurrences(aggregator_task, "B: B output"), 2);
}

TEST_F(MixtureOfAgentsTest, RunsExpertsConcurrently) {
  // Both experts must be in flight together. The rendezvous counts every
  // request, so the aggregator that follows passes straight through.
  llm_.RequireConcurrency(2);
  MixtureOfAgents moa(
      {.agents = {&a_, &b_}, .aggregator_agent = &c_, .layers = 1});
  StatusOr<std::string> result = moa.Run("Task");
  ASSERT_TRUE(result.ok()) << result.status();
  EXPECT_EQ(*result, "C output");
}

TEST_F(MixtureOfAgentsTest, RequiresAnAggregator) {
  MixtureOfAgents moa({.agents = {&a_, &b_}});
  EXPECT_EQ(moa.Run("Task").status().code(), StatusCode::kInvalidArgument);
}

TEST_F(MixtureOfAgentsTest, StopsAfterAFailedLayer) {
  llm_.FailFor("A");
  MixtureOfAgents moa({.agents = {&a_, &b_}, .aggregator_agent = &c_});
  EXPECT_EQ(moa.Run("Task").status().code(), StatusCode::kUnavailable);
  EXPECT_EQ(llm_.RequestsFor("B").size(), 1u);
  EXPECT_TRUE(llm_.RequestsFor("C").empty());
}

}  // namespace
}  // namespace swarms
