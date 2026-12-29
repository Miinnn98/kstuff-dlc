# layer2_dlc_daemon/Makefile

PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

DLC_DEBUG ?= 0
TARGET    := build/dlc_daemon.elf
SRCS      := src/main.c \
             src/dlc_log.c \
             src/ini_gen.c \
             src/entitlement_scan.c \
             src/overlay_plan.c \
             src/param_json.c \
             src/dlc_scanner.c \
             src/shellcore_hook.c

OBJS   := $(patsubst src/%.c,build/%.o,$(SRCS))
CFLAGS := -O2 -Wall -Wextra -Werror -Iinclude -DDLC_DEBUG=$(DLC_DEBUG)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS) | build
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

build/%.o: src/%.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

build:
	mkdir -p build

clean:
	rm -rf build
