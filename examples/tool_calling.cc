// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// An agent with tools: the model calls functions and uses their results to
// answer. Works with Claude and every OpenAI-compatible provider.
//
//   ./tool_calling_example                        # Claude
//   ./tool_calling_example gpt-4o-mini            # OpenAI
//   ./tool_calling_example groq/llama-3.3-70b-versatile

#include <iostream>
#include <map>
#include <string>

#include "swarms/agent.h"
#include "swarms/json.h"
#include "swarms/status.h"

namespace {

swarms::StatusOr<std::string> LookUpWeather(const std::string& city) {
  const std::map<std::string, std::string> forecast = {
      {"Tokyo", "22C, clear skies"},
      {"London", "14C, light rain"},
      {"San Francisco", "17C, coastal fog"},
  };
  const auto it = forecast.find(city);
  if (it == forecast.end()) {
    return swarms::NotFoundError("no weather data for \"" + city + "\"");
  }
  return it->second;
}

}  // namespace

int main(int argc, char** argv) {
  const std::string model = argc > 1 ? argv[1] : "claude-opus-5-5";

  swarms::Tool get_weather{
      .name = "get_weather",
      .description = "Returns the current weather for a city.",
      .parameters =
          swarms::Json::Object{
              {"type", "object"},
              {"properties",
               swarms::Json::Object{
                   {"city",
                    swarms::Json::Object{
                        {"type", "string"},
                        {"description", "City name, e.g. Tokyo or London."},
                    }},
               }},
              {"required", swarms::Json::Array{"city"}},
          },
      .handler = [](const swarms::Json& args) -> swarms::StatusOr<std::string> {
        return LookUpWeather(args["city"].AsString());
      },
  };

  swarms::Agent assistant({
      .agent_name = "Weather-Assistant",
      .system_prompt =
          "You help travelers pack. Use get_weather when asked about weather.",
      .model_name = model,
      .tools = {get_weather},
  });

  swarms::StatusOr<std::string> answer = assistant.Run(
      "Compare the weather in Tokyo and London and suggest what to pack.");
  if (!answer.ok()) {
    std::cerr << answer.status() << "\n";
    return 1;
  }
  std::cout << *answer << "\n";
  return 0;
}
