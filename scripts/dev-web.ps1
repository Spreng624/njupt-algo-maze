$ErrorActionPreference = "Stop"

$projectRoot = Split-Path -Parent $PSScriptRoot
$webRoot = Join-Path $projectRoot "web"

if (-not (Get-Command npm -ErrorAction SilentlyContinue)) {
    throw "npm was not found. Install Node.js before starting the web workbench."
}

Push-Location $webRoot
try {
    if (-not (Test-Path -LiteralPath (Join-Path $webRoot "node_modules"))) {
        & npm ci
        if ($LASTEXITCODE -ne 0) {
            throw "npm ci failed with exit code $LASTEXITCODE."
        }
    }

    & npm run dev
    if ($LASTEXITCODE -ne 0) {
        throw "The development server exited with code $LASTEXITCODE."
    }
}
finally {
    Pop-Location
}
