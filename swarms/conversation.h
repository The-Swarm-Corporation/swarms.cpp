// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#ifndef SWARMS_CONVERSATION_H_
#define SWARMS_CONVERSATION_H_

#include <string>
#include <string_view>
#include <vector>

#include "swarms/json.h"
#include "swarms/message.h"
#include "swarms/status.h"

namespace swarms {

// An ordered history of messages between any number of speakers: a user,
// a system prompt, and agents identified by name. Agents use it as their
// short-term memory, and workflows use it to pass results between agents.
//
//   swarms::Conversation conversation("You are a helpful assistant.");
//   conversation.Add("user", "What is 2 + 2?");
//   conversation.Add("MathAgent", "4");
//   std::cout << conversation.ToString();
//
// Copyable and movable. Thread-compatible: concurrent const calls are safe,
// but mutation needs external synchronization.
class Conversation {
 public:
  Conversation() = default;
  // Starts the history with a "system" message, unless `system_prompt` is
  // empty.
  explicit Conversation(std::string system_prompt);

  Conversation(const Conversation&) = default;
  Conversation& operator=(const Conversation&) = default;
  Conversation(Conversation&&) = default;
  Conversation& operator=(Conversation&&) = default;

  // Appends a message from `role`.
  void Add(std::string role, std::string content);
  // Appends a complete `Message`, preserving any tool calls or tool metadata.
  void Add(Message message);

  // Removes every message, including the system prompt.
  void Clear();

  const std::vector<Message>& messages() const { return messages_; }
  size_t size() const { return messages_.size(); }
  bool empty() const { return messages_.empty(); }

  // Returns the content of the last message, or "" when there is none.
  std::string GetFinalMessageContent() const;

  // Returns the messages whose content contains `keyword`.
  std::vector<Message> Search(std::string_view keyword) const;

  // Returns how many messages came from `role`.
  int CountMessagesByRole(std::string_view role) const;

  // Renders the history as "role: content" blocks separated by blank lines.
  // This is the form agents receive when a workflow hands them the history.
  std::string ToString() const;

  // Serializes to and from a JSON array of {"role", "content"} objects.
  Json ToJson() const;
  static StatusOr<Conversation> FromJson(const Json& json);

  // Writes the history to `path` as pretty-printed JSON, and reads it back.
  Status Save(const std::string& path) const;
  static StatusOr<Conversation> Load(const std::string& path);

 private:
  std::vector<Message> messages_;
};

// How a workflow reports its result.
enum class OutputType {
  kFinal,  // The content of the last message.
  kAll,    // The whole conversation, as Conversation::ToString() renders it.
  kJson,   // The whole conversation as a JSON array.
};

// Renders `conversation` as `output_type` asks.
std::string FormatOutput(const Conversation& conversation,
                         OutputType output_type);

}  // namespace swarms

#endif  // SWARMS_CONVERSATION_H_
