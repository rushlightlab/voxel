# `bedrock` — Minecraft Bedrock Edition world decoder

Pure-Blood, read-only access to Bedrock worlds: a `.mcworld` zip container or an extracted world
folder (`level.dat` + `db/`). Decodes LE-NBT metadata, the LevelDB store (SSTables, WAL,
MANIFEST), chunk keys, subchunk block storage, block-entity/biome summaries and produces a chunk
index for streaming. No rendering, asset packs or app integration yet.

## Files

| File | Role |
|---|---|
| `package.blood` | Package `bedrock` (depends on first-party `zip`; tests get `.Fs` + `.Env`) |
| `le_nbt.blood` | Bounded little-endian NBT tree + `parse_level_dat` (8-byte header or bare root) |
| `snappy.blood` | Bounded raw Snappy block decoder (LevelDB compression type 1) |
| `leveldb.blood` | Read-only SSTable / WAL / MANIFEST reader, streaming merge, point lookup |
| `container.blood` | Folder / `.mcworld` zip / in-memory container with junk filtering |
| `world.blood` | `level.dat` info, key parsing, subchunk storage decode, chunk index, inventory |
| `bedrock_tests.blood` | 23 synthetic + env-gated (`VOXEL_BEDROCK_DIR`) tests |
| `../tools/bedscan/` | `bedscan` CLI inspector |

## Format notes (verified on the five sample worlds)

### Container
- A world is `level.dat` + `levelname.txt` + `db/{CURRENT,MANIFEST-*,*.ldb,*.sst,*.log}` at the
  zip root, optionally inside one wrapper folder (detected, ambiguity rejected).
- Ignored junk: any path component starting `._` (AppleDouble), `__MACOSX/`,
  `db_before_paste/`, `db_temp/`, nested `db/db/...`, `LOCK`, `LOG`, `LOG.old`, `chunks.dat`,
  `creation.zip`, non-db files, resource packs. Only needed entries are inflated from the zip;
  `db/` files are extracted once into memory and the zip archive is dropped.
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
  lists 7 live tables of 15 `.ldb` files; the older ones are ignored and WAL ops are merged on
  top. Tombstones hide older table values; highest sequence wins across tables + WAL.
- **Memory**: table file bytes are stored once (on-disk size) and data blocks are inflated one
  at a time during the k-way merge; WAL ops are held sorted. No full key/value map is built.
  Zelda (66 MB zip / 71 MB db) peaks at **~172 MB working set** and scans in ~7.7 s.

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
pub fn Table.lookup(t: Table, user_key: [u8], max_block_bytes: u64) -> Option<InternalEntry>
pub fn parse_log_records(data: [u8]) -> Vec<Vec<u8>> fails { DbError }
pub fn decode_write_batch(record: [u8]) -> Vec<WalOp> fails { DbError }
pub fn open_store(move files: Map<str, Vec<u8>>) -> Store
pub fn Store.scan_next(mut store: Store) -> Option<Entry>   // live deduped keys in order
pub fn Store.reset_scan(mut store: Store)
pub fn Store.get(store: Store, user_key: [u8]) -> Option<Vec<u8>>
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
pub fn chunk_key(x: i32, z: i32, dim: i32, tag: u8, has_y: bool, y: i32) -> Vec<u8>
pub fn decode_subchunk(v: [u8]) -> SubChunk fails { SubChunkError }
pub fn BlockDef.state_key(def: BlockDef) -> str
// ChunkIndex.find / chunk_tags_of / chunk_ys_of / chunks_in_rect / chunks_near
```

`World.scan` yields `ScanResult { index: ChunkIndex, inv: Inventory }`; `index` maps `(x, z, dim)`
to a chunk entry with tag counts and sorted subchunk Y values; `Inventory` holds chunk/subchunk
counts, version histogram, decoded/error counts, block/count map, distinct canonical state set,
air cells, biome histogram, block-entity ids and entity/pending-tick/other record counts.
`Store.get(chunk_key(...))` fetches any individual record (e.g. one subchunk) on demand.

## `bedscan` CLI

```
blood build bedscan.main -o target\bedscan.exe
bedscan <world.mcworld|world-folder> [--top N] [--chunks CX CZ] [--blocks CX CZ [Y]] [--errors N]
```

Prints container/world metadata, DB/manifest/WAL stats, chunk bounds/dimensions, key-tag
histogram, subchunk version histogram, top block names (default `--top 15`), biome slice, entity
and block-entity summaries, timings. `--chunks` dumps one chunk's tags, subchunk versions and
layer palettes; `--blocks` decodes one subchunk (Y defaults to its lowest stored subchunk) and
prints non-air block names/states with counts; `--errors N` limits subchunk error labels.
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

- **Synthetic tests**: 23/23 bedrock tests green; workspace total **264 tests green** (241
  existing + 23 new). `blood check` ok; `blood lint bedrock tools/bedscan` **0 findings**.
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

## Decoded vs deferred / next slices

Decoded: containers, LE-NBT metadata, LevelDB tables + WAL + manifest/fallback, chunk keys and
dimensions, v8/v9 subchunks (NBT and runtime palettes, bits 0..8/16, word-padded indices,
multi-layer), block names + states, air accounting, block-entity ids/counts, Data2D biomes and
Data3D surface biome slice, chunk index with rectangle/near queries and on-demand record lookup.

Deferred / risks for the next slices:
- **Runtime-ID / legacy mapping and asset pack**: Bedrock resource packs use
  `blocks.json`/`terrain_texture.json`/`models/*.geo.json` (not Java blockstates/JSON models);
  palette block names differ from Java (`minecraft:grass`, `leaves`, `planks`, `stonebrick`,
  `stained_hardened_clay`, `stone_block_slab`) and need alias/flatten handling for the model
  baker. Runtime palettes and Metro's numeric LegacyTerrain (`0x30`) have no name mapping yet.
- **Data3D** full 3D biome payload and **LegacyTerrain** numeric columns are deferred; only the
  Data3D surface slice and Data2D biomes are reported. Legacy terrain is counted as unsupported.
- **`.mcworld` resource packs** (`resource_packs/*.mcpack` in Zelda, `world_resource_packs.json`)
  are ignored by the container; a later slice should open these assets or the user's Bedrock
  install, and add a `.mcworld`/folder picker in the app.
- **App integration**: `World.build_index` + `ChunkIndex.chunks_near`/`chunks_in_rect` are ready
  for camera streaming; `Store.get(chunk_key(...))` fetches one subchunk on demand, but callers
  should cache decoded chunks. The whole `db/` byte set is currently held in memory at open
  (~71 MB for the 66 MB sample; acceptable, but lazy per-table/per-block fetch or a watcher for
  folder worlds could be added later).
- **Block semantics for meshing**: layer 1 waterlogging, `liquid_depth`, Bedrock state strings
  vs Java model properties, and block entities/entities beyond counts still need mapping in the
  mesher/app slice.
- **Compression/robustness**: Snappy decoder is tested synthetically but none of the five
  samples used type 1; CRC32C is not verified; blocks with unsupported compression fail their
  table/block (counted as failures/skipped) rather than aborting the world.
