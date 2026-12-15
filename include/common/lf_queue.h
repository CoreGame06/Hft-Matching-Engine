#pragma once

#include<iostream>
#include<vector>
#include<atomic>

#include"macro.h"

namespace Common{

template<typename T>
class LFQueue final {

private:
  std::vector<T> store_;
  alignas(64) std::atomic<size_t> next_write_index_ = {0} ;
  alignas(64) std::atomic<size_t> next_read_index_ = {0} ;

public:

LFQueue(std::size_t num_elems):
  store_(num_elems,T()){
  // 容量必须是 2 的幂：这样 index % size 可以等价替换为 index & (size - 1)
  ASSERT(num_elems > 0 && (num_elems & (num_elems - 1)) == 0, "LFQueue size must be a power of 2");
}
  
LFQueue() = delete;
LFQueue(const LFQueue&) = delete;
LFQueue& operator=(const LFQueue&) = delete;
LFQueue(LFQueue&&) = delete;
LFQueue& operator=(LFQueue&&) = delete;

auto getNextToWriteTo() noexcept -> T* {
  if(size()>=store_.size()) [[unlikely]]{
    return nullptr;
  }
  return &store_[next_write_index_.load(std::memory_order_relaxed) & (store_.size() - 1)];
}

auto updateWriteIndex() noexcept{
  // 单生产者消费者 store +1 即可，没必要 fetch_add
  next_write_index_.store(next_write_index_.load(std::memory_order_relaxed) + 1,
                          std::memory_order_release);
}

auto getNextToRead() const noexcept -> const T*{
  if(size()==0) [[unlikely]]{
    return nullptr;
  }
  return &store_[next_read_index_.load(std::memory_order_relaxed) & (store_.size() - 1)];

} // 这里说明返回值 规避 auto 对 nullptr 和指针的类型推导歧义

auto updateReadIndex() noexcept{

  next_read_index_.store(next_read_index_.load(std::memory_order_relaxed) + 1,
                         std::memory_order_release);
}

auto size() const noexcept -> size_t {
  const size_t w = next_write_index_.load(std::memory_order_acquire);
  const size_t r = next_read_index_.load(std::memory_order_acquire);
  return (w>=r)? w-r: 0; // 这里不会成环 w和r的更新都是++
}

};

}