#pragma once

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "lf_queue.h"
#include "types.h"

// ============ 客户发给撮合引擎的内部请求消息 ===========

namespace Exchange {

using namespace Common;

enum class ClientRequestType : uint8_t {
  INVALID = 0,
  NEW = 1,
  CANCEL = 2
};

[[nodiscard]] constexpr auto clientRequestTypeToString(ClientRequestType type) noexcept -> std::string_view {
  switch (type) {
    case ClientRequestType::NEW:
      return "NEW";
    case ClientRequestType::CANCEL:
      return "CANCEL";
    case ClientRequestType::INVALID:
      return "INVALID";
  }
  return "UNKNOWN";
}

// 【网络与内存分离架构】：
// 1. 当前结构体 MEClientRequest 仅用于服务器内部跨线程无锁队列（ClientRequestLFQueue）。
// 2. 网络传输层（OrderServer）将定义独立的紧凑网络协议结构体 OMClientRequest（使用 #pragma pack(1)1字节对齐），
struct alignas(64) MEClientRequest {
  // 这里可以调整顺序使得 这个结构体占 32 字节，考虑到多线程读取，我们还是让一个结构体占一个Cache line
  ClientRequestType type_ = ClientRequestType::INVALID;

  ClientId client_id_ = ClientId_INVALID;
  TickerId ticker_id_ = TickerId_INVALID;
  OrderId order_id_ = OrderId_INVALID;
  Side side_ = Side::INVALID;
  Price price_ = Price_INVALID;
  Qty qty_ = Qty_INVALID;

  [[nodiscard]] auto toString() const -> std::string {
    return std::format(
        "MEClientRequest [type:{} client:{} ticker:{} oid:{} side:{} qty:{} price:{}]",
        clientRequestTypeToString(type_),
        clientIdToString(client_id_),
        tickerIdToString(ticker_id_),
        orderIdToString(order_id_),
        sideToString(side_),
        qtyToString(qty_),
        priceToString(price_));
  }
};

using ClientRequestLFQueue = LFQueue<MEClientRequest>;

}  // namespace Exchange
