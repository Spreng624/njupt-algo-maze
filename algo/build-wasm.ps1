$ErrorActionPreference = "Stop"

$project = (Resolve-Path "$PSScriptRoot\..").Path
$emsdk = Join-Path $project ".tools\emsdk"
if (-not (Test-Path "$emsdk\emsdk.bat")) {
    New-Item -ItemType Directory -Force -Path (Split-Path $emsdk) | Out-Null
    git clone --depth 1 https://github.com/emscripten-core/emsdk.git $emsdk
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
if (-not (Test-Path "$emsdk\upstream\emscripten\emcc.exe")) {
    & "$emsdk\emsdk.bat" install latest
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

$node = (Get-ChildItem "$emsdk\node" -Recurse -Filter node.exe | Select-Object -First 1).FullName
$python = (Get-ChildItem "$emsdk\python" -Recurse -Filter python.exe | Select-Object -First 1).FullName
$config = @"
LLVM_ROOT = r"$($emsdk.Replace('\', '/'))/upstream/bin"
BINARYEN_ROOT = r"$($emsdk.Replace('\', '/'))/upstream"
EMSCRIPTEN_ROOT = r"$($emsdk.Replace('\', '/'))/upstream/emscripten"
NODE_JS = r"$($node.Replace('\', '/'))"
PYTHON = r"$($python.Replace('\', '/'))"
"@
Set-Content -LiteralPath "$emsdk\.emscripten" -Value $config -Encoding ascii

$env:EMSDK = $emsdk
$env:EM_CONFIG = "$emsdk\.emscripten"
$env:EM_CACHE = "$emsdk\upstream\emscripten\cache"
$env:PATH = "$emsdk\upstream\emscripten;$emsdk\upstream\bin;$(Split-Path $node);$(Split-Path $python);$env:PATH"

& "$emsdk\upstream\emscripten\emcmake.exe" cmake -S $PSScriptRoot -B "$PSScriptRoot\build-wasm" -G Ninja -DCMAKE_BUILD_TYPE=Release
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& cmake --build "$PSScriptRoot\build-wasm" --target maze_wasm -j 4
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
