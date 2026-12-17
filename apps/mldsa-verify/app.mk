# The reference verify keeps about 36 / 57 / 92 KB on the stack (ML-DSA-44 / 65 / 87): a larger FreeRTOS heap for its task.
ifeq ($(PLATFORM),ibex-demo-system)
# needs the 256 KiB of the patched demo system (model demo-pmp). ML-DSA-87 only fits with MLDSA_VERIFY=lowmem, which makes the
# update agent's boot check use the low-memory verify; the task still measures the reference.
APP_CFLAGS   := -DREFERENCE_ONLY -DconfigTOTAL_HEAP_SIZE='($(if $(filter 2,$(DILITHIUM_MODE)),56,$(if $(filter 3,$(DILITHIUM_MODE)),76,106))*1024)'
PLAT_LDFLAGS := $(subst /$(PLAT_LDSCRIPT),/link-bigheap.ld,$(PLAT_LDFLAGS))
else
APP_CFLAGS   := -DconfigTOTAL_HEAP_SIZE='(192*1024)'
endif
# Stack sizes as in the Zephyr version of this test: 512 B for the idle task; no timer task, as the app has no software timers.
# The interrupt stack (2 KiB) is in link-bigheap.ld, the control task's in main.c.
APP_CFLAGS   += -DconfigMINIMAL_STACK_SIZE=128 -DconfigUSE_TIMERS=0
