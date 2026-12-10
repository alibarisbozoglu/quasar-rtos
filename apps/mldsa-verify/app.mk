# The reference verify keeps about 57 KB on the stack (ML-DSA-65): a larger FreeRTOS heap for its task.
APP_CFLAGS := -DconfigTOTAL_HEAP_SIZE='(192*1024)'
