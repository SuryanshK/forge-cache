.PHONY: build test run clean

CXX ?= c++
BUILD_DIR ?= build
CPPFLAGS := -I.
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -Wpedantic -pthread

CORE_SOURCES := src/store.cpp src/protocol.cpp src/persistence.cpp src/server.cpp
SERVER := $(BUILD_DIR)/forgecache
TEST_BINARY := $(BUILD_DIR)/test_store

build: $(SERVER)


$(SERVER): $(CORE_SOURCES) src/main.cpp store.hpp protocol.hpp persistence.hpp server.hpp
	mkdir -p $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(CORE_SOURCES) src/main.cpp -o $@

$(TEST_BINARY): $(CORE_SOURCES) tests/test_store.cpp store.hpp protocol.hpp persistence.hpp server.hpp
	mkdir -p $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(CORE_SOURCES) tests/test_store.cpp -o $@

test: $(TEST_BINARY)
	./$(TEST_BINARY)
	python3 tests/integration_test.py ./$(SERVER)

run: $(SERVER)
	./$(SERVER)

clean:
	rm -rf $(BUILD_DIR)
