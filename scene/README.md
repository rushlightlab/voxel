# `scene` — Voxel scene model

Pure-Blood data + logic package (no FFI, no GPU/app dependencies). It owns everything the
editor saves or edits about *what the image looks like*:

- scalar types and enums (`Vec3`, `Color3`, `Appearance`, `Quality`, `Aspect`)
- camera (`CameraMode`, `CameraSettings`)
- look presets (`LookPreset`, `Backdrop`, `Weather`, `ParticleKind`) and the 22 built-in looks
- watermark / branding layers (`WatermarkLayer`, anchors, blend modes, brand lockups)
- output frame and output settings (`FrameSettings`, `OutputSettings`)
- shots, `.voxel` scene documents and app-level `settings.json` (`Shot`, `Scene`, `GlobalSettings`)
- JSON codecs with version checking and clamping (`encode_scene`, `decode_scene`,
  `encode_settings`, `decode_settings`)

All persistence uses `std.json` via `@derive(std.Json)`. The package is intended to be the
single source of truth for app state, UI controls, render configuration and headless CLI use.

## Files

| File | Contents |
|---|---|
| `scene.blood` | namespace declaration |
| `types.blood` | `clamp_f32`, `Vec3` (+ helpers), `Color3` (+ hex), `Appearance`, `Quality`, `Aspect` (+ `ratio`, `pixel_size_for`) |
| `camera.blood` | `CameraMode`, `CameraSettings` (+ `orbit_default` / `fly_default` / `isometric_default`, `clamp`) |
| `presets.blood` | `PresetCategory`, `BackdropKind`, `Backdrop`, `Weather`, `ParticleKind`, `LookPreset`, `builtin_presets`, `default_preset`, `find_preset`, `LookPreset.clamp` |
| `watermark.blood` | `Anchor` (+ `uv`), `BlendMode`, `WatermarkKind`, `WatermarkLayer` (+ `clamp`), `Lockup`, `brand_lockup` |
| `frame.blood` | `FrameTemplate`, `FrameSettings` (+ template factories, `clamp`), `OutputFormat` (+ `extension`), `OutputSettings` (+ `clamp`), `fit_to_aspect` |
| `settings.blood` | `Shot`, `Scene`, `GlobalSettings` and their `clamp()` methods |
| `scene_json.blood` | `SceneError`, `encode_scene`, `decode_scene`, `encode_settings`, `decode_settings` |
| `scene_tests.blood` | 25 tests (presets, clamping, JSON round-trips, version errors, missing/unknown fields, enum wire names) |

## Defaults philosophy

Voxel is "effortless by default, deep on demand" (PLAN §1.2):

- **Default look = `Golden Hour` (Modern)** — `default_preset()` returns the 12th-featured
  first preset; it is *not* a 2018 pastel look. `LookPreset`'s declared field defaults are the
  Golden Hour baseline, so `LookPreset {}` and partial JSON decodes are already a sensible look.
- **Every persisted struct has declared defaults for every field.** Decoding `{}` produces a
  complete value (`Scene {}` gets the Golden Hour look, 16:9 4K PNG output, clean frame, default
  camera). There are no required JSON keys, which keeps old documents loading after new fields
  are added and lets partial hand-written JSON work.
- **Presets store resolved values** (not references to "whatever the app default is later"), so
  updates cannot silently change a user's saved look (PLAN §1.2).
- **Clamp on decode and on demand.** `decode_scene` / `decode_settings` check the version,
  reject malformed or mistyped JSON, then clamp every numeric range. Call `clamp()` in place
  after mutating a model from UI code.

## Model summary

### Basics (`types.blood`)

- `Vec3 { x, y, z: f32 }` — right-handed, +Y up, block units. Helpers: `new`, `add`, `sub`,
  `scale`, `dot`, `cross`, `length`, `distance`, `normalized` (zero vector maps to zero),
  `lerp`.
- `Color3 { r, g, b: f32 }` — sRGB channels `0..=1`, default white. Helpers: `new`, `white`,
  `black`, `clamp`, `from_hex("#RRGGBB" | "RRGGBB") -> Option<Color3>`, `to_hex() -> "#rrggbb"`.
- `Appearance { System, Dark, Light }` — default `.System` (follows Windows dark/light);
  `Appearance.dark_mode(os_prefers_dark)` resolves it to a bool.
- `Quality { Draft, Balanced, High, Ultra, Cinematic }` — default `.High` in `GlobalSettings`.
- `Aspect { Square1x1, Four5, Three2, Widescreen16x9, Cinema239, Vertical9x16 }` — wire names
  are ratio labels (`"1:1"`, `"4:5"`, `"3:2"`, `"16:9"`, `"2.39:1"`, `"9:16"`).

**Pixel sizing (`Aspect.pixel_size_for(long_edge) -> (width, height)`).** The *longer* side is
always `long_edge`; the shorter side is derived from the exact integer ratio.

1. `long_edge` is clamped to `MIN_OUTPUT_EDGE..=MAX_OUTPUT_EDGE` (8..=8192) and rounded to the
   nearest multiple of 8 (half up).
2. The short side is `long_edge * short_part / long_part`, rounded in one integer step to the
   nearest multiple of 8 (half up), minimum 8. 8-pixel alignment is encoder/render-target
   friendly and makes 2.39:1 at 3840 land on the familiar 3840×1608.

`fit_to_aspect(output, aspect)` clamps a copy of `output`, uses `max(width, height)` as the
long edge, and rewrites `width`/`height` (other output fields preserved).

### Camera (`camera.blood`)

`CameraSettings` (copyable): `mode`, `pos`, `target`, `fov_deg = 50`, `focal_mm = 35`,
`roll_deg = 0`, `near = 0.05`, `far = 2000`, `dof_enabled = false`, `focus_distance = 16`,
`fstop = 4`, `tilt_shift = 0`, `speed = 1`. Defaults for `pos`/`target` are a gentle overview
(`(0, 80, 24)` looking at `(0, 64, 0)`), so the two never coincide.

Factories: `orbit_default(pos, target)`, `fly_default(pos, target)`,
`isometric_default(pos, target)` copy the positions and set only the mode.

Clamp ranges: FOV 8–170°, focal 8–400 mm, roll −180–180°, near 0.05–1000 blocks, far
1–100000 blocks (and forced to at least `near + 1`), focus distance 0.2–`far` blocks, f-stop
0.7–64, tilt-shift 0–1, speed 0.05–20.

### Look presets (`presets.blood`)

`LookPreset` fields (defaults = Golden Hour baseline):

| Field | Default | Range (clamp) | Meaning |
|---|---:|---|---|
| `id`, `name` | `""`, `""` | — | slug and human label |
| `category` | `.Featured` | — | `Featured` / `Classics` / `User` |
| `time_hours` | 17.333 | 0..24 | local time of day |
| `sun_elevation_deg` | 20 | −90..90 | sun height override (negative = below horizon) |
| `sun_azimuth_deg` | 250 | 0..360 | sun compass angle |
| `sun_intensity` | 3.4 | 0..20 | key light strength |
| `sun_color_k` | 4200 | 1500..15000 | Kelvin (warm low, cool high) |
| `sun_softness` | 0.35 | 0..2 | penumbra softness |
| `moon_size` | 1.0 | 0.5..4 | moon angular size multiplier (2 = harvest moon) |
| `moon_intensity` | 0.2 | 0..5 | moon key light strength |
| `stars` | 0.0 | 0..1 | night-sky star visibility |
| `exposure` | 0.85 | 0.1..4 | exposure scalar (1 = neutral) |
| `ambient` | 0.55 | 0..4 | hemisphere fill |
| `shadow_strength` | 0.85 | 0..1 | sun shadow darkness |
| `fog` | 0.25 | 0..1 | aerial/distance fog |
| `cloud_cover` | 0.35 | 0..1 | cloud coverage |
| `mist` | 0.0 | 0..1 | low mist band / cloud sea |
| `water_clarity` | 0.85 | 0..1 | water absorption clarity |
| `water_wave` | 0.25 | 0..1 | 0 = mirror-calm, high = open ocean waves |
| `backdrop` | `{ kind: Sky, ... }` | colors 0..1 | `Backdrop { kind, color_a, color_b }` |
| `tilt_shift` | 0.0 | 0..1 | miniature blur strength |
| `bloom` | 0.12 | 0..2 | selective bloom strength |
| `god_rays` | 0.0 | 0..1 | volumetric shaft strength |
| `grain` | 0.08 | 0..1 | film grain |
| `vignette` | 0.12 | 0..1 | lens vignette |
| `saturation` | 1.0 | 0..2 | saturation multiplier |
| `contrast` | 1.02 | 0..2 | contrast multiplier |
| `warmth` | 0.12 | −1..1 | cool ↔ warm shift |
| `weather` | `.Clear` | — | `Clear` / `Snow` / `Rain` |
| `particle_kind` | `.None` | — | `None` / `Dust` / `Snow` / `Petals` / `Sparkles` / `Ash` / `Embers` |
| `particle_density` | 0.0 | 0..1 | ambient particle density |
| `emissive_boost` | 1.0 | 0..5 | multiplier on emissive blocks / neon |
| `dof_fstop` | 4.0 | 0.7..32 | aperture used by DOF / still auto-focus |
| `notes` | `""` | — | one-line description |

`Backdrop` = `{ kind: BackdropKind, color_a, color_b }`, where `BackdropKind` is
`Sky | StudioWhite | Solid | Gradient | Transparent`. `color_a` is the primary/upper color
(Solid fill, gradient top) and `color_b` the secondary/lower color (gradient bottom).

API: `builtin_presets() -> Vec<LookPreset>` (22 in picker order), `default_preset() -> LookPreset`,
`find_preset(presets: [LookPreset], id: str) -> Option<LookPreset>` (returns a copy),
`LookPreset.clamp()`.

### Built-in presets (22)

**Featured (12, modern):**

| id | name | description |
|---|---|---|
| `golden_hour` | Golden Hour | Default: 17:20 late-afternoon sun, physical sky, AgX, restrained selective bloom, PBR water. |
| `clean_daylight` | Clean Daylight | Clear soft noon sky, neutral grade, gentle DOF, no particles. |
| `blue_hour` | Blue Hour | Just after sunset: deep cool blue sky, soft light, first warm windows and lamps. |
| `starry_night` | Starry Night | Clear moonlit night: dense stars, cool ambient, mirror-calm water, glowing windows. |
| `snowfall` | Snowfall | Winter whiteout: falling snow, mist band, soft cold light and warm windows. |
| `snow_spires` | Snow Spires | Cold pale-mauve sky, big soft snow bokeh, mist around peaks, glowing amber doorways and windows. |
| `ocean_aerial` | Ocean Aerial | Clear daylight aerial over open ocean: wave normals and specular glints, natural grade. |
| `mirror_palace` | Mirror Palace | High-key pastel sky, mirror-calm water with clean reflections, warm emissive windows. |
| `diorama_white` | Diorama White | Studio-white product shot: floating build, mist band at the base, soft sun, tilt-shift miniature blur. |
| `golden_aerial` | Golden Aerial | Warm top-down aerial miniature: 3200 K low sun, heavy golden haze and tilt-shift, 85 mm framing. |
| `pastel_dream` | Pastel Dream | High-key lavender-pink close-up: blossom/sparkle particles, macro f/1.4 bokeh, soft low-contrast grade. |
| `moonlit_hub` | Moonlit Hub | Huge full harvest moon, dense stars, teal/purple night grade, boosted neon signs, 24 mm aerial. |

**Classics (10, 2016–2018 recreations):**

| id | name | description |
|---|---|---|
| `vanilla_morning` | Vanilla Morning | Classic bright Minecraft morning: fresh blue sky, crisp shadows, saturated friendly palette. |
| `clear_noon` | Clear Noon | High vanilla noon: deep blue sky, puffy clouds, punchy saturated colors, crisp shadows. |
| `sunset_drama` | Sunset Drama | Bold sunset: low 2600 K sun, violet-to-orange sky, long shadows and strong god rays. |
| `artemis_night` | Artemis Night | Indigo starry night vista: cool ambient against warm lit windows, teal-orange 24 mm grade. |
| `aurora_night` | Aurora Night | Northern-lights night: glowing teal horizon, dense stars, mirror water and drifting sparkles. |
| `dark_peaks` | Dark Peaks | Moody overcast daylight: low exposure, high contrast, bright snow against dark rock, rim-lit break. |
| `winter_overcast` | Winter Overcast | Soft winter overcast for snowy worlds: white sky, diffuse light, light snowfall and mist, cool grade. |
| `neon_night` | Neon Night | Deep teal-black starry backdrop, magenta/green emissives 2.4×, wide bloom, macro 18 mm bokeh. |
| `neon_city` | Neon City | Dusk cyberpunk billboard glow: cyan/magenta grade, floating ash bokeh, wide low angle, vignette. |
| `noir` | Noir | Moonlit overcast, strong low rim backlight, 15 % saturation, high contrast, god rays, heavy grain and vignette. |

## JSON

All wire field names are `snake_case` (identical to the Blood field names). Unit-only enums
encode as strings: `snake_case` variant names, except `Aspect` which uses ratio labels. `Option`
is encoded directly (`null` for `.None`). `f32` uses the shortest round-tripping text. Unknown
object keys are skipped. Duplicate recognized keys and unknown enum variants fail decoding.

### `settings.json` (compact output of `encode_settings` is one line; shown pretty)

```json
{
  "appearance": "system",
  "adapter_index": -1,
  "vsync": true,
  "fps_cap": 0,
  "quality": "high",
  "worker_threads": 0,
  "quick_mode": true,
  "auto_suggest_look": true,
  "coach_marks": true,
  "reopen_last_world": true,
  "language": "en"
}
```

Any subset decodes; missing keys take defaults:

```json
{ "appearance": "dark", "quality": "ultra", "fps_cap": 120 }
```

### `.voxel` scene document (abbreviated example; every field is optional on decode)

```json
{
  "version": 1,
  "world_path": "C:/Worlds/Winter Wonderland",
  "world_fingerprint": "sha256:demo",
  "look": {
    "id": "snow_spires",
    "name": "Snow Spires",
    "category": "featured",
    "time_hours": 16.75,
    "sun_elevation_deg": 14,
    "sun_azimuth_deg": 230,
    "sun_intensity": 1.2,
    "sun_color_k": 6000,
    "sun_softness": 1.6,
    "moon_size": 1,
    "moon_intensity": 0.25,
    "stars": 0.1,
    "exposure": 1,
    "ambient": 0.7,
    "shadow_strength": 0.35,
    "fog": 0.3,
    "cloud_cover": 0.75,
    "mist": 0.7,
    "water_clarity": 0.7,
    "water_wave": 0.05,
    "backdrop": {
      "kind": "gradient",
      "color_a": { "r": 0.47, "g": 0.45, "b": 0.6 },
      "color_b": { "r": 0.82, "g": 0.76, "b": 0.82 }
    },
    "tilt_shift": 0.15,
    "bloom": 0.35,
    "god_rays": 0.1,
    "grain": 0.08,
    "vignette": 0.22,
    "saturation": 0.95,
    "contrast": 1.05,
    "warmth": -0.15,
    "weather": "snow",
    "particle_kind": "snow",
    "particle_density": 0.65,
    "emissive_boost": 2,
    "dof_fstop": 1.8,
    "notes": "Cold pale-mauve sky, big soft snow bokeh, mist around the peaks, glowing amber doorways and windows."
  },
  "camera": {
    "mode": "orbit",
    "pos": { "x": 0, "y": 120, "z": 80 },
    "target": { "x": 0, "y": 64, "z": 0 },
    "fov_deg": 50,
    "focal_mm": 35,
    "roll_deg": 0,
    "near": 0.05,
    "far": 2000,
    "dof_enabled": false,
    "focus_distance": 16,
    "fstop": 4,
    "tilt_shift": 0,
    "speed": 1
  },
  "watermarks": [
    {
      "name": "Logo",
      "kind": "image",
      "enabled": true,
      "anchor": "bottom_right",
      "offset_x_px": -48,
      "offset_y_px": -48,
      "width_pct": 10,
      "rotation_deg": 0,
      "opacity": 1,
      "blend": "normal",
      "tint": null,
      "shadow": true,
      "flip_h": false,
      "flip_v": false,
      "world_plane": false,
      "world_pos": { "x": 0, "y": 0, "z": 0 },
      "world_size_blocks": 4,
      "billboard": true,
      "depth_test": true,
      "emission": false,
      "image_path": "assets/logo.png",
      "text": "",
      "font_family": "Segoe UI",
      "font_size_px": 32,
      "font_weight": 500,
      "color": { "r": 1, "g": 1, "b": 1 },
      "letter_spacing": 0,
      "outline": false
    },
    {
      "name": "Credit",
      "kind": "text",
      "enabled": true,
      "anchor": "bottom_left",
      "offset_x_px": 48,
      "offset_y_px": 48,
      "width_pct": 15,
      "rotation_deg": 0,
      "opacity": 1,
      "blend": "normal",
      "tint": null,
      "shadow": true,
      "flip_h": false,
      "flip_v": false,
      "world_plane": false,
      "world_pos": { "x": 0, "y": 0, "z": 0 },
      "world_size_blocks": 4,
      "billboard": true,
      "depth_test": true,
      "emission": false,
      "image_path": "",
      "text": "WINTER WONDERLAND | BY CARDYCRAFT",
      "font_family": "Segoe UI",
      "font_size_px": 28,
      "font_weight": 600,
      "color": { "r": 0.97, "g": 0.95, "b": 0.9 },
      "letter_spacing": 0,
      "outline": false
    }
  ],
  "frame": {
    "template": "gallery_square",
    "aspect": "1:1",
    "border_inset_pct": 3,
    "border_thickness_pct": 0.45,
    "border_color": { "r": 1, "g": 1, "b": 1 },
    "border_opacity": 1,
    "mat_blur": 0.15,
    "bar_color": { "r": 0, "g": 0, "b": 0 },
    "credits_left": "",
    "credits_right": "",
    "logo_path": "",
    "show_credits": false
  },
  "output": {
    "width": 3840,
    "height": 3840,
    "format": "png",
    "quality": 92,
    "accumulation_samples": 64,
    "transparent_background": false
  },
  "shots": [
    {
      "name": "Poster",
      "camera": {
        "mode": "orbit",
        "pos": { "x": 12.5, "y": 80, "z": 30 },
        "target": { "x": 0, "y": 64, "z": 0 },
        "fov_deg": 50,
        "focal_mm": 35,
        "roll_deg": 0,
        "near": 0.05,
        "far": 2000,
        "dof_enabled": false,
        "focus_distance": 16,
        "fstop": 4,
        "tilt_shift": 0,
        "speed": 1
      },
      "look_id": "snow_spires",
      "frame": {
        "template": "gallery_square",
        "aspect": "1:1",
        "border_inset_pct": 3,
        "border_thickness_pct": 0.45,
        "border_color": { "r": 1, "g": 1, "b": 1 },
        "border_opacity": 1,
        "mat_blur": 0.15,
        "bar_color": { "r": 0, "g": 0, "b": 0 },
        "credits_left": "",
        "credits_right": "",
        "logo_path": "",
        "show_credits": false
      },
      "output": {
        "width": 3840,
        "height": 3840,
        "format": "png",
        "quality": 92,
        "accumulation_samples": 64,
        "transparent_background": false
      },
      "include_watermarks": true
    }
  ],
  "fog_density": 0.4
}
```

`encode_scene` / `decode_scene` specifics:

- `decode_scene` fails `.UnsupportedVersion(v)` when `version != 1` (`SCENE_VERSION`), and
  `.InvalidJson` for malformed JSON, wrong types or unknown enum variants.
- After the version check it clamps the look, camera, every watermark layer, frame, output,
  every shot and `fog_density` in place.
- `encode_scene` writes compact JSON (`std.json.encode<Scene>`).

## `std.Json` behaviour verified by the tests

- **Missing keys use declared defaults.** `std.json.decode` answers an absent key from the
  field's initializer — literals inline, computed defaults (struct literals, `Vec = []`,
  `default_preset()`) by leaving the member to its initializer. So `decode_scene("{}") == Scene {}`
  and `decode_settings("{}") == GlobalSettings {}`; no wrapper or `@std.Json(default: true)`
  annotations were needed.
- **Unknown keys are skipped**; `@std.Json(deny_unknown_fields)` exists but is deliberately
  not used, so documents survive round-tripping through newer builds.
- **Header-level `@std.Json(rename_all: "snake_case")` works on enums**; unit variants encode
  as bare strings (`"orbit"`, `"studio_white"`). `Aspect` uses per-variant `@std.Json(rename:)`
  for ratio labels.
- **`Option<T>` encodes transparently** (value or `null`), not as `{"Some": ...}`.
- **Struct defaults with non-literal initializers work** with the derive (`Backdrop = Backdrop {}`,
  `Vec<WatermarkLayer> = []`, `look: LookPreset = default_preset()`).
- **`@derive(std.Eq)` accepts `f32` fields** (IEEE `==`; no NaN can come from JSON because
  `f32` decoding rejects `null` and non-finite values). `f32` JSON round-trips bit-exactly.

## Decisions and gaps

- **`9:16 @1080` in the brief.** `pixel_size_for(long_edge)` keeps strict long-edge semantics:
  `Vertical9x16.pixel_size_for(1920) == (1080, 1920)` (the 1080p vertical frame), while
  `pixel_size_for(1080) == (608, 1080)`. This is required for `fit_to_aspect` to behave
  consistently for portrait and landscape bases; the brief's "@1080" is read as 1080p
  (long edge 1920).
- **`BackdropKind` naming.** The struct is `Backdrop` and its `kind` field has enum type
  `BackdropKind`. The PLAN also mentions an `Image` backdrop plate; only the five kinds listed
  in the task are modelled (`Sky`, `StudioWhite`, `Solid`, `Gradient`, `Transparent`).
- **`fog_density` on `Scene` and `fog` on `LookPreset`.** Both exist because the brief asks
  for both; `Scene.fog_density` (0..1) is documented as the scene-level override that the
  renderer combines with `look.fog`. The combine rule (max vs multiply) is left to the
  renderer and is a gap to settle there.
- **`fov_deg` and `focal_mm` are independent fields.** The defaults (50° / 35 mm) are the
  values from the plan/UI draft rather than a strict 36 mm-sensor conversion (35 mm on a 36 mm
  sensor is ~54.4° horizontal). Treat `fov_deg` as authoritative for perspective projection and
  `focal_mm` for lens chips and thin-lens/DOF coupling; no automatic coupling helper is provided.
- **Out of scope for this package slice** (listed in PLAN §8.3, to add later): diorama clip
  region, material/emissive override tables, mist band geometry, cloud/water sub-settings,
  finishing stack (filters, adjustments, FX emitters), camera bookmarks/paths, render-region
  and quality overrides, and `Backdrop` image plates. `Scene` is intentionally compact and
  versioned so those can be added as defaulted fields without breaking v1 documents.
- **Watermark layer is one flat struct** (`kind: WatermarkKind` + all image/text/world fields)
  as requested, so the JSON derive stays simple. Unused fields for a kind are preserved but
  ignored by renderers. Not yet modelled: per-layer lock flag, shadow radius/offset/opacity
  (only `shadow: bool`), corner radius/mask, text alignment, and separate yaw/pitch/roll for
  world-plane layers (only `rotation_deg`).
- **Credits** reuse the watermark text styling at render time; `FrameSettings` stores only the
  two text slots, logo path and `show_credits`. `cinema_letterbox()` enables `show_credits`
  by default.
- **Brand lockups** (`brand_lockup(.CornerLogo | .Wordmark | .CenteredTitle, text, logo_path)`)
  return ordinary editable layer groups with sensible 48 px insets; pixel tuning belongs to
  the UI/design pass.
- **Preset tuning is a starting point.** Values follow `docs/art-direction.md` and PLAN §6.4
  (times, temperatures, water/wave mood, weather, particle families, emissive/bloom/grain/
  vignette character); exact numbers should be tuned on the test world at M4.
- **`id`, `name`, `notes`, `credits_*`, `image_path`, `text` are not validated** beyond having
  defaults; empty ids are allowed for user-created in-memory presets/shot names.
