# Compiles gpu/shaders/first_light.hlsl to signed Shader Model 6.0 DXIL with dxc and writes
# gpu/native/first_light_dxil.inc (checked in; vx_gpu.c embeds it, so runtime compiles 0 shaders).
#
# Usage (from anywhere):
#   pwsh -File gpu/shaders/build.ps1
# Set DXC to override the compiler path; otherwise the script checks PATH and the Windows SDK
# (10.0.26100.0 and nearby versions).
$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$gpuDir = Split-Path -Parent $here
$nativeDir = Join-Path $gpuDir 'native'
$src = Join-Path $here 'first_light.hlsl'
$outInc = Join-Path $nativeDir 'first_light_dxil.inc'

if (-not (Test-Path -LiteralPath $src)) {
    throw "shader source not found: $src"
}
if (-not (Test-Path -LiteralPath $nativeDir)) {
    New-Item -ItemType Directory -Path $nativeDir | Out-Null
}

$dxc = $env:DXC
if (-not $dxc) {
    $cmd = Get-Command dxc.exe -ErrorAction SilentlyContinue
    if ($cmd) { $dxc = $cmd.Source }
}
if (-not $dxc) {
    $roots = @(
        'C:\Program Files (x86)\Windows Kits\10\bin',
        'C:\Program Files\Windows Kits\10\bin'
    )
    foreach ($root in $roots) {
        if ($dxc) { break }
        if (-not (Test-Path -LiteralPath $root)) { continue }
        $versions = Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending
        foreach ($v in $versions) {
            $cand = Join-Path (Join-Path $v.FullName 'x64') 'dxc.exe'
            if (Test-Path -LiteralPath $cand) { $dxc = $cand; break }
        }
    }
}
if (-not $dxc -or -not (Test-Path -LiteralPath $dxc)) {
    throw 'dxc.exe not found; set DXC=C:\path\to\dxc.exe'
}

$tmp = Join-Path ([IO.Path]::GetTempPath()) ("voxel-dxil-" + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tmp | Out-Null

function Format-CSharpByteArray {
    param([string]$Entry, [byte[]]$Bytes)
    $sb = [System.Text.StringBuilder]::new()
    [void]$sb.AppendLine("static const uint8_t vx_dxil_$Entry[] = {")
    for ($i = 0; $i -lt $Bytes.Length; $i++) {
        if (($i % 16) -eq 0) { [void]$sb.Append('    ') }
        [void]$sb.Append(('0x{0:X2}' -f $Bytes[$i]))
        if (($i + 1) -lt $Bytes.Length) {
            if (($i % 16) -eq 15) { [void]$sb.AppendLine(',') } else { [void]$sb.Append(', ') }
        } else {
            [void]$sb.AppendLine()
        }
    }
    [void]$sb.AppendLine('};')
    [void]$sb.AppendLine()
    return $sb.ToString()
}

$specs = @(
    @{ Entry = 'first_light_vs'; Profile = 'vs_6_0' },
    @{ Entry = 'first_light_ps'; Profile = 'ps_6_0' }
)

$body = [System.Text.StringBuilder]::new()
foreach ($spec in $specs) {
    $entry = $spec.Entry
    $profile = $spec.Profile
    $dxil = Join-Path $tmp "$entry.dxil"
    & $dxc -T $profile -E $entry -O3 -WX -Qstrip_debug -Qstrip_reflect -Fo $dxil $src
    if ($LASTEXITCODE -ne 0) { throw "dxc failed for $entry ($profile), exit $LASTEXITCODE" }
    $bytes = [IO.File]::ReadAllBytes($dxil)
    if ($bytes.Length -lt 28 -or $bytes[0] -ne 0x44 -or $bytes[1] -ne 0x58 -or $bytes[2] -ne 0x42 -or $bytes[3] -ne 0x43) {
        throw "$entry.dxil is not a DXBC/DXIL container"
    }
    [void]$body.Append((Format-CSharpByteArray -Entry $entry -Bytes $bytes))
}

$srcHash = (Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash.ToLowerInvariant()
$bodyText = $body.ToString().Replace("`r`n", "`n")
$header = @(
    '// Offline-compiled signed DXIL (Shader Model 6.0) bytecode for gpu/shaders/first_light.hlsl.'
    '// Regenerate with: pwsh -File gpu/shaders/build.ps1 (dxc -T vs_6_0 / ps_6_0 -O3 -WX -Qstrip_debug -Qstrip_reflect).'
    "// Source SHA-256: $srcHash"
    '// Runtime startup compiles 0 shaders and loads 0 external shader-compiler DLLs.'
    '#pragma once'
    '#include <stdint.h>'
    ''
) -join "`n"
$final = ($header + "`n" + $bodyText).Replace("`r`n", "`n")
[IO.File]::WriteAllText($outInc, $final, [System.Text.UTF8Encoding]::new($false))
Remove-Item -LiteralPath $tmp -Recurse -Force
Write-Output "wrote $outInc"
