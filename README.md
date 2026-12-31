# Low-Latency Exchange

A C++20 exchange simulator with a deterministic limit order book, a binary TCP gateway, market data and event replay. It is a learning project, not a trading system.

```text
client → TCP gateway → bounded queue → matching engine → market data
                                                      → event log → replay
```

- **Deterministic matching.** One thread owns the order book, with no locks, sockets or disk access. Prices are integers.
- **Bounded queues.** Slow clients, subscribers and disks never block matching. Drops are counted, never hidden.
- **Checked against a second book.** Randomised tests compare every result with a simple reference implementation.
- **Replayable.** A log of accepted commands rebuilds the same book and state digest.

## Results

| Mode | Commands per second | 99% within |
| --- | ---: | ---: |
| Matching only | 4,908,367 | 1,024 ns |
| Through the local TCP gateway | 5,280 | 524 µs |

These are local development figures. [Benchmarks](docs/benchmarks.md) explains the method and limits.

## Build and test

Requires CMake 3.25+, a C++20 compiler, Make and Boost 1.70+. On macOS, the presets use the SDK inside `/Applications/Xcode.app`.

```sh
cmake --preset debug
cmake --build --preset debug --parallel
ctest --preset debug
```

Use the `release` preset for benchmarks and `sanitize` for address and undefined-behaviour checks.

## Run

Start the gateway on port 9000 and record accepted commands. Stop it with `Ctrl-C`.

```sh
./out/build/debug/low_latency_exchange --gateway 9000 /tmp/orders.lxlg
```

Rebuild the book from that log:

```sh
./out/build/debug/low_latency_exchange_replay /tmp/orders.lxlg
```

The port and log path are optional. The gateway listens on every IPv4 interface without authentication, so run it on a trusted network.

## Documentation

| Read | To learn |
| --- | --- |
| [Architecture](docs/architecture.md) | How the parts fit together and how they are tested |
| [Protocol](docs/protocol.md) | The binary message format |
| [Event log](docs/event_log.md) | The log format and replay rules |
| [Benchmarks](docs/benchmarks.md) | How to measure, and recorded results |
| [Roadmap](docs/roadmap.md) | What could come next |

[Security](SECURITY.md) · [MIT licence](LICENSE)
