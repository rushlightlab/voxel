# One-step Voxel build: optionally loads .toolchain/env.ps1 if present, builds voxel.exe,
# then stamps design/icon/voxel.ico into its Win32 PE resources (Explorer / taskbar icon).
param([switch]$Dev)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

$envScript = Join-Path $root ".toolchain\env.ps1"
if (Test-Path $envScript) {
    . $envScript
}

$targetDir = Join-Path $root "target"
if (-not (Test-Path $targetDir)) {
    New-Item -ItemType Directory -Force -Path $targetDir | Out-Null
}

$exe = Join-Path $targetDir "voxel.exe"
if ($Dev) {
    blood build app.main --dev -o $exe
} else {
    blood build app.main --release --opt 3 --lto thin -o $exe
}
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& (Join-Path $root "tools\stamp_exe_icon.ps1") -Exe $exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
