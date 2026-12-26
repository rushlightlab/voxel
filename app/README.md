# `app` - Voxel executable (`voxel.exe`)

## Overview

`voxel.exe` is the Voxel app: CLI, world runtime (Java worlds + Bedrock `.mcworld`/folders),
Quick + Studio UI, stills, DXR stills, animation, named shots, persistence. Entry `app.main`
(provides `SystemEnv/Fs/Stdio`, `Clock.Live`, `Arena`, `PoolTasks`, `gpu.Vx`; calls `run()`).
Build: `blood build app.main -o target\voxel.exe` (Blood 0.0.22). Toolchain/shader
rebuild/debug: [docs/building.md](../docs/building.md).

## Modules

The former `scene/` package was retired: the app owns the look rigs and the single 22-look
time-of-day table (`look_rig` / `look_fallback_time` in `quick_mode.blood`), with `blue_hour`
consistently at 19.2 h (matching its rig, Light slider and UI; the retired scene preset's 18.7
was removed). Studio row building is split into compact per-tab helpers kept out of line, and
cold paths (`usage`, run summary, JSON/settings/shots persistence, error labels and capture
paths) carry `@cold` to reduce hot-loop I-cache pressure.

| File | Responsibility |
|---|---|
| `package.blood` | Entry `app.main`; deps `gpu` (`allow_ffi`), `anvil`, `bedrock`, `mcdata`, `mesh`, `image`. |
| `app.blood` | CLI/`--help`, window/adapters, world pipeline (`prepare_world` Java/Bedrock, `commit_world`, `load_region`, `load_region_bedrock`, `RegionState`, `remesh_region`), render loop, lights (512 candidates, nearest 64), still/anim/batch/DXR drivers, home/demo. |
| `quick_mode.blood` | `QuickState`, 22 `LightRig` looks, 6 `FrameAspect`s, 7 recipes, Find-a-shot, mood suggestion, filter/FX/style/LUT/grade/branding/overlay/shot state, `QuickLayout`, draw/events. |
| `studio.blood` | Studio shell: 9 tabs, `StudioRows`, per-tab row builders (`build_world_rows` … `build_materials_rows`, `build_gallery_rows`), `LookTweaks`, widgets, controls, text fields, draw/events. |
| `gallery.blood` | Studio → Gallery render viewer: output-folder scan (`GalleryEntry`: name/meta/note/size/mtime, newest first), preview decode + Lanczos downscale (`gallery_load_preview`, max 1600 px) for the shared UI image slot, inline canvas preview layout/draw, full-screen lightbox viewer layout/draw, selection/step/click handling, file rename/delete (`gallery_rename_file`, `gallery_delete_file`) and note metadata (`gallery.json` sidecar encode/decode/load/save). |
| `still.blood` | Templates, layout, aspect sizes, `still_view_proj`, naming, `StillFormat`, Halton accumulation, logo, overlay batch, encode. |
| `settings.blood` | `AppSettings`, normalization, `choose_start_mode`, recents, theme resolve, JSON load/save. |
| `materials.blood` | `MaterialRule` (glob, scope, class, texture, tint, light), `materials.json`, flood-fill (100k cap), override compile, scans, inventory, shape-aware voxel DDA pick (baked model quads for partial blocks, exact hit point + normal), `--mat` parser, Studio helpers. |
| `overlay.blood` | Blend/fit enums, clamps, `OverlayImage` (max edge 2048), overlay parser, `TEXT_FIELD_*` (96 B), UTF-8 editing, image filter. |
| `shotlist.blood` | `NamedShot`, `ShotKey`, `NamedShotFile` v1, names/upsert, `shots.json` + `VOXEL_SHOTS_PATH`, capture/apply, settings layer, Studio helpers. |
| `shots.blood` | Find-a-shot scout: block weights, chunk clusters, NMS, clearance, `scan_shots_into`. |
| `style.blood` | Built-in cards, params, outlines; `.vxshader` header/compile; `.cube` parser; split-tone presets. |
| `fx.blood` | FX emitters: kinds, 7 presets, 8 colours, clamps, GPU mapping, placement, list editing, parser, settings codec. |
| `filters.blood` | 10 camera filters and merge `apply_filter`. |
| `clip.blood` | Diorama `ClipRegion` (cylinder/box, Y range), bounds, `clip_to_mesh`, parsers, defaults (r=26, -14/+34). |
| `minimap.blood` | Studio → World interactive minimap: `Minimap` viewport raster (RGBA8 + heights + world mapping), `MapCache`/`MapTile` chunk column cache, `minimap_build_view`, zoom/pan/fit/center helpers, top-block scan, texture/state colour averages + biome tints, world↔pixel↔screen mapping/height lookup, click-to-jump (`minimap_move_to_world`, `minimap_drag_release`). |
| `camera.blood` | `CameraMode` (Orbit/Fly/Iso), pan/zoom/fly math, projections, pick ray, key helpers. |
| `timeline.blood` | `CameraPath` (Catmull-Rom), easing, sampling, playback, path parser, animation plan, ffmpeg lookup. |
| `home.blood` | Home card layout/draw/events (`Open folder…`, `Open .mcworld…`, demo, recents), recent helpers. |
| `theme.blood` | Dark/light tokens (original UI design drafts), RGBA packing. |
| `ui.blood` | 2D primitives over `gpu.UiBatch` + widgets (`chip`, `primary_button`, `slider`, `hit`) + built-in Lucide icons (`ICON_*` ids, `ui_icon`, `ui_icon_centered`, `ui_icon_in_rect`). |
| `app_tests.blood` | Pure-logic tests for `blood test`, including `@budget(max_heap_allocs: 0)` hot-helper guards. |
| `luts/` | Sample 17³ `.cube`: `bleach_cool`, `teal_orange`, `warm_film`. |
| `overlays/` | `sample_vignette.png` (1024x576). |
| `vxshader_samples/` | `dream_glow`, `lomo_frame`, `neon_heat` `.vxshader` cards. |

## Command line

`--help` is authoritative; exit 0 ok, 2 bad/missing args or resolve errors, 3 world/region/
material/clip failure, 5 still/anim/video failure.

```
--world DIR|FILE.mcworld --jar PATH --legacy-assets auto|on|off --radius N (0..40; default settings radius, else 16) --demo mesh|gradient
--adapter N --w N (1280) --h N (720) --frames N --tearing --theme system|dark|light
--studio --home --no-settings --headless --clock S --help
--preset ID --suggest on|off --filter ID --recipe ID --shot N --elev DEG (-5..85, 38)
--azimuth DEG (-360..360, 41.25) --camera orbit|fly|iso --center X Z --center-chunk CX CZ
--fly X Y Z --time H|HH:MM --lights on|off --fxaa on|off
--particles on|rig|off|snow|dust|embers (alias --weather) --fx off|flare|leak|star|all
--aspect 16:9|1:1|4:5|3:2|9:16|2.39:1
--style KIND[,AMOUNT[,PARAM]] --style hlsl:<name>[,AMOUNT[,P0[,P1[,P2[,P3]]]]]
--style-color R,G,B --shader-dir DIR --lut PATH|off --lut-strength S --lut-dir DIR
--split-shadow off|teal|blue|purple|warm --split-highlight off|warm|cream|cool
--split-strength S (0.6) --split-balance B (0.5; 0.2..0.8) --sharpen S --clarity S
--lens-dirt N (0..1.2) --overlay-image PATH[,OPACITY[,BLEND[,FIT]]] --overlay-opacity N
--overlay-blend B --overlay-fit F --fx-emitter SPEC ... --no-fx-emitters
--render PATH --out DIR --size WxH --template clean|gallery|cinema --credits TEXT --mark TEXT
--logo PATH --logo-scale S --logo-opacity S --credits-scale S --credits-opacity S
--samples N (1..32) --format png|jpg|webp --quality Q (1..100, 92) --transparent
--renderer raster|pathtrace (alias --pathtrace) --pt-samples N (1..512, 32)
--pt-bounces N (1..4, 2) --pt-denoise on|off --batch DIR --batch-recipes a,b,c --batch-size WxH
--path-keys "t|ex,ey,ez|tx,ty,tz[|fov];..." --path-ease linear|smooth
--path-duration S (alias --seconds) --anim DIR (alias --anim-frames) --video OUT.mp4 --fps N (24)
--save-shot NAME --use-shot NAME --render-shot NAME DIR --render-all-shots DIR --list-shots
--clip cylinder,R|box,HW,HD --clip-y BOT,TOP --clip-center X,Z --no-clip --mat RULE ...
```

- **Startup:** defaults -> settings (`--no-settings` skips) -> `--use-shot` -> explicit CLI.
  World: `--world` > `--demo` > `last_world` (exists, no `--home`) > home; `--use-shot` loads its
  stored world if no `--world`/`--demo`/`--home`. `--world` accepts a Java world folder, a
  Bedrock `.mcworld` file, or a Bedrock folder (`level.dat` + `db/`); Bedrock worlds render with
  the Java client jar's assets (`--jar` override or `.minecraft` auto-detect) through the
  `bedrock` alias mapping, and fail with exit 3 when no jar or no decodable modern chunks exist.
  `--render-shot`/`--use-shot`/recents/settings store `.mcworld` paths like Java world roots.
- **Names:** presets (22) `golden_hour` (default), `clean_daylight`, `blue_hour`, `starry_night`,
  `snowfall`, `snow_spires`, `ocean_aerial`, `mirror_palace`, `diorama_white`, `golden_aerial`,
  `pastel_dream`, `moonlit_hub`, `vanilla_morning`, `clear_noon`, `sunset_drama`, `artemis_night`,
  `aurora_night`, `dark_peaks`, `winter_overcast`, `neon_night`, `neon_city`, `noir` (preset
  resets filter: `golden_warm` for `mirror_palace`/`golden_aerial`/`sunset_drama`, else
  `natural`; FX off; mutes suggestion). Filters `natural`, `golden_warm`, `portrait_400`,
  `tungsten_800`, `vivid`, `mono_classic`, `noir`, `pastel_dream`, `pro_mist`, `vintage_90s`.
  Recipes `diorama_card`, `cinematic_vista`, `close_up_portrait`, `night_hub_poster`,
  `snow_postcard`, `ocean_view`, `vertical_story`.
- **Overrides/style:** `--lights off` = no lights + zero god rays; `--particles` forces kind
  (lifts zero amount 0.45); `--fx` floors flare 0.75 / leak 0.6 / star 0.7; style kinds
  `off|none`, `cel|toon`, `pixelate`, `posterize`, `halftone`, `dither`, `crt`, `rgb_split`,
  `sketch` (amount 0.8); `--style hlsl:<name>[,...]` matches `@name`/stem; `--style-color` =
  0..1 floats or 0..255 bytes; `--shader-dir` default `%LOCALAPPDATA%\Voxel\shaders`
  (`VOXEL_SHADERS`); `--overlay-image PATH[,OPACITY 0..1[,BLEND normal|screen|add|multiply|
  overlay|softlight[,FIT fit|fill|stretch]]]`; `--fx-emitter KIND:PRESET,X,Y,Z[,COUNT[,SIZE[,
  SPEED]]]` <= 16 (presets `ember_burst`, `campfire_sparks`, `magic_sparkle`, `welding_spray`,
  `fireflies`, `floating_orbs`, `fairy_dust`; COUNT 8..512, SIZE 0.05..1.5, SPEED 0..10).
- **Clip/materials:** `--clip` 1..512, `--clip-y` BOT<=TOP (-14,34), `--clip-center X,Z`,
  `--no-clip`; `--mat SELECTOR:key=value,...` (class/scope/at/box/texture/tint/color/power/
  intensity/radius/off; appends after `materials.json`; connected flood-fill at load, missing ->
  exit 2). `--clock S` fixes animation clock; `--path-keys` `t|ex,ey,ez|tx,ty,tz[|fov];...` (<= 32
  keys, fov 45); `--path-duration`/`--seconds` rescales keys (default last key or 12 s).
- **Keys:** Ctrl+1/2 Quick/Studio; Ctrl+B collapse/expand Studio sidebar; Tab/C camera; RMB orbit/
  look; Shift+RMB/MMB pan; wheel zoom/speed; Fly WASD+Q/E (Shift x4, Ctrl x0.25; suppressed while
  a text field is focused); Home spawn/player; `[`/`]` time -/+1 h; H UI; F9 still; K/Shift+K
  add/remove path key; L play/pause; Ctrl+Shift+F Find-a-shot; Ctrl+C PNG; Esc cancel; text
  fields suppress shortcuts and camera movement keys.

## Runtime architecture

**State.** `QuickState` is the central state; `current_rig()` = base `LightRig` + time
(`time_rig`/`time_in_rig`) + `LookTweaks` + `apply_filter` + FX layer + style/LUT/grade tails ->
`gpu.SceneParams`.

**World pipeline.** Resolve folder/`level.dat`/regions -> jar auto-detect (exact version ->
same-series -> `1.20*` -> any; legacy worlds prefer newest legacy jar 1.12..1.8) -> pack parse,
legacy 1.8-1.12 synthesis in memory (`--legacy-assets`) -> tints/emissive -> region decode ->
scans (emissive 512 nearest pivot, water/metal/level, mood palette, Find-a-shot, inventory,
textures) -> rules + connected flood-fill -> bake -> parallel chunk meshing via
`std.tasks.par_map` (culling, AO, cutout, translucent split, overrides, clip) -> one batched GPU
upload (`App.upload_begin` .. `App.upload_end`: texture array + all chunk meshes, old resources
destroyed first, buffers reused). Java and Bedrock per-chunk decode also run through
`std.tasks.par_map` (NBT/sections / `bedrock.decode_chunk`), interning in deterministic input
order; the CPU RGBA texture bytes are released after the texture array upload succeeds.
Per-chunk draw entries prebuild model matrix + conservative AABB (chunk origin 16x16 XZ,
`MeshBuffers.min_y..max_y` / `trans_min_y..trans_max_y` block Y) at load/remesh; the live
camera/shadow frustums, still camera frustums and translucent sort order are cached/invalidated
by region revision + eye (+ pivot Y / lights state), so lights and translucent sorting skip
unchanged frames. Region meshing/uploads run in 64-chunk waves (`par_map` slice -> upload batch
-> drop wave `MeshBuffers`), capping transient CPU/staging memory instead of materializing all
chunks at once (radius 16 peak WS ~2.1 GB -> ~0.54 GB; radius 40 has 6,561 chunks, so the wave
cap and live-mesh table `VX_MAX_MESHES = 16384` keep it bounded); section cells are `u16` (8 KiB instead of
16 KiB per non-uniform section), texture baking is parallel (`bake_registry_with_textures_par`),
and the live sun shadow map is reused while `(mesh_revision, light_vp)` is unchanged. The loaded region is the (2r+1) x (2r+1) chunk square around the camera focus
chunk (Fly position, else Orbit/Iso pivot; startup pivot = spawn/player or `--center` /
`--center-chunk`), NOT fixed at 0,0. Streaming re-centers on the focus chunk whenever the active
view footprint would reach the loaded edge: `camera_view_margin` projects the Iso ortho frame
(`iso_size` x `iso_size*aspect`) or Orbit perspective frame (`distance*tan(fov/2)`) onto world
X/Z, and `recenter_chunk_view` keeps that footprint + a 32-block buffer inside the square
(half-extent `radius*16 + 8` from the region chunk center); Fly margin is zero, which reduces to
the old `radius*16 - 24` (floor 8) threshold. Wide Iso zoom-outs and panning therefore reload
before the chunk boundary enters the frame (the focused chunk center stays within 8 blocks of the
region center, so Iso up to 200 blocks high fits at any radius). Changing the persisted radius
(Studio Camera -> View distance, 1..40 chunks default 16; or `--radius`) reloads around the focus
chunk at the new radius (deferred until the slider drag ends); Studio World -> Reload region
force-reloads around the current focus chunk; minimap click/drag moves the focus and streams;
rule/clip changes remesh without
re-decode, and a remesh whose bake fingerprint (`extra_material_textures` order) is unchanged
keeps the baked mesh table + GPU texture array (clip-only or class/tint/light rule edits only
re-scan, re-mesh and re-upload meshes). Live switch: `prepare_world` -> `commit_world`
(rollback on failure); rules persist; worlds read-only.
**Bedrock path:** `bedrock.is_bedrock_path` routes `.mcworld`/folder picks to
`prepare_bedrock_world` (open container -> `World.build_index` -> `overworld_chunk_kinds` rejects
legacy-only worlds -> Java jar assets/tints -> synthesized `LevelInfo` with `Bedrock <inv>`
version). `commit_world` picks the pivot: invalid SpawnY uses `top_section * 16 + 8` from nearby
subchunks (or 64), and a spawn chunk with no decodable chunk in the initial region rectangle
clamps to `nearest_decodable_chunk`; explicit `--center`/`--center-chunk` are honored as-is.
`load_region_bedrock` decodes the same square from the in-memory index via
`bedrock.decode_chunk` (mapped `RawSection`s, layer-1 water rule, fence/pane connections, uniform
chunk biome, legacy-only chunks skipped/counted) into the same registry/ChunkSet and shares the
Java scans/bake/mesh/upload tail, so materials, clip, remesh and streaming reloads work
identically. The load report adds `world format: Bedrock (...)`, `bedrock index: ...` and
`bedrock region: ...` lines; legacy-terrain chunks are reported as not supported. Studio World
tab shows `name · Bedrock <version>` plus the shared region stats.

**Minimap (Studio → World).** `app/minimap.blood` provides an interactive viewport map (264 px
square, `MINIMAP_VIEW_PX`) with independent pan/zoom and streaming coverage:
- **View state** on `QuickState`: `mm_view_x/z` (world center), `mm_bpp` (blocks per screen pixel,
  0.25..4.0; default fits the loaded region via `minimap_bpp_fit`), `mm_home_x/z/half` (loaded
  region bounds reported by the app loop), `mm_fit_pending`, `mm_dirty`, `mm_pending_chunks`,
  `mm_loaded_chunks` and cached `mm_zoom_txt`. `minimap_set_zoom` anchors the world point under
  the cursor; `minimap_step_zoom` zooms at the map center; `minimap_fit_home` /
  `minimap_center_on_camera` reset view or center on the camera focus.
- **Tile cache** (`MapCache`): compact `MapTile`s per 16×16 chunk (`colors[256]` packed
  `0x00RRGGBB` top colour + `heights[256]` `i16` top Y, state pending/ready/missing, cap 4096).
  Colours come from the baked `state_colors` table (16×16 texture averages × grass/foliage/water
  tints, `+Y` top face preferred, name-hash fallback; ±22 % hillshade per view raster).
- **Seeding + streaming**: visible chunks are seeded from the loaded `rs.set` for free; chunks
  panned into beyond it are queued (priority by distance to view center, 16..40 chunk ring) and
  decoded from the world's region files in parallel waves of 8 chunks/frame (`map_decode_wave`,
  `map_region_get` caches up to 4 raw region files; new states in a map-only registry are
  coloured by name lookup). Waves pause while dragging so panning stays smooth; a "Loading map…"
  badge shows while tiles are pending and uncovered area renders as dark uncharted pixels.
- **Interaction**: drag = pan the map view (6 px click threshold); release without moving =
  **click-to-load**: jump camera to that world XZ/surface height (`minimap_drag_release`; Orbit/Iso
  pivot or Fly `fly_pos` + pivot, see `minimap_move_to_world`) **and** recenter the loaded 3D
  region on the clicked chunk — when that chunk differs from `q.region_cx/cz` it sets
  `q.reload_requested` so the streaming block force-reloads around the clicked focus chunk (even
  for clicks inside the current loaded square) and shows a "Centering region at chunk (cx, cz)"
  status toast. Wheel over the map zooms at the cursor; overlay buttons `-` `+` `Fit` `◎` zoom
  out/in, refit the loaded region or center on the camera; a hover reticle marks the click point.
- **Expanded modal**: the `⤢` button on the panel map (or `M` on the World tab) opens
  `q.mm_expanded`: a centered card (scrim + header/zoom/close in the main batch, live map image +
  world layers + controls + footer in the overlay batch) with a square raster edge
  `minimap_expanded_edge(w, h)` (360..720 px, shared with the app loop so pixels stay 1:1).
  Opening rescales `mm_bpp` to preserve the visible world span; closing (×, Esc, click outside,
  tab switch, Quick mode) restores the saved panel zoom. The footer shows a cached hovered-world
  coordinate readout (`minimap_refresh_cursor_txt`); pan/click-jump/wheel-zoom work identically
  (expanded drag pans are throttled to ~20 Hz, final frame always rebuilds).
- **Drawing** is three-pass: main `UiBatch` (panel/rows) → `App.ui_draw` → `App.ui_image_draw`
  (viewport raster uploaded with `App.set_ui_image` between frames; CPU RGBA mirror dropped after
  upload) → reusable overlay `UiBatch` (`draw_studio_minimap_overlay`) with frame, loaded-region
  outline, diorama clip outline, spawn/player/pivot dots, camera marker (accent dot + short
  forward shaft + arrowhead at the end, clamped 20 px inside the map edge) computed by
  `minimap_camera_view` from the same forward vector as the rendered frame: north-up map (+X east
  right, +Z south down); Fly uses horizontal `fly_forward(fly_yaw)`, Orbit/Iso point from the eye
  toward the pivot, an active camera-path preview uses the sampled eye -> target; buttons,
  loading badge and hint/zoom + focus coordinate lines. `draw_studio` returns the map rect; the
  overlay batch is
  cleared every frame before both the minimap overlay and the floating tooltips/popover
  (`draw_studio_overlays`) are drawn. Logs `minimap: WxH px (bpp blocks/px), N ms, M tiles`.

**Gallery (Studio → Gallery, tab 8; digit shortcut 9).** `app/gallery.blood`:
- `gallery_rescan` lists the effective output folder (`q.out_dir` or `default_out_dir()` =
  `Pictures\Voxel`) for `.png/.jpg/.jpeg/.webp`, stats each file, sorts newest-first (cap 120),
  preformats row name + meta (`PNG · 10.4 MB · 2026-12-25 20:20`) and keeps the selection.
  Rescans on first open, `Refresh`, output-folder change and after a new in-app still save
  (`q.last_saved_path` changes while the tab/viewer is visible).
- The app loop decodes the selected image via `image.decode`, Lanczos-downscales to 1600 px max
  edge and uploads through `App.set_ui_image` (between frames), storing preview/orig dimensions;
  uploading sets `q.mm_dirty` and a minimap upload clears `q.gallery_preview_ok` because both share
  the single UI image slot (the next gallery view re-uploads the preview).
- **Gallery tab**: sidebar `Preview` section (selected name, dimensions, file meta, `Open
  full-screen viewer`, `‹ Prev` / `Next ›`), a collapsible `Edit render` section (collapsed by
  default so the render list stays above the fold) and the `Renders` list (`Refresh` / `Open folder`,
  selectable rows; a row with a note grows to show it). The canvas area right of the panel is an
  opaque `surface0` backdrop showing the selected render letterboxed with caption (`name` left,
  optional `· note`, `index / N · W × H` right). Canvas last-shot chips are skipped on this tab;
  clicking the preview opens the lightbox.
- **Edit render**: the `Name (without extension)` field edits the file stem (`Rename` button or
  Enter validates the name, renames the image on disk keeping its extension, moves its note entry
  and refreshes the preview/selection; invalid or duplicate names toast an error). The `Note / title`
  field (`Save note` or Enter, empty clears) stores a per-file note in the sidecar
  `%LOCALAPPDATA%\Voxel\gallery.json` (`VOXEL_GALLERY_META` overrides the path; JSON
  `{"version":1,"notes":[{"name","note"}]}`, only non-empty notes written). `Delete render` is a
  two-step confirm (`Confirm delete?` for 6 s, `q.gallery_confirm_delete`): the second click removes
  the file from disk, drops its note and rescans. Selecting another render refreshes both fields and
  cancels any armed delete; actions are flagged on `QuickState` (`gallery_rename_requested`,
  `gallery_note_commit`, `gallery_delete_requested`) and performed by the app loop between frames.
- **Full-screen viewer** (`q.gallery_viewer`): opaque `surface0` backdrop, filename header,
  close button, prev/next buttons, footer index + dimensions + meta + key hints; image letterboxed
  in `gallery_viewer_content`; Left/Right arrows, mouse wheel, and the arrow buttons browse renders;
  Esc, close, clicking outside the image, tab switch, or leaving Studio closes it. Wheel over the
  inline preview also browses renders instead of zooming the camera.

**Frame loop.** Per frame: events/layout (one cached `QuickLayout` shared by hit-testing and
draw, recomputed only when size or layout state changes) -> camera tick + path
playback/preview (path pose drives view; interactive fields kept) -> re-center -> nearest 64
lights (cached by region revision + lights state + eye; `set_lights` only on change) ->
`frame_begin` -> shadow (opaque/cutout; ortho half-extent `radius*16*1.25`, eye 260 toward sun,
near 1/far 520; chunks culled by the shadow frustum) -> `begin_scene` -> opaque chunks culled
by the camera frustum -> translucent chunks in cached back-to-front order, culled by the camera
frustum -> `draw_fx` -> `end_scene` (post) -> `ui_draw` -> `frame_end`. Between frames:
load/switch drain, still/anim/batch jobs, pickers, uploads, saves, drops. Home draws gradient +
card; demo skips UI.

**Camera.** Orbit: az 0.72 rad (41.25°), elev 38°, dist 40 (12..120; wheel over viewport or
Studio Camera -> Distance slider), elev -5..85°, pan pivot Y
clamp ±60, near 0.1/far 500, FOV 25..80 (45); Fly: pitch ±89°, speed 2..120 (20; Shift x4, Ctrl
x0.25; wheel over viewport or Fly speed slider); Iso: ortho height 60 (20..200, wheel or Iso size
slider), eye 320 back, near 1/far 900 (shading/fog use orbit eye). View distance / streaming
radius 1..40 chunks (default 16) lives in Studio Camera -> View distance and settings.json.
Orbit/Fly far plane is 2000 blocks and Iso far 2000 (eye 320 behind pivot) so the largest loaded
region stays visible; the shadow light eye scales with the ortho half-extent (min 260/far 520)
and the 2048 shadow map covers the whole region at the cost of softer texels at high radii.
Mode switches keep view; Home cycles spawn/player; path keys capture orbit eye/pivot, Fly eye+24,
or iso eye. Live loop does no per-frame arena/heap allocation (hoisted buffers, cached strings,
`vx_text_*_n`, reused region buffers, dirty-flag uploads).

**Quick/Studio.** Quick: 48 px top bar (world/look chips, `?` shortcuts popover, Quick/Studio,
Render still), canvas chips (camera, Find a shot, mood; camera hint dims after first interaction),
frame guide (non-16:9 dim/3 % hairline/credits+mark placeholders), 44 px dock (recipe, Time of day,
filter, aspect, FX, Logo; auto-hides after 6 s idle), 28 px status bar; H hides UI. Studio: 48 px
rail (Lucide icons, 1–9 shortcuts, hover tooltips, collapse button) + 320 px panel over the
world, 9 tabs; `StudioRows` (max 160) is shared by drawing and hit-testing; sticky section
headers, visible scrollbar, wheel fine-step on sliders;
amber is reserved for primary actions while neutral `selection_border` marks selections; panel/rail
consume left clicks; focused text fields suppress shortcuts. Tabs: **World** interactive minimap
(drag pan, click jump, wheel zoom, Fit/Center buttons)/info/reload/home/open-world/recents/Find-a-shot; **Look** highlighted mood-suggestion card,
22-preset grid with mood swatches (12+10), recipes, sliders, reset;
**Camera** mode/FOV/angles (Orbit also Distance, all modes View distance/radius), path editor (keys, play, easing, duration 2..120 s, preview, FPS
12/24/30/60, render anim), clip, DOF, home/reset; **Finishing** stack overview, card, LUT,
emitters, split/detail, lens dirt, overlay image, filter/FX; **Overlay** aspect/template,
credits/mark fields, logo, sizes/opacity; **Render** shots list, size presets, template/aspect/
format/samples/transparent/renderer, PT controls, render still/batch, copy last still, open
folder + cost vs 1080p; **Settings** appearance/theme, info, folder shortcuts, two-step reset
(keeps Studio mode, recents, tab); **Materials** searchable inventory with grouped counts, editor,
scope + pick, rules, clear; **Gallery** render list + inline preview over the canvas + full-screen
viewer (Prev/Next, arrow keys, wheel) + collapsible `Edit render` (rename file, note/title, two-step
delete).

**Home.** 560 px card: Open folder…, Open .mcworld… (native `*.mcworld` file picker;
`VOXEL_TEST_FILE_PICK` hook), demo, inline error, 5 of 8 recents, assets/version; Enter opens
folder. World chip/Studio/drag-drop share the live load (`.mcworld` files load through the same
path); missing recents are removed.

## Finishing & looks

**Look rigs/mood.** Each preset fills a full `LightRig` (sun/sky/ground/fog, exposure/ambient/
shadow, bloom, grade/tint, clouds, particles, mist, backdrop, water, micro-PBR, emissive/leaf,
god rays, DOF/tilt, flare/leak/phase/star, card fields, default filter). `look_fallback_time` is
the single source of truth for each look's preset time (`blue_hour` = 19.2). `time_rig` drives
sun/sky/fog/exposure/moon/stars by hour keeping backdrop/mist/DOF/clouds/grade/filter
(`time_in_rig`); `LookTweaks` apply after time, before filter/FX (exposure multiplier). Mood
suggestion from surface palette: empty -> `golden_hour`; snow/ice >= 8 % -> `snow_spires`; water
>= 14 % -> `ocean_aerial`; emissive >= 12/chunk or >= 2 % surface -> `neon_night`; else
`golden_hour`; logged/offered after load unless muted or a look was picked. Filters merge
multiplicatively on bloom/sat/contrast/exposure/tint/gamma, additively on warmth/lift/vignette/
halation/grain (max mono); backdrop/mist/DOF untouched.

**Recipes** (reset look/filter/FX/time/tweaks + card/clip; set aspect/template/camera/tweaks):
0 `diorama_card` diorama_white, 1:1 Gallery, elev 22 dist 68 tilt 0.35, clip r=24 Y -14..30;
1 `cinematic_vista` golden_hour + golden_warm + Flare, 2.39:1 Cinema, 17:48 az 184 elev 12 dist
42; 2 `close_up_portrait` clean_daylight + portrait_400, 16:9 Clean, elev 16 dist 18 fov 38,
DOF 0.85/8; 3 `night_hub_poster` starry_night + Star, 1:1 Gallery, elev 16 dist 40, dust 0.30;
4 `snow_postcard` snow_spires, 3:2 Clean, elev 14 dist 40; 5 `ocean_view` clean_daylight, 16:9
Clean, az 65 elev 9 dist 40, reflection 1.45; 6 `vertical_story` pastel_dream, 9:16 Clean, elev
18 dist 28, DOF 0.32/5 tilt 0.15 exposure x0.86.

**Find a shot.** Built-block clusters (NMS `24 + 2*sqrt(count)`, clearance) -> up to 5 candidates;
apply frames Orbit az 41.25°, elev 30°, dist `clamp(26, 55)` by count.

**Fog distance tweak.** Look -> Essentials `Fog distance` slider (0.25..4.0x, default 1.0) overrides `fog_start_k`/`fog_end_k` for the active rig (LookTweaks), pushing haze back (2–3x) so distant builds stay crisp or pulling it in for atmospheric depth; `Mist density` (Look -> Advanced) controls the low ground-mist band separately.

**Cards.** Built-ins None, Cel/Toon, Pixelate, Posterize, Halftone, Dither, CRT, RGB Split,
Sketch; strength 0..1 (0.8), param 0..1 (per-card default), 4 outline presets or session
`--style-color`; encoded sRGB after grade. Custom `.vxshader`: sorted first 16 = PSO slots 0..15;
`// @name` + up to 4 `// @param id min max default`; runtime dxc (`VOXEL_DXC` -> PATH -> newest
Kits) to `ps_6_0`; prelude `CustomCard` (`g_res`, `g_time_amt`, `g_p0` actual params, `g_col`,
`g_extra`), `g_src` (graded sRGB + coverage alpha), `g_samp`; failures listed with error, reload
recompiles.

**LUT/split/detail.** `.cube` 3D only, N 2..64 (N³ RGB lines); N x N*N RGBA8 strip; display-
referred trilinear by `lut_strength` after warmth/tint. Split toning: shadow/highlight presets
as `tint * 2` gains (0.5 neutral), balance 0.5 (UI/CLI 0.2..0.8), strength 0.6; sharpen 9-tap
unsharp x0.55; clarity 8-tap ring x0.30 on linear HDR.

**FX/lens dirt/overlay.** FX layer off/flare/leak/star/all (floors above; flare/star HDR, leaks
display-space). 3D emitters: Sparks/Orbs, 7 presets, 8 colours; 16 emitters, 4096 particles (1024
each); radius 0.2..8, count 8..512, size 0.05..1.5, speed 0..10, gravity -10..4, lifetime
0.3..8, wander/twinkle/streak 0..1, intensity 0.5..20; click-to-place shape-aware DDA pick
(full cubes hit at the cell face, partial blocks — fences, lanterns, slabs, stairs, panes, snow
layers, plants — test their baked model quads so empty cell space passes through to the block
behind; placement sits at the exact surface hit + 0.08 block outward normal offset so emitters
are not buried in the block cell); time+seed
deterministic; raster only; persisted. Lens dirt 0..1.2 (smudges+dust+scratches lit by luma,
x0.62 after grain). Overlay image (max edge 2048) after lens dirt: contain/cover/stretch,
aspect-aware, 6 blend modes by src alpha x opacity; coverage alpha kept.

## Stills, path tracing & animation

**Still pipeline.** One offscreen frame: shadow -> HDR scene -> translucent -> raster FX emitters
-> post -> overlay-only UI batch (template, credits, logo; no editor chrome) -> readback ->
encode; vertical FOV preserved for any aspect (`still_view_proj`), all camera modes. Default
sizes/templates: 16:9 3840x2160 Clean; 1:1 2048x2048 Gallery; 4:5 2160x2700 Clean; 3:2 3240x2160
Clean; 9:16 2160x3840 Clean; 2.39:1 3840x1608 Cinema.

**Layout/branding.** Clean full-bleed (credits/mark only when set and not placeholders `credits`/
`logo`). Gallery border inset 3 % per axis, credits bottom-left + logo/mark bottom-right inside,
placeholders when omitted. Cinema 2.39:1 band: native full-bleed, else letterbox/pillarbox bars,
credits/logo on bar or safe area. Sizes scale from 760 px reference; credits 0.6..1.6/opacity
0.3..1.0, logo/mark 0.5..2.0/0.1..1.0; logo max 512 px.

**Accumulation/format/alpha.** `--samples` 1..32: N Halton(2,3) jittered renders averaged in
linear light with coverage alpha; N=1 direct. PNG RGB8/RGBA8; JPG baseline 4:4:4 quality 1..100
(alpha flattened over white); WebP lossless VP8L keeps alpha. `--transparent`: backdrop kind 4,
sky alpha 0, world/water alpha 1, coverage through FXAA/DOF/overlay; RGB behind alpha 0 is
graded, glows add no coverage. In-app names `voxel-<world>-<preset>-<YYYYMMDD-HHMMSS>.<ext>`
(uniquified -2/-3; `custom` with time override) in `--out`/settings/`Pictures\Voxel`.

**Batch.** CLI renders 7 recipes as `<n>-<recipe-id>.<ext>` into the `--batch DIR` folder;
in-app previews at 1280 long edge into `<out>/batch-<stamp>/` (a fresh folder per run, so the
gallery folder stays tidy and a repeated click never overwrites earlier results).

**Paths/animation.** Keys sorted (cap 32), duration 2..120 s (12), Linear/Smooth; 1 key constant,
2 eased lerp, 3+ uniform Catmull-Rom with duplicated end keys, FOV lerped; up +Y. In-app
preview/playback loops without overwriting camera; path in-memory only. Render animation:
`round(duration*fps)` frames to `<out>/anim-<stamp>/frame-0001.<ext>` (still pipeline, clock =
still clock + t), then synchronous ffmpeg to `<out>/anim-<stamp>.mp4`. CLI `--anim` shares the
queue; ffmpeg args `-framerate FPS -i <dir>/frame-%04d.<ext> -c:v libx264 -pix_fmt yuv420p -crf
18 -movflags +faststart` (ffmpeg `VOXEL_FFMPEG`/PATH; failure exits 5 keeping frames).

**DXR PT.** `--renderer pathtrace`; needs `Stats.dxr` (DXR 1.1, not `VX_NO_DXR`, init ok), else
prints note and falls back to raster (exit 0). `--pt-samples` 1..512 (32), `--pt-bounces` 1..4
(2), `--pt-denoise` on. GPU accumulation -> resolve -> same post/overlay/readback tail; PT
disables FXAA and DOF/tilt-shift, skips FX emitters; log includes `pathtrace N spp + denoise`.
Details: [gpu/README.md](../gpu/README.md).

## Persistence & files

| Path | Contents |
|---|---|
| `%LOCALAPPDATA%\Voxel\settings.json` | `AppSettings` JSON; missing/corrupt -> defaults, normalized. |
| `%LOCALAPPDATA%\Voxel\materials.json` | `{ "version": 1, "rules": [...] }` global material rules. |
| `%LOCALAPPDATA%\Voxel\shots.json` | `{ "version": 1, "shots": [...] }`; `VOXEL_SHOTS_PATH` overrides; `--no-settings` does not disable shots. |
| `%LOCALAPPDATA%\Voxel\shaders\` | `.vxshader` cards (`--shader-dir`, `VOXEL_SHADERS`). |
| `%LOCALAPPDATA%\Voxel\luts\` | `.cube` LUTs (`--lut-dir`). |
| `%USERPROFILE%\Pictures\Voxel\` | Default output (`--out` / settings `out_dir`). |

**Settings fields.** `theme`, `studio_on`, `radius` (view distance 1..40 chunks, default 16), `look`,
`filter`, `fx_layer`, `aspect`, `template`, `still_w/h`, `out_dir`, `samples`, `format`,
`quality`, `transparent`, `renderer`, `pt_samples`, `pt_bounces`, `pt_denoise`, clip (`clip_*`:
off, cylinder, r 26, 28x22, -14/+34), style (`style_kind` 0, `style_amount` 0.8, `style_param`
0.5, `style_outline` 0), `lut_name` "", `lut_strength` 1.0, `split_shadow/highlight` 0,
`split_strength` 0.6, `split_balance` 0.5, `sharpen`/`clarity` 0, `last_world` "", `recent_worlds`
[], `fx_emitters` [], `credits_text` credits, `mark_text` logo, `logo_path` "", logo/credits
scale+opacity 1.0, `lens_dirt` 0, `overlay_image` "", `overlay_opacity` 1.0, `overlay_blend`
normal, `overlay_fit` fit. Saved on `settings_rev` and exit unless `--no-settings` (also skips
materials/`last_world`/recents) or a one-shot CLI mode (`--render`, `--render-shot`,
`--render-all-shots`, `--batch`, `--save-shot`, `--anim`, `--video`), whose flags/shot state are
temporary session overrides and never rewrite the user's `settings.json`; unknown enums ->
defaults, clamps, recents dedupe/cap 8, text
96 B, paths trimmed. Not persisted: live tweaks, time-of-day, clip center, last-saved path,
recent labels, custom card selection.

**Theme/home.** System reads `AppsUseLightTheme` (1 light, 0/-1 dark) at startup and ~2x/s;
`--theme` overrides; pickers modal (`VOXEL_TEST_*` bypass); drag-drop uses the same load; title
`Voxel - <adapter> - <fps> fps` updates ~2x/s; recents dedupe case-insensitively (8 stored, 5
shown).

## Named shots

`NamedShot` snapshots a complete reproducible still (global, not per world); `shots.json` v1;
missing fields default, unknown keys ignored, corrupt JSON -> empty; decode normalizes. Fields:
name; world/region (`world`, `has_region`, `region_cx/cz`, `world_pivot_x/y/z`); camera
(`camera_mode`, pivot, `azimuth`, `elevation_deg`, `distance`, Fly pose/speed, `iso_size`,
`fov_deg`; path keys `ShotKey {time_s, ex/ey/ez, tx/ty/tz, fov_deg}`, duration, easing, preview,
playhead); look (`look`, time mode/hours, `tweaks`, `filter`, `fx_layer`); card (`style_kind`,
`style_amount`, `style_param..style_param4`, `style_outline`, `style_r/g/b`, `style_custom`);
LUT/grade (`lut`, `lut_strength`, split shadow/highlight/strength/balance, `sharpen`, `clarity`);
branding (`credits_text`, `mark_text`, `logo_path`, logo/credits scale+opacity, `lens_dirt`,
`overlay_image`, opacity/blend/fit/on); output (`aspect`, `template`, `still_w/h`, `format`,
`quality`, `transparent`, `samples`, `renderer`, `pt_samples`, `pt_bounces`, `pt_denoise`);
clip (`clip_enabled/shape/radius/half_w/half_d/bottom_off/top_off/center_on_pivot/cx/cz`);
`fx_emitters`. Not captured: material rules, theme, Studio mode, out_dir pref, `anim_fps`, world
data. Names: 48 B cap, case-insensitive upsert (replace in place), max 64.

**Studio Render -> Shots:** inline name field (Enter saves, Esc blurs), Save shot, `n/64`, up to
16 rows with Load/Update/Delete/Render, Render all, Last shot. Load applies the shot live
(camera, look/time, tweaks, card/LUT/grade, branding/overlay/lens dirt, emitters, frame, clip
remesh); Render snapshots/restores; Render all runs one shot per frame.

**CLI:** `--save-shot NAME` captures state from all flags, prints `saved shot 'NAME' (N in
<path>)`, exits 0 unless `--render`/`--batch`/`--anim`/`--frames` given. `--use-shot NAME`:
defaults -> settings -> shot -> explicit CLI; uses stored world if no `--world`/`--demo`/`--home`;
loads stored region chunk then exact pivot/camera. `--render-shot NAME DIR` writes
`DIR/<safe-name>.<ext>` with the shot frame/branding (explicit samples/renderer/PT/clock
override; world = `--world` or stored else exit 2); `--render-all-shots DIR` renders all (exit 5
on failure; world = `--world` or first shot world); `--list-shots` prints names+summaries.
Shot-render flags cannot combine with `--render`/`--batch`/`--anim`/`--video`/`--use-shot`;
`--shot N` stays Find-a-shot; `--use-shot NAME --render` equals `--render-shot` at the same clock.

## Testing & verification

- `blood test` (pure logic: app_tests + packages), `blood check`, `blood lint gpu app`.
- `blood test app` includes `@budget(max_heap_allocs: 0)` wrappers around the per-frame hot pure
  helpers (`frustum_intersects_aabb`, `filter_at`, `push_candidate_capped`,
  `select_lights_into` with preallocated buffers), so any accidental heap allocation traps.
- `blood profile app.main --static --release` reports per-function static code sizes; Studio row
  builders and cold helpers should stay individually small.
- Deterministic stills: `--no-settings --headless --clock 2.0`; windowed vs headless byte-
  identical; `--frames N` renders UI frames and exits 0.
- Env hooks: `VOXEL_TEST_WORLD_PICK`, `VOXEL_TEST_FILE_PICK`, `VX_D3D12_DEBUG=1` (only
  ClearRenderTargetView warnings), `VX_NO_DXR=1`, `VX_LOG=1`, `VOXEL_SHOTS_PATH`,
  `VOXEL_SHADERS`, `VOXEL_DXC`, `VOXEL_FFMPEG`.
- Practices: 20 s idle private-byte sampling (flat within ~1-2 MB); SHA-256 still hashes at fixed
  clock to confirm no-feature state stays byte-identical.
