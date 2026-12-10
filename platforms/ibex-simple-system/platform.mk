# Ibex Simple System: compiler flags and sources, included by scripts/build.sh's Makefile (mk/app.mk).
# PLAT_DIR is set by the includer.
PLAT_ARCH    := -march=rv32imc_zicsr_zifencei -mabi=ilp32 -mcmodel=medany
PLAT_CFLAGS  := -I$(PLAT_DIR)
PLAT_SRCS    := $(PLAT_DIR)/startup.S $(PLAT_DIR)/platform.c $(PLAT_DIR)/agent.c
PLAT_LDFLAGS := -nostartfiles -T $(PLAT_DIR)/link.ld -specs=nano.specs -Wl,--no-warn-rwx-segments
# FreeRTOS port for this platform and the heap implementation
FREERTOS_PORT := portable/GCC/RISC-V
FREERTOS_HEAP := portable/MemMang/heap_4.c
# PMP_LOCK=1: the boot stage locks the anchor and agent regions with PMP (agent.c). Needs an Ibex built
# with PMPEnable=1 (scripts/build_sim.sh maxperf-pmp); on a core without PMP the CSR writes trap.
# Separate output directory: $(OUT)/ibex-simple-system-pmplock/<app>/
PMP_LOCK ?= 0
ifeq ($(PMP_LOCK),1)
PLAT_CFLAGS  += -DPLATFORM_PMP_LOCK=1
PLAT_VARIANT := -pmplock
endif
