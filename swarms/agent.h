// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#ifndef SWARMS_AGENT_H_
#define SWARMS_AGENT_H_

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "swarms/conversation.h"
#include "swarms/json.h"
#include "swarms/llm.h"
#include "swarms/status.h"

namespace swarms {

// A function an `Agent` can invoke when the model requests it.
//
//   swarms::Tool get_weather{
//       .name = "get_weather",
//       .description = "Current weather for a city.",
//       .parameters = swarms::Json::Object{
//           {"type", "object"},
//           {"properties", swarms::Json::Object{
//               {"city", swarms::Json::Object{{"type", "string"}}}}},
//           {"required", swarms::Json::Array{"city"}},
//       },
//       .handler = [](const swarms::Json& args)
//           -> swarms::StatusOr<std::string> {
//         return LookUpWeather(args["city"].AsString());
//       },
//   };
struct Tool {
  std::string name;
  std::string description;
  // JSON Schema describing the arguments object passed to `handler`.
  Json parameters;
  // Runs the tool with parsed JSON arguments. Returning a non-OK status sends
  // an error tool result back to the model so it can recover rather than
  // aborting `Agent::Run`. Must be thread-safe when the model calls multiple
  // tools in one turn.
  std::function<StatusOr<std::string>(const Json&)> handler;
  // When true, requests provider-side strict schema validation.
  bool strict = false;
};

// Settings for an `Agent`. Designated initializers must list fields in the
// order they are declared here.
struct AgentConfig {
  // Identifies the agent in conversations and workflow results.
  std::string agent_name = "swarms-agent";
  std::string agent_description;
  std::string system_prompt;
  // Any model string `Completion` accepts. Changing this one line moves the
  // agent to another provider: "gpt-4o-mini", "gemini/gemini-2.5-flash",
  // "groq/llama-3.3-70b-versatile", "ollama/llama3", ...
  std::string model_name = "claude-opus-5-5";
  // Model calls per `Run`. Each extra loop asks the model to review and
  // improve its previous answer.
  int max_loops = 1;
  // Tools the agent may call during `Run`.
  std::vector<Tool> tools;
  // Maximum tool-call round trips per loop before failing with
  // RESOURCE_EXHAUSTED.
  int max_tool_iterations = 10;

  // Passed through to `CompletionRequest`; see swarms/llm.h.
  std::optional<int> max_tokens;
  std::optional<double> temperature;
  std::string reasoning_effort;
  std::string api_key;
  std::string api_base;
  int num_retries = 2;
  double timeout_seconds = 600.0;
  std::optional<std::string> mock_response;

  // Prints each response to stderr.
  bool verbose = false;
};

// An LLM-backed worker with a system prompt and a short-term memory.
//
//   swarms::Agent analyst({
//       .agent_name = "Financial-Analyst",
//       .system_prompt = "You are a careful financial analyst.",
//       .model_name = "claude-opus-5-5",
//   });
//   swarms::StatusOr<std::string> answer =
//       analyst.Run("What drives a company's free cash flow?");
//
// Memory persists across calls to `Run`: each task and response is added
// to the agent's conversation and sent with the next request, so a later
// task can refer to an earlier one. `ClearMemory()` starts over.
//
// Not copyable or movable: workflows refer to agents by pointer. Thread-safe:
// concurrent calls to `Run` on one agent take turns.
class Agent {
 public:
  explicit Agent(AgentConfig config);

  Agent(const Agent&) = delete;
  Agent& operator=(const Agent&) = delete;

  // Gives the agent `task` and returns its final response.
  StatusOr<std::string> Run(std::string_view task);

  // Forgets every task and response, keeping the system prompt.
  void ClearMemory();

  // Returns a copy of the agent's conversation so far.
  Conversation memory() const;

  const std::string& name() const { return config_.agent_name; }
  const std::string& description() const { return config_.agent_description; }
  const AgentConfig& config() const { return config_; }

 private:
  // Builds the next model request from `memory_`. Requires `mu_`.
  CompletionRequest BuildRequest() const;

  const AgentConfig config_;
  mutable std::mutex mu_;
  Conversation memory_;  // Guarded by `mu_`.
};

}  // namespace swarms

#endif  // SWARMS_AGENT_H_
