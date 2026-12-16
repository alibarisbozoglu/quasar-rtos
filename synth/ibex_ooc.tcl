# Ibex core alone (synth/ibex_ooc_top.sv), out of context: area, timing, power. Same method as the T1.5 core
# evaluation (area-cycles/methods/horcrux/horcrux_area.tcl): synth -mode out_of_context, a 5 ns clock,
# opt / place / route, post-route reports. Fmax = 1000 / (period - WNS).
#
#   vivado -mode batch -source ibex_ooc.tcl -tclargs <fusesoc_work_dir> <out_dir> <defines> [part] [period_ns]
#          [top] [flatten] [demo_system.sv]
#
# <fusesoc_work_dir>  directory of the FuseSoC Vivado setup of lowrisc:ibex:ibex_top (its project tcl lists
#                     the sources and include directories)
# <defines>           the IBEX_<Parameter>=<value> macros, space separated
# [top]               ibex_ooc_top (default, the core alone) or ibex_demo_system (the whole SoC, scripts/synth_demo.sh)
# [flatten]           synth_design -flatten_hierarchy: rebuilt (default, for totals and Fmax) or none (keeps the
#                     module boundaries, for a breakdown per module)
# [demo_system.sv]    used instead of the project's ibex_demo_system.sv (another number of PMP regions)
lassign $argv work out defines part period top flatten demo_sv
if {$part eq ""}   { set part xc7a100tftg256-2 }
if {$period eq ""} { set period 5.0 }
if {$top eq ""}     { set top ibex_ooc_top }
if {$flatten eq ""} { set flatten rebuilt }
set here [file dirname [file normalize [info script]]]
file mkdir $out
set_param general.maxThreads 2
set_part $part

# sources and include directories from the FuseSoC project tcl (paths relative to its directory)
set f [open [glob $work/{lowrisc_*_0.1,lowrisc_ibex_demo_system_0}.tcl]]; set proj [read $f]; close $f
set incdirs {}
foreach line [split $proj \n] {
  if {[regexp {^read_verilog -sv \{(.*)\}} $line -> src]} {
    if {$demo_sv ne "" && [file tail $src] eq "ibex_demo_system.sv"} { set file $demo_sv } else { set file $work/$src }
    # board top levels and clock generators are not part of the out-of-context design
    if {![string match "*/fpga/*" $src]} { read_verilog -sv $file }
  }
  if {[regexp {include_dirs \[list ([^\]]*)\]} $line -> dirs]} {
    foreach d $dirs { lappend incdirs [file normalize $work/$d] }
  }
}
if {$top eq "ibex_ooc_top"} { read_verilog -sv $here/ibex_ooc_top.sv; set clk clk_i } else { set clk clk_sys_i }

synth_design -top $top -flatten_hierarchy $flatten -part $part -mode out_of_context -include_dirs $incdirs \
  -verilog_define [concat FPGA_XILINX=1 $defines]
create_clock -name clk -period $period [get_ports $clk]
opt_design
report_utilization -file $out/util_opt.rpt
place_design
route_design
report_utilization -file $out/util_route.rpt
report_utilization -hierarchical -hierarchical_depth 6 -file $out/util_hier_route.rpt
report_timing_summary -file $out/timing_route.rpt
report_timing -max_paths 1 -nworst 1 -file $out/path_route.rpt
report_power -file $out/power_route.rpt
set wns [get_property SLACK [get_timing_paths -max_paths 1 -setup]]
puts "RESULT wns $wns fmax [format %.1f [expr {1000.0 / ($period - $wns)}]]"
