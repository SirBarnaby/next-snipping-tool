# Configures and builds into build\, then runs the tests.
[CmdletBinding()]
param(
    [ValidateSet('Release', 'Debug')][string]$Configuration = 'Release',
    [string]$BuildDirectory = (Join-Path $PSScriptRoot 'build'),
    [switch]$SkipTests
)
$ErrorActionPreference = 'Stop'
$cmake = (Get-Command cmake.exe -ErrorAction SilentlyContinue).Source
if (-not $cmake) { throw 'CMake 3.24 or later is needed.' }
# Reused build nodes from an interrupted build can hang the next one.
$env:MSBUILDDISABLENODEREUSE = '1'
& $cmake -S $PSScriptRoot -B $BuildDirectory -G 'Visual Studio 17 2022' -A x64
if ($LASTEXITCODE) { throw 'Configuring failed.' }
& $cmake --build $BuildDirectory --config $Configuration --parallel
if ($LASTEXITCODE) { throw 'The build failed.' }
if (-not $SkipTests) {
    & (Join-Path (Split-Path $cmake) 'ctest.exe') --test-dir $BuildDirectory -C $Configuration --output-on-failure --parallel $env:NUMBER_OF_PROCESSORS
    if ($LASTEXITCODE) { throw 'Tests failed.' }
}
