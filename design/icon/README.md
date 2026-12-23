# Voxel — app icon

The one icon: **white viewfinder brackets framing a single amber cube on a charcoal tile.**

| Element | Value |
|---|---|
| Tile | `#161616`, 232 × 232 on a 256 grid, corner radius 54, inner hairline white 10% |
| Brackets | `#F2F2F2`, 18 px stroke, round caps and joins |
| Cube | `#E6A23C` (brand amber), isometric hexagon 80 × 92 (with 12 px round-join stroke) |
| Safe area | the mark sits inside a 168 px box centered on the 256 grid (33% clear margin) |

## Files

| File | Use |
|---|---|
| `voxel.ico` | Windows app icon — 16, 20, 24, 32, 40, 48, 64, 128, 256 px (PNG-compressed entries) |
| `voxel-icon.svg` | Master app tile (scalable source for everything above) |
| `voxel-icon-256.png`, `-512.png`, `-1024.png` | PNG exports (installer, store listing, docs, splash) |
| `voxel-mark.svg` | Mark without the tile — white brackets + amber cube, for dark surfaces (top bar) |
| `voxel-mark-ink.svg` | Mark without the tile — charcoal `#1A1A1A` brackets + amber cube, for light surfaces |
| `preview.html` · `preview.png` | Showcase sheet: hero, native sizes, light surface, mark variants |

The icon always keeps its charcoal tile — it does not switch with the light/dark theme. Only the
tile-less mark has a light-surface variant.

## Rules

- Do not recolor the cube away from `#E6A23C`, do not add a gradient or glow, do not rotate or stretch,
  do not place the tile-less white mark on a light surface (use `voxel-mark-ink.svg` there).
- Minimum sizes: tile 16 px; tile-less mark 20 px in the UI (below that use the tile).
- Clear space around the tile: one quarter of the icon width.

## Rebuilding the raster assets

The source of truth is `voxel-icon.svg`. Rasterize it at 1024 × 1024 on a transparent canvas (headless
browser or any SVG renderer), downscale with high-quality bicubic to 512, 256, 128, 64, 48, 40, 32, 24,
20, 16, then pack the 16–256 PNGs into `voxel.ico` (ICO header + 16-byte entries + PNG payloads).
