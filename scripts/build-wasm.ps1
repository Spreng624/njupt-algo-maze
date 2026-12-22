$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$builder = Join-Path $projectRoot "algo\build-wasm.ps1"

if (-not (Test-Path -LiteralPath $builder)) {
    throw "algo/build-wasm.ps1 was not found."
}

& $builder
if ($LASTEXITCODE -ne 0) {
    throw "WASM build failed with exit code $LASTEXITCODE."
}
