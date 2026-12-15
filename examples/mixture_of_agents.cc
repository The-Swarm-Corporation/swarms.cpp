// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// Mixture of Agents: experts refine each other's answers over two layers,
// then an aggregator writes the final answer. Experts may use different
// models; mixing providers is one string per agent.
//
//   ./mixture_of_agents_example [model]

#include "swarms/mixture_of_agents.h"

#include <iostream>
#include <string>

#include "swarms/agent.h"
#include "swarms/status.h"

int main(int argc, char** argv) {
  const std::string model = argc > 1 ? argv[1] : "claude-opus-5-5";

  swarms::Agent economist({
      .agent_name = "Economist",
      .system_prompt = "You are an urban economist. Be specific and brief.",
      .model_name = model,
  });
  swarms::Agent engineer({
      .agent_name = "Transport-Engineer",
      .system_prompt = "You are a transport engineer. Be specific and brief.",
      .model_name = model,
  });
  swarms::Agent planner({
      .agent_name = "City-Planner",
      .system_prompt = "You are a city planner. Be specific and brief.",
      .model_name = model,
  });
  swarms::Agent aggregator({
      .agent_name = "Aggregator",
      .system_prompt = swarms::kAggregatorSystemPrompt,
      .model_name = model,
  });

  swarms::MixtureOfAgents moa({
      .agents = {&economist, &engineer, &planner},
      .aggregator_agent = &aggregator,
      .layers = 2,
  });
  swarms::StatusOr<std::string> answer =
      moa.Run("Should a mid-sized city make its downtown car-free?");
  if (!answer.ok()) {
    std::cerr << answer.status() << "\n";
    return 1;
  }
  std::cout << *answer << "\n";
  return 0;
}
