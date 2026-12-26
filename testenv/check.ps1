# Builds the test environment and runs its tests, with fake games only.
$ErrorActionPreference = 'Stop'
$build = Join-Path (Split-Path $PSScriptRoot) 'build-testenv'
& cmake -S $PSScriptRoot -B $build -G 'Visual Studio 17 2022' -A x64 | Out-Null
& cmake --build $build --config Release -- '/m' '/verbosity:minimal' | Out-Host
if ($LASTEXITCODE) { throw 'the build failed' }
& ctest --test-dir $build -C Release -j 12 --output-on-failure
exit $LASTEXITCODE
