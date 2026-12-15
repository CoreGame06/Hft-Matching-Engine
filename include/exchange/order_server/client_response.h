#pragma once

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "lf_queue.h"
#include "types.h"

// ============ 撮合引擎发给客户的内部执行回报 ===========

namespace Exchange {

using namespace Common;

enum class ClientResponseType : uint8_t {
  INVALID = 0,
  ACCEPTED = 1,         // 新单已接受
  CANCELED = 2,         // 撤单成功
  FILLED = 3,           // 发生撮合成交（包括部分成交和全部成交）
  CANCEL_REJECTED = 4,  // 撤单被拒绝（如订单不存在或已全部成交）
  REJECTED = 5          // 新单被拒绝（参数越界 / 单号重复 / 价格格子冲突）
};

[[nodiscard]] constexpr auto clientResponseTypeToString(ClientResponseType type) noexcept -> std::string_view {
  switch (type) {
    case ClientResponseType::ACCEPTED:
      return "ACCEPTED";
    case ClientResponseType::CANCELED:
      return "CANCELED";
    case ClientResponseType::FILLED:
      return "FILLED";
    case ClientResponseType::CANCEL_REJECTED:
      return "CANCEL_REJECTED";
    case ClientResponseType::REJECTED:
      return "REJECTED";
    case ClientResponseType::INVALID:
      return "INVALID";
  }
  return "UNKNOWN";
}

// 1. MEClientResponse 仅用于内部无锁队列（ClientResponseLFQueue），自然对齐大小 56B，
//    通过 alignas(64) 补齐为 64B
// 2. 网络传输层将定义独立的 #pragma pack(1) 紧凑网络结构体 OMClientResponse 用于 TCP 发送。
struct alignas(64) MEClientResponse {
  ClientResponseType type_ = ClientResponseType::INVALID;

  ClientId client_id_ = ClientId_INVALID;
  TickerId ticker_id_ = TickerId_INVALID;
  OrderId client_order_id_ = OrderId_INVALID;
  OrderId market_order_id_ = OrderId_INVALID;
  Side side_ = Side::INVALID;
  Price price_ = Price_INVALID;
  Qty exec_qty_ = Qty_INVALID;
  Qty leaves_qty_ = Qty_INVALID;

  [[nodiscard]] auto toString() const -> std::string {
    return std::format(
        "MEClientResponse [type:{} client:{} ticker:{} coid:{} moid:{} side:{} exec_qty:{} leaves_qty:{} price:{}]",
        clientResponseTypeToString(type_),
        clientIdToString(client_id_),
        tickerIdToString(ticker_id_),
        orderIdToString(client_order_id_),
        orderIdToString(market_order_id_),
        sideToString(side_),
        qtyToString(exec_qty_),
        qtyToString(leaves_qty_),
        priceToString(price_));
  }
};

using ClientResponseLFQueue = LFQueue<MEClientResponse>;

}  // namespace Exchange
