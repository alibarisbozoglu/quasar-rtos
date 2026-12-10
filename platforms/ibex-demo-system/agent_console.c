/* Boot agent output on the Ibex demo system in Verilator (lib/boot-agent calls these; they are part of the
 * agent and live in its code region). SIM_CTRL: a byte written to 0x20000 goes to the simulator log, writing 1
 * to 0x20008 ends the simulation. (On a board: the UART.) */
#include <stdint.h>

void agent_console_putc(char c) { *(volatile uint32_t *)0x20000 = (uint8_t)c; }

void agent_console_stop(void)
{
    *(volatile uint32_t *)0x20008 = 1;
    for (;;)
        __asm volatile("wfi");
}
