ROOT_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../..)
CROSS_COMPILE ?= $(ROOT_DIR)/sdk/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin/arm-rockchip830-linux-uclibcgnueabihf-

CC := $(CROSS_COMPILE)gcc
STRIP := $(CROSS_COMPILE)strip
CFLAGS ?= -Os -Wall -Wextra -Werror -std=gnu11
LDFLAGS ?= -ldl

TARGET := rknn-check
SRC := src/rknn-check.c

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)
	$(STRIP) --strip-all $@

clean:
	rm -f $(TARGET)
