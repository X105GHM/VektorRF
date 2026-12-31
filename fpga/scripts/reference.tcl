# Only operate on a disposable working copy of the community project.
open_project src/libresdr_b210.xpr
if {[file exists rom.vhd]} {
    set rtl [file normalize [file join [file dirname [info script]] ../rtl]]
    set vhdl [list $rtl/dsp_pkg.vhd [file normalize rom.vhd] $rtl/frontend.vhd $rtl/fft_stage.vhd $rtl/vrf_rx.vhd]
    # Freeze this run's sources before launching background synthesis and routing.
    set snapshot [file normalize rtl]
    file mkdir $snapshot
    set sources {}
    foreach f $vhdl {
        file copy $f $snapshot
        lappend sources [file join $snapshot [file tail $f]]
    }
    add_files -norecurse $sources
    set_property file_type {VHDL 2008} [get_files $sources]
}
report_ip_status -file ip_status.txt
foreach core [get_ips] {
    if {[get_property IS_LOCKED $core]} { upgrade_ip $core }
}
update_compile_order -fileset sources_1
reset_run synth_1
launch_runs synth_1 -jobs 3
wait_on_run synth_1
if {[get_property PROGRESS [get_runs synth_1]] ne "100%"} {error "reference synthesis failed"}
open_run synth_1
report_utilization -hierarchical -file ref_utilization.txt
report_clocks -file ref_clocks.txt
close_design
launch_runs impl_1 -to_step route_design -jobs 2
wait_on_run impl_1
if {[get_property PROGRESS [get_runs impl_1]] ne "100%"} {error "reference routing failed"}
open_run impl_1
report_timing_summary -report_unconstrained -file ref_timing.txt
report_route_status -file routes.txt
report_cdc -file ref_cdc.txt
report_utilization -file ref_area.txt
foreach delay {min max} {
    set slack [get_property SLACK [get_timing_paths -delay_type $delay -max_paths 1]]
    puts "BOARD $delay slack: $slack"
    if {$slack < 0} {error "Board timing violation"}
}
close_project
