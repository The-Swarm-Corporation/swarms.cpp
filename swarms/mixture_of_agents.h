// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#ifndef SWARMS_MIXTURE_OF_AGENTS_H_
#define SWARMS_MIXTURE_OF_AGENTS_H_

#include <string>
#include <string_view>
#include <vector>

#include "swarms/agent.h"
#include "swarms/conversation.h"
#include "swarms/status.h"

namespace swarms {

// A system prompt for the aggregator agent of a `MixtureOfAgents`.
inline constexpr char kAggregatorSystemPrompt[] =
    "You have been given a task and responses to it from several expert "
    "agents, possibly over several rounds. Synthesize them into a single, "
    "high-quality answer to the task. Evaluate the responses critically: "
    "some may be biased, incomplete or wrong. Do not simply repeat them; "
    "keep what is correct, resolve disagreements, fill gaps, and give a "
    "well-structured, accurate and complete reply.";

struct MixtureOfAgentsConfig {
  std::string name = "MixtureOfAgents";
  std::string description;
  // The expert agents that answer in every layer. Not owned: each must
  // outlive the workflow.
  std::vector<Agent*> agents;
  // Synthesizes the final answer from every layer. Not owned. Give it
  // `kAggregatorSystemPrompt` or a prompt of your own.
  Agent* aggregator_agent = nullptr;
  // Rounds of expert answers before aggregation. In each round, every
  // expert sees the task and all earlier answers.
  int layers = 3;
  OutputType output_type = OutputType::kFinal;
};

// The Mixture-of-Agents architecture (Wang et al., 2024): layers of experts
// that refine each other's answers, then an aggregator that writes the final
// one.
//
//   swarms::Agent aggregator({
//       .agent_name = "Aggregator",
//       .system_prompt = swarms::kAggregatorSystemPrompt,
//   });
//   swarms::MixtureOfAgents moa({
//       .agents = {&economist, &engineer, &historian},
//       .aggregator_agent = &aggregator,
//       .layers = 2,
//   });
//   swarms::StatusOr<std::string> answer = moa.Run("Should cities ban cars?");
//
// Copyable and movable. Thread-compatible.
class MixtureOfAgents {
 public:
  explicit MixtureOfAgents(MixtureOfAgentsConfig config);

  MixtureOfAgents(const MixtureOfAgents&) = default;
  MixtureOfAgents& operator=(const MixtureOfAgents&) = default;
  MixtureOfAgents(MixtureOfAgents&&) = default;
  MixtureOfAgents& operator=(MixtureOfAgents&&) = default;

  // Runs every layer and the aggregator on `task`, and returns the result
  // in the configured output type. Stops after the first layer in which an
  // agent fails.
  StatusOr<std::string> Run(std::string_view task);

  // The conversation of the latest run.
  const Conversation& conversation() const { return conversation_; }
  const MixtureOfAgentsConfig& config() const { return config_; }

 private:
  MixtureOfAgentsConfig config_;
  Conversation conversation_;
};

}  // namespace swarms

#endif  // SWARMS_MIXTURE_OF_AGENTS_H_
