#pragma once

#include <algorithm>
#include <cstddef>
#include <limits>
#include <optional>
#include <vector>

#include "types.h"

// A deliberately simple book used only to check OrderBook in the tests.
// Every resting order sits in one vector in arrival order and every
// operation scans it. It is slow, but it is easy to see that it is right.
class ReferenceBook {
public:
    AddResult add_limit_order(OrderId id, Side side, Price price, Quantity quantity) {
        if (quantity == 0 || has_order(id)) {
            return {false, {}};
        }

        AddResult result{true, {}};
        Quantity left = match(id, side, price, quantity, result.trades);
        if (left > 0) {
            orders_.push_back({id, side, price, left});
        }
        return result;
    }

    AddResult add_market_order(OrderId id, Side side, Quantity quantity) {
        if (quantity == 0 || has_order(id)) {
            return {false, {}};
        }

        AddResult result{true, {}};
        Price limit = (side == Side::Buy) ? std::numeric_limits<Price>::max()
                                          : std::numeric_limits<Price>::min();
        match(id, side, limit, quantity, result.trades);
        return result;
    }

    bool cancel(OrderId id) {
        for (std::size_t i = 0; i < orders_.size(); ++i) {
            if (orders_[i].id == id) {
                orders_.erase(orders_.begin() + i);
                return true;
            }
        }
        return false;
    }

    std::optional<Price> best_bid() const {
        std::optional<Price> best;
        for (const Order& order : orders_) {
            if (order.side == Side::Buy && (!best || order.price > *best)) {
                best = order.price;
            }
        }
        return best;
    }

    std::optional<Price> best_ask() const {
        std::optional<Price> best;
        for (const Order& order : orders_) {
            if (order.side == Side::Sell && (!best || order.price < *best)) {
                best = order.price;
            }
        }
        return best;
    }

    std::size_t size() const {
        return orders_.size();
    }

private:
    bool has_order(OrderId id) const {
        for (const Order& order : orders_) {
            if (order.id == id) {
                return true;
            }
        }
        return false;
    }

    // Position of the resting order the incoming one should trade with next,
    // or orders_.size() if there is none. The scan runs in arrival order and
    // only replaces the pick for a strictly better price, so ties go to the
    // earliest order.
    std::size_t next_match(Side side, Price limit) const {
        std::size_t pick = orders_.size();
        for (std::size_t i = 0; i < orders_.size(); ++i) {
            const Order& order = orders_[i];
            if (side == Side::Buy) {
                if (order.side == Side::Sell && order.price <= limit &&
                    (pick == orders_.size() || order.price < orders_[pick].price)) {
                    pick = i;
                }
            } else {
                if (order.side == Side::Buy && order.price >= limit &&
                    (pick == orders_.size() || order.price > orders_[pick].price)) {
                    pick = i;
                }
            }
        }
        return pick;
    }

    Quantity match(OrderId id, Side side, Price limit, Quantity quantity,
                   std::vector<Trade>& trades) {
        while (quantity > 0) {
            std::size_t pick = next_match(side, limit);
            if (pick == orders_.size()) {
                break;
            }

            Order& resting = orders_[pick];
            Quantity filled = std::min(quantity, resting.quantity);
            if (side == Side::Buy) {
                trades.push_back({id, resting.id, resting.price, filled});
            } else {
                trades.push_back({resting.id, id, resting.price, filled});
            }

            quantity -= filled;
            resting.quantity -= filled;
            if (resting.quantity == 0) {
                orders_.erase(orders_.begin() + pick);
            }
        }
        return quantity;
    }

    std::vector<Order> orders_;
};