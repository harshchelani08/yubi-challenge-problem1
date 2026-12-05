CXX      ?= g++
CXXFLAGS := -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror -pthread
BUILD    := build
LIB_SRC  := src/daycount.cpp src/schedule.cpp src/curve.cpp src/bond.cpp src/elasticity.cpp src/batch.cpp
LIB_OBJ  := $(LIB_SRC:src/%.cpp=$(BUILD)/%.o)

.PHONY: all build test clean
all: build

build: $(BUILD)/ypx $(BUILD)/ypx_tests

$(BUILD)/%.o: src/%.cpp $(wildcard src/*.hpp)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/ypx: src/main.cpp $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) -Isrc $^ -o $@
$(BUILD)/ypx_tests: tests/test_main.cpp $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) -Isrc $^ -o $@

test: build
	$(BUILD)/ypx_tests

clean:
	rm -rf $(BUILD)