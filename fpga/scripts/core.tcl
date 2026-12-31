set rtl [file normalize [file join [file dirname [info script]] ../rtl]]
if {[lindex $argv 0] eq "pulse_rx"} {
    set top pulse_rx
    read_vhdl -vhdl2008 $rtl/pulse_rx.vhd
} elseif {[lindex $argv 0] eq "dsss_demod"} {
    set top dsss_demod
    read_vhdl -vhdl2008 $rtl/dsss_demod.vhd
} else {
    set top vrf_rx
    foreach f [list $rtl/dsp_pkg.vhd rom.vhd $rtl/frontend.vhd $rtl/fft_stage.vhd $rtl/vrf_rx.vhd] {
        read_vhdl -vhdl2008 $f
    }
}
synth_design -top $top -part xc7a200tfbg484-2 -mode out_of_context
create_clock -name radio -period 10.000 [get_ports clk]
report_utilization -hierarchical -file utilization_synth.txt
opt_design
place_design
phys_opt_design
route_design
report_utilization -file utilization.txt
report_timing_summary -file timing.txt
report_route_status -file routes.txt
report_cdc -file cdc.txt
foreach delay {min max} {
    set slack [get_property SLACK [get_timing_paths -delay_type $delay -max_paths 1]]
    puts "CORE $delay slack: $slack"
    if {$slack < 0} {error "Core timing violation"}
}
