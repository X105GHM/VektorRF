# Run in a separate PowerShell session with VectorRF closed. RX only.
param([switch]$Hardware, [switch]$Pmr)
$ErrorActionPreference='Stop'
if (!$Hardware) { throw 'Use -Hardware to measure a live B220 session.' }
if (Get-Process VectorRF -ErrorAction SilentlyContinue) { throw 'VectorRF is already open.' }
$root=Split-Path -Parent $PSScriptRoot
$lib=if ($env:RADIO_LIB) {$env:RADIO_LIB} else {"$HOME\radioconda\Library"}
$env:PATH="$lib\bin;$env:PATH"
$env:QT_PLUGIN_PATH="$lib\lib\qt6\plugins"
$env:UHD_IMAGES_DIR="$root\.local\reference\B220-Images"
Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
$options=@('--center','342.5MHz','--span','35MHz')
if ($Pmr) { $options=@('--center','342.5MHz','--span','2MHz','--demod','pmr') }
$app=Start-Process -FilePath "$root\build\VectorRF.exe" -ArgumentList $options -PassThru
function Read-VectorRfStats {
    $app.Refresh()
    if ($app.HasExited) { throw 'VectorRF exited before the measurement finished.' }
    if (!$app.MainWindowHandle) { return }
    $window=[System.Windows.Automation.AutomationElement]::FromHandle($app.MainWindowHandle)
    $window.FindAll([System.Windows.Automation.TreeScope]::Descendants,
        [System.Windows.Automation.Condition]::TrueCondition) |
        ForEach-Object {$_.Current.Name} | Where-Object {$_ -match 'FFT/s'}
}
try {
    for ($i=0;$i -lt 50;$i++) {
        Start-Sleep -Seconds 1
        $status=Read-VectorRfStats
        if ($status) {break}
    }
    if (!$status) { throw 'No live FFT data.' }
    $status
    Start-Sleep -Seconds 4
    $app.Refresh()
    $cpu=$app.TotalProcessorTime.TotalSeconds
    $clock=[Diagnostics.Stopwatch]::StartNew()
    foreach ($k in 1..3) {
        Start-Sleep -Seconds 5
        $app.Refresh()
        [pscustomobject]@{
            Seconds=[math]::Round($clock.Elapsed.TotalSeconds,2)
            CorePercent=[math]::Round(($app.TotalProcessorTime.TotalSeconds-$cpu)*100/$clock.Elapsed.TotalSeconds,1)
            PrivateMiB=[math]::Round($app.PrivateMemorySize64/1MB,1)
            WorkingMiB=[math]::Round($app.WorkingSet64/1MB,1)
        }
    }
    Read-VectorRfStats
} finally {
    if (!$app.HasExited) {
        [void]$app.CloseMainWindow()
        [void]$app.WaitForExit(6000)
    }
}
