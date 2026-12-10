/* Ibex demo system startup for FreeRTOS (the same as the Simple System's: Ibex boots at 0x100080 on both).
 *
 * Reset (base + 0x80) jumps to the boot agent (agent_start.S), which verifies this image, locks PMP and then
 * jumps to reset_handler below. That jump is the only instruction of the image that runs unverified (on a
 * board, the boot address would be the agent's own ROM).
 *
 * Ibex only supports vectored mode (mtvec.MODE = 1): exceptions go to mtvec base + 0, interrupt i to
 * base + 4*i. The table jumps straight to the FreeRTOS RISC-V port's entry points
 * (portable/GCC/RISC-V/portASM.S):
 *   0      exceptions (ecall = yield, others -> freertos_risc_v_application_exception_handler)
 *   7      machine timer -> tick
 *   other  freertos_risc_v_application_interrupt_handler (none are wired in the Simple System)
 * Reset is at base + 0x80 (Ibex boot address = 0x100000 = start of RAM).
 */
#define SIM_CTRL_CTRL 0x20008

  .section .vectors, "ax"
  .option push
  .option norvc
  .global _vectors_start
_vectors_start:
  .org 0x00
  j freertos_risc_v_exception_handler
  .rept 6
  j freertos_risc_v_interrupt_handler
  .endr
  j freertos_risc_v_mtimer_interrupt_handler        /* 7: machine timer */
  .rept 23
  j freertos_risc_v_interrupt_handler
  .endr
  .org 0x80
  j agent_reset                                     /* boot agent first (agent_start.S) */
  .option pop

  .section .text.reset_handler, "ax"
  .global reset_handler
reset_handler:                                      /* entered from the agent after verification */
  /* all registers to zero */
  .irp r, 1,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
  mv x\r, x0
  .endr
  .option push
  .option norelax
  la gp, __global_pointer$
  .option pop
  la sp, _stack_start

  /* the vector table, vectored mode */
  la t0, _vectors_start
  ori t0, t0, 1
  csrw mtvec, t0

  /* .data: copy the initial values from the signed image (load address) to the data region */
  la t0, _data_load
  la t1, _data_start
  la t2, _data_end
3:
  bgeu t1, t2, 4f
  lw t3, 0(t0)
  sw t3, 0(t1)
  addi t0, t0, 4
  addi t1, t1, 4
  j 3b
4:
  /* clear .bss and .sbss */
  la t0, _bss_start
  la t1, _bss_end
1:
  bgeu t0, t1, 2f
  sw x0, 0(t0)
  addi t0, t0, 4
  j 1b
2:
  la t0, _sbss_start
  la t1, _sbss_end
5:
  bgeu t0, t1, 6f
  sw x0, 0(t0)
  addi t0, t0, 4
  j 5b
6:
  li a0, 0
  li a1, 0
  call main

  /* main returned: stop the simulation */
  li t0, SIM_CTRL_CTRL
  li t1, 1
  sw t1, 0(t0)
3:
  wfi
  j 3b
