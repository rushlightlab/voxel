# Art direction — learning from the Imagine Creations portfolio

Reference: [Imagine Creations | PORTAFOLIO](https://imgur.com/gallery/imagine-creations-portafolio-dK2uY) (Imgur album
`dK2uY`, 23 items, 2016) — Minecraft commissions and projects rendered with **Cinema 4D + Octane**. This document
records what is in that album and what each signature means for Voxel. The images stay on Imgur; none are copied
into this repo.

The key realization: these are **not** "Minecraft with shaders". They are **studio renders of voxel builds** —
product photography lighting, deliberate backdrops, camera lenses and grading. Voxel's job is to make that
workflow a few sliders instead of an export to another DCC.

## What is in the album

| # | Piece | What it looks like | What it teaches Voxel |
|---|---|---|---|
| 1 | Imagine Creations logo | Brand mark | (not a render) |
| 2 | Portfolio card | Vertical index image | (not a render) |
| 3 | **Scientific Madness** (2560×1440) | Macro wide-angle right inside a sci-fi build: a giant pale block statue looming over a ring of four pillars with glowing **magenta cores** and **green** accent lines; dark teal starry background; purple point lights spilling onto dark blocks; bright white sparkles/particles in the air and foreground bokeh; bottom-right icon + "DROOLIE" wordmark | Emissive blocks as colored lights + bloom; macro DOF with foreground bokeh; dark starry backdrop; atmosphere particles; corner logo lockup |
| 4 | Scientific Madness — white alt (1359×586) | Same build as a top-down-ish diorama on a pure white backdrop with a soft magenta ground glow; pastel, airy | White studio backdrop; soft ground bounce/glow; even when the build is dark, high-key treatment works |
| 5 | **Death Is Coming** (1200×400) | Wide banner: dark winged statue/angel cluster with skulls and a halo, monochrome bone/charcoal palette, strong backlight, volumetric **god rays**, floating dust particles, heavy vignette, shallow focus | Noir grade; god rays; dust motes; rim/back lighting; vignette |
| 6 | **Hub** (1920×1080) | Floating medieval/fantasy island with a red block dragon circling it, pure white backdrop, bright soft sun, mist around the island base, tilt-shift-like blur at the edges | Diorama-on-white archetype: clip region + backdrop + mist band + tilt-shift |
| 7 | **While Time Pass** (1280×720) | Floating island with white/blue modern towers, autumn-orange trees, dense tropical foliage, pale blue-white sky, soft DOF falloff on the near cliff | Same archetype with a pale sky instead of flat white; foliage color variety; near-camera blur |
| 8 | **SkyBlock Lobby** (1920×1080) | Japanese-style pagoda island on white, warm orange-pink grade, shallow DOF blurring the near and far ends, clouds hugging the island | Warm high-key grade; DOF as composition tool |
| 9 | **Artemis** (720×450) | Night vista: indigo/violet starry sky, a classical statue on a pedestal surrounded by dark medieval town and lush trees, warm lit windows, cool blue ambient, wide lens | Night sky + stars; warm emissive windows vs. cool ambient; rich teal-orange grade |
| 10 | **Prision Spawn** (3840×2160) | Top-down aerial over a warm sandstone/market town among dense green canopy: golden-hour light, long soft shadows, golden haze/flare from top-left, tilt-shift miniature feel | Golden-hour aerial; warm haze/grade; tilt-shift; soft GI-like shadows |
| 11 | **Survival Games Lobby** (2500×1250) | Storybook medieval house with a pink dragon, white sky, clean soft daylight, grass field foreground, minimal grade | Clean daylight render; dragon = block-built sculpture (not an entity) |
| 12 | **SkyBlock** (953×536) | Another floating island on white: giant custom tree, "SHOP" sign, warm glowing doorway, clouds at the base, DOF on the lower part | Emissive doorway glow; mist base; white backdrop |
| 13 | **Lost Island** (1280×720) | Moody dark mountain/castle island with jagged peaks, white snow/ice shoreline, brooding sky, deep shadows with bright rim highlights | High-contrast moody daylight; dark rock + snow contrast |
| 14–16 | **HCF Spawn** brochure pieces (1280×720) | (a) top-down aerial of a forested spawn with red/orange terracotta roofs, soft warm light, dense canopy; (b) ground-level view through dark trees toward warm-lit medieval houses; (c) low angle on a huge dragon sculpture above spruce trees against white sky | Multiple camera angles of one build; dense foliage + emissive windows; dramatic low-angle sculpture shot |
| 17–18 | Twitter covers | Wide banner crops with credits | (layout/branding) |
| 19–23 | Skin drawings | 2D character illustrations by a different artist | (not renders) |

## The seven signatures, and how Voxel delivers each

### 1. Diorama on a white studio backdrop
The island "floats" in a featureless white or pale-blue space; clouds wrap the underside; the edges fall out of focus.

- **Backdrop override:** `Studio white` (clipped to white, optional bloom spill + backdrop exposure independent of
  scene exposure), `Solid color`, `Gradient`, `Transparent` (alpha matte for PNG), `Sky`.
- **Diorama clip region:** box / cylinder / column around the build, hard cut, included in culling. A full survival
  world (like the 4,096 × 4,096 test world) is trimmed to the interesting 200 × 200 × 100 block island.
- **Mist band / cloud sea:** noise-modulated volumetric layer positioned at the build's bottom Y, sun-lit, with
  density/thickness/scale/speed controls.
- **Tilt-shift + DOF:** blur the near cliff and far edges, keep the mid band sharp.
- **Ground glow (Scientific Madness alt):** optional colored ambient/ground bounce tint, or an emissive "floor
  glow" from lights below the build.

### 2. Octane-style global illumination
Soft contact shadows, colored bounce, glow spilling from emissives, crevices that darken naturally.

- Real-time: hemisphere sky/ground ambient, GTAO, SSR, emissive local lights, optional SSGI; this reads as "GI-like"
  in motion.
- Stills: **DXR 1.1 path-traced mode** (M7) — the only honest way to match Octane's multi-bounce, area-light and
  soft-shadow quality. Same scene/look settings, different renderer backend, accumulating samples.
- In both: AO must be subtle and light must bounce/bleed; avoid the flat "game engine noon" look.

### 3. Emissive as the hero
Magenta pillar cores, green accent lines, portal swirls, sea lanterns, warm lit windows in dark stone towns.

- Material class `emissive` with per-block color × power table (editable): e.g. `nether_portal` magenta-violet,
  `sea_lantern` cyan, `lantern`/`glowstone`/`torch` warm amber, `end_rod` white, `lava` orange, plus arbitrary
  player-defined overrides (magenta/green concrete won't glow by default, but a "make this block glow" rule can).
- Emissive patches become **colored local lights** (capped list, nearest/most powerful first) + HDR surface emission
  that feeds bloom/glare and (in path-traced mode) real illumination.
- Bloom tuned to be soft and wide; "emissive boost" slider per class.

### 4. Atmosphere in the air
God rays behind statues, dust specks catching light, mist at island bases, clouds with volume.

- Volumetric god rays (radial blur in real time; proper volumetric shadows in path-traced mode).
- **Atmosphere particles:** camera-volume dust/embers/snow bokeh with size range, density, color, brightness,
  drift/turbulence, backlight glow, and DOF coupling (they blur into soft circles when out of focus).
- Mist band, volumetric clouds (coverage, density, thickness, wind, self-shadowing), height fog, aerial haze.
- Weather particles for the winter test world: falling snow with wind.

### 5. Cinematic lens
- Wide dramatic interiors (≈14–18 mm equivalent) with huge foreground bokeh; long-lens dioramas (85–200 mm);
  orthographic/isometric options for map-like shots.
- DOF: auto focus from cursor pick or manual distance, f-stop, focal length coupling, bokeh blades (hex/octagonal
  highlights), max blur, near blur on/off. Near plane down to 0.05 blocks for macro.
- Tilt-shift gradient (position, angle, falloff) for miniature aerials.
- Optional lens flare/streak, chromatic aberration, vignette, film grain.

### 6. Two color worlds
- **Night:** indigo/violet starry sky, cool ambient, warm emissive windows (Artemis) or near-monochrome noir with
  hard backlight and god rays (Death Is Coming).
- **Day:** high-key white/pastel with soft sun (SkyBlock, Hub), clean daylight (Survival Games), warm golden-hour
  aerial with haze (Prision Spawn), moody dark peaks (Lost Island).
- Delivered via look presets + grade (temp/tint, contrast, saturation, shadows/highlights, lift/gamma/gain, LUT),
  tonemapping (AgX/ACES/Filmic) and separate background vs. scene exposure.

### 7. Branding in the corner
- "DROOLIE" icon + wordmark bottom-right; "Antreial" mark + name bottom-right; "Necrosys" small wordmark
  bottom-left; credits line in Twitter covers.
- Watermark layers: `Image`, `Text`, `Brand lockup` presets; anchor grid, offset, size, rotation, opacity, blend
  mode, tint, drop shadow/glow; drag/resize/rotate gizmo in the viewport; screen-space and optional world-space
  plane; composited at final resolution in stills.

## Built-in look presets that recreate these archetypes

| Preset | Inspired by | Key ingredients |
|---|---|---|
| `Diorama White` | Hub, SkyBlock, SkyBlock Lobby, While Time Pass | Backdrop `Studio white`; clip region cylinder; mist band at base; sun elev 55°, soft; clouds subtle; DOF f/2.8 + tilt-shift; bloom low; grade neutral-warm; exposure +0.3 EV; backdrop exposure +1.5 |
| `Neon Night` | Scientific Madness | Time 00:40; backdrop `Solid` deep teal-black + stars; sun off/moon faint; emissive boost 2× (magenta/green lights); bloom high, wide; particles dust motes dense, glow; DOF f/1.4 macro, 18 mm; grade teal shadows + magenta highlights; vignette 0.35 |
| `Noir` | Death Is Coming | Time 21:00; sky moonlit overcast; sun = strong rim backlight; monochrome grade (saturation 15%), high contrast; god rays strong; dust motes medium; DOF f/2; vignette 0.5; grain 0.2 |
| `Golden Aerial` | Prision Spawn | Time 17:30; sun low from behind-left, warm 3200 K, haze 0.6; heavy tilt-shift, long lens 85 mm; warm grade; bloom medium; god rays low |
| `Artemis Night` | Artemis | Time 22:30; indigo sky with stars; cool ambient; warm emissive boost on lanterns; fog 0.15; bloom medium; wide 24 mm; grade teal-orange |
| `Dark Peaks` | Lost Island | Time 15:00; overcast dramatic sky; low exposure; high contrast; snow bright, rock dark; light rim from sun break |
| `Clean Daylight` | Survival Games, Winter Wonderland test shots | Clear noon sky; soft shadows; neutral grade; gentle DOF; no particles |
| `Winter Overcast` / `Snowfall` | (for the CardyCraft winter world) | Overcast white sky; soft diffuse sun; falling snow + mist; cool grade; water partly icy |

Exact numbers will be tuned on the test world once M4 exists; these are the starting points.

## Notes for the test world

The CardyCraft world is a full wilderness/survival map with ocean, snowy plains/taiga, caves, and scattered builds
(concrete, glass, prismarine, quartz, lanterns, etc.) — not an isolated lobby build. To reproduce the portfolio
workflow on it:

1. Fly/orbit to a build or landscape you like.
2. Set a **clip region** (e.g. cylinder radius 120 blocks centered on it, Y from build base to top + 20).
3. Choose `Diorama White` (or `Golden Aerial` / `Snowfall`), nudge the sun, add the watermark lockup, render.

The same world also gives us the opposite test: full-frame cinematic vistas with no backdrop (the `Golden Hour` /
`Winter Overcast` presets), which the portfolio's "Artemis" and "HCF" ground-level shots point toward.
