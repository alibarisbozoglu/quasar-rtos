/* Boot agent entry: the first code after reset (the reset vector in startup.S jumps here).
 *
 *   1. own state only: registers cleared, stack and trap vector inside the agent regions, agent .bss cleared,
 *      agent stack painted (to measure its peak use)
 *   2. agent_main (agent.c) checks the update package against the anchor and the image; it returns only if
 *      the package is accepted, otherwise it reports and stops
 *   3. the agent stack is wiped (verifier state)
 *   4. PMP_LOCK builds: the three PMP entries are written and locked (values from link.ld). The agent code
 *      region stays R X, so the instructions after the lock can still be fetched; the agent data region is
 *      no longer accessible to anyone, M-mode included, until reset
 *   5. jump to the verified image (reset_handler, the platform's startup.S)
 * Nothing here calls code outside the agent regions (checked at link time, mk/boot-agent.mk).
 */
#define STACK_PAINT   0xA5A5A5A5

  /* trap vector for the agent's own lifetime (Ibex: vectored mode, 256-byte aligned base) */
  .section .agent_vectors, "ax"
  .balign 256
agent_vectors:
  .option push
  .option norvc
  .rept 32
  j agent_trap
  .endr
  .option pop

  .section .agent_text, "ax"
  .global agent_reset
agent_reset:
  .irp r, 1,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
  mv x\r, x0
  .endr
  /* gp stays 0: agent code is linked far from __global_pointer$, so nothing in it is gp-relative */
  la sp, _agent_stack_top
  la t0, agent_vectors
  ori t0, t0, 1
  csrw mtvec, t0

  la t0, _agent_bss_start
  la t1, _agent_bss_end
1:
  bgeu t0, t1, 2f
  sw x0, 0(t0)
  addi t0, t0, 4
  j 1b
2:
  la t0, _agent_stack_bottom
  mv t1, sp
  li t2, STACK_PAINT
3:
  bgeu t0, t1, 4f
  sw t2, 0(t0)
  addi t0, t0, 4
  j 3b
4:
  call agent_main                 /* returns only on success */

  /* wipe the agent stack (sp is back at the top: nothing of it is live) */
  la t0, _agent_stack_bottom
  la t1, _agent_stack_top
5:
  bgeu t0, t1, 6f
  sw x0, 0(t0)
  addi t0, t0, 4
  j 5b
6:
#if PLATFORM_PMP_LOCK
  lui t0, %hi(_pmpaddr0)
  addi t0, t0, %lo(_pmpaddr0)
  csrw pmpaddr0, t0
  lui t0, %hi(_pmpaddr1)
  addi t0, t0, %lo(_pmpaddr1)
  csrw pmpaddr1, t0
  lui t0, %hi(_pmpaddr2)
  addi t0, t0, %lo(_pmpaddr2)
  csrw pmpaddr2, t0
  lui t0, %hi(_pmpcfg0)
  addi t0, t0, %lo(_pmpcfg0)
  csrw pmpcfg0, t0                /* lock: from here the agent data region is closed */
#endif
  mv sp, x0
  la t0, reset_handler
  jr t0

  /* an exception inside the agent (a bug, or a fault attack): report and stop, never continue */
agent_trap:
  la sp, _agent_stack_top
  call agent_trap_report
  call agent_console_stop         /* platform hook (agent_console.c), does not return */
