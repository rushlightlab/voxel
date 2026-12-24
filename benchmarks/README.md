# Benchmarks & optimization results

Before/after measurements for the optimization pass (Slices 1–4): correctness/safety fixes, batched
arena uploads, parallel decoders, asset-bake caching, greedy meshing, DXR path-tracer overhaul and
architecture cleanup.

## Environment & methodology

- **Machine:** Ryzen 9 5900HS, NVIDIA GeForce RTX 3060 Laptop GPU (6 GB), Windows 11, Blood 0.0.22.
- **Build:** `blood build app.main --release --opt 3 --lto thin -o target\voxel.exe`
  (and the same for `bedscan.main`).
- **Script:** [`tools/bench/run_bench.ps1`](../tools/bench/run_bench.ps1) — `pwsh -File tools\bench\run_bench.ps1 -Tag after`,
  writes `<Tag>/summary.json` + logs/PNGs under `target\bench\<tag>\`.
- **Worlds:** Java `CardyCraft_Winter_Wonderland` (1.20.1, 81 chunks at radius 4 / 169 at radius 6),
  Bedrock `The-Great-Cheese-II.mcworld` (radius 4), `the-legend-of-zelda-ocarina-of-craft-v1.20.mcworld`
  (radius 5, 65k-chunk DB).
- Stills run with `--no-settings --headless --clock 2.0`; the Java radius-4 still is warmed once before
  measuring. Wall time covers process start → exit; `region:` lines break down decode / bake / mesh /
  upload phases; peak working set is sampled while the process runs. Numbers are single runs from a
  laptop (shared machine load; expect a few percent run-to-run variance — the ranges cited in each
  slice's commit message show observed spread).
- Raw summaries: [`before-summary.json`](before-summary.json), [`after-summary.json`](after-summary.json).

## Before vs After

| Workload | Metric | Before | After | Change |
|---|---|---:|---:|---:|
| **Java r4 still** (81 chunks, 1280×720) | wall | 1107.9 ms | **980.5 ms** | −11.5% |
| | region load | decode 49 · bake 14 · mesh 27 · upload 179 ms | decode 46 · bake 5 · mesh 35 · upload 62 ms | upload −65% · bake −64% |
| | quads | 607,395 | 495,451 | −18.4% (greedy merge) |
| | peak working set | 395.7 MB | 408.8 MB | +3% |
| **Java r6 still** (169 chunks, 1920×1080) | wall | 1577.8 ms | **1191.1 ms** | **−24.5%** |
| | region load | decode 94 · bake 15 · mesh 45 · upload 359 ms | decode 72 · bake 8 · mesh 73 · upload 108 ms | upload −70% · bake −47% |
| | peak working set | 583.0 MB | 586.0 MB | ~flat |
| **Java live loop** (`--frames 60 --studio --tearing`) | frame rate | 129.2 fps | **184.3 fps** | **+42.6%** |
| | last CPU frame | 0.8782 ms | **0.5436 ms** | −38.1% |
| **DXR path-traced still** (32 spp + denoise, 1280×720) | wall | 1783.7 ms | **1253.4 ms** | −29.7% |
| | GPU still | 681.82 ms | **343.41 ms** | **−49.6%** |
| | still save time | 727 ms | 387 ms | −46.8% |
| **Bedrock Cheese r4 still** | wall | 1139.5 ms | **809.3 ms** | −29.0% |
| | region load | decode 94 · bake 27 · mesh 14 · upload 158 ms | decode 11 · bake 12 · mesh 10 · upload 24 ms | decode −88% · upload −85% |
| | quads | 448,783 | 203,252 | −54.7% (greedy merge) |
| | peak working set | 346.8 MB | 309.5 MB | −10.8% |
| **Bedrock Zelda r5 still** (66 MB DB, 65k chunks) | wall | 2460.0 ms | **1663.7 ms** | −32.4% |
| | DB index | 839 ms | **484 ms** | −42.3% |
| | region load | decode 183 · bake 22 · mesh 43 · upload 241 ms | decode 16 · bake 8 · mesh 51 · upload 131 ms | decode −91% · upload −46% |
| **`bedscan` Cheese** | wall | 247.9 ms | 231.9 ms | −6.5% |
| | peak working set | 19.8 MB | 16.2 MB | −18% |
| **`bedscan` Squid-Game** (11 MB world) | wall | 772.1 ms | 661.1 ms | −14.4% |

### Additional measured wins (from per-slice verification)

- **DXR path tracing** (1280×720, CardyCraft r4, 2 bounces + denoise, GPU still): 16 spp
  **438.5 → 259.5 ms**, 32 spp **682 → ~343 ms**, 64 spp **1292 → 722 ms**. Architecture: iterative
  RayGen bounce loop (recursion depth 8 → 2, payload 72 B), up to 16 samples per `DispatchRays`
  (32 spp = 2 dispatches instead of 32), stochastic local-light NEE (1 shadow ray instead of up to 64),
  GGX metal indirect + physical diffuse units (brightness within 2% of the old look), cheap indirect sky,
  luma + albedo-demodulated à-trous denoise, cached per-resolution PT targets, per-mesh `OPAQUE` flags
  where cutout/translucent-free, incremental GPU-copied geometry cache.
- **Upload phase** (arena-suballocated batch uploads): Java r4 **179 → 62 ms**, r6 **359 → 108 ms**,
  Cheese **158 → 24 ms**, Zelda **241 → 131 ms**; byte-identical PNGs before/after the change.
- **Greedy meshing**: opaque quads **−18.6%** Java r4, **−16.6%** r6, **−57.0%** Cheese, **−10.6%**
  Zelda; solid 16³ stone collapses 1536 → 6 quads; isolated mean RGB diff ≈ 0.005.
- **Blockstate rotations + rescale**: variant/multipart `x/y/z` + `uvlock` and element `rescale`
  implemented (stairs/logs/doors/fences orient correctly; 22.5°/45° plants no longer shrink).
- **Names/geometry conservation**: all slices confirm deterministic `--clock 2.0` stills and
  byte-identical output where the pipeline semantics are unchanged.

## Microbenchmarks (`blood bench -k bench_`)

Pure-CPU hot paths (`blood bench` from the workspace root, `-O3`, 5 samples). Full output:
[`blood-bench.txt`](blood-bench.txt).

| Benchmark | Median ns/iter | p95 ns/iter |
|---|---:|---:|
| `app.bench_frustum_cull` | 541.8 | 546.7 |
| `app.bench_filter_at` | 31,829 | 32,491 |
| `app.bench_light_select_into` | 27,896 | 29,287 |
| `app.bench_push_candidate_capped` | 40,969 | 47,789 |
| `anvil.bench_anvil_flatten_legacy` (4096 id/meta pairs) | 787,988 | 805,175 |
| `bedrock.bench_bedrock_key_parse` (132 keys) | 1,134.4 | 1,142.0 |
| `bedrock.bench_bedrock_le_nbt_parse` | 1,013.6 | 1,020.5 |
| `bedrock.bench_bedrock_snappy_decode` (4 KiB block) | 5,576.7 | 5,592.4 |
| `bedrock.bench_bedrock_subchunk_decode` (v9 4096 cells) | 5,055.9 | 5,079.7 |
| `mcdata.bench_mcdata_property_key` | 127,248 | 132,088 |
| `mcdata.bench_mcdata_registry_intern_lookup` | 329,900 | 335,100 |
| `mesh.bench_mesh_greedy_terrain` (2-section chunk) | 708,238 | 717,413 |
| `mesh.bench_mesh_mixed_cutout` | 958,250 | 973,850 |
| `nbt.bench_nbt_parse` | 1,539.9 | 1,558.9 |

## Static profile (`blood profile app.main --static --release`)

Full census: [`profile-static-after.txt`](profile-static-after.txt). Key function sizes (L1I est. 32 KiB):

| Function | Before | After |
|---|---:|---:|
| `app.studio_build_rows` | 57.5 KiB / 10,395 insns | **704 B / 120 insns** dispatcher (8 per-tab builders, max 18.0 KiB) |
| `bedrock.map_block` | 76.9 KiB / 12,912 insns / 10 traps | **3.0 KiB / 627 insns / 1 trap** (dispatcher + family helpers, max 11.3 KiB) |
| `anvil.flatten_legacy` | 34.9 KiB / 5,939 insns | **726 B / 153 insns** (id-range helpers, max 7.5 KiB) |
| `app.run` | 264.6 KiB / 44,366 insns / 47 traps | 266.0 KiB / 44,088 insns / 45 traps (`@cold` on usage/summary/error helpers) |
| `mesh.mesh_chunk_impl` traps | 60 (audit) | 30 |
| workspace code | 6633 fns, 4.4 MiB, trap-calls 16.7% | 6678 fns, 4.4 MiB, trap-calls 16.6% |

Other Slice 4 cleanup: the unused `scene` package was retired (71 dead + 155 test-only definitions;
workspace tests 315 → 293 with the new characterization/budget tests added), shared scene shader
constants moved to `gpu/shaders/scene_common.hlsli` (DXIL byte arrays unchanged), and
`Light`/`UiVertex`/`StillDraw` are `@repr(C)` zero-copy FFI structs (no per-frame conversion Vecs).
A `@budget(max_heap_allocs: 0)` test guards the hot culling/filter/light-selection helpers.

## Notes & caveats

- **Stage breakdowns shifted** between before/after because greedy meshing reduced quad counts (mesh
  phase now includes greedy grid construction for opaque cubes: slightly slower mesh ms on Java, much
  faster upload/shadows/DXR BLAS), and decoders were parallelised (decode ms dropped). Compare totals
  and end-to-end wall times, not individual stages in isolation.
- **Path tracer output is not bit-identical** by design (iterative loop, stochastic lights, physical
  diffuse units, GGX metal, denoiser changes); mean luminance is within 2% of the old PT look and
  raster/overlay output remained byte-identical wherever semantics were unchanged.
- **Bedrock legacy terrain** (`Metro_Industria` old chunks) remains unsupported; the decoder/report
  paths are unchanged by these optimizations.
- Reproduce: `tools\bench\run_bench.ps1 -Tag after`, `blood bench -k bench_`,
  `blood profile app.main --static --release`.
