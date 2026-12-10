# Ibex Simple System: compiler flags and sources, included by scripts/build.sh's Makefile (mk/app.mk).
# PLAT_DIR is set by the includer.
PLAT_ARCH    := -march=rv32imc_zicsr_zifencei -mabi=ilp32 -mcmodel=medany
# Boot agent (runs before the application, lives in the PMP-protected agent regions, see link.ld): its
# sources must match the object patterns in link.ld. -fno-tree-loop-distribute-patterns: no compiler-made
# memset/memcpy calls, which would leave the agent (checked after linking, below).
DILITHIUM_MODE ?= 3
DILITHIUM_REF := $(ROOT)/third_party/dilithium/ref
AGENT_SRCS   := $(PLAT_DIR)/agent_start.S $(PLAT_DIR)/agent.c $(PLAT_DIR)/agent_regions.c $(ROOT)/lib/mldsa-lowmem/mldsa_verify_lowmem.c \
                $(addprefix $(DILITHIUM_REF)/,fips202.c ntt.c poly.c reduce.c rounding.c symmetric-shake.c)
PLAT_CFLAGS  := -I$(PLAT_DIR) -I$(DILITHIUM_REF) -I$(ROOT)/lib/mldsa-lowmem -I$(ROOT)/lib/ota \
                -DDILITHIUM_MODE=$(DILITHIUM_MODE) -fno-tree-loop-distribute-patterns
PLAT_SRCS    := $(PLAT_DIR)/startup.S $(PLAT_DIR)/platform.c $(PLAT_DIR)/isolation.c $(AGENT_SRCS)
PLAT_LDFLAGS := -nostartfiles -T $(PLAT_DIR)/link.ld -specs=nano.specs -Wl,--no-warn-rwx-segments
# FreeRTOS port for this platform and the heap implementation
FREERTOS_PORT := portable/GCC/RISC-V
FREERTOS_HEAP := portable/MemMang/heap_4.c
# PMP_LOCK=1: the agent locks the anchor and agent regions with PMP (agent_start.S). Needs an Ibex built
# with PMPEnable=1 (scripts/build_sim.sh maxperf-pmp); on a core without PMP the CSR writes trap.
PMP_LOCK ?= 0
ifeq ($(PMP_LOCK),1)
PLAT_CFLAGS  += -DPLATFORM_PMP_LOCK=1
endif

# Update package (tools/ota-sign): security version of the image, anchor minimum, and a tamper mode for
# negative tests (none, image, signature, manifest, key, rollback).
OTA_SVN     ?= 1
OTA_MIN_SVN ?= 1
OTA_TAMPER  ?= none
OTA_SIGN    := $(OUT)/host/ota-sign/ota_sign$(DILITHIUM_MODE)

# Output directory: $(OUT)/ibex-simple-system[-pmplock][-mldsa44|-mldsa87][-tamper-<mode>]/<app>/
# (scripts/run_sim.sh derives the same name from the same variables)
PLAT_VARIANT := $(if $(filter 1,$(PMP_LOCK)),-pmplock)$(if $(filter-out 3,$(DILITHIUM_MODE)),-mldsa$(if $(filter 2,$(DILITHIUM_MODE)),44,87))$(if $(filter-out none,$(OTA_TAMPER)),-tamper-$(OTA_TAMPER))

# After linking (mk/app.mk): check that the agent is self-contained, then sign the image and write the
# package and the anchor into the ELF.
AGENT_EXTERNAL_OK := ^(_image_(start|end)|_agent_[a-z_]+|_pmp(addr[0-2]|cfg0)|reset_handler)$$
PLAT_LINK_DEPS := $(OTA_SIGN)
define PLAT_POSTLINK
	$(RV32)ld -r -o $(B)/agent_check.o $(foreach s,$(AGENT_SRCS),$(call obj,$(s)))
	@ext=$$($(RV32)nm -u $(B)/agent_check.o | awk '{print $$2}' | grep -v -E '$(AGENT_EXTERNAL_OK)'); \
	  if [ -n "$$ext" ]; then echo "ERROR: the boot agent references code outside the agent: $$ext"; exit 1; fi
	$(RV32)objcopy -O binary -j .text $@ $(B)/image.bin
	$(OTA_SIGN) $(B)/image.bin 0x100000 $(OTA_SVN) $(OTA_MIN_SVN) $(OTA_TAMPER) $(B)/package.bin $(B)/anchor.bin
	$(RV32)objcopy --update-section .package=$(B)/package.bin --update-section .anchor=$(B)/anchor.bin $@
endef

$(OTA_SIGN): $(ROOT)/tools/ota-sign/ota_sign.c $(ROOT)/lib/ota/ota_format.h
	$(MAKE) -s -C $(ROOT)/tools/ota-sign DILITHIUM_MODE=$(DILITHIUM_MODE) OUT=$(OUT)/host/ota-sign
