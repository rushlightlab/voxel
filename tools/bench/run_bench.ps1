param(
    [string]$Tag = "before",
    [string]$Exe = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) "target\voxel.exe"),
    [string]$Bedscan = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) "target\bedscan.exe"),
    [string]$OutDir = (Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) "target\bench")
)
$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$tagDir = Join-Path $OutDir $Tag
New-Item -ItemType Directory -Force -Path $tagDir | Out-Null

$javaWorld = "C:\Users\Abraham\Downloads\CardyCraft_Winter_Wonderland"
$cheeseWorld = "C:\Users\Abraham\Downloads\bedrock\The-Great-Cheese-II.mcworld"
$squidWorld = "C:\Users\Abraham\Downloads\bedrock\Squid-Game-v16.2.mcworld"
$zeldaWorld = "C:\Users\Abraham\Downloads\bedrock\the-legend-of-zelda-ocarina-of-craft-v1.20.mcworld"

$env:VX_LOG = "1"
$results = [ordered]@{
    tag = $Tag
    timestamp = (Get-Date).ToString("o")
    exe_bytes = (Get-Item $Exe).Length
}

function Run-Measured {
    param([string]$Name, [string]$FilePath, [string[]]$ArgList)
    $log = Join-Path $tagDir "$Name.log"
    $err = Join-Path $tagDir "$Name.err"
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $p = Start-Process -FilePath $FilePath -ArgumentList $ArgList -NoNewWindow -PassThru -RedirectStandardOutput $log -RedirectStandardError $err
    $peakWs = 0L
    while (-not $p.HasExited) {
        try {
            $p.Refresh()
            if ($p.PeakWorkingSet64 -gt $peakWs) { $peakWs = $p.PeakWorkingSet64 }
        } catch {}
        if ($sw.Elapsed.TotalSeconds -gt 60) {
            try { $p.Kill() } catch {}
            throw "Timeout on $Name"
        }
        Start-Sleep -Milliseconds 15
    }
    try {
        $p.Refresh()
        if ($p.PeakWorkingSet64 -gt $peakWs) { $peakWs = $p.PeakWorkingSet64 }
    } catch {}
    $sw.Stop()
    $outTxt = (Get-Content $log -Raw -ErrorAction SilentlyContinue) + "`n" + (Get-Content $err -Raw -ErrorAction SilentlyContinue)
    $rec = [ordered]@{
        exit_code = $p.ExitCode
        wall_ms = [math]::Round($sw.Elapsed.TotalMilliseconds, 1)
        peak_ws_mb = [math]::Round($peakWs / 1MB, 1)
    }
    foreach ($line in ($outTxt -split "`r?`n")) {
        if ($line -match '^load:\s+(.+)$') { $rec.load_line = $Matches[1].Trim() }
        if ($line -match '^region:\s+(.+)$') { $rec.region_line = $Matches[1].Trim() }
        if ($line -match '^geometry:\s+(.+)$') { $rec.geometry = $Matches[1].Trim() }
        if ($line -match '^bedrock index:\s+(.+)$') { $rec.bedrock_index = $Matches[1].Trim() }
        if ($line -match '^\[voxel-gpu\]\s+pt:\s+geometry cache built:\s+(.+)$') { $rec.pt_cache = $Matches[1].Trim() }
        if ($line -match '^\[voxel-gpu\]\s+still:\s+(.+)$') { $rec.gpu_still = $Matches[1].Trim() }
        if ($line -match '^still saved:.*\((.+)\)$') { $rec.still_saved = $Matches[1].Trim() }
        if ($line -match '^summary:\s+(.+)$') { $rec.summary = $Matches[1].Trim() }
        if ($line -match '^timing:\s+(.+)$') { $rec.bedscan_timing = $Matches[1].Trim() }
    }
    return $rec
}

# 1. Java radius 4 still (1280x720) - warm OS cache first with 1 run, then measure 2nd
$null = Run-Measured "java_r4_warmup" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--size", "1280x720", "--render", (Join-Path $tagDir "java_r4_warm.png"))
$results.java_r4_still = Run-Measured "java_r4_still" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--size", "1280x720", "--render", (Join-Path $tagDir "java_r4.png"))

# 2. Java radius 6 still (1920x1080)
$results.java_r6_1080p = Run-Measured "java_r6_1080p" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "6", "--size", "1920x1080", "--render", (Join-Path $tagDir "java_r6_1080p.png"))

# 3. Java interactive 60-frame loop (tearing, Studio mode to stress UI + draw loop)
$results.java_60frames_studio = Run-Measured "java_60frames_studio" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--studio", "--tearing", "--frames", "60")

# 4. Java DXR Path-Traced still (1280x720, 32 spp + denoise)
$results.java_dxr_pt32 = Run-Measured "java_dxr_pt32" $Exe @("--world", $javaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--renderer", "pathtrace", "--pt-samples", "32", "--pt-denoise", "on", "--size", "1280x720", "--render", (Join-Path $tagDir "java_pt32.png"))

# 5. Bedrock Cheese radius 4 still (1280x720)
$results.bedrock_cheese_r4 = Run-Measured "bedrock_cheese_r4" $Exe @("--world", $cheeseWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "4", "--size", "1280x720", "--render", (Join-Path $tagDir "bedrock_cheese.png"))

# 6. Bedrock Zelda radius 5 still (1280x720) - large 66 MB DB stress test
$results.bedrock_zelda_r5 = Run-Measured "bedrock_zelda_r5" $Exe @("--world", $zeldaWorld, "--no-settings", "--headless", "--clock", "2.0", "--radius", "5", "--size", "1280x720", "--render", (Join-Path $tagDir "bedrock_zelda.png"))

# 7. bedscan on Cheese & Squid-Game (if bedscan exists)
if (Test-Path $Bedscan) {
    $results.bedscan_cheese = Run-Measured "bedscan_cheese" $Bedscan @($cheeseWorld)
    $results.bedscan_squid = Run-Measured "bedscan_squid" $Bedscan @($squidWorld)
}

$jsonPath = Join-Path $tagDir "summary.json"
$results | ConvertTo-Json -Depth 5 | Set-Content -Path $jsonPath -Encoding UTF8
Write-Output "Saved benchmark summary to $jsonPath"
$results | ConvertTo-Json -Depth 5

