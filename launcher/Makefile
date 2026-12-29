# launcher/Makefile

PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

DLC_DEBUG   ?= 0
TARGET_NAME ?= kstuff-dlc.elf
TARGET      := build/$(TARGET_NAME)
SRCS        := main.c ../layer2_dlc_daemon/src/dlc_log.c payloads.S
OBJS        := build/main.o build/dlc_log.o build/payloads.o

CFLAGS := -O2 -Wall -Wextra -Werror -I../layer2_dlc_daemon/include -DDLC_DEBUG=$(DLC_DEBUG)

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS) | build
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

build/main.o: main.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/dlc_log.o: ../layer2_dlc_daemon/src/dlc_log.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/payloads.o: payloads.S | build
	$(CC) -c -o $@ $<

build:
	mkdir -p build

clean:
	rm -rf build
