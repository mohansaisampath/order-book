#pragma once

#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

#include "types.h"

class OrderBook {
public:
    OrderBook() = default;

    // The index holds iterators into this book's own lists, so a copy would
    // point into the original. A book is built in place and never copied.
    OrderBook(const OrderBook&) = delete;
    OrderBook& operator=(const OrderBook&) = delete;
    AddResult add_limit_order(OrderId id, Side side, Price price, Quantity quantity);
    AddResult add_market_order(OrderId id, Side side, Quantity quantity);
    bool cancel(OrderId id);

    std::optional<Price> best_bid() const;
    std::optional<Price> best_ask() const;
    std::size_t size() const;
    std::size_t ask_depth(std::size_t levels) const;

private:
    // A list keeps arrival order, and erasing one order leaves the iterators
    // of all the others valid. Cancel depends on both.
    using Level = std::list<Order>;

    struct Location {
        Side side;
        Price price;
        Level::iterator position;
    };
    bool can_accept(OrderId id, Quantity quantity) const;
    // Trades the order against the opposite side and returns what is left of it.
    Quantity match_order(OrderId id, Side side, Price limit, Quantity quantity,
                         std::vector<Trade>& trades);

    // The same loop for either side. Only the type of the opposite book differs.
    template <typename Book>
    Quantity match_against(Book& opposite, OrderId id, Side side, Price limit,
                           Quantity quantity, std::vector<Trade>& trades);

    void rest_order(OrderId id, Side side, Price price, Quantity quantity);

    std::map<Price, Level, std::greater<Price>> bids_;
    std::map<Price, Level> asks_;
    std::unordered_map<OrderId, Location> index_;
};