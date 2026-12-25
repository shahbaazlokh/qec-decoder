# Build the ALINX 4EV project in Vivado batch mode.
if {[llength $argv] < 1 || [llength $argv] > 2} {
  error "usage: vivado -mode batch -source build_hw.tcl -tclargs PROJECT_XPR ?JOBS?"
}

set xpr [file normalize [lindex $argv 0]]
set jobs [expr {[llength $argv] == 2 ? [lindex $argv 1] : 4}]

open_project $xpr
update_compile_order -fileset sources_1
launch_runs impl_1 -to_step write_bitstream -jobs $jobs
wait_on_run impl_1

set status [get_property STATUS [get_runs impl_1]]
puts "BUILD_HW_STATUS $status"
if {![string match "*Complete*" $status]} {
  close_project
  error "implementation failed: $status"
}

set board_dir [file dirname [file dirname $xpr]]
set reports_dir [file join $board_dir reports]
file mkdir $reports_dir
open_run impl_1
report_timing_summary -max_paths 10 -routable_nets -report_unconstrained \
  -file [file join $reports_dir timing_summary.rpt] -warn_on_violation
report_utilization -file [file join $reports_dir utilization_summary.rpt]
puts "BUILD_HW_REPORTS $reports_dir"

set xsa_dir [file join $board_dir xsa]
file mkdir $xsa_dir
set xsa_file [file join $xsa_dir qec_alinx_4ev.xsa]
write_hw_platform -fixed -include_bit -force -file $xsa_file
puts "BUILD_HW_XSA $xsa_file"

close_project
