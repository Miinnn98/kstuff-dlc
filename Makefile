# kstuff-dlc — Unified PS5 14.00-14.42 kstuff + Universal DLC Engine
# Requires PS5 Payload SDK (PS5_PAYLOAD_SDK) on Linux/WSL.

PS5_PAYLOAD_SDK    ?= /opt/ps5-payload-sdk
DLC_DEBUG          ?= 0
KSTUFF_OBS         ?= $(DLC_DEBUG)
KSTUFF_P3_FILE_LOG ?= $(DLC_DEBUG)
TARGET_NAME        ?= kstuff-dlc.elf

.PHONY: all debug clean test layer1_kstuff layer2_dlc_daemon launcher

all: launcher

debug:
	$(MAKE) clean
	$(MAKE) launcher DLC_DEBUG=1 KSTUFF_OBS=1 KSTUFF_P3_FILE_LOG=1 TARGET_NAME=kstuff-dlc-debug.elf

layer1_kstuff:
	$(MAKE) -C layer1_kstuff PS5_PAYLOAD_SDK=$(PS5_PAYLOAD_SDK) \
		KSTUFF_OBS=$(KSTUFF_OBS) KSTUFF_P3_FILE_LOG=$(KSTUFF_P3_FILE_LOG)

layer2_dlc_daemon:
	$(MAKE) -C layer2_dlc_daemon PS5_PAYLOAD_SDK=$(PS5_PAYLOAD_SDK) DLC_DEBUG=$(DLC_DEBUG)

launcher: layer1_kstuff layer2_dlc_daemon
	$(MAKE) -C launcher PS5_PAYLOAD_SDK=$(PS5_PAYLOAD_SDK) \
		DLC_DEBUG=$(DLC_DEBUG) TARGET_NAME=$(TARGET_NAME)

test:
	python -m unittest discover -s tests -v

clean:
	$(MAKE) -C layer1_kstuff clean
	$(MAKE) -C layer2_dlc_daemon clean
	$(MAKE) -C launcher clean
