# Host build of ota_sign for one ML-DSA parameter set (native gcc). Used by the ibex-simple-system build.
#   make DILITHIUM_MODE=3 OUT=...      -> $(OUT)/ota_sign<mode>
ROOT := $(abspath ../..)
REF  := $(ROOT)/third_party/dilithium/ref
OUT  ?= $(ROOT)/build/host/ota-sign
DILITHIUM_MODE ?= 3
SRCS := $(filter-out $(REF)/randombytes.c,$(wildcard $(REF)/*.c)) ota_sign.c

$(OUT)/ota_sign$(DILITHIUM_MODE): $(SRCS) $(ROOT)/lib/ota/ota_format.h
	mkdir -p $(OUT)
	gcc -O2 -Wall -Wextra -I$(REF) -I$(ROOT)/lib/ota -DDILITHIUM_MODE=$(DILITHIUM_MODE) -o $@ $(SRCS)
