#pragma once

#include <cstdint>

#include "flow.h"
#include "order_book.h"
#include "types.h"

// What a parent order paid in total: shares filled and the sum of price * quantity.
struct Execution {
    Quantity filled = 0;
    std::int64_t cost = 0;

    double average_price() const {
        return filled == 0 ? 0.0 : static_cast<double>(cost) / filled;
    }
};

inline void record_fills(Execution& execution, const AddResult& result) {
    for (const Trade& trade : result.trades) {
        execution.filled += trade.quantity;
        execution.cost += trade.price * static_cast<Price>(trade.quantity);
    }
}

// Sends the whole parent order at once as a single market buy.
inline Execution run_single(OrderBook& book, OrderId id, Quantity parent) {
    Execution execution;
    record_fills(execution, book.add_market_order(id, Side::Buy, parent));
    return execution;
}

// Cuts the parent order into equal slices and sends one market buy per slice.
// The background flow keeps running between slices, so the book can refill.
inline Execution run_twap(OrderBook& book, OrderFlow& flow, OrderId first_id, Quantity parent,
                          int slices, int steps_between) {
    Execution execution;
    Quantity base = parent / slices;
    Quantity extra = parent % slices;

    for (int i = 0; i < slices; ++i) {
        if (i > 0) {
            flow.run(steps_between);
        }
        // The first few slices take one extra share so the pieces add up to the parent.
        Quantity slice = base + (static_cast<Quantity>(i) < extra ? 1 : 0);
        if (slice > 0) {
            record_fills(execution, book.add_market_order(first_id + i, Side::Buy, slice));
        }
    }
    return execution;
}