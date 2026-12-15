#pragma once

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "lf_queue.h"
#include "types.h"

// ============ 撮合引擎发往行情发布器的内部公开行情更新 ===========

namespace Exchange {

using namespace Common;

enum class MarketUpdateType : uint8_t {
  INVALID = 0,
  ADD = 1,     // 订单簿新增挂单
  MODIFY = 2,  // 订单簿挂单数量减少（如被部分成交）
  CANCEL = 3,  // 订单簿挂单被移除（撤单或全部成交完）
  TRADE = 4    // 发生一笔撮合成交广播
};

[[nodiscard]] constexpr auto marketUpdateTypeToString(MarketUpdateType type) noexcept -> std::string_view {
  switch (type) {
    case MarketUpdateType::ADD:
      return "ADD";
    case MarketUpdateType::MODIFY:
      return "MODIFY";
    case MarketUpdateType::CANCEL:
      return "CANCEL";
    case MarketUpdateType::TRADE:
      return "TRADE";
    case MarketUpdateType::INVALID:
      return "INVALID";
  }
  return "UNKNOWN";
}

// 1. MEMarketUpdate 仅用于内部无锁队列（MEMarketUpdateLFQueue），自然对齐大小 48B，
// 2. 行情组播层（MarketDataPublisher）将定义独立的 #pragma pack(1) 紧凑网络结构体 MDPMarketUpdate 用于 UDP 广播。
struct alignas(64) MEMarketUpdate {
  MarketUpdateType type_ = MarketUpdateType::INVALID;

  OrderId order_id_ = OrderId_INVALID;
  TickerId ticker_id_ = TickerId_INVALID;
  Side side_ = Side::INVALID;
  Price price_ = Price_INVALID;
  Qty qty_ = Qty_INVALID;
  Priority priority_ = Priority_INVALID;

  [[nodiscard]] auto toString() const -> std::string {
    return std::format(
        "MEMarketUpdate [type:{} ticker:{} oid:{} side:{} qty:{} price:{} priority:{}]",
        marketUpdateTypeToString(type_),
        tickerIdToString(ticker_id_),
        orderIdToString(order_id_),
        sideToString(side_),
        qtyToString(qty_),
        priceToString(price_),
        priorityToString(priority_));
  }
};

using MEMarketUpdateLFQueue = LFQueue<MEMarketUpdate>;

}  // namespace Exchange
