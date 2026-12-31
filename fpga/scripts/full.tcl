# Exploratory route only. Quick does not enforce timing. For sign-off use the
# Board flow and review timing, methodology and CDC reports separately.
# A separate working directory keeps all reports independent of project runs.
set_param general.maxThreads 4
open_project -read_only ../board/src/libresdr_b210.xpr
if {[llength [get_files -quiet */vrf_rx.vhd]] != 1} {error "VRF sources missing"}
synth_design -top libresdr_b210 -part xc7a200tfbg484-2 -directive RuntimeOptimized
report_utilization -hierarchical -file synthesis.txt
if {[llength [get_cells -quiet -hier -filter {IS_BLACKBOX == 1}]]} {
    error "Unresolved IP"
}
opt_design
place_design -directive Quick
route_design -directive Quick
report_route_status -file routes.txt
report_timing_summary -report_unconstrained -file timing.txt
report_utilization -file utilization.txt
report_cdc -file cdc.txt
report_drc -file drc.txt
write_checkpoint -force routed.dcp
close_project
