#pragma once

#include<iostream>
#include<thread>
#include<string>
#include<utility> // forward/move
#include<pthread.h> // cpu_set/pthread

namespace Common{

inline auto setThreadCore(int core_id) noexcept
{
  cpu_set_t cpuset;
  CPU_ZERO(&cpuset);
  CPU_SET(core_id,&cpuset);
  // pthread_self():返回"当前正在执行这行代码的线程"的 pthread ID
  return (pthread_setaffinity_np(pthread_self(),sizeof(cpu_set_t),&cpuset)==0);
}

// 创建线程，绑核

//名字【左边】的 ...  => 声明/打包:typename... A、A&&... args
//表达式【右边】的 ... => 展开/解包:std::forward<A>(args)...
template<typename T,typename... A>
// 返回 std::thread 对象（移动语义，0 堆分配）。
// 创建失败时让异常传给调用方，由调用方决定如何报告和处理。
inline auto createAndStartThread(int core_id,const std::string &name,T &&func,A &&...args) -> std::thread
{
  return std::thread([core_id,name,func=std::forward<T>(func),...args=std::forward<A>(args)]() mutable {
    // lambda生成的仿函数默认是const ,这里我们要允许修改闭包内的对象 std::move
    if(core_id>=0 && !setThreadCore(core_id))
    {
      std::cerr<<"Failed to set core affinity for "<<name<<" "<<pthread_self()<<" to "<<core_id<<std::endl;
      exit(EXIT_FAILURE);
    }
    std::cerr<<"Set core affinity for "<<name<<" "<<pthread_self()<<" to "<<core_id<<std::endl;
    func(std::move(args)...);
  });
}

}
