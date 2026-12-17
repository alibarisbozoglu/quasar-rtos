# Ibex demo system: compiler flags and sources, included by scripts/build.sh's Makefile (mk/app.mk).
# Its Ibex runs rv32imc (RV32M fast, no B). PMP_LOCK=1 needs the patched system (hw/ibex-demo-system), as the stock one has no PMP.
# PLAT_DIR is set by the includer.
PLAT_ARCH    := -march=rv32imc_zicsr_zifencei -mabi=ilp32 -mcmodel=medany
PLAT_CFLAGS  := -I$(PLAT_DIR)
PLAT_SRCS    := $(PLAT_DIR)/startup.S $(PLAT_DIR)/platform.c
# The reference ML-DSA verify in the update agent (MLDSA_VERIFY=ref, the default) needs up to 128 KiB of agent data (ML-DSA-87):
# link-mldsa-ref.ld, for the 256 KiB RAM of the patched system. link.ld (MLDSA_VERIFY=lowmem) fits the stock 128 KiB.
MLDSA_VERIFY  ?= ref
PLAT_LDSCRIPT := $(if $(filter lowmem,$(MLDSA_VERIFY)),link.ld,link-mldsa-ref.ld)
PLAT_LDFLAGS := -nostartfiles -T $(PLAT_DIR)/$(PLAT_LDSCRIPT) -specs=nano.specs -Wl,--no-warn-rwx-segments
# FreeRTOS port for this platform and the heap implementation
FREERTOS_PORT := portable/GCC/RISC-V
FREERTOS_HEAP := portable/MemMang/heap_4.c
# Boot agent, update package, PMP_LOCK and build variants: shared rules
include $(ROOT)/mk/boot-agent.mk
