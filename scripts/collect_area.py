#!/usr/bin/env python3
"""Area tables from the Vivado reports in results/synth/ (demo-*; scripts/synth_ibex.sh, scripts/synth_demo.sh).

Writes results/area_totals.csv  (core alone and whole demo system, 0/4/8/12/16 PMP entries, XC7A100T-2 and XC7K160T-2;
                                 also the control runs: another clock target, 128 KiB RAM)
       results/area_modules.csv (LUT/FF per module, from the runs that keep module boundaries, -hier)
and prints both. An RTOS adds no logic: its area is the row with the number of PMP regions it needs.
"""
import csv, os, re
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
SYN = os.path.join(ROOT, "results", "synth")
REGIONS = [0, 4, 8, 12, 16]


def hier(run):
    """{instance path: (lut, ff, bram36, dsp)} from util_hier_route.rpt"""
    out, stack = {}, []
    for line in open(os.path.join(SYN, run, "util_hier_route.rpt")):
        c = line.rstrip("\n").split("|")
        if len(c) < 11 or not c[3].strip().isdigit():
            continue
        depth = (len(c[1]) - len(c[1].lstrip()) - 1) // 2
        name = c[1].strip()
        stack = stack[:depth] + [name]
        if name.startswith("("):
            continue
        out["/".join(stack[1:])] = (int(c[3]), int(c[7]), int(c[8]) + int(c[9]) / 2, int(c[10]))
    return out


def slices(run):
    t = open(os.path.join(SYN, run, "util_route.rpt")).read()
    return int(re.search(r"^\| Slice +\| +(\d+)", t, re.M).group(1))


def wns(run):
    t = open(os.path.join(SYN, run, "timing_route.rpt")).read()
    return float(re.search(r"WNS\(ns\).*\n.*\n +(-?[\d.]+)", t).group(1))


def power(run):
    t = open(os.path.join(SYN, run, "power_route.rpt")).read()
    return float(re.search(r"Dynamic \(W\) +\| +([\d.]+)", t).group(1))


rows = []
RUNS = [("core", "xc7a100t-2", 256, "demo-pmp", "", 5.0), ("core", "xc7k160t-2", 256, "demo-pmp", "-k160t", 5.0),
        ("demo system", "xc7a100t-2", 256, "demo-soc-pmp", "", 20.0),
        ("demo system", "xc7k160t-2", 256, "demo-soc-pmp", "-k160t", 10.0),
        ("demo system", "xc7a100t-2", 256, "demo-soc-pmp", "-a100t-10ns", 10.0),
        ("demo system", "xc7a100t-2", 128, "demo-soc-pmp", "-ram128", 20.0),
        ("demo system", "xc7k160t-2", 128, "demo-soc-pmp", "-ram128-k160t", 10.0)]
for what, part, ram, pre, suf, period in RUNS:
    base = None
    for n in REGIONS:
        run = f"{pre}{n}{suf}"
        if not os.path.isdir(os.path.join(SYN, run)):
            continue
        lut, ff, bram, dsp = hier(run)[""]
        base = base or ((lut, ff) if n == 0 else None)
        w = wns(run)
        rows.append([what, part, ram if what != "core" else "", n, lut, lut - base[0] if base else "",
                     f"{100 * (lut / base[0] - 1):.1f}" if base else "", ff, ff - base[1] if base else "", slices(run),
                     bram, dsp, period, w, f"{1000 / (period - w):.1f}", power(run), f"results/synth/{run}"])
with open(os.path.join(ROOT, "results", "area_totals.csv"), "w", newline="") as f:
    w = csv.writer(f, lineterminator="\n")
    w.writerow("what,device,ram_kib,pmp_entries,lut,extra_lut,extra_lut_percent,ff,extra_ff,slices,bram36,dsp,clock_ns,wns_ns,fmax_mhz,"
               "dynamic_power_w,reports".split(","))
    w.writerows(rows)
for r in rows:
    print(*r[:-1], sep="\t")

C = "u_core/u_ibex_core/"
MODULES = [("PMP checker", C + "g_pmp.pmp_i"), ("CSRs (with PMP registers)", C + "cs_registers_i"),
           ("instruction fetch", C + "if_stage_i"), ("decode + controller", C + "id_stage_i"),
           ("ALU + multiplier/divider", C + "ex_block_i"), ("load/store unit", C + "load_store_unit_i"),
           ("register file", "u_core/gen_regfile_fpga.register_file_i")]
SOC = [("Ibex core", "u_top"), ("debug module", "gen_dm_top.u_dm_top"), ("UART", "u_uart"), ("SPI", "u_spi"),
       ("PWM", "u_pwm"), ("bus", "u_bus"), ("GPIO", "u_gpio"), ("timer", "u_timer"), ("RAM 256 KiB", "u_ram")]
mods = []
for what, pre, names in [("core", "demo-pmp", MODULES), ("demo system", "demo-soc-pmp", SOC)]:
    for n in REGIONS:
        run = f"{pre}{n}-hier"
        if not os.path.isdir(os.path.join(SYN, run)):
            continue
        h = hier(run)
        tot = h[""]
        rest = list(tot)
        for label, path in names:
            v = h.get(path, (0, 0, 0, 0))
            rest = [a - b for a, b in zip(rest, v)]
            mods.append([what, n, label, *v])
        mods += [[what, n, "other", *rest], [what, n, "total", *tot]]
with open(os.path.join(ROOT, "results", "area_modules.csv"), "w", newline="") as f:
    w = csv.writer(f, lineterminator="\n")
    w.writerow("what,pmp_entries,module,lut,ff,bram36,dsp".split(","))
    w.writerows(mods)
print()
for r in mods:
    print(*r, sep="\t")
