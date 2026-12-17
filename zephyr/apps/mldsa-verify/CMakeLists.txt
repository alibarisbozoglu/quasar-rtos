# ML-DSA verify on Zephyr. -DDILITHIUM_MODE=2|3|5 selects ML-DSA-44/65/87 (default 44).
# -DMLDSA_VERIFY=lowmem: our unofficial low-memory verify (lib/mldsa-lowmem) instead of the reference, not used for measurements.
cmake_minimum_required(VERSION 3.20.0)
set(DILITHIUM_MODE 2 CACHE STRING "2, 3 or 5: ML-DSA-44, 65 or 87")
set(MLDSA_VERIFY ref CACHE STRING "ref or lowmem")
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(mldsa-verify)
get_filename_component(QROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../.. ABSOLUTE)
set(REF ${QROOT}/third_party/dilithium/ref)

target_sources(app PRIVATE src/main.c src/verify.c)
if(MLDSA_VERIFY STREQUAL lowmem)
  target_sources(app PRIVATE ${QROOT}/lib/mldsa-lowmem/mldsa_verify_lowmem.c)
  target_include_directories(app PRIVATE ${QROOT}/lib/mldsa-lowmem)
  target_compile_definitions(app PRIVATE VERIFY_LOWMEM=1)
else()
  target_sources(app PRIVATE ${REF}/sign.c ${REF}/packing.c ${REF}/polyvec.c)
endif()
foreach(f fips202 ntt poly reduce rounding symmetric-shake)
  target_sources(app PRIVATE ${REF}/${f}.c)
endforeach()
target_include_directories(app PRIVATE ${REF} ${QROOT}/lib/ota)
target_compile_definitions(app PRIVATE DILITHIUM_MODE=${DILITHIUM_MODE})
# as in mk/boot-agent.mk, so the cycle counts can be compared with the update agent
target_compile_options(app PRIVATE -fno-tree-loop-distribute-patterns)

# the message, public key and signature: an update package from tools/ota-sign (demo key) over a small dummy image
set(SIGN ${CMAKE_CURRENT_BINARY_DIR}/host/ota_sign${DILITHIUM_MODE})
set(PKG ${CMAKE_CURRENT_BINARY_DIR}/package.bin)
add_custom_command(OUTPUT ${PKG}
  COMMAND make -s -C ${QROOT}/tools/ota-sign DILITHIUM_MODE=${DILITHIUM_MODE} OUT=${CMAKE_CURRENT_BINARY_DIR}/host
  COMMAND ${SIGN} ${QROOT}/lib/ota/ota_format.h 0x100000 1 1 none ${PKG} ${CMAKE_CURRENT_BINARY_DIR}/anchor.bin
  DEPENDS ${QROOT}/tools/ota-sign/ota_sign.c ${QROOT}/lib/ota/ota_format.h)
generate_inc_file_for_target(app ${PKG} ${ZEPHYR_BINARY_DIR}/include/generated/package.inc)
