#pragma once

#include<array>
#include<cstdint>
#include<format>
#include<string>

#include"types.h"

namespace Exchange {

using namespace Common;

// 表示一笔独立的挂单
struct MEOrder // 订单占 56 字节，为内存池槽位中的 is_free_ 留出空间
{
  OrderId client_order_id_ = OrderId_INVALID; // 8 客户自己的订单号，便于客户撤单
  OrderId market_order_id_ = OrderId_INVALID; // 8 交易所分配
  Price price_ = Price_INVALID; // 8
  Priority priority_ = Priority_INVALID; // 8 
  
  // 双向链表，便于删除
  MEOrder *prev_order_ = nullptr;  // 8
  MEOrder *next_order_ = nullptr;  // 8 
  Qty qty_ = Qty_INVALID; // 4
  TickerId ticker_id_ = TickerId_INVALID; // 1
  ClientId client_id_ = ClientId_INVALID; // 1  这里和types.h 一致，只适合比较少的情况下满足64Byte对齐
  Side side_ = Side::INVALID; // 1，末尾补齐 1 字节

  MEOrder() = default;

  constexpr MEOrder(TickerId ticker_id, ClientId client_id, OrderId client_order_id, OrderId market_order_id,
                    Side side, Price price, Qty qty, Priority priority,
                    MEOrder *prev_order, MEOrder *next_order) noexcept
    : client_order_id_(client_order_id),
      market_order_id_(market_order_id),
      price_(price),
      priority_(priority),
      prev_order_(prev_order),
      next_order_(next_order),
      qty_(qty),
      ticker_id_(ticker_id),
      client_id_(client_id),
      side_(side) {}

  [[nodiscard]] auto toString() const -> std::string {
    return std::format(
        "MEOrder[ticker:{} cid:{} oid:{} moid:{} side:{} price:{} qty:{} prio:{} prev:{} next:{}]",
        tickerIdToString(ticker_id_),
        clientIdToString(client_id_),
        orderIdToString(client_order_id_),
        orderIdToString(market_order_id_),
        sideToString(side_),
        priceToString(price_),
        qtyToString(qty_),
        priorityToString(priority_),
        orderIdToString(prev_order_ ? prev_order_->market_order_id_ :
        OrderId_INVALID),
        orderIdToString(next_order_ ? next_order_->market_order_id_ :
        OrderId_INVALID));
  }
};



// 客户订单号OrderId -> MEOrder* 直接寻址
//  MEOrder* one_client_orders[65536];
using OrderHashMap = std::array<MEOrder *,ME_MAX_ORDER_IDS>;

// 客服订单对应的OrderHashMap ClientID -> OrderHashMap 用于撤单定位
// MEOrder* all_clients_orders[32][65536];
using ClientOrderHashMap = std::array<OrderHashMap,ME_MAX_NUM_CLIENTS>;

// 同一价格下的挂单集合节点
// 循环双向链表
struct MEOrdersAtPrice
{
  Side side_ = Side::INVALID;
  Price price_ = Price_INVALID;

  MEOrder *first_me_order_ =nullptr;
  MEOrdersAtPrice *prev_entry_ = nullptr;
  MEOrdersAtPrice *next_entry_ = nullptr;

  MEOrdersAtPrice() = default;

  constexpr MEOrdersAtPrice(Side side, Price price, MEOrder *first_me_order,
                            MEOrdersAtPrice *prev_entry, MEOrdersAtPrice *next_entry) noexcept : 
      side_(side),price_(price),
      first_me_order_(first_me_order),
      prev_entry_(prev_entry),
      next_entry_(next_entry) {}

  [[nodiscard]] auto toString() const -> std::string {
    return std::format(
        "MEOrdersAtPrice[side:{} price:{} first_me_order:{} prev:{} next:{}]",
        sideToString(side_),
        priceToString(price_),
        first_me_order_ ? first_me_order_->toString() : "null",
        priceToString(prev_entry_ ? prev_entry_->price_ :
        Price_INVALID),
        priceToString(next_entry_ ? next_entry_->price_ :
        Price_INVALID));
  }
};

// 价格挡位直接寻址表 Price -> MEOrderAtPrice*
using OrdersAtPriceHashMap = std::array<MEOrdersAtPrice *,ME_MAX_PRICE_LEVELS>;

}





