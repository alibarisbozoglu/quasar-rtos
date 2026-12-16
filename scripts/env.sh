# Common paths, sourced by the other scripts. Override any of them in ./local.env (gitignored).
#   ROOT      this repo
#   FREERTOS  FreeRTOS-Kernel checkout (default: third_party/FreeRTOS-Kernel submodule)
#   IBEX      Ibex checkout (default: third_party/ibex submodule)
#   DEMO      Ibex demo system checkout (default: third_party/ibex-demo-system submodule)
#   OUT       simulators, binaries and logs (default: ./build; large builds can point to another disk)
#   RV32      RV32 GCC prefix (default: riscv32-unknown-elf- on PATH)
#   ZEPHYR_WS Zephyr checkout and its Python venv (default: $OUT/zephyr-ws; scripts/setup_zephyr.sh)
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
FREERTOS=${FREERTOS:-$ROOT/third_party/FreeRTOS-Kernel}
IBEX=${IBEX:-$ROOT/third_party/ibex}
DEMO=${DEMO:-$ROOT/third_party/ibex-demo-system}
OUT=${OUT:-$ROOT/build}
RV32=${RV32:-riscv32-unknown-elf-}
ZEPHYR_WS=${ZEPHYR_WS:-$OUT/zephyr-ws}
