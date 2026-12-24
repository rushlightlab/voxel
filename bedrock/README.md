# `bedrock` — Minecraft Bedrock Edition world decoder

Pure-Blood, read-only access to Bedrock worlds: a `.mcworld` zip container or an extracted world
folder (`level.dat` + `db/`). Decodes LE-NBT metadata, the LevelDB store (SSTables, WAL,
MANIFEST), chunk keys, subchunk block storage, block-entity/biome summaries, maps Bedrock blocks
and states to Java block states for the existing Java asset/model pipeline, and converts chunks
to `anvil.RawSection`s for rendering. `.mcworld` files and folders render in `voxel.exe` with the
Java client jar's textures/models via alias mapping (Slice B2/B3).

## Files

| File | Role |
|---|---|
| `package.blood` | Package `bedrock` (depends on first-party `zip` + workspace `anvil`/`mcdata`; tests get `.Fs` + `.Env`) |
| `le_nbt.blood` | Bounded little-endian NBT tree + `parse_level_dat` (8-byte header or bare root) |
| `snappy.blood` | Bounded raw Snappy block decoder (LevelDB compression type 1) |
| `leveldb.blood` | Read-only SSTable / WAL / MANIFEST reader, streaming merge, point lookup, key-only scan and prefix range scan (per-table key bounds) |
| `container.blood` | Folder / `.mcworld` zip / in-memory container with junk filtering; zip inflates only manifest-live tables + logs |
| `world.blood` | `level.dat` info, key parsing, subchunk storage decode, compact chunk index, inventory, `is_bedrock_path` |
| `map.blood` | Bedrock block/state -> Java block-state alias + property mapping, biome ids, coverage report |
| `bridge.blood` | Chunk decode: subchunks -> `anvil.RawSection` (layers, ordering, biomes, connections), index helpers |
| `bedrock_tests.blood` | 37 tests: synthetic decoder + mapping/bridge/prefix tests + env-gated (`VOXEL_BEDROCK_DIR`) real-world tests |
| `../tools/bedscan/` | `bedscan` CLI inspector (`--map` coverage report) |

## Format notes (verified on the five sample worlds)

### Container
- A world is `level.dat` + `levelname.txt` + `db/{CURRENT,MANIFEST-*,*.ldb,*.sst,*.log}` at the
  zip root, optionally inside one wrapper folder (detected, ambiguity rejected).
- Ignored junk: any path component starting `._` (AppleDouble), `__MACOSX/`,
  `db_before_paste/`, `db_temp/`, nested `db/db/...`, `LOCK`, `LOG`, `LOG.old`, `chunks.dat`,
  `creation.zip`, non-db files, resource packs. Only needed entries are inflated from the zip;
  `db/CURRENT` and its `MANIFEST-*` are read first to resolve the live table numbers, then only
  those live `.ldb`/`.sst` tables (plus `*.log` WAL files) are inflated; if `CURRENT`/MANIFEST is
  missing or unparseable every table is extracted as a fallback. Extracted `db/` files are held
  once in memory and the zip archive is dropped.
- Real samples: `Metro_Industria.mcworld` has extra `db_before_paste/`, `db_temp/`,
  `chunks.dat`, `creation.zip`; `suburban-house-52272.mcworld` has AppleDouble junk at root,
  `db/._*` and a nested `db/db/._*` path. Both open cleanly.

### `level.dat`
- Header: `u32 LE version` (10 in four samples, 8 in Squid-Game; 1..100 treated as header, raw
  root otherwise), `u32 LE payload_len`, then a root LE-NBT compound (fields are at the root --
  there is no Java `Data` wrapper).
- Fields read: `LevelName` (fallback `levelname.txt`), `StorageVersion` (10), `WorldVersion`
  (0/1), `NetworkVersion` (0/622/685/766), `InventoryVersion` (1.14.1 / 1.19.51 / 1.20.41 /
  1.21.1 / 1.21.50), `MinimumCompatibleClientVersion` (list of 5 ints rendered `1.21.50.0.0`),
  `Generator` (1 or 2), `SpawnX/Y/Z` (`SpawnY == 32767` is invalid; `spawn_y_valid=false`,
  CLI prints fallback 64), `RandomSeed`, `LastPlayed`, `FlatWorldLayers` (string; `"null\n"` is
  treated as absent).

### LevelDB
- All real `.ldb` files use standard LevelDB magic `0xdb4775248b80fb57` and footers (48 bytes,
  varint handles). RocksDB magic `0x88e241b785f4cff7` is accepted.
- Observed block compression types: **0 = none, 2 = zlib, 4 = raw deflate (no zlib header)**.
  Type 4 is what Bedrock's fork writes for most blocks (all Squid/suburban/Cheese/zelda blocks;
  Metro has both 2 and 4). Type 1 = Snappy is implemented and tested synthetically (none of the
  five samples used it). Block trailers are 5 bytes (compression byte + 4-byte masked CRC32C);
  CRC is not verified.
- Entries are prefix-compressed with restart arrays; internal keys are `user_key` + 8-byte
  trailer where trailer byte 0 is the value type (1=put, 0=delete) and bytes 1..8 are the
  7-byte little-endian sequence number.
- **WAL `.log`**: 32 KiB block-framed records (7-byte header: crc32 le, length u16 le, type
  1 FULL / 2 FIRST / 3 MIDDLE / 4 LAST), payload = WriteBatch (`u64 LE seq`, `u32 LE count`,
  put/delete ops). Metro's 446 KB log = 4 records / 676 ops (e.g. `~local_player`); Cheese's
  log is empty. CRC not verified.
- **MANIFEST**: `CURRENT` -> manifest log records of VersionEdits (tags 1..7, 9). Unknown tags
  (including RocksDB 100+) or malformed edits fall back to scanning every `.ldb`/`.sst` present.
  Manifest-referenced missing files are skipped and counted (`missing_tables`). Metro's manifest
  lists 7 live tables of 15 `.ldb` files; the older ones are ignored (and skipped during zip
  extraction) and WAL ops are merged on top. Tombstones hide older table values; highest
  sequence wins across tables + WAL.
- **Memory**: table file bytes are stored once (on-disk size) and data blocks are inflated one
  at a time during the k-way merge; WAL ops are held sorted. No full key/value map is built.
  Zelda (66 MB zip / 71 MB db) had a ~172 MB peak working set before the compact chunk index
  (per-chunk `Map<u8,u64>` tag counts and `Vec<i32>` y lists replaced by `Vec<(u8,u64)>` +
  `Vec<i8>`); full scan measured 6.3-7.4 s on the dev machine (down from ~8.5 s; noisy under
  load, see performance notes below).

### Chunk keys
- Overworld: 9 bytes `[x i32 LE][z i32 LE][tag u8]`; SubChunkPrefix (tag `0x2f`) adds
  `[y i8]` = 10 bytes.
- Non-overworld dimensions: 13 bytes `[x][z][dim i32 LE][tag]`; SubChunkPrefix = 14 bytes
  `[x][z][dim][0x2f][y]`. Zelda has dim 1 (6090 chunks) and dim 2 (513 chunks), plus a remote
  overworld cluster at x/z ~1,875,000.
- Other keys are special (`~local_player`, `actorprefix...`, `structuretemplate_*`, `map_*`,
  `Overworld`, `BiomeData`, etc.) and are counted as `special`. `parse_key` rejects all-ASCII
  keys and implausible coordinates so numeric/string keys are not mistaken for chunks.
- Tags observed across the five worlds: `0x2b, 0x2c, 0x2d, 0x2f, 0x30, 0x31, 0x32, 0x33,
  0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3d, 0x3f, 0x40, 0x41, 0x76, 0x77` (0x34 only
  in an all-files scan of Metro, tombstoned in live view). Known meanings: `0x2b` Data3D biomes,
  `0x2c` Version (1 byte, 0x28/0x29), `0x2d` Data2D, `0x2f` SubChunkPrefix, `0x30`
  LegacyTerrain, `0x31` BlockEntity, `0x32` Entity, `0x33` PendingTicks, `0x36` FinalizedState
  (4 bytes), `0x3f/0x40/0x41` digest/checksum-style metadata, `0x76/0x77` legacy markers.

### Subchunk payloads (`0x2f`)
- `byte 0` = version; `byte 1` = layer count (1 or 2); version 9 adds `byte 2` = signed y (same
  as the key's y). Version 8 payloads have no y byte; the key's y is authoritative.
- Per layer: header = `(bits_per_block << 1) | runtime_flag`.
  - `bits == 0`: uniform storage -- one bare LE-NBT compound immediately after the header (no
    palette count, no indices); all 4096 cells use it. Seen widely in zelda (uniform dirt).
  - `bits > 0`: 4096 indices packed into 32-bit little-endian words, `floor(32 / bits)` indices
    per word (bits 5 uses 6/word, bits 6 uses 5/word, etc.; the high unused bits of each word
    are padding). After the index words: `i32 LE` palette count, then palette entries.
  - Palette entries are bare LE-NBT root compounds (`name` string, `states` compound of
    strings, `version` int) for the common case, including all real v8 samples in zelda (the
    `runtime_flag` byte was 0 everywhere). Runtime-id palettes (`i32 LE` ids, flag 1 or a
    non-0x0a first entry byte) are supported and exposed via `BlockDef.is_runtime/runtime_id`
    and `Inventory.runtime_ids/runtime_blocks` (not observed in the samples).
- Layer 0 = blocks, layer 1 = waterlogged/extra layer (e.g. water with `liquid_depth`); both are
  kept in `SubChunk.layers`.
- Versions < 8 fail with `SubChunkError.UnsupportedVersion(v)`. Real version histogram:
  Squid/suburban/Cheese/Metro modern chunks = v9; zelda = v8 95,533 + v9 187,087; no v0..7.
- LegacyTerrain (`0x30`, 83,200-byte numeric columns) in Metro (8,678 records) is counted but
  not decoded; Metro also has 65 modern v9 subchunks (47 block names).
- Biomes: `Data2D` (`0x2d`) is 768 bytes (`256 i16 LE` heightmap + `256 u8` biome ids) and is
  decoded in zelda. `Data3D` (`0x2b`) is variable-length; its first 512 bytes are decoded as a
  surface slice of `256 u16 LE` biome ids. The remaining 3D biome payload is deferred.

## Public API (package `bedrock`)

```blood
// le_nbt.blood
pub fn parse_root(data: [u8]) -> LeRoot fails { LeNbtError }
pub fn parse_root_at(data: [u8], pos: u64) -> (LeRoot, u64) fails { LeNbtError }
pub fn parse_level_dat(data: [u8]) -> LeRoot fails { LeNbtError }
pub fn LeRoot.get(r: LeRoot, key: str) -> Option<view LeValue>
// LeValue.as_i64/as_f64/as_bool/as_str/as_str_view/compound_get

// snappy.blood
pub fn decode_snappy(data: [u8], max_out: u64) -> Vec<u8> fails { SnappyError }

// leveldb.blood
pub fn open_table(move name: str, move bytes: Vec<u8>, max_block_bytes: u64) -> Table fails { DbError }
pub fn Table.read_entries(t: Table, bi: u64, max_block_bytes: u64) -> Vec<InternalEntry> fails { DbError }
pub fn Table.read_key_entries(t: Table, bi: u64, max_block_bytes: u64) -> Vec<KeyEntry> fails { DbError }
pub fn Table.read_prefix(t: Table, prefix: [u8], max_block_bytes: u64) -> Vec<InternalEntry>
pub fn Table.lookup(t: Table, user_key: [u8], max_block_bytes: u64) -> Option<InternalEntry>
pub fn parse_log_records(data: [u8]) -> Vec<Vec<u8>> fails { DbError }
pub fn decode_write_batch(record: [u8]) -> Vec<WalOp> fails { DbError }
pub fn open_store(move files: Map<str, Vec<u8>>) -> Store
pub fn Store.scan_next(mut store: Store) -> Option<Entry>   // live deduped keys in order
pub fn Store.scan_next_key(mut store: Store) -> Option<Vec<u8>> // key-only, no value copy
pub fn Store.scan_next_key_into(mut store: Store, mut out: Vec<u8>) -> bool // reuses `out`
pub fn Store.reset_scan(mut store: Store)
pub fn Store.get(store: Store, user_key: [u8]) -> Option<Vec<u8>>
pub fn Store.get_prefix(store: Store, prefix: [u8]) -> Vec<(Vec<u8>, Vec<u8>)>
pub fn Store.scan_prefix(store: Store, prefix: [u8]) -> Vec<Entry>
pub fn key_starts_with(key: [u8], prefix: [u8]) -> bool
pub fn bytes_cmp(a: [u8], b: [u8]) -> Ordering

// container.blood
pub fn open_container(path: str) -> Container needs { std.sys.Fs } fails { ContainerError }
pub fn open_folder(picked: str) -> Container needs { std.sys.Fs } fails { ContainerError }
pub fn open_zip_bytes(origin: str, bytes: [u8]) -> Container fails { ContainerError }
pub fn open_from_memory(move files: Map<str, Vec<u8>>, origin: str) -> Container fails { ContainerError }
pub fn is_junk_path(path: str) -> bool
pub fn is_db_file_name(name: str) -> bool

// world.blood
pub fn open_world(path: str) -> World needs { std.sys.Fs } fails { WorldError }
pub fn World.scan(mut world: World) -> ScanResult          // index + inventory, one pass
pub fn World.build_index(mut world: World) -> ChunkIndex   // keys only, no subchunk decode
pub fn read_world_info(level_dat: [u8]) -> WorldInfo fails { LeNbtError }
pub fn parse_key(key: [u8]) -> KeyInfo
pub fn chunk_prefix(x: i32, z: i32, dim: i32) -> Vec<u8>   // 8B overworld / 12B dim prefix
pub fn chunk_key(x: i32, z: i32, dim: i32, tag: u8, has_y: bool, y: i32) -> Vec<u8>
pub fn decode_subchunk(v: [u8]) -> SubChunk fails { SubChunkError }
pub fn BlockDef.state_key(def: BlockDef) -> str
// ChunkIndex.find / chunk_tags_of / chunk_ys_of / chunks_in_rect / chunks_near
// ChunkEntry { x, z, dim, tag_counts: Vec<(u8, u64)>, subchunk_ys: Vec<i8> }
pub fn ChunkEntry.tag_count(e: ChunkEntry, tag: u8) -> u64
```

`World.scan` yields `ScanResult { index: ChunkIndex, inv: Inventory }`; `index` maps `(x, z, dim)`
to a chunk entry with sorted `(tag, count)` pairs and sorted `i8` subchunk Y indices (no per-chunk
hash maps); `Inventory` holds chunk/subchunk counts, version histogram, decoded/error counts,
block/count map, distinct canonical state set, air cells, biome histogram, block-entity ids and
entity/pending-tick/other record counts. `Store.get(chunk_key(...))` fetches any individual
record on demand; `Store.get_prefix(chunk_prefix(x, z, dim))` fetches every live record of one
chunk in a single range scan. `Store.scan_prefix` returns the same live entries (with sequence
and kind) sorted by key; both merge tables + WAL with the same highest-sequence/tombstone rules
as `Store.get` and skip tables outside the prefix using per-table min/max key bounds.

## Slice B2: Bedrock -> Java state mapping (`map.blood`)

`map_block(name, props) -> MappedState { name, props, approx, aliased }` turns a Bedrock palette
entry into a canonical Java block state (`minecraft:<path>` + sorted `(key, value)` properties)
that `mcdata.BlockStateRegistry` / `mesh.bake_state_compat` can bake. Unknown names pass through
unchanged (so missing assets show as fallback cubes and are reported); no assets are bundled.

`map_block` is a small dispatcher over out-of-line family helpers (`map_colour_family`,
`map_old_wood`, `map_old_stone`, `map_plants`, `map_simple_aliases_a/b`, `map_snow_water`,
`map_pale_oak`, `map_modern_patterns`, `map_axis`, `map_functional_*`), each with a first-byte
prefilter and `@inline(never)` (rare utility/`pale_oak`/suffix-alias paths are `@cold`). This keeps
the hot mapping path split into I-cache-sized chunks (static profile: `bedrock.map_block` went from
76.9 KiB / 12,912 insns to ~3 KiB / ~627 insns; largest helper ~11.3 KiB). The same split approach
is used by `anvil.flatten_legacy` (per-legacy-id-range helpers).

- **Old-name aliases** (Bedrock pre-flattening / renames): `grass` -> `grass_block`, `planks` ->
  `oak_planks` (by `wood_type`), `log`/`log2` -> `<wood>_log`, `leaves`/`leaves2` ->
  `<wood>_leaves`, `stonebrick` -> `stone_bricks` variants, `stained_hardened_clay` + `color` ->
  `<color>_terracotta`, `wool`/`carpet`/`concrete`/`concretePowder`/`stained_glass`/
  `stained_glass_pane` + `color` -> coloured modern ids, `brick_block` -> `bricks`,
  `snow_layer` -> `snow` (layers), `snow` -> `snow_block`, `grass_path` -> `dirt_path`,
  `mob_spawner` -> `spawner`, `noteblock` -> `note_block`, `melon_block` -> `melon`,
  `lit_pumpkin` -> `jack_o_lantern`, `magma` -> `magma_block`, `slime` -> `slime_block`,
  `web` -> `cobweb`, `waterlily` -> `lily_pad`, `reeds` -> `sugar_cane`, `deadbush` ->
  `dead_bush`, `dirt_with_roots` -> `rooted_dirt`, `seaLantern` -> `sea_lantern`,
  `silver_glazed_terracotta` -> `light_gray_glazed_terracotta`, `stonecutter_block` ->
  `stonecutter`, `lit_redstone_lamp`/`redstone_lamp` -> `redstone_lamp[lit=...]`, `portal` ->
  `nether_portal[axis=...]`, `end_bricks` -> `end_stone_bricks`, `nether_brick` ->
  `nether_bricks`, `iron_chain` -> `chain`, `waxed_copper` -> `waxed_copper_block`,
  `moving_block`/piston arm collisions -> `moving_piston`, etc.
- **Coloured / typed block fans**: `wool`/`carpet`/`concrete`/`concrete_powder`/`stained_glass`/
  `stained_glass_pane`/`stained_hardened_clay` by `color` (silver -> light_gray);
  `stone_slab_type` / `_2` / `_3` / `_4` + `double_stone_block_slab*`; `cobblestone_wall`
  `wall_block_type`; `stone_type`; `dirt_type`; `sand_type`; `sand_stone_type`;
  `quartz_block`/`purpur_block` `chisel_type`; `prismarine` `prismarine_block_type`;
  `sponge_type`; `monster_egg` `monster_egg_stone_type`; `coral_color` + `dead_bit`;
  `flower_type`; `double_plant_type`; `tall_grass_type`; `sea_grass_type`;
  `monster_egg_stone_type`; wood families by `wood_type`/`old_log_type`/`new_log_type`/
  `old_leaf_type`/`new_leaf_type`/`sapling_type`; modern `*_double_slab` /
  `*_double_cut_copper_slab` -> slab `type=double`; `pale_oak_*` (1.21.4) approximate to oak;
  `*_copper_bulb` -> `redstone_lamp`; `element_*`/chemistry/education blocks, `barrier`, `allow`,
  `deny`, `border_block`, `light_block*`, `structure_void`, `frame`/`glow_frame` -> `air`.
- **Geometry properties**: stairs `weirdo_direction` -> `facing`, `upside_down_bit` -> `half`,
  `shape=straight`; slabs `minecraft:vertical_half`/`top_slot_bit` -> `type`;
  doors `direction`/`minecraft:cardinal_direction` -> `facing`, `upper_block_bit` -> `half`,
  `door_hinge_bit` -> `hinge`, `open_bit` -> `open`; trapdoors/fence gates; buttons
  (`facing_direction` 0..5 -> `face` + `facing`, `button_pressed_bit` -> `powered`); pressure
  plates (`redstone_signal` -> `powered`/`power`); walls (`wall_post_bit` -> `up`,
  `wall_connection_type_*` short -> low / tall -> tall); `pillar_axis` -> `axis`;
  `liquid_depth` -> `level`; crops `growth` -> `age`; `snow_layer` `height` -> `layers`;
  `fire`/`soul_fire` connection booleans; `redstone_wire` `redstone_signal` -> `power`;
  repeaters/comparators/rails/levers/tripwires/daylight detectors; `campfire` `extinguished` ->
  `lit`; candles `candles` 0..3 -> 1..4; `chiseled_bookshelf` `books_stored` bits -> slot
  occupancy; `multi_face_direction_bits`/`vine_direction_bits` -> face booleans; `cocoa`,
  `big_dripleaf`, `small_dripleaf_block`, `sculk_*`, `trial_spawner`, `bamboo`, `farmland`,
  `beetroot` -> `beetroots`, `pitcher_plant`/tall plants `upper_block_bit` -> `half`, etc.
- **Approximations documented**: `weirdo_direction`/`direction` 0..3 -> east/west/south/north
  (chosen by probing fence gates against adjacent fences in a sample world; stairs verified on
  renders); fence/glass-pane/iron-bar sides are synthesized from same-section neighbours in the
  bridge (cross-chunk border segments may remain posts); Java states requiring properties that
  Bedrock does not store get Java defaults; `pink_petals` emits the literal `flower_amount=1|2|3|4`
  OR-value because mcdata's multipart matcher compares strings verbatim; empty walls (no post,
  no sides) map to air instead of an unbaked cube; bedrock `snow` is the full snow block while
  `snow_layer` is the layered `snow` block.
- **Biomes**: `biome_name(id)` maps classic Bedrock biome ids 0..50 to Java biome names used by
  `mcdata.Tints` / `mesh.TintLookup`; 1.18+ / unknown ids fall back to `minecraft:plains`. The
  bridge picks the dominant surface biome id from Data3D's first 512 bytes (256 LE u16 ids), else
  legacy Data2D's 256 trailing u8 ids, and attaches it uniformly to every section of the chunk
  (per-cell 3D biomes are deferred).
- **Report** (`map_report(inv, known)` + `bedscan --map`): exact (mapped + bakes), default-state
  (mapped with approximations), unmapped (no Java blockstate -> missing model), plus a separate
  `missing` list of mapped states that exist as blockstates but do not bake a model. Coverage is
  over visible non-air cells (air and invisible utility blocks excluded).

### Mapping coverage (Java 1.20.4 jar, 1060 blockstates; `bedscan --map`)

| World | Visible non-air cells | Exact | Default-state | Unmapped | Coverage | Missing models |
|---|---|---|---|---|---|---|
| The-Great-Cheese-II | 3,957,967 | 99.6% | 0.3% | 0.0% | 100.0% | none |
| suburban-house-52272 | 286,804 | 99.6% | 0.1% | 0.1% (556 cells, 69 `sf_afm:*` addon names) | 99.8% | addon names (no Java models) |
| Squid-Game-v16.2 | 46,039,984 | 99.8% | 0.1% | 0.0% | 100.0% | none |
| Metro_Industria | 62,733 | 99.1% | 0.8% | 0.0% | 100.0% | none |
| zelda v1.20 | 782,283,147 | 99.9% | 0.0% | 0.0% | 100.0% | none |

## Slice B2/B3: chunk bridge (`bridge.blood`)

```blood
pub struct DecodedChunk { sections: Vec<anvil.RawSection>, subchunks_seen, subchunks_ok,
    subchunks_failed, runtime_palettes, skipped_air, has_legacy_terrain, biome_id, biome_name }
pub fn decode_chunk(world: World, index: ChunkIndex, cx: i32, cz: i32, dim: i32) -> DecodedChunk
pub fn chunk_biome(world: World, cx, cz, dim) -> (i32, str)
pub fn chunk_is_decodable(index, cx, cz, dim) -> bool
pub fn region_has_decodable(index, min_cx, max_cx, min_cz, max_cz, dim) -> bool
pub fn nearest_decodable_chunk(index, cx, cz, dim) -> Option<(i32, i32)>
pub fn overworld_chunk_kinds(index) -> (decodable, legacy_only)
pub fn nearby_top_subchunk(index, cx, cz, rad, dim) -> Option<i32>
pub fn is_bedrock_path(path: str) -> bool needs { std.sys.Fs }
```

- Fetches each chunk with one `Store.get_prefix(chunk_prefix(cx, cz, dim))` range scan (subchunks,
  Data3D/Data2D biome and LegacyTerrain records together) instead of one `Store.get` per record,
  decodes v8/v9 payloads, maps layer 0 blocks and layer 1 extra blocks through `map_block`
  (combined deduped palette; **layer 1 is used only when layer 0 is air**, so air+water becomes
  water, waterlogged blocks keep layer 0, and water+other keeps layer 0), emits `RawSection`s in
  sorted subchunk Y order in vanilla cell order `y*256 + z*16 + x` with subchunk y as the section
  Y, marks single-state sections uniform (uniform single-layer subchunks bypass the 4096-cell
  loop), skips all-air sections, and attaches the uniform chunk biome (`biome_uniform = true`).
- **Fence / glass-pane / iron-bar connection synthesis**: palette entries for `*_fence`, `*_glass_pane`
  and `iron_bars` get `north/east/south/west` booleans from their same-section neighbours (also
  covering cells already rewritten to connected variants).
- Runtime-id palettes are treated as air and counted (`runtime_palettes`); legacy-only chunks
  (no decodable SubChunkPrefix, `LegacyTerrain` 0x30 only) return no sections with
  `has_legacy_terrain = true` and are skipped/counted by the app.
- `is_bedrock_path`: existing `.mcworld` file (case-insensitive suffix) or a folder whose root /
  single wrapper folder holds `level.dat` + `db/`; Java-style folders with only `level.dat` are
  not mis-detected.
- **Performance (Slice 2B)**: chunk decoding uses a single prefix scan per chunk (tables outside
  the chunk's key range are skipped by their min/max user-key bounds; matching blocks are
  inflated once), subchunk indices are unpacked word-by-word with `@overflow(wrap)`, uniform
  single-layer subchunks skip the 4096-cell loop, and fence/pane connection synthesis mutates the
  section in place. On the dev machine (release `--opt 3 --lto thin`, noisy shared load):
  - App resize region decode: Cheese radius 4 **94 ms -> 17-18 ms**; Zelda radius 5 **183 ms ->
    16-22 ms**.
  - App key-only index: Cheese 1,469 chunks **35 ms -> 24-33 ms**; Zelda 65,377 chunks **839 ms ->
    ~640-750 ms** (key-only lazy block scan reuses two key buffers per table and skips values).
  - `bedscan` full scan (container + db open + scan): Cheese 244-248 ms internal (baseline 247.9
    wall); Squid 770-882 ms internal vs ~1.07-1.11 s on the same tree before 2B (baseline 772.1
    wall); Zelda 6.3-7.4 s scan vs ~8.2-9.0 s before 2B (baseline ~8.5 s).
  - Zip container: Metro (7 live tables of 15) extraction 200-241 ms -> 119-136 ms; worlds whose
    manifest references every table (Squid/Zelda/Cheese) pay only `CURRENT`+MANIFEST parsing.

## `bedscan` CLI

```
blood build bedscan.main -o target\bedscan.exe
bedscan <world.mcworld|world-folder> [--top N] [--chunks CX CZ] [--blocks CX CZ [Y]]
        [--errors N] [--states] [--map [--jar PATH]]
```

Prints container/world metadata, DB/manifest/WAL stats, chunk bounds/dimensions, key-tag
histogram, subchunk version histogram, top block names (default `--top 15`), biome slice, entity
and block-entity summaries, timings. `--chunks` dumps one chunk's tags, subchunk versions and
layer palettes; `--blocks` decodes one subchunk (Y defaults to its lowest stored subchunk) and
prints non-air block names/states with counts; `--errors N` limits subchunk error labels;
`--states` lists every distinct canonical block-state key; `--map` prints Java asset coverage
(`exact` / `default-state` / `unmapped`, top unmapped names, unbaked mapped states, mapped biome
histogram) using `--jar PATH` or auto-detected `%APPDATA%\.minecraft\versions\1.20.4\1.20.4.jar`
(skipped with a message when no jar is available).
Exit codes: `0` ok, `2` bad args / missing path / not a world / bad zip, `1` decode failure
(truncated level.dat, bad DB, missing requested subchunk). Output is deterministic: counts sort
by count descending then name/ID ascending.

## Verification results (5 real `.mcworld` samples, read-only)

| World | Name / versions | Chunks (ow) | Key tags (live) | Subchunks | Distinct block names | Scan time |
|---|---|---|---|---|---|---|
| The-Great-Cheese-II | The Great Cheese II, inv 1.20.41, net 622, gen 2 | 1689 (x -90..6, z -16..31) | 0x2b/2c=1469, 2f=4826, 31=316, 33=8, 36=1687, 3a=30, 3f=1469, 40=1469, 41=1689, special 2150 | v9=4826 | 470 | 213 ms |
| suburban-house-52272 | My World, inv 1.21.1, net 685, gen 2, spawn Y 32767 invalid | 281 (x -7..18, z -17..6) | 0x2b/2c=253, 2f=274, 31=20, 33=9, 36=281, 3a=1, 3f=253, 40=253, 41=281, special 604 | v9=274 | 286 | 25 ms |
| Squid-Game-v16.2 | Squid Game V16.2, inv 1.21.50, net 766, gen 1 | 1275 (x -34..36, z -64..14) | 0x2b/2c=1275, 2f=30600, 31=487, 33=135, 36=1275, special 227 | v9=30600 | 383 | 1004 ms |
| Metro_Industria | Metro Industria, inv 1.19.51, net 0, gen 2 | 8709 (x -42..48, z -39..106) | 0x2b/2c=31, 2f=65, 30=8678 legacy, 31=531, 32=55, 33=2, 36=32, 3f=31, 41=32, 76=8709, special 266; 7 tables + 676 WAL ops | v9=65 (+8678 legacy terrain) | 47 | 629 ms |
| the-legend-of-zelda-ocarina-of-craft-v1.20 | LoZ - Ocarina of Craft, inv 1.14.1, net 0, gen 2 | 68380 (x -312..1875006, z -264..1875006; dim1 6090, dim2 513) | 0x2b=46949, 2c=59500, 2d=34154, 2f=325334, 31=2977, 32=7, 33=2144, 36=74858, 37=10, 38=3, 39=184, 3a=63, 3b=20924, 3d=4732, 3f=46491, 40=44470, 41=48963, 76=35136, 77=65, special 73732 | v8=95533, v9=187087 | 883 | 7914 ms |

Top non-air blocks: Cheese `bedrock 1,020,777 / dirt 900,287 / white_concrete 294,309 /
oak_planks 281,717 / grass 195,785`; suburban `dirt 131,527 / bedrock 64,663 / grass_block
58,703 / smooth_quartz 6,209`; Squid `stone 18,311,719 / deepslate 16,596,246 / tuff
1,308,743 / granite 1,208,947 / water 1,193,017`; Metro `dirt 21,659 / grass 8,864 / bedrock
7,936 / stained_hardened_clay 5,404`; zelda `dirt 733,854,486 / bedrock 14,929,938 / grass
11,793,478 / stone 4,705,946 / sand 2,198,554` (the huge dirt count comes from many uniform
`bits=0` dirt subchunks; zelda also contains a remote chunk cluster near x/z 1,875,000).

- **Synthetic tests**: 30/30 bedrock tests green (23 B1 decoder + mapping/bridge/detection +
  env-gated); workspace total **277 tests green** (268 before B2/B3 + 9 new across bedrock/app).
  `blood check` ok; `blood lint bedrock mcdata app tools/bedscan` **0 findings**.
- **Constructed checks**: `--blocks` decoded `minecraft:oak_planks/bedrock/green_concrete/water`
  in Cheese (0,1,0), `stone/deepslate/diorite/amethyst_block/iron_ore` in Squid (0,0,0),
  `dirt/bedrock/grass_block` in suburban (0,0,-4) and Zelda (327,100,0) (`dirt/bedrock/grass`).
- **Folder path**: extracted `The-Great-Cheese-II` to `target/peek/` and ran `bedscan` on the
  folder: identical counts to the zip (1689 chunks, 4826 subchunks, 470 names).
- **Memory**: zelda peak working set **~172 MB** (target < 300 MB).
- **Corruption**: missing path -> exit 2 with message; 1 KB truncated `.mcworld` -> exit 2
  `not a valid .mcworld zip archive`; folder with truncated `level.dat` -> exit 1
  `truncated LE-NBT in level.dat`; malformed synthetic NBT/SSTable/subchunk/WAL/container
  inputs return errors in tests instead of trapping.

## Decoded vs deferred / remaining gaps

Decoded: containers, LE-NBT metadata, LevelDB tables + WAL + manifest/fallback, chunk keys and
dimensions, v8/v9 subchunks (NBT and runtime palettes, bits 0..8/16, word-padded indices,
multi-layer), block names + states, air accounting, block-entity ids/counts, Data2D biomes and
Data3D surface biome slice, chunk index with rectangle/near queries and on-demand record lookup,
Bedrock -> Java state/alias mapping with coverage reporting, and chunk -> `anvil.RawSection`
bridge (layer-1 water rules, fence/pane connections, uniform chunk biome, legacy detection).

Remaining gaps:
- **Bedrock resource packs / model baker**: rendering borrows the Java client jar's assets via
  the alias mapping; Bedrock `resource_packs/*.mcpack` (`blocks.json`, `terrain_texture.json`,
  `models/*.geo.json`) are still ignored. Addon blocks with no Java counterpart (e.g. the 69
  `sf_afm:*` furniture names in suburban-house) pass through and become missing-model fallback
  cubes and are counted in `--map`.
- **LegacyTerrain (`0x30`) / runtime-id palettes**: Metro Industria is 8,678 legacy-only chunks
  + 31 decodable modern chunks; legacy chunks are skipped and counted (`legacy terrain chunks:
  N not yet supported`), and worlds with zero decodable modern chunks fail with a clear message.
  Runtime-id palettes map to air and are counted (none observed in the five samples).
- **Dimensions / entities / block entities**: only overworld (dim 0) chunks render; Nether/End
  chunks are indexed but not loaded; entities and block-entity state (signs, banners, chests,
  spawners) are not rendered beyond counted ids. The remote Zelda overworld cluster near
  x/z 1,875,000 is excluded by the streaming region.
- **Biomes**: per-cell 3D biome data is not decoded; each chunk gets a uniform biome from its
  dominant Data3D surface-slice id (or Data2D / plains fallback), and 1.18+ biome ids without a
  classic mapping fall back to plains tints.
- **Direction approximations**: Bedrock `direction`/`weirdo_direction` are mapped to
  east/west/south/north; stairs were visually verified, others are documented approximations.
- **Memory / IO**: the whole `db/` byte set is held in memory at open (~71 MB for the 66 MB
  Zelda sample); folder-world watching and lazy table reads are future work. Zelda radius 7
  peaks around 1.07 GB working set in the app.
- **Compression/robustness**: Snappy decoder is tested synthetically but none of the five
  samples used type 1; CRC32C is not verified; blocks with unsupported compression fail their
  table/block (counted as failures/skipped) rather than aborting the world.
