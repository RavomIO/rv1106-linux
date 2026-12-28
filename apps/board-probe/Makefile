REPO_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
DEFAULT_CROSS_COMPILE := $(REPO_ROOT)/sdk/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin/arm-rockchip830-linux-uclibcgnueabihf-

CROSS_COMPILE ?= $(DEFAULT_CROSS_COMPILE)
CC := $(CROSS_COMPILE)gcc

CFLAGS ?= -O2
ALL_CFLAGS := -std=gnu99 -Wall -Wextra $(CFLAGS)
LDFLAGS ?=

TARGET := board-probe
SRCS := src/main.c

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CC) $(ALL_CFLAGS) -o $@ $(SRCS) $(LDFLAGS)

clean:
	rm -f $(TARGET)
