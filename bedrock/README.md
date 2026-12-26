# `bedrock` — Minecraft Bedrock Edition world decoder

Pure-Blood, read-only access to Bedrock worlds: a `.mcworld` zip container or an extracted world
folder (`level.dat` + `db/`). Decodes LE-NBT metadata, the LevelDB store (SSTables, WAL,
MANIFEST), chunk keys, subchunk block storage, block-entity/biome summaries, maps Bedrock blocks
and states to Java block states for the Java asset/model pipeline, and converts chunks to
`anvil.RawSection`s for rendering. `.mcworld` files and folders render in `voxel.exe` using the
Java client jar's textures and models via alias mapping.

## Files

| File | Role |
|---|---|
| `package.blood` | Package `bedrock` (depends on first-party `zip` + workspace `anvil`/`mcdata`; tests get `.Fs` + `.Env`) |
| `le_nbt.blood` | Bounded little-endian NBT tree + `parse_level_dat` (8-byte header or bare root) |
| `snappy.blood` | Bounded raw Snappy block decoder (LevelDB compression type 1) |
| `leveldb.blood` | Read-only SSTable / WAL / MANIFEST reader, streaming merge, point lookup, key-only scan and prefix range scan (per-table key bounds) |
| `container.blood` | Folder / `.mcworld` zip / in-memory container with junk filtering; zip inflates only manifest-live tables + logs |
| `world.blood` | `level.dat` info, key parsing, subchunk storage decode, compact chunk index, inventory, `is_bedrock_path` |
| `map.blood` | Bedrock block/state → Java block-state alias + property mapping, biome ids, coverage report |
| `bridge.blood` | Chunk decode: subchunks → `anvil.RawSection` (layers, ordering, biomes, connections), index helpers |
| `bedrock_tests.blood` | Synthetic decoder, mapping, bridge, and prefix-scan tests (plus optional env-gated `VOXEL_BEDROCK_DIR` tests) |
| `../tools/bedscan/` | `bedscan` CLI inspector (`--map` coverage report) |

## Format Notes

### Container
- A world is `level.dat` + `levelname.txt` + `db/{CURRENT,MANIFEST-*,*.ldb,*.sst,*.log}` at the
  zip root, optionally inside one wrapper folder (detected, ambiguity rejected).
- Ignored junk: any path component starting `._` (AppleDouble), `__MACOSX/`,
  `db_before_paste/`, `db_temp/`, nested `db/db/...`, `LOCK`, `LOG`, `LOG.old`, `chunks.dat`,
  `creation.zip`, non-db files, and embedded resource packs.
- Only needed entries are inflated from `.mcworld` zips: `db/CURRENT` and its `MANIFEST-*` are
  read first to resolve live table numbers, then only those live `.ldb`/`.sst` tables (plus
  `*.log` WAL files) are inflated; if `CURRENT`/MANIFEST is missing or unparseable every table is
  extracted as a fallback. Extracted `db/` files are held once in memory and the zip archive is
  dropped.

### `level.dat`
- Header: `u32 LE version` (1..100 treated as header, raw root otherwise), `u32 LE payload_len`,
  then a root LE-NBT compound (fields live at the root, without Java's `Data` wrapper).
- Fields read: `LevelName` (fallback `levelname.txt`), `StorageVersion`, `WorldVersion`,
  `NetworkVersion`, `InventoryVersion`, `MinimumCompatibleClientVersion`, `Generator`,
  `SpawnX/Y/Z` (`SpawnY == 32767` is treated as invalid with fallback 64), `RandomSeed`,
  `LastPlayed`, `FlatWorldLayers`.

### LevelDB
- Standard LevelDB magic (`0xdb4775248b80fb57`) and RocksDB magic (`0x88e241b785f4cff7`) are
  accepted with 48-byte footers.
- Supported block compression types: **0 = none, 1 = Snappy, 2 = zlib, 4 = raw deflate** (Bedrock's
  primary format).
- Entries are prefix-compressed with restart arrays; internal keys are `user_key` + 8-byte trailer
  (byte 0 = value type `1=put / 0=delete`, bytes 1..8 = 7-byte LE sequence number).
- **WAL `.log`**: 32 KiB block-framed records (FULL/FIRST/MIDDLE/LAST) containing WriteBatch
  put/delete operations merged on top of tables.
- **MANIFEST**: `CURRENT` → manifest log records of VersionEdits (tags 1..7, 9). Unknown tags or
  malformed edits fall back to scanning every `.ldb`/`.sst` present. Tombstones hide older table
  values; highest sequence wins across tables + WAL.

### Chunk Keys & Subchunk Payloads
- Overworld keys: 9 bytes `[x i32 LE][z i32 LE][tag u8]`; SubChunkPrefix (`0x2f`) adds `[y i8]`
  (10 bytes). Non-overworld dimensions insert `[dim i32 LE]` (13 / 14 bytes).
- Subchunk payloads (`0x2f`): v8 and v9 supported (layer 0 = blocks, layer 1 = waterlogged/extra
  layer). Uniform (`bits == 0`) and word-packed (`bits > 0`) paletted storage with LE-NBT or
  runtime-id palettes are decoded. LegacyTerrain (`0x30`) chunks are counted and skipped.
- Biomes: `Data2D` (`0x2d`) 256 trailing `u8` biome ids and `Data3D` (`0x2b`) leading 512-byte
  surface slice (`256 u16 LE` ids) are decoded.

## Public API

```blood
// le_nbt.blood
pub fn parse_root(data: [u8]) -> LeRoot fails { LeNbtError }
pub fn parse_root_at(data: [u8], pos: u64) -> (LeRoot, u64) fails { LeNbtError }
pub fn parse_level_dat(data: [u8]) -> LeRoot fails { LeNbtError }

// snappy.blood
pub fn decode_snappy(data: [u8], max_out: u64) -> Vec<u8> fails { SnappyError }

// leveldb.blood
pub fn open_table(move name: str, move bytes: Vec<u8>, max_block_bytes: u64) -> Table fails { DbError }
pub fn open_store(move files: Map<str, Vec<u8>>) -> Store
pub fn Store.scan_next(mut store: Store) -> Option<Entry>
pub fn Store.scan_next_key_into(mut store: Store, mut out: Vec<u8>) -> bool
pub fn Store.get(store: Store, user_key: [u8]) -> Option<Vec<u8>>
pub fn Store.get_prefix(store: Store, prefix: [u8]) -> Vec<(Vec<u8>, Vec<u8>)>

// container.blood
pub fn open_container(path: str) -> Container needs { std.sys.Fs } fails { ContainerError }
pub fn open_folder(picked: str) -> Container needs { std.sys.Fs } fails { ContainerError }
pub fn open_zip_bytes(origin: str, bytes: [u8]) -> Container fails { ContainerError }
pub fn open_from_memory(move files: Map<str, Vec<u8>>, origin: str) -> Container fails { ContainerError }

// world.blood
pub fn open_world(path: str) -> World needs { std.sys.Fs } fails { WorldError }
pub fn World.scan(mut world: World) -> ScanResult
pub fn World.build_index(mut world: World) -> ChunkIndex
pub fn decode_subchunk(v: [u8]) -> SubChunk fails { SubChunkError }

// map.blood & bridge.blood
pub fn map_block(name: str, props: [mcdata.Property]) -> MappedState
pub fn decode_chunk(world: World, index: ChunkIndex, cx: i32, cz: i32, dim: i32) -> DecodedChunk
pub fn is_bedrock_path(path: str) -> bool needs { std.sys.Fs }
```

## Bedrock → Java State Mapping & Bridge

- `map_block` maps pre-flattening Bedrock block names, coloured/typed fans, slabs, stairs, doors,
  trapdoors, buttons, walls, crops, candles, redstone components, and utility blocks to canonical
  Java block states (`minecraft:<path>` + sorted properties). Unknown names pass through unchanged.
- `decode_chunk` fetches all live records for a chunk via a single `Store.get_prefix` range scan,
  decodes v8/v9 subchunks, applies layer-1 water rules (layer 1 used when layer 0 is air),
  synthesizes same-section fence / glass-pane / iron-bar connections, and emits `anvil.RawSection`s
  in sorted subchunk Y order with a uniform dominant surface biome.

## `bedscan` CLI

```powershell
blood build bedscan.main -o target\bedscan.exe
target\bedscan.exe <world.mcworld|world-folder> [--top N] [--chunks CX CZ] [--blocks CX CZ [Y]]
                   [--errors N] [--states] [--map [--jar PATH]]
```

Prints container/world metadata, LevelDB/manifest/WAL stats, chunk bounds/dimensions, key-tag and
subchunk version histograms, top block names, biome/entity summaries, and (with `--map`) Java-asset
mapping coverage. Exit codes: `0` ok, `2` bad args / invalid container, `1` decode failure.
