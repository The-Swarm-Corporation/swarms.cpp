// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#ifndef SWARMS_MESSAGE_H_
#define SWARMS_MESSAGE_H_

#include <string>
#include <vector>

#include "swarms/json.h"

namespace swarms {

// A tool invocation requested by the model.
struct ToolCall {
  std::string id;
  std::string name;
  // Parsed JSON arguments object for the tool.
  Json arguments;

  friend bool operator==(const ToolCall& a, const ToolCall& b) = default;
};

// One turn of a chat. In a request to a model, `role` is "system", "user",
// "assistant" or "tool". In a `Conversation`, it can also be any speaker name,
// such as an agent's name.
struct Message {
  std::string role;
  std::string content;
  // Tool calls requested during an assistant turn.
  std::vector<ToolCall> tool_calls = {};
  // For "tool" result turns: the `ToolCall::id` this message answers.
  std::string tool_call_id = {};
  // For "tool" result turns: true when the tool failed.
  bool is_error = false;
  // Provider-native assistant content blocks (such as Anthropic thinking and
  // tool_use blocks) that must be sent back unchanged on later turns.
  Json raw_content = {};

  friend bool operator==(const Message& a, const Message& b) = default;
};

}  // namespace swarms

#endif  // SWARMS_MESSAGE_H_
