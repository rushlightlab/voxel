# Art direction — learning from the C4D + Octane portfolios

References — two Imgur albums of Minecraft work rendered with **Cinema 4D + Octane**:

1. [Imagine Creations | PORTAFOLIO](https://imgur.com/gallery/imagine-creations-portafolio-dK2uY) — album `dK2uY`,
   23 items, 2016 (commissions and projects; 14 Minecraft pieces + logo, covers, drawings).
2. [Cmelvard Creations — Render Portfolio — 2018](https://imgur.com/a/cmelvard-creations-render-portfolio-2018-yJCP3)
   — album `yJCP3`, 23 items, 2018 (a curated "finished card" portfolio: square frames, letterboxed banners,
   credits, neon signage, snow, mirror water).

This document records what is in both albums and what each signature means for Voxel. The images stay on Imgur;
none are copied into this repo.

The key realization: these are **not** "Minecraft with shaders". They are **studio renders of voxel builds** —
product photography lighting, deliberate backdrops, camera lenses, grading and presentation framing. Voxel's job is
to make that workflow a few sliders (or one Recipe card) instead of an export to another DCC.

> **These albums are the reference *language*, not our default aesthetic.** Voxel's first-launch default is
> **`Golden Hour` (Modern)** — our own 2026 take: crisp, natural, AgX-graded, selective bloom, PBR water, micro-PBR
> detail (spec in [PLAN.md §1.2–1.3, §6.4](PLAN.md)). The 2016–2018 looks (pastel bloom, heavy tilt-shift, mirror
> water, neon, framed cards, hand-painted sparks/leaks) stay available as **Classics**, **Featured** looks,
> **camera filters** and **Recipes** — one click away.

## What we keep, what we modernize

| Keep (the soul) | Modernize (the craft, 2026 defaults) |
|---|---|
| Studio diorama on white with mist around the base | Clean whites and controlled highlight rolloff instead of global bloom wash |
| Emissive blocks as storytelling (neon cores, lit windows, glowing signs) | Selective bloom only on real HDR emitters; emissives act as colored local lights/area lights |
| Dramatic light: god rays, rim light, huge full moon | Physical sky + sun color temperature + soft penumbra; volumetric effects with restraint |
| Snow with warm windows; mirror water; ocean glints; pastel portraits | PBR water (SSR + planar + absorption + caustics), subsurface snow/leaves, micro-PBR normals on everything |
| Gallery-square cards and letterboxed banners with credits + mark | Full 2026 format set (1:1, 4:5, 3:2, 16:9, 2.39:1, 9:16), 4K/8K, HDR/EXR, everything in-app |
| One strong idea per image, clearly composed | Crisp focal plane by default; DOF/tilt-shift only with intent; natural filmic color over pastel clichés |
| — | New Minecraft material families (copper patina, amethyst, tinted glass, candles, sculk, froglights, cherry petals, pale oak/resin, tuff/deepslate/calcite…) and terrain-friendly looks |

The albums are organized below as they were seen; the presets/recipes derived from them are listed at the end.

## Album 1 — Imagine Creations | PORTAFOLIO (2016, `dK2uY`)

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

## Album 2 — Cmelvard Creations — Render Portfolio — 2018 (`yJCP3`)

23 curated pieces from 2017–2018. Nearly every image is a finished "card": either a 1:1 square with a thin white
inner border, or a 2.39:1 / 16:9 letterboxed banner with black bars and credits. The subject matter matures from
dioramas into poster shots, character portraits and multi-city hubs.

| # | Hash | Piece (as seen) | What it adds |
|---|---|---|---|
| 1 | `irJpMR4` | Square, thin white inner frame: bust of a block figure with a white antler crown, foliage dress, yellow flower/moon, lavender-white sky, floating sparkles, heavy foreground bokeh | Pastel high-key portrait; sparkle/petal particles; framed-square presentation; extreme DOF |
| 2 | `4yKQgPB` | Square framed, dark maroon: horned block character with **glowing white eyes** holding a **neon-magenta blossom branch** | Emissive neon branch + glowing eyes; dark backdrop; glow bleeding over the inner frame |
| 3 | `L4Ex4sB` | Square framed pastel town with sakura trees and warm lit windows, blurred foreground | Pink dreamy grade; foreground bokeh framing |
| 4 | `Lc7ypvP` | Square framed floating castle with golden domes, lime glowing doorway/windows, teal pines, pale sky, **green light reflected in water below** | Emissive spill reflecting in water; mist-wrapped floating island |
| 5 | `Hv2r8g0` | Square framed sky island with a winged angel statue, glowing purple blossoms, flying birds, bright cloudscape | High-key heavenly backdrop with clouds; glowing accents |
| 6 | `PInX0n7` | Square framed colorful lobby: block signs "PARTY GAMES", "Splatter", "Creative", "Arcade", giant block camel, neon text | Many colored emissive signs together; playful bright grade |
| 7 | `FdYstrN` | Letterboxed banner on a pale horizon: neon sci-fi city island (cyan/purple/pink light bands, spire beacon) and a giant statue with a glowing pink core, standing on **dark reflective water**; credits "ASGARDIA \| BY TURNP_NOSE" + `cmelvard - 2017` | Poster diorama on water with mirror reflections + neon; credits bar |
| 8 | `pit6BYC` | Square on a **mustard-yellow graphic backdrop**: white classical building with blue windows, blossom branch, brick chimney, a **cutaway ocean cube** with fish and plants below, cloud sprites | Graphic color backdrop; cutaway/section "tank" look; 2D composite plates |
| 9 | `NfnmRZK` | Square framed fantasy palace with red-gold onion domes on calm water, dragon silhouette at right, sailing ship | Photoreal castle + **mirror water** + dark foreground silhouette |
| 10 | `p6G2aNT` | Square framed winter mountainside: **falling snow with big soft bokeh flakes**, white peaks, a tower with warm glowing windows and a large glowing yellow orb door, cloud mist | Snow particles + warm emissives against a cold sky — the closest reference for the CardyCraft winter world |
| 11 | `Sx1L0Dw` | Square framed aerial of a small island (ruined castle, pines, beach) in **rippling ocean with specular glints**, soft daylight | Realistic open-water waves/glints; natural soft grade |
| 12 | `eJLqtpa` | Square: classical domed rotunda on a stone platform in the sea, bright blue sky with cumulus, warm low sun, glowing yellow interior, water reflections | Crisp daylight + glowing interior + volumetric cumulus |
| 13 | `9CHaKsI` | Letterboxed: snowy ridge with a Tibetan-style monastery, snow-laden pines, white sky, warm orange windows; "SUMADHA MONASTERY \| BY SAPHIRE STUDIOS" | Cold overcast winter grade + warm windows; letterbox credits |
| 14 | `xftvtAY` | Letterboxed: monumental statue with a radiating **sunburst halo** among dark roots, flanked by white spires, **mirror-flat water**, sepia monochrome grade | High-art monochrome; sunburst beams; mirror reflections |
| 15 | `CyNZKap` | Letterboxed night: deep-blue starry sky, three radiant **golden figures** with sunburst beams atop a gold/red structure, golden sparks, tall torch poles; "VIRTUOSO \| BY LMAOKI" | Night gold-on-blue palette; radiant emissive figures; spark particles |
| 16 | `7JMYyXj` | Oblique aerial of a fantasy temple-mountain city with blue domes, waterfalls and turquoise pools; heavy **tilt-shift** miniature blur; white sky; "CMELVARD" mark bottom-right | Tilt-shift aerial; wordmark watermark |
| 17 | `DE1Nc1w` | Letterboxed: white palace/towers on rocky islands with **mirror water reflections**, pure white blown-out sky, warm glowing lamps | White studio backdrop + water floor + warm lights |
| 18 | `78nVPW8` | Letterboxed: symmetrical classical palace with glowing white windows on warm peach stone, **dark reflective water foreground**, pastel sky | Architectural symmetry; glowing windows reflecting in dark water |
| 19 | `1hx5e66` | Night aerial hub: **huge bright full moon**, dense stars, forested fortress with purple glow, a giant dark block beast statue, flying dragons, glowing orange "MINELEX" block sign, glowing portal; teal/green vs. purple night palette | Full-moon night; neon block sign; rich night grade; many emissive accents |
| 20 | `ANaWmxd` | Whimsical "Arcade" block sculpture (cactus, skull pot, arcade buttons) on puffy clouds under a bright sky, green block title; "PARTY ZONE \| BY SUMMY" | Bright whimsical product shot; cloud floor |
| 21 | `3SHpOQc` | Low-angle cyberpunk city: giant magenta/cyan billboard, purple towers, glowing "SPIN TO WIN" sign, **floating ash/dust bokeh**, near silhouette | Neon billboard hero; particle bokeh; wide-angle drama |
| 22 | `q43egDl` | High-key white/gold palace with a long bridge, hanging vines, a **glowing cyan orb**, bright sky, crisp sun, foreground leaves | Grand high-key architecture; glowing orb accent |
| 23 | `eQGIcaI` | Letterboxed dusk: green hills, village, round trees, a glowing yellow "MINEPLEX" block sign with crown, stone plaza with lamp posts; **strong shallow DOF** (foreground and background blurred, sign sharp); pastel purple-pink grade | Tilt-shift-style DOF; glowing block sign as focal point; dusk pastel grade |

## The signatures, and how Voxel delivers each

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
  bottom-left; credits lines in Twitter covers.
- 2018 album: the **cmelvard** face mark + wordmark bottom-right ("cmelvard - 2017 / 2018"), usually on the black
  letterbox bar; bottom-left credit "TITLE | BY BUILDER" / "NAME | BY AUTHOR".
- Watermark layers: `Image`, `Text`, `Brand lockup` presets; anchor grid, offset, size, rotation, opacity, blend
  mode, tint, drop shadow/glow; drag/resize/rotate gizmo in the viewport; screen-space and optional world-space
  plane; composited at final resolution in stills.

### 8. Water as a scene element
- **Open water** (*Sx1L0Dw* ocean aerial, *eJLqtpa* rotunda): visible wave normal detail, specular glints,
  deep blue-green body, slight foam at shorelines.
- **Mirror-calm water** (*FdYstrN*, *NfnmRZK*, *xftvtAY*, *DE1Nc1w*, *78nVPW8*): near-perfect reflections of buildings,
  neon and lights — the classic "diorama standing in still water" look.
- Voxel: water material has two mood presets — `Ocean` (procedural wave normals + glints, optional vertex swell)
  and `Mirror calm` (planar reflection for water blocks, low roughness, near-zero waves) — plus SSR for all water.
  Emissive blocks reflect in water too (SSR + planar), which is what sells pieces 4, 7 and 18.

### 9. Presentation frames, letterbox and credits
The 2018 portfolio is as much about **framing** as rendering:
- **Gallery square** (1, 2, 3, 4, 5, 6, 9, 10, 11): 1:1 crop with a thin white **inner border line** inset from the
  edge (and often a soft outer mat/blur), so the image reads as a framed print.
- **Cinema letterbox** (7, 13, 14, 15, 17, 18, 21, 23): wide 2.39:1 crop with black bars; credits sit on the bar.
- **Credits strip**: left slot = piece title + "by author"; right slot = brand mark + year.
- Voxel: an **Output Frame** section (also shown as a non-destructive guide overlay in the viewport, never baked
  into the scene lighting): aspect presets (1:1, 4:5, 3:2, 16:9, 2.39:1, 9:16), `Gallery border` (inset, thickness,
  color, inner margin, optional outer mat blur), `Letterbox` bars, and `Credits` text slots that auto-place on the
  bar/safe area. Saved as part of a shot, so a look can be exported as a square card, a 16:9 still and a banner
  without touching the scene.

### 10. Finishing — the "Photoshop layer" (camera filters, lights & sparks)
The Octane frame was never the final image: lights, sparks, glows and leaks were painted in afterwards, and hue,
curves, grain and camera-style grades were added in Photoshop. That is exactly where a lot of the "wow" came from —
and exactly what Voxel should own natively, non-destructively and in real time:

- **Camera filters (finishing grades):** film-style looks defined by a tone curve + split tone + optional halation,
  Pro-Mist glow, grain and vignette, applied as one editable layer with a strength slider:
  `Natural` (default, no-op), `Golden Warm`, `Portrait 400` (warm daylight portrait film), `Tungsten 800`
  (cool shadows + red-orange halation — the neon-night film), `Vivid` (punchy Velvia-style greens/blues),
  `Mono Classic` (B&W, optional red/green filter), `Pastel Dream` (lifted pastel bloom), `Teal & Orange`, `Noir`,
  `Pro-Mist` (soft highlight diffusion), `Vintage 90s` (faded, warm-green, grain, light leaks baked in), plus user
  `.cube` LUTs.
- **Photoshop-grade adjustments as layers:** Exposure/Contrast, White Balance, Curves (RGB + per-channel),
  **Color Mixer HSL** (8 ranges × hue/sat/lum — the "hue" slider done properly), Split Toning /
  Lift-Gamma-Gain wheels, Vibrance & Saturation, B&W mix, Clarity / Dehaze / Sharpen.
- **Lights & sparks as real 3D FX emitters** (not flat paint): `Sparks` (ember burst, campfire sparks, magic
  sparkles, welding spray — gravity, turbulence, streaks, color ramp over life), `Floating lights / fireflies /
  orbs` (drift + blink, turning into bokeh discs through the DOF), plus the ambient dust/petal/snow/ash particles.
  Because they live in the scene they occlude, get blurred, light the fog and bloom naturally — better than what
  painting in Photoshop could do.
- **Lens & film effects:** halation (red-orange highlight halo), Pro-Mist/diffusion, lens flare with ghosts and
  streaks, star filter (4/6/8-point sparkle on bright points), anamorphic streak, chromatic aberration, lens
  distortion, light leaks (procedural colored blobs, Screen), lens dirt, dust & scratches, bokeh overlay, film
  grain, vignette — all stacked, reorderable, toggleable, and rendered at final resolution.
- **Overlay images:** any PNG/JPG (pre-made flare, leak, sparkle sheet) with blend mode + transform for the
  classic Photoshop compositing trick.
- **Easy access:** Quick bar `Filter ▾` and `FX +` menus; full layer stack lives in Studio → **Finishing**.

## Built-in look presets that recreate these archetypes

22 built-in looks (plus user presets): the seven portfolio-derived looks below, plus the everyday time/sky variants
(`Clear Noon`, `Vanilla Morning`, `Golden Hour`, `Sunset Drama`, `Blue Hour`, `Starry Night`, `Aurora Night`).
Starting points for tuning on the test world at M4:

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
| `Snow Spires` | p6G2aNT (winter tower), 9CHaKsI (monastery) | Cold overcast sky, pale mauve; **falling snow with big soft bokeh flakes**; warm emissive boost on windows/doorways (yellow/amber); mist band around peaks; cool grade, warm highlights; soft sun or moon fill |
| `Moonlit Hub` | 1hx5e66 (MINELEX night) | Time 23:30; **huge full moon** (size 2×, strong glow, cool key light + moon shadows); dense stars; deep blue/teal grade with purple accents; neon/emissive boost on block signs; light fog; 24 mm aerial |
| `Neon City` | 3SHpOQc (billboard low-angle), FdYstrN (Asgardia) | Blue-hour/dusk sky; billboard emissive boost + high bloom; **ash/dust bokeh particles**; wide 16–18 mm low angle; cyan/magenta grade; vignette; light chroma |
| `Ocean Aerial` | Sx1L0Dw (island in ocean), eJLqtpa (rotunda) | Clear daylight; water mood `Ocean` (wave normals + glints); natural grade, mild contrast; 35–50 mm aerial/3-quarter; gentle DOF |
| `Mirror Palace` | DE1Nc1w, 78nVPW8, NfnmRZK | High-key white backdrop or pastel sky; water mood `Mirror calm`; warm emissive windows + interior lights; 50–85 mm architectural symmetry; subtle reflections, low bloom |
| `Pastel Dream` | irJpMR4, 4yKQgPB, L4Ex4sB | High-key lavender/pastel backdrop or soft sky; blossom/sparkle particles; macro DOF f/1.2–1.8 with big foreground bokeh; soft bloom; pastel low-contrast grade; 85 mm close-up |

**Frame templates** (independent of look presets, applied at output): `Gallery Square` (1:1, inset white border ~3%,
optional outer mat), `Cinema Letterbox` (2.39:1 bars + credits), `Clean Full-bleed`.

Exact numbers will be tuned on the test world once M4 exists; these are the starting points.

## Notes for the test world

The CardyCraft world is a full wilderness/survival map with ocean, snowy plains/taiga, caves, and scattered builds
(concrete, glass, prismarine, quartz, lanterns, etc.) — not an isolated lobby build. To reproduce the portfolio
workflow on it:

1. Fly/orbit to a build or landscape you like.
2. Set a **clip region** (e.g. cylinder radius 120 blocks centered on it, Y from build base to top + 20).
3. Choose `Diorama White` (or `Golden Aerial` / `Snow Spires`), nudge the sun, add the watermark lockup, pick a
   frame template (`Gallery Square` or `Cinema Letterbox`), render.

The same world also gives us the opposite test: full-frame cinematic vistas with no backdrop (the `Golden Hour` /
`Winter Overcast` presets), which the portfolio's "Artemis" and "HCF" ground-level shots point toward. And because
CardyCraft has snowy taiga/plains, frozen rivers and ocean, it is the natural test bed for `Snow Spires`,
`Ocean Aerial` and `Mirror Palace` (frozen water reads as ice; open water where present).
