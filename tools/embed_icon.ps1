# Regenerates gpu/native/voxel_icon.inc from design/icon/voxel.ico.
# The compiled-in ICO bytes let the Win32 window set its title-bar/taskbar icon
# without needing a linker resource (Blood's Ffi linker has no resource input).
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$src = Join-Path $root "design\icon\voxel.ico"
$dst = Join-Path $root "gpu\native\voxel_icon.inc"
$bytes = [System.IO.File]::ReadAllBytes($src)
$sb = [System.Text.StringBuilder]::new()
[void]$sb.AppendLine("// Generated from design/icon/voxel.ico by tools/embed_icon.ps1 - do not edit.")
[void]$sb.AppendLine("// PNG-compressed ICO with entries 16, 20, 24, 32, 40, 48, 64, 128 and 256 px.")
[void]$sb.AppendLine("static const unsigned char g_voxel_icon_ico[$($bytes.Length)] = {")
for ($i = 0; $i -lt $bytes.Length; $i += 16) {
    $end = [Math]::Min($i + 15, $bytes.Length - 1)
    $hex = ($bytes[$i..$end] | ForEach-Object { "0x{0:X2}u" -f $_ }) -join ", "
    [void]$sb.AppendLine("    $hex,")
}
[void]$sb.AppendLine("};")
[System.IO.File]::WriteAllText($dst, $sb.ToString(), [System.Text.UTF8Encoding]::new($false))
"wrote $dst ($($bytes.Length) bytes)"
