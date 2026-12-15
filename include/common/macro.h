#pragma once

#include <cstdlib>
#include <iostream>
#include <string_view>

// 仅在 ASSERT 检查失败时调用，保留打印错误并退出的行为。
[[noreturn]] inline void assertFailure(std::string_view msg) noexcept
{
  std::cerr << "ASSERT : " << msg << std::endl;
  std::exit(EXIT_FAILURE);
}

// 条件只计算一次；错误消息（包括拼接、std::format）仅在检查失败时生成。
// do ... while (false) 将宏包装成一条语句，可安全用于 if / else；检查不受 NDEBUG 影响。
#define ASSERT(condition, message)          \
  do {                                     \
    if (!(condition)) [[unlikely]] {        \
      ::assertFailure((message));          \
    }                                      \
  } while (false)

// inline 防止头文件被多个 .cpp 包含导致链接阶段重复定义
[[noreturn]] inline void FATAL(std::string_view msg) noexcept
{
  std::cerr << "FATAL : " << msg << std::endl;
  std::exit(EXIT_FAILURE);
}

// 不退出的控制台警告宏
#define WARN(msg) \
  std::cerr << "WARN [" << __FILE__ << ":" << __LINE__ << "] " << msg << std::endl
