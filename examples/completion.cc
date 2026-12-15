// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// One call, any provider: the model string picks where the request goes.
//
//   ./completion_example                                  # Claude
//   ./completion_example gpt-4o-mini                      # OpenAI
//   ./completion_example groq/llama-3.3-70b-versatile     # Groq
//   ./completion_example ollama/llama3                    # local Ollama

#include <iostream>
#include <string>

#include "swarms/llm.h"
#include "swarms/status.h"

int main(int argc, char** argv) {
  const std::string model = argc > 1 ? argv[1] : "claude-opus-5-5";

  swarms::StatusOr<swarms::CompletionResponse> response = swarms::Completion({
      .model = model,
      .messages = {{"system", "You are concise."},
                   {"user", "Summarize the CAP theorem in three bullets."}},
  });
  if (!response.ok()) {
    std::cerr << response.status() << "\n";
    return 1;
  }

  std::cout << response->content << "\n\n"
            << "provider: " << response->provider
            << " | model: " << response->model
            << " | tokens: " << response->usage.total_tokens << "\n";
  return 0;
}
