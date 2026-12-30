// Measures the design choices described in docs/improvements.md. Each figure is
// the median of kRuns runs, with the lowest and highest beside it.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <random>
#include <string_view>
#include <thread>
#include <variant>
#include <vector>

#include "low_latency_exchange/benchmark.hpp"
#include "low_latency_exchange/event_log.hpp"
#include "low_latency_exchange/tcp_gateway.hpp"
#include "reference_order_book.hpp"

namespace {

using namespace low_latency_exchange;
using Clock = std::chrono::steady_clock;

constexpr std::size_t kRuns = 5;
constexpr std::size_t kCommands = 100'000;

double nanoseconds_since(Clock::time_point start) {
    return std::chrono::duration<double, std::nano>(Clock::now() - start).count();
}

template <typename Measure>
void report(std::string_view label, Measure measure) {
    std::array<double, kRuns> runs{};
    for (double& run : runs) {
        run = measure();
    }
    std::ranges::sort(runs);
    std::cout << "  " << std::left << std::setw(44) << label << std::right << std::fixed << std::setprecision(1)
              << std::setw(12) << runs[kRuns / 2] << "  (" << runs.front() << " to " << runs.back() << ")\n";
}

// Cancels a random 500 orders from a book of the given size.
template <typename Book>
double cancel_cost(std::size_t resting_orders) {
    Book book;
    std::vector<OrderId> ids;
    for (std::size_t index = 0; index < resting_orders; ++index) {
        const bool buy = index % 2 == 0;
        const auto level = static_cast<std::int64_t>(index / 2 % 32);
        ids.push_back(*OrderId::from_value(index + 1));
        static_cast<void>(book.submit(NewOrder{
            .sequence = *SequenceNumber::from_value(index + 1),
            .order_id = ids.back(),
            .side = buy ? Side::buy : Side::sell,
            .type = OrderType::limit,
            .quantity = *Quantity::from_units(10),
            .limit_price = Price::from_ticks(buy ? 1'000 - level : 1'001 + level),
        }));
    }
    std::ranges::shuffle(ids, std::mt19937_64{6006});
    ids.erase(ids.begin() + 500, ids.end());

    std::size_t cancelled = 0;
    const auto start = Clock::now();
    for (const OrderId id : ids) {
        cancelled += book.cancel(CancelOrder{.sequence = *SequenceNumber::from_value(1), .order_id = id}).accepted();
    }
    const double elapsed = nanoseconds_since(start);
    if (cancelled != ids.size()) {
        std::cerr << "a cancel was rejected\n";
        std::exit(1);
    }
    return elapsed / static_cast<double>(ids.size());
}

class MutexQueue {
  public:
    bool try_push(const InboundMessage& message) {
        const std::scoped_lock lock(mutex_);
        if (messages_.size() == InboundQueue::capacity()) {
            return false;
        }
        messages_.push_back(message);
        return true;
    }
    bool try_pop(InboundMessage& message) {
        const std::scoped_lock lock(mutex_);
        if (messages_.empty()) {
            return false;
        }
        message = messages_.front();
        messages_.pop_front();
        return true;
    }

  private:
    std::mutex mutex_;
    std::deque<InboundMessage> messages_;
};

// Moves messages from one thread to another as fast as the queue allows.
template <typename Queue>
double handoff_cost() {
    constexpr std::uint64_t kMessages = 2'000'000;
    const auto queue = std::make_unique<Queue>();
    const auto start = Clock::now();
    std::thread producer([&] {
        for (std::uint64_t id = 1; id <= kMessages; ++id) {
            while (!queue->try_push(InboundMessage{.session_id = id})) {
                std::this_thread::yield();
            }
        }
    });
    InboundMessage message;
    for (std::uint64_t id = 1; id <= kMessages; ++id) {
        while (!queue->try_pop(message)) {
            std::this_thread::yield();
        }
        if (message.session_id != id) {
            std::cerr << "queue lost or reordered a message\n";
            std::exit(1);
        }
    }
    producer.join();
    return nanoseconds_since(start) / static_cast<double>(kMessages);
}

struct EngineRun {
    double nanoseconds_per_command = 0;
    MarketDataMetrics market_data;
};

// Runs the workload through the engine with a market-data reader that either
// keeps up or never reads.
EngineRun run_engine(const std::vector<WorkloadCommand>& workload, bool reader_active) {
    const auto inbound = std::make_unique<InboundQueue>();
    const auto outbound = std::make_unique<OutboundQueue>();
    const auto market_data = std::make_unique<MarketDataQueue>();
    MarketDataFeed feed(*market_data);
    MatchingEngineService engine(*inbound, *outbound, &feed);
    std::atomic<bool> running{true};
    std::thread reader([&] {
        MarketDataPublisher publisher(*market_data);
        MarketDataBook book;
        while (reader_active && running.load(std::memory_order_relaxed)) {
            static_cast<void>(publisher.publish_available(book));
        }
    });

    OutboundMessage ignored;
    const auto start = Clock::now();
    for (const auto& item : workload) {
        static_cast<void>(inbound->try_push(InboundMessage{.session_id = 1, .command = item.command}));
        static_cast<void>(engine.process_one());
        while (outbound->try_pop(ignored)) {
        }
    }
    const double elapsed = nanoseconds_since(start);
    running.store(false, std::memory_order_relaxed);
    reader.join();
    return {elapsed / static_cast<double>(workload.size()), feed.metrics()};
}

bool check_replay(const std::vector<WorkloadCommand>& workload) {
    const auto path = std::filesystem::temp_directory_path() / "lx_design_comparison.lxlg";
    OrderBook live;
    std::size_t accepted = 0;
    {
        EventLogWriter writer(path);
        for (const auto& item : workload) {
            const bool ok = std::holds_alternative<NewOrder>(item.command)
                                ? live.submit(std::get<NewOrder>(item.command)).accepted()
                                : live.cancel(std::get<CancelOrder>(item.command)).accepted();
            if (ok) {
                ++accepted;
                if (!writer.append(item.command)) {
                    return false;
                }
            }
        }
        if (!writer.flush()) {
            return false;
        }
    }
    const auto start = Clock::now();
    const ReplayResult replay = replay_event_log(path);
    const double elapsed = nanoseconds_since(start);
    std::filesystem::remove(path);
    const bool same = replay.succeeded() && replay.replayed_commands == accepted &&
                      replay.state_digest == live.state_digest();
    std::cout << "\nReplay\n  " << replay.replayed_commands << " commands in " << elapsed / 1e6
              << " ms, state digest " << (same ? "matches" : "DIFFERS") << '\n';
    return same;
}

}  // namespace

int main() {
    std::cout << "Cancel cost, ns per cancel: median (range)\n";
    for (const std::size_t orders : {std::size_t{1'000}, std::size_t{10'000}, std::size_t{30'000}}) {
        std::cout << " " << orders << " resting orders\n";
        report("scan every order", [&] { return cancel_cost<test::ReferenceOrderBook>(orders); });
        report("indexed book", [&] { return cancel_cost<OrderBook>(orders); });
    }

    std::cout << "\nThread handoff, ns per message: median (range)\n";
    report("mutex and deque", handoff_cost<MutexQueue>);
    report("lock-free queue", handoff_cost<InboundQueue>);

    const auto workload = make_workload({.command_count = kCommands, .seed = 6006});
    std::cout << "\nMatching with market data, ns per command: median (range)\n";
    for (const bool reader_active : {true, false}) {
        MarketDataMetrics metrics;
        report(reader_active ? "reader keeps up" : "reader never reads", [&] {
            const EngineRun run = run_engine(workload, reader_active);
            metrics = run.market_data;
            return run.nanoseconds_per_command;
        });
        std::cout << "    last run: " << metrics.published_events << " published, " << metrics.dropped_events
                  << " dropped and counted, of " << kCommands << '\n';
    }

    return check_replay(workload) ? 0 : 1;
}
