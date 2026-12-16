# Ibex demo system: compiler flags and sources, included by scripts/build.sh's Makefile (mk/app.mk).
# Its Ibex runs rv32imc (RV32M fast, no B); it has no PMP, so PMP_LOCK=1 does not work here (yet).
# PLAT_DIR is set by the includer.
PLAT_ARCH    := -march=rv32imc_zicsr_zifencei -mabi=ilp32 -mcmodel=medany
PLAT_CFLAGS  := -I$(PLAT_DIR)
PLAT_SRCS    := $(PLAT_DIR)/startup.S $(PLAT_DIR)/platform.c
# MLDSA_VERIFY=ref: the reference ML-DSA verify in the update agent needs a 128 KiB agent data region (ML-DSA-87), laid out
# in link-mldsa-ref.ld for the 256 KiB RAM of the patched demo system (hw/ibex-demo-system)
PLAT_LDSCRIPT := $(if $(filter ref,$(MLDSA_VERIFY)),link-mldsa-ref.ld,link.ld)
PLAT_LDFLAGS := -nostartfiles -T $(PLAT_DIR)/$(PLAT_LDSCRIPT) -specs=nano.specs -Wl,--no-warn-rwx-segments
# FreeRTOS port for this platform and the heap implementation
FREERTOS_PORT := portable/GCC/RISC-V
FREERTOS_HEAP := portable/MemMang/heap_4.c
# Boot agent, update package, PMP_LOCK and build variants: shared rules
include $(ROOT)/mk/boot-agent.mk
