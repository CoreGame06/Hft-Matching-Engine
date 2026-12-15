#pragma once

#include<string>
#include<chrono>
#include<cstdint>
#include<format>
#include <iterator>

namespace Common{

using Nanos = int64_t;

// Strong Type 强类型包装
// pushValue(LogTimestamp)；
struct LogTimestamp {
    Nanos nanos;
};

constexpr Nanos NANOS_TO_MICROS = 1000;    // 1 微秒 = 1000 纳秒
constexpr Nanos MICROS_TO_MILLIS = 1000;   // 1 毫秒 = 1000 微秒
constexpr Nanos MILLIS_TO_SECS = 1000;     // 1 秒 = 1000 毫秒
constexpr Nanos NANOS_TO_MILLIS = NANOS_TO_MICROS * MICROS_TO_MILLIS;  // 1,000,000
constexpr Nanos NANOS_TO_SECS = NANOS_TO_MILLIS * MILLIS_TO_SECS;      // 1,000,000,000

inline auto getCurrentNanos() noexcept{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}

// 热路径调用：只取纳秒整数，不做字符串格式化
[[nodiscard]] inline auto getCurrentTimestamp() noexcept -> LogTimestamp {
  return LogTimestamp{getCurrentNanos()};
}

// 后台线程调用：把纳秒整数转回日期字符串（复用 time_str 避免反复分配堆内存）
inline auto formatNanosToTimeStr(Nanos nanos, std::string *time_str) -> std::string & {
  using namespace std::chrono;
  time_str->clear();
  const auto tp = sys_time<nanoseconds>{nanoseconds{nanos}};
  // 不新建字符串，直接把格式化的字符写进dst
  std::format_to(std::back_inserter(*time_str), "{:%F %T}", tp);
  return *time_str;
}

}
