# mesh

Texture array bank (PNG decode via `image`) and chunk/section meshing into
`gpu.WorldVertex` buffers (opaque + cutout, translucent split), with model-derived opaque
culling, AO, biome tints, material overrides and diorama clip.

## Baking API (Slice 2C)

- `bake_registry(pack, registry)` / `bake_registry_with_textures(pack, registry, extra)` keep
  their existing signatures and bake through one shared `mcdata.BakeCache` (cached raw
  blockstates/models and baked quads/states; subset-property compat fallback is O(#variants)).
- `bake_registry_with_textures_par(pack, registry, extra)` has the same result (identical
  layer order/RGBA/entries) but decodes PNGs with `std.tasks.par_map`; it declares
  `needs { std.sys.Fs, std.tasks.Tasks }` and is intended for callers that already provide
  `std.tasks.PoolTasks` (app still calls the serial entry point until wired).
- `TextureBank.from_names_par(pack, names)` / `collect_textures_par(pack, names)` parallel
  decode helpers (>4 unique names; <=4 take the serial path). Layer indices, `rgba`, `cutout`
  and `missing` are byte-for-byte identical to serial. Needs `std.sys.Fs, std.tasks.Tasks`.
- `StateMesh` now precomputes per-quad `normals: Vec<[i8; 3]>`, `ao_dirs: Vec<u8>` and
  `cull_faces: u8`; the mesher reuses six cached neighbor `state_info` words per block and
  caves/plants with no cullface skip unused neighbor lookups.

## MeshBuffers contract

`MeshBuffers` carries world-space Y bounds (chunk-relative only in X/Z):

- `min_y` / `max_y`: `floor(min vertex y)` / `ceil(max vertex y)` over emitted opaque/cutout
  vertices (conservative inclusive block-Y bounds). Both `0` when `quads == 0` (ignore bounds).
- `trans_min_y` / `trans_max_y`: same for translucent vertices; both `0` when
  `translucent_quads == 0` (ignore bounds).

Per-chunk pre-allocation is proportional to `chunk.sections.len()` via
`mesh_buffer_caps(section_count)` (0 sections -> capacity 0; caps at the previous
65536/98304/8192/12288 ceilings). Empty chunks still return empty buffers with zero bounds.

## AO

Opaque quads flip their triangulation diagonal (`0-1-3, 1-2-3` instead of `0-1-2, 0-2-3`) when
`ao[0] + ao[2] < ao[1] + ao[3]`, avoiding anisotropic interpolation artifacts. Vertex
positions/order, normals and winding are unchanged; only the six indices are reordered.
