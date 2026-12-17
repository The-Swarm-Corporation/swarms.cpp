// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#include "swarms/conversation.h"

#include <string>

#include "gtest/gtest.h"
#include "swarms/json.h"
#include "swarms/message.h"
#include "swarms/status.h"

namespace swarms {
namespace {

Conversation MakeConversation() {
  Conversation conversation("Be helpful.");
  conversation.Add("user", "What is 2 + 2?");
  conversation.Add("MathAgent", "4");
  conversation.Add("CriticAgent", "Correct: 2 + 2 = 4.");
  return conversation;
}

TEST(ConversationTest, StartsWithSystemPrompt) {
  EXPECT_TRUE(Conversation().empty());
  EXPECT_TRUE(Conversation("").empty());
  const Conversation conversation("Be helpful.");
  ASSERT_EQ(conversation.size(), 1u);
  EXPECT_EQ(conversation.messages()[0], (Message{"system", "Be helpful."}));
}

TEST(ConversationTest, RendersAsText) {
  EXPECT_EQ(MakeConversation().ToString(),
            "system: Be helpful.\n\n"
            "user: What is 2 + 2?\n\n"
            "MathAgent: 4\n\n"
            "CriticAgent: Correct: 2 + 2 = 4.");
}

TEST(ConversationTest, QueriesMessages) {
  const Conversation conversation = MakeConversation();
  EXPECT_EQ(conversation.GetFinalMessageContent(), "Correct: 2 + 2 = 4.");
  EXPECT_EQ(conversation.CountMessagesByRole("MathAgent"), 1);
  EXPECT_EQ(conversation.CountMessagesByRole("nobody"), 0);
  ASSERT_EQ(conversation.Search("2 + 2").size(), 2u);
  EXPECT_EQ(conversation.Search("2 + 2")[1].role, "CriticAgent");
  EXPECT_EQ(Conversation().GetFinalMessageContent(), "");
}

TEST(ConversationTest, ClearsEverything) {
  Conversation conversation = MakeConversation();
  conversation.Clear();
  EXPECT_TRUE(conversation.empty());
}

TEST(ConversationTest, RoundTripsThroughJson) {
  const Conversation conversation = MakeConversation();
  StatusOr<Conversation> copy = Conversation::FromJson(conversation.ToJson());
  ASSERT_TRUE(copy.ok()) << copy.status();
  EXPECT_EQ(copy->messages(), conversation.messages());

  Conversation with_tools;
  with_tools.Add({
      .role = "Assistant",
      .content = "",
      .tool_calls = {{.id = "call_1",
                      .name = "get_weather",
                      .arguments = Json::Object{{"city", "Tokyo"}}}},
      .raw_content = Json::Array{Json::Object{{"type", "thinking"},
                                              {"thinking", "Check Tokyo."}}},
  });
  with_tools.Add({
      .role = "tool",
      .content = "Error: offline",
      .tool_call_id = "call_1",
      .is_error = true,
  });
  StatusOr<Conversation> tools_copy =
      Conversation::FromJson(with_tools.ToJson());
  ASSERT_TRUE(tools_copy.ok()) << tools_copy.status();
  EXPECT_EQ(tools_copy->messages(), with_tools.messages());

  EXPECT_FALSE(Conversation::FromJson(Json::Object{}).ok());
  EXPECT_FALSE(
      Conversation::FromJson(Json::Array{Json::Object{{"role", "x"}}}).ok());
}

TEST(ConversationTest, SavesAndLoadsFiles) {
  const std::string path = testing::TempDir() + "/conversation.json";
  const Conversation conversation = MakeConversation();
  ASSERT_TRUE(conversation.Save(path).ok());
  StatusOr<Conversation> loaded = Conversation::Load(path);
  ASSERT_TRUE(loaded.ok()) << loaded.status();
  EXPECT_EQ(loaded->messages(), conversation.messages());

  EXPECT_EQ(Conversation::Load(path + ".missing").status().code(),
            StatusCode::kNotFound);
}

TEST(FormatOutputTest, RendersEachOutputType) {
  const Conversation conversation = MakeConversation();
  EXPECT_EQ(FormatOutput(conversation, OutputType::kFinal),
            "Correct: 2 + 2 = 4.");
  EXPECT_EQ(FormatOutput(conversation, OutputType::kAll),
            conversation.ToString());
  EXPECT_EQ(FormatOutput(conversation, OutputType::kJson),
            conversation.ToJson().Dump(2));
}

}  // namespace
}  // namespace swarms
