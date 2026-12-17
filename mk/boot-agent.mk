# Boot agent build rules, shared by the platforms (included from platforms/<name>/platform.mk).
#
# The boot agent (lib/boot-agent) runs before the application and lives in the PMP-protected agent regions of
# the platform's link.ld. The platform provides:
#   link.ld                the memory map, with the agent object patterns (see platforms/*/link.ld)
#   agent_console.c        agent_console_putc / agent_console_stop (the agent's own output, no libc)
#   OTA_IMAGE_ADDR         load address of the signed image (default 0x100000)
#
# -fno-tree-loop-distribute-patterns: no compiler-made memset/memcpy calls, which would leave the agent
# (checked after linking, below).
# ML-DSA parameter set: 2, 3 or 5 for ML-DSA-44 (default), 65 or 87
DILITHIUM_MODE ?= 2
DILITHIUM_REF  := $(ROOT)/third_party/dilithium/ref
# MLDSA_VERIFY: ref (default), the pq-crystals reference verify, about 37 / 58 / 93 KB of stack for ML-DSA-44 / 65 / 87; or
# lowmem, our own unofficial low-memory version (lib/mldsa-lowmem, about 10 KB). Measurements use ref; a lowmem build
# and its log always have "lowmem" in the name.
MLDSA_VERIFY   ?= ref
ifeq ($(MLDSA_VERIFY),ref)
AGENT_VERIFY_SRCS := $(ROOT)/lib/boot-agent/agent_mldsa_ref.c
PLAT_CFLAGS    += -DAGENT_MLDSA_REF=1
else
AGENT_VERIFY_SRCS := $(ROOT)/lib/mldsa-lowmem/mldsa_verify_lowmem.c
endif
AGENT_SRCS     := $(addprefix $(ROOT)/lib/boot-agent/,agent_start.S agent.c agent_regions.c) \
                  $(PLAT_DIR)/agent_console.c $(AGENT_VERIFY_SRCS) \
                  $(addprefix $(DILITHIUM_REF)/,fips202.c ntt.c poly.c reduce.c rounding.c symmetric-shake.c)
PLAT_SRCS      += $(ROOT)/lib/boot-isolation/isolation.c $(AGENT_SRCS)
PLAT_CFLAGS    += -I$(DILITHIUM_REF) -I$(ROOT)/lib/mldsa-lowmem -I$(ROOT)/lib/ota -I$(ROOT)/lib/boot-agent \
                  -DDILITHIUM_MODE=$(DILITHIUM_MODE) -fno-tree-loop-distribute-patterns

# PMP_LOCK=1: the agent locks its regions with PMP (agent_start.S). Needs a core with PMP; on a core without
# PMP the CSR writes trap.
PMP_LOCK ?= 0
ifeq ($(PMP_LOCK),1)
PLAT_CFLAGS += -DPLATFORM_PMP_LOCK=1
endif

# Update package (tools/ota-sign): security version of the image, anchor minimum, and a tamper mode for
# negative tests (none, image, signature, manifest, key, rollback).
OTA_IMAGE_ADDR ?= 0x100000
OTA_SVN        ?= 1
OTA_MIN_SVN    ?= 1
OTA_TAMPER     ?= none
# OTA_ATTACK=1: apps/ota-update plays a compromised application. Before it stages the update it sets the version in
# the (unprotected) active manifest to 0, to make the agent accept an older update.
OTA_ATTACK     ?= 0
ifeq ($(OTA_ATTACK),1)
PLAT_CFLAGS += -DOTA_ATTACK=1
endif
OTA_SIGN       := $(OUT)/host/ota-sign/ota_sign$(DILITHIUM_MODE)
# the version the image is built as, for apps that print it (so images of different versions differ)
PLAT_CFLAGS    += -DOTA_BUILD_SVN=$(OTA_SVN)

# Output directory: $(OUT)/<platform>[-pmplock]-mldsa<44|65|87>[-lowmem][-svn<N>][-tamper-<mode>][-attack]/<app>/
# (scripts/run_sim.sh derives the same name from the same variables)
PLAT_VARIANT := $(if $(filter 1,$(PMP_LOCK)),-pmplock)-mldsa$(if $(filter 2,$(DILITHIUM_MODE)),44,$(if $(filter 3,$(DILITHIUM_MODE)),65,87))$(if $(filter lowmem,$(MLDSA_VERIFY)),-lowmem)$(if $(filter-out 1,$(OTA_SVN)),-svn$(OTA_SVN))$(if $(filter-out none,$(OTA_TAMPER)),-tamper-$(OTA_TAMPER))$(if $(filter 1,$(OTA_ATTACK)),-attack)

# After linking (mk/app.mk): check that the agent is self-contained, then sign the image and write the
# package and the anchor into the ELF.
AGENT_EXTERNAL_OK := ^(_image_(start|limit)|_staging_(start|size)|_agent_[a-z_]+|_pmp(addr[0-2]|cfg0)|reset_handler)$$
PLAT_LINK_DEPS := $(OTA_SIGN)
define PLAT_POSTLINK
	$(RV32)ld -r -o $(B)/agent_check.o $(foreach s,$(AGENT_SRCS),$(call obj,$(s)))
	@ext=$$($(RV32)nm -u $(B)/agent_check.o | awk '{print $$2}' | grep -v -E '$(AGENT_EXTERNAL_OK)'); \
	  if [ -n "$$ext" ]; then echo "ERROR: the boot agent references code outside the agent: $$ext"; exit 1; fi
	$(RV32)objcopy -O binary -j .text -j .data $@ $(B)/image.bin
	$(OTA_SIGN) $(B)/image.bin $(OTA_IMAGE_ADDR) $(OTA_SVN) $(OTA_MIN_SVN) $(OTA_TAMPER) $(B)/package.bin $(B)/anchor.bin
	$(RV32)objcopy --update-section .package=$(B)/package.bin --update-section .anchor=$(B)/anchor.bin $@
endef

$(OTA_SIGN): $(ROOT)/tools/ota-sign/ota_sign.c $(ROOT)/lib/ota/ota_format.h
	$(MAKE) -s -C $(ROOT)/tools/ota-sign DILITHIUM_MODE=$(DILITHIUM_MODE) OUT=$(OUT)/host/ota-sign
