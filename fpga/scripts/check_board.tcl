# Review a fully linked board checkpoint in a separate directory.
# A new route can be requested for an exploratory build with timing violations.
set_param general.maxThreads 6
open_checkpoint [lindex $argv 0]
if {[lindex $argv 1] eq "reroute"} {
    route_design -unroute
    phys_opt_design
    route_design
    write_checkpoint -force revised.dcp
}
report_route_status -file routes.txt
report_timing_summary -report_unconstrained -file timing.txt
report_utilization -file utilization.txt
set regs [get_cells -quiet -hierarchical -filter {NAME =~ *spectrum_path.vrf/* && IS_SEQUENTIAL == 1}]
if {[llength $regs] == 0} {error "No spectrum registers found"}
foreach delay {min max} {
    report_timing -from $regs -delay_type $delay -max_paths 5 -file from_dsp_$delay.txt
    report_timing -to $regs -delay_type $delay -max_paths 5 -file to_dsp_$delay.txt
}
report_clock_interaction -file clocks.txt
report_bus_skew -file skew.txt
report_methodology -file methodology.txt
report_cdc -file cdc.txt
report_drc -file drc.txt
foreach delay {min max} {
    set slack [get_property SLACK [get_timing_paths -delay_type $delay -max_paths 1]]
    puts "BOARD $delay slack: $slack"
    if {$slack < 0} {error "Board timing violation"}
}
close_design
