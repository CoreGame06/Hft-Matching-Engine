#pragma once

#include<cstdint>
#include<vector>
#include<string>
#include<memory>
#include<utility>
#include<cstddef>
#include<limits>
#include<new>

#include "macro.h"

namespace Common{

// 槽位固定按 64 字节对齐，大小由对象及空闲标志补齐到 64 字节的整数倍。
template<typename T>
class MemPool final{

private:

static constexpr size_t INVALID_INDEX = std::numeric_limits<size_t>::max();

struct Storage{
  alignas(T) std::byte data[sizeof(T)]; // 按照 T 的对齐要求分配内存
};

struct alignas(64) alignas(T) ObjectBlock{
  union {
    Storage storage_;                  // 占用时：存对象 T
    size_t next_free_ = INVALID_INDEX; // 空闲时：存下一个空闲槽位的下标
  };
  bool is_free_ = true;

  T* asObject() noexcept{
    return reinterpret_cast<T*>(storage_.data);
  }
};

std::vector<ObjectBlock> store_; // 存放 T 类型对象的槽位（Slot）

size_t free_head_ = INVALID_INDEX;

public:

explicit MemPool(std::size_t num_elems): 
  store_(num_elems){
    static_assert(offsetof(ObjectBlock,storage_)==0,"storage_ must be at offset 0 of ObjectBlock");
    // 这里主要是为了后面析构找位置
    if(num_elems > 0){
      free_head_ = 0;
      for(size_t i = 0; i + 1 < num_elems; ++i){
        store_[i].next_free_ = i + 1;
      }
      store_[num_elems - 1].next_free_ = INVALID_INDEX;
    }
  }

template<typename... Args>
T *allocate(Args&&... args) noexcept{
  if (free_head_ == INVALID_INDEX) [[unlikely]]
  {
    WARN("Cannot allocate element: Memory pool is full!");
    return nullptr;
  }

  auto obj_block = &(store_[free_head_]);
  free_head_ = obj_block->next_free_; // 先读出下一个空闲下标，再切 union
  // 告诉编译器union 的内存上是 Storage
  ::new (static_cast<void*>(&obj_block->storage_)) Storage;

  T* ret = std::construct_at(obj_block->asObject(), std::forward<Args>(args)...);
  obj_block->is_free_ = false;
  return ret;
}

  auto deallocate(const T* elem) noexcept{ 
    const auto base_addr = reinterpret_cast<std::uintptr_t>(store_.data());
    const auto elem_addr = reinterpret_cast<std::uintptr_t>(elem);
    const auto offset = elem_addr - base_addr;
    const auto elem_index = offset / sizeof(ObjectBlock);
    ASSERT(elem != nullptr && elem_addr >= base_addr &&
           offset % sizeof(ObjectBlock) == 0 && elem_index < store_.size(),
           "Element being deallocated does not belong to this Memory pool.");
    ASSERT(!store_[elem_index].is_free_,"Expected in-use ObjectBlock at index:"+std::to_string(elem_index));
    std::destroy_at(elem); // 析构函数天然允许作用于 const 对象，无需 const_cast

    store_[elem_index].is_free_ = true;
    store_[elem_index].next_free_ = free_head_;
    free_head_ = elem_index;
  }

~MemPool()
{
  for(auto& block:store_)
  {
    if(!block.is_free_){
      std::destroy_at(std::launder(block.asObject()));
      block.is_free_ = true;
    }
  }
}

MemPool() = delete;
MemPool(const MemPool&) = delete;
MemPool& operator=(const MemPool &) = delete;
MemPool(MemPool&&) = delete;
MemPool& operator=(MemPool&&) = delete;

};

}


/*

    // 1. 构造 MemPool
    Common::MemPool<Order> pool(4);

    // 2. allocate：传给 Order(id, price) 的参数，在空槽位原地构造对象
    Order *o1 = pool.allocate(101, 500);
    Order *o2 = pool.allocate(102, 505);

    // 3. deallocate：析构 o1，并把 0 号槽位头插回 free_head_
    pool.deallocate(o1);

    Order *o3 = pool.allocate(103, 510);
*/