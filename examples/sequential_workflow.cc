// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// An assembly line: research, then write, then edit. Each agent sees the
// task and every earlier agent's output.
//
//   ./sequential_workflow_example [model]

#include "swarms/sequential_workflow.h"

#include <iostream>
#include <string>

#include "swarms/agent.h"
#include "swarms/status.h"

int main(int argc, char** argv) {
  const std::string model = argc > 1 ? argv[1] : "claude-opus-5-5";

  swarms::Agent researcher({
      .agent_name = "Researcher",
      .system_prompt = "List the five most important facts about the topic, "
                       "one line each.",
      .model_name = model,
  });
  swarms::Agent writer({
      .agent_name = "Writer",
      .system_prompt = "Turn the researcher's facts into a 120-word blog "
                       "introduction.",
      .model_name = model,
  });
  swarms::Agent editor({
      .agent_name = "Editor",
      .system_prompt = "Tighten the writer's draft. Reply with the final "
                       "text only.",
      .model_name = model,
  });

  swarms::SequentialWorkflow workflow({
      .agents = {&researcher, &writer, &editor},
  });
  swarms::StatusOr<std::string> article =
      workflow.Run("The RISC-V instruction set architecture");
  if (!article.ok()) {
    std::cerr << article.status() << "\n";
    return 1;
  }
  std::cout << *article << "\n";
  return 0;
}
