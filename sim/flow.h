#pragma once

#include <functional>
#include <queue>
#include <random>
#include <utility>
#include <vector>

#include "order_book.h"
#include "types.h"

// Background activity for the simulated market. Each step it cancels limit
// orders whose time is up, then places either a limit order or a small market
// order, and now and then moves the reference price by one tick. Limit orders
// are placed around the reference price, so liquidity keeps refilling near
// the touch.
class OrderFlow {
public:
    OrderFlow(OrderBook& book, unsigned seed) : book_(book), rng_(seed) {}

    void step() {
        ++now_;
        cancel_expired_orders();

        if (pick(0, 99) < limit_percent) {
            place_limit_order();
        } else {
            place_market_order();
        }

        if (pick(0, 99) < drift_percent) {
            reference_ += (pick(0, 1) == 0) ? -1 : 1;
        }
    }

    void run(int steps) {
        for (int i = 0; i < steps; ++i) {
            step();
        }
    }

private:
    static constexpr int limit_percent = 94;
    static constexpr int drift_percent = 1;
    static constexpr int near_percent = 10;
    static constexpr int near_distance = 10;
    static constexpr int max_distance = 400;
    static constexpr int min_life = 400;
    static constexpr int max_life = 1200;

    using Expiry = std::pair<int, OrderId>;

    int pick(int low, int high) {
        return std::uniform_int_distribution<int>(low, high)(rng_);
    }

    void place_limit_order() {
        Side side = (pick(0, 1) == 0) ? Side::Buy : Side::Sell;
        // A few orders sit right next to the reference price. The rest spread far out,
        // which gives the book depth for large orders to eat into.
        Price distance = pick(0, 99) < near_percent ? pick(1, near_distance) : pick(1, max_distance);
        Price price = (side == Side::Buy) ? reference_ - distance : reference_ + distance;
        Quantity quantity = static_cast<Quantity>(pick(1, 10));

        OrderId id = next_id_++;
        book_.add_limit_order(id, side, price, quantity);
        expiries_.push({now_ + pick(min_life, max_life), id});
    }

    void place_market_order() {
        Side side = (pick(0, 1) == 0) ? Side::Buy : Side::Sell;
        Quantity quantity = static_cast<Quantity>(pick(1, 5));
        book_.add_market_order(next_id_++, side, quantity);
    }

    // The order may already have traded, in which case cancel just returns false.
    void cancel_expired_orders() {
        while (!expiries_.empty() && expiries_.top().first <= now_) {
            book_.cancel(expiries_.top().second);
            expiries_.pop();
        }
    }

    OrderBook& book_;
    std::mt19937 rng_;
    Price reference_ = 1000;
    OrderId next_id_ = 1;
    int now_ = 0;
    std::priority_queue<Expiry, std::vector<Expiry>, std::greater<Expiry>> expiries_;
};