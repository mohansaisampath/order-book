cmake_minimum_required(VERSION 3.20)
project(order_book LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

add_library(orderbook src/order_book.cpp)
target_include_directories(orderbook PUBLIC src)

enable_testing()

add_executable(tests tests/test_order_book.cpp)
target_link_libraries(tests PRIVATE orderbook)
target_include_directories(tests PRIVATE sim)
add_test(NAME order_book COMMAND tests)

add_executable(experiment sim/experiment.cpp)
target_link_libraries(experiment PRIVATE orderbook)

add_executable(bench bench/bench.cpp)
target_link_libraries(bench PRIVATE orderbook)