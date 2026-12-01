#include <cstdlib>
#include <iostream>
#include <cstdlib>
#include <iostream>
#include <random>
#include <string>
#include <type_traits>
#include "flow.h"
#include "order_book.h"
#include "reference_book.h"
#include "twap.h"
#include "order_book.h"

#define CHECK(condition)                                                   \
    do {                                                                   \
        if (!(condition)) {                                                \
            std::cerr << __FILE__ << ":" << __LINE__                       \
                      << " check failed: " << #condition << "\n";          \
            std::exit(1);                                                  \
        }                                                                  \
    } while (0)
static_assert(!std::is_copy_constructible<OrderBook>::value, "OrderBook must not be copyable");
static_assert(!std::is_copy_assignable<OrderBook>::value, "OrderBook must not be copyable");
namespace {
Trade trade(OrderId buy_id, OrderId sell_id, Price price, Quantity quantity) {
    return {buy_id, sell_id, price, quantity};
}

bool crossed(const OrderBook& book) {
    auto bid = book.best_bid();
    auto ask = book.best_ask();
    return bid && ask && *bid >= *ask;
}
void empty_book_has_no_best_prices() {
    OrderBook book;
    CHECK(!book.best_bid().has_value());
    CHECK(!book.best_ask().has_value());
    CHECK(book.size() == 0);
}

void resting_orders_set_best_prices() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 10);
    book.add_limit_order(2, Side::Buy, 99, 5);
    book.add_limit_order(3, Side::Sell, 101, 10);
    book.add_limit_order(4, Side::Sell, 102, 5);

    CHECK(book.best_bid() == 100);
    CHECK(book.best_ask() == 101);
    CHECK(book.size() == 4);
}

void cancelling_best_bid_promotes_next_level() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 10);
    book.add_limit_order(2, Side::Buy, 99, 5);

    CHECK(book.cancel(1));
    CHECK(book.best_bid() == 99);
    CHECK(book.size() == 1);
}

void cancelling_unknown_id_returns_false() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 10);

    CHECK(!book.cancel(42));
    CHECK(book.size() == 1);
}

void cancelling_last_order_at_a_price_removes_the_level() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 10);
    book.add_limit_order(2, Side::Sell, 101, 5);

    CHECK(book.cancel(1));
    CHECK(book.best_ask() == 101);
    CHECK(book.cancel(2));
    CHECK(!book.best_ask().has_value());
    CHECK(!book.cancel(2));
    CHECK(book.size() == 0);
}
void non_crossing_orders_do_not_trade() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    AddResult result = book.add_limit_order(2, Side::Buy, 100, 5);

    CHECK(result.accepted);
    CHECK(result.trades.empty());
    CHECK(book.size() == 2);
}

void full_fill_removes_the_resting_order() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    AddResult result = book.add_limit_order(2, Side::Buy, 101, 5);

    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(2, 1, 101, 5));
    CHECK(!book.best_ask().has_value());
    CHECK(!book.best_bid().has_value());
    CHECK(book.size() == 0);
}

void partial_fill_rests_the_remainder() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 4);
    AddResult result = book.add_limit_order(2, Side::Buy, 101, 10);

    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(2, 1, 101, 4));
    CHECK(!book.best_ask().has_value());
    CHECK(book.best_bid() == 101);
    CHECK(book.size() == 1);
}

void trade_happens_at_the_resting_price() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    AddResult result = book.add_limit_order(2, Side::Buy, 105, 5);

    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0].price == 101);
}

void earlier_order_at_a_price_fills_first() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    book.add_limit_order(2, Side::Sell, 101, 5);
    AddResult result = book.add_limit_order(3, Side::Buy, 101, 5);

    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(3, 1, 101, 5));
    CHECK(!book.cancel(1));
    CHECK(book.cancel(2));
}

void partially_filled_order_keeps_its_place_in_the_queue() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    book.add_limit_order(2, Side::Sell, 101, 5);

    AddResult first = book.add_limit_order(3, Side::Buy, 101, 3);
    CHECK(first.trades.size() == 1);
    CHECK(first.trades[0] == trade(3, 1, 101, 3));

    AddResult second = book.add_limit_order(4, Side::Buy, 101, 4);
    CHECK(second.trades.size() == 2);
    CHECK(second.trades[0] == trade(4, 1, 101, 2));
    CHECK(second.trades[1] == trade(4, 2, 101, 2));
}

void buy_walks_up_the_asks() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    book.add_limit_order(2, Side::Sell, 101, 3);
    book.add_limit_order(3, Side::Sell, 102, 4);

    AddResult result = book.add_limit_order(4, Side::Buy, 102, 10);
    CHECK(result.trades.size() == 3);
    CHECK(result.trades[0] == trade(4, 1, 101, 5));
    CHECK(result.trades[1] == trade(4, 2, 101, 3));
    CHECK(result.trades[2] == trade(4, 3, 102, 2));
    CHECK(book.best_ask() == 102);
    CHECK(!book.best_bid().has_value());
    CHECK(book.size() == 1);

    // Order 3 had 2 left, so a buy of 2 clears the book.
    AddResult rest = book.add_limit_order(5, Side::Buy, 102, 2);
    CHECK(rest.trades.size() == 1);
    CHECK(rest.trades[0] == trade(5, 3, 102, 2));
    CHECK(book.size() == 0);
}

void sell_walks_down_the_bids() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 5);
    book.add_limit_order(2, Side::Buy, 100, 3);
    book.add_limit_order(3, Side::Buy, 99, 4);

    AddResult result = book.add_limit_order(4, Side::Sell, 99, 10);
    CHECK(result.trades.size() == 3);
    CHECK(result.trades[0] == trade(1, 4, 100, 5));
    CHECK(result.trades[1] == trade(2, 4, 100, 3));
    CHECK(result.trades[2] == trade(3, 4, 99, 2));
    CHECK(book.best_bid() == 99);
    CHECK(!book.best_ask().has_value());
    CHECK(book.size() == 1);
}

void limit_price_stops_the_walk() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    book.add_limit_order(2, Side::Sell, 103, 5);

    AddResult result = book.add_limit_order(3, Side::Buy, 102, 10);
    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(3, 1, 101, 5));
    CHECK(book.best_bid() == 102);
    CHECK(book.best_ask() == 103);
    CHECK(!crossed(book));
}
void market_buy_sweeps_several_levels() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 4);
    book.add_limit_order(2, Side::Sell, 102, 4);

    AddResult result = book.add_market_order(3, Side::Buy, 6);
    CHECK(result.accepted);
    CHECK(result.trades.size() == 2);
    CHECK(result.trades[0] == trade(3, 1, 101, 4));
    CHECK(result.trades[1] == trade(3, 2, 102, 2));
    CHECK(book.best_ask() == 102);
    CHECK(book.size() == 1);
}

void market_sell_sweeps_several_levels() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 4);
    book.add_limit_order(2, Side::Buy, 99, 4);

    AddResult result = book.add_market_order(3, Side::Sell, 6);
    CHECK(result.trades.size() == 2);
    CHECK(result.trades[0] == trade(1, 3, 100, 4));
    CHECK(result.trades[1] == trade(2, 3, 99, 2));
    CHECK(book.best_bid() == 99);
}

void market_order_remainder_is_discarded() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 6);

    AddResult result = book.add_market_order(2, Side::Buy, 10);
    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(2, 1, 101, 6));
    CHECK(!book.best_bid().has_value());
    CHECK(!book.best_ask().has_value());
    CHECK(book.size() == 0);
}

void market_order_into_an_empty_book_does_nothing() {
    OrderBook book;
    AddResult result = book.add_market_order(1, Side::Buy, 5);

    CHECK(result.accepted);
    CHECK(result.trades.empty());
    CHECK(book.size() == 0);
}
void zero_quantity_is_rejected() {
    OrderBook book;
    AddResult limit = book.add_limit_order(1, Side::Buy, 100, 0);
    AddResult market = book.add_market_order(2, Side::Buy, 0);

    CHECK(!limit.accepted);
    CHECK(!market.accepted);
    CHECK(limit.trades.empty());
    CHECK(book.size() == 0);
}

void duplicate_id_is_rejected_and_leaves_the_book_alone() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);

    AddResult limit = book.add_limit_order(1, Side::Buy, 101, 5);
    AddResult market = book.add_market_order(1, Side::Buy, 5);

    CHECK(!limit.accepted);
    CHECK(!market.accepted);
    CHECK(limit.trades.empty());
    CHECK(market.trades.empty());
    CHECK(book.size() == 1);
    CHECK(book.best_ask() == 101);
    CHECK(book.cancel(1));
}

void id_can_be_reused_once_the_order_is_gone() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 5);
    CHECK(book.cancel(1));

    AddResult again = book.add_limit_order(1, Side::Buy, 100, 5);
    CHECK(again.accepted);
    CHECK(book.size() == 1);
}
void sell_full_fill_removes_the_resting_bid() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 5);
    AddResult result = book.add_limit_order(2, Side::Sell, 100, 5);

    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(1, 2, 100, 5));
    CHECK(!book.best_bid().has_value());
    CHECK(!book.best_ask().has_value());
    CHECK(book.size() == 0);
}

void sell_partial_fill_rests_as_an_ask() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 4);
    AddResult result = book.add_limit_order(2, Side::Sell, 100, 10);

    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(1, 2, 100, 4));
    CHECK(!book.best_bid().has_value());
    CHECK(book.best_ask() == 100);
    CHECK(book.size() == 1);
}

void sell_trades_at_the_resting_bid_price() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 5);
    AddResult result = book.add_limit_order(2, Side::Sell, 95, 5);

    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0].price == 100);
}

void earlier_bid_at_a_price_fills_first() {
    OrderBook book;
    book.add_limit_order(1, Side::Buy, 100, 5);
    book.add_limit_order(2, Side::Buy, 100, 5);
    AddResult result = book.add_limit_order(3, Side::Sell, 100, 5);

    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(1, 3, 100, 5));
    CHECK(!book.cancel(1));
    CHECK(book.cancel(2));
}

void cancel_after_a_partial_fill_removes_the_rest() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    book.add_limit_order(2, Side::Buy, 101, 3);

    CHECK(book.size() == 1);
    CHECK(book.cancel(1));
    CHECK(!book.best_ask().has_value());
    CHECK(book.size() == 0);
}

void cancel_from_the_middle_of_a_level_keeps_the_others_in_order() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 2);
    book.add_limit_order(2, Side::Sell, 101, 2);
    book.add_limit_order(3, Side::Sell, 101, 2);

    CHECK(book.cancel(2));
    CHECK(book.size() == 2);

    AddResult result = book.add_limit_order(4, Side::Buy, 101, 4);
    CHECK(result.trades.size() == 2);
    CHECK(result.trades[0] == trade(4, 1, 101, 2));
    CHECK(result.trades[1] == trade(4, 3, 101, 2));
    CHECK(book.size() == 0);
}

void cancelled_order_is_never_matched() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    book.add_limit_order(2, Side::Sell, 102, 5);
    CHECK(book.cancel(1));

    AddResult result = book.add_limit_order(3, Side::Buy, 102, 5);
    CHECK(result.trades.size() == 1);
    CHECK(result.trades[0] == trade(3, 2, 102, 5));
}

void id_can_be_reused_after_a_full_fill() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    book.add_limit_order(2, Side::Buy, 101, 5);

    AddResult again = book.add_limit_order(1, Side::Sell, 103, 5);
    CHECK(again.accepted);
    CHECK(book.best_ask() == 103);
    CHECK(book.size() == 1);
}
// Feeds the same random operations to OrderBook and ReferenceBook and stops at
// the first difference. The narrow price band makes orders cross often.
void random_operations_match_the_reference(unsigned seed, int operations) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> percent(0, 99);
    std::uniform_int_distribution<int> coin(0, 1);
    std::uniform_int_distribution<Price> price_pick(95, 105);
    std::uniform_int_distribution<Quantity> quantity_pick(1, 10);

    OrderBook book;
    ReferenceBook reference;
    OrderId next_id = 1;
    std::size_t trade_count = 0;

    for (int i = 0; i < operations; ++i) {
        std::string what;
        AddResult got{true, {}};
        AddResult want{true, {}};
        bool got_cancel = false;
        bool want_cancel = false;
        bool is_cancel = false;

        // 0-59 limit order, 60-84 cancel, 85-99 market order
        int kind = percent(rng);
        if (kind >= 60 && kind < 85) {
            is_cancel = true;
            OrderId target = std::uniform_int_distribution<OrderId>(1, next_id)(rng);
            what = "cancel id=" + std::to_string(target);
            got_cancel = book.cancel(target);
            want_cancel = reference.cancel(target);
        } else {
            OrderId id = next_id++;
            if (percent(rng) < 3) {
                id = std::uniform_int_distribution<OrderId>(1, next_id)(rng);
            }
            Quantity quantity = quantity_pick(rng);
            if (percent(rng) < 2) {
                quantity = 0;
            }
            Side side = coin(rng) == 0 ? Side::Buy : Side::Sell;
            std::string side_name = side == Side::Buy ? "buy" : "sell";

            if (kind < 60) {
                Price price = price_pick(rng);
                what = "limit id=" + std::to_string(id) + " " + side_name +
                       " price=" + std::to_string(price) + " qty=" + std::to_string(quantity);
                got = book.add_limit_order(id, side, price, quantity);
                want = reference.add_limit_order(id, side, price, quantity);
            } else {
                what = "market id=" + std::to_string(id) + " " + side_name +
                       " qty=" + std::to_string(quantity);
                got = book.add_market_order(id, side, quantity);
                want = reference.add_market_order(id, side, quantity);
            }
        }

        auto fail = [&](const char* reason) {
            std::cerr << "seed " << seed << ", operation " << i << " (" << what << "): "
                      << reason << "\n";
            std::exit(1);
        };

        if (is_cancel) {
            if (got_cancel != want_cancel) {
                fail("cancel result differs");
            }
        } else {
            if (got.accepted != want.accepted) {
                fail("accepted flag differs");
            }
            if (!(got.trades == want.trades)) {
                fail("trades differ");
            }
            trade_count += got.trades.size();
        }
        if (book.best_bid() != reference.best_bid()) {
            fail("best bid differs");
        }
        if (book.best_ask() != reference.best_ask()) {
            fail("best ask differs");
        }
        if (book.size() != reference.size()) {
            fail("size differs");
        }
        if (crossed(book)) {
            fail("book is crossed");
        }
    }

    std::cout << "seed " << seed << ": " << operations << " operations, " << trade_count
              << " trades, same as reference\n";
}
void ask_depth_adds_up_the_best_levels() {
    OrderBook book;
    CHECK(book.ask_depth(5) == 0);

    book.add_limit_order(1, Side::Sell, 101, 2);
    book.add_limit_order(2, Side::Sell, 101, 3);
    book.add_limit_order(3, Side::Sell, 102, 4);
    book.add_limit_order(4, Side::Sell, 103, 5);
    book.add_limit_order(5, Side::Buy, 100, 9);

    CHECK(book.ask_depth(0) == 0);
    CHECK(book.ask_depth(1) == 5);
    CHECK(book.ask_depth(2) == 9);
    CHECK(book.ask_depth(10) == 14);
}
void flow_keeps_the_book_populated_and_bounded() {
    OrderBook book;
    OrderFlow flow(book, 7);
    flow.run(2000);

    for (int block = 0; block < 8; ++block) {
        flow.run(1000);
        CHECK(book.best_bid().has_value());
        CHECK(book.best_ask().has_value());
        CHECK(!crossed(book));
        CHECK(*book.best_ask() - *book.best_bid() <= 20);
        CHECK(book.size() > 300);
        CHECK(book.size() < 1500);
    }
}

void flow_with_the_same_seed_is_repeatable() {
    OrderBook first_book;
    OrderBook second_book;
    OrderFlow first(first_book, 42);
    OrderFlow second(second_book, 42);
    first.run(3000);
    second.run(3000);

    CHECK(first_book.best_bid() == second_book.best_bid());
    CHECK(first_book.best_ask() == second_book.best_ask());
    CHECK(first_book.size() == second_book.size());
    CHECK(first_book.ask_depth(5) == second_book.ask_depth(5));
}

void flow_with_different_seeds_gives_different_markets() {
    OrderBook first_book;
    OrderBook second_book;
    OrderFlow first(first_book, 1);
    OrderFlow second(second_book, 2);
    first.run(3000);
    second.run(3000);

    bool same = first_book.best_bid() == second_book.best_bid() &&
                first_book.best_ask() == second_book.best_ask() &&
                first_book.size() == second_book.size() &&
                first_book.ask_depth(5) == second_book.ask_depth(5);
    CHECK(!same);
}
void single_order_pays_the_price_of_every_level_it_eats() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 5);
    book.add_limit_order(2, Side::Sell, 102, 5);

    Execution execution = run_single(book, 100, 7);
    CHECK(execution.filled == 7);
    CHECK(execution.cost == 5 * 101 + 2 * 102);

    Execution nothing;
    CHECK(nothing.average_price() == 0.0);
}

void twap_without_waiting_pays_the_same_as_one_big_order() {
    OrderBook whole;
    OrderBook sliced;
    for (OrderBook* book : {&whole, &sliced}) {
        book->add_limit_order(1, Side::Sell, 101, 4);
        book->add_limit_order(2, Side::Sell, 102, 4);
        book->add_limit_order(3, Side::Sell, 103, 4);
    }
    OrderFlow flow(sliced, 1);

    Execution one = run_single(whole, 100, 10);
    Execution many = run_twap(sliced, flow, 100, 10, 4, 0);
    CHECK(many.filled == 10);
    CHECK(many.filled == one.filled);
    CHECK(many.cost == one.cost);
}

void twap_with_fewer_shares_than_slices_still_fills_everything() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 10);
    OrderFlow flow(book, 1);

    Execution execution = run_twap(book, flow, 100, 3, 20, 0);
    CHECK(execution.filled == 3);
    CHECK(execution.cost == 3 * 101);
}

void twap_sends_the_first_slice_at_once_and_waits_between_slices() {
    OrderBook book;
    book.add_limit_order(1, Side::Sell, 101, 10);
    OrderFlow flow(book, 1);

    // One slice means no waiting at all, so the market never gets to move first.
    Execution only = run_twap(book, flow, 100, 4, 1, 1000);
    CHECK(only.filled == 4);
    CHECK(only.cost == 4 * 101);
    CHECK(book.size() == 1);

    // Two slices means one wait, and the market keeps adding orders during it.
    run_twap(book, flow, 200, 2, 2, 1000);
    CHECK(book.size() > 100);
}
}  // namespace

int main() {
    empty_book_has_no_best_prices();
    resting_orders_set_best_prices();
    cancelling_best_bid_promotes_next_level();
    cancelling_unknown_id_returns_false();
    cancelling_last_order_at_a_price_removes_the_level();
        non_crossing_orders_do_not_trade();
    full_fill_removes_the_resting_order();
    partial_fill_rests_the_remainder();
    trade_happens_at_the_resting_price();
    earlier_order_at_a_price_fills_first();
    partially_filled_order_keeps_its_place_in_the_queue();
    buy_walks_up_the_asks();
    sell_walks_down_the_bids();
    limit_price_stops_the_walk();
        market_buy_sweeps_several_levels();
    market_sell_sweeps_several_levels();
    market_order_remainder_is_discarded();
    market_order_into_an_empty_book_does_nothing();
        zero_quantity_is_rejected();
    duplicate_id_is_rejected_and_leaves_the_book_alone();
    id_can_be_reused_once_the_order_is_gone();
        sell_full_fill_removes_the_resting_bid();
    sell_partial_fill_rests_as_an_ask();
    sell_trades_at_the_resting_bid_price();
    earlier_bid_at_a_price_fills_first();
    cancel_after_a_partial_fill_removes_the_rest();
    cancel_from_the_middle_of_a_level_keeps_the_others_in_order();
    cancelled_order_is_never_matched();
    id_can_be_reused_after_a_full_fill();
        ask_depth_adds_up_the_best_levels();
            flow_keeps_the_book_populated_and_bounded();
    flow_with_the_same_seed_is_repeatable();
    flow_with_different_seeds_gives_different_markets();
        single_order_pays_the_price_of_every_level_it_eats();
    twap_without_waiting_pays_the_same_as_one_big_order();
    twap_with_fewer_shares_than_slices_still_fills_everything();
    twap_sends_the_first_slice_at_once_and_waits_between_slices();
        for (unsigned seed = 1; seed <= 5; ++seed) {
        random_operations_match_the_reference(seed, 100000);
    }
    std::cout << "all tests passed\n";
}