/* FreeRTOS RISC-V port: chip-specific extensions for Ibex (included by portable/GCC/RISC-V/portContext.h).
 * Ibex has a memory-mapped mtime / mtimecmp (Simple System timer), no SiFive CLINT (no msip register), and
 * no registers beyond the RV32I base + standard CSRs that would have to be saved in a task context. */
#ifndef __FREERTOS_RISC_V_EXTENSIONS_H__
#define __FREERTOS_RISC_V_EXTENSIONS_H__

#define portasmHAS_MTIME                  1
#define portasmHAS_SIFIVE_CLINT           0
#define portasmADDITIONAL_CONTEXT_SIZE    0 /* Must be even number on 32-bit cores. */

.macro portasmSAVE_ADDITIONAL_REGISTERS
    /* No additional registers to save. */
    .endm

.macro portasmRESTORE_ADDITIONAL_REGISTERS
    /* No additional registers to restore. */
    .endm

#endif /* __FREERTOS_RISC_V_EXTENSIONS_H__ */
