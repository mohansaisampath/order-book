#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "flow.h"
#include "order_book.h"
#include "twap.h"

namespace {

constexpr int warmup_steps = 3000;
constexpr int seed_count = 200;
constexpr int slices = 20;
constexpr int steps_between_slices = 50;
constexpr std::size_t depth_levels = 5;
constexpr OrderId parent_id = 1'000'000'000;
const double size_multiples[] = {0.5, 2.0, 8.0};

struct Run {
    double multiple = 0;
    bool twap = false;
    unsigned seed = 0;
    Quantity parent = 0;
    Quantity filled = 0;
    double arrival_mid = 0;
    double average_price = 0;
    double slippage = 0;
};

Run run_one(double multiple, bool twap, unsigned seed) {
    // Each run builds its own book from its seed, so the single order and the
    // TWAP for one seed start from exactly the same market.
    OrderBook book;
    OrderFlow flow(book, seed);
    flow.run(warmup_steps);

    if (!book.best_bid() || !book.best_ask()) {
        std::cerr << "warm-up left an empty side for seed " << seed << "\n";
        std::exit(1);
    }

    Run run;
    run.multiple = multiple;
    run.twap = twap;
    run.seed = seed;
    run.parent = static_cast<Quantity>(std::lround(multiple * book.ask_depth(depth_levels)));
    run.arrival_mid = (*book.best_bid() + *book.best_ask()) / 2.0;

    Execution execution = twap ? run_twap(book, flow, parent_id, run.parent, slices,
                                          steps_between_slices)
                               : run_single(book, parent_id, run.parent);
    run.filled = execution.filled;
    run.average_price = execution.average_price();
    run.slippage = run.average_price - run.arrival_mid;
    return run;
}

void write_csv(const std::string& path, const std::vector<Run>& runs) {
    std::filesystem::path file(path);
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path());
    }

    std::ofstream out(file);
    out << "size_multiple,strategy,seed,parent_qty,filled_qty,arrival_mid,average_price,"
           "slippage_ticks\n";
    out << std::fixed << std::setprecision(3);
    for (const Run& run : runs) {
        out << run.multiple << "," << (run.twap ? "twap" : "single") << "," << run.seed << ","
            << run.parent << "," << run.filled << "," << run.arrival_mid << ","
            << run.average_price << "," << run.slippage << "\n";
    }
}

struct Summary {
    double parent_mean = 0;
    double mean = 0;
    double stdev = 0;
    double p95 = 0;
    int unfilled = 0;
};

Summary summarize(const std::vector<Run>& runs, double multiple, bool twap) {
    std::vector<double> slippage;
    Summary summary;
    for (const Run& run : runs) {
        if (run.multiple != multiple || run.twap != twap) {
            continue;
        }
        slippage.push_back(run.slippage);
        summary.parent_mean += run.parent;
        if (run.filled < run.parent) {
            ++summary.unfilled;
        }
    }

    double n = static_cast<double>(slippage.size());
    summary.parent_mean /= n;
    for (double value : slippage) {
        summary.mean += value;
    }
    summary.mean /= n;

    double squares = 0;
    for (double value : slippage) {
        squares += (value - summary.mean) * (value - summary.mean);
    }
    summary.stdev = std::sqrt(squares / (n - 1));

    std::sort(slippage.begin(), slippage.end());
    std::size_t index = (95 * slippage.size() + 99) / 100 - 1;
    summary.p95 = slippage[index];
    return summary;
}

void print_summary(const std::vector<Run>& runs) {
    std::cout << "Slippage of a market buy, in ticks above the mid price at arrival\n"
              << seed_count << " runs per row, " << slices << " slices, " << steps_between_slices
              << " market steps between slices\n\n";
    std::cout << std::left << std::setw(12) << "size" << std::setw(10) << "strategy"
              << std::right << std::setw(10) << "shares" << std::setw(9) << "mean"
              << std::setw(9) << "stdev" << std::setw(9) << "p95" << std::setw(10)
              << "unfilled" << "\n";
    std::cout << std::fixed << std::setprecision(2);
    for (double multiple : size_multiples) {
        for (bool twap : {false, true}) {
            Summary s = summarize(runs, multiple, twap);
            std::ostringstream label;
            label << multiple << "x depth";
            std::cout << std::left << std::setw(12) << label.str() << std::setw(10)
                      << (twap ? "twap" : "single") << std::right << std::setw(10)
                      << s.parent_mean << std::setw(9) << s.mean << std::setw(9) << s.stdev
                      << std::setw(9) << s.p95 << std::setw(10) << s.unfilled << "\n";
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string csv_path = argc > 1 ? argv[1] : "results/slippage.csv";

    std::vector<Run> runs;
    for (double multiple : size_multiples) {
        for (bool twap : {false, true}) {
            for (int seed = 1; seed <= seed_count; ++seed) {
                runs.push_back(run_one(multiple, twap, static_cast<unsigned>(seed)));
            }
        }
    }

    write_csv(csv_path, runs);
    print_summary(runs);
    std::cout << "\nwrote " << runs.size() << " rows to " << csv_path << "\n";
}