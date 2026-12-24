# Getting Blood running on this Windows machine

Research notes and the exact bootstrap procedure for **Blood v0.0.19** on this laptop (Windows 11, Ryzen 9 5900HS,
RTX 3060 Laptop + Radeon iGPU, VS 2022 Build Tools, Windows SDK 10.0.26100, WSL2 Ubuntu 24.04, no LLVM).

> **Status: executed and verified on 2026-12-23.** Blood 0.0.19 is installed on this machine at
> `%LOCALAPPDATA%\Programs\Blood` (`blood 0.0.19 (#37857609, store vintage #c0ae8ad1)`), `blood new hello`
> tests/builds/runs, and a `pkg/ui` Win32 + Direct3D 12 counter app compiles, links and opens its window. See
> [Verified run log](#verified-run-log-2026-12-23) at the end for exact versions, timings and deviations from this
> guide. The guide text below is kept as the reference procedure.

> **Upgraded to v0.0.22 on 2026-12-24.** Release `v0.0.22` ships a Windows x86-64 archive
> (`blood-0.0.22-windows-x86_64.zip`, SHA-256 `52292dd17861f8f33edab7b8f395e52487d184c5da01c6e2392d2cb2132cfbff`,
> verified), so the WSL bootstrap below is no longer needed for upgrades. Steps used:
> 1. Download the archive + `UPGRADE.md` + `api-diff.txt` from the GitHub release into `.toolchain/blood-0.0.22/`
>    and verify their SHA-256 hashes against the release notes.
> 2. Replace `%LOCALAPPDATA%\Programs\Blood` with the extracted package **cleanly** (the 0.0.19 install is backed
>    up at `.toolchain/blood-0.0.19-install-backup/`). The 0.0.22 package ships `share/blood/std-store` (K2
>    sysroot) and no `std-store.current`; merging over the old install leaves `std-store-0.0.19-*` +
>    `std-store.current` behind and `blood load` fails with "K2 sysroot manifest does not authenticate".
> 3. Bump `workspace.blood` `toolchain` to `"0.0.22"` and run `blood pkg update` (re-pins the locked first-party
>    deps `abi`, `image`, `zip` from `refs/tags/v0.0.19` → `refs/tags/v0.0.22` in `package.lock`).
> 4. `blood load .` rebuilds the local store (store vintage `#97d9c993`, cache format 34). If anything looks off
>    after the bump (stale cache from the previous compiler), delete `.blood/` and re-run `blood load .` — the
>    local store is rebuilt from scratch in ~10 s.
>
> No source changes were needed: with 0.0.22 the workspace is `check` ok, scoped `lint` 0, **236 tests green**,
> `blood build app.main` ok, and raster / DXR path-traced / legacy-world stills and the debug-layer run all pass.
> 0.0.22 breaking changes reviewed against this codebase: cross-package `priv` field reads (`sealed_field_read`) —
> none in our packages; `std.dbg_site`/`expect_at`, `std.sys.Stat.nlink`, `HpackError`, `pkg/tls`/`quic`,
> `Mutex.with_try`, `std.meta` removals — not used; `pkg/regex.PatternInfo` — not used directly (only via
> `pkg/zip`/`image`/`abi`, which are updated by the lockfile bump). Rollback: restore the backup dir and revert the
> `workspace.blood`/`package.lock` pin.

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

---

## Verified run log (2026-12-23)

Everything was run on this machine. Deviations from the guide above are noted inline.

| Step | What actually happened | Time |
|---|---|---|
| WSL memory | Existing `.wslconfig` had `memory=6GB, processors=4`. `blood load .` on the checkout was OOM-killed with that limit. Raised to `memory=10GB, swap=10GB, processors=12`. | — |
| WSL Blood | `install.sh` installed `blood 0.0.19 (#5e13f0cd, store vintage #c0ae8ad1)` to `/home/abraham/.blood`. | ~1 min |
| WSL checkout | `git clone -c core.autocrlf=false -c core.eol=lf -c core.symlinks=false` → `/home/abraham/blood-src`, checked out tag `v0.0.19` (`2d107f13`). | ~30 s |
| `blood load .` (WSL) | Succeeded (`ok: load`), peaked at ~9.6 GB RSS and used ~4.8 GB swap. This is why 6 GB was not enough. | ~10 min |
| WSL C toolchain | `blood build … --emit-ir` needs a C compiler even for IR emit. Installed `clang` + `lld` in WSL as root (`wsl -u root apt-get install -y clang lld`) → Ubuntu Clang 18.1.3. | ~1 min |
| Emit Windows IR | `blood build blood.drive.main --emit-ir --target x86_64-pc-windows-msvc -o ir-win` → `emit-ir: 279 shards -> ir-win`, ~912 MB (279 `.ll` + `MANIFEST.txt` + `bootstrap.ps1`). Copied to `.toolchain\ir-win`. | ~3 min |
| Windows LLVM | `clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.xz` (859 MB) extracted to `.toolchain\llvm` (clang 23.1.7, `lld-link.exe`, `LLVM-C.dll`). The smaller `.tar.zst` failed in Windows `bsdtar` ("Frame requires too much memory for decoding"), so use the `.tar.xz`. | ~5 min |
| Windows checkout | `git clone` (LF flags) → `.toolchain\blood-src`, tag `v0.0.19`. | ~30 s |
| `bootstrap.ps1` | Ran from a VS 2022 Build Tools x64 environment (`VsDevCmd.bat -arch=x64 -host_arch=x64`), `CC=<toolchain>\llvm\bin\clang.exe`, LLVM `bin` on `PATH`. Linked `blood0.exe` (42.5 MB) from 279 objects. | 577 s |
| `blood0 load .` | `ok: load`. | 557 s |
| `blood0 build blood.drive.main -o blood.exe` | `ok: built blood.drive.main -> blood.exe` → `blood 0.0.19 (#37857609, store vintage #c0ae8ad1)`. | 614 s |
| `blood.exe build --std-store .\std-store` | `std-store: 363 source files sealed in a K2 sysroot`. | 20 s |
| `blood.exe build bdev.main -o bdev.exe` | `ok: built bdev.main -> bdev.exe`. | 116 s |
| Package + install | `package-windows.ps1` → `blood-0.0.19-windows-x86_64.zip` (111 MB, SHA-256 verified by `install.ps1`), installed per-user to `%LOCALAPPDATA%\Programs\Blood`; doctor check all `[ok]` (clang, lld-link, LLVM-C.dll, Windows SDK 10.0.26100, MSVC 14.44). User `PATH` updated by the installer. | ~1 min |
| Hello smoke test | `blood new hello` → `blood test` (1 passed), `blood build hello.main -o hello.exe` → prints `hello from hello`. | seconds |
| D3D12 smoke test | `ui_hello` counter app with `Dep { name: "ui", source: .Blood, allow_ffi: true, allow_callbacks: ["blood_ui_live_relayout_cb"] }`: `blood pkg lock`, `blood build ui_hello.main -o ui_hello.exe` → 1.1 MB exe in 13 s (compiled all 12 `pkg/ui/win` C sources with Clang 23.1.7 and linked d3d12/dxgi/dwrite/dcomp/…); launching it opened a live window titled "Counter". | 13 s build |

**Session helper:** `.toolchain\env.ps1` (git-ignored) dot-sources the VS x64 environment, prepends the local LLVM
and the installed Blood to `PATH`, sets `BLOOD_CC`, and clears `BLOOD_STD_STORE`. Dot-source it in every PowerShell
session that builds native code: `. .\.toolchain\env.ps1`. Plain `blood test`/`blood run` of pure-Blood packages
work with only `%LOCALAPPDATA%\Programs\Blood\bin` and `.toolchain\llvm\bin` on `PATH`.

**Notes for later upgrades:** `blood update` does not exist on Windows — rerun the installer (or this bootstrap) when
upgrading. The compiler pin in `workspace.blood` is `0.0.19`, matching the installed build.
