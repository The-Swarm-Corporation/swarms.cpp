// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/mixture_of_agents.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "swarms/agent.h"
#include "swarms/conversation.h"
#include "swarms/multi_agent_exec.h"
#include "swarms/status.h"

namespace swarms {

MixtureOfAgents::MixtureOfAgents(MixtureOfAgentsConfig config)
    : config_(std::move(config)) {}

StatusOr<std::string> MixtureOfAgents::Run(std::string_view task) {
  if (Status status = ValidateAgents(config_.agents); !status.ok()) {
    return status;
  }
  if (config_.aggregator_agent == nullptr) {
    return InvalidArgumentError("aggregator_agent is required");
  }
  if (config_.layers < 1) {
    return InvalidArgumentError("layers must be at least 1");
  }

  conversation_.Clear();
  conversation_.Add("user", std::string(task));
  for (int layer = 0; layer < config_.layers; ++layer) {
    std::vector<StatusOr<std::string>> responses =
        RunAgentsConcurrently(config_.agents, conversation_.ToString());
    Status first_error;
    for (size_t i = 0; i < responses.size(); ++i) {
      if (responses[i].ok()) {
        conversation_.Add(config_.agents[i]->name(), *std::move(responses[i]));
      } else if (first_error.ok()) {
        first_error = responses[i].status();
      }
    }
    if (!first_error.ok()) return first_error;
  }

  Agent& aggregator = *config_.aggregator_agent;
  StatusOr<std::string> answer = aggregator.Run(conversation_.ToString());
  if (!answer.ok()) return answer.status();
  conversation_.Add(aggregator.name(), *std::move(answer));
  return FormatOutput(conversation_, config_.output_type);
}

}  // namespace swarms
