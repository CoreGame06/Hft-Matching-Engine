#pragma once 

#include<array>
#include<string>
#include<memory>
#include"client_response.h"
#include"market_update.h"
#include"me_order.h"
#include"logging.h"
#include"mem_pool.h"
#include"types.h"

namespace Exchange {

using namespace Common;

class MatchingEngine;

/*
MEOrderBook
│
├── asks_by_price_ (卖盘，价格从低到高)
│     │
│     ▼
│   ┌──────────────────┐    ┌──────────────────┐    ┌──────────────────┐
│   │ MEOrdersAtPrice  │ ⇄  │ MEOrdersAtPrice  │ ⇄  │ MEOrdersAtPrice  │
│   │ price = 101      │    │ price = 102      │    │ price = 103      │
│   └────────┬─────────┘    └────────┬─────────┘    └────────┬─────────┘
│            │first_me_order_        │                       │
│            ▼                       ▼                       ▼
│        [订单C]                 [订单D]⇄[订单E]            [订单G]
│       (循环双向链表)            (先来的在前)
│
└── bids_by_price_ (买盘，价格从高到低)
      │
      ▼
    ┌──────────────────┐    ┌──────────────────┐
    │ MEOrdersAtPrice  │ ⇄  │ MEOrdersAtPrice  │
    │ price = 100      │    │ price = 99       │
    └────────┬─────────┘    └────────┬─────────┘
             │first_me_order_        │
             ▼                       ▼
        [订单A]⇄[订单B]            [订单F]
*/


// 每个股票的独立账本
class MEOrderBook final {

public:

  explicit MEOrderBook(TickerId ticker_id,Logger *logger,MatchingEngine *matching_engine);
  ~MEOrderBook();

  // 处理新订单，先尝试撮合，没成交完则挂入订单簿
  auto add(ClientId client_id,OrderId client_order_id,TickerId ticker_id,
          Side side, Price price , Qty qty) noexcept -> void;

  // 处理撤单请求
  auto cancel(ClientId client_id,OrderId order_id,TickerId ticker_id) noexcept -> void;

  [[nodiscard]] auto toString(bool detailed) const -> std::string;

  MEOrderBook() = delete;
  MEOrderBook(const MEOrderBook &) = delete;
  MEOrderBook(MEOrderBook &&) = delete;
  MEOrderBook &operator=(const MEOrderBook &) = delete;
  MEOrderBook &operator=(MEOrderBook &&) = delete;

private:

    TickerId ticker_id_ = TickerId_INVALID;

    // 1. 实际对象的存储
    MemPool<MEOrdersAtPrice> orders_at_price_pool_; //     // 一个 MEOrdersAtPrice 代表一个价位
    MemPool<MEOrder> order_pool_; // // 56 字节订单 + 1 字节 is_free_ + 7 字节填充 = 64 字节槽位。

    // 2. 两个有序价格链表的入口，订单簿的入口
    MEOrdersAtPrice* bids_by_price_;
    MEOrdersAtPrice* asks_by_price_;

    // 3. 价格档位索引
    OrdersAtPriceHashMap price_orders_at_price_;

    // 4. 客户订单索引
    ClientOrderHashMap cid_oid_to_order_; // 便于撤单

    MatchingEngine *matching_engine_ = nullptr;

    // 订单簿处理订单时，会产生需要对外发送的消息
    // 订单簿填好 client_response_ 和 market_update_ 之后，
    // 调用撮合引擎的接口
    MEClientResponse client_response_;
    MEMarketUpdate market_update_;

    // 维护交易所视角下的股票订单编号
    OrderId next_market_order_id_ = 0;

    Logger *logger_ = nullptr;

private:

[[nodiscard]] auto generateNewMarketOrderId() noexcept -> OrderId{
  return ++next_market_order_id_;
}

[[nodiscard]] static constexpr auto priceToIndex(Price price) noexcept -> size_t{
  return static_cast<size_t>(price) & (ME_MAX_PRICE_LEVELS - 1);
}

[[nodiscard]] auto getOrdersAtPrice(Price price) const noexcept -> MEOrdersAtPrice *{
  return price_orders_at_price_[priceToIndex(price)];
}

[[nodiscard]] static constexpr auto isBetterPrice(Side side,Price p1,Price p2) noexcept -> bool{
  return (side==Side::BUY) ? (p1>p2) : (p1<p2);
}

// 给新订单一个该价位的priority
[[nodiscard]] auto getNextPriority(Price price) noexcept -> Priority{
  const auto orders_at_price = getOrdersAtPrice(price);
  
  // 如果没有，说明是第一个
  if(!orders_at_price)
    return Priority{1};
  
  return orders_at_price->first_me_order_->prev_order_->priority_ + 1;
}

// 新单入口校验：client_id / client_order_id / side / price / qty 
[[nodiscard]] auto isValidNewOrder(ClientId client_id, OrderId client_order_id,
                                   Side side, Price price, Qty qty) const noexcept -> bool {
  // 1. 越界：后面要用它们做 cid_oid_to_order_ 的下标
  if (client_id >= ME_MAX_NUM_CLIENTS || client_order_id >= ME_MAX_ORDER_IDS)
    return false;
  // 2. 字段非法
  if ((side != Side::BUY && side != Side::SELL) ||
      qty == 0 || qty == Qty_INVALID || price == Price_INVALID)
    return false;
  // 3. 单号重复：该单号对应的订单还挂在簿上，若放行会覆盖旧指针，导致旧单永远撤不掉
  if (cid_oid_to_order_[client_id][client_order_id] != nullptr)
    return false;
  // 4. 价格格子冲突：price & 255 相同但价格不同（如 100 与 356），放行会把订单挂进错误价位
  const auto orders_at_price = getOrdersAtPrice(price);
  if (orders_at_price && orders_at_price->price_ != price)
    return false;
  return true;
}

auto addOrdersAtPrice(MEOrdersAtPrice *new_orders_at_price) noexcept -> void;

auto removeOrdersAtPrice(MEOrdersAtPrice *orders_at_price) noexcept -> void;

auto addOrder(MEOrder *order) noexcept -> void;

auto removeOrder(MEOrder *order) noexcept -> void;

auto match(TickerId ticker_id,ClientId client_id,Side side,
          OrderId client_order_id,OrderId new_market_order_id,
          MEOrder *itr, Qty *leaves_qty) noexcept -> void;

[[nodiscard]] auto checkForMatch(ClientId client_id,OrderId client_order_id,
                                TickerId ticker_id,Side side,Price price,
                                Qty qty,OrderId new_market_order_id) noexcept -> Qty;


};

using OrderBookHashMap = std::array<std::unique_ptr<MEOrderBook> ,ME_MAX_TICKERS>;

} 
