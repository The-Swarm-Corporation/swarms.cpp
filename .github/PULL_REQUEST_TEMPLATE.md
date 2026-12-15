Thank you for contributing to Swarms!

Replace this comment with:
  - Description: a description of the change,
  - Issue: the issue # it fixes (if applicable),
  - Dependencies: any dependencies required for this change,
  - Tag maintainer: for a quicker response, tag the relevant maintainer (see below),
  - Twitter handle: we announce bigger features on Twitter. If your PR gets announced and you'd like a mention, we'll gladly shout you out!

Please make sure your PR is passing linting and testing before submitting. Run `clang-format`, `cpplint --recursive swarms examples` and `ctest --test-dir build` to check this locally. All C++ must follow the Google C++ Style Guide.

See contribution guidelines for more information on how to write/run tests, lint, etc:
https://github.com/The-Swarm-Corporation/swarms.cpp/blob/main/AGENTS.md

If you're adding a new integration, please include:
  1. a test for the integration, preferably unit tests that do not rely on network access,
  2. an example program in `examples/` showing its use.


Maintainer responsibilities:
  - General / Misc / if you don't know who to tag: kye@swarms.world
  - DataLoaders / VectorStores / Retrievers: kye@swarms.world
  - swarms/llm (model router): kye@swarms.world
  - swarms.memory: kye@swarms.world
  - swarms/ structures (agents, workflows): kye@swarms.world

If no one reviews your PR within a few days, feel free to email Kye at kye@swarms.world

See contribution guidelines for more information on how to write/run tests, lint, etc: https://github.com/The-Swarm-Corporation/swarms.cpp/blob/main/AGENTS.md
