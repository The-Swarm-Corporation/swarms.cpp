# AGENTS.md

Instructions for every coding agent (and human) working in this repository.

swarms.cpp is a minimal C++20 implementation of the
[swarms](https://github.com/kyegomez/swarms) multi-agent framework: a
RouteHub-style model router (`swarms/llm.h`), `Agent`, `Conversation`,
`SequentialWorkflow`, `ConcurrentWorkflow` and `MixtureOfAgents`.

## The rule

**All C++ in this repository follows the
[Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html).
No exceptions, no "just this once".** When the guide and a habit disagree, the
guide wins. When the guide is silent, match the code around you. The sections
below condense the parts of the guide this codebase relies on most, plus the
project conventions built on top of it. Read the full guide when in doubt.

Three tools enforce the mechanical parts, and a change is not done until all
three are clean:

| Tool | Enforces | Config |
|---|---|---|
| `clang-format` | All whitespace and layout | `.clang-format` (`BasedOnStyle: Google`) |
| `cpplint` | Naming, headers, includes, casts, `explicit`, ... | `CPPLINT.cfg` |
| The compiler | `-Wall -Wextra -Wpedantic`, zero warnings | `CMakeLists.txt` |

## Build, test, lint

```bash
brew install cmake clang-format curl   # or apt install cmake clang-format libcurl4-openssl-dev
pip install cpplint

cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
ctest --test-dir build --output-on-failure     # or ./build/swarms_test

clang-format -i swarms/*.h swarms/*.cc swarms/testing/*.h examples/*.cc
cpplint --recursive swarms examples
```

Anything touching threads (`Agent::Run`, `RunAgentsConcurrently`, the provider
registry) must also pass under ThreadSanitizer:

```bash
cmake -S . -B build-tsan -DCMAKE_CXX_FLAGS=-fsanitize=thread
cmake --build build-tsan -j && ./build-tsan/swarms_test --gtest_repeat=20
```

Tests never touch the network. Use `FakeLlm` (`swarms/testing/fake_llm.h`),
`CompletionRequest::mock_response` or `RegisterProvider` instead.

## Layout

```
swarms/
  status.h          Status / StatusOr: errors without exceptions
  json.h            The JSON value type used for every request and response
  http.h            libcurl POST, thread-safe
  providers.h       Provider table + model-string routing ("groq/llama-3")
  wire_format.h     OpenAI <-> Anthropic request/response translation
  llm.h             Completion(): the one call that reaches every provider
  conversation.h    Message history + OutputType formatting
  agent.h           Agent
  multi_agent_exec.h  RunAgentsConcurrently, ValidateAgents
  sequential_workflow.h, concurrent_workflow.h, mixture_of_agents.h
  swarms.h          Umbrella header
  *_test.cc         GoogleTest tests, next to the code they test
  testing/          Test-only helpers
examples/           One runnable program per feature
benchmarks/         swarms.cpp vs Python swarms, against a mock LLM server
```

## The style guide, condensed

### Language

- Target **C++20**. No C++23 features, no compiler extensions.
- **No exceptions.** Do not `throw`, and do not write code that relies on
  catching. Every fallible function returns `Status` or `StatusOr<T>`.
- No RTTI tricks (`dynamic_cast`, `typeid`) to make decisions.
- Avoid macros. If one is truly needed, name it `SWARMS_ALL_CAPS`.

### Files and headers

- Sources are `.cc`, headers are `.h`, file names are `lower_snake_case`.
- Every header has a guard named after its path:
  `swarms/agent.h` -> `SWARMS_AGENT_H_`, closed with `#endif  // SWARMS_AGENT_H_`.
- Headers are self-contained: they compile on their own and include what they
  use. Do not rely on transitive includes.
- Include order, each group separated by a blank line:
  1. The related header (`swarms/agent.h` in `agent.cc`)
  2. C system headers (`<curl/curl.h>`, `<stdlib.h>`)
  3. C++ standard library headers
  4. Other libraries' headers (`"gtest/gtest.h"`)
  5. This project's headers, by full path (`"swarms/status.h"`)
- Never use `..` or `.` in include paths.
- Every file starts with the license header:

  ```cpp
  // Copyright 2026 Swarms Corporation.
  // SPDX-License-Identifier: Apache-2.0
  ```

### Naming

| Thing | Style | Example |
|---|---|---|
| Files | `lower_snake_case.cc` / `.h` | `mixture_of_agents.cc` |
| Types, classes, structs, enums, aliases | `PascalCase` | `CompletionRequest` |
| Functions | `PascalCase` | `ResolveModel()` |
| Accessors and mutators | `snake_case` | `name()`, `set_name()` |
| Variables and parameters | `snake_case` | `max_loops` |
| Class data members | `snake_case_` with trailing underscore | `memory_` |
| Struct data members | `snake_case`, no underscore | `agent_name` |
| Constants and enumerators | `kPascalCase` | `kMaxDepth`, `StatusCode::kOk` |
| Namespaces | `snake_case` | `swarms` |
| Macros | `SWARMS_ALL_CAPS` (avoid) | |

Treat acronyms as words: `OpenAi`, `Http`, `Json`, `Llm` (never `OpenAI`,
`HTTP`, `JSON`). Names say what a thing is, without abbreviations a newcomer
would have to guess: `retry_after_seconds`, not `ra`.

### Formatting

clang-format decides, so do not hand-format against it. For reference: 80
columns, 2-space indents, `public:` indented one space, and wrapped
continuation lines indented 4 spaces. When clang-format would split a string
or comment in an ugly place, rewrite the text so it fits.

### Comments

- Every header begins with a comment saying what lives in it, when that is not
  obvious from the file name.
- Every class has a comment with what it is for, a short usage example, its
  copyability, and its thread-safety ("Thread-safe", "Thread-compatible").
- Every public function has a comment saying what it does, what it returns,
  and which status codes it can fail with. Describe behavior, not
  implementation.
- Data members guarded by a mutex say so: `Conversation memory_;  // Guarded by mu_.`
- Comments in `.cc` files explain *why*, never restate *what*.
- Complete sentences, proper punctuation, `code` in backticks.
- `// TODO(username): ...` for known gaps. Never leave commented-out code.

### Classes and structs

- `struct` for passive data with public fields and no invariants (configs,
  requests, responses). `class` for anything with behavior or invariants.
- Mark single-argument constructors and conversion operators `explicit`.
  The only implicit conversions in this codebase are the documented ones in
  `StatusOr<T>` and `Json`, where the types are interchangeable, each marked
  `// NOLINT(runtime/explicit)`.
- Every class states its copy and move semantics in its public interface:
  either `= default` both copy and move, or `= delete` the copy operations.
  `Agent` is not copyable or movable; workflows refer to agents by pointer.
- Data members are `private` and end in `_`. Use `const` members for values
  fixed at construction (`const AgentConfig config_;`).
- Use `override` (or `final`) on every overriding function, never `virtual`
  alongside it.
- Prefer composition to inheritance. Inheritance is `public` only.

### Errors: `Status` and `StatusOr`

- Return `Status` from functions that can fail and produce nothing, and
  `StatusOr<T>` from functions that produce a `T`.
- Check `ok()` before every `*value`, `->` or `.value()`. Accessing an error
  `StatusOr` aborts the program.
- Never drop a `Status` silently. Return it, handle it, or explain in a
  comment why it is safe to ignore.
- Pick the most specific canonical code (`kInvalidArgument` for bad input,
  `kUnauthenticated` for a missing key, `kResourceExhausted` for a 429, ...).
- Add context as errors move up: `agent "Writer": groq/llama-3: HTTP 429: ...`.
  Never put API keys or message content in an error.

### Ownership and lifetimes

- `std::unique_ptr` for exclusive ownership. `std::shared_ptr` only when
  ownership is truly shared, with a comment saying why.
- Raw pointers and references never own. A non-owning pointer member gets a
  comment stating who owns the object and how long it must live
  (`// Not owned: each must outlive the workflow.`).
- Pass small or cheap types by value, read-only strings as `std::string_view`,
  read-only objects as `const T&`, and values you will store by value plus
  `std::move`.

### Functions

- Prefer return values to output parameters. When an output parameter is
  unavoidable, it is a pointer and comes after all inputs.
- Keep functions short (roughly 40 lines). When one grows, split it into
  well-named helpers in an unnamed namespace.
- Default arguments are allowed only on non-virtual functions, and only with a
  value that never changes. When in doubt, overload.
- `constexpr` for compile-time constants, `const` for everything that does not
  change.

### Types

- Use `int` for integers. Use `int64_t` when a value may exceed 2^31. Use
  `size_t` only where the standard library hands you one (`.size()`).
- Do not use unsigned types to say "never negative".
- `auto` only when it makes the code clearer (iterators, obvious
  `make_unique` results, structured bindings), never to avoid typing a type
  the reader needs.
- `nullptr`, never `NULL` or `0`. `static_cast` and friends, never C casts.
- `std::optional<T>` for "maybe a value", not sentinel values.

### Static and global state

- Objects with static storage duration must be trivially destructible:
  `constexpr` arrays of `std::string_view` are fine, a global `std::string`,
  `std::map` or smart pointer is not.
- For a non-trivial singleton, leak a function-local static:

  ```cpp
  ProviderRegistry& Registry() {
    static ProviderRegistry* const kRegistry = new ProviderRegistry();
    return *kRegistry;
  }
  ```

- Implementation details go in an unnamed namespace in the `.cc` file. Never
  `using namespace` anything.

### Concurrency

- Every class documents its thread-safety. Default to thread-compatible
  (like `std::vector`); make a class thread-safe only when it is shared across
  threads by design.
- Guard shared state with `std::mutex` and `std::lock_guard`, and comment
  which members each mutex guards.
- Do not hold a lock while calling user code you do not control, except where
  serialization is the documented contract (`Agent::Run`).
- Join every thread or future you start before the objects it uses go away.

### Lambdas

- Capture explicitly (`[agent, task]`) when a lambda may outlive the current
  scope, such as one passed to `std::async` or `RegisterProvider`.
- `[&]` only for lambdas that clearly finish before the enclosing scope ends.
- Never capture `this` implicitly.

### Tests

- GoogleTest. `foo_test.cc` lives next to `foo.cc`.
- Test names read as sentences: `TEST(AgentTest, RemembersEarlierTasks)`.
- Tests are hermetic: no network, no API keys, no reliance on test order.
- Test behavior through the public interface; one behavior per test.
- New code ships with tests. A bug fix ships with a test that fails without
  the fix.

## Beautiful code, beyond the guide

The guide makes code consistent. These make it a pleasure to read:

1. **Read like prose.** `if (!reply.ok()) return reply.status();` should be
   understood without a comment. Name things after what they mean, not how
   they are stored.
2. **Small surfaces.** Expose the least API that does the job. A new public
   function needs a reason; a new public field needs a comment.
3. **One way to do it.** Reuse `Completion`, `Conversation`, `FormatOutput`
   and `RunAgentsConcurrently` instead of growing parallel versions.
4. **Configs, not constructor soup.** Public types take a config struct,
   built with C++20 designated initializers in field order:

   ```cpp
   swarms::Agent writer({
       .agent_name = "Writer",
       .system_prompt = "You write clearly.",
       .model_name = "gpt-4o-mini",
   });
   ```

5. **Boring is good.** No template metaprogramming, operator overloading or
   clever tricks unless they remove real complexity. The obvious version wins.
6. **Delete freely.** Dead code, unused parameters and speculative options
   go. Minimal is a feature of this project.
7. **Examples in headers.** Every public type's comment shows a few lines of
   real usage. If the example is awkward to write, the API is wrong.
8. **Leave it better.** When you touch a file, fix what is wrong nearby, in
   the same style.

## Project conventions

- `Completion()` is the only code that talks to a model provider. Agents and
  workflows never build HTTP requests themselves.
- A new OpenAI-compatible provider is one row in `kProviders`
  (`swarms/providers.cc`) plus a routing test in `providers_test.cc`. A
  provider with its own wire format gets a builder and a parser in
  `wire_format.cc`, tested without a network.
- Model strings follow RouteHub and litellm: `"<provider>/<model>"`, or a
  well-known bare name (`gpt-*`, `claude-*`, `gemini-*`, ...).
- Workflows take `std::vector<Agent*>` and never own agents. Each `Run`
  starts a fresh `Conversation`; results come back as `StatusOr<std::string>`
  in the configured `OutputType`.
- Never log or print API keys or message content from library code. Verbose
  output names the provider, model, attempt and timing only.
- Keep the dependency list at libcurl and the standard library. GoogleTest is
  for tests only.

## Before you call a change done

- [ ] Builds with zero warnings.
- [ ] `swarms_test` passes, and passes under TSan if threads are involved.
- [ ] `clang-format` leaves no diff and `cpplint --recursive swarms examples`
      reports nothing.
- [ ] New public API has comments with a usage example, plus tests.
- [ ] The README still matches the code.
