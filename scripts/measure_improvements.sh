#!/usr/bin/env bash
# Reproduces the figures in docs/benchmarks.md. Run on an idle machine.
set -euo pipefail
cd "$(dirname "$0")/.."

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

build() {
    cmake -S "$1" -B "$2" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF >/dev/null
    cmake --build "$2" --parallel 4 >/dev/null
}

# "Before" is today's code with only the gateway timer put back to 1 ms.
mkdir "$work/source"
cp -R CMakeLists.txt apps include src tests "$work/source"
sed -i.bak 's/microseconds(50);/milliseconds(1);/' "$work/source/src/tcp_gateway.cpp"
if cmp -s src/tcp_gateway.cpp "$work/source/src/tcp_gateway.cpp"; then
    echo "Could not find the gateway timer to change." >&2
    exit 1
fi
build "$work/source" "$work/before" &
before_build=$!
build . "$work/after"
wait "$before_build"

echo "Commit: $(git rev-parse --short HEAD)$(git diff --quiet HEAD || echo ' with uncommitted changes')"
echo "Date: $(date +%F)"
echo "System: $(uname -srm)"
echo "CPU: $(sysctl -n machdep.cpu.brand_string 2>/dev/null || sed -n 's/^model name.*: //p' /proc/cpuinfo | head -1)"
echo "Compiler: $(c++ --version | head -1)"

gateway_runs() {
    local cross_rate=$1 runs=$2 run timer
    echo
    echo "Gateway round trip, $cross_rate% crossing orders, 1,000 commands a run"
    for run in $(seq "$runs"); do
        for timer in before after; do
            printf '  run %s %-6s' "$run" "$timer"
            "$work/$timer/low_latency_exchange_benchmark" --mode gateway --commands 1000 \
                --cross-rate "$cross_rate" --seed 6006 |
                sed -n 's/^ *throughput commands\/s: /  commands\/s /p; s/^ *latency ns /  ns /p' | tr -d '\n'
            echo
        done
    done
}
gateway_runs 0 5
gateway_runs 10 3

idle_gateway() {
    "$1/low_latency_exchange" --gateway 39017 >/dev/null &
    sleep 5
    kill -TERM $!
    wait $!
}
echo
echo "Idle gateway, CPU seconds (user + system) used in 5 seconds"
TIMEFORMAT='%U + %S'
for timer in before after; do
    printf '  %s ' "$timer"
    { time idle_gateway "$work/$timer"; } 2>&1
done

echo
echo "Core matching, 100,000 commands a run"
for run in 1 2 3 4 5; do
    "$work/after/low_latency_exchange_benchmark" --mode core --seed 6006 |
        sed -n 's/^ *throughput commands\/s: /  commands\/s /p; s/^ *latency ns /  ns /p' | tr -d '\n'
    echo
done

echo
TMPDIR="$work" "$work/after/low_latency_exchange_design_comparison"
