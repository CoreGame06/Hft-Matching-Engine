#pragma once  

#include<atomic>
#include<thread>

#include"client_request.h"
#include"client_response.h"
#include"lf_queue.h"
#include"logging.h"
#include"market_update.h"
#include"me_order_book.h"

namespace Exchange{

using namespace Common;

class MatchingEngine final{

public:
  MatchingEngine(ClientRequestLFQueue *client_requests,
                ClientResponseLFQueue *client_responses,
                MEMarketUpdateLFQueue *market_updates);
  ~MatchingEngine();

  auto start(int core_id = -1) -> void;
  auto stop() noexcept -> void;
  // main() 停机时严格遵守“从上游到下游依次停”（先停上游进单 → 调
  // matching_engine.stop() 并等待退出，期间下游消费者继续排空队列 → 最后再停下游消费者）。

  auto sendClientResponse(const MEClientResponse *client_response) noexcept -> void
  {

    auto next_write = outgoing_ogw_responses_ -> getNextToWriteTo();
    // 容量不足策略：客户回报不能丢，队列满时在这里暂停整个撮合线程，所有标的一起等待。
    // 消费者腾出空位后，先写入当前回报，再继续当前请求及后续请求，不跳过输入队列中的请求。
    while (!next_write) [[unlikely]] {
      // 仅提示调度器让出执行机会，不保证消费者立即运行。
      std::this_thread::yield();
      next_write = outgoing_ogw_responses_->getNextToWriteTo();
    }
    // 解引用复制数据
    *next_write = *client_response; 
    
    outgoing_ogw_responses_ -> updateWriteIndex();
    logger_.log("%:% %() % Sending MEClientResponse[type:% client:% ticker:% coid:% moid:% side:% exec_qty:% leaves_qty:% price:%]\n",
                __FILE__, __LINE__, __FUNCTION__, Common::getCurrentTimestamp(),
                clientResponseTypeToString(client_response->type_),
                client_response->client_id_, client_response->ticker_id_,
                client_response->client_order_id_, client_response->market_order_id_,
                sideToString(client_response->side_),
                client_response->exec_qty_, client_response->leaves_qty_,
                client_response->price_);
  }

  auto sendMarketUpdate(const MEMarketUpdate *market_update) noexcept -> void
  {
    auto next_write = outgoing_md_updates_->getNextToWriteTo();
    // 行情队列满时同样暂停整个撮合线程，等待当前行情成功入队
    while (!next_write) [[unlikely]] {
      std::this_thread::yield();
      next_write = outgoing_md_updates_->getNextToWriteTo();
    }
    *next_write = *market_update;
    outgoing_md_updates_ -> updateWriteIndex();
    logger_.log("%:% %() % Sending MEMarketUpdate[type:% ticker:% oid:% side:% qty:% price:% priority:%]\n",
                __FILE__, __LINE__, __FUNCTION__, Common::getCurrentTimestamp(),
                marketUpdateTypeToString(market_update->type_),
                market_update->ticker_id_, market_update->order_id_,
                sideToString(market_update->side_),
                market_update->qty_, market_update->price_,
                market_update->priority_);
  }

  MatchingEngine() = delete;
  MatchingEngine(const MatchingEngine &) = delete;
  MatchingEngine(MatchingEngine &&) = delete;
  MatchingEngine &operator=(const MatchingEngine &) = delete;
  MatchingEngine &operator=(MatchingEngine &&) = delete;

private:
  auto run() noexcept -> void;

  auto processClientRequest(const MEClientRequest *client_request) noexcept -> void;

private:
  
// 队列由外部创建，然后将地址传给 MatchingEngine。
// MatchingEngine 不负责持有
  ClientRequestLFQueue *incoming_requests_ = nullptr;
  ClientResponseLFQueue *outgoing_ogw_responses_ = nullptr;
  MEMarketUpdateLFQueue *outgoing_md_updates_ = nullptr;

  std::atomic<bool> run_{false}; // 引擎的运行标志
  std::thread engine_thread_; // 直接持有线程对象

  Logger logger_;
  OrderBookHashMap ticker_order_book_{}; // 管理所有ticker账本

};

}
