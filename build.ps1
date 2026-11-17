# Configures and builds BeatViz (VST3 + Standalone) in Release with Visual Studio 2022.
# Usage:  powershell -ExecutionPolicy Bypass -File build.ps1
$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) {
    throw "No Visual Studio with the C++ toolset found. In Visual Studio Installer, add the 'Desktop development with C++' workload."
}

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) { $cmake = "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" }
if (-not (Test-Path $cmake)) { throw "CMake not found. It ships with the 'Desktop development with C++' workload." }

& $cmake -S . -B build -G "Visual Studio 17 2022" -A x64
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cmake --build build --config Release --parallel
if ($LASTEXITCODE) { exit $LASTEXITCODE }

$out = Join-Path $PSScriptRoot "build\BeatViz_artefacts\Release"
Write-Host ""
Write-Host "VST3:       $out\VST3\BeatViz.vst3"
Write-Host "Standalone: $out\Standalone\BeatViz.exe"
