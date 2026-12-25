CXX      := clang++
MODE     ?= debug
BUILD    := build/$(MODE)

CXXFLAGS := -std=c++20 -Wall -Wextra -Wpedantic -g -O0 -Isrc -MMD -MP
LDFLAGS  :=
ifeq ($(MODE),asan)
  CXXFLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
  LDFLAGS  += -fsanitize=address,undefined
endif

LIB_SRCS := $(wildcard src/util/*.cpp src/wal/*.cpp src/db/*.cpp src/memtable/*.cpp src/sstable/*.cpp)
LIB_OBJS := $(LIB_SRCS:%.cpp=$(BUILD)/%.o)
MAIN_OBJ := $(BUILD)/src/cli/main.o
BIN      := $(BUILD)/picodb

TEST_SRCS := $(wildcard tests/*.cpp)
TEST_OBJS := $(TEST_SRCS:%.cpp=$(BUILD)/%.o)
TEST_BIN  := $(BUILD)/run_tests

SST_DUMP_OBJ := $(BUILD)/tools/sst_dump.o
SST_DUMP     := $(BUILD)/sst_dump

.PHONY: all asan run test clean

all: $(BIN) $(SST_DUMP)

$(BIN): $(MAIN_OBJ) $(LIB_OBJS)
	$(CXX) $(LDFLAGS) $^ -o $@

$(TEST_BIN): $(TEST_OBJS) $(LIB_OBJS)
	$(CXX) $(LDFLAGS) $^ -o $@

$(SST_DUMP): $(SST_DUMP_OBJ) $(LIB_OBJS)
	$(CXX) $(LDFLAGS) $^ -o $@

$(BUILD)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

asan:
	$(MAKE) MODE=asan

run: $(BIN)
	./$(BIN)

test: $(TEST_BIN)
	./$(TEST_BIN)

clean:
	rm -rf build

-include $(MAIN_OBJ:.o=.d) $(LIB_OBJS:.o=.d) $(TEST_OBJS:.o=.d) $(SST_DUMP_OBJ:.o=.d)
