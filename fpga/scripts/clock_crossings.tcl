# Inspect only the radio / bus and PLL boundaries. The full CDC report includes
# paths between the two clock choices of the radio clock multiplexer.
set_param general.maxThreads 4
open_checkpoint [lindex $argv 0]
set radio [get_clocks {CAT_DCLK_P rx_clk_mimo_bufr}]
set other [get_clocks {clk_out2_100_bus_gen_clks clk_out3_200_ref_pll_gen_clks}]
if {[llength $radio] != 2 || [llength $other] != 2} {error "Unexpected board clocks"}
set mux [get_cells -hier -filter {REF_NAME == BUFGCTRL}]
foreach m $mux {
    foreach p [get_pins -of_objects $m] {
        puts "CLOCK MUX $p [get_nets -quiet -of_objects $p]"
    }
}
report_cdc -details -from $other -to $radio -file into_radio.txt
report_cdc -details -from $radio -to $other -file from_radio.txt
close_design
