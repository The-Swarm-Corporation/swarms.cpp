// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/concurrent_workflow.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "swarms/conversation.h"
#include "swarms/multi_agent_exec.h"
#include "swarms/status.h"

namespace swarms {

ConcurrentWorkflow::ConcurrentWorkflow(ConcurrentWorkflowConfig config)
    : config_(std::move(config)) {}

StatusOr<std::string> ConcurrentWorkflow::Run(std::string_view task) {
  if (Status status = ValidateAgents(config_.agents); !status.ok()) {
    return status;
  }

  conversation_.Clear();
  conversation_.Add("user", std::string(task));
  std::vector<StatusOr<std::string>> responses =
      RunAgentsConcurrently(config_.agents, task);

  Status first_error;
  for (size_t i = 0; i < responses.size(); ++i) {
    if (responses[i].ok()) {
      conversation_.Add(config_.agents[i]->name(), *std::move(responses[i]));
    } else if (first_error.ok()) {
      first_error = responses[i].status();
    }
  }
  if (!first_error.ok()) return first_error;
  return FormatOutput(conversation_, config_.output_type);
}

}  // namespace swarms
