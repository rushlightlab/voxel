// Generates gpu/native/voxel_icons.inc from a curated Lucide icon subset (Lucide is ISC
// licensed; see THIRD_PARTY_NOTICES.md). Run from tools/icons after `npm install`:
//   node gen_icons.mjs
//
// Each icon is rasterized from its 24x24 stroke SVG at 2x the 18 px UI display size into an
// 8-bit alpha mask (36x36 px). vx_text.c blits the masks into a reserved band at the bottom of
// the shared 1024x1024 UI atlas and draws them as tinted quads through vx_icon_emit.
import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { Resvg } from '@resvg/resvg-js'

const CELL = 36
const HERE = path.dirname(fileURLToPath(import.meta.url))
const ROOT = path.resolve(HERE, '..', '..')
const SVG_DIR = path.join(HERE, 'node_modules', 'lucide-static', 'icons')
const OUT = path.join(ROOT, 'gpu', 'native', 'voxel_icons.inc')

// Order matters: it defines the numeric icon ids used by app/ui.blood (ICON_* constants).
const ICONS = [
  ['world', 'globe'],
  ['look', 'palette'],
  ['camera', 'camera'],
  ['finishing', 'sliders-horizontal'],
  ['overlay', 'layers'],
  ['render', 'clapperboard'],
  ['settings', 'settings'],
  ['materials', 'box'],
  ['gallery', 'images'],
  ['panel_close', 'panel-left-close'],
  ['panel_open', 'panel-left-open'],
  ['chevron_down', 'chevron-down'],
  ['chevron_right', 'chevron-right'],
  ['chevron_left', 'chevron-left'],
  ['x', 'x'],
  ['maximize', 'maximize-2'],
  ['home', 'house'],
]

let pkgVersion = '?'
try {
  pkgVersion = JSON.parse(fs.readFileSync(path.join(HERE, 'node_modules', 'lucide-static', 'package.json'), 'utf8')).version
} catch {}

const masks = []
for (const [id, name] of ICONS) {
  const file = path.join(SVG_DIR, `${name}.svg`)
  if (!fs.existsSync(file)) throw new Error(`missing Lucide icon: ${name} (${file})`)
  const svg = fs.readFileSync(file, 'utf8').replaceAll('currentColor', '#ffffff')
  const img = new Resvg(svg, {
    fitTo: { mode: 'width', value: CELL },
    background: 'rgba(0,0,0,0)',
  }).render()
  if (img.width !== CELL || img.height !== CELL) {
    throw new Error(`${name}: expected ${CELL}x${CELL}, got ${img.width}x${img.height}`)
  }
  const alpha = new Uint8Array(CELL * CELL)
  for (let i = 0; i < alpha.length; i++) alpha[i] = img.pixels[i * 4 + 3]
  masks.push(alpha)
}

const lines = []
lines.push('// Generated from Lucide icons by tools/icons/gen_icons.mjs - do not edit.')
lines.push(`// Source: lucide-static ${pkgVersion} (ISC license; see THIRD_PARTY_NOTICES.md).`)
lines.push(`// ${ICONS.length} icons x ${CELL}x${CELL} px 8-bit alpha masks, plus their names:`)
lines.push(`//   ${ICONS.map(([id, name], i) => `${i}=${id}(${name})`).join(', ')}`)
lines.push('#define VX_ICON_COUNT ' + ICONS.length + 'u')
lines.push('#define VX_ICON_CELL_PX ' + CELL + 'u')
lines.push('static const char *const g_vx_icon_names[VX_ICON_COUNT] = {')
for (const [id, name] of ICONS) lines.push(`    "${id} (${name})",`)
lines.push('};')
lines.push('static const uint8_t g_vx_icon_alpha[VX_ICON_COUNT][VX_ICON_CELL_PX * VX_ICON_CELL_PX] = {')
for (let k = 0; k < masks.length; k++) {
  lines.push(`  { // ${ICONS[k][0]} (${ICONS[k][1]})`)
  const a = masks[k]
  for (let r = 0; r < CELL; r++) {
    let row = '    '
    for (let c = 0; c < CELL; c++) {
      row += '0x' + a[r * CELL + c].toString(16).padStart(2, '0') + ','
    }
    lines.push(row)
  }
  lines.push('  },')
}
lines.push('};')
lines.push('')
fs.writeFileSync(OUT, lines.join('\n'))
console.log(`wrote ${OUT}: ${ICONS.length} icons, ${CELL}x${CELL}, ${masks.length * CELL * CELL} mask bytes`)
