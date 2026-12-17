## swarms.cpp

A minimal implementation of <a href="https://github.com/kyegomez/swarms">Swarms</a>, the multi-agent framework, in C++20. It brings agents and multi-agent workflows to code that can't carry a Python runtime, such as native apps, game engines, robotics stacks and C++ services, and keeps the whole framework small enough to read in an afternoon.

Every model call goes through a single router, so an agent moves between Claude, GPT, Gemini, Llama on Groq, a local Ollama model and 15 other providers by changing one string. On top of it sit `Agent`, `Conversation`, `SequentialWorkflow`, `ConcurrentWorkflow` and Mixture of Agents, with concurrent agents running on real threads. The only dependency is libcurl, errors come back as `Status` values instead of exceptions, nothing is configured globally, and the code follows the Google C++ Style Guide throughout.

## Install

```bash
$ git clone https://github.com/The-Swarm-Corporation/swarms.cpp
$ cd swarms.cpp
$ cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
$ cmake --build build -j
```

Or pull it into your own CMake project

```cmake
include(FetchContent)
FetchContent_Declare(swarms GIT_REPOSITORY https://github.com/The-Swarm-Corporation/swarms.cpp GIT_TAG main)
FetchContent_MakeAvailable(swarms)

target_link_libraries(your_app PRIVATE swarms::swarms)
```

Then set a key for whichever provider you use

```bash
$ export ANTHROPIC_API_KEY=...   # or OPENAI_API_KEY, GEMINI_API_KEY, GROQ_API_KEY, ...
```

## Usage

One call, any provider

```cpp
#include "swarms/swarms.h"

swarms::StatusOr<swarms::CompletionResponse> response = swarms::Completion({
    .model = "claude-opus-5-5",
    .messages = {{"user", "Summarize the CAP theorem in three bullets."}},
});

if (response.ok()) {
  std::cout << response->content << "\n";
}
```

Change the model string to change providers. The call and the response stay the same

```cpp
.model = "gpt-4o-mini"                              // OpenAI
.model = "gemini/gemini-2.5-flash"                  // Google
.model = "groq/llama-3.3-70b-versatile"             // Groq
.model = "openrouter/anthropic/claude-sonnet-4.6"   // OpenRouter
.model = "ollama/llama3"                            // local
```

An agent

```cpp
swarms::Agent analyst({
    .agent_name = "Financial-Analyst",
    .system_prompt = "You are a careful financial analyst.",
    .model_name = "claude-opus-5-5",   // the one line to change
    .max_loops = 1,
});

swarms::StatusOr<std::string> answer = analyst.Run("What drives free cash flow?");
```

Agents remember earlier tasks, so a follow-up `Run` can say "which of those...". `ClearMemory()` starts over.

Give an agent tools so the model can call C++ functions and act on their results

```cpp
swarms::Tool get_weather{
    .name = "get_weather",
    .description = "Current weather for a city.",
    .parameters = swarms::Json::Object{
        {"type", "object"},
        {"properties", swarms::Json::Object{
            {"city", swarms::Json::Object{{"type", "string"}}}}},
        {"required", swarms::Json::Array{"city"}},
    },
    .handler = [](const swarms::Json& args) -> swarms::StatusOr<std::string> {
      return LookUpWeather(args["city"].AsString());
    },
};

swarms::Agent assistant({
    .agent_name = "Assistant",
    .model_name = "claude-opus-5-5",
    .tools = {get_weather},
});
```

Sequential workflow. Each agent sees the task and every earlier agent's output

```cpp
swarms::Agent researcher({.agent_name = "Researcher", .system_prompt = "List the key facts."});
swarms::Agent writer({.agent_name = "Writer", .system_prompt = "Turn the facts into a blog intro."});

swarms::SequentialWorkflow workflow({.agents = {&researcher, &writer}});

swarms::StatusOr<std::string> article = workflow.Run("The RISC-V instruction set");
```

Concurrent workflow. Every agent gets the same task at once, one thread each

```cpp
swarms::ConcurrentWorkflow workflow({.agents = {&market, &risk, &finance}});

swarms::StatusOr<std::string> report = workflow.Run("Should we build home batteries?");

for (const swarms::Message& message : workflow.conversation().messages()) {
  std::cout << message.role << ": " << message.content << "\n";
}
```

Mixture of Agents. Layers of experts refine each other's answers, then an aggregator writes the final one

```cpp
swarms::Agent aggregator({
    .agent_name = "Aggregator",
    .system_prompt = swarms::kAggregatorSystemPrompt,
});

swarms::MixtureOfAgents moa({
    .agents = {&economist, &engineer, &planner},
    .aggregator_agent = &aggregator,
    .layers = 2,
});

swarms::StatusOr<std::string> answer = moa.Run("Should downtown go car-free?");
```

Experts can each run a different model, so one mixture can span Claude, GPT and Llama.

Every workflow returns `StatusOr<std::string>` in its `output_type`: `OutputType::kFinal` (the last answer), `kAll` (the whole conversation as text) or `kJson`.

## Errors

Nothing throws. Fallible calls return `Status` or `StatusOr<T>`, and provider failures map to canonical codes

```cpp
swarms::StatusOr<std::string> reply = agent.Run(task);

if (!reply.ok()) {
  switch (reply.status().code()) {
    case swarms::StatusCode::kUnauthenticated:   ...  // missing or bad key
    case swarms::StatusCode::kResourceExhausted: ...  // 429, after retries
    default: std::cerr << reply.status() << "\n";
  }
}
```

Rate limits, 5xx errors and dropped connections are retried with exponential backoff that honors `retry-after`.

## Custom providers

Plug in anything that can answer a chat, such as an in-process <a href="https://github.com/ggml-org/llama.cpp">llama.cpp</a> model or a test double

```cpp
swarms::RegisterProvider("llamacpp", [](const swarms::CompletionRequest& request)
    -> swarms::StatusOr<swarms::CompletionResponse> {
  swarms::CompletionResponse response;
  response.content = RunMyLocalModel(request.messages);
  response.finish_reason = "stop";
  return response;
});

swarms::Agent agent({.agent_name = "Local", .model_name = "llamacpp/qwen3-8b"});
```

For offline runs, `mock_response` answers without touching the network

```cpp
swarms::Agent agent({.agent_name = "Dry-Run", .mock_response = "Pretend answer."});
```

## Providers

| Provider | Model string | Key |
|---|---|---|
| Anthropic | `claude-opus-5-5`, `anthropic/...` | `ANTHROPIC_API_KEY` or `ANTHROPIC_AUTH_TOKEN` |
| OpenAI | `gpt-4o`, `o3-mini`, `openai/...` | `OPENAI_API_KEY` |
| Gemini | `gemini-2.5-flash`, `gemini/...` | `GEMINI_API_KEY` |
| Groq | `groq/...` | `GROQ_API_KEY` |
| xAI | `grok-4`, `xai/...` | `XAI_API_KEY` |
| DeepSeek | `deepseek-chat`, `deepseek/...` | `DEEPSEEK_API_KEY` |
| Mistral | `mistral-large-latest`, `mistral/...` | `MISTRAL_API_KEY` |
| OpenRouter | `openrouter/...` | `OPENROUTER_API_KEY` |
| Together | `together_ai/...` | `TOGETHERAI_API_KEY` |
| Fireworks | `fireworks_ai/...` | `FIREWORKS_API_KEY` |
| Cohere, Perplexity, Cerebras, DeepInfra, NVIDIA NIM, Hugging Face | `cohere/...`, `perplexity/...`, ... | see `swarms/providers.cc` |
| Ollama, LM Studio, vLLM | `ollama/...`, `lm_studio/...`, `hosted_vllm/...` | none |
| Any OpenAI-compatible server | any name, with `.api_base` | optional |

Claude goes through Anthropic's native Messages API, and every other provider through its OpenAI-compatible endpoint. Responses come back in one shape either way, with token usage.

## Examples

```bash
$ ./build/completion_example                            # Claude
$ ./build/completion_example groq/llama-3.3-70b-versatile
$ ./build/agent_example gpt-4o-mini
$ ./build/sequential_workflow_example
$ ./build/concurrent_workflow_example
$ ./build/mixture_of_agents_example ollama/llama3
$ ./build/tool_calling_example
```

The source is in [`examples/`](examples/). Each one takes an optional model string.

## Benchmarks

On framework overhead alone, swarms.cpp is 7–11x faster per call and per workflow, starts about 100x faster, reaches its first answer about 200x sooner from a cold start, and uses about 7x less memory. With a real hosted model, though, the whole run is only about 1.1x faster, because the model's response time dominates.

| Benchmark | Python swarms | swarms.cpp | Speedup |
|---|---:|---:|---:|
| Process start + load framework | 268 ms | 2.78 ms | **96x** |
| Cold start to first answer | 1,237 ms | 5.73 ms | **216x** |
| `Agent.run`, 1 call | 1.32 ms | 189 µs | **7.0x** |
| SequentialWorkflow, 5 agents | 8.04 ms | 1.05 ms | **7.7x** |
| ConcurrentWorkflow, 100 agents | 143 ms | 13.91 ms | **10.3x** |
| MixtureOfAgents, 3 experts x 3 layers | 15.74 ms | 1.73 ms | **9.1x** |
| ConcurrentWorkflow, 50 agents, 1 s model latency | 1,100 ms | 1,017 ms | **1.1x** |
| Peak memory, 100 concurrent agents | 233 MB | 32 MB | **7x less** |

Both frameworks call the same local mock LLM server, so only framework time differs. Apple M3 Pro, Python swarms 18.0.1. Method, every scenario and how to reproduce are in [`benchmarks/`](benchmarks/README.md).

## Test

```bash
$ ctest --test-dir build --output-on-failure
```

The tests are hermetic: no network and no keys. Contributors should read [`AGENTS.md`](AGENTS.md) first.

## Citations

```bibtex
@misc{SWARMS_2022,
    author  = {Kye Gomez and Pliny and Zack Bradshaw and Ilumn and Harshal and the Swarms Community},
    title   = {{Swarms: Production-Grade Multi-Agent Infrastructure Platform}},
    year    = {2022},
    howpublished = {\url{https://github.com/kyegomez/swarms}},
    note    = {Documentation available at \url{https://docs.swarms.world}}
}
```

```bibtex
@article{wang2024mixture,
    title   = {Mixture-of-Agents Enhances Large Language Model Capabilities},
    author  = {Wang, Junlin and Wang, Jue and Athiwaratkun, Ben and Zhang, Ce and Zou, James},
    journal = {arXiv preprint arXiv:2406.04692},
    year    = {2024}
}
```
