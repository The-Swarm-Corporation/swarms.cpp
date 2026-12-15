// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#ifndef SWARMS_SEQUENTIAL_WORKFLOW_H_
#define SWARMS_SEQUENTIAL_WORKFLOW_H_

#include <string>
#include <string_view>
#include <vector>

#include "swarms/agent.h"
#include "swarms/conversation.h"
#include "swarms/status.h"

namespace swarms {

struct SequentialWorkflowConfig {
  std::string name = "SequentialWorkflow";
  std::string description;
  // The agents, in the order they run. Not owned: each must outlive the
  // workflow.
  std::vector<Agent*> agents;
  // Passes through the whole chain of agents.
  int max_loops = 1;
  OutputType output_type = OutputType::kFinal;
};

// Runs agents one after another, like an assembly line. Each agent receives
// the conversation so far (the task plus every earlier agent's output) and
// adds its own response to it.
//
//   swarms::SequentialWorkflow workflow({.agents = {&researcher, &writer}});
//   swarms::StatusOr<std::string> article = workflow.Run("RISC-V");
//
// Copyable and movable. Thread-compatible.
class SequentialWorkflow {
 public:
  explicit SequentialWorkflow(SequentialWorkflowConfig config);

  SequentialWorkflow(const SequentialWorkflow&) = default;
  SequentialWorkflow& operator=(const SequentialWorkflow&) = default;
  SequentialWorkflow(SequentialWorkflow&&) = default;
  SequentialWorkflow& operator=(SequentialWorkflow&&) = default;

  // Runs the chain on `task` and returns the result in the configured
  // output type. Stops at the first agent that fails.
  StatusOr<std::string> Run(std::string_view task);

  // The conversation of the latest run.
  const Conversation& conversation() const { return conversation_; }
  const SequentialWorkflowConfig& config() const { return config_; }

 private:
  SequentialWorkflowConfig config_;
  Conversation conversation_;
};

}  // namespace swarms

#endif  // SWARMS_SEQUENTIAL_WORKFLOW_H_
