# Low-memory ML-DSA verify (unofficial, not used for measurements)

Logs from 2026-12-17 (commit `af9ffa5`) with `lib/mldsa-lowmem`, our own rearrangement of the pq-crystals reference verify that
computes the matrix one row at a time. It is **not** an official or reviewed implementation, and QUASAR will probably use another
low-memory implementation. No table in `docs/` uses these numbers, and `scripts/run_all.sh` does not rerun them.

The FreeRTOS `mldsa-verify` logs measure both versions in one run; `verify_reference` is the reference.
To build with it: `MLDSA_VERIFY=lowmem` (FreeRTOS) or `-DMLDSA_VERIFY=lowmem` (Zephyr).
