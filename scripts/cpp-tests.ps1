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

& cmake --build $buildDirectory --target maze_tests --parallel 4
if ($LASTEXITCODE -ne 0) {
    throw "Building maze_tests failed with exit code $LASTEXITCODE."
}

$executable = Join-Path $buildDirectory "maze_tests.exe"
& $executable
if ($LASTEXITCODE -ne 0) {
    throw "maze_tests.exe failed with exit code $LASTEXITCODE."
}
