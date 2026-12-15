#include<format>
#include<exception>

#include"macro.h"
#include"thread_utils.h"
#include"time_utils.h"
#include"matching_engine.h"

namespace Exchange{

MatchingEngine::MatchingEngine(ClientRequestLFQueue *client_requests,
ClientResponseLFQueue* client_response,MEMarketUpdateLFQueue* market_updates)
  :incoming_requests_(client_requests),
   outgoing_ogw_responses_(client_response),
   outgoing_md_updates_(market_updates),
   logger_("exchange_matching_engine.log")
   { // 这里的 ticker_order_book_.size() 在编译器就已经确定了
     // constexpr size_t ME_MAX_TICKERS = 8;
    for(size_t i = 0 ; i<ticker_order_book_.size();++i)
      ticker_order_book_[i] = std::make_unique<MEOrderBook>(i,&logger_,this);
   }
  
MatchingEngine::~MatchingEngine()
{
  stop();  
  if(engine_thread_.joinable())
    engine_thread_.join();
  // RAII 不用手动释放 ticker_order_book_
}

auto MatchingEngine::start(int core_id) -> void{
  // 同一实例只启动一次；stop() 后也不通过 start() 重启。
  // 即使运行结束，线程在 join 前仍然 joinable；仅检查 run_ 无法防止重复启动。
  if (engine_thread_.joinable())
    return;

  run_.store(true,std::memory_order_relaxed);
  try {
    engine_thread_ = Common::createAndStartThread(core_id, "Exchange/MatchingEngine", [this](){run();});
  } catch (const std::exception &error) {
    run_.store(false, std::memory_order_relaxed);
    FATAL(std::format("Failed to start MatchingEngine: {}", error.what()));
  }
}

auto MatchingEngine::stop() noexcept -> void{

  run_.store(false,std::memory_order_relaxed); 
}

auto MatchingEngine::processClientRequest(const MEClientRequest *client_request) noexcept -> void{
  // 先进行校验
  if (client_request->ticker_id_ >= ticker_order_book_.size()) [[unlikely]] {
    const bool is_cancel = (client_request->type_ == ClientRequestType::CANCEL);
    const MEClientResponse response{
        .type_ = is_cancel ? ClientResponseType::CANCEL_REJECTED : ClientResponseType::REJECTED,
        .client_id_ = client_request->client_id_,
        .ticker_id_ = client_request->ticker_id_,
        .client_order_id_ = client_request->order_id_};
    sendClientResponse(&response);
    return;
  }
  // unique_ptr 不可以拷贝，这里引用
  auto &order_book = ticker_order_book_[client_request->ticker_id_];
  switch (client_request->type_)
  {
    case ClientRequestType::NEW:{
      order_book->add(client_request->client_id_,client_request->order_id_,
                      client_request->ticker_id_,client_request->side_,
                      client_request->price_,client_request->qty_);
      break;
    }
    case ClientRequestType::CANCEL: {
      order_book->cancel(client_request->client_id_,client_request->order_id_,
                        client_request->ticker_id_);
      break;
    }

    default: {
      FATAL(std::format("Received invalid client-request-type:{}",
                        clientRequestTypeToString(client_request->type_)));
      break;
    }
  }
}

auto MatchingEngine::run() noexcept -> void{
  logger_.log("%:% %() %\n", __FILE__, __LINE__, __FUNCTION__,
              Common::getCurrentTimestamp());

  while(run_.load(std::memory_order_relaxed)){
    // 撮合引擎轮询
    const auto me_client_request = incoming_requests_->getNextToRead(); // 不返回完整对象，只返回地址，更高效
    if(me_client_request)[[likely]]{
      processClientRequest(me_client_request);
      logger_.log("%:% %() % Processing MEClientRequest[type:% client:% ticker:% oid:% side:% qty:% price:%]\n",
                  __FILE__, __LINE__, __FUNCTION__, Common::getCurrentTimestamp(),
                  clientRequestTypeToString(me_client_request->type_),
                  me_client_request->client_id_, me_client_request->ticker_id_,
                  me_client_request->order_id_, sideToString(me_client_request->side_),
                  me_client_request->qty_, me_client_request->price_);
      incoming_requests_->updateReadIndex();
    }
  }
}

}
