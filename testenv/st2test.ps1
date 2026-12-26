<#
.SYNOPSIS
  Builds the test environment if needed and hands everything to st2-testenv.exe (docs/testenv.md).
.EXAMPLE
  pwsh testenv\st2test.ps1 check boot
  pwsh testenv\st2test.ps1 run host-guest
  pwsh testenv\st2test.ps1 show last
#>
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot
$build = Join-Path $repo 'build-testenv'
$exe = Join-Path $build 'Release\st2-testenv.exe'
# A run that is going on keeps the program in use: then it cannot be built, but "stop" must work.
$busy = $false
if (Test-Path $exe) { try { [IO.File]::Open($exe, 'Open', 'ReadWrite', 'None').Dispose() } catch { $busy = $true } }
$sources = Get-ChildItem "$PSScriptRoot\src", "$PSScriptRoot\CMakeLists.txt" -File
$old = -not (Test-Path $exe) -or ($sources.LastWriteTime | Measure-Object -Maximum).Maximum -gt (Get-Item $exe).LastWriteTime
if ($old -and $busy) { Write-Host 'st2-testenv.exe is in use, so it is not built again now: this is the earlier one' }
elseif ($old) {
    & cmake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64 | Out-Null
    & cmake --build $build --config Release --target st2-testenv -- '/verbosity:minimal' | Out-Host
    if ($LASTEXITCODE) { throw 'the build failed' }
}
& $exe @args
exit $LASTEXITCODE
