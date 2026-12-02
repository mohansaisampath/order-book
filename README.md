# order-book

A limit order book matching engine in C++17, plus a small simulator that measures whether splitting a large buy order into equal slices over time (a TWAP) lowers its price impact.

![Slippage of one large market buy versus a 20-slice TWAP in the simulated market](results/slippage.png)

## Build and run

Needs a C++17 compiler (g++ 9 or newer), CMake 3.20 or newer, and Python 3 with matplotlib for the chart only. The engine itself uses only the standard library.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/experiment
./build/bench
python sim/plot.py
```

`experiment` runs the slippage simulation and writes `results/slippage.csv`. `bench` measures throughput and latency. `plot.py` redraws the chart from the CSV. On Windows with MinGW, add `-G Ninja` to the first command and run the programs as `.\build\experiment.exe`.

## How it works

Each side of the book is a `std::map` from price to a level, and each level is a `std::list` of the orders resting at that price, in arrival order. Bids are sorted highest first and asks lowest first, so the best price is always the first entry of its map. A hash map from order id to the order's side, price and list position lets `cancel` find an order without searching.

- **Map for price levels:** the best price has to be found in order, and a map keeps the levels sorted.
- **List per level:** it keeps arrival order, and erasing an order leaves the iterators of all the others valid, which the id index depends on.
- **Hash index by order id:** a cancel is a hash lookup, a map lookup for the level and a list erase. Its cost grows with the log of the number of price levels, not with the number of orders.
- **Integer ticks:** prices and quantities are integers, so comparisons are exact.

## Matching rules

- Best price first. At one price, the earliest order first (price-time priority). A partly filled order keeps its place in the queue.
- A trade happens at the price of the resting order, not the incoming order.
- The unfilled part of a limit order rests at its limit price. The unfilled part of a market order is discarded.
- An order with zero quantity, or with the id of an order that is still resting, is rejected and changes nothing. An id can be reused once its order has traded or been cancelled.

## Testing

`ctest` runs one program with 37 named tests and a randomized comparison.

- The named tests cover matching on both sides, priority, partial fills, cancels, market orders, rejected input, the simulated market and the two execution strategies.
- The randomized test sends 100,000 random limit orders, cancels and market orders on each of 5 seeds to both the engine and a deliberately simple reference book (one vector, linear scans). After every operation it compares the trades, best bid, best ask and size, and checks that the book is never crossed. Prices are limited to 11 values so orders cross often, which gives about 64,000 trades per seed.
- To check that the tests can fail, I broke the engine on purpose in several ways. The randomized test caught bugs the named tests missed, such as dropping an order with one share left.

## Results

### Throughput and latency

`bench` replays 1,000,000 pre-generated operations (60% limit orders, 30% cancels, 10% market orders, prices 95 to 105) against an empty book. Throughput and latency come from separate passes, and latency times every tenth operation.

| | |
| --- | --- |
| Machine | AMD Ryzen 5 7235HS, Windows 11 Home Single Language |
| Compiler and flags | g++ 16.2.0 (MSYS2), CMake Release (`-O3 -DNDEBUG`) |
| Throughput | 3.64 million operations per second (median of three runs; 3.33 to 4.13 across those runs) |
| Latency per operation | p50 300 ns, p99 1,100 ns |
| Resting orders at the end | 37,418 |

The clock ticks every 100 ns and a clock read costs about 100 ns, and that cost is inside every latency figure, so each latency is only accurate to about 100 ns. Each call also returns its trades in a freshly allocated vector.

### Slippage

The simulated market is built from random limit orders placed around a reference price (each one expires after 400 to 1,200 steps), small market orders, and a slow random drift of the reference price. For each seed, a large market buy is sent either all at once or as 20 equal slices with 50 market steps between them, and its average price is compared with the mid price at the moment it started. Order sizes are 0.5, 2 and 8 times the shares resting in the best five ask levels. There are 200 seeds per row, and both strategies start from the same market for each seed.

In the table below, mean, stdev and p95 are the slippage in ticks across the 200 seeds, and shares is the average size of the large order.

```
size        strategy      shares     mean    stdev      p95  unfilled
0.5x depth  single         50.25     3.18     0.97     4.89         0
0.5x depth  twap           50.25     2.25     1.37     4.30         0
2x depth    single        199.90     6.79     1.55     9.99         0
2x depth    twap          199.90     3.94     1.51     6.14         0
8x depth    single        799.60    56.85    25.49   101.88         0
8x depth    twap          799.60    21.95    11.42    44.38         0
```

At 8 times depth the mean slippage was 56.85 ticks for the single order and 21.95 ticks for the TWAP. With no time between slices the TWAP is identical to the single order, so the whole gain comes from the book refilling in between.

At 0.5 times depth the TWAP had the lower mean but a wider spread (standard deviation 1.37 against 0.97), probably because the price can drift between slices.

## Limitations

- Single-threaded and not thread-safe. One instrument per book.
- No order modification, stop orders or fill-or-kill orders. The unfilled part of a market order is discarded.
- The simulated market is a toy. Orders arrive at a steady rate whatever the TWAP does, nobody reacts to a large buyer, and the price drift is symmetric. The results describe this model only.
- The benchmark uses one workload on one machine, with 11 price levels. Real order flow looks different.