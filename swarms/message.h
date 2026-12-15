// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0

#ifndef SWARMS_MESSAGE_H_
#define SWARMS_MESSAGE_H_

#include <string>

namespace swarms {

// One turn of a chat. In a request to a model, `role` is "system", "user" or
// "assistant". In a `Conversation`, it can be any speaker name, such as an
// agent's name.
struct Message {
  std::string role;
  std::string content;

  friend bool operator==(const Message& a, const Message& b) = default;
};

}  // namespace swarms

#endif  // SWARMS_MESSAGE_H_
