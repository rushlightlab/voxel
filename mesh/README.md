# mesh

Texture array bank (PNG decode via `image`) and chunk/section meshing into
`gpu.WorldVertex` buffers (opaque + cutout, translucent split), with model-derived opaque
culling, AO, biome tints, material overrides, diorama clip and greedy face merging for plain
opaque full-cube blocks.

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
- `StateMesh` now precomputes per-quad `normals: Vec<[i8; 3]>`, `ao_dirs: Vec<u8>`,
  `face_quad: [u8; 6]` (cullface face code -> quad index), `greedy` (plain opaque non-cutout
  full cube), and `greedy_uv_mask` (per-face integer-UV-span mask); the mesher reuses six cached
  neighbor `state_info` words per block and caves/plants with no cullface skip unused neighbor
  lookups. `state_info` bit 3 marks greedy-mergeable states.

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

## Greedy meshing (Slice 3F)

Plain opaque full-cube states (`StateMesh.greedy = opaque && !cutout`, bit 3 of `state_info`)
are merged by face direction on the base path (no material overrides and no diorama clip;
`mesh_chunk_at_ov` with active rules and `mesh_chunk_at_clip` keep the exact per-block path):

- Per chunk, the mesher builds a dense chunk-local opacity grid (`ogrid`), a dense greedy-state
  grid (`sgrid`), and per-row 16-bit occupancy masks over the chunk's trimmed world-Y section
  extent. Vertical faces (±X/±Z) span all world-Y rows so quads merge across section boundaries.
- Each of the 6 face directions runs a standard width×height greedy rectangle scan over its
  slice planes (16×16 cells per ±Y slice; 16 planes × full Y rows for ±X/±Z). A face is
  mergeable only when its key is identical: state id, packed vertex tint, and uniform
  per-corner AO level (0..3), and the face's per-cell UV deltas are integers. Cells with
  non-uniform corner AO or non-integer UV spans get unique 1×1 keys (exact AO/UV preserved, no
  merging).
- Merged quads reuse the representative cell face quad's normal, layer, flags (emissive/leaf/
  metal) and tint, expand the 4 original corners to the rectangle, and scale the original
  quad's affine UV mapping by the rectangle width/height so the wrap sampler tiles once per
  block with the exact original orientation. Windings/indices match the regular path including
  the AO diagonal flip. Non-eligible states (cutout/leaves, plants, stairs/slabs/doors/panes/
  fences, translucent water/glass/ice) and the translucent pass are unchanged.
- 1×1 keys reproduce the exact original quad (original vertex order/UV; AO flip applied).
