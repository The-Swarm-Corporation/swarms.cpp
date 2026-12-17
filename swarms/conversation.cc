// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/conversation.h"

#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "swarms/json.h"
#include "swarms/message.h"
#include "swarms/status.h"

namespace swarms {

Conversation::Conversation(std::string system_prompt) {
  if (!system_prompt.empty()) Add("system", std::move(system_prompt));
}

void Conversation::Add(std::string role, std::string content) {
  messages_.push_back({std::move(role), std::move(content)});
}

void Conversation::Add(Message message) {
  messages_.push_back(std::move(message));
}

void Conversation::Clear() { messages_.clear(); }

std::string Conversation::GetFinalMessageContent() const {
  return messages_.empty() ? std::string() : messages_.back().content;
}

std::vector<Message> Conversation::Search(std::string_view keyword) const {
  std::vector<Message> matches;
  for (const Message& message : messages_) {
    if (message.content.find(keyword) != std::string::npos) {
      matches.push_back(message);
    }
  }
  return matches;
}

int Conversation::CountMessagesByRole(std::string_view role) const {
  int count = 0;
  for (const Message& message : messages_) {
    if (message.role == role) ++count;
  }
  return count;
}

std::string Conversation::ToString() const {
  std::string out;
  for (const Message& message : messages_) {
    if (!out.empty()) out += "\n\n";
    out += message.role;
    out += ": ";
    out += message.content;
  }
  return out;
}

Json Conversation::ToJson() const {
  Json json = Json::Array{};
  for (const Message& message : messages_) {
    Json entry =
        Json::Object{{"role", message.role}, {"content", message.content}};
    if (!message.tool_calls.empty()) {
      Json calls = Json::Array{};
      for (const ToolCall& call : message.tool_calls) {
        calls.PushBack(Json::Object{
            {"id", call.id},
            {"name", call.name},
            {"arguments", call.arguments},
        });
      }
      entry.Set("tool_calls", std::move(calls));
    }
    if (!message.tool_call_id.empty()) {
      entry.Set("tool_call_id", message.tool_call_id);
    }
    if (message.is_error) entry.Set("is_error", true);
    if (!message.raw_content.is_null()) {
      entry.Set("raw_content", message.raw_content);
    }
    json.PushBack(std::move(entry));
  }
  return json;
}

StatusOr<Conversation> Conversation::FromJson(const Json& json) {
  if (!json.is_array()) {
    return InvalidArgumentError("a conversation must be a JSON array");
  }
  Conversation conversation;
  for (const Json& item : json.items()) {
    if (!item["role"].is_string() || !item["content"].is_string()) {
      return InvalidArgumentError(
          "each message needs string \"role\" and \"content\" fields");
    }
    Message message;
    message.role = item["role"].AsString();
    message.content = item["content"].AsString();
    if (item["tool_calls"].is_array()) {
      for (const Json& call_json : item["tool_calls"].items()) {
        message.tool_calls.push_back({
            .id = call_json["id"].AsString(),
            .name = call_json["name"].AsString(),
            .arguments = call_json["arguments"],
        });
      }
    }
    if (item["tool_call_id"].is_string()) {
      message.tool_call_id = item["tool_call_id"].AsString();
    }
    if (item["is_error"].is_bool()) {
      message.is_error = item["is_error"].AsBool();
    }
    if (item.Contains("raw_content")) message.raw_content = item["raw_content"];
    conversation.Add(std::move(message));
  }
  return conversation;
}

Status Conversation::Save(const std::string& path) const {
  std::ofstream file(path);
  if (!file) return UnavailableError("cannot open " + path + " for writing");
  file << ToJson().Dump(2) << "\n";
  if (!file) return UnavailableError("cannot write " + path);
  return OkStatus();
}

StatusOr<Conversation> Conversation::Load(const std::string& path) {
  std::ifstream file(path);
  if (!file) return NotFoundError("cannot open " + path);
  std::stringstream contents;
  contents << file.rdbuf();
  StatusOr<Json> json = Json::Parse(contents.str());
  if (!json.ok()) return json.status();
  return FromJson(*json);
}

std::string FormatOutput(const Conversation& conversation,
                         OutputType output_type) {
  switch (output_type) {
    case OutputType::kFinal:
      return conversation.GetFinalMessageContent();
    case OutputType::kAll:
      return conversation.ToString();
    case OutputType::kJson:
      return conversation.ToJson().Dump(2);
  }
  return conversation.GetFinalMessageContent();
}

}  // namespace swarms
