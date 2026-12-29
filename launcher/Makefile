# launcher/Makefile

PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

TARGET := build/kstuff-dlc.elf
SRCS   := main.c payloads.S
OBJS   := $(patsubst %.c,build/%.o,$(filter %.c,$(SRCS))) \
          $(patsubst %.S,build/%.o,$(filter %.S,$(SRCS)))

CFLAGS := -O2 -Wall -Wextra -Werror

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS) | build
	$(CC) $(LDFLAGS) -o $@ $(OBJS)

build/%.o: %.c | build
	$(CC) $(CFLAGS) -c -o $@ $<

build/%.o: %.S | build
	$(CC) -c -o $@ $<

build:
	mkdir -p build

clean:
	rm -rf build
