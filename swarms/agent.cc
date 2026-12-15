// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/agent.h"

#include <iostream>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

#include "swarms/conversation.h"
#include "swarms/llm.h"
#include "swarms/message.h"
#include "swarms/status.h"

namespace swarms {
namespace {

// Sent before each extra loop when `max_loops` is above one.
constexpr char kContinuePrompt[] =
    "Review your previous response. Correct anything that is wrong, fill in "
    "anything that is missing, and reply with the complete improved "
    "response.";

}  // namespace

Agent::Agent(AgentConfig config)
    : config_(std::move(config)), memory_(config_.system_prompt) {}

StatusOr<std::string> Agent::Run(std::string_view task) {
  std::lock_guard<std::mutex> lock(mu_);
  memory_.Add("user", std::string(task));

  std::string response;
  const int loops = config_.max_loops < 1 ? 1 : config_.max_loops;
  for (int loop = 0; loop < loops; ++loop) {
    if (loop > 0) memory_.Add("user", kContinuePrompt);
    StatusOr<CompletionResponse> completion = Completion(BuildRequest());
    if (!completion.ok()) {
      return Status(completion.status().code(),
                    "agent \"" + config_.agent_name +
                        "\": " + completion.status().message());
    }
    if (completion->finish_reason == "content_filter") {
      return FailedPreconditionError("agent \"" + config_.agent_name +
                                     "\": the model declined the task");
    }
    response = std::move(completion->content);
    memory_.Add(config_.agent_name, response);
    if (config_.verbose) {
      std::cerr << "[" << config_.agent_name << "] loop " << loop + 1 << "/"
                << loops << ":\n"
                << response << "\n\n";
    }
  }
  return response;
}

void Agent::ClearMemory() {
  std::lock_guard<std::mutex> lock(mu_);
  memory_ = Conversation(config_.system_prompt);
}

Conversation Agent::memory() const {
  std::lock_guard<std::mutex> lock(mu_);
  return memory_;
}

CompletionRequest Agent::BuildRequest() const {
  CompletionRequest request;
  request.model = config_.model_name;
  request.max_tokens = config_.max_tokens;
  request.temperature = config_.temperature;
  request.reasoning_effort = config_.reasoning_effort;
  request.api_key = config_.api_key;
  request.api_base = config_.api_base;
  request.num_retries = config_.num_retries;
  request.timeout_seconds = config_.timeout_seconds;
  request.mock_response = config_.mock_response;

  // Memory holds the system prompt, tasks ("user") and the agent's own
  // turns, which go back to the model as "assistant" messages.
  for (const Message& message : memory_.messages()) {
    const bool own_turn = message.role == config_.agent_name;
    request.messages.push_back(
        {own_turn ? "assistant" : message.role, message.content});
  }
  return request;
}

}  // namespace swarms
