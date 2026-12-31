param([int]$Seconds = 10, [string]$Serial, [switch]$Long)
$root = Split-Path $PSScriptRoot
if (!$Serial) {
    $Serial = (Get-Content -LiteralPath "$root\.local\board-serial.txt" -Raw -ErrorAction Stop).Trim()
}
if ($Serial -notmatch '^[A-Za-z0-9]{1,40}$') { throw 'Invalid board serial' }
$lib = "$HOME\radioconda\Library"
$env:PATH = "$lib\bin;$env:PATH"
$env:UHD_IMAGES_DIR = (Resolve-Path "$root\.local\reference\B220-Images").Path
foreach ($line in Get-Content "$root\.local\reference\SHA256SUMS") {
    $expected, $name = $line -split '  '
    if ((Get-FileHash "$env:UHD_IMAGES_DIR\$name").Hash -ne $expected) { throw $name }
}
foreach ($channels in '0','0,1') {
    $rates = if ($channels -eq '0') {8,20,22,24,25,28,30.72,32,40,56,61.44} else {8,10,12,15.36,20,30.72}
    if ($Long) {
        if ($channels -ne '0') { break }
        $Seconds = 60
        $rates = 8,16,20
    }
    foreach ($rate in $rates) {
        $log = "$root\.local\rx-$($channels.Split(',').Count)-$rate-$Seconds.log"
        & "$lib\lib\uhd\examples\benchmark_rate.exe" --args "type=b200,serial=$Serial,num_recv_frames=256" --rx_rate ($rate * 1000000) --rx_channels $channels --rx_otw sc16 --rx_cpu fc32 --duration $Seconds 2>&1 | ForEach-Object { "$_" } | Set-Content $log
        if ($LASTEXITCODE) { Get-Content $log -Tail 12; throw 'RX benchmark failed' }
        Get-Content $log | Select-String 'Testing receive|Num received|dropped|overruns|sequence errors \(Rx\)|timeouts \(Rx\)'
    }
}
