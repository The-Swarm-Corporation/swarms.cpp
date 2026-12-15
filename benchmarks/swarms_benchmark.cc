// Copyright 2026 Swarms Corporation.
// SPDX-License-Identifier: Apache-2.0
//
// The swarms.cpp half of the framework benchmark. bench_swarms_python.py is
// the Python half; run_benchmarks.py runs both against one mock server.
//
//   swarms_benchmark --scenario=concurrent --base_url=http://127.0.0.1:18900/v1
//                    --agents=10 --iterations=20
//
// Prints one JSON line: {"framework", "scenario", "samples_ms", "max_rss_mb"}.

#include <sys/resource.h>

#include <charconv>
#include <chrono>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "swarms/swarms.h"

namespace {

constexpr char kSystemPrompt[] = "You are a helpful analyst.";
constexpr char kTask[] = "What drives a company's free cash flow?";
constexpr char kModel[] = "openai/gpt-4o-mini";

struct Options {
  std::string scenario;
  std::string base_url;
  int agents = 10;
  int iterations = 10;
  int warmup = 2;
  int layers = 3;
};

// Parses all of `text` as a non-negative int. Returns false otherwise.
bool ParseInt(std::string_view text, int* value) {
  const auto [end, error] =
      std::from_chars(text.data(), text.data() + text.size(), *value);
  return error == std::errc() && end == text.data() + text.size() &&
         *value >= 0;
}

// Parses --name=value flags. Returns false on an unknown or malformed flag.
bool ParseFlags(int argc, char** argv, Options* options) {
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    const size_t equals = arg.find('=');
    if (!arg.starts_with("--") || equals == std::string_view::npos) {
      return false;
    }
    const std::string_view name = arg.substr(2, equals - 2);
    const std::string_view value = arg.substr(equals + 1);
    bool ok = true;
    if (name == "scenario") {
      options->scenario = value;
    } else if (name == "base_url") {
      options->base_url = value;
    } else if (name == "agents") {
      ok = ParseInt(value, &options->agents);
    } else if (name == "iterations") {
      ok = ParseInt(value, &options->iterations);
    } else if (name == "warmup") {
      ok = ParseInt(value, &options->warmup);
    } else if (name == "layers") {
      ok = ParseInt(value, &options->layers);
    } else {
      ok = false;
    }
    if (!ok) return false;
  }
  return true;
}

std::unique_ptr<swarms::Agent> MakeAgent(const Options& options,
                                         const std::string& name) {
  return std::make_unique<swarms::Agent>(swarms::AgentConfig{
      .agent_name = name,
      .system_prompt = kSystemPrompt,
      .model_name = kModel,
      .api_key = "bench-key",
      .api_base = options.base_url,
  });
}

std::vector<std::unique_ptr<swarms::Agent>> MakeAgents(const Options& options,
                                                       int count) {
  std::vector<std::unique_ptr<swarms::Agent>> agents;
  for (int i = 0; i < count; ++i) {
    agents.push_back(MakeAgent(options, "Agent-" + std::to_string(i)));
  }
  return agents;
}

std::vector<swarms::Agent*> Pointers(
    const std::vector<std::unique_ptr<swarms::Agent>>& agents) {
  std::vector<swarms::Agent*> pointers;
  for (const auto& agent : agents) pointers.push_back(agent.get());
  return pointers;
}

double ElapsedMs(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double, std::milli>(
             std::chrono::steady_clock::now() - start)
      .count();
}

double MaxRssMb() {
  rusage usage = {};
  getrusage(RUSAGE_SELF, &usage);
#ifdef __APPLE__
  return usage.ru_maxrss / (1024.0 * 1024.0);  // Bytes on macOS.
#else
  return usage.ru_maxrss / 1024.0;  // Kilobytes on Linux.
#endif
}

// Times one iteration of `scenario`. Fresh agents are built for each
// iteration, outside the timed region, so memory never carries over.
swarms::StatusOr<double> RunOnce(const Options& options) {
  const std::string& scenario = options.scenario;
  if (scenario == "create") {
    const auto start = std::chrono::steady_clock::now();
    std::unique_ptr<swarms::Agent> agent = MakeAgent(options, "Agent");
    const double elapsed = ElapsedMs(start);
    if (agent->name().empty()) return swarms::InternalError("no agent");
    return elapsed;
  }
  if (scenario == "run" || scenario == "cold") {
    std::unique_ptr<swarms::Agent> agent = MakeAgent(options, "Agent");
    const auto start = std::chrono::steady_clock::now();
    swarms::StatusOr<std::string> reply = agent->Run(kTask);
    if (!reply.ok()) return reply.status();
    return ElapsedMs(start);
  }
  if (scenario == "sequential" || scenario == "concurrent") {
    std::vector<std::unique_ptr<swarms::Agent>> agents =
        MakeAgents(options, options.agents);
    swarms::StatusOr<std::string> result = swarms::InternalError("unset");
    const auto start = std::chrono::steady_clock::now();
    if (scenario == "sequential") {
      swarms::SequentialWorkflow workflow({.agents = Pointers(agents)});
      result = workflow.Run(kTask);
    } else {
      swarms::ConcurrentWorkflow workflow(
          {.agents = Pointers(agents),
           .output_type = swarms::OutputType::kFinal});
      result = workflow.Run(kTask);
    }
    if (!result.ok()) return result.status();
    return ElapsedMs(start);
  }
  if (scenario == "moa") {
    std::vector<std::unique_ptr<swarms::Agent>> experts =
        MakeAgents(options, options.agents);
    std::unique_ptr<swarms::Agent> aggregator =
        MakeAgent(options, "Aggregator");
    swarms::MixtureOfAgents moa({
        .agents = Pointers(experts),
        .aggregator_agent = aggregator.get(),
        .layers = options.layers,
    });
    const auto start = std::chrono::steady_clock::now();
    swarms::StatusOr<std::string> result = moa.Run(kTask);
    if (!result.ok()) return result.status();
    return ElapsedMs(start);
  }
  return swarms::InvalidArgumentError("unknown scenario: " + scenario);
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  if (!ParseFlags(argc, argv, &options) || options.scenario.empty()) {
    std::cerr << "usage: swarms_benchmark --scenario=<noop|cold|create|run|"
                 "sequential|concurrent|moa> --base_url=<url> [--agents=N] "
                 "[--iterations=N] [--warmup=N] [--layers=N]\n";
    return 2;
  }
  if (options.scenario == "noop") return 0;
  if (options.scenario == "cold") {
    options.iterations = 1;
    options.warmup = 0;
  }

  swarms::Json samples = swarms::Json::Array{};
  for (int i = 0; i < options.warmup + options.iterations; ++i) {
    swarms::StatusOr<double> elapsed_ms = RunOnce(options);
    if (!elapsed_ms.ok()) {
      std::cerr << elapsed_ms.status() << "\n";
      return 1;
    }
    if (i >= options.warmup) samples.PushBack(*elapsed_ms);
  }

  const swarms::Json report = swarms::Json::Object{
      {"framework", "swarms.cpp"},
      {"scenario", options.scenario},
      {"samples_ms", samples},
      {"max_rss_mb", MaxRssMb()},
  };
  std::cout << report.Dump() << "\n";
  return 0;
}
