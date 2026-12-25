param(
    [string]$Tag = "before-opt2",
    [string]$Exe = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) "target\voxel.exe"),
    [string]$OutDir = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) "target\bench")
)
$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$tagDir = Join-Path $OutDir $Tag
New-Item -ItemType Directory -Force -Path $tagDir | Out-Null
$javaWorld = "C:\Users\Abraham\Downloads\CardyCraft_Winter_Wonderland"
$cheeseWorld = "C:\Users\Abraham\Downloads\bedrock\The-Great-Cheese-II.mcworld"
$zeldaWorld = "C:\Users\Abraham\Downloads\bedrock\the-legend-of-zelda-ocarina-of-craft-v1.20.mcworld"
$env:VX_LOG = "1"

function Run-Measured {
    param([string]$Name, [string]$FilePath, [string[]]$ArgList, [int]$TimeoutSec = 90)
    $log = Join-Path $tagDir "$Name.log"
    $err = Join-Path $tagDir "$Name.err"
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $p = Start-Process -FilePath $FilePath -ArgumentList $ArgList -NoNewWindow -PassThru -RedirectStandardOutput $log -RedirectStandardError $err
    $peakWs = 0L; $peakPriv = 0L
    while (-not $p.HasExited) {
        try {
            $p.Refresh()
            if ($p.PeakWorkingSet64 -gt $peakWs) { $peakWs = $p.PeakWorkingSet64 }
            if ($p.PrivateMemorySize64 -gt $peakPriv) { $peakPriv = $p.PrivateMemorySize64 }
        } catch {}
        if ($sw.Elapsed.TotalSeconds -gt $TimeoutSec) {
            try { $p.Kill() } catch {}
            throw "Timeout on $Name"
        }
        Start-Sleep -Milliseconds 15
    }
    try {
        $p.Refresh()
        if ($p.PeakWorkingSet64 -gt $peakWs) { $peakWs = $p.PeakWorkingSet64 }
        if ($p.PrivateMemorySize64 -gt $peakPriv) { $peakPriv = $p.PrivateMemorySize64 }
    } catch {}
    $sw.Stop()
    $outTxt = (Get-Content $log -Raw -ErrorAction SilentlyContinue) + "`n" + (Get-Content $err -Raw -ErrorAction SilentlyContinue)
    $rec = [ordered]@{
        exit_code = $p.ExitCode
        wall_ms = [math]::Round($sw.Elapsed.TotalMilliseconds, 1)
        peak_ws_mb = [math]::Round($peakWs / 1MB, 1)
        peak_priv_mb = [math]::Round($peakPriv / 1MB, 1)
    }
    foreach ($line in ($outTxt -split "`r?`n")) {
        if ($line -match '^load:\s+(.+)$') { $rec.load_line = $Matches[1].Trim() }
        if ($line -match '^region:\s+(.+)$') { $rec.region_line = $Matches[1].Trim() }
        if ($line -match '^geometry:\s+(.+)$') { $rec.geometry = $Matches[1].Trim() }
        if ($line -match '^minimap:\s+(.+)$') { $rec.minimap_line = $Matches[1].Trim() }
        if ($line -match '^still saved:.*\((.+)\)$') { $rec.still_saved = $Matches[1].Trim() }
        if ($line -match '^summary:\s+(.+)$') { $rec.summary = $Matches[1].Trim() }
        if ($line -match '^anim frames saved:.*\((.+)\)$') { $rec.anim_frames = $Matches[1].Trim() }
    }
    return $rec
}

$results = [ordered]@{ tag = $Tag; timestamp = (Get-Date).ToString("o"); exe_bytes = (Get-Item $Exe).Length }

# warm OS cache
$null = Run-Measured "java_r4_warmup" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--size", "1280x720", "--render", (Join-Path $tagDir "java_r4_warm.png"))
$results.java_r4_still = Run-Measured "java_r4_still" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--size", "1280x720", "--render", (Join-Path $tagDir "java_r4.png"))
$results.java_r6_1080p = Run-Measured "java_r6_1080p" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "6", "--size", "1920x1080", "--render", (Join-Path $tagDir "java_r6_1080p.png"))
$results.java_60frames_studio = Run-Measured "java_60frames_studio" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--studio", "--tearing", "--frames", "60")
$results.java_r16_60frames_studio = Run-Measured "java_r16_60frames_studio" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "16", "--studio", "--tearing", "--frames", "60") 120
$results.java_dxr_pt32 = Run-Measured "java_dxr_pt32" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--renderer", "pathtrace", "--pt-samples", "32", "--pt-denoise", "on", "--size", "1280x720", "--render", (Join-Path $tagDir "java_pt32.png")) 120
$results.bedrock_cheese_r4 = Run-Measured "bedrock_cheese_r4" $Exe @("--world", $cheeseWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--size", "1280x720", "--render", (Join-Path $tagDir "bedrock_cheese.png"))
$results.bedrock_zelda_r5 = Run-Measured "bedrock_zelda_r5" $Exe @("--world", $zeldaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "5", "--size", "1280x720", "--render", (Join-Path $tagDir "bedrock_zelda.png")) 120

$jsonPath = Join-Path $tagDir "summary.json"
$results | ConvertTo-Json -Depth 5 | Set-Content -Path $jsonPath -Encoding UTF8
Write-Output "Saved $jsonPath"
$results | ConvertTo-Json -Depth 5
