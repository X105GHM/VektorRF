# Offline only. Compare the pad properties against the unmodified board design.
set_param general.maxThreads 6
proc pinmap {label path} {
    open_checkpoint $path
    if {[get_property PART [current_design]] ne "xc7a200tfbg484-2"} {error "Unexpected board"}
    # miniRev0.pdf, p. 12. Configuration bank 0 uses 1.8 V, CFGBVS strapped low.
    set_property CFGBVS GND [current_design]
    set_property CONFIG_VOLTAGE 1.8 [current_design]
    if {$label eq "spectrum" && [lindex $::argv 2] eq "mixed"} {
        if {![llength [get_cells -quiet -hierarchical -filter {NAME =~ *spectrum_path.mux* && REF_NAME =~ RAMB*}]]} {
            error "IQ FIFO missing"
        }
        foreach directive {Default AggressiveExplore} {
            if {[get_property SLACK [get_timing_paths -delay_type max -max_paths 1]] >= 0 &&
                [get_property SLACK [get_timing_paths -delay_type min -max_paths 1]] >= 0} break
            if {$directive eq "Default"} {phys_opt_design} else {phys_opt_design -directive $directive}
            write_checkpoint -force post-$directive.dcp
        }
        report_timing_summary -report_unconstrained -file final-timing.txt
        report_methodology -file final-methodology.txt
    }
    report_io -file $label-io.rpt
    set rows {}
    foreach p [lsort [get_ports *]] {
        set row [list $p]
        foreach key {PACKAGE_PIN DIRECTION IOSTANDARD DRIVE SLEW PULLTYPE} {
            lappend row [get_property -quiet $key [get_ports [list $p]]]
        }
        lappend rows [join $row ,]
    }
    set out [open $label.csv w]
    puts $out "port,pin,direction,standard,drive,slew,pull"
    puts $out [join $rows "\n"]
    close $out
    puts "PORTS $label [llength $rows]"
    return $rows
}
if {[file extension [lindex $argv 0]] eq ".csv"} {
    set saved [open [lindex $argv 0] r]
    set stock [lrange [split [string trim [read $saved]] "\n"] 1 end]
    close $saved
} else {
    set stock [pinmap reference [lindex $argv 0]]
    close_design
}
set dsp [pinmap spectrum [lindex $argv 1]]
if {[join $stock "\n"] ne [join $dsp "\n"] || ![llength $dsp]} {error "Board interface differs"}
if {![llength [get_cells -quiet -hierarchical -filter {NAME =~ *spectrum_path*vrf/* && IS_SEQUENTIAL == 1}]]} {
    error "No FFT registers"
}
foreach delay {min max} {
    set slack [get_property SLACK [get_timing_paths -delay_type $delay -max_paths 1]]
    puts "Slack $delay $slack"
    if {![string is double -strict $slack] || $slack < 0} {error "Timing violation"}
}
report_drc -file spectrum-drc.rpt
report_route_status -file spectrum-routes.rpt
set_property BITSTREAM.GENERAL.COMPRESS TRUE [current_design]
write_bitstream -force -bin_file vectorrf_rx.bit
close_design
