# Host check of lib/mldsa-lowmem against the reference verify (native gcc).
#   make            ML-DSA-44, -65, -87, 100 key pairs each
#   make ITERS=1000
ROOT  := $(abspath ../../..)
REF   := $(ROOT)/third_party/dilithium/ref
LIB   := $(abspath ..)
OUT   ?= $(ROOT)/build/host/mldsa-lowmem
ITERS ?= 100
SRCS  := $(filter-out $(REF)/randombytes.c,$(wildcard $(REF)/*.c)) $(LIB)/mldsa_verify_lowmem.c test_lowmem.c
CFLAGS := -O2 -g -Wall -Wextra -Wno-unused-parameter -I$(REF) -I$(LIB)

all: $(OUT)/test2 $(OUT)/test3 $(OUT)/test5
	@for m in 2 3 5; do $(OUT)/test$$m $(ITERS) || exit 1; done

$(OUT)/test%: $(SRCS) $(LIB)/mldsa_verify_lowmem.h | $(OUT)
	gcc $(CFLAGS) -DDILITHIUM_MODE=$* -o $@ $(SRCS)

$(OUT):
	mkdir -p $@
.PHONY: all
