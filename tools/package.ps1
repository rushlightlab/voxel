# Packages Voxel for Windows x64:
#   1. Builds release target\voxel.exe and stamps voxel.ico (unless -SkipBuild)
#   2. Creates dist\Voxel-<Version>-win64-portable.zip
#   3. Compiles dist\Voxel-<Version>-win64-setup.exe via Inno Setup 6 (unless -SkipInstaller)
param(
    [string]$Version = "0.1.0",
    [switch]$SkipBuild,
    [switch]$SkipInstaller
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

if (-not $SkipBuild) {
    & (Join-Path $root "tools\build.ps1")
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

$exe = Join-Path $root "target\voxel.exe"
if (-not (Test-Path $exe)) {
    throw "voxel.exe not found at $exe (run without -SkipBuild first)"
}

$distDir = Join-Path $root "dist"
$stageName = "Voxel-$Version-win64"
$stageDir = Join-Path $distDir "staging\$stageName"
if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

# Stage binary, legal files, and original sample assets
Copy-Item -Path $exe -Destination (Join-Path $stageDir "voxel.exe")
Copy-Item -Path (Join-Path $root "LICENSE") -Destination (Join-Path $stageDir "LICENSE")
Copy-Item -Path (Join-Path $root "THIRD_PARTY_NOTICES.md") -Destination (Join-Path $stageDir "THIRD_PARTY_NOTICES.md")

foreach ($sub in @("luts", "overlays", "vxshader_samples")) {
    $src = Join-Path $root "app\$sub"
    if (Test-Path $src) {
        Copy-Item -Recurse -Path $src -Destination (Join-Path $stageDir $sub)
    }
}

# Build portable zip
$zipPath = Join-Path $distDir "Voxel-$Version-win64-portable.zip"
if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
Compress-Archive -Path "$stageDir\*" -DestinationPath $zipPath -CompressionLevel Optimal
$zipSizeMB = [Math]::Round((Get-Item $zipPath).Length / 1MB, 2)
"created $zipPath ($zipSizeMB MB)"

# Build Inno Setup installer
if (-not $SkipInstaller) {
    $iscc = Get-Command iscc.exe -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Source
    if (-not $iscc) {
        $candidates = @(
            "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
            "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
            "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
        )
        $iscc = $candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
    }
    if (-not $iscc) {
        throw "Inno Setup 6 (ISCC.exe) not found. Install it with 'winget install --id JRSoftware.InnoSetup' or pass -SkipInstaller."
    }

    $issPath = Join-Path $root "installer\voxel.iss"
    $setupBase = "Voxel-$Version-win64-setup"
    & $iscc `
        "/DAppVersion=$Version" `
        "/DStagingDir=$stageDir" `
        "/DOutputDir=$distDir" `
        "/DOutputBaseFilename=$setupBase" `
        $issPath
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

    $setupPath = Join-Path $distDir "$setupBase.exe"
    $setupSizeMB = [Math]::Round((Get-Item $setupPath).Length / 1MB, 2)
    "created $setupPath ($setupSizeMB MB)"
}
