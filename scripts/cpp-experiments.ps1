param(
    [string]$OutputDirectory = ""
)

$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$sourceDirectory = Join-Path $projectRoot "algo"
$buildDirectory = Join-Path $sourceDirectory "build-native"

if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    throw "cmake was not found. Install CMake, Ninja, and a C++17 compiler first."
}

& cmake -S $sourceDirectory -B $buildDirectory -G Ninja -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) {
    throw "CMake configuration failed with exit code $LASTEXITCODE."
}

& cmake --build $buildDirectory --target expt --parallel 4
if ($LASTEXITCODE -ne 0) {
    throw "Building expt failed with exit code $LASTEXITCODE."
}

if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $projectRoot "output"
}

New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null
$resolvedOutput = (Resolve-Path -LiteralPath $OutputDirectory).Path
Write-Host "Experiment output directory: $resolvedOutput"
Write-Host "Existing CSV files with the same names will be replaced."

$executable = Join-Path $buildDirectory "expt.exe"
& $executable $resolvedOutput
if ($LASTEXITCODE -ne 0) {
    throw "expt.exe failed with exit code $LASTEXITCODE."
}
