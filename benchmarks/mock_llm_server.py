"""An OpenAI-compatible mock LLM server for framework benchmarks.

Both swarms.cpp and Python swarms send their requests here, so model and
network time are identical and only framework overhead differs. Every reply
is the same fixed text after an optional artificial delay.

    python mock_llm_server.py --port 18900 --delay-ms 0

GET /stats returns the number of completions served, so the benchmark can
check that both frameworks did the same amount of work.
"""

import argparse
import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

REPLY = (
    "Free cash flow is driven by operating cash flow, which depends on "
    "revenue growth, margins and working capital, minus capital "
    "expenditure. Forecast each driver separately, then stress-test the "
    "assumptions that move the result most."
)


class Stats:
    """Thread-safe request counter."""

    def __init__(self) -> None:
        self._lock = threading.Lock()
        self._completions = 0

    def increment(self) -> None:
        with self._lock:
            self._completions += 1

    def completions(self) -> int:
        with self._lock:
            return self._completions


def make_handler(delay_seconds: float, stats: Stats):
    """Builds a request handler class bound to one delay and counter."""

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"  # Keep-alive, as real APIs offer.

        def log_message(self, *args) -> None:
            pass

        def _send_json(self, payload: dict) -> None:
            body = json.dumps(payload).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self) -> None:
            self._send_json({"completions": stats.completions()})

        def do_POST(self) -> None:
            request = json.loads(
                self.rfile.read(int(self.headers["Content-Length"]))
            )
            if delay_seconds > 0:
                time.sleep(delay_seconds)
            stats.increment()
            self._send_json(
                {
                    "id": "chatcmpl-bench",
                    "object": "chat.completion",
                    "created": int(time.time()),
                    "model": request.get("model", "mock"),
                    "choices": [
                        {
                            "index": 0,
                            "finish_reason": "stop",
                            "message": {
                                "role": "assistant",
                                "content": REPLY,
                            },
                        }
                    ],
                    "usage": {
                        "prompt_tokens": 50,
                        "completion_tokens": 40,
                        "total_tokens": 90,
                    },
                }
            )

    return Handler


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, required=True)
    parser.add_argument("--delay-ms", type=float, default=0.0)
    args = parser.parse_args()

    ThreadingHTTPServer.request_queue_size = 1024
    ThreadingHTTPServer.daemon_threads = True
    server = ThreadingHTTPServer(
        ("127.0.0.1", args.port),
        make_handler(args.delay_ms / 1000.0, Stats()),
    )
    print(f"ready on {args.port}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
