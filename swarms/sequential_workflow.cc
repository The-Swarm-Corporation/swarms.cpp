// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/sequential_workflow.h"

#include <string>
#include <string_view>
#include <utility>

#include "swarms/agent.h"
#include "swarms/conversation.h"
#include "swarms/multi_agent_exec.h"
#include "swarms/status.h"

namespace swarms {

SequentialWorkflow::SequentialWorkflow(SequentialWorkflowConfig config)
    : config_(std::move(config)) {}

StatusOr<std::string> SequentialWorkflow::Run(std::string_view task) {
  if (Status status = ValidateAgents(config_.agents); !status.ok()) {
    return status;
  }
  if (config_.max_loops < 1) {
    return InvalidArgumentError("max_loops must be at least 1");
  }

  conversation_.Clear();
  conversation_.Add("user", std::string(task));
  for (int loop = 0; loop < config_.max_loops; ++loop) {
    for (Agent* agent : config_.agents) {
      StatusOr<std::string> response = agent->Run(conversation_.ToString());
      if (!response.ok()) return response.status();
      conversation_.Add(agent->name(), *std::move(response));
    }
  }
  return FormatOutput(conversation_, config_.output_type);
}

}  // namespace swarms
