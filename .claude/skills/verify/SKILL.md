---
name: verify
description: "Check a change to the exchange by running every test, with the memory and undefined-behaviour checks where they matter, and trying to break it. Use before calling any code change done, but not for docs alone."
---

1. If CMake can't find Boost in a cloud session: `apt-get update && apt-get install -y libboost-all-dev`.
2. `cmake --preset debug && cmake --build --preset debug --parallel && ctest --preset debug`
3. For the gateway, queues or event log, do the same with the `sanitize` preset.
4. Try to break it: a message cut off halfway, a wrong length, a client that stops reading, a full queue, a log cut off mid-record, a cancel for an order that has just filled. Replay the log and compare the digest.
5. Say what you ran and what it showed. Cloud sessions use GCC on Linux and CI uses a Mac, so both compilers get checked.

Don't record benchmarks from a cloud session. The machine is shared, so its figures can't be compared with those in `docs/benchmarks.md`.
