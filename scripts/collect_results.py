#!/usr/bin/env python3
"""Write the CSV files in results/ from the logs in results/logs/ (called at the end of scripts/run_all.sh).

  freertos_ibex.csv                 checks and context-switch numbers of hello and isolation
  ota_boot.csv                      boot agent per core and ML-DSA parameter set (from the hello logs)
  mldsa_verify_ref_vs_lowmem.csv    reference against low-memory verify (apps/mldsa-verify)
  ota_cycles.csv                    the over-the-air update cycles on the demo system (scripts/run_ota.sh)
"""
import csv, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOGS = os.path.join(ROOT, "results", "logs")


def text(name):
    return open(os.path.join(LOGS, name + ".log")).read()


def has(name):
    return os.path.exists(os.path.join(LOGS, name + ".log"))


def write(name, header, rows):
    with open(os.path.join(ROOT, "results", name), "w", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(header)
        w.writerows(rows)
    print(f"results/{name}: {len(rows)} rows")


# log name -> (platform build, model)
APP_LOGS = [
    ("ibex-small_hello", "ibex-simple-system", "small", "hello"),
    ("ibex-maxperf_hello", "ibex-simple-system", "maxperf", "hello"),
    ("ibex-maxperf-pmp_hello", "ibex-simple-system", "maxperf-pmp", "hello"),
    ("ibex-maxperf-pmp_hello_pmplock", "ibex-simple-system-pmplock", "maxperf-pmp", "hello"),
    ("demo_hello", "ibex-demo-system", "demo", "hello"),
    ("demo-pmp_hello_pmplock", "ibex-demo-system-pmplock", "demo-pmp", "hello"),
    ("ibex-small_isolation", "ibex-simple-system", "small", "isolation"),
    ("ibex-maxperf-pmp_isolation", "ibex-simple-system", "maxperf-pmp", "isolation"),
    ("ibex-maxperf-pmp_isolation_pmplock", "ibex-simple-system-pmplock", "maxperf-pmp", "isolation"),
    ("demo-pmp_isolation_pmplock", "ibex-demo-system-pmplock", "demo-pmp", "isolation"),
    # reference ML-DSA verify in the update agent (MLDSA_VERIFY=ref, 256 KiB demo system)
    ("demo-pmp_hello_pmplock_ref", "ibex-demo-system-pmplock-ref", "demo-pmp", "hello"),
    ("demo-pmp_isolation_ref", "ibex-demo-system-ref", "demo-pmp", "isolation"),
    ("demo-pmp_isolation_pmplock_ref", "ibex-demo-system-pmplock-ref", "demo-pmp", "isolation"),
]


def freertos():
    rows = []
    for log, plat, model, app in APP_LOGS:
        if not has(log):
            continue
        for line in text(log).splitlines():
            m = re.match(r"check (\S+)\s+(ok|FAIL)", line)
            if m:
                rows.append([plat, model, app, m[1], m[2], ""])
            m = re.match(r"bench notify_round_trip cycles (\d+) instret (\d+)", line)
            if m:
                rows.append([plat, model, app, "notify_round_trip_cycles", "", m[1]])
                rows.append([plat, model, app, "notify_round_trip_instret", "", m[2]])
            m = re.match(r"result (\S+)", line)
            if m:
                rows.append([plat, model, app, "result", m[1], ""])
    write("freertos_ibex.csv", ["platform", "config", "app", "item", "status", "value"], rows)


def agent_lines(t):
    a = re.search(r"agent ML-DSA-(\d+) package accepted: svn (\d+), image (\d+) bytes", t)
    c = re.search(r"agent cycles key_hash (\d+) image_digest (\d+) mldsa_verify (\d+) total (\d+)", t)
    m = re.search(r"agent memory stack_peak (\d+) of \d+ bytes, code\+const (\d+) bytes, package (\d+) bytes", t)
    return a, c, m


def ota_boot():
    runs = [
        ("maxperf-pmp (PMP locked)", "lowmem", "ibex-maxperf-pmp_hello_pmplock_mldsa44"),
        ("maxperf-pmp (PMP locked)", "lowmem", "ibex-maxperf-pmp_hello_pmplock"),
        ("maxperf-pmp (PMP locked)", "lowmem", "ibex-maxperf-pmp_hello_pmplock_mldsa87"),
        ("maxperf (no PMP)", "lowmem", "ibex-maxperf_hello"),
        ("small (no PMP)", "lowmem", "ibex-small_hello"),
        ("demo system (no PMP)", "lowmem", "demo_hello"),
        ("demo system with patch (PMP locked)", "lowmem", "demo-pmp_hello_pmplock"),
        ("demo system with patch (PMP locked)", "ref", "demo-pmp_hello_pmplock_mldsa44_ref"),
        ("demo system with patch (PMP locked)", "ref", "demo-pmp_hello_pmplock_ref"),
        ("demo system with patch (PMP locked)", "ref", "demo-pmp_hello_pmplock_mldsa87_ref"),
    ]
    rows = []
    for core, verify, log in runs:
        if not has(log):
            continue
        a, c, m = agent_lines(text(log))
        rows.append([core, a[1], verify, c[1], a[3], c[2], c[3], c[4], m[1], m[2], m[3], f"results/logs/{log}.log"])
    write("ota_boot.csv", ["core", "ml_dsa", "verify", "key_hash_cycles", "image_bytes", "image_digest_cycles",
                           "mldsa_verify_cycles", "total_cycles", "agent_stack_peak_bytes",
                           "agent_code_const_bytes", "package_bytes", "source"], rows)


def mldsa_verify():
    rows = []
    for core, log in [("maxperf-pmp", "ibex-maxperf-pmp_mldsa-verify_pmplock"), ("small", "ibex-small_mldsa-verify")]:
        if not has(log):
            continue
        for line in text(log).splitlines():
            m = re.match(r"bench verify_(\w+) cycles (\d+) stack (\d+) bytes\s+valid->(-?\d+) tampered->(-?\d+)", line)
            if m:
                impl = "reference (pq-crystals crypto_sign_verify)" if m[1] == "reference" else "lowmem (lib/mldsa-lowmem)"
                rows.append([core, 65, impl, m[2], m[3], m[4], m[5], f"results/logs/{log}.log"])
    write("mldsa_verify_ref_vs_lowmem.csv", ["core", "ml_dsa", "implementation", "cycles", "peak_stack_bytes",
                                             "valid_result", "tampered_result", "source"], rows)


def ota_cycles():
    rows = []
    for log in sorted(f[:-4] for f in os.listdir(LOGS) if f.startswith("ota-cycle_")):
        t = text(log)
        m = re.match(r"ota-cycle_v(\d+)-to-v(\d+)_(\w+)", log)
        recv = re.search(r"received in (\d+) cycles", t)
        img = re.search(r"receiving package \d+ \+ image (\d+) bytes", t)
        st = re.search(r"agent staged cycles key_hash \d+ image_digest \d+ mldsa_verify \d+ total (\d+)", t)
        inst = re.search(r"installed \(copy (\d+) cycles\)", t)
        rej = re.search(r"staged update REJECT (.*?) \(reason (\d+)\)", t)
        res = re.search(r"^result (\S+)", t, re.M)
        attack = m[3].endswith("_attack")       # compromised app, see OTA_ATTACK in mk/boot-agent.mk
        stop = re.search(r"^agent REJECT", t, re.M)
        rows.append([m[1], m[2], m[3].removesuffix("_attack"), "yes" if attack else "no", img[1] if img else "", recv[1] if recv else "", st[1] if st else "",
                     "installed" if inst else ("rejected: " + rej[1] if rej else "?"),
                     inst[1] if inst else "", res[1] if res else ("device stops" if stop else ""), f"results/logs/{log}.log"])
    write("ota_cycles.csv", ["running_svn", "update_svn", "update_tamper", "app_attack", "image_bytes", "receive_cycles",
                             "staged_check_cycles", "outcome", "copy_cycles", "result", "source"], rows)


if __name__ == "__main__":
    freertos()
    ota_boot()
    mldsa_verify()
    ota_cycles()
