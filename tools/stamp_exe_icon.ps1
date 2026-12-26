# Stamps design/icon/voxel.ico into a built voxel.exe's Win32 RT_ICON / RT_GROUP_ICON resources
# so Windows Explorer, taskbar and title bar all show the Voxel app icon.
# Blood's Ffi linker does not accept .res inputs, so the C shim sets the window HICON at runtime
# from the compiled-in ICO; this optional post-build step adds the static PE file icon too.
param([string]$Exe = "")
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if ($Exe -eq "") { $Exe = Join-Path $root "target\voxel.exe" }
$Exe = (Resolve-Path $Exe).Path
$icoPath = Join-Path $root "design\icon\voxel.ico"

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class VxRes {
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    public static extern IntPtr BeginUpdateResource(string pFileName, bool bDeleteExistingResources);
    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern bool UpdateResource(IntPtr hUpdate, IntPtr lpType, IntPtr lpName,
        ushort wLanguage, byte[] lpData, uint cbData);
    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern bool EndUpdateResource(IntPtr hUpdate, bool fDiscard);
}
'@ -ErrorAction SilentlyContinue

$ico = [System.IO.File]::ReadAllBytes($icoPath)
if ($ico.Length -lt 6 -or $ico[0] -ne 0 -or $ico[1] -ne 0 -or $ico[2] -ne 1 -or $ico[3] -ne 0) {
    throw "not a valid .ico: $icoPath"
}
$count = [int]$ico[4] -bor ([int]$ico[5] -shl 8)
$grp = [System.IO.MemoryStream]::new()
$bw = [System.IO.BinaryWriter]::new($grp)
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$count)

$h = [VxRes]::BeginUpdateResource($Exe, $false)
if ($h -eq [IntPtr]::Zero) { throw "BeginUpdateResource failed: $([System.Runtime.InteropServices.Marshal]::GetLastWin32Error())" }
$ok = $true
for ($i = 0; $i -lt $count; $i++) {
    $o = 6 + $i * 16
    $w = $ico[$o]; $ht = $ico[$o + 1]; $cc = $ico[$o + 2]
    $planes = [int]$ico[$o + 4] -bor ([int]$ico[$o + 5] -shl 8)
    $bits = [int]$ico[$o + 6] -bor ([int]$ico[$o + 7] -shl 8)
    $sz = [int]$ico[$o + 8] -bor ([int]$ico[$o + 9] -shl 8) -bor ([int]$ico[$o + 10] -shl 16) -bor ([int]$ico[$o + 11] -shl 24)
    $off = [int]$ico[$o + 12] -bor ([int]$ico[$o + 13] -shl 8) -bor ([int]$ico[$o + 14] -shl 16) -bor ([int]$ico[$o + 15] -shl 24)
    $payload = [byte[]]::new($sz)
    [Array]::Copy($ico, $off, $payload, 0, $sz)
    $id = [uint16]($i + 1)
    if (-not [VxRes]::UpdateResource($h, [IntPtr]3, [IntPtr]$id, 1033, $payload, [uint32]$sz)) {
        $ok = $false; break
    }
    $bw.Write([byte]$w); $bw.Write([byte]$ht); $bw.Write([byte]$cc); $bw.Write([byte]0)
    $bw.Write([uint16]$planes); $bw.Write([uint16]$bits)
    $bw.Write([uint32]$sz); $bw.Write([uint16]$id)
}
$grpBytes = $grp.ToArray()
$bw.Dispose(); $grp.Dispose()
if ($ok) {
    $ok = [VxRes]::UpdateResource($h, [IntPtr]14, [IntPtr]1, 1033, $grpBytes, [uint32]$grpBytes.Length)
}
$end = [VxRes]::EndUpdateResource($h, -not $ok)
if (-not $ok -or -not $end) { throw "UpdateResource/EndUpdateResource failed: $([System.Runtime.InteropServices.Marshal]::GetLastWin32Error())" }
"stamped $count icon entries into $Exe"

# Switch PE subsystem from Console (3) to Windows GUI (2) so launching voxel.exe from
# Start Menu / Explorer / Desktop does not open a command prompt window behind the app.
$editbin = Get-Command editbin.exe -ErrorAction SilentlyContinue
if ($editbin) {
    & $editbin.Source /NOLOGO /SUBSYSTEM:WINDOWS $Exe
    if ($LASTEXITCODE -ne 0) { throw "editbin /SUBSYSTEM:WINDOWS failed (exit $LASTEXITCODE)" }
    "set PE subsystem to WINDOWS (GUI) via editbin"
} else {
    $pe = [System.IO.File]::ReadAllBytes($Exe)
    $peOff = [BitConverter]::ToInt32($pe, 0x3C)
    $magic = [BitConverter]::ToUInt16($pe, $peOff + 24)
    if ($magic -ne 0x20B) { throw "unexpected PE magic: 0x$($magic.ToString('X'))" }
    # PE32+ OptionalHeader.Subsystem is at offset 68 (0x44) from start of OptionalHeader.
    $pe[$peOff + 24 + 68] = 2
    $pe[$peOff + 24 + 69] = 0
    [System.IO.File]::WriteAllBytes($Exe, $pe)
    "set PE subsystem to WINDOWS (GUI)"
}
