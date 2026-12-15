// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// Helpers for running several agents, shared by the workflows.

#ifndef SWARMS_MULTI_AGENT_EXEC_H_
#define SWARMS_MULTI_AGENT_EXEC_H_

#include <string>
#include <string_view>
#include <vector>

#include "swarms/agent.h"
#include "swarms/status.h"

namespace swarms {

// Runs every agent on `task` at the same time, one thread per agent, and
// returns their results in the order of `agents`. A null agent yields an
// INVALID_ARGUMENT result in its slot.
std::vector<StatusOr<std::string>> RunAgentsConcurrently(
    const std::vector<Agent*>& agents, std::string_view task);

// Returns INVALID_ARGUMENT when `agents` is empty or holds a null pointer.
Status ValidateAgents(const std::vector<Agent*>& agents);

}  // namespace swarms

#endif  // SWARMS_MULTI_AGENT_EXEC_H_
