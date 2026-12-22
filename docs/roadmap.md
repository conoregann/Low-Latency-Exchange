# Roadmap

The matching engine, binary gateway, market data, event log, replay and benchmarks are built and tested. What remains is optional.

## Performance

- Replace the gateway's 50 microsecond outbound polling with a safe wakeup, and measure its idle CPU cost. See [benchmarks](benchmarks.md#evidence-backed-optimisation).
- Record the CPU model with the next benchmark run.

## Protocol

- Add an instrument identifier in a new protocol version, so the gateway can serve more than one symbol.

## Documentation

- Add an architecture diagram image and a short terminal demo.
- Summarise threats and failure modes.
- Write a release checklist.

Any performance change must keep the documented measurement method and pass the full test suite.
