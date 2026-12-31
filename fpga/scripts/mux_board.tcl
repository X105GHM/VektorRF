# Reuse the generated, pinned Vivado project. Replace only the RX module in memory.
set_param general.maxThreads 6
open_project src/libresdr_b210.xpr
set radio [get_files */radio_legacy.v]
if {[llength $radio]!=1} {error "radio_legacy source ambiguous"}
remove_files $radio
add_files -norecurse [list [file normalize radio_legacy.v] [file normalize ../../fpga/rtl/vrf_mux.v]]
update_compile_order -fileset sources_1
synth_design -top libresdr_b210 -part xc7a200tfbg484-2 -directive RuntimeOptimized
if {[llength [get_cells -quiet -hier -filter {IS_BLACKBOX == 1}]]} {error "Missing IP"}
report_utilization -hierarchical -file hierarchy.txt
set_property CFGBVS GND [current_design]
set_property CONFIG_VOLTAGE 1.8 [current_design]
opt_design
write_checkpoint -force optimized.dcp
place_design -directive Quick
write_checkpoint -force placed.dcp
phys_opt_design
route_design
write_checkpoint -force routed.dcp
report_route_status -file routes.txt
report_timing_summary -report_unconstrained -file timing.txt
report_utilization -file utilization.txt
report_methodology -file methodology.txt
report_drc -file drc.txt
foreach delay {min max} {
    set slack [get_property SLACK [get_timing_paths -delay_type $delay -max_paths 1]]
    puts "BOARD $delay slack: $slack"
    if {$slack < 0} {error "Timing violation"}
}
close_project
