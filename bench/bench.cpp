#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <vector>

#include "order_book.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr int operation_count = 1'000'000;
constexpr int sample_every = 10;
constexpr int run_count = 3;

enum class Kind { Limit, Cancel, Market };

struct Operation {
    Kind kind;
    Side side;
    OrderId id;
    Price price;
    Quantity quantity;
};

std::int64_t nanoseconds(Clock::duration duration) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
}

double median(std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values[values.size() / 2];
}

// Builds the whole workload up front, so generating it is never timed.
std::vector<Operation> make_operations() {
    std::mt19937 rng(1);
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> coin(0, 1);
    std::uniform_int_distribution<Price> price_pick(95, 105);
    std::uniform_int_distribution<Quantity> quantity_pick(1, 10);

    std::vector<Operation> operations;
    operations.reserve(operation_count);
    OrderId next_id = 1;

    for (int i = 0; i < operation_count; ++i) {
        int kind = percent(rng);
        Side side = coin(rng) == 0 ? Side::Buy : Side::Sell;
        Quantity quantity = quantity_pick(rng);

        if (kind < 60) {
            operations.push_back({Kind::Limit, side, next_id++, price_pick(rng), quantity});
        } else if (kind < 90) {
            OrderId target = std::uniform_int_distribution<OrderId>(1, next_id)(rng);
            operations.push_back({Kind::Cancel, side, target, 0, 0});
        } else {
            operations.push_back({Kind::Market, side, next_id++, 0, quantity});
        }
    }
    return operations;
}

// Runs one operation and returns a number that depends on the result, so the
// compiler cannot throw the call away. Trades and successful cancels count.
std::size_t apply(OrderBook& book, const Operation& op) {
    switch (op.kind) {
        case Kind::Limit:
            return book.add_limit_order(op.id, op.side, op.price, op.quantity).trades.size();
        case Kind::Market:
            return book.add_market_order(op.id, op.side, op.quantity).trades.size();
        case Kind::Cancel:
            return book.cancel(op.id) ? 1 : 0;
    }
    return 0;
}

struct Result {
    double operations_per_second = 0;
    double p50_ns = 0;
    double p99_ns = 0;
    std::size_t checksum = 0;
    std::size_t resting_at_end = 0;
};

Result run_once(const std::vector<Operation>& operations) {
    Result result;

    // Pass 1, throughput: the only thing inside the timed region is the loop.
    {
        OrderBook book;
        std::size_t checksum = 0;
        auto start = Clock::now();
        for (const Operation& op : operations) {
            checksum += apply(book, op);
        }
        auto stop = Clock::now();

        double seconds = std::chrono::duration<double>(stop - start).count();
        result.operations_per_second = static_cast<double>(operations.size()) / seconds;
        result.checksum = checksum;
        result.resting_at_end = book.size();
    }

    // Pass 2, latency: a fresh book, timing every tenth operation on its own.
    {
        OrderBook book;
        std::vector<std::int64_t> samples;
        samples.reserve(operations.size() / sample_every);

        for (std::size_t i = 0; i < operations.size(); ++i) {
            if (i % sample_every != 0) {
                apply(book, operations[i]);
                continue;
            }
            auto start = Clock::now();
            apply(book, operations[i]);
            auto stop = Clock::now();
            samples.push_back(nanoseconds(stop - start));
        }

        std::sort(samples.begin(), samples.end());
        result.p50_ns = static_cast<double>(samples[samples.size() / 2]);
        result.p99_ns = static_cast<double>(samples[samples.size() * 99 / 100]);
    }
    return result;
}

// The smallest step the clock can show, and what two back-to-back reads cost.
// Latencies near these values are mostly the clock, not the book.
void print_timer_info() {
    std::int64_t tick = std::numeric_limits<std::int64_t>::max();
    for (int i = 0; i < 1000; ++i) {
        auto first = Clock::now();
        auto next = first;
        while (next == first) {
            next = Clock::now();
        }
        tick = std::min(tick, nanoseconds(next - first));
    }

    std::vector<double> gaps;
    for (int i = 0; i < 100000; ++i) {
        auto first = Clock::now();
        auto second = Clock::now();
        gaps.push_back(static_cast<double>(nanoseconds(second - first)));
    }

    std::cout << "clock tick " << tick << " ns, back-to-back read cost (median) " << median(gaps)
              << " ns\n";
}

}  // namespace

int main() {
#ifndef NDEBUG
    std::cerr << "warning: this is not an optimized build, so the numbers mean little\n";
#endif

    std::vector<Operation> operations = make_operations();
    std::cout << operation_count << " operations: 60% limit, 30% cancel, 10% market, prices 95 to "
              << "105\n";
    print_timer_info();
    std::cout << "\n" << std::fixed << std::setprecision(2);

    std::vector<Result> results;
    for (int run = 1; run <= run_count; ++run) {
        results.push_back(run_once(operations));
        const Result& r = results.back();
        std::cout << "run " << run << ": " << r.operations_per_second / 1e6 << " M ops/s, p50 "
                  << std::setprecision(0) << r.p50_ns << " ns, p99 " << r.p99_ns << " ns\n"
                  << std::setprecision(2);
        if (r.checksum != results.front().checksum ||
            r.resting_at_end != results.front().resting_at_end) {
            std::cerr << "runs disagree, something is not deterministic\n";
            return 1;
        }
    }

    std::vector<double> rates, p50s, p99s;
    for (const Result& r : results) {
        rates.push_back(r.operations_per_second);
        p50s.push_back(r.p50_ns);
        p99s.push_back(r.p99_ns);
    }
    std::cout << "\nmedian: " << median(rates) / 1e6 << " M ops/s, p50 " << std::setprecision(0)
              << median(p50s) << " ns, p99 " << median(p99s) << " ns\n";
    std::cout << "trades and successful cancels counted: " << results.front().checksum
              << ", resting orders at the end: " << results.front().resting_at_end << "\n";
}