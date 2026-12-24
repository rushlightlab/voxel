# mcdata

Minecraft Java Edition asset pipeline core (M2): stacked resource-pack sources (folder / client
jar / in-memory), a dense block-state interning registry, blockstate JSON resolution, and block
model baking to quads.

Pure Blood. Filesystem access is capability-gated with `needs { std.sys.Fs }`; the package
dependencies are the first-party `zip` reader and `image` PNG decoder
(`Dep { name: "zip", source: .Blood }`, `Dep { name: "image", source: .Blood }`).

## Pack sources

```blood
let pack = Pack.from_folder("C:/packs/extracted")
let jar  = Pack.from_jar(jar_bytes)           // Result<Pack, PackError>
let pack = Pack.from_folder("...")
pack.push_jar(jar_bytes)                      // later sources override earlier ones
pack.add_memory("blockstates/stone.json", bytes)
```

`Pack` is an ordered stack; lookups search the last source first. Sources:

- `PackSource.Folder { root }` — a pack root containing `assets/<namespace>/...`.
- `PackSource.Zip { archive }` — a parsed jar/resource-pack zip. Opening indexes the archive once
  through `zip.Archive`'s central-directory name table; lookups call `Archive.find` +
  `Archive.bytes_at`, never scanning the 22k jar entries. The jar loader uses generous zip
  options (`zip_options()`: up to 131,072 entries, 1 GiB archive/aggregate), because the default
  `zip` limits are below a vanilla client jar's entry count.
- `PackSource.Memory { files }` — full pack paths to bytes (fixtures/tests).

Lookup API (all `needs { std.sys.Fs }` because a folder source may be present):

- `pack.read_raw(full_path)` — full pack path `assets/<ns>/...`.
- `pack.read_asset(ns, asset_path)` — `assets/<ns>/<asset_path>`; empty namespace = `minecraft`.
- `pack.read(asset_path)` — shorthand for minecraft: `"blockstates/stone.json"`,
  `"models/block/cube_all.json"`, `"textures/block/stone.png"`.
- `pack.read_texture(texture_name)` — reads the PNG for a `BakedQuad.texture` name
  (`"block/stone"` or `"mymod:block/custom"`).
- `pack.list_paths(prefix)` — unique full pack paths (`"assets/..."`, `"data/..."`) starting with
  `prefix`, first-seen order across the stack. `Zip` sources enumerate their central directory,
  `Memory` sources enumerate their keys, and `Folder` sources walk the matching directory on disk
  via `std.sys.Fs` (missing/unreadable folders are skipped).
- `pack.list_assets(ns, prefix)` — `list_paths("assets/<ns>/<prefix>")`; returns full pack paths
  suitable for `read_raw` (`""` namespace = `minecraft`).

Missing assets and unreadable/corrupt zip entries return `None`. `add_memory` takes asset-relative
paths (`"blockstates/stone.json"` → `assets/minecraft/...`) or full pack paths starting with
`assets/` or `data/`.

## Block-state registry

A state is `BlockState { name, properties }` where `name` is canonical `namespace:path`
(`stone` normalizes to `minecraft:stone`) and `properties: Vec<Property>` is sorted by key.
`parse_properties("type=bottom,facing=north")` parses and sorts property strings.

`BlockStateRegistry` interns `(name, sorted properties)` to dense `u32` ids:

- `registry.intern(name, properties) -> u32`
- `registry.intern_state(state) -> u32`
- `registry.lookup(name, properties) -> Option<u32>`
- `registry.len()`, `registry.get_view(id)`, `registry.get(id)` (cloned)

Duplicate property orders return the same id; ids are assigned in first-seen order.
Hot paths avoid redundant clones/sorts: already-sorted properties skip the clone+sort in
`properties_key` / `BlockState.key` / `BlockState.new`, `parse_properties` sorts its result in
place, `BlockState.namespace`/`path` slice without calling `split_name`, and `intern` moves its
freshly built state into the registry instead of cloning it again.

## Blockstate JSON resolution

`resolve_models(pack, state) -> Vec<ModelRef>` and `resolve_model(pack, state) -> Option<ModelRef>`
read `assets/<ns>/blockstates/<path>.json`:

- **`variants`**: keys are canonicalized by sorting properties (`axis=x,type=oak` and
  `type=oak,axis=x` match the same state). A variant value may be a model string, a model object,
  or a weighted-variant array (the first entry is used). Exact match wins; if none matches the
  `""` variant is used, else the block-named model `block/<block path>`.
- **`multipart`**: every part whose `when` matches contributes its first `apply` model;
  `bake_state` unions the quads of all matching parts. Supported `when` forms: `"prop=value"`
  string (comma-separated pairs are AND), a list (AND), a plain object (AND of key/value pairs),
  `{"AND": [...]}`, and `{"OR": [...]}` (entries may be objects or lists-of-conditions, the
  latter being AND). Missing `when` always applies.
- **Variant / `apply` rotation:** model objects (variant values or multipart `apply`) accept
  `"x"`, `"y"`, `"z"` (degrees, normalized to the nearest multiple of 90) and `"uvlock"`
  (bool, default false). They are stored as `ModelRot { x, y, z, uvlock }` on
  `ResolvedModel { model, rot }`; `resolve_model_entries[_cached]` returns these, while
  `resolve_models[_cached]` / `resolve_model[_cached]` keep their original `ModelRef` API
  (rotation omitted).
- Unknown/extra state properties never error: exact variants miss and fall back as above;
  condition checks for missing properties evaluate false.
- A missing (or unparseable) blockstate file returns `None` from `resolve_model` / `bake_state`
  and an empty list from `resolve_models`.

`ModelRef { ns, path }` parses `"minecraft:block/stone"` or `"block/stone"` (namespace defaults
to `minecraft`); `canonical()` returns `"ns:path"`.

## Model baking

`bake_model(pack, model_ref) -> Option<BakedModel>` loads `assets/<ns>/models/<path>.json` and
walks `parent` upward child → parent:

- Depth is capped at `MODEL_DEPTH_CAP` (32); a repeated model ref (cycle) or a missing/non-JSON
  parent stops the chain gracefully. A missing/unparseable root returns `None`.
- Terminal parents without files (`builtin/generated`, `item/generated`, `builtin/entity`) just
  end the chain; if no elements were found the result is a valid empty `BakedModel`.
- `textures` maps merge child-over-parent (first map value seen from child wins). Face texture
  strings beginning with `#var` follow chains of up to 16 references through the merged map.
  Resolved texture names have only the default `minecraft:` prefix stripped (`block/stone`);
  other namespaces stay qualified (`mymod:block/foo`). Unresolved references are kept as-is.
- The nearest model in the chain that declares `elements` supplies them (child overrides parent;
  a parent's elements are inherited when the child has no `elements`).
- Element cubes: `from`/`to` in 1/16-block JSON units, optional `rotation`
  `{ origin, axis: x|y|z, angle, rescale }`, `faces` keyed by `down|up|north|south|west|east`.
  Each face parses `texture` (required), optional `uv` `[u1,v1,u2,v2]` in 0..16 units, optional
  `cullface`, optional `tintindex` (default -1), and optional UV `rotation` (0/90/180/270; other
  values round to the nearest 90).

`bake_state(pack, state) -> Option<BakedModel>` resolves blockstate → model(s) → quads: variants
use the primary model; multipart unions every matching part; if matched model files are missing
the block-named model `block/<path>` is tried as a last resort. A missing blockstate returns
`None`. Each resolved model part is baked once and then rotated by its variant/apply `ModelRot`
(see below).

### BakeCache

`BakeCache` memoizes parsed blockstate JSON (`ns:path`), parsed raw model JSON (`ns:path`),
baked `BakedModel` quads (`ns:path`), rotated models keyed by `(model ref, x, y, z, uvlock)` and
baked state results (`BlockState.key()`), plus a per-model resolved `#var` texture-ref table used
while baking. Share one cache across a whole registry bake so shared parent chains/models are
parsed and baked once and repeated variant rotations (stairs/logs/furnaces/doors) reuse one
rotated quad set:

- `let cache = BakeCache.new()`
- `bake_model_cached(pack, model_ref, mut cache) -> Option<BakedModel>`
- `resolve_model_entries_cached(pack, state, mut cache) -> Vec<ResolvedModel>`
- `resolve_models_cached(pack, state, mut cache) -> Vec<ModelRef>`
- `resolve_model_cached(pack, state, mut cache) -> Option<ModelRef>`
- `bake_state_cached(pack, state, mut cache) -> Option<BakedModel>`
- `append_model_rotated_cached(pack, model_ref, rot, mut cache, mut quads) -> bool` — appends the
  rotated (and uvlock-adjusted) quads for one resolved model part, memoized in the cache.
- `bake_state_subset_fallback_cached(pack, state, mut cache) -> Option<BakedModel>` — legacy
  compatible variant-property subset fallback for blockstates whose variant keys omit extra
  world properties (called after an exact bake miss; uses parsed variants + cached model
  availability in O(#variants) instead of enumerating up to 2^n property subsets, preserving the
  descending-bitmask chosen model). Multipart blockstates are monotone under property dropping,
  so a failed exact bake implies all subsets fail; duplicate-key exotic states fall back to the
  literal loop.
- `BakeCache.cached_{blockstate,raw_model,model,rotated_model,state}_count(cache)` for
  diagnostics/tests.

Existing `bake_model` / `resolve_models` / `resolve_model` / `bake_state` signatures are
unchanged and use a fresh cache internally. `resolve_texture_ref` uses fixed 16-slot scratch
cycle tracking (no per-call heap `Map`), and face `#var` lookups are memoized per model bake.

### Output layout

`BakedModel { quads: Vec<BakedQuad> }`; each quad is one face (4 vertices, 6 implicit triangles
`0-1-2, 0-2-3`):

```
BakedQuad {
    positions: [f32; 12]   // 4 vertices * (x,y,z), BLOCK units (JSON / 16); may exceed 0..1
    normal:    [f32; 3]    // unit outward normal after element rotation
    face:      u8          // 0=down, 1=up, 2=north, 3=south, 4=west, 5=east
    cullface:  Option<u8>  // same face ids, when JSON cullface is present
    uv:        [f32; 8]    // 4 vertices * (u,v), normalized 0..1 (may be outside for explicit UV)
    texture:   str         // e.g. "block/stone"
    tintindex: i32         // -1 when absent
    uv_rotation: u16       // 0/90/180/270 parsed from the face (also applied to uv)
}
```

**Winding:** vertices are counter-clockwise when viewed from outside the face in a right-handed
coordinate system (+X east, +Y up, +Z south), so `(v1 - v0) × (v2 - v0)` equals `normal`.
Per-face vertex order (model units before rotation):

- down  (`-Y`): `(x1,z1), (x2,z1), (x2,z2), (x1,z2)` at `y1`
- up    (`+Y`): `(x1,z1), (x1,z2), (x2,z2), (x2,z1)` at `y2`
- north (`-Z`): `(x2,y1), (x1,y1), (x1,y2), (x2,y2)` at `z1`
- south (`+Z`): `(x1,y1), (x2,y1), (x2,y2), (x1,y2)` at `z2`
- west  (`-X`): `(z1,y1), (z2,y1), (z2,y2), (z1,y2)` at `x1`
- east  (`+X`): `(z2,y1), (z1,y1), (z1,y2), (z2,y2)` at `x2`

**Default UVs:** when `uv` is absent, `default_uv_rect(face, from, to)` returns a normalized
`[u1,v1,u2,v2]` rect from the element coordinates in 0..16 units (x1,y1,z1 = from; x2,y2,z2 = to):

| face  | u1       | v1       | u2       | v2       |
|-------|----------|----------|----------|----------|
| down  | x1       | 16 - z2  | x2       | 16 - z1  |
| up    | x1       | z1       | x2       | z2       |
| north | 16 - x2  | 16 - y2  | 16 - x1  | 16 - y1  |
| south | x1       | 16 - y2  | x2       | 16 - y1  |
| west  | z1       | 16 - y2  | z2       | 16 - y1  |
| east  | 16 - z2  | 16 - y2  | 16 - z1  | 16 - y1  |

Per-vertex UVs interpolate the rect (explicit or default) using each face's natural `(s,t)`
coordinates, so explicit `uv` values with reversed endpoints flip the texture. Face `rotation`
then rotates UVs clockwise around the rect center (90: `(du,dv) -> (-dv,du)`).

**Element rotation:** right-handed rotation about `axis` through `origin`. Positive angles follow
the right-hand rule:
- x: `y' = y c - z s`, `z' = y s + z c`
- y: `x' = x c + z s`, `z' = -x s + z c`
- z: `x' = x c - y s`, `y' = x s + y c`

Positions rotate about `origin`; normals rotate without translation. With `"rescale": true`,
each local axis is first scaled about `origin` by vanilla's factor `1 / max(|x|,|y|,|z|)` of the
axis unit vector transformed by the rotation matrix (`R * S`): for element angles in ±45° this is
`1 / cos(angle)` on the two axes perpendicular to the rotation axis and `1` on the rotation axis
(and for 90° multiples), so 22.5°/45° cross-plant elements keep their intended visible size
instead of shrinking by `cos(angle)`.

**Blockstate rotation (`ModelRot`):** applied to baked quads around the block center
(0.5, 0.5, 0.5 in block units), exact integer quarter turns:
1. `x` around `+X` right-handed (`x=90`: up → south; `x=180` flips up/down and north/south);
2. `-y` around `+Y` right-handed (`y=90`: north → east, matching vanilla `BlockModelRotation`;
   stairs/logs/furnaces/doors line up);
3. `z` around `+Z` right-handed (extension; vanilla Java blockstates only use x/y — none in
   1.20.4 use `z`).

Vertex positions and normals rotate (`normal' = M * normal`, preserving tilted element-rotation
normals); `face` and `cullface` ids rotate with the quad's direction so mesher culling and AO
tables stay consistent; winding stays outward-CCW. When `uvlock` is true, the quad's UVs are
additionally rotated around the texture center (0.5, 0.5) by 0/90/180/270° so textures stay
aligned to world axes (vanilla `setupUvLock` / `ModelRotation.reverse(face)`; 90° clockwise is
`(du,dv) -> (-dv,du)`). When false, UVs stay attached to vertices and rotate with the model.
Vertical faces under a pure `y` rotation need no UV rotation; top/bottom faces rotate with the
block so uvlock counter-rotates them, and `x=180` flips vertical faces 180°.

**Texture helpers:** `texture_path("block/stone") == "textures/block/stone.png"`;
`texture_asset_path("mymod:block/custom") == "assets/mymod/textures/block/custom.png"`.

## Tints and biome colormaps

`tint.blood` resolves `tintindex ≥ 0` colors for grass, foliage and water. All colors are packed
`0x00RRGGBB` (bits 16–23 red, 8–15 green, 0–7 blue; alpha unused). `rgb_parts(color) -> (r,g,b)`,
`rgba_parts(color) -> [r,g,b,255]` (for RGBA8 vertex tints) and `pack_rgb(r,g,b) -> u32` convert.

```blood
let tints = Tints.from_pack(pack)          // needs { std.sys.Fs }
tints.grass("minecraft:plains")            // 0x91BD59 (or colormap value)
tints.foliage("snowy_taiga")               // 0x60A17B
tints.water("minecraft:swamp")             // 0x617B64
tints.water("minecraft:plains")            // 0x3F76E4
Tints.flat()                               // no pack: flat fallbacks only
```

- **Colormaps:** `textures/colormap/grass.png` and `textures/colormap/foliage.png` are decoded to
  straight RGBA8 through `pkg/image` (`decode_colormap(png) -> Option<Colormap>`). Sampling uses
  vanilla coordinates: `x = clamp(trunc((1 - temperature) * 255), 0, 255)` and
  `y = clamp(trunc((1 - downfall * temperature) * 255), 0, 255)` (`colormap_x`,
  `colormap_y`, `Colormap.sample`); `(x, y)` is the pixel with origin top-left. Colormaps larger
  than 256×256 are sampled by nearest proportional index.
- **Biome table:** `BiomeTable.from_pack(pack)` parses every direct child
  `data/minecraft/worldgen/biome/<id>.json` into `BiomeClimate { temperature, downfall,
  grass_color, foliage_color, water_color }` keyed by `minecraft:<id>` (`parse_biome_climate`
  parses one document). Missing `temperature`/`downfall` default to `0.5`/`0.5`; explicit
  `effects.grass_color` / `effects.foliage_color` / `effects.water_color` are captured when
  present and override colormap/water lookups. `BiomeTable.get(biome)` returns the default climate
  for unknown biomes; bare ids like `"plains"` normalize to `minecraft:plains`.
- **Grass:** vanilla swamp / mangrove_swamp special color `0x6A7039`; else biome JSON
  `effects.grass_color` (badlands, cherry grove, …); else grass colormap at the biome climate;
  else flat `0x91BD59` when the pack has no grass colormap.
- **Foliage:** biome JSON `effects.foliage_color` (badlands, swamp, mangrove_swamp, cherry grove);
  else foliage colormap; else flat `0x77AB2F`.
- **Water:** explicit override table first (`water_color_override`): swamp `0x617B64`,
  mangrove_swamp `0x3A7F7C`, warm_ocean `0x43D5EE`, lukewarm/deep_lukewarm_ocean `0x45ADF2`,
  cold/deep_cold_ocean `0x3D57D6`, frozen/deep_frozen_ocean and frozen_river `0x3938C9`; then
  biome JSON `effects.water_color` (e.g. snowy_taiga `0x3D57D6`, meadow `0x0E4ECF`); then vanilla
  default `0x3F76E4`. Unknown biomes get the default.
- **Fallbacks:** if either colormap is missing or undecodable, the corresponding flat vanilla
  plains color is used (`Tints.has_colormaps()` reports whether both colormaps loaded). Biome JSON
  colors and the swamp modifier still apply.

Verified against the local 1.20.4 jar: 64 biome JSONs, plains grass `0x91BD59` / foliage
`0x77AB2F`, snowy_plains grass `0x80B497`, snowy_taiga foliage `0x60A17B`, desert grass
`0xBFB755`, unknown-biome (0.5, 0.5) grass `0x8EB971` / foliage `0x71A74D`.

## Emissive blocks (`emissive.blood`)

Pure lookup table for emissive block states (no jar/pack needed): `emissive_for(name) ->
Option<EmissiveSpec>` and `is_emissive(name)` (plus `emissive_path`, tolerant of namespace
prefixes and `|...` / `[...` / `{...` state suffixes). `EmissiveSpec { r, g, b, power, radius }`:
linear RGB light colour (0..1), surface emission gain (HDR, ~1.1..4.2) and local-light radius
in blocks (4..16). Covers torches/wall torches, soul variants (cyan-blue), lanterns, glowstone,
sea lantern, shroomlight, end rod, lava, fire/soul fire, campfire/soul campfire, jack o'lantern,
redstone lamp/torch, sea pickle, glow lichen, ochre/verdant/pearlescent froglights, copper
bulbs (all waxed/exposed/weathered/oxidized variants by `contains`), candles and candle cakes
(by `contains`), crying obsidian, magma block, respawn anchor, beacon, conduit, enchanting
table, amethyst clusters/buds (soft violet) and sculk catalyst (dim cyan). Non-emissive blocks
return `.None`. `emissive_tests.blood` has 5 tests (known families/colours, contains families,
namespaced/suffixed names, non-emissive None, channel/range/distinctness checks).

## Legacy asset-pack layout (`legacy_assets.blood`)

1.8-1.12.2 client jars use the flat `textures/blocks/*.png` layout with legacy filenames
(`planks_oak`, `leaves_big_oak`, `wool_colored_silver`, `flower_rose`, `tallgrass`, ...). The
1.8.9 jar also carries old-style `blockstates/` + `models/` JSON (pre-flattening names such as
`grass`, `log`, `stonebrick`, `grass_normal`); those do not cover the modern block names the
legacy decoder flattens to (`grass_block`, `oak_log`, `stone_bricks`, ...), so the renderer's
modern bake falls back to the magenta checker.

- **Layout detection:** `Pack.layout_kind(pack)` (alias `pack_layout_kind`) returns
  `LayoutKind { Modern, Legacy, Unknown }`; `pack_has_legacy_textures(pack)` /
  `pack_has_modern_textures(pack)` test for `assets/minecraft/textures/blocks/*.png` and
  `assets/minecraft/textures/block/*.png`. Detection collects all three layout facts in one
  `list_paths("assets/minecraft/")` pass and filters in memory (one zip central-directory scan
  per layout check; `augment_legacy_pack_forced` does not rescan for legacy textures). A pack with legacy `textures/blocks` and **no**
  modern `textures/block` is `Legacy` (the 1.8.9 jar's old blockstates included); a pack with
  modern `textures/block` or blockstates without legacy textures is `Modern`; no textures and
  no blockstates is `Unknown`.
- **Synthesis API:**
  - `augment_legacy_pack(pack, state_names) -> LegacyReport` - no-op on Modern/Unknown packs;
    on Legacy packs synthesizes assets for each unique `minecraft:<path>` block name into one
    appended `PackSource.Memory` source (later-source-wins, so it overrides the jar's old
    blockstates/models).
  - `augment_legacy_pack_forced(pack, state_names) -> LegacyReport` - synthesizes whenever
    legacy `textures/blocks` exist, even in a mixed pack that also has modern textures (used by
    `--legacy-assets on`).
  - `LegacyReport { layout, applied, synthesized_models, synthesized_blockstates,
    aliased_textures, missed }`; `missed` lists the canonical names with no mapping (air is
    skipped). Unmapped names get no blockstate and keep the mesher's fallback cube.
- **Texture aliases:** `legacy_tex_candidates(slot) -> Vec<str>` maps a modern texture slot
  (`oak_planks`, `grass_block_top`, `light_gray_wool`, `blue_terracotta`, `red_stained_glass`,
  `stone_bricks`, `quartz_pillar`, `wheat_stage7`, `poppy`, `torch`, `water_still`, ...) to
  legacy `textures/blocks/<file>.png` candidates. Aliased PNGs are copied to
  `textures/block/<slot>.png` and referenced from synthesized models (`block/<slot>`). Colour
  families use `<legacy colour>` (`light_gray` -> `silver`), wood families are suffix-coloured
  with `dark_oak` -> `big_oak` (sapling `roofed_oak`), stone brick families map to
  `stonebrick[_mossy|_cracked|_carved]`, `bricks` -> `brick`, `nether_bricks` ->
  `nether_brick`, `prismarine` -> `prismarine_rough`, `glass` paint -> `glass_<c>`, carpet
  tries `carpet_<c>` then `wool_colored_<c>`. Missing legacy files make the block `missed`
  (e.g. 1.12-only concrete/glazed terracotta blocks on the 1.8.9 jar).
- **Synthesized geometry:** full-geometry JSON models (no reliance on modern parent templates);
  legacy orientations are baked into separate models instead of relying on blockstate variant
  rotations: stairs (4 facings x 2 halves; all `shape`/`waterlogged` variant keys map to
  the straight geometry), slabs (`type=bottom|top|double`, with and without `waterlogged`),
  logs/columns (`axis=x|y|z`), facing cubes (furnace `facing` x `lit`, carved pumpkin /
  jack-o'-lantern `facing`), fence gates (`facing` x `in_wall` x `open` x `powered`), snow
  layers (`layers=1..8`), redstone lamp (`lit`), farmland (`moisture=0..7`), crops
  (`age=...`), double plants (`half=lower|upper`), torches/wall torches/redstone torches.
  Families: terrain/ores/mineral blocks and their stone/quartz/purpur/prismarine/sandstone
  variants, 16-colour wool/terracotta/concrete/concrete powder/stained glass/carpet/glazed
  terracotta, wood planks/logs/leaves/saplings/stairs/slabs/fences/fence gates, grass block /
  mycelium / podzol (tinted top, pre-coloured side, dirt bottom), bookshelf, crafting table,
  furnace, TNT, melon, cactus, hay/bone blocks, snow block/layers, water/lava (full cubes) and
  fire (cross), flowers/short grass/fern/dead bush/mushrooms/sugar cane/saplings/vines/lily
  pads/crops/double plants, glass (panes/iron bars render as cubes), cobblestone walls (posts).
- **Tints:** legacy grayscale textures are tinted exactly like the modern models: grass block
  top, leaves (all faces), short grass/fern/tall grass/large fern, vine, lily pad (tintindex 0
  -> grass/foliage colormaps from `TintLookup`); pre-coloured legacy textures (grass side, flowers,
  saplings, sugar cane, wheat, stems) stay untinted. Water/lava keep their legacy colours
  (untinted).
- **Animated strips:** legacy `water_still` (16x512), `lava_still`, `fire_layer_*` are copied
  as-is; `mesh.TextureBank` decodes only the top-left 16x16 frame, so no cropping is needed.
- `legacy_assets_tests.blood` adds 8 tests (layout detection incl. the old-1.8.9-jar shape,
  alias table, modern no-op + forced mode, synthesis + bake of cubes/grass/leaves/logs/water,
  stairs/slab/fence/cross/torch geometry and orientation, missing textures reported in
  `missed`, namespace/duplicate handling, and a real-1.8.9-jar synthesis test when the jar is
  installed). `mcdata` now has 43 tests (including `BakeCache` equivalence, legacy-subset
  fallback equivalence tests, blockstate rotation / uvlock / multipart rotation / element
  rescale tests, and a real-jar oak_log/furnace/stairs orientation test in
  `mcdata_tests.blood`).

## Validation against a real client jar

`mcdata_tests.blood` includes an optional test that runs when
`C:\Users\Abraham\AppData\Roaming\.minecraft\versions\1.20.4\1.20.4.jar` (or its WSL path) exists
and skips silently otherwise. On the local 1.20.4 jar it reports:

- 1,060 blockstate files parsed (all JSON valid)
- 5,856 variant keys resolved (all matched; dedup to 5,856 unique registry states)
- 70 multipart blockstates, 638 multipart apply models
- 6,494 models baked, 0 missing models, 64,671 quads total

`mcdata_tests.blood`, `tint_tests.blood`, `emissive_tests.blood` and `legacy_assets_tests.blood`
have 35 tests in total. `mcdata_tests.blood` covers
pack stacking, zip/folder/memory sources, registry interning, variant defaults/fallbacks,
multipart AND/OR/string/list forms, parent chains and texture variable substitution,
cube/cube_column models, default UVs for all six faces, explicit UV flips and UV rotation,
element rotation positions/normals and 22.5°/45° rescale, blockstate variant/multipart
`x`/`y`/`z` rotations, `uvlock` UV expectations, cullface/tintindex, cycle/depth guards,
terminal/missing parents, multipart union baking, texture helpers, and the optional real-jar
sweep.
`tint_tests.blood` covers synthetic gradient colormaps (x/y mapping, truncation, clamping,
defaults and unknown-biome fallback), biome JSON parsing and effects colors, water overrides and
color packing, missing/corrupt colormap fallback, `list_assets`/`list_paths` over memory/zip/
folder sources, and real-jar tint checks (64 biomes, colormap colors, overrides).

## Known gaps / decisions

- **Not applied:** weighted variant weights (first entry always); model `display`,
  `ambientocclusion`, `shade`; blockstate variant `x`/`y`/`z`/`uvlock` are applied at bake time
  but `resolve_models` still returns only model refs; parent `elements` are inherited only when
  the child omits `elements`.
- **Blockstate variant matching** is exact on the canonical sorted property string, with fallback
  to `""` then `block/<name>`; it does not try subset matching for extra properties.
- **Unresolved texture variables** stay as `#name` in `BakedQuad.texture`; callers should treat
  names starting with `#` as missing textures.
- **Face winding / UV rotation** conventions are our own documented choice above (clockwise UV
  rotation); verify against vanilla screenshots when the renderer is online.
- **Tint gaps / decisions:** `mangrove_swamp` water override keeps the project-specified
  `0x3A7F7C`; the 1.20.4 jar's biome JSON has `0x3A7A6A` (`effects.water_color` = 3832426). All
  other table entries match the jar JSON. Dark-forest grass/foliage color modifiers and
  biome-specific grass colormap shifts are not implemented; biome JSON `effects.grass_color` /
  `effects.foliage_color` cover badlands, cherry grove and swamp/mangrove foliage. Only
  `data/minecraft/worldgen/biome/*.json` is scanned (modded namespaces/subfolders are ignored).
  `Pack.list_paths` on a `Folder` source walks the matching directory on disk, so folder listing
  needs `std.sys.Fs` like all pack reads.
- **Not included yet (later mcdata work):** texture array layout inclusion of colormaps, `.mcmeta`
  animation metadata, block tags, special render types (cross/liquid/pane/fence/etc. where JSON
  models are insufficient), PBR map discovery, `pack.mcmeta` format/version reporting, and the
  on-disk bake cache.
- **Pack lookup needs `std.sys.Fs`** even for memory/zip-only stacks because `Pack` may contain a
  folder source. Callers provide `std.sys.SystemFs`; unit tests use `test_caps: [.Fs, .Env]`.
- **Toolchain note:** Blood 0.0.19 on WSL over `/mnt/c` reports every drvfs file as executable
  (0555/0777), so materialized `.blood/pkgs/<hash>` mounts hash differently from the lock's
  non-executable git tree. Windows native works directly; on WSL, either run with a package mount
  on a Linux filesystem (bind mount) or copy the checkout to ext4. `blood check` (read-only cache
  path) works on `/mnt/c` when no stale mount is present. The repo `package.lock` pins both `zip`
  and `abi` (the latter via `gpu`).
