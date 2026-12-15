// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// A single agent with a system prompt and memory across tasks.
//
//   ./agent_example [model]

#include "swarms/agent.h"

#include <iostream>
#include <string>

#include "swarms/status.h"

int main(int argc, char** argv) {
  const std::string model = argc > 1 ? argv[1] : "claude-opus-5-5";

  swarms::Agent analyst({
      .agent_name = "Financial-Analyst",
      .system_prompt =
          "You are a financial analyst. Answer in plain language, with "
          "numbers where they help, in under 150 words.",
      .model_name = model,
  });

  for (const char* task :
       {"What drives a company's free cash flow?",
        "Which of those drivers is hardest to forecast, and why?"}) {
    swarms::StatusOr<std::string> answer = analyst.Run(task);
    if (!answer.ok()) {
      std::cerr << answer.status() << "\n";
      return 1;
    }
    std::cout << "> " << task << "\n\n" << *answer << "\n\n";
  }
  return 0;
}
