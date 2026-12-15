#include "me_order_book.h"

#include<algorithm>
#include<format>
#include<sstream>
#include"matching_engine.h"

/*
    【二楼：价牌层（MEOrdersAtPrice）】—— 价格档位
      ┌──────────────────┐     ┌──────────────────┐     ┌──────────────────┐
      │ 价牌: 101元      │ ⇄   │ 价牌: 102元      │ ⇄   │ 价牌: 103元      │
      └────────┬─────────┘     └────────┬─────────┘     └────────┬─────────┘
               │ first_me_order_        │ first_me_order_        │
    ═══════════╪════════════════════════╪════════════════════════╪══════════
    【一楼：订单层（MEOrder）】—— 每个价牌下面挂着哪几笔单子
               ▼                        ▼                        ▼
           [ 订单 C ]            [ 订单 D ] ⇄ [ 订单 E ]      [ 订单 G ]

*/

namespace Exchange{


MEOrderBook::MEOrderBook(TickerId ticker_id, Logger *logger,
MatchingEngine *matching_engine)
    : ticker_id_(ticker_id),
      matching_engine_(matching_engine),
      orders_at_price_pool_(ME_MAX_PRICE_LEVELS),
      order_pool_(ME_MAX_ORDER_IDS),
      logger_(logger) {}

MEOrderBook::~MEOrderBook() {
  logger_->log("%:% %() % OrderBook\n%\n", __FILE__, __LINE__,
  __FUNCTION__,Common::getCurrentTimestamp(),toString(false));
}

auto MEOrderBook::addOrdersAtPrice(MEOrdersAtPrice *new_orders_at_price) noexcept -> void{
  // 先登记到哈希数组种
  price_orders_at_price_[priceToIndex(new_orders_at_price->price_)] = new_orders_at_price;

  auto &best_orders_by_price = (new_orders_at_price->side_==Side::BUY ? bids_by_price_ : asks_by_price_ );

  if(!best_orders_by_price)[[unlikely]]{
    // 买盘/买盘为空，自己是唯一的节点时，自己成环
    best_orders_by_price = new_orders_at_price;
    new_orders_at_price->prev_entry_ = new_orders_at_price;
    new_orders_at_price->next_entry_ = new_orders_at_price;
    return;
  }
  // 顺着价格找到第一个价格不如新节点的target
  auto target = best_orders_by_price;
  // 先和最优比较
  if(!isBetterPrice(new_orders_at_price->side_,new_orders_at_price->price_,best_orders_by_price->price_))
  {
    target = best_orders_by_price->next_entry_;
    while(target != best_orders_by_price &&
          !isBetterPrice(new_orders_at_price->side_,new_orders_at_price->price_,
          target->price_)){
            target = target->next_entry_;
          }
  }
  new_orders_at_price->prev_entry_ = target->prev_entry_;
  new_orders_at_price->next_entry_ = target;
  target->prev_entry_->next_entry_ = new_orders_at_price;
  target->prev_entry_ = new_orders_at_price;

  // 如果新节点比原本最优的要好，则更新
  if(isBetterPrice(new_orders_at_price->side_,
    new_orders_at_price->price_,best_orders_by_price->price_)){
      best_orders_by_price = new_orders_at_price;
    }
}

auto MEOrderBook::removeOrdersAtPrice(MEOrdersAtPrice *orders_at_price) noexcept -> void {
  auto &best_orders_by_price =
      (orders_at_price->side_ == Side::BUY ? bids_by_price_ : asks_by_price_);

  if (orders_at_price->next_entry_ == orders_at_price) [[unlikely]] {
    // 该账本只有这一个价格档位，则直接置空
    best_orders_by_price = nullptr;
  } else {
    orders_at_price->prev_entry_->next_entry_ = orders_at_price->next_entry_;
    orders_at_price->next_entry_->prev_entry_ = orders_at_price->prev_entry_;

    if (orders_at_price == best_orders_by_price) {
      best_orders_by_price = orders_at_price->next_entry_;
    }
  }

  price_orders_at_price_[priceToIndex(orders_at_price->price_)] = nullptr; // 清空哈希数组
  orders_at_price_pool_.deallocate(orders_at_price); // 归还对应的内存
}

auto MEOrderBook::addOrder(MEOrder *order) noexcept -> void{
  const auto orders_at_price = getOrdersAtPrice(order->price_);
  if(!orders_at_price)
  {
    // 该价位不存在，则创建新价格档位并讲该订单作为唯一节点
    order->prev_order_ = order;
    order->next_order_ = order;
    auto new_orders_at_price = orders_at_price_pool_.allocate(
      order->side_,order->price_,order,nullptr,nullptr);
    if (!new_orders_at_price) [[unlikely]] {
      FATAL("orders_at_price_pool_ exhausted: price-level invariant broken");
    }
    addOrdersAtPrice(new_orders_at_price);
  }
  else{
    // 追加到队尾
    auto first_order = orders_at_price -> first_me_order_;
    order->prev_order_ = first_order -> prev_order_;
    order->next_order_ = first_order;
    first_order->prev_order_->next_order_ = order;
    first_order->prev_order_ = order; 
  }
  cid_oid_to_order_[order->client_id_][order->client_order_id_] = order;
}

auto MEOrderBook::removeOrder(MEOrder* order) noexcept -> void{

  // 唯一一个的情况
  auto orders_at_price = getOrdersAtPrice(order->price_);
  if (order->prev_order_ == order) {
    removeOrdersAtPrice(orders_at_price);
  }
  else{
    const auto order_before = order->prev_order_;
    const auto order_after = order->next_order_;
    order_before->next_order_ = order_after;
    order_after->prev_order_ = order_before;

    if(orders_at_price->first_me_order_ == order)
      orders_at_price->first_me_order_ = order_after;
  }
  cid_oid_to_order_[order->client_id_][order->client_order_id_] = nullptr;
  order_pool_.deallocate(order);
}

// ===============撮合与订单处理==============

// 完成成交，发送信息
auto MEOrderBook::match(TickerId ticker_id, ClientId client_id, Side
                        side, OrderId client_order_id,OrderId new_market_order_id, 
                        MEOrder *order, Qty *leaves_qty) noexcept -> void {

  const auto order_qty = order->qty_;
  const auto fill_qty = std::min(*leaves_qty, order_qty);

  *leaves_qty -= fill_qty;
  order->qty_ -= fill_qty;

  // 1. 发送成交回报给主动进攻方（新进来的订单客户）
  client_response_ = {.type_ = ClientResponseType::FILLED,
                      .client_id_ = client_id, .ticker_id_ = ticker_id,
                      .client_order_id_ = client_order_id, .market_order_id_ = new_market_order_id,
                      .side_ = side, .price_ = order->price_,
                      .exec_qty_ = fill_qty, .leaves_qty_ = *leaves_qty};
  matching_engine_->sendClientResponse(&client_response_);

  // 2. 发送成交回报给被动挂单方（账本上挨吃的老订单客户）
  client_response_ = {.type_ = ClientResponseType::FILLED,
                      .client_id_ = order->client_id_, .ticker_id_ = ticker_id,
                      .client_order_id_ = order->client_order_id_, .market_order_id_ = order->market_order_id_,
                      .side_ = order->side_, .price_ = order->price_,
                      .exec_qty_ = fill_qty, .leaves_qty_ = order->qty_};
  matching_engine_->sendClientResponse(&client_response_);

  // 3. 向全市场广播匿名成交行情（TRADE）
  market_update_ = {.type_ = MarketUpdateType::TRADE, .order_id_ = OrderId_INVALID,
                    .ticker_id_ = ticker_id, .side_ = side, .price_ = order->price_,
                    .qty_ = fill_qty, .priority_ = Priority_INVALID};
  matching_engine_->sendMarketUpdate(&market_update_);

  // 4. 向全市场广播被动挂单的变更情况（全部吃完则 CANCEL移除，部分成交则 MODIFY 修改剩余量）
  if (!order->qty_) {
    market_update_ = {.type_ = MarketUpdateType::CANCEL, .order_id_ = order->market_order_id_,
                      .ticker_id_ = ticker_id, .side_ = order->side_, .price_ = order->price_,
                      .qty_ = order_qty, .priority_ = Priority_INVALID};
    matching_engine_->sendMarketUpdate(&market_update_);

    removeOrder(order);
  } else {
    market_update_ = {.type_ = MarketUpdateType::MODIFY, .order_id_ = order->market_order_id_,
                      .ticker_id_ = ticker_id, .side_ = order->side_, .price_ = order->price_,
                      .qty_ = order->qty_, .priority_ = order->priority_};
    matching_engine_->sendMarketUpdate(&market_update_);
  }
}

// 寻找可以成交的
auto MEOrderBook::checkForMatch(ClientId client_id, OrderId
                                client_order_id, TickerId ticker_id,
                                Side side, Price price, Qty qty, OrderId
                                new_market_order_id) noexcept -> Qty {

// 新订单进入时，先尝试撮合
  auto leaves_qty = qty;

  if (side == Side::BUY) {
    while (leaves_qty && asks_by_price_) { // 买单有余量，存在卖单
      const auto ask_itr = asks_by_price_->first_me_order_;
      if (price < ask_itr->price_) [[likely]] {
        break;
      }

      match(ticker_id, client_id, side, client_order_id,
      new_market_order_id, ask_itr, &leaves_qty);
    }
  } else if (side == Side::SELL) {
    while (leaves_qty && bids_by_price_) {
      const auto bid_itr = bids_by_price_->first_me_order_;
      if (price > bid_itr->price_) [[likely]] {
        break;
      }

      match(ticker_id, client_id, side, client_order_id,
      new_market_order_id, bid_itr, &leaves_qty);
    }
  }

  return leaves_qty;
}

auto MEOrderBook::add(ClientId client_id,OrderId client_order_id,
                      TickerId ticker_id,Side side,Price price,Qty qty) noexcept -> void{
  // 0. 入口校验：不合格直接拒单，不分配 market_order_id、不进入撮合
  if (!isValidNewOrder(client_id, client_order_id, side, price, qty)) [[unlikely]] {
    client_response_ = {.type_ = ClientResponseType::REJECTED,
                        .client_id_ = client_id, .ticker_id_ = ticker_id,
                        .client_order_id_ = client_order_id, .market_order_id_ = OrderId_INVALID,
                        .side_ = side, .price_ = price, .exec_qty_ = Qty_INVALID, .leaves_qty_ = qty};
    matching_engine_->sendClientResponse(&client_response_);
    return;
  }

  const auto new_market_order_id = generateNewMarketOrderId();
  client_response_ = {.type_ = ClientResponseType::ACCEPTED,
                      .client_id_ = client_id, .ticker_id_ = ticker_id,
                      .client_order_id_ = client_order_id, .market_order_id_ = new_market_order_id,
                      .side_ = side, .price_ = price, .exec_qty_ = 0, .leaves_qty_ = qty};
  matching_engine_->sendClientResponse(&client_response_);

  const auto leaves_qty = checkForMatch(client_id,client_order_id,ticker_id,
                                        side,price,qty,new_market_order_id);
  // 还没有成交完成  
  if(leaves_qty)[[likely]]{
    const auto priority = getNextPriority(price);
    auto order = order_pool_.allocate(ticker_id,client_id,client_order_id,
    new_market_order_id,side,price,leaves_qty,priority,nullptr,nullptr);
    if (!order) [[unlikely]] {
      // 订单池耗尽属于可处理的容量限制：不临时扩容，保留已有成交，仅撤销无法挂单的剩余数量。
      logger_->log("%:% %() % order_pool_ exhausted, canceling leaves_qty:%\n", __FILE__,
                   __LINE__, __FUNCTION__, Common::getCurrentTimestamp(), leaves_qty);
      client_response_ = {.type_ = ClientResponseType::CANCELED,
                          .client_id_ = client_id, .ticker_id_ = ticker_id,
                          .client_order_id_ = client_order_id, .market_order_id_ = new_market_order_id,
                          .side_ = side, .price_ = price, .exec_qty_ = Qty_INVALID, .leaves_qty_ = leaves_qty};
      matching_engine_->sendClientResponse(&client_response_);
      return;
    }
    addOrder(order);

    market_update_ = {.type_ = MarketUpdateType::ADD, .order_id_ = new_market_order_id,
                      .ticker_id_ = ticker_id, .side_ = side, .price_ = price,
                      .qty_ = leaves_qty, .priority_ = priority};
    matching_engine_ -> sendMarketUpdate(&market_update_);
  }
}

auto MEOrderBook::cancel(ClientId client_id, OrderId order_id, TickerId ticker_id) noexcept -> void {
  // 检查订单编号是否合法
  auto is_cancelable = (client_id < cid_oid_to_order_.size() && order_id< ME_MAX_ORDER_IDS);
  MEOrder *exchange_order = nullptr;
  // 检查订单是否存在
  if (is_cancelable) [[likely]] {
    exchange_order = cid_oid_to_order_[client_id][order_id];
    is_cancelable = (exchange_order != nullptr);
  }

  if (!is_cancelable) [[unlikely]] {
    client_response_ = {.type_ = ClientResponseType::CANCEL_REJECTED,
                        .client_id_ = client_id, .ticker_id_ = ticker_id,
                        .client_order_id_ = order_id, .market_order_id_ = OrderId_INVALID,
                        .side_ = Side::INVALID, .price_ = Price_INVALID,
                        .exec_qty_ = Qty_INVALID, .leaves_qty_ = Qty_INVALID};
  } 
  else {
    client_response_ = {.type_ = ClientResponseType::CANCELED,
                        .client_id_ = client_id, .ticker_id_ = ticker_id,
                        .client_order_id_ = order_id, .market_order_id_ = exchange_order->market_order_id_,
                        .side_ = exchange_order->side_, .price_ = exchange_order->price_,
                        .exec_qty_ = Qty_INVALID, .leaves_qty_ = exchange_order->qty_};
    market_update_ = {.type_ = MarketUpdateType::CANCEL, .order_id_ = exchange_order->market_order_id_,
                      .ticker_id_ = ticker_id, .side_ = exchange_order->side_, .price_ = exchange_order->price_,
                      .qty_ = 0, .priority_ = exchange_order->priority_};

    removeOrder(exchange_order);

    matching_engine_->sendMarketUpdate(&market_update_);
  }

  matching_engine_->sendClientResponse(&client_response_);
}

// =============== 盘后快照打印（在程序结束析构 ~MEOrderBook 时调用） ==============
// 作用：在收盘/程序退出销毁订单簿前，将账本中所有未成交的剩余挂单（买盘和卖盘）
//       格式化打印到日志文件中。
auto MEOrderBook::toString(bool detailed) const -> std::string {
  std::stringstream ss;

  auto printer = [&ss, detailed](MEOrdersAtPrice *itr) {
    Qty qty = 0;
    size_t num_orders = 0;

    for (auto o_itr = itr->first_me_order_;; o_itr = o_itr->next_order_) {
      qty += o_itr->qty_;
      ++num_orders;
      if (o_itr->next_order_ == itr->first_me_order_) {
        break;
      }
    }

    ss << std::format(" <px:{:>3} p:{:>3} n:{:>3}> {:<3} @ {:<5}({:<4})",
                      priceToString(itr->price_),
                      priceToString(itr->prev_entry_->price_),
                      priceToString(itr->next_entry_->price_),
                      priceToString(itr->price_),
                      qtyToString(qty),
                      num_orders);

    for (auto o_itr = itr->first_me_order_;; o_itr = o_itr->next_order_) {
      if (detailed) {
        ss << std::format("[oid:{} q:{} p:{} n:{}] ",
                          orderIdToString(o_itr->market_order_id_),
                          qtyToString(o_itr->qty_),
                          orderIdToString(o_itr->prev_order_ ? o_itr->prev_order_->market_order_id_ : OrderId_INVALID),
                          orderIdToString(o_itr->next_order_ ? o_itr->next_order_->market_order_id_ : OrderId_INVALID));
      }
      if (o_itr->next_order_ == itr->first_me_order_) {
        break;
      }
    }

    ss << '\n';
  };

  ss << "Ticker:" << tickerIdToString(ticker_id_) << '\n';
  {
    auto ask_itr = asks_by_price_;
    for (size_t count = 0; ask_itr; ++count) {
      ss << "ASKS L:" << count << " => ";
      auto next_ask_itr = (ask_itr->next_entry_ == asks_by_price_ ? nullptr : ask_itr->next_entry_);
      printer(ask_itr);
      ask_itr = next_ask_itr;
    }
  }

  ss << "\n                          X\n\n";

  {
    auto bid_itr = bids_by_price_;
    for (size_t count = 0; bid_itr; ++count) {
      ss << "BIDS L:" << count << " => ";
      auto next_bid_itr = (bid_itr->next_entry_ == bids_by_price_ ? nullptr : bid_itr->next_entry_);
      printer(bid_itr);
      bid_itr = next_bid_itr;
    }
  }

  return ss.str();
}

}
