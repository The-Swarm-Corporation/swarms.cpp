// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/multi_agent_exec.h"

#include <future>
#include <string>
#include <string_view>
#include <vector>

#include "swarms/agent.h"
#include "swarms/status.h"

namespace swarms {

std::vector<StatusOr<std::string>> RunAgentsConcurrently(
    const std::vector<Agent*>& agents, std::string_view task) {
  // Every future is waited on below, so `task` outlives the threads.
  std::vector<std::future<StatusOr<std::string>>> futures;
  futures.reserve(agents.size());
  for (Agent* agent : agents) {
    futures.push_back(std::async(
        std::launch::async, [agent, task]() -> StatusOr<std::string> {
          if (agent == nullptr) return InvalidArgumentError("agent is null");
          return agent->Run(task);
        }));
  }

  std::vector<StatusOr<std::string>> results;
  results.reserve(futures.size());
  for (std::future<StatusOr<std::string>>& future : futures) {
    results.push_back(future.get());
  }
  return results;
}

Status ValidateAgents(const std::vector<Agent*>& agents) {
  if (agents.empty()) return InvalidArgumentError("no agents were given");
  for (const Agent* agent : agents) {
    if (agent == nullptr) return InvalidArgumentError("an agent is null");
  }
  return OkStatus();
}

}  // namespace swarms
