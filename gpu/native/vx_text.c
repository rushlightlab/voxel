// Voxel UI text engine (gpu/native/vx_text.c): DirectWrite single-line shaper + grayscale glyph
// atlas shared with the 2D UI batch (see vx_gpu.h: vx_text_emit / vx_text_measure).
//
// Pipeline:
//   - One IDWriteFactory3 + system font collection per app. Three weights (400 / 500 / 600) are
//     resolved from family "Geist" (fallback "Segoe UI Variable Text" / "Segoe UI").
//   - Per character: if the primary face has the code point (IDWriteFont::HasCharacter) it is
//     used, else the matching weight of the fallback family ("Segoe UI" / "Segoe UI Symbol").
//     This covers the UI's symbols (▾ ⋯ × ·) without a full itemized fallback analyzer.
//   - Advances come from IDWriteFontFace::GetDesignGlyphMetrics scaled by size_px / em (1:1
//     logical pixels; no 96/72 scaling). No kerning pairs for v1.
//   - Rasterization: IDWriteFactory3::CreateGlyphRunAnalysis with
//     DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC + DWRITE_GRID_FIT_MODE_ENABLED +
//     DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE + CreateAlphaTexture(ALIASED_1x1), with 4 horizontal
//     subpixel bins (baselineX = subbin * 0.25, integer baseline y) like the reference UI text
//     engine. Each glyph is cached by (face, em_q4, glyph id, subbin) and shelf-packed into the
//     app's 1024x1024 RGBA8 atlas (white RGB + coverage in A, pixel (0,0) is opaque white).
//   - The atlas lives in the app's mapped UPLOAD buffer; rasterized pixels only change the A
//     channel. vx_text_take_dirty hands the dirty row range to vx_ui_draw, which copies those
//     rows into the DEFAULT-heap atlas texture before drawing the batch.
#include "vx_internal.h"
#include "vx_dwrite.h"
#include <math.h>

// Curated Lucide icon masks (generated): drawn from a reserved band at the bottom of the same
// 1024x1024 UI atlas as text glyphs, so icons share the UI batch / atlas upload path.
#include "voxel_icons.inc"

#define VX_TEXT_DIM ((uint32_t)VX_UI_ATLAS_DIM)
#define VX_TEXT_FACES 9u // 0..2 primary weights, 3..5 fallback (Segoe UI), 6..8 symbol fallback
#define VX_TEXT_GLYPH_CAP 8192u
#define VX_TEXT_METRIC_CAP 4096u
#define VX_TEXT_GLYPH_MAX_PX 192u
#define VX_ICON_STRIDE_PX (VX_ICON_CELL_PX + 2u)
#define VX_ICON_BAND_Y (VX_TEXT_DIM - VX_ICON_CELL_PX - 1u)
_Static_assert(1u + (VX_ICON_COUNT - 1u) * VX_ICON_STRIDE_PX + VX_ICON_CELL_PX < VX_TEXT_DIM,
               "icon band does not fit the UI atlas width");

typedef struct VxTextFace {
    IDWriteFont *font; // kept for HasCharacter
    IDWriteFontFace *face;
    DWRITE_FONT_METRICS metrics;
    bool ok;
} VxTextFace;

typedef struct VxGlyphEntry {
    uint64_t key;
    uint16_t x, y, w, h;
    int16_t bx, by; // bitmap left / top offset relative to the baseline origin (y down)
    uint8_t used;
} VxGlyphEntry;

typedef struct VxMetricEntry {
    uint32_t key;     // ((uint32_t)wi << 16) | (cp & 0xFFFFu)
    float adv_per_px; // design advanceWidth / designUnitsPerEm
    uint16_t gid;
    int8_t fi;        // resolved face index, or -1 if unavailable
    uint8_t used;
} VxMetricEntry;

struct VxText {
    IDWriteFactory3 *factory;
    IDWriteFontCollection *sys;
    VxTextFace faces[VX_TEXT_FACES];
    VxGlyphEntry glyphs[VX_TEXT_GLYPH_CAP];
    VxMetricEntry metrics[VX_TEXT_METRIC_CAP];
    uint8_t *atlas; // CPU-side R8 1024x1024 atlas mirror (alpha coverage, SRV swizzled to (1,1,1,R))
    uint32_t shelf_x, shelf_y, shelf_h;
    uint32_t shelf_bottom; // glyph packing stops above the reserved icon band
    uint32_t dirty_y0, dirty_y1;
    bool ready;
};

// Scratch alpha bitmap reused for every glyph rasterization (UI is single-threaded).
static uint8_t g_vx_text_scratch[VX_TEXT_GLYPH_MAX_PX * VX_TEXT_GLYPH_MAX_PX];

static void icons_blit(VxText *t);

static const WCHAR *const g_primary_families[] = { L"Geist", L"Segoe UI Variable Text", L"Segoe UI" };
static const WCHAR *const g_fallback_families[] = { L"Segoe UI", L"Segoe UI Variable Text" };
static const WCHAR *const g_symbol_families[] = { L"Segoe UI Symbol", L"Segoe UI" };

static int weight_index(uint32_t weight) {
    if (weight == 0u) return 0; // tolerate 0 as regular
    if (weight <= 450u) return 0;
    if (weight <= 550u) return 1;
    return 2;
}

static DWRITE_FONT_WEIGHT dwrite_weight(int wi) {
    switch (wi) {
    case 0: return DWRITE_FONT_WEIGHT_REGULAR;
    case 1: return DWRITE_FONT_WEIGHT_MEDIUM;
    default: return DWRITE_FONT_WEIGHT_SEMI_BOLD;
    }
}

static bool resolve_face(VxText *t, const WCHAR *family, int wi, VxTextFace *out) {
    UINT32 idx = 0u;
    BOOL exists = FALSE;
    if (FAILED(t->sys->lpVtbl->FindFamilyName(t->sys, family, &idx, &exists)) || !exists) return false;
    IDWriteFontFamily *fam = NULL;
    if (FAILED(t->sys->lpVtbl->GetFontFamily(t->sys, idx, &fam)) || !fam) return false;
    IDWriteFont *font = NULL;
    HRESULT hr = fam->lpVtbl->GetFirstMatchingFont(fam, dwrite_weight(wi), DWRITE_FONT_STRETCH_NORMAL,
                                                   DWRITE_FONT_STYLE_NORMAL, &font);
    fam->lpVtbl->Release(fam);
    if (FAILED(hr) || !font) return false;
    IDWriteFontFace *face = NULL;
    hr = font->lpVtbl->CreateFontFace(font, &face);
    if (FAILED(hr) || !face) {
        font->lpVtbl->Release(font);
        return false;
    }
    DWRITE_FONT_METRICS fm;
    memset(&fm, 0, sizeof(fm));
    (void)font->lpVtbl->GetMetrics(font, &fm);
    if (fm.designUnitsPerEm == 0u) fm.designUnitsPerEm = 1000u;
    out->font = font;
    out->face = face;
    out->metrics = fm;
    out->ok = true;
    return true;
}

VxText *vx_text_create(uint8_t *atlas_rgba) {
    if (!atlas_rgba) return NULL;
    VxText *t = (VxText *)calloc(1u, sizeof(VxText));
    if (!t) return NULL;
    t->atlas = atlas_rgba;
    t->dirty_y0 = VX_TEXT_DIM;
    t->dirty_y1 = 0u;
    t->shelf_x = 2u;
    t->shelf_y = 1u;
    t->shelf_h = 0u;
    t->shelf_bottom = VX_ICON_BAND_Y - 1u;
    icons_blit(t);
    t->dirty_y0 = VX_ICON_BAND_Y;
    t->dirty_y1 = VX_ICON_BAND_Y + VX_ICON_CELL_PX;

    HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &UI_IID_IDWriteFactory3,
                                     (IUnknown **)(void **)&t->factory);
    if (FAILED(hr) || !t->factory) {
        vx_log("text: DWriteCreateFactory failed (0x%08lX); UI text disabled", (unsigned long)hr);
        return t;
    }
    hr = t->factory->lpVtbl->GetSystemFontCollection(t->factory, &t->sys, FALSE);
    if (FAILED(hr) || !t->sys) {
        vx_log("text: GetSystemFontCollection failed (0x%08lX); UI text disabled", (unsigned long)hr);
        return t;
    }

    int ok_primary = 0;
    for (int wi = 0; wi < 3; wi++) {
        for (size_t f = 0u; f < sizeof(g_primary_families) / sizeof(g_primary_families[0]); f++) {
            if (resolve_face(t, g_primary_families[f], wi, &t->faces[wi])) {
                ok_primary++;
                break;
            }
        }
    }
    for (int wi = 0; wi < 3; wi++) {
        for (size_t f = 0u; f < sizeof(g_fallback_families) / sizeof(g_fallback_families[0]); f++) {
            if (resolve_face(t, g_fallback_families[f], wi, &t->faces[3 + wi])) break;
        }
        for (size_t f = 0u; f < sizeof(g_symbol_families) / sizeof(g_symbol_families[0]); f++) {
            if (resolve_face(t, g_symbol_families[f], wi, &t->faces[6 + wi])) break;
        }
    }
    t->ready = ok_primary > 0;
    vx_log("text: faces ready=%d (primary %d/3)", (int)t->ready, ok_primary);
    return t;
}

void vx_text_destroy(VxText *t) {
    if (!t) return;
    for (uint32_t i = 0u; i < VX_TEXT_FACES; i++) {
        if (t->faces[i].face) t->faces[i].face->lpVtbl->Release(t->faces[i].face);
        if (t->faces[i].font) t->faces[i].font->lpVtbl->Release(t->faces[i].font);
    }
    if (t->sys) t->sys->lpVtbl->Release(t->sys);
    if (t->factory) t->factory->lpVtbl->Release(t->factory);
    free(t);
}

static float face_em_scale(const VxTextFace *f, float size_px) {
    float du = f->metrics.designUnitsPerEm > 0u ? (float)f->metrics.designUnitsPerEm : 1000.0f;
    return size_px / du;
}

static void line_metrics(const VxText *t, int wi, float size_px, float *ascent, float *descent) {
    const VxTextFace *f = &t->faces[wi];
    if (!f->ok) {
        *ascent = size_px * 0.8f;
        *descent = size_px * 0.2f;
        return;
    }
    float k = face_em_scale(f, size_px);
    *ascent = (float)f->metrics.ascent * k;
    *descent = (float)f->metrics.descent * k;
}

static bool face_has_char(const VxTextFace *f, uint32_t cp) {
    if (!f->ok || !f->font) return false;
    BOOL has = FALSE;
    if (FAILED(f->font->lpVtbl->HasCharacter(f->font, cp, &has))) return false;
    return has != FALSE;
}

// Picks the face (index into t->faces) for code point `cp` at weight index `wi`.
static int pick_face(const VxText *t, int wi, uint32_t cp) {
    if (face_has_char(&t->faces[wi], cp)) return wi;
    if (face_has_char(&t->faces[3 + wi], cp)) return 3 + wi;
    if (face_has_char(&t->faces[6 + wi], cp)) return 6 + wi;
    if (face_has_char(&t->faces[3], cp)) return 3;
    if (face_has_char(&t->faces[6], cp)) return 6;
    if (face_has_char(&t->faces[0], cp)) return 0;
    return -1;
}

static bool glyph_info_unit(const VxTextFace *f, uint32_t cp, uint16_t *gid_out, float *adv_per_px_out) {
    UINT32 u = cp;
    UINT16 gid = 0u;
    if (FAILED(f->face->lpVtbl->GetGlyphIndices(f->face, &u, 1u, &gid))) return false;
    if (gid == 0u) return false;
    DWRITE_GLYPH_METRICS gm;
    memset(&gm, 0, sizeof(gm));
    if (FAILED(f->face->lpVtbl->GetDesignGlyphMetrics(f->face, &gid, 1u, &gm, FALSE))) return false;
    float du = f->metrics.designUnitsPerEm > 0u ? (float)f->metrics.designUnitsPerEm : 1000.0f;
    *gid_out = gid;
    *adv_per_px_out = (float)gm.advanceWidth / du;
    return true;
}

// Looks up (or resolves & caches) the face index, glyph index, and pixel advance for (wi, cp)
// at `size_px`, avoiding repeated HasCharacter / GetGlyphIndices / GetDesignGlyphMetrics COM
// calls across frames.
static bool lookup_metric(VxText *t, int wi, uint32_t cp, float size_px, int *fi_out, uint16_t *gid_out,
                          float *adv_out) {
    uint32_t key = ((uint32_t)(wi & 3) << 16) | (cp & 0xFFFFu);
    uint32_t home = (key * 2654435761u) >> (32u - 12u);
    uint32_t slot = VX_TEXT_METRIC_CAP;
    for (uint32_t probe = 0u; probe < 32u; probe++) {
        uint32_t i = (home + probe) & (VX_TEXT_METRIC_CAP - 1u);
        if (!t->metrics[i].used) {
            slot = i;
            break;
        }
        if (t->metrics[i].key == key) {
            if (t->metrics[i].fi < 0) return false;
            *fi_out = (int)t->metrics[i].fi;
            *gid_out = t->metrics[i].gid;
            *adv_out = t->metrics[i].adv_per_px * size_px;
            return true;
        }
    }
    if (slot == VX_TEXT_METRIC_CAP) slot = home;
    int fi = pick_face(t, wi, cp);
    uint16_t gid = 0u;
    float adv_per_px = 0.0f;
    bool ok = (fi >= 0) && glyph_info_unit(&t->faces[fi], cp, &gid, &adv_per_px);
    VxMetricEntry *me = &t->metrics[slot];
    me->key = key;
    me->adv_per_px = ok ? adv_per_px : 0.0f;
    me->gid = ok ? gid : 0u;
    me->fi = ok ? (int8_t)fi : (int8_t)-1;
    me->used = 1u;
    if (!ok) return false;
    *fi_out = fi;
    *gid_out = gid;
    *adv_out = adv_per_px * size_px;
    return true;
}

// Copies every icon mask into the reserved bottom band of the shared UI atlas. Runs at texture
// creation and again after an atlas reset so icons survive glyph-cache eviction.
static void icons_blit(VxText *t) {
    if (!t || !t->atlas) return;
    const uint32_t cell = VX_ICON_CELL_PX;
    for (uint32_t i = 0u; i < VX_ICON_COUNT; i++) {
        uint32_t ax = 1u + i * VX_ICON_STRIDE_PX;
        for (uint32_t r = 0u; r < cell; r++) {
            memcpy(t->atlas + (size_t)(VX_ICON_BAND_Y + r) * VX_TEXT_DIM + ax,
                   g_vx_icon_alpha[i] + (size_t)r * cell, cell);
        }
    }
}

// Clears the glyph cache and shelf packer and marks the entire atlas dirty (preserving pixel
// (0,0) solid white) when the 1024x1024 atlas or glyph hash table fills up.
static void atlas_reset(VxText *t) {
    memset(t->glyphs, 0, sizeof(t->glyphs));
    memset(t->atlas, 0, (size_t)VX_TEXT_DIM * (size_t)VX_TEXT_DIM);
    t->atlas[0] = 0xFFu; // solid-fill texel (0,0): coverage 1.0 (swizzled to (1,1,1,1))
    t->shelf_x = 2u;
    t->shelf_y = 1u;
    t->shelf_h = 0u;
    t->shelf_bottom = VX_ICON_BAND_Y - 1u;
    icons_blit(t);
    t->dirty_y0 = 0u;
    t->dirty_y1 = VX_TEXT_DIM;
}

// Decodes one UTF-8 code point at s[*pos]; advances *pos. Invalid bytes decode to U+FFFD.
static uint32_t utf8_next(const char *s, size_t len, size_t *pos) {
    const uint8_t *b = (const uint8_t *)s;
    size_t i = *pos;
    if (i >= len) return 0u;
    uint8_t c = b[i++];
    if (c < 0x80u) {
        *pos = i;
        return (uint32_t)c;
    }
    uint32_t cp = 0xFFFDu;
    int extra = 0;
    if ((c & 0xE0u) == 0xC0u) {
        cp = (uint32_t)(c & 0x1Fu);
        extra = 1;
    } else if ((c & 0xF0u) == 0xE0u) {
        cp = (uint32_t)(c & 0x0Fu);
        extra = 2;
    } else if ((c & 0xF8u) == 0xF0u) {
        cp = (uint32_t)(c & 0x07u);
        extra = 3;
    } else {
        *pos = i;
        return 0xFFFDu;
    }
    for (int k = 0; k < extra; k++) {
        if (i >= len || (b[i] & 0xC0u) != 0x80u) {
            *pos = i;
            return 0xFFFDu;
        }
        cp = (cp << 6) | (uint32_t)(b[i++] & 0x3Fu);
    }
    *pos = i;
    return cp;
}

// Rasterizes (or finds) one glyph bitmap at em_q4 size and horizontal subpixel bin; returns the
// cache entry (w/h may be 0 for empty glyphs such as space) or NULL on rasterization failure.
static const VxGlyphEntry *raster_glyph(VxText *t, int fi, uint32_t em_q4, uint16_t gid, uint32_t subbin) {
    uint64_t key = ((uint64_t)(fi & 15) << 34) | ((uint64_t)(em_q4 & 0xFFFFu) << 18) | ((uint64_t)gid << 2) |
                   (uint64_t)(subbin & 3u);
    uint32_t home = (uint32_t)((key * 0x9E3779B97F4A7C15uLL) >> (64u - 13u));
    uint32_t slot = VX_TEXT_GLYPH_CAP;
    for (uint32_t probe = 0u; probe < 64u; probe++) {
        uint32_t i = (home + probe) & (VX_TEXT_GLYPH_CAP - 1u);
        if (!t->glyphs[i].used) {
            slot = i;
            break;
        }
        if (t->glyphs[i].key == key) return &t->glyphs[i];
    }
    if (slot == VX_TEXT_GLYPH_CAP) {
        atlas_reset(t);
        slot = home;
    }

    VxTextFace *f = &t->faces[fi];
    if (!f->ok) return NULL;
    float em_px = (float)em_q4 * 0.25f;
    UINT16 indices[1] = { gid };
    FLOAT advances[1] = { 0.0f };
    DWRITE_GLYPH_OFFSET offsets[1] = { { 0.0f, 0.0f } };
    DWRITE_GLYPH_RUN gr;
    memset(&gr, 0, sizeof(gr));
    gr.fontFace = f->face;
    gr.fontEmSize = em_px;
    gr.glyphCount = 1u;
    gr.glyphIndices = indices;
    gr.glyphAdvances = advances;
    gr.glyphOffsets = offsets;
    gr.isSideways = FALSE;
    gr.bidiLevel = 0u;

    IDWriteGlyphRunAnalysis *analysis = NULL;
    HRESULT hr = t->factory->lpVtbl->CreateGlyphRunAnalysis(
        t->factory, &gr, NULL, DWRITE_RENDERING_MODE1_NATURAL_SYMMETRIC, DWRITE_MEASURING_MODE_NATURAL,
        DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, (FLOAT)(subbin & 3u) * 0.25f, 0.0f,
        &analysis);
    if (FAILED(hr) || !analysis) return NULL;
    RECT bounds;
    memset(&bounds, 0, sizeof(bounds));
    hr = analysis->lpVtbl->GetAlphaTextureBounds(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds);
    if (FAILED(hr)) {
        analysis->lpVtbl->Release(analysis);
        return NULL;
    }
    int32_t bw = bounds.right - bounds.left;
    int32_t bh = bounds.bottom - bounds.top;
    if (bw <= 0 || bh <= 0) {
        // Legitimate empty glyph (e.g. space): cache as empty so we do not re-analyze it.
        analysis->lpVtbl->Release(analysis);
        VxGlyphEntry *e = &t->glyphs[slot];
        memset(e, 0, sizeof(*e));
        e->key = key;
        e->used = 1u;
        return e;
    }
    if ((uint32_t)bw > VX_TEXT_GLYPH_MAX_PX || (uint32_t)bh > VX_TEXT_GLYPH_MAX_PX) {
        analysis->lpVtbl->Release(analysis);
        return NULL;
    }
    uint32_t gw = (uint32_t)bw;
    uint32_t gh = (uint32_t)bh;
    hr = analysis->lpVtbl->CreateAlphaTexture(analysis, DWRITE_TEXTURE_ALIASED_1x1, &bounds, g_vx_text_scratch,
                                              gw * gh);
    analysis->lpVtbl->Release(analysis);
    if (FAILED(hr)) return NULL;

    if (t->shelf_x + gw + 1u >= VX_TEXT_DIM) {
        t->shelf_x = 1u;
        t->shelf_y += t->shelf_h + 1u;
        t->shelf_h = 0u;
    }
    if (t->shelf_y + gh + 1u >= t->shelf_bottom) {
        atlas_reset(t);
        slot = home;
        if (t->shelf_x + gw + 1u >= VX_TEXT_DIM) {
            t->shelf_x = 1u;
            t->shelf_y += t->shelf_h + 1u;
            t->shelf_h = 0u;
        }
        if (t->shelf_y + gh + 1u >= t->shelf_bottom) return NULL;
    }
    uint32_t ax = t->shelf_x;
    uint32_t ay = t->shelf_y;
    for (uint32_t r = 0u; r < gh; r++) {
        const uint8_t *src = g_vx_text_scratch + (size_t)r * gw;
        uint8_t *dst = t->atlas + (size_t)(ay + r) * VX_TEXT_DIM + ax;
        memcpy(dst, src, gw);
    }
    t->shelf_x += gw + 1u;
    if (gh > t->shelf_h) t->shelf_h = gh;
    if (ay < t->dirty_y0) t->dirty_y0 = ay;
    if (ay + gh > t->dirty_y1) t->dirty_y1 = ay + gh;
    VxGlyphEntry *e = &t->glyphs[slot];
    memset(e, 0, sizeof(*e));
    e->key = key;
    e->x = (uint16_t)ax;
    e->y = (uint16_t)ay;
    e->w = (uint16_t)gw;
    e->h = (uint16_t)gh;
    e->bx = (int16_t)bounds.left;
    e->by = (int16_t)bounds.top;
    e->used = 1u;
    return e;
}

uint64_t vx_text_measure_line(VxText *t, const char *text_utf8, float size_px, uint32_t weight) {
    if (!text_utf8) return 0ull;
    return vx_text_measure_line_n(t, text_utf8, strlen(text_utf8), size_px, weight);
}

uint64_t vx_text_measure_line_n(VxText *t, const char *text_utf8, size_t len, float size_px, uint32_t weight) {
    if (!t || !t->ready || !text_utf8 || size_px <= 0.0f) return 0ull;
    int wi = weight_index(weight);
    size_t pos = 0u;
    float w = 0.0f;
    while (pos < len) {
        uint32_t cp = utf8_next(text_utf8, len, &pos);
        if (cp == 0u) break;
        if (cp > 0xFFFFu) cp = 0xFFFDu;
        int fi = -1;
        uint16_t gid = 0u;
        float adv = 0.0f;
        if (lookup_metric(t, wi, cp, size_px, &fi, &gid, &adv)) w += adv;
    }
    float asc = 0.0f, desc = 0.0f;
    line_metrics(t, wi, size_px, &asc, &desc);
    float h = asc + desc;
    int64_t wq = (int64_t)llroundf(w * 64.0f);
    int64_t hq = (int64_t)llroundf(h * 64.0f);
    if (wq < 0) wq = 0;
    if (hq < 0) hq = 0;
    if (wq > 0x7FFFFFFFll) wq = 0x7FFFFFFFll;
    if (hq > 0x7FFFFFFFll) hq = 0x7FFFFFFFll;
    return ((uint64_t)(uint32_t)wq) | (((uint64_t)(uint32_t)hq) << 32);
}

uint32_t vx_text_emit_line(VxText *t, float x, float y, const char *text_utf8, float size_px, uint32_t weight,
                           uint32_t rgba, VxUiVertex *out, uint32_t cap) {
    if (!text_utf8) return 0u;
    return vx_text_emit_line_n(t, x, y, text_utf8, strlen(text_utf8), size_px, weight, rgba, out, cap);
}

uint32_t vx_text_emit_line_n(VxText *t, float x, float y, const char *text_utf8, size_t len, float size_px,
                             uint32_t weight, uint32_t rgba, VxUiVertex *out, uint32_t cap) {
    if (!t || !t->ready || !text_utf8 || !out || cap < 4u || size_px <= 0.0f) return 0u;
    int wi = weight_index(weight);
    float asc = 0.0f, desc = 0.0f;
    line_metrics(t, wi, size_px, &asc, &desc);
    float baseline = roundf(y + asc);
    float em_q4f = roundf(size_px * 4.0f);
    if (em_q4f < 24.0f) em_q4f = 24.0f;
    if (em_q4f > 65535.0f) em_q4f = 65535.0f;
    uint32_t em_q4 = (uint32_t)em_q4f;
    const float inv = 1.0f / (float)VX_TEXT_DIM;

    uint32_t max_quads = cap / 4u;
    uint32_t quads = 0u;
    float pen = x;
    size_t pos = 0u;
    while (pos < len && quads < max_quads) {
        uint32_t cp = utf8_next(text_utf8, len, &pos);
        if (cp == 0u) break;
        if (cp > 0xFFFFu) cp = 0xFFFDu;
        int fi = -1;
        uint16_t gid = 0u;
        float adv = 0.0f;
        if (!lookup_metric(t, wi, cp, size_px, &fi, &gid, &adv)) continue;
        float gx = pen;
        pen += adv;
        int32_t ix = (int32_t)floorf(gx);
        uint32_t subbin = (uint32_t)floorf((gx - (float)ix) * 4.0f) & 3u;
        const VxGlyphEntry *e = raster_glyph(t, fi, em_q4, gid, subbin);
        if (!e || e->w == 0u || e->h == 0u) continue;
        float x0 = (float)ix + (float)e->bx;
        float y0 = baseline + (float)e->by;
        float x1 = x0 + (float)e->w;
        float y1 = y0 + (float)e->h;
        float u0 = (float)e->x * inv;
        float v0 = (float)e->y * inv;
        float u1 = (float)(e->x + e->w) * inv;
        float v1 = (float)(e->y + e->h) * inv;
        VxUiVertex *v = out + (size_t)quads * 4u;
        v[0].x = x0; v[0].y = y0; v[0].u = u0; v[0].v = v0; v[0].rgba = rgba;
        v[1].x = x1; v[1].y = y0; v[1].u = u1; v[1].v = v0; v[1].rgba = rgba;
        v[2].x = x1; v[2].y = y1; v[2].u = u1; v[2].v = v1; v[2].rgba = rgba;
        v[3].x = x0; v[3].y = y1; v[3].u = u0; v[3].v = v1; v[3].rgba = rgba;
        quads++;
    }
    return quads * 4u;
}

// Emits one icon quad (4 vertices, 36x36 mask from the reserved UI atlas band) tinted by `rgba`
// at top-left `(x, y)` with edge `size_px`. No DirectWrite state is involved: icons work even
// when the font system failed to initialize.
uint32_t vx_text_icon_emit(float x, float y, float size_px, uint32_t icon_id, uint32_t rgba,
                           VxUiVertex *out, uint32_t cap) {
    if (!out || cap < 4u || size_px <= 0.0f || icon_id >= VX_ICON_COUNT) return 0u;
    const float inv = 1.0f / (float)VX_TEXT_DIM;
    float ax = 1.0f + (float)icon_id * (float)VX_ICON_STRIDE_PX;
    float ay = (float)VX_ICON_BAND_Y;
    float u0 = ax * inv;
    float v0 = ay * inv;
    float u1 = (ax + (float)VX_ICON_CELL_PX) * inv;
    float v1 = (ay + (float)VX_ICON_CELL_PX) * inv;
    float x1 = x + size_px;
    float y1 = y + size_px;
    out[0].x = x;  out[0].y = y;  out[0].u = u0; out[0].v = v0; out[0].rgba = rgba;
    out[1].x = x1; out[1].y = y;  out[1].u = u1; out[1].v = v0; out[1].rgba = rgba;
    out[2].x = x1; out[2].y = y1; out[2].u = u1; out[2].v = v1; out[2].rgba = rgba;
    out[3].x = x;  out[3].y = y1; out[3].u = u0; out[3].v = v1; out[3].rgba = rgba;
    return 4u;
}

bool vx_text_take_dirty(VxText *t, uint32_t *y0, uint32_t *y1) {
    if (!t || !y0 || !y1) return false;
    if (t->dirty_y1 <= t->dirty_y0) return false;
    *y0 = t->dirty_y0;
    *y1 = t->dirty_y1;
    t->dirty_y0 = VX_TEXT_DIM;
    t->dirty_y1 = 0u;
    return true;
}
