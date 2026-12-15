cmake_minimum_required(VERSION 3.20)

project(hft_system
    VERSION 0.1.0
    DESCRIPTION "Low-Latency Trading & Exchange System in Modern C++20"
    LANGUAGES CXX
)

# ======================== 全局编译标准与配置 ========================
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type (Debug, Release, RelWithDebInfo)" FORCE)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

find_package(Threads REQUIRED)

# ======================== 1. 基础与并发组件库 (Header-Only) ========================
add_library(hft_common INTERFACE)
target_include_directories(hft_common INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include/common
)
target_link_libraries(hft_common INTERFACE Threads::Threads)

# ======================== 2. 交易所核心库 (撮合引擎 / 订单簿 / 内部协议) ========================
add_library(hft_exchange STATIC
    src/exchange/matcher/me_order_book.cpp
    src/exchange/matcher/matching_engine.cpp
)
target_include_directories(hft_exchange PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/include/exchange
    ${CMAKE_CURRENT_SOURCE_DIR}/include/exchange/matcher
    ${CMAKE_CURRENT_SOURCE_DIR}/include/exchange/order_server
    ${CMAKE_CURRENT_SOURCE_DIR}/include/exchange/market_data
)
target_link_libraries(hft_exchange PUBLIC hft_common)

# ======================== 3. 低延迟网络库与示例 (存在本地网络模块时自动启用) ========================
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/network/tcp_socket.cpp"
   AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/network/tcp_server.cpp")
    add_library(hft_network STATIC
        src/network/tcp_socket.cpp
        src/network/tcp_server.cpp
    )
    target_include_directories(hft_network PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/include/network
    )
    target_link_libraries(hft_network PUBLIC hft_common)

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/examples/socket_example.cpp")
        add_executable(socket_example
            examples/socket_example.cpp
        )
        target_link_libraries(socket_example PRIVATE hft_network)
    endif()
endif()

# 后续扩展示例：
# add_executable(exchange_main src/exchange/exchange_main.cpp)
# target_link_libraries(exchange_main PRIVATE hft_exchange)
