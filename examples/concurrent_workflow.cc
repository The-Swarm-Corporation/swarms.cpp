// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// Three analysts look at the same question at the same time.
//
//   ./concurrent_workflow_example [model]

#include "swarms/concurrent_workflow.h"

#include <iostream>
#include <string>

#include "swarms/agent.h"
#include "swarms/message.h"
#include "swarms/status.h"

int main(int argc, char** argv) {
  const std::string model = argc > 1 ? argv[1] : "claude-opus-5-5";

  swarms::Agent market({
      .agent_name = "Market-Analyst",
      .system_prompt = "Assess market size, growth and competition. "
                       "Five bullets at most.",
      .model_name = model,
  });
  swarms::Agent risk({
      .agent_name = "Risk-Analyst",
      .system_prompt = "Assess regulatory, technical and execution risk. "
                       "Five bullets at most.",
      .model_name = model,
  });
  swarms::Agent finance({
      .agent_name = "Financial-Analyst",
      .system_prompt = "Assess unit economics and capital needs. "
                       "Five bullets at most.",
      .model_name = model,
  });

  swarms::ConcurrentWorkflow workflow({
      .agents = {&market, &risk, &finance},
  });
  swarms::StatusOr<std::string> report =
      workflow.Run("Should a startup build home batteries for apartments?");
  if (!report.ok()) {
    std::cerr << report.status() << "\n";
    return 1;
  }

  // The conversation keeps each analyst's answer under its name.
  for (const swarms::Message& message : workflow.conversation().messages()) {
    std::cout << "## " << message.role << "\n\n" << message.content << "\n\n";
  }
  return 0;
}
