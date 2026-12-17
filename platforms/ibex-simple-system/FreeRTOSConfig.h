/* FreeRTOS configuration for the Ibex Simple System (Verilator).
 *
 * Timer: the Simple System timer (shared/rtl/timer.sv) at 0x30000 has a RISC-V mtime / mtimecmp pair
 * that counts one per clock cycle, so configCPU_CLOCK_HZ is also the mtime rate. The simulation has no
 * real clock: 50 MHz is a nominal value (the Ibex demo system on the Arty A7 runs at 50 MHz) and only
 * sets how many cycles one tick is (configCPU_CLOCK_HZ / configTICK_RATE_HZ = 50,000).
 */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* ---- platform */
#define configCPU_CLOCK_HZ                        ( 50000000UL )
#define configTICK_RATE_HZ                        ( 1000UL )
#define configMTIME_BASE_ADDRESS                  ( 0x30000UL )   /* TIMER_BASE + TIMER_MTIME    */
#define configMTIMECMP_BASE_ADDRESS               ( 0x30008UL )   /* TIMER_BASE + TIMER_MTIMECMP */
/* ISR stack: configISR_STACK_SIZE_WORDS is left undefined, so interrupts use the stack main() ran on
 * (linker symbol __freertos_irq_stack_top = top of the stack region, see link.ld). */

/* ---- scheduler */
#define configUSE_PREEMPTION                      1
#define configUSE_TIME_SLICING                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION   0
#define configUSE_TICKLESS_IDLE                   0
#define configMAX_PRIORITIES                      5
#ifndef configMINIMAL_STACK_SIZE                  /* an app may set its own (apps/<name>/app.mk) */
#define configMINIMAL_STACK_SIZE                  256             /* words (StackType_t = 32 bit) */
#endif
#define configMAX_TASK_NAME_LEN                   12
#define configTICK_TYPE_WIDTH_IN_BITS             TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                   1
#define configUSE_TASK_NOTIFICATIONS              1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES     1
#define configQUEUE_REGISTRY_SIZE                 0
#define configENABLE_BACKWARD_COMPATIBILITY       0
#define configUSE_NEWLIB_REENTRANT                0               /* the apps print through snprintf + critical section */

/* ---- synchronisation, timers */
#define configUSE_MUTEXES                         1
#define configUSE_RECURSIVE_MUTEXES               0
#define configUSE_COUNTING_SEMAPHORES             1
#define configUSE_QUEUE_SETS                      0
#ifndef configUSE_TIMERS                          /* an app may set its own (apps/<name>/app.mk) */
#define configUSE_TIMERS                          1
#endif
#define configTIMER_TASK_PRIORITY                 ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                  8
#define configTIMER_TASK_STACK_DEPTH              ( configMINIMAL_STACK_SIZE * 2 )

/* ---- memory (heap_4.c) */
#define configSUPPORT_DYNAMIC_ALLOCATION          1
#define configSUPPORT_STATIC_ALLOCATION           0
#ifndef configTOTAL_HEAP_SIZE                     /* an app may set its own (apps/<name>/app.mk) */
#define configTOTAL_HEAP_SIZE                     ( 64 * 1024 )
#endif
#define configAPPLICATION_ALLOCATED_HEAP          0

/* ---- hooks and checks (implemented in platform.c) */
#define configUSE_IDLE_HOOK                       0
#define configUSE_TICK_HOOK                       0
#define configUSE_MALLOC_FAILED_HOOK              1
#define configCHECK_FOR_STACK_OVERFLOW            2
#define configGENERATE_RUN_TIME_STATS             0
#define configUSE_TRACE_FACILITY                  0
#define configUSE_STATS_FORMATTING_FUNCTIONS      0

void vAssertCalled( const char * file, int line );
#define configASSERT( x )    do { if( !( x ) ) vAssertCalled( __FILE__, __LINE__ ); } while( 0 )

/* ---- optional API */
#define INCLUDE_vTaskPrioritySet                  1
#define INCLUDE_uxTaskPriorityGet                 1
#define INCLUDE_vTaskDelete                       1
#define INCLUDE_vTaskSuspend                      1
#define INCLUDE_xTaskDelayUntil                   1
#define INCLUDE_vTaskDelay                        1
#define INCLUDE_xTaskGetSchedulerState            1
#define INCLUDE_xTaskGetCurrentTaskHandle         1
#define INCLUDE_uxTaskGetStackHighWaterMark       1
#define INCLUDE_xTaskGetIdleTaskHandle            0
#define INCLUDE_eTaskGetState                     1
#define INCLUDE_xTimerPendFunctionCall            0

#endif /* FREERTOS_CONFIG_H */
