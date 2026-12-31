param(
    [ValidateSet('Sim','Core','Reference','Board','Framer','Mux','Verify','RxVector','Replay','Audit','Clocks','Vna','Dsss','DsssCore','Pulse','PulseCore')]
    [string]$Task='Sim',
    [string]$IqFile,
    [string]$Checkpoint,
    [switch]$Reroute,
    [string]$VivadoBin
)
$ErrorActionPreference='Stop'
$root = Split-Path $PSScriptRoot
if (!$VivadoBin) {
    if ($env:XILINX_VIVADO) {
        $VivadoBin = Join-Path $env:XILINX_VIVADO 'bin'
    } elseif (Get-Command vivado.bat -ErrorAction SilentlyContinue) {
        $VivadoBin = Split-Path (Get-Command vivado.bat).Source
    } elseif (Test-Path -LiteralPath "$root\.local\vivado-bin.txt") {
        $VivadoBin = (Get-Content -LiteralPath "$root\.local\vivado-bin.txt" -Raw).Trim()
    }
}
if ($Task -ne 'Verify' -and (!$VivadoBin -or !(Test-Path -LiteralPath "$VivadoBin\vivado.bat"))) {
    throw 'Set -VivadoBin to the Vivado bin directory.'
}
$design = Join-Path $root 'fpga'
$rtl = Join-Path $design 'rtl'
$bench = Join-Path $design 'testbench'
$tools = Join-Path $design 'scripts'
function Invoke-FpgaProgram {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program exited with $LASTEXITCODE" }
}
function Test-FpgaLog {
    param([string]$File, [string]$Marker)
    if (!(Select-String -Path $File -SimpleMatch $Marker -Quiet) -or
        (Select-String -Path $File -Pattern '^(Failure|Fatal|Error):' -Quiet)) { throw "Check $File" }
}

if ($Task -eq 'Replay') {
    if (!$IqFile -or (Get-Item -LiteralPath $IqFile).Length -ne 32768) {
        throw 'Replay expects -IqFile with 8192 interleaved little-endian sc16 pairs'
    }
    $IqFile = (Resolve-Path -LiteralPath $IqFile).Path
}
if ($Task -in 'Audit','Clocks') {
    if (!$Checkpoint -or [IO.Path]::GetExtension($Checkpoint) -ne '.dcp') {
        throw "$Task expects -Checkpoint <routed.dcp>"
    }
    $Checkpoint = (Resolve-Path -LiteralPath $Checkpoint).Path
}
$recorded = $Task -in 'RxVector','Replay'
$folder = switch ($Task) {
    'Sim' {'verify'}
    'Vna' {'vna'}
    'Pulse' {'pulse'}
    'PulseCore' {'pulse-core'}
    'Dsss' {'dsss'}
    'DsssCore' {'dsss-core'}
    'RxVector' {'rx-' + (Get-Date -Format 'yyyyMMdd-HHmmss')}
    'Replay' {'replay-' + (Get-Date -Format 'yyyyMMdd-HHmmss')}
    'Verify' {'verify'}
    'Framer' {'framer'}
    'Mux' {'muxsim'}
    'Core' {'dsp'}
    'Reference' {'ref'}
    'Board' {'board'}
    'Audit' {'audit-' + (Get-Date -Format 'yyyyMMdd-HHmmss')}
    'Clocks' {'clocks-' + (Get-Date -Format 'yyyyMMdd-HHmmss-fff')}
}
$work = Join-Path $root "build-fpga\$folder"
if (($Task -in 'Board','Reference') -and (Test-Path "$work\src")) {
    $work += '-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
}
New-Item -ItemType Directory -Force -Path $work | Out-Null
Write-Output "Working directory $work"
Push-Location $work
try {
    if ($Task -eq 'PulseCore') {
        Invoke-FpgaProgram "$VivadoBin\vivado.bat" @('-mode','batch','-source',"$tools\core.tcl",
            '-nojournal','-log','core.log','-tclargs','pulse_rx')
        return
    }
    if ($Task -eq 'Pulse') {
        Invoke-FpgaProgram "$VivadoBin\xvhdl.bat" @('--2008',"$rtl\pulse_rx.vhd","$bench\tb_pulse.vhd")
        Invoke-FpgaProgram "$VivadoBin\xelab.bat" @('work.tb_pulse','-s','check_pulse','-mt','2')
        Invoke-FpgaProgram "$VivadoBin\xsim.bat" @('check_pulse','-runall','-log','run.log')
        Test-FpgaLog run.log 'PULSE TEST COMPLETE'
        return
    }
    if ($Task -eq 'DsssCore') {
        Invoke-FpgaProgram "$VivadoBin\vivado.bat" @('-mode','batch','-source',"$tools\core.tcl",
            '-nojournal','-log','core.log','-tclargs','dsss_demod')
        return
    }
    if ($Task -eq 'Dsss') {
        Invoke-FpgaProgram "$VivadoBin\xvhdl.bat" @('--2008',"$rtl\dsss_demod.vhd","$bench\tb_dsss.vhd")
        Invoke-FpgaProgram "$VivadoBin\xelab.bat" @('work.tb_dsss','-s','check_dsss','-mt','2')
        Invoke-FpgaProgram "$VivadoBin\xsim.bat" @('check_dsss','-runall','-log','run.log')
        Test-FpgaLog run.log 'DSSS TEST COMPLETE'
        return
    }
    if ($Task -eq 'Vna') {
        Invoke-FpgaProgram "$VivadoBin\xvhdl.bat" @('--2008',"$rtl\vna_point.vhd","$bench\tb_vna.vhd")
        Invoke-FpgaProgram "$VivadoBin\xelab.bat" @('work.tb_vna','-s','check_vna','-mt','2')
        Invoke-FpgaProgram "$VivadoBin\xsim.bat" @('check_vna','-runall','-log','run.log')
        Test-FpgaLog run.log 'VNA TEST COMPLETE'
        return
    }
    if ($Task -eq 'Clocks') {
        Invoke-FpgaProgram "$VivadoBin\vivado.bat" @('-mode','batch','-source',"$tools\clock_crossings.tcl",
            '-nojournal','-log','clock.log','-tclargs',$Checkpoint)
        return
    }
    if ($Task -eq 'Audit') {
        $action = if ($Reroute) {'reroute'} else {'inspect'}
        Invoke-FpgaProgram "$VivadoBin\vivado.bat" @('-mode','batch','-source',"$tools\check_board.tcl",
            '-nojournal','-log','audit.log','-tclargs',$Checkpoint,$action)
        return
    }
    if ($Task -in 'Board','Reference') {
        $params = @("$tools\prepare_board.py")
        if ($Task -eq 'Reference') { $params += '--reference' }
        Invoke-FpgaProgram python $params
        Invoke-FpgaProgram "$VivadoBin\vivado.bat" @('-mode','batch','-source',"$tools\reference.tcl",'-nojournal','-log','rebuild.log')
        return
    }
    if ($Task -in 'Sim','Core','Framer','Mux' -or $recorded) {
        Invoke-FpgaProgram python @("$tools\rom.py")
        if ($Task -eq 'Core') {
            Invoke-FpgaProgram "$VivadoBin\vivado.bat" @('-mode','batch','-source',"$tools\core.tcl",'-nojournal','-log','core.log')
            return
        }
        Invoke-FpgaProgram "$VivadoBin\xvhdl.bat" @('--2008',"$rtl\dsp_pkg.vhd",'rom.vhd',"$rtl\frontend.vhd","$rtl\fft_stage.vhd","$rtl\vrf_rx.vhd")
    }
    if ($Task -eq 'Mux') {
        Invoke-FpgaProgram "$VivadoBin\xvlog.bat" @("$rtl\vrf_mux.v","$bench\tb_mux.v")
        Invoke-FpgaProgram "$VivadoBin\xelab.bat" @('work.tb_mux','-timescale','1ns/1ps','-s','check_mux','-mt','2')
        Invoke-FpgaProgram "$VivadoBin\xsim.bat" @('check_mux','-runall','-log','sim.log')
        Test-FpgaLog sim.log 'MUX TEST COMPLETE'
        return
    }
    if ($Task -eq 'Framer') {
        $lib = "$work\src\libresdr_b210.srcs\sources_1\imports\lib"
        if (!(Test-Path $lib)) { Invoke-FpgaProgram python @("$tools\prepare_board.py",'--reference') }
        Invoke-FpgaProgram "$VivadoBin\xvlog.bat" @('-i',"$lib\control","$lib\control\setting_reg.v",
            "$lib\control\ram_2port.v","$lib\fifo\axi_fifo.v","$lib\fifo\axi_fifo_short.v",
            "$lib\fifo\axi_fifo_bram.v","$lib\timing\time_compare.v",
            "$lib\vita_200\new_rx_control.v","$lib\vita_200\new_rx_framer.v")
        Invoke-FpgaProgram "$VivadoBin\xvhdl.bat" @('--2008',"$bench\tb_framer.vhd")
        Invoke-FpgaProgram "$VivadoBin\xelab.bat" @('work.tb_framer','-L','unisims_ver','-s','check_framer','-mt','2')
        Invoke-FpgaProgram "$VivadoBin\xsim.bat" @('check_framer','-runall','-log','framer.log')
        Test-FpgaLog framer.log 'CHDR TEST COMPLETE'
        return
    }
    if ($recorded) {
        if ($Task -eq 'Replay') {
            Copy-Item -LiteralPath $IqFile -Destination 'first_group.sc16'
        } else {
            $env:PATH="$HOME\radioconda\Library\bin;$env:PATH"
            Invoke-FpgaProgram "$HOME\radioconda\python.exe" @("$root\tools\rx_vector.py")
        }
        Invoke-FpgaProgram python @("$bench\reference.py",'--iq','first_group.sc16')
    } else {
        Invoke-FpgaProgram python @("$bench\reference.py")
    }
    if ($Task -eq 'Sim' -or $recorded) {
        Invoke-FpgaProgram "$VivadoBin\xvhdl.bat" @('--2008',"$bench\tb_rx.vhd")
        Invoke-FpgaProgram "$VivadoBin\xelab.bat" @('work.tb_rx','-s','check_rx','-mt','2')
        Invoke-FpgaProgram "$VivadoBin\xsim.bat" @('check_rx','-runall','-log','run.log')
    }
    Test-FpgaLog run.log 'VRF TEST COMPLETE'
    Invoke-FpgaProgram python @("$bench\reference.py",'--verify')
    $lib = if ($env:RADIO_LIB) { $env:RADIO_LIB } else { "$HOME\radioconda\Library" }
    $env:PATH="$lib\bin;$env:PATH"
    if (!$recorded) {
        Invoke-FpgaProgram "$root\build\packet_test.exe" @('validated.vrf')
    }
    Invoke-FpgaProgram "$root\build\packet_bench.exe" @('first_group.sc16','validated.vrf')
} finally {
    Pop-Location
}
