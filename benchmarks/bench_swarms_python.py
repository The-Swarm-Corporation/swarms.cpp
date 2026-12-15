"""The Python swarms half of the framework benchmark.

Mirrors swarms_benchmark.cc scenario for scenario: the same agents, prompts,
task, model string and mock server, with Python swarms configured for its
fastest path (no printing, no autosave, no telemetry).

    python bench_swarms_python.py --scenario=run --base_url=http://127.0.0.1:18900/v1

Prints one JSON line: {"framework", "scenario", "samples_ms", "max_rss_mb"}.
"""

import os

# Telemetry is off by default; pin it off. Stop litellm from fetching its
# model price list over the network at import.
os.environ.setdefault("SWARMS_TELEMETRY_ON", "false")
os.environ.setdefault("LITELLM_LOCAL_MODEL_COST_MAP", "True")

import argparse  # noqa: E402
import json  # noqa: E402
import resource  # noqa: E402
import sys  # noqa: E402
import time  # noqa: E402

from swarms import (  # noqa: E402
    Agent,
    ConcurrentWorkflow,
    MixtureOfAgents,
    SequentialWorkflow,
)

SYSTEM_PROMPT = "You are a helpful analyst."
TASK = "What drives a company's free cash flow?"
MODEL = "openai/gpt-4o-mini"


def make_agent(base_url: str, name: str) -> Agent:
    return Agent(
        agent_name=name,
        system_prompt=SYSTEM_PROMPT,
        model_name=MODEL,
        llm_base_url=base_url,
        llm_api_key="bench-key",
        max_loops=1,
        print_on=False,
        verbose=False,
        autosave=False,
    )


def make_agents(base_url: str, count: int) -> list:
    return [make_agent(base_url, f"Agent-{i}") for i in range(count)]


def run_once(args) -> float:
    """Times one iteration. Agents are built outside the timed region."""
    if args.scenario == "create":
        start = time.perf_counter()
        make_agent(args.base_url, "Agent")
        return (time.perf_counter() - start) * 1000

    if args.scenario in ("run", "cold"):
        agent = make_agent(args.base_url, "Agent")
        start = time.perf_counter()
        agent.run(TASK)
        return (time.perf_counter() - start) * 1000

    if args.scenario == "sequential":
        workflow = SequentialWorkflow(
            agents=make_agents(args.base_url, args.agents),
            output_type="final",
        )
    elif args.scenario == "concurrent":
        workflow = ConcurrentWorkflow(
            agents=make_agents(args.base_url, args.agents),
            output_type="final",
            show_dashboard=False,
        )
    elif args.scenario == "moa":
        workflow = MixtureOfAgents(
            agents=make_agents(args.base_url, args.agents),
            aggregator_agent=make_agent(args.base_url, "Aggregator"),
            layers=args.layers,
            output_type="final",
        )
    else:
        raise SystemExit(f"unknown scenario: {args.scenario}")

    start = time.perf_counter()
    workflow.run(TASK)
    return (time.perf_counter() - start) * 1000


def max_rss_mb() -> float:
    rss = resource.getrusage(resource.RUSAGE_SELF).ru_maxrss
    # Bytes on macOS, kilobytes on Linux.
    return rss / (1024 * 1024) if sys.platform == "darwin" else rss / 1024


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scenario", required=True)
    parser.add_argument("--base_url", default="")
    parser.add_argument("--agents", type=int, default=10)
    parser.add_argument("--iterations", type=int, default=10)
    parser.add_argument("--warmup", type=int, default=2)
    parser.add_argument("--layers", type=int, default=3)
    args = parser.parse_args()

    if args.scenario == "noop":
        return
    if args.scenario == "cold":
        args.iterations, args.warmup = 1, 0

    samples = []
    for i in range(args.warmup + args.iterations):
        elapsed_ms = run_once(args)
        if i >= args.warmup:
            samples.append(elapsed_ms)

    print(
        json.dumps(
            {
                "framework": "python-swarms",
                "scenario": args.scenario,
                "samples_ms": samples,
                "max_rss_mb": max_rss_mb(),
            }
        )
    )


if __name__ == "__main__":
    main()
