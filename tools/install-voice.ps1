# Restore the locally verified Windows decoder. No drivers, PATH changes or admin rights.
param([string]$Archive)
$ErrorActionPreference = 'Stop'
$root = Join-Path (Split-Path -Parent $PSScriptRoot) '.local'
$target = Join-Path $root 'digital'
$binary = Join-Path $target 'bin\dsd-neo.exe'
$zipHash = 'BA9060811BE503D3B8DAE08C9CC3FB8DAE19A665A66469FCF5925651EA3300C9'
$exeHash = '83CAABD7350A5009B148D2907BAA78DBDFFBE32F50D16E813A4093F58B48AB6D'
if ((Test-Path -LiteralPath $binary) -and (Get-FileHash -LiteralPath $binary).Hash -eq $exeHash) {
    Write-Output 'DSD-neo 2680821 installed.'
    return
}
if (Test-Path -LiteralPath $target) { throw "Inspect existing directory first: $target" }
if (!$Archive) {
    $Archive = Join-Path $root 'dsd-neo-msvc-x86_64-native-nightly.zip'
}
if (!(Test-Path -LiteralPath $Archive)) { throw 'Supply the archived Windows release 2680821 with -Archive. See docs/voice.md.' }
if ((Get-FileHash -LiteralPath $Archive).Hash -ne $zipHash) { throw 'Unexpected DSD-neo archive.' }
Expand-Archive -LiteralPath $Archive -DestinationPath $target
if ((Get-FileHash -LiteralPath $binary).Hash -ne $exeHash) { throw 'Unexpected DSD-neo executable.' }
Write-Output 'DSD-neo 2680821 installed.'
