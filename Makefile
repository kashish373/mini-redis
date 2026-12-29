CXX ?= c++
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++20 -Wall -Wextra -Wpedantic -Wshadow -pthread -MMD -MP -Isrc $(SANITIZE)
BUILD ?= build

LIB = store command_processor snapshot_file thread_pool connection server
LIB_OBJECTS = $(LIB:%=$(BUILD)/%.o)
PROGRAMS = $(BUILD)/miniredis-server $(BUILD)/miniredis-client $(BUILD)/miniredis-load-test

all: $(PROGRAMS)

$(BUILD)/miniredis-server: $(BUILD)/server_main.o $(LIB_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/miniredis-client: $(BUILD)/client_main.o $(LIB_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/miniredis-load-test: $(BUILD)/load_test_main.o $(LIB_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/tests: $(BUILD)/tests.o $(LIB_OBJECTS)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/%.o: src/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/%.o: tests/%.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD):
	mkdir -p $@

test: $(BUILD)/tests
	$(BUILD)/tests

# Run the same tests with tools that detect memory errors and data races.
test-memory:
	$(MAKE) test BUILD=build-memory SANITIZE="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"

test-threads:
	$(MAKE) test BUILD=build-threads SANITIZE="-O1 -g -fsanitize=thread"

clean:
	rm -rf build build-memory build-threads

.PHONY: all test test-memory test-threads clean
-include $(wildcard $(BUILD)/*.d)
