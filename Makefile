# kstuff-dlc — Unified PS5 14.00-14.42 kstuff + Universal DLC Engine
# Requires PS5 Payload SDK (PS5_PAYLOAD_SDK) on Linux/WSL.

PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
KSTUFF_OBS      ?= 0

.PHONY: all clean test layer1_kstuff layer2_dlc_daemon launcher

all: launcher

layer1_kstuff:
	$(MAKE) -C layer1_kstuff PS5_PAYLOAD_SDK=$(PS5_PAYLOAD_SDK) KSTUFF_OBS=$(KSTUFF_OBS)

layer2_dlc_daemon:
	$(MAKE) -C layer2_dlc_daemon PS5_PAYLOAD_SDK=$(PS5_PAYLOAD_SDK)

launcher: layer1_kstuff layer2_dlc_daemon
	$(MAKE) -C launcher PS5_PAYLOAD_SDK=$(PS5_PAYLOAD_SDK)

test:
	python -m unittest discover -s tests -v

clean:
	$(MAKE) -C layer1_kstuff clean
	$(MAKE) -C layer2_dlc_daemon clean
	$(MAKE) -C launcher clean
