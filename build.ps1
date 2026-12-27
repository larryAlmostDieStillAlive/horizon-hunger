# Builds HungerMod (Release, x64) and runs the tests.
param([switch]$NoTests)
$ErrorActionPreference = 'Stop'

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio (C++ build tools) not found.' }
$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path $cmake)) { $cmake = 'cmake' }
$ctest = Join-Path (Split-Path $cmake) 'ctest.exe'

Push-Location $PSScriptRoot
try {
    & $cmake -S . -B build -G 'Visual Studio 17 2022' -A x64 | Out-Host
    if ($LASTEXITCODE) { throw 'CMake configure failed' }
    & $cmake --build build --config Release --parallel | Out-Host
    if ($LASTEXITCODE) { throw 'Build failed' }
    if (-not $NoTests) {
        & $ctest --test-dir build -C Release --output-on-failure | Out-Host
        if ($LASTEXITCODE) { throw 'Tests failed' }
    }
} finally { Pop-Location }
