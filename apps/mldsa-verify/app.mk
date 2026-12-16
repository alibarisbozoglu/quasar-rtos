# The reference verify keeps about 57 KB on the stack (ML-DSA-65), 92 KB for ML-DSA-87: a larger FreeRTOS heap for its task.
ifeq ($(PLATFORM),ibex-demo-system)
# needs the 256 KiB of the patched demo system (model demo-pmp)
APP_CFLAGS   := -DconfigTOTAL_HEAP_SIZE='(112*1024)'
PLAT_LDFLAGS := $(subst /link.ld,/link-bigheap.ld,$(PLAT_LDFLAGS))
else
APP_CFLAGS   := -DconfigTOTAL_HEAP_SIZE='(192*1024)'
endif
