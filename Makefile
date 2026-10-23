# CacheLab build. Requires g++ (or clang++) with C++17 support and GNU make.
CXX      ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Wpedantic
INCLUDES := -Iinclude
BUILD    := build

LIB_SRCS   := src/cache.cpp src/trace.cpp
BENCH_SRCS := src/matmul.cpp src/bench_main.cpp
OPT_LEVELS := O0 O1 O2 O3 O3native
BENCH_BINS := $(addprefix $(BUILD)/matmul_bench_,$(OPT_LEVELS))

.PHONY: all sim bench-all test pytest check clean help
all: sim bench-all $(BUILD)/test_cache

sim: $(BUILD)/cachesim

$(BUILD)/cachesim: src/cachesim_main.cpp $(LIB_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -O2 $(INCLUDES) $^ -o $@

$(BUILD)/test_cache: tests/test_cache.cpp $(LIB_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -O1 -g $(INCLUDES) $^ -o $@

# One benchmark binary per optimisation level so they can be compared side by side.
bench-all: $(BENCH_BINS)

$(BUILD)/matmul_bench_O3native: $(BENCH_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -O3 -march=native $(INCLUDES) $^ -o $@

$(BUILD)/matmul_bench_O%: $(BENCH_SRCS) | $(BUILD)
	$(CXX) $(CXXFLAGS) -O$* $(INCLUDES) $^ -o $@

test: $(BUILD)/test_cache
	./$(BUILD)/test_cache

pytest: sim bench-all
	python3 -m pytest tests -q

check: test pytest

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD)

help:
	@echo "make all        build simulator, benchmark binaries (O0-O3, O3native) and unit tests"
	@echo "make test       run C++ unit tests"
	@echo "make pytest     run Python integration tests"
	@echo "make check      run everything"
	@echo "make clean      remove build/"
