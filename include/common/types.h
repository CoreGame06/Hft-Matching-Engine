#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace Common{

// ==========系统容量上限常数===========
constexpr size_t ME_MAX_TICKERS = 8; // 支持的交易标的数量

constexpr size_t ME_MAX_CLIENT_UPDATES = 256 * 1024; // 发送给客户端的无锁队列容量
constexpr size_t ME_MAX_MARKET_UPDATES = 256 * 1024; // 行情广播的无锁队列容量

constexpr size_t ME_MAX_NUM_CLIENTS = 32; // 最多支持的客户数
constexpr size_t ME_MAX_ORDER_IDS = 64 * 1024; // 客户订单号范围 [0, 65536)，用于 O(1) 数组寻址
constexpr size_t ME_MAX_PRICE_LEVELS = 256; //订单簿中最多支持的价格档位数

/*
有 3 种表示空值的做法
1. 用指针 nullptr 
  缺点：每次要解引用，导致Cache Miss

2.std::optional<T>
  比如 optional<OrderId>
  内部相当于 struct { OrderId val; bool has_val; }
  由于 64 位内存对齐，那个 1 字节的 bool 会强行让整个结构体扩充到 16 字节（体积膨胀一倍）！
  这会让 CPU L1 Cache 容纳的订单数量直接减半。

3.哨兵值 std::numeric_limits<OrderId>::max()
  优点 1.内存占用只有8字节
      2.检查有效性只有单条汇编指令
      3.很少会达到这个哨兵值
*/


// ===========订单号============
using OrderId = uint64_t;
constexpr auto OrderId_INVALID = std::numeric_limits<OrderId>::max();  

[[nodiscard]] inline auto orderIdToString(OrderId order_id) -> std::string{
  if(order_id == OrderId_INVALID) [[unlikely]]
    return "INVALID";
  return std::to_string(order_id);
  // 打印日志时才会用到这个，在热路径
}

// ==========交易标的==========
using TickerId = uint8_t;
constexpr auto TickerId_INVALID = std::numeric_limits<TickerId>::max();

[[nodiscard]] inline auto tickerIdToString(TickerId ticker_id) -> std::string {
  if (ticker_id == TickerId_INVALID) [[unlikely]]
    return "INVALID";
  return std::to_string(ticker_id);
}


// ==========客户编号==========
using ClientId = uint8_t;
constexpr auto ClientId_INVALID = std::numeric_limits<ClientId>::max();

[[nodiscard]] inline auto clientIdToString(ClientId client_id) -> std::string {
  if (client_id == ClientId_INVALID) [[unlikely]]
    return "INVALID";
  return std::to_string(client_id);
}

// ==========价格（定点整形）==========
using Price = int64_t;
constexpr auto Price_INVALID = std::numeric_limits<Price>::max();

[[nodiscard]] inline auto priceToString(Price price) -> std::string {
  if (price == Price_INVALID) [[unlikely]]
    return "INVALID";
  return std::to_string(price);
}

// ==========数量 Qty ============
using Qty = uint32_t;
constexpr auto Qty_INVALID = std::numeric_limits<Qty>::max();

[[nodiscard]] inline auto qtyToString(Qty qty) -> std::string {
  if (qty == Qty_INVALID) [[unlikely]]
    return "INVALID";
  return std::to_string(qty);
}

// ==========时间优先级序号==========
using Priority = uint64_t;
constexpr auto Priority_INVALID =std::numeric_limits<Priority>::max();

[[nodiscard]] inline auto priorityToString(Priority priority) -> std::string {
  if (priority == Priority_INVALID) [[unlikely]]
    return "INVALID";
  return std::to_string(priority);
}

// ==========买卖方向==========
enum class Side : int8_t{
  INVALID = 0,
  BUY = 1,
  SELL = -1
};

// 可以编译器求值，带inline属性
[[nodiscard]] constexpr auto sideToString(Side side) noexcept -> std::string_view {
  switch(side){
    case Side::BUY:
      return "BUY";
    case Side::SELL:
      return "SELL";
    case Side::INVALID:
      return "INVALID";
  }
  return "UNKNOWN";
}
}
