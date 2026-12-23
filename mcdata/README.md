# mcdata

Minecraft Java Edition asset pipeline core (M2): stacked resource-pack sources (folder / client
jar / in-memory), a dense block-state interning registry, blockstate JSON resolution, and block
model baking to quads.

Pure Blood. Filesystem access is capability-gated with `needs { std.sys.Fs }`; the only package
dependency is the first-party `zip` reader (`Dep { name: "zip", source: .Blood }`).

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

Missing assets and unreadable/corrupt zip entries return `None`.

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
  `{ origin, axis: x|y|z, angle }`, `faces` keyed by `down|up|north|south|west|east`.
  Each face parses `texture` (required), optional `uv` `[u1,v1,u2,v2]` in 0..16 units, optional
  `cullface`, optional `tintindex` (default -1), and optional UV `rotation` (0/90/180/270; other
  values round to the nearest 90).

`bake_state(pack, state) -> Option<BakedModel>` resolves blockstate → model(s) → quads: variants
use the primary model; multipart unions every matching part; if matched model files are missing
the block-named model `block/<path>` is tried as a last resort. A missing blockstate returns
`None`.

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

Positions rotate about `origin`; normals rotate without translation.

**Texture helpers:** `texture_path("block/stone") == "textures/block/stone.png"`;
`texture_asset_path("mymod:block/custom") == "assets/mymod/textures/block/custom.png"`.

## Validation against a real client jar

`mcdata_tests.blood` includes an optional test that runs when
`C:\Users\Abraham\AppData\Roaming\.minecraft\versions\1.20.4\1.20.4.jar` (or its WSL path) exists
and skips silently otherwise. On the local 1.20.4 jar it reports:

- 1,060 blockstate files parsed (all JSON valid)
- 5,856 variant keys resolved (all matched; dedup to 5,856 unique registry states)
- 70 multipart blockstates, 638 multipart apply models
- 6,494 models baked, 0 missing models, 64,671 quads total

`mcdata_tests.blood` currently has 17 tests covering pack stacking, zip/folder/memory sources,
registry interning, variant defaults/fallbacks, multipart AND/OR/string/list forms, parent chains
and texture variable substitution, cube/cube_column models, default UVs for all six faces,
explicit UV flips and UV rotation, element rotation positions/normals, cullface/tintindex,
cycle/depth guards, terminal/missing parents, multipart union baking, texture helpers, and the
optional real-jar sweep.

## Known gaps / decisions

- **Not applied:** blockstate variant `x` / `y` / `z` rotation and `uvlock` (`apply` rotations
  are parsed only as far as taking the model ref); weighted variant weights (first entry always);
  model `display`, `ambientocclusion`, `shade`; element `rescale` (accepted and ignored as the
  task specified); parent `elements` are inherited only when the child omits `elements`.
- **Blockstate variant matching** is exact on the canonical sorted property string, with fallback
  to `""` then `block/<name>`; it does not try subset matching for extra properties.
- **Unresolved texture variables** stay as `#name` in `BakedQuad.texture`; callers should treat
  names starting with `#` as missing textures.
- **Face winding / UV rotation** conventions are our own documented choice above (clockwise UV
  rotation); verify against vanilla screenshots when the renderer is online.
- **Not included yet (later mcdata work):** texture PNG decode / texture array layout, `.mcmeta`
  animation metadata, `textures/colormap` + biome temperature/downfall tables, block tags,
  special render types (cross/liquid/pane/fence/etc. where JSON models are insufficient), PBR
  map discovery, `pack.mcmeta` format/version reporting, and the on-disk bake cache.
- **Pack lookup needs `std.sys.Fs`** even for memory/zip-only stacks because `Pack` may contain a
  folder source. Callers provide `std.sys.SystemFs`; unit tests use `test_caps: [.Fs, .Env]`.
- **Toolchain note:** Blood 0.0.19 on WSL over `/mnt/c` reports every drvfs file as executable
  (0555/0777), so materialized `.blood/pkgs/<hash>` mounts hash differently from the lock's
  non-executable git tree. Windows native works directly; on WSL, either run with a package mount
  on a Linux filesystem (bind mount) or copy the checkout to ext4. `blood check` (read-only cache
  path) works on `/mnt/c` when no stale mount is present. The repo `package.lock` pins both `zip`
  and `abi` (the latter via `gpu`).
