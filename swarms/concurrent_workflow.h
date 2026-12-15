// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#ifndef SWARMS_CONCURRENT_WORKFLOW_H_
#define SWARMS_CONCURRENT_WORKFLOW_H_

#include <string>
#include <string_view>
#include <vector>

#include "swarms/agent.h"
#include "swarms/conversation.h"
#include "swarms/status.h"

namespace swarms {

struct ConcurrentWorkflowConfig {
  std::string name = "ConcurrentWorkflow";
  std::string description;
  // The agents to run in parallel. Not owned: each must outlive the
  // workflow.
  std::vector<Agent*> agents;
  OutputType output_type = OutputType::kAll;
};

// Gives the same task to every agent at once and collects their responses,
// for independent perspectives on one problem.
//
//   swarms::ConcurrentWorkflow workflow(
//       {.agents = {&market_analyst, &risk_analyst, &tech_analyst}});
//   swarms::StatusOr<std::string> report = workflow.Run("Assess NVIDIA.");
//
// Responses are added to `conversation()` in the order of `agents`, however
// the threads finish. Copyable and movable. Thread-compatible.
class ConcurrentWorkflow {
 public:
  explicit ConcurrentWorkflow(ConcurrentWorkflowConfig config);

  ConcurrentWorkflow(const ConcurrentWorkflow&) = default;
  ConcurrentWorkflow& operator=(const ConcurrentWorkflow&) = default;
  ConcurrentWorkflow(ConcurrentWorkflow&&) = default;
  ConcurrentWorkflow& operator=(ConcurrentWorkflow&&) = default;

  // Runs every agent on `task` and returns the result in the configured
  // output type. If any agent fails, the others' responses are still added
  // to `conversation()` and the first failure is returned.
  StatusOr<std::string> Run(std::string_view task);

  // The conversation of the latest run.
  const Conversation& conversation() const { return conversation_; }
  const ConcurrentWorkflowConfig& config() const { return config_; }

 private:
  ConcurrentWorkflowConfig config_;
  Conversation conversation_;
};

}  // namespace swarms

#endif  // SWARMS_CONCURRENT_WORKFLOW_H_
