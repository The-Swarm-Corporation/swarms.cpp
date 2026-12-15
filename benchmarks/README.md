## Benchmarks: swarms.cpp vs Python swarms

These measure framework overhead: the time each framework spends around the model call, not the model itself. Both frameworks send every request to the same local OpenAI-compatible mock server, which answers instantly with the same fixed reply, so model and network time are identical and only framework cost differs. One scenario adds a realistic 1 second of model latency, to show what that overhead means end to end.

## Results

Apple M3 Pro (12 cores, 18 GB), macOS 15.7.7. Python 3.12.3 with swarms 18.0.1. swarms.cpp built in Release with Apple clang 17. Medians over many iterations after warmup; the speedup range spans three complete runs of the suite.

| Benchmark | Python swarms | swarms.cpp | Speedup | Range over 3 runs |
|---|---:|---:|---:|---:|
| Process start + load framework | 268 ms | 2.78 ms | **96x** | 59–99x |
| Cold start to first answer | 1,237 ms | 5.73 ms | **216x** | 216–241x |
| Create one agent | 20 µs | 83 ns | **240x** | 239–255x |
| `Agent.run`, 1 model call | 1.32 ms | 189 µs | **7.0x** | 6.7–7.6x |
| SequentialWorkflow, 5 agents | 8.04 ms | 1.05 ms | **7.7x** | 7.3–8.8x |
| ConcurrentWorkflow, 10 agents | 14.93 ms | 1.39 ms | **10.8x** | 10.8–11.3x |
| ConcurrentWorkflow, 100 agents | 143 ms | 13.91 ms | **10.3x** | 10.3–14.8x |
| MixtureOfAgents, 3 experts x 3 layers | 15.74 ms | 1.73 ms | **9.1x** | 9.1–10.8x |
| ConcurrentWorkflow, 50 agents, 1 s model latency | 1,100 ms | 1,017 ms | **1.1x** | 1.1x |

Peak memory running ConcurrentWorkflow with 100 agents: **233 MB** for Python swarms, **32 MB** for swarms.cpp.

Python's cold start breaks down as roughly 0.2–0.3 s for `import swarms`, 0.75–1.0 s for the first `Agent(...)` (which loads litellm and its dependencies), 25–50 ms for the first call and 0.2–0.3 s of interpreter shutdown. Later agents take 20 µs to create.

## What this means

- **With a hosted model, the framework is not the bottleneck.** When each call takes hundreds of milliseconds to seconds, both frameworks finish within about 10% of each other (last row). Python swarms adds roughly 80–100 ms to a 50-agent fan-out.
- **swarms.cpp wins where overhead dominates**: process startup for CLIs and serverless functions (about 1.2 s saved before the first answer), memory per process (about 7x less), large swarms, and fast or local models, where per-call overhead is a real share of the total.
- **Per-call figures favor Python slightly**: Python swarms reuses HTTP connections, while swarms.cpp opens a new localhost connection for each call.

## Method

- **Same work.** Both harnesses build the same agents (same system prompt, task and model string) and run the same scenarios. The runner counts the calls each framework makes to the mock server and fails if they differ from the expected number (for example 10 per Mixture-of-Agents run: 3 experts x 3 layers + 1 aggregator).
- **Python at its fastest.** `print_on=False`, `verbose=False`, `autosave=False`, telemetry off (`SWARMS_TELEMETRY_ON=false`, its default) and `LITELLM_LOCAL_MODEL_COST_MAP=True`, so litellm skips its network fetch at import. One thread per agent in both frameworks (Python swarms' default).
- **Fresh agents.** Each iteration builds new agents outside the timed region, so no memory carries over between iterations.
- **Fresh processes.** Each scenario runs in its own process for each framework. Startup rows time whole processes, ten each.
- **Medians and p90.** The runner prints both, plus the raw samples.

## Reproduce

```bash
$ python3 -m venv /tmp/pyswarms && /tmp/pyswarms/bin/pip install swarms
$ cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DSWARMS_BUILD_BENCHMARKS=ON
$ cmake --build build-release -j
$ python3 benchmarks/run_benchmarks.py --cpp build-release/swarms_benchmark --python /tmp/pyswarms/bin/python
```

| File | Role |
|---|---|
| `run_benchmarks.py` | Starts the mock servers, runs every scenario for both frameworks, checks call counts, prints the report |
| `mock_llm_server.py` | OpenAI-compatible mock with an optional delay |
| `swarms_benchmark.cc` | The swarms.cpp harness |
| `bench_swarms_python.py` | The Python swarms harness, scenario for scenario the same |
