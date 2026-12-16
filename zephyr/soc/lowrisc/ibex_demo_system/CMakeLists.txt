zephyr_sources(boot_header.S)
zephyr_linker_sources(ROM_START SORT_KEY 000boot boot_header.ld)
set(SOC_LINKER_SCRIPT ${ZEPHYR_BASE}/include/zephyr/arch/riscv/common/linker.ld CACHE INTERNAL "")
