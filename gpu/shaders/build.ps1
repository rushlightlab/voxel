# Compiles the Voxel shaders (first_light.hlsl -> native/first_light_dxil.inc, world.hlsl ->
# native/world_dxil.inc, sky.hlsl -> native/sky_dxil.inc, shadow.hlsl ->
# native/shadow_dxil.inc, ui2d.hlsl -> native/ui2d_dxil.inc, ui_image.hlsl ->
# native/ui_image_dxil.inc, water.hlsl ->
# native/water_dxil.inc, fx.hlsl -> native/fx_dxil.inc, post.hlsl -> native/post_dxil.inc) to
# signed Shader Model 6.0 DXIL
# with dxc. The generated .inc files
# are checked in and embedded by vx_gpu.c, so runtime compiles 0 shaders.
#
# Usage (from anywhere):
#   pwsh -File gpu/shaders/build.ps1
# Set DXC to override the compiler path; otherwise the script checks PATH and the Windows SDK
# (10.0.26100.0 and nearby versions).
$ErrorActionPreference = 'Stop'

$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$gpuDir = Split-Path -Parent $here
$nativeDir = Join-Path $gpuDir 'native'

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

# Each shader source produces one .inc with its VS/PS (or entry) byte arrays.
$targets = @(
    @{
        Src = 'first_light.hlsl'; Inc = 'first_light_dxil.inc'
        Specs = @(
            @{ Entry = 'first_light_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'first_light_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'world.hlsl'; Inc = 'world_dxil.inc'
        Specs = @(
            @{ Entry = 'world_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'world_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'sky.hlsl'; Inc = 'sky_dxil.inc'
        Specs = @(
            @{ Entry = 'sky_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'sky_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'shadow.hlsl'; Inc = 'shadow_dxil.inc'
        Specs = @(
            @{ Entry = 'shadow_vs'; Profile = 'vs_6_0' }
        )
    },
    @{
        Src = 'ui2d.hlsl'; Inc = 'ui2d_dxil.inc'
        Specs = @(
            @{ Entry = 'ui2d_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'ui2d_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'ui_image.hlsl'; Inc = 'ui_image_dxil.inc'
        Specs = @(
            @{ Entry = 'ui_image_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'ui_image_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'water.hlsl'; Inc = 'water_dxil.inc'
        Specs = @(
            @{ Entry = 'water_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'water_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'fx.hlsl'; Inc = 'fx_dxil.inc'
        Specs = @(
            @{ Entry = 'fx_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'fx_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'post.hlsl'; Inc = 'post_dxil.inc'
        Specs = @(
            @{ Entry = 'post_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'custom_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'bright_ps'; Profile = 'ps_6_0' },
            @{ Entry = 'down_ps'; Profile = 'ps_6_0' },
            @{ Entry = 'blur_ps'; Profile = 'ps_6_0' },
            @{ Entry = 'godray_ps'; Profile = 'ps_6_0' },
            @{ Entry = 'composite_ps'; Profile = 'ps_6_0' },
            @{ Entry = 'fxaa_ps'; Profile = 'ps_6_0' },
            @{ Entry = 'style_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'pathtrace_resolve.hlsl'; Inc = 'pathtrace_resolve_dxil.inc'
        Specs = @(
            @{ Entry = 'resolve_vs'; Profile = 'vs_6_0' },
            @{ Entry = 'resolve_ps'; Profile = 'ps_6_0' }
        )
    },
    @{
        Src = 'pt_denoise.hlsl'; Inc = 'pt_denoise_dxil.inc'
        Specs = @(
            @{ Entry = 'pt_denoise_cs'; Profile = 'cs_6_0' }
        )
    },
    @{
        Src = 'pathtrace.hlsl'; Inc = 'pathtrace_dxil.inc'
        Lib = $true
        Specs = @(
            @{ Entry = 'pathtrace_lib'; Profile = 'lib_6_3' }
        )
    }
)

foreach ($target in $targets) {
    $src = Join-Path $here $target.Src
    $outInc = Join-Path $nativeDir $target.Inc
    if (-not (Test-Path -LiteralPath $src)) {
        throw "shader source not found: $src"
    }
    $body = [System.Text.StringBuilder]::new()
    foreach ($spec in $target.Specs) {
        $entry = $spec.Entry
        $profile = $spec.Profile
        $dxil = Join-Path $tmp "$entry.dxil"
        if ($target.Lib) {
            # Raytracing library: all exports (RayGen/Miss/ClosestHit/AnyHit) compiled in one blob.
            & $dxc -T $profile -O3 -WX -Qstrip_debug -Qstrip_reflect -I $here -Fo $dxil $src
        } else {
            & $dxc -T $profile -E $entry -O3 -WX -Qstrip_debug -Qstrip_reflect -I $here -Fo $dxil $src
        }
        if ($LASTEXITCODE -ne 0) { throw "dxc failed for $entry ($profile), exit $LASTEXITCODE" }
        $bytes = [IO.File]::ReadAllBytes($dxil)
        if ($bytes.Length -lt 28 -or $bytes[0] -ne 0x44 -or $bytes[1] -ne 0x58 -or $bytes[2] -ne 0x42 -or $bytes[3] -ne 0x43) {
            throw "$entry.dxil is not a DXBC/DXIL container"
        }
        [void]$body.Append((Format-CSharpByteArray -Entry $entry -Bytes $bytes))
    }
    $srcHash = (Get-FileHash -LiteralPath $src -Algorithm SHA256).Hash.ToLowerInvariant()
    $incFiles = Get-ChildItem -LiteralPath $here -Filter '*.hlsli' -File -ErrorAction SilentlyContinue | Sort-Object Name
    $incHash = ''
    if ($incFiles) {
        $incLines = foreach ($inc in $incFiles) {
            "$($inc.Name) $((Get-FileHash -LiteralPath $inc.FullName -Algorithm SHA256).Hash.ToLowerInvariant())"
        }
        $incHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData(
            [Text.Encoding]::UTF8.GetBytes(($incLines -join "`n")))).ToLowerInvariant()
    }
    $bodyText = $body.ToString().Replace("`r`n", "`n")
    $profiles = ($target.Specs | ForEach-Object { $_.Profile }) -join ' / '
    $header = @(
        "// Offline-compiled signed DXIL bytecode for gpu/shaders/$($target.Src)."
        "// Regenerate with: pwsh -File gpu/shaders/build.ps1 (dxc -T $profiles -O3 -WX -Qstrip_debug -Qstrip_reflect)."
        "// Source SHA-256: $srcHash"
        "// Shared .hlsli SHA-256: $incHash"
        '// Runtime startup compiles 0 shaders and loads 0 external shader-compiler DLLs.'
        '#pragma once'
        '#include <stdint.h>'
        ''
    ) -join "`n"
    $final = ($header + "`n" + $bodyText).Replace("`r`n", "`n")
    [IO.File]::WriteAllText($outInc, $final, [System.Text.UTF8Encoding]::new($false))
    Write-Output "wrote $outInc"
}

Remove-Item -LiteralPath $tmp -Recurse -Force
