"""Benchmarks swarms.cpp against Python swarms.

Starts two mock LLM servers (instant, and one with a realistic latency),
runs every scenario for both frameworks in fresh processes against the same
server, checks both made exactly the expected number of model calls, and
prints a Markdown report.

    python run_benchmarks.py \\
        --cpp ../build-release/swarms_benchmark \\
        --python /path/to/venv-with-swarms/bin/python
"""

import argparse
import json
import os
import platform
import socket
import statistics
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent

# (label, scenario, flags, which server, expected calls per iteration)
SCENARIOS = [
    ("Create one agent", "create", {"iterations": 500}, "fast", 0),
    ("Agent.run, 1 call", "run", {"iterations": 200}, "fast", 1),
    ("SequentialWorkflow, 5 agents", "sequential",
     {"agents": 5, "iterations": 30}, "fast", 5),
    ("ConcurrentWorkflow, 10 agents", "concurrent",
     {"agents": 10, "iterations": 30}, "fast", 10),
    ("ConcurrentWorkflow, 100 agents", "concurrent",
     {"agents": 100, "iterations": 10}, "fast", 100),
    ("MixtureOfAgents, 3 experts x 3 layers", "moa",
     {"agents": 3, "layers": 3, "iterations": 20}, "fast", 10),
    ("ConcurrentWorkflow, 50 agents, 1 s model latency", "concurrent",
     {"agents": 50, "iterations": 3, "warmup": 1}, "slow", 50),
]

PROCESS_RUNS = 10  # Fresh processes per startup measurement.
SLOW_DELAY_MS = 1000


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def start_server(delay_ms: float) -> tuple:
    port = free_port()
    process = subprocess.Popen(
        [sys.executable, "-I", str(HERE / "mock_llm_server.py"),
         "--port", str(port), "--delay-ms", str(delay_ms)],
        stdout=subprocess.PIPE, text=True,
    )
    process.stdout.readline()  # "ready on <port>"
    return process, f"http://127.0.0.1:{port}"


def completions(server_url: str) -> int:
    with urllib.request.urlopen(f"{server_url}/stats") as response:
        return json.load(response)["completions"]


def run_harness(command: list, cwd: str, env: dict) -> dict:
    result = subprocess.run(command, cwd=cwd, env=env, capture_output=True,
                            text=True, check=False)
    if result.returncode != 0:
        raise SystemExit(f"{command[0]} failed:\n{result.stderr[-2000:]}")
    return json.loads(result.stdout.strip().splitlines()[-1])


def process_ms(command: list, cwd: str, env: dict) -> list:
    """Wall time of whole processes, in milliseconds."""
    samples = []
    for _ in range(PROCESS_RUNS):
        start = time.perf_counter()
        subprocess.run(command, cwd=cwd, env=env, capture_output=True,
                       check=True)
        samples.append((time.perf_counter() - start) * 1000)
    return samples


def fmt_ms(ms: float) -> str:
    if ms < 0.001:
        return f"{ms * 1_000_000:.0f} ns"
    if ms < 1:
        return f"{ms * 1000:.0f} µs"
    if ms < 100:
        return f"{ms:.2f} ms"
    return f"{ms:,.0f} ms"


def p90(samples: list) -> float:
    ordered = sorted(samples)
    return ordered[min(len(ordered) - 1, int(0.9 * len(ordered)))]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cpp", required=True, help="swarms_benchmark binary")
    parser.add_argument("--python", required=True,
                        help="Python interpreter with swarms installed")
    args = parser.parse_args()

    workdir = tempfile.mkdtemp(prefix="swarms-bench-")  # Swarms writes here.
    env = dict(os.environ, SWARMS_TELEMETRY_ON="false",
               LITELLM_LOCAL_MODEL_COST_MAP="True")
    harnesses = {
        "python-swarms": [args.python, str(HERE / "bench_swarms_python.py")],
        "swarms.cpp": [args.cpp],
    }

    fast, fast_url = start_server(0)
    slow, slow_url = start_server(SLOW_DELAY_MS)
    servers = {"fast": fast_url, "slow": slow_url}
    rows, memory = [], []
    try:
        # Startup: a fresh process that loads the framework and exits.
        startup = {
            name: process_ms(command + ["--scenario=noop"], workdir, env)
            for name, command in harnesses.items()
        }
        bare_python = process_ms([args.python, "-c", "pass"], workdir, env)
        rows.append(("Process start + load framework", startup, None))

        # Cold start: a fresh process all the way to its first answer.
        cold = {}
        for name, command in harnesses.items():
            cold[name] = process_ms(
                command + ["--scenario=cold", f"--base_url={fast_url}/v1"],
                workdir, env)
        rows.append(("Cold start to first answer", cold, None))

        for label, scenario, flags, server, calls in SCENARIOS:
            flags = {"warmup": 2, **flags}
            url = servers[server]
            results = {}
            for name, command in harnesses.items():
                before = completions(url)
                report = run_harness(
                    command + [f"--scenario={scenario}",
                               f"--base_url={url}/v1"]
                    + [f"--{key}={value}" for key, value in flags.items()],
                    workdir, env)
                made = completions(url) - before
                expected = calls * (flags["warmup"] + flags["iterations"])
                if made != expected:
                    raise SystemExit(f"{name} {label}: {made} model calls, "
                                     f"expected {expected}")
                results[name] = report["samples_ms"]
                if label.startswith("ConcurrentWorkflow, 100"):
                    memory.append((name, report["max_rss_mb"]))
            rows.append((label, results, calls))
    finally:
        fast.terminate()
        slow.terminate()

    print(f"Machine: {platform.machine()}, {platform.platform()}, "
          f"{os.cpu_count()} cores")
    print(f"Python {platform.python_version()} (bare interpreter start: "
          f"{fmt_ms(statistics.median(bare_python))})\n")
    print("| Benchmark | Python swarms | swarms.cpp | Speedup |")
    print("|---|---:|---:|---:|")
    for label, results, _ in rows:
        py = statistics.median(results["python-swarms"])
        cpp = statistics.median(results["swarms.cpp"])
        print(f"| {label} | {fmt_ms(py)} | {fmt_ms(cpp)} | "
              f"**{py / cpp:,.1f}x** |")
    print("\nMedians. p90 for the same runs:\n")
    print("| Benchmark | Python swarms p90 | swarms.cpp p90 |")
    print("|---|---:|---:|")
    for label, results, _ in rows:
        print(f"| {label} | {fmt_ms(p90(results['python-swarms']))} | "
              f"{fmt_ms(p90(results['swarms.cpp']))} |")
    print("\nPeak memory (ConcurrentWorkflow, 100 agents):\n")
    for name, rss in memory:
        print(f"- {name}: {rss:,.0f} MB")
    print("\nRaw samples (ms):")
    print(json.dumps({label: results for label, results, _ in rows}))


if __name__ == "__main__":
    main()
