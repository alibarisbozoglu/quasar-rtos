# Ibex demo system: compiler flags and sources, included by scripts/build.sh's Makefile (mk/app.mk).
# Its Ibex runs rv32imc (RV32M fast, no B); it has no PMP, so PMP_LOCK=1 does not work here (yet).
# PLAT_DIR is set by the includer.
PLAT_ARCH    := -march=rv32imc_zicsr_zifencei -mabi=ilp32 -mcmodel=medany
PLAT_CFLAGS  := -I$(PLAT_DIR)
PLAT_SRCS    := $(PLAT_DIR)/startup.S $(PLAT_DIR)/platform.c
PLAT_LDFLAGS := -nostartfiles -T $(PLAT_DIR)/link.ld -specs=nano.specs -Wl,--no-warn-rwx-segments
# FreeRTOS port for this platform and the heap implementation
FREERTOS_PORT := portable/GCC/RISC-V
FREERTOS_HEAP := portable/MemMang/heap_4.c
# Boot agent, update package, PMP_LOCK and build variants: shared rules
include $(ROOT)/mk/boot-agent.mk
