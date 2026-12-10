# Build one app for one platform:  make -f mk/app.mk PLATFORM=<platforms/ name> APP=<apps/ name> [OUT=...]
# Sources: every .c / .S in apps/<APP>/, the platform's PLAT_SRCS, the FreeRTOS kernel (unchanged).
# Output: $(OUT)/<PLATFORM><PLAT_VARIANT>/<APP>/app.elf (+ app.dis, app.map); platform.mk may set PLAT_VARIANT
ROOT     := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
FREERTOS ?= $(ROOT)/third_party/FreeRTOS-Kernel
OUT      ?= $(ROOT)/build
RV32     ?= riscv32-unknown-elf-
OPT      ?= -O2
PLAT_DIR := $(ROOT)/platforms/$(PLATFORM)
APP_DIR  := $(ROOT)/apps/$(APP)
include $(PLAT_DIR)/platform.mk

CC  := $(RV32)gcc
B   := $(OUT)/$(PLATFORM)$(PLAT_VARIANT)/$(APP)

KERNEL_SRCS := $(addprefix $(FREERTOS)/,tasks.c queue.c list.c timers.c event_groups.c stream_buffer.c) \
               $(FREERTOS)/$(FREERTOS_HEAP) $(FREERTOS)/$(FREERTOS_PORT)/port.c $(FREERTOS)/$(FREERTOS_PORT)/portASM.S
APP_SRCS    := $(wildcard $(APP_DIR)/*.c $(APP_DIR)/*.S)
SRCS        := $(PLAT_SRCS) $(KERNEL_SRCS) $(APP_SRCS)
# object name = path relative to ROOT (kernel files: kernel/...), so files with the same name do not collide
obj = $(B)/obj/$(subst /,_,$(patsubst $(ROOT)/%,%,$(patsubst $(FREERTOS)/%,kernel/%,$(1)))).o
OBJS        := $(foreach s,$(SRCS),$(call obj,$(s)))

CFLAGS  := $(PLAT_ARCH) $(OPT) -g -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections \
           -I$(APP_DIR) $(PLAT_CFLAGS) -I$(FREERTOS)/include -I$(FREERTOS)/$(FREERTOS_PORT)
LDFLAGS := $(PLAT_ARCH) $(PLAT_LDFLAGS) -Wl,--gc-sections -Wl,-Map=$(B)/app.map

$(B)/app.elf: $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) -lc -lgcc
	$(RV32)objdump -d $@ > $(B)/app.dis
	$(RV32)size $@

define rule
$(call obj,$(1)): $(1) $(wildcard $(PLAT_DIR)/*.h $(APP_DIR)/*.h) $(PLAT_DIR)/platform.mk | $(B)/obj
	$$(CC) $$(CFLAGS) -c -o $$@ $$<
endef
$(foreach s,$(SRCS),$(eval $(call rule,$(s))))

$(B)/obj:
	mkdir -p $@
