CXX      ?= g++
CXXFLAGS := -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror -pthread
BUILD    := build
LIB_SRC  := src/daycount.cpp src/schedule.cpp src/curve.cpp src/bond.cpp src/elasticity.cpp src/batch.cpp
LIB_OBJ  := $(LIB_SRC:src/%.cpp=$(BUILD)/%.o)

.PHONY: all build test bench run clean
all: build

build: $(BUILD)/ypx $(BUILD)/ypx_tests $(BUILD)/ypx_bench

$(BUILD)/%.o: src/%.cpp $(wildcard src/*.hpp)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/ypx: src/main.cpp $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) -Isrc $^ -o $@
$(BUILD)/ypx_bench: src/bench.cpp $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) -Isrc $^ -o $@
$(BUILD)/ypx_tests: tests/test_main.cpp $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) -Isrc $^ -o $@

test: build
	$(BUILD)/ypx_tests

bench: build
	$(BUILD)/ypx_bench 200000

# One command: build -> invariant tests -> price the sample book (with curve) -> short benchmark.
run: build
	$(BUILD)/ypx_tests
	@echo "---- sample book ----"
	$(BUILD)/ypx price --input data/sample_bonds.csv --holidays data/holidays.txt --curve data/sample_curve.csv
	@echo "---- demand elasticity ----"
	$(BUILD)/ypx elasticity --input data/sample_demand.csv --unit-cost 99.5
	@echo "---- benchmark ----"
	$(BUILD)/ypx_bench 200000

clean:
	rm -rf $(BUILD)
