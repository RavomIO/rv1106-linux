ROOT_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
DEFAULT_CROSS_COMPILE := $(ROOT_DIR)/sdk/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin/arm-rockchip830-linux-uclibcgnueabihf-

CROSS_COMPILE ?= $(DEFAULT_CROSS_COMPILE)
CC := $(CROSS_COMPILE)gcc
STRIP := $(CROSS_COMPILE)strip
HOST_CC ?= gcc

COMMON_FLAGS := -std=c11 -Wall -Wextra -Werror -Wpedantic -Isrc
CFLAGS ?= -Os $(COMMON_FLAGS)
HOST_CFLAGS ?= -O2 -g $(COMMON_FLAGS)
LDFLAGS ?=

TARGET := pawn-proto
TEST_BIN := test_pawn_proto
LIB_SRCS := src/pawn_proto.c
APP_SRCS := src/main.c $(LIB_SRCS)
TEST_SRCS := tests/test_pawn_proto.c $(LIB_SRCS)

.PHONY: all test clean

all: $(TARGET)

$(TARGET): $(APP_SRCS) src/pawn_proto.h
	@if [ ! -x "$(CC)" ]; then \
		echo "Cross-compiler not found: $(CC)"; \
		echo "Override CROSS_COMPILE or fetch the Luckfox SDK toolchain first."; \
		exit 1; \
	fi
	$(CC) $(CFLAGS) -o $@ $(APP_SRCS) $(LDFLAGS)
	$(STRIP) --strip-all $@

$(TEST_BIN): $(TEST_SRCS) src/pawn_proto.h
	$(HOST_CC) $(HOST_CFLAGS) -o $@ $(TEST_SRCS)

test: $(TEST_BIN)
	./$(TEST_BIN)

clean:
	rm -f $(TARGET) $(TEST_BIN)
