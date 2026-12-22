# Low-Latency Exchange

C++20 exchange simulator. Read [architecture](docs/architecture.md) before changing the engine, queues or gateway.

## Rules

- Keep the matching core deterministic and free of sockets, disk access, logging and locks.
- Use integers for prices and quantities, never floating point.
- Only the matching thread may change an order book. A full queue must never block it.
- Update `docs/protocol.md` or `docs/event_log.md` with any format change.
- Add a test with every behaviour change.

## Checks

- While working, run the affected test: `ctest --preset debug -R low_latency_exchange.<name>`.
- Before finishing, run the full suite once: `ctest --preset debug`.
- For gateway, queue or event log changes, also run the `sanitize` preset.
- Benchmark only for performance work. Report before and after figures using the method in `docs/benchmarks.md`, and keep the change only if it is clearly faster and all tests pass.

## Working style

- Do what was asked. List other worthwhile work at the end and leave it alone.
- Branch from `main` and keep commits small and buildable.
