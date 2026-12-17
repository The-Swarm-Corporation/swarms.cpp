// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/agent.h"

#include <future>
#include <iostream>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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

Status ValidateTools(const std::vector<Tool>& tools) {
  std::set<std::string_view> names;
  for (const Tool& tool : tools) {
    if (tool.name.empty()) {
      return InvalidArgumentError("tool name must not be empty");
    }
    if (!names.insert(tool.name).second) {
      return InvalidArgumentError("duplicate tool name \"" + tool.name + "\"");
    }
  }
  return OkStatus();
}

Message ExecuteToolCall(const std::vector<Tool>& tools, const ToolCall& call) {
  Message result;
  result.role = "tool";
  result.tool_call_id = call.id;
  const Tool* matched = nullptr;
  for (const Tool& tool : tools) {
    if (tool.name == call.name) {
      matched = &tool;
      break;
    }
  }
  if (matched == nullptr || !matched->handler) {
    result.content = "Error: unknown tool \"" + call.name + "\"";
    result.is_error = true;
    return result;
  }
  StatusOr<std::string> output = matched->handler(call.arguments);
  if (output.ok()) {
    result.content = *std::move(output);
    return result;
  }
  result.content = "Error: " + output.status().ToString();
  result.is_error = true;
  return result;
}

std::vector<Message> ExecuteToolCalls(const std::vector<Tool>& tools,
                                      const std::vector<ToolCall>& calls) {
  if (calls.size() == 1) return {ExecuteToolCall(tools, calls[0])};
  std::vector<std::future<Message>> futures;
  futures.reserve(calls.size());
  for (const ToolCall& call : calls) {
    const std::vector<Tool>* tools_ptr = &tools;
    const ToolCall* call_ptr = &call;
    futures.push_back(std::async(std::launch::async, [tools_ptr, call_ptr]() {
      return ExecuteToolCall(*tools_ptr, *call_ptr);
    }));
  }
  std::vector<Message> results;
  results.reserve(futures.size());
  for (std::future<Message>& future : futures) {
    results.push_back(future.get());
  }
  return results;
}

}  // namespace

Agent::Agent(AgentConfig config)
    : config_(std::move(config)), memory_(config_.system_prompt) {}

StatusOr<std::string> Agent::Run(std::string_view task) {
  if (Status status = ValidateTools(config_.tools); !status.ok()) {
    return Status(status.code(),
                  "agent \"" + config_.agent_name + "\": " + status.message());
  }
  std::lock_guard<std::mutex> lock(mu_);
  memory_.Add("user", std::string(task));

  std::string response;
  const int loops = config_.max_loops < 1 ? 1 : config_.max_loops;
  const int max_tool_iterations =
      config_.max_tool_iterations < 0 ? 0 : config_.max_tool_iterations;
  for (int loop = 0; loop < loops; ++loop) {
    if (loop > 0) memory_.Add("user", kContinuePrompt);
    int tool_iterations = 0;
    while (true) {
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

      Message assistant_turn;
      assistant_turn.role = config_.agent_name;
      assistant_turn.content = completion->content;
      assistant_turn.tool_calls = completion->tool_calls;
      assistant_turn.raw_content = completion->raw_content;
      memory_.Add(std::move(assistant_turn));

      if (completion->tool_calls.empty()) {
        response = std::move(completion->content);
        if (config_.verbose) {
          std::cerr << "[" << config_.agent_name << "] loop " << loop + 1 << "/"
                    << loops << ":\n"
                    << response << "\n\n";
        }
        break;
      }

      if (tool_iterations >= max_tool_iterations) {
        return ResourceExhaustedError("agent \"" + config_.agent_name +
                                      "\": reached max_tool_iterations (" +
                                      std::to_string(max_tool_iterations) +
                                      ")");
      }
      ++tool_iterations;
      for (Message& tool_result :
           ExecuteToolCalls(config_.tools, completion->tool_calls)) {
        memory_.Add(std::move(tool_result));
      }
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
  for (const Tool& tool : config_.tools) {
    request.tools.push_back({
        .name = tool.name,
        .description = tool.description,
        .parameters = tool.parameters,
        .strict = tool.strict,
    });
  }

  // Memory holds the system prompt, tasks ("user"), tool results ("tool") and
  // the agent's own turns, which go back to the model as "assistant" messages.
  for (const Message& message : memory_.messages()) {
    Message outgoing = message;
    if (outgoing.role == config_.agent_name) outgoing.role = "assistant";
    request.messages.push_back(std::move(outgoing));
  }
  return request;
}

}  // namespace swarms
