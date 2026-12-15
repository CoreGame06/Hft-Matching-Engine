#pragma once

#include<string>
#include<string_view>
#include<cstring>
#include<algorithm>
#include<fstream>
#include<atomic>
#include<thread>
#include<chrono>

#include"macro.h"
#include"lf_queue.h"
#include"thread_utils.h"
#include"time_utils.h"

// log() — 格式串解析 -> pushValue() — 数据编码 -> LFQueue — 数据传输 -> flushQueue() — 数据解码与格式化


namespace Common{
  constexpr size_t LOG_QUEUE_SIZE = 8*1024*1024; // 元素个数 8MB
  constexpr size_t LOG_CHUNK_SIZE = 8;
  enum class LogType:int8_t{ // 强类型枚举，只占用一字节
    CHAR = 0,
    INTEGER = 1,
    LONG_INTEGER = 2,
    LONG_LONG_INTEGER = 3,
    UNSIGNED_INTEGER = 4,
    UNSIGNED_LONG_INTEGER = 5,
    UNSIGNED_LONG_LONG_INTEGER = 6,
    FLOAT = 7,
    DOUBLE = 8,
    STRING = 9,
    TIMESTAMP = 10
  };


  struct LogElement{ // 保存下一个要推送到队列中的值
    LogType type_ = LogType::CHAR;
    uint8_t len_ = 0; // 占用1字节，原来也要padding
    union {
      char c;
      int i;
      long l;
      long long ll;
      unsigned u;
      unsigned long ul;
      unsigned long long ull;
      float f;
      double d;  
      char s[LOG_CHUNK_SIZE];
      Nanos ts;
    } u_;
  };
  static_assert(sizeof(LogElement)==16,"LogElement should stay 16 bytes");

class Logger final{
  
private:
  const std::string file_name_;
  std::ofstream file_;
  LFQueue<LogElement> queue_;
  std::atomic<bool> running_ = {true};
  std::thread logger_thread_;

public:

  auto flushQueue() noexcept{

    std::string time_str;

    while(running_.load(std::memory_order_acquire))
    {
      for(auto next = queue_.getNextToRead();next;next = queue_.getNextToRead())
      {
        switch (next->type_)
        {
        case LogType::CHAR:
          file_<<next->u_.c;
          break;
        case LogType::INTEGER:
          file_ << next->u_.i;
          break;
        case LogType::LONG_INTEGER:
          file_ << next->u_.l;
          break;
        case LogType::LONG_LONG_INTEGER:
          file_ << next->u_.ll;
          break;
        case LogType::UNSIGNED_INTEGER:
          file_ << next->u_.u;
          break;
        case LogType::UNSIGNED_LONG_INTEGER:
          file_ << next->u_.ul;
          break;
        case LogType::UNSIGNED_LONG_LONG_INTEGER:
          file_ << next->u_.ull;
          break;
        case LogType::FLOAT:
          file_ << next->u_.f;
          break;
        case LogType::DOUBLE:
          file_ << next->u_.d;
          break;
        case LogType::STRING:
          file_.write(next->u_.s,next->len_); 
          // u_.s 是 char[8]，装满 8 个字符时结尾没有 '\0'
          break;
        case LogType::TIMESTAMP:
          file_ << formatNanosToTimeStr(next->u_.ts, &time_str);
          break;
        }
      queue_.updateReadIndex();
      }
      file_.flush();

      using namespace std::literals::chrono_literals;
      std::this_thread::sleep_for(10ms); // 定时轮询
    }
  }

  explicit Logger(const std::string &file_name)
    : file_name_(file_name),queue_(LOG_QUEUE_SIZE){
      file_.open(file_name);
      ASSERT(file_.is_open(),"Could not open log file:" + file_name);
      logger_thread_ = createAndStartThread(-1,"Common/Logger" + file_name_,
      [this](){flushQueue();});
      ASSERT(logger_thread_.joinable(),"Failed to start Logger thread.");
    }

  ~Logger(){
    std::string time_str;
    std::cerr<<Common::formatNanosToTimeStr(Common::getCurrentNanos(), &time_str)<<" Flushing and closing Logger for "<<file_name_<<std::endl;

    while(queue_.size())
    {
      using namespace std::literals::chrono_literals;
      std::this_thread::sleep_for(100ms);
    }

    running_.store(false,std::memory_order_release);
    if (logger_thread_.joinable()) {
      logger_thread_.join();
    }

    file_.close();
    std::cerr<<Common::formatNanosToTimeStr(Common::getCurrentNanos(), &time_str)<<" Logger for "<<file_name_<<" exiting." <<std::endl;
  }

  auto pushValue(const LogElement &log_element) noexcept {
    auto *slot = queue_.getNextToWriteTo();
    if(slot==nullptr) [[unlikely]]
      return;
    *slot = log_element;
    queue_.updateWriteIndex();
  }

  auto pushValue(const char value) noexcept {
    pushValue(LogElement{LogType::CHAR, 0, {.c = value}});
  }

  auto pushValue(const int value) noexcept {
    pushValue(LogElement{LogType::INTEGER, 0, {.i = value}});
  }

  auto pushValue(const long value) noexcept {
    pushValue(LogElement{LogType::LONG_INTEGER, 0, {.l = value}});
  }

  auto pushValue(const long long value) noexcept {
    pushValue(LogElement{LogType::LONG_LONG_INTEGER, 0, {.ll = value}});
  }

  auto pushValue(const unsigned value) noexcept {
    pushValue(LogElement{LogType::UNSIGNED_INTEGER, 0, {.u = value}});
  }

  auto pushValue(const uint8_t value) noexcept {
    pushValue(static_cast<unsigned>(value));
  }

  auto pushValue(const unsigned long value) noexcept {
    pushValue(LogElement{LogType::UNSIGNED_LONG_INTEGER, 0, {.ul = value}});
  }

  auto pushValue(const unsigned long long value) noexcept {
    pushValue(LogElement{LogType::UNSIGNED_LONG_LONG_INTEGER, 0, {.ull = value}});
  }

  auto pushValue(const float value) noexcept {
    pushValue(LogElement{LogType::FLOAT, 0, {.f = value}});
  }

  auto pushValue(const double value) noexcept {
    pushValue(LogElement{LogType::DOUBLE, 0, {.d = value}});
  }

  // 每 LOG_CHUNK_SIZE(8) 个字符打包成一个元素入队，原子操作次数约降为逐字符入队的 1/8
  auto pushValue(std::string_view sv) noexcept {
    while (!sv.empty()) {
      const auto n = std::min(sv.size(), LOG_CHUNK_SIZE);
      LogElement e{LogType::STRING, static_cast<uint8_t>(n), {}};
      std::memcpy(e.u_.s, sv.data(), n);
      pushValue(e);
      sv.remove_prefix(n); //把视图的起点后移 n 个字符、长度减 n
    }
  }

  auto pushValue(const LogTimestamp value) noexcept {
      pushValue(LogElement{LogType::TIMESTAMP, 0, {.ts = value.nanos}});
  }

  auto pushValue(const char *value) noexcept {
    pushValue(std::string_view{value});
  }

  auto pushValue(const std::string &value) noexcept {
    pushValue(std::string_view{value}); // 直接用 size()，不用再 strlen
  }
  
  template<typename T,typename...A>
  auto log(const char *s, const T &value,const A &... args) noexcept{
    while(*s){
      const char *p = s;
      while(*p && *p != '%') ++p;                        // 找到下一个 '%'
      if(p != s) pushValue(std::string_view(s, p - s));  // 普通文本整段推入
      if(*p == '\0') break;
      if(*(p+1) == '%') [[unlikely]] {                   // "%%" 输出一个 '%'
        pushValue('%');
        s = p + 2;
        continue;
      }
      pushValue(value);
      log(p + 1, args ...);
      return;
    }
    FATAL("extra arguments provided to log()"); // 走到这里说明多传了一个参数
    //log("hello\n", 42); 格式串里没有 %，但给了参数 42
  }
  
  // 承接log(s+1,args ...)中 args为空的情况
  auto log(const char *s) noexcept{
    while(*s)
    {
      const char *p = s;
      while(*p && *p != '%') ++p;                        // 找到下一个 '%'
      if(p != s) pushValue(std::string_view(s, p - s));  // 普通文本整段推入
      if(*p == '\0') break;
      if(*(p+1) == '%') [[unlikely]] {                   // "%%" 输出一个 '%'
        pushValue('%');
        s = p + 2;
        continue;
      }
      FATAL("missing arguments to log()");               // 还有 '%' 但没有参数了
    }
  }

  Logger() = delete;
  Logger(const Logger &) = delete;
  Logger(Logger&&) = delete;
  Logger &operator=(const Logger &) = delete;
  Logger &operator=(Logger &&) = delete;

};



}

