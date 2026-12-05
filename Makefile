CXX      ?= g++
CXXFLAGS := -std=c++17 -O2 -ffp-contract=off -Wall -Wextra -Wpedantic -Werror -pthread
BUILD    := build
LIB_SRC  := src/daycount.cpp src/schedule.cpp src/curve.cpp src/bond.cpp src/elasticity.cpp src/batch.cpp
LIB_OBJ  := $(LIB_SRC:src/%.cpp=$(BUILD)/%.o)

.PHONY: all build clean
all: build

build: $(BUILD)/ypx

$(BUILD)/%.o: src/%.cpp $(wildcard src/*.hpp)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/ypx: src/main.cpp $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) -Isrc $^ -o $@

clean:
	rm -rf $(BUILD)