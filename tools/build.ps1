# One-step Voxel build: loads the local toolchain, builds voxel.exe, then stamps
# design/icon/voxel.ico into its Win32 PE resources (Explorer / taskbar file icon).
param([switch]$Dev)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
. (Join-Path $root ".toolchain\env.ps1")
$exe = Join-Path $root "target\voxel.exe"
if ($Dev) {
    blood build app.main --dev -o $exe
} else {
    blood build app.main --release --opt 3 --lto thin -o $exe
}
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $root "tools\stamp_exe_icon.ps1")
