cmake_minimum_required(VERSION 3.16)
project(CacheLab VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wpedantic)

# Simulator library + CLI
add_library(cachelab STATIC src/cache.cpp src/trace.cpp)
target_include_directories(cachelab PUBLIC include)

add_executable(cachesim src/cachesim_main.cpp)
target_link_libraries(cachesim PRIVATE cachelab)

# Benchmark: one binary per optimisation level, mirroring the Makefile.
# (Per-target flags are appended after CMAKE_CXX_FLAGS_<CONFIG>, so they win.)
set(BENCH_SRCS src/matmul.cpp src/bench_main.cpp)
foreach(level O0 O1 O2 O3)
  add_executable(matmul_bench_${level} ${BENCH_SRCS})
  target_include_directories(matmul_bench_${level} PRIVATE include)
  target_compile_options(matmul_bench_${level} PRIVATE -${level})
endforeach()
add_executable(matmul_bench_O3native ${BENCH_SRCS})
target_include_directories(matmul_bench_O3native PRIVATE include)
target_compile_options(matmul_bench_O3native PRIVATE -O3 -march=native)

# Unit tests
enable_testing()
add_executable(test_cache tests/test_cache.cpp)
target_link_libraries(test_cache PRIVATE cachelab)
add_test(NAME unit_tests COMMAND test_cache)
