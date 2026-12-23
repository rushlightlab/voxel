# Getting Blood running on this Windows machine

Research notes and the exact bootstrap procedure for **Blood v0.0.19** on this laptop (Windows 11, Ryzen 9 5900HS,
RTX 3060 Laptop + Radeon iGPU, VS 2022 Build Tools, Windows SDK 10.0.26100, WSL2 Ubuntu 24.04, no LLVM).

> Status: this procedure was compiled from Blood's `docs/windows-bootstrap.md`, `tools/install/install.ps1`,
> `pkg/ui/package.blood` and the release assets on 2026-12-22. The commands below have **not been executed yet** —
> that is the first task of milestone M0. Where a step is an assumption rather than something confirmed in the
> docs, it is marked with **(verify)**.

---

## 1. Why a bootstrap is needed

- Blood's latest release (`v0.0.19`, 2026-12-22) ships archives for `linux-x86_64`, `linux-arm64` and `macos-arm64`
  only. There is **no `blood-<ver>-windows-x86_64.zip`** yet, so the Windows installer (`install.ps1 -Version latest`)
  cannot download anything.
- Per Blood's `docs/windows-bootstrap.md`, Windows x86-64 is **experimental**. CI built the compiler, installed the
  packaged archive and built/tested/ran a new program on Windows on 2026-12-22; desktop apps with `pkg/ui` passed on
  an earlier compiler and were not re-run after a recent store rewrite.
- The supported way to get a Windows compiler today is to build it from source. The very first compiler has to be
  produced by a machine that already runs Blood: a Linux/macOS/WSL2 machine writes LLVM IR for the Windows target,
  then Windows uses that IR (`bootstrap.ps1` → `blood0.exe`) together with Clang + `lld-link` + MSVC to build the
  real `blood.exe`, `bdev.exe` and the standard-library store.

## 2. What the machine already has

| Requirement | Status here |
|---|---|
| 64-bit Windows 10/11, AVX2 CPU | ✅ Windows 11 26300, Ryzen 9 5900HS (Zen 3) |
| Visual Studio Build Tools with C++ desktop workload + Windows SDK | ✅ VS 2022 Build Tools (`VC.Tools.x86.x64` present), VS 2019 Community, Windows SDK 10.0.26100.0 (with `dxc.exe` x64) |
| PowerShell 7 (`pwsh`) | ✅ `C:\Program Files\PowerShell\7\pwsh.exe` |
| Git | ✅ 2.55 |
| WSL2 with a Linux distro | ✅ Ubuntu 24.04.3 LTS (glibc 2.39, x86_64, internet OK, ~941 GB free). No clang inside WSL (not needed to *run* the prebuilt Blood binary or to emit IR — **(verify)**) |
| LLVM: `clang.exe` 16+, `lld-link.exe`, ideally `LLVM-C.dll` 18+ | ❌ **missing** — install in step 4 |
| Blood | ❌ **missing** — built in steps 3–6 |

Disk: 282 GB free on `C:`. Estimated footprint: LLVM ~2–3 GB, two Blood checkouts + IR ~0.5 GB, builds/std-store ~1–2 GB.

## 3. Phase A — emit the compiler IR in WSL2 Ubuntu

Run inside WSL (`wsl -d Ubuntu`). The WSL filesystem is faster than `/mnt/c`, so keep the checkout in `~`.

```bash
# 1. Install the prebuilt Linux Blood (runs on this CPU, glibc 2.39)
curl -fsSLO https://raw.githubusercontent.com/anomalyco/blood/HEAD/tools/install/install.sh
less install.sh            # inspect before running (it SHA-256-verifies the archive)
sh install.sh
export PATH="$HOME/.blood/bin:$PATH"
blood --version            # expect 0.0.19

# 2. Clone the compiler source (LF endings, no symlinks — required)
git clone -c core.autocrlf=false -c core.eol=lf -c core.symlinks=false \
    https://github.com/anomalyco/blood.git ~/blood-src
cd ~/blood-src

# 3. Write the Windows compiler IR (no Windows toolchain needed for this step)
blood load .
blood build blood.drive.main --emit-ir --target x86_64-pc-windows-msvc -o ir-win
```

Copy the produced `ir-win` directory (it contains `bootstrap.ps1` and the IR) to Windows, e.g. into the repo's
git-ignored `.toolchain/` folder:

```bash
mkdir -p /mnt/c/Users/Abraham/Documents/Projects/voxel/.toolchain
cp -r ir-win /mnt/c/Users/Abraham/Documents/Projects/voxel/.toolchain/
```

**(verify)** If `blood build … --emit-ir` complains about a missing C compiler in WSL, install one:
`sudo apt-get update && sudo apt-get install -y clang lld` (Ubuntu 24.04 ships Clang 18, which is above the 16+
floor).

## 4. Phase B — install LLVM on Windows

Nothing on the machine currently provides `clang.exe` or `lld-link.exe`. Either route works; the portable ZIP keeps
everything inside the repo's `.toolchain/` and needs no admin rights:

**Option 1 — portable LLVM (recommended, self-contained)**

1. Download a Windows LLVM release from <https://github.com/llvm/llvm-project/releases> — either
   `clang+llvm-<ver>-x86_64-pc-windows-msvc.tar.xz` (portable) or `LLVM-<ver>-win64.exe` (installer).
2. Extract the portable archive to `C:\Users\Abraham\Documents\Projects\voxel\.toolchain\llvm\` (git-ignored).
3. For any PowerShell session that builds Blood:
   ```powershell
   $env:PATH = "C:\Users\Abraham\Documents\Projects\voxel\.toolchain\llvm\bin;$env:PATH"
   clang --version; lld-link --version
   ```
   `LLVM-C.dll` 18+ lives in that `bin` folder too, which lets Blood generate code in-process.

**Option 2 — winget**

```powershell
winget install --id LLVM.LLVM -e
# open a new terminal, then: clang --version; lld-link.exe --version
```

If Blood cannot find Clang, set `$env:BLOOD_CC` to the full path of `clang.exe` (and `$env:CC` for `bootstrap.ps1`).

## 5. Phase B — build the Windows compiler

Get a Windows-side checkout of the same commit (LF endings; the `.toolchain/` paths are git-ignored):

```powershell
cd C:\Users\Abraham\Documents\Projects\voxel
git clone -c core.autocrlf=false -c core.eol=lf -c core.symlinks=false `
    https://github.com/anomalyco/blood.git .toolchain\blood-src
```

Open **Developer PowerShell for VS 2022** (so MSVC `link.exe`/`lib.exe` and the Windows SDK are on `PATH`; plain
PowerShell may work if `bootstrap.ps1` locates VS itself — **(verify)**). With LLVM on `PATH`:

```powershell
# 1. Build the seed compiler from the IR produced in WSL
powershell -File .toolchain\ir-win\bootstrap.ps1
$seed = (Resolve-Path .toolchain\ir-win\blood0.exe).Path

# 2. With the seed, build the real compiler + std-store + bdev
cd .toolchain\blood-src
& $seed load .
& $seed build blood.drive.main -o .\blood.exe
.\blood.exe build --std-store .\std-store
$env:BLOOD_STD_STORE = (Resolve-Path .\std-store).Path
.\blood.exe build bdev.main -o .\bdev.exe
$env:PATH = (Get-Location).Path + ';' + $env:PATH
.\blood.exe --version
```

Optional self-check (three bootstrap stages; the last two must match):

```powershell
.\bdev.exe bootstrap --seed .\blood.exe --out-dir .\target\bootstrap
```

## 6. Phase B — package and install (per-user, no admin)

From the Windows checkout (with `pwsh` 7 and the env above):

```powershell
$version = ((& .\blood.exe --version) -split '\s+')[1]
pwsh -File tools/install/package-windows.ps1 -Version $version -BloodExe .\blood.exe `
    -BdevExe .\bdev.exe -StdStoreDir .\std-store -OutDir .\dist
pwsh -File tools/install/install.ps1 -ArchivePath "dist\blood-$version-windows-x86_64.zip" `
    -ChecksumsPath dist\SHA256SUMS.txt
Remove-Item Env:BLOOD_STD_STORE   # the installed compiler uses its own bundled std-store
```

What `install.ps1` does (from its header): verifies SHA-256 before extracting, installs into
`%LOCALAPPDATA%\Programs\Blood` (override with `-InstallRoot`, skip PATH edits with `-NoPathUpdate`), smoke-runs
`blood.exe --version`, and adds `%LOCALAPPDATA%\Programs\Blood\bin` to the user `PATH` via the registry. Open a
**new terminal** afterwards so `PATH` is picked up.

## 7. Phase C — verify

```powershell
blood --version
blood new hello
cd hello
blood test
blood build hello.main -o hello.exe
.\hello.exe
```

Then confirm the D3D12 path our renderer depends on (Win32 + D3D12 + DirectWrite compiled by Blood's build):

- Create a throwaway project with the `ui` dependency exactly as in `pkg/ui/README.md`:
  `Dep { name: "ui", source: .Blood, allow_ffi: true, allow_callbacks: ["blood_ui_live_relayout_cb"] }`, paste the
  counter example, `blood run`. **(verify)** — this is the most experimental surface (per the Windows guide it has
  not been re-run since the std-store rewrite), so it is a crucial smoke test before M0 builds on the same pattern.
- Record compiler version, Clang version and results here when M0 runs.

## 8. Notes and gotchas

- **Line endings matter.** The bootstrap requires a checkout with LF endings and no symlinks; always clone Blood
  with `-c core.autocrlf=false -c core.eol=lf -c core.symlinks=false`.
- **No `blood update` on Windows** — to upgrade, rerun the installer (or repeat this bootstrap).
- **If an official Windows ZIP appears** in a future release, skip phases A–B:
  `pwsh -File tools/install/install.ps1 -Version latest` (from `tools/install/install.ps1` in the Blood repo) does
  the verified download + install.
- **Unset `BLOOD_STD_STORE`** after installing so `blood` uses the std-store it was installed with.
- **Toolchain pin:** our `workspace.blood` will pin `toolchain: "0.0.19"` so everyone builds with the version that
  was validated. Blood's docs note a project pin lets `blood` download that version automatically on macOS/Linux;
  on Windows the installed compiler must match.
- **Repo policy:** `.toolchain/`, `blood-src/`, `ir-win/`, `dist/`, `std-store/` are git-ignored; nothing from the
  bootstrap is committed.
- **Time:** roughly 10–15 min of downloads/build steps on this machine; expect Windows Defender to slow the first
  Clang/LNK-heavy build.
