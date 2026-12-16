CXX ?= g++
CXXFLAGS ?= -O2 -std=c++11 -Wall -Wextra
ARDUINO_CLI ?= arduino-cli
FQBN ?= arduino:avr:uno
SKETCH ?= 10-mindglide
BUILD_DIR ?= build

.PHONY: all test compare build clean

all: test build

test:
	mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -I$(SKETCH) -o $(BUILD_DIR)/dsp_test tools/dsp_test.cpp
	./$(BUILD_DIR)/dsp_test

compare:
	mkdir -p $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) -I$(SKETCH) -o $(BUILD_DIR)/dsp_order_compare tools/dsp_order_compare.cpp
	./$(BUILD_DIR)/dsp_order_compare

build:
	$(ARDUINO_CLI) compile --fqbn $(FQBN) --warnings all $(SKETCH)

clean:
	rm -rf $(BUILD_DIR)
