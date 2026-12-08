/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * WXR on ND core (docs/ND_WXR.md): weather radar picture from X-Plane's weather. Pure C, no XPLM.
 *
 * The A380 has a weather radar (EFIS CP WX, the ND's single surveillance overlay, exclusive with TERR);
 * X-Plane exposes no radar image, so the port builds one from XPLMGetWeatherAtLocation:
 *   - a lattice per ND range (WXR_N x WXR_N nodes over +-1.1 x the range, following the aircraft) holds
 *     X-Plane's weather at each node (precipitation at the aircraft's altitude and at the surface,
 *     turbulence, the three cloud layers), refreshed nearest-first every WXR_RESCAN_S;
 *   - each ND cell's reflectivity is interpolated from the nodes for the radar beam at that distance
 *     (auto tilt: centred on the aircraft's altitude, 3.5 degree beam): rain falling below the clouds,
 *     precipitation at altitude, and cumulus / cumulonimbus cells the beam crosses;
 *   - classes (solid, like the A380 WXR): green light, amber moderate, red heavy precipitation, magenta
 *     turbulence in precipitation within 40 NM (TURB AUTO).
 * The ND raster, its geometry, the scan-line sweep and the transport are the terrain display's
 * (a380x_terrain.h TerrDisplay, wx = 1).
 */
#ifndef A380X_WXR_H
#define A380X_WXR_H

#include "a380x_terrain.h"

#define WXR_N 40                    /* lattice nodes per side */
#define WXR_HALF (WXR_N / 2)
#define WXR_COVER 1.1               /* lattice half-width = 1.1 x the range */
#define WXR_RESCAN_S 30.0           /* weather changes slowly: each node again after this */
#define WXR_TURB_NM 40.0            /* A380 turbulence detection range */
#define WXR_BEAM_HALF_DEG 1.75      /* half of a 3.5 degree beam */
#define WXR_MIN_BAND_FT 1500.0f     /* beam half-height close to the aircraft */
#define WXR_GREEN 0.08f             /* reflectivity thresholds (X-Plane precipitation ratio scale) */
#define WXR_AMBER 0.33f
#define WXR_RED 0.66f
#define WXR_TURB 0.4f               /* X-Plane turbulence ratio shown as TURB */

typedef struct {
    int valid;
    float precip_alt, precip_sfc, turb_alt;            /* X-Plane ratios 0..1 */
    float cl_type[3], cl_cov[3], cl_base_ft[3], cl_top_ft[3];   /* type 0 cirrus, 1 stratus, 2 cumulus, 3 CB */
} WxrWeather;

static inline float wxr_clamp01(float v) { return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }

/* Radar reflectivity 0..1 of a node for a beam covering [lo_ft, hi_ft] MSL. Rain falls from stratiform
 * or convective clouds down to the surface (precip_sfc below the highest rain-cloud top); precip_alt is
 * X-Plane's precipitation at the aircraft's altitude; a cumulus / CB layer the beam crosses adds its
 * convective core (CB full weight, cumulus a third), scaled by its rain: a dry cell is faint green at most. */
static inline float wxr_reflectivity(const WxrWeather *w, float lo_ft, float hi_ft)
{
    float rain_top = 0.0f, conv = 0.0f, r;
    int k;
    if (!w || !w->valid) return 0.0f;
    for (k = 0; k < 3; ++k) {
        float cov = w->cl_cov[k], type = w->cl_type[k];
        if (!(cov > 0.05f) || !(w->cl_top_ft[k] > w->cl_base_ft[k])) continue;
        if (type >= 0.5f && w->cl_top_ft[k] > rain_top) rain_top = w->cl_top_ft[k];
        if (type >= 1.5f && w->cl_base_ft[k] <= hi_ft && w->cl_top_ft[k] >= lo_ft) {
            float c = cov * wxr_clamp01((type - 1.5f) / 1.5f);
            if (c > conv) conv = c;
        }
    }
    r = wxr_clamp01(w->precip_alt);
    if (lo_ft < rain_top && w->precip_sfc > r) r = wxr_clamp01(w->precip_sfc);
    if (conv > 0.0f) {
        float wet = fmaxf(wxr_clamp01(w->precip_sfc), wxr_clamp01(w->precip_alt));
        r = fmaxf(r, conv * (0.15f + 0.85f * wet));   /* the radar sees the rain in the cell, not the cloud */
    }
    return r;
}

/* Class of a cell (terrain display class numbering). */
static inline int wxr_class(float refl, float turb, float dist_nm)
{
    if (refl >= WXR_GREEN && turb >= WXR_TURB && dist_nm <= WXR_TURB_NM) return TERR_WX_TURB;
    if (refl >= WXR_RED) return TERR_WX_RED;
    if (refl >= WXR_AMBER) return TERR_WX_AMBER;
    if (refl >= WXR_GREEN) return TERR_WX_GREEN;
    return TERR_NONE;
}

/* Radar beam half-height at a distance (auto tilt keeps the beam centred on the flight level). */
static inline float wxr_band_ft(float dist_nm)
{
    float h = dist_nm * 6076.12f * (float)tan(WXR_BEAM_HALF_DEG * TERR_PI / 180.0);
    return h > WXR_MIN_BAND_FT ? h : WXR_MIN_BAND_FT;
}

/* ---- lattice ------------------------------------------------------------------------------------- */
typedef struct {
    int used;
    float range_nm;
    double lat0, lon0, spacing_nm, last_used;
    int cursor;
    WxrWeather node[WXR_N][WXR_N];
    double probed_at[WXR_N][WXR_N];
} WxrLevel;

/* Node offsets (i, j from the centre) nearest first. */
static inline const signed char (*wxr_order(void))[2]
{
    static signed char order[WXR_N * WXR_N][2];
    static int ready;
    if (!ready) {
        int n = 0, i, j, a, b;
        for (j = 0; j < WXR_N; ++j) for (i = 0; i < WXR_N; ++i) { order[n][0] = (signed char)(i - WXR_HALF); order[n][1] = (signed char)(j - WXR_HALF); ++n; }
        for (a = 1; a < n; ++a) {   /* insertion sort by squared distance (once) */
            signed char t0 = order[a][0], t1 = order[a][1];
            int d = t0 * t0 + t1 * t1;
            for (b = a - 1; b >= 0 && order[b][0] * order[b][0] + order[b][1] * order[b][1] > d; --b) {
                order[b + 1][0] = order[b][0]; order[b + 1][1] = order[b][1];
            }
            order[b + 1][0] = t0; order[b + 1][1] = t1;
        }
        ready = 1;
    }
    return (const signed char (*)[2])order;
}

static inline void wxr_level_init(WxrLevel *L, float range_nm, double lat, double lon, double now)
{
    int i, j;
    memset(L, 0, sizeof(*L));
    L->used = 1; L->range_nm = range_nm; L->lat0 = lat; L->lon0 = lon; L->last_used = now;
    L->spacing_nm = 2.0 * WXR_COVER * range_nm / WXR_N;
    for (j = 0; j < WXR_N; ++j) for (i = 0; i < WXR_N; ++i) L->probed_at[j][i] = -1e9;
}

static inline void wxr_level_node(const WxrLevel *L, int i, int j, double *lat, double *lon)
{
    *lat = L->lat0 + (j - WXR_HALF) * L->spacing_nm / 60.0;
    *lon = terr_wrap180(L->lon0 + (i - WXR_HALF) * L->spacing_nm / (60.0 * cos(L->lat0 * TERR_PI / 180.0)));
}

static inline void wxr_level_fraction(const WxrLevel *L, double lat, double lon, double *fi, double *fj)
{
    *fj = WXR_HALF + (lat - L->lat0) * 60.0 / L->spacing_nm;
    *fi = WXR_HALF + terr_wrap180(lon - L->lon0) * 60.0 * cos(L->lat0 * TERR_PI / 180.0) / L->spacing_nm;
}

/* Keep the aircraft within a quarter of the lattice of its centre: shift by whole nodes (the moved-out
 * edge is dropped, the new edge is unprobed). Returns 1 when shifted. */
static inline int wxr_level_follow(WxrLevel *L, double lat, double lon, double now)
{
    double fi, fj;
    int di, dj, i, j;
    L->last_used = now;
    wxr_level_fraction(L, lat, lon, &fi, &fj);
    di = (int)lround(fi - WXR_HALF); dj = (int)lround(fj - WXR_HALF);
    if (abs(di) <= WXR_N / 4 && abs(dj) <= WXR_N / 4) return 0;
    if (abs(di) >= WXR_N || abs(dj) >= WXR_N) { wxr_level_init(L, L->range_nm, lat, lon, now); return 1; }
    {
        static WxrWeather node[WXR_N][WXR_N];
        static double at[WXR_N][WXR_N];
        for (j = 0; j < WXR_N; ++j) for (i = 0; i < WXR_N; ++i) {
            int si = i + di, sj = j + dj;
            if (si >= 0 && sj >= 0 && si < WXR_N && sj < WXR_N) { node[j][i] = L->node[sj][si]; at[j][i] = L->probed_at[sj][si]; }
            else { memset(&node[j][i], 0, sizeof(WxrWeather)); at[j][i] = -1e9; }
        }
        memcpy(L->node, node, sizeof(node)); memcpy(L->probed_at, at, sizeof(at));
    }
    L->lat0 += dj * L->spacing_nm / 60.0;
    L->lon0 = terr_wrap180(L->lon0 + di * L->spacing_nm / (60.0 * cos(L->lat0 * TERR_PI / 180.0)));
    L->cursor = 0;
    return 1;
}

/* The next node due (never probed, or older than WXR_RESCAN_S), nearest the centre first. 0: none due. */
static inline int wxr_level_next(WxrLevel *L, double now, int *i, int *j)
{
    const signed char (*order)[2] = wxr_order();
    int n;
    for (n = 0; n < WXR_N * WXR_N; ++n) {
        int k = (L->cursor + n) % (WXR_N * WXR_N), ii = WXR_HALF + order[k][0], jj = WXR_HALF + order[k][1];
        if (now - L->probed_at[jj][ii] >= WXR_RESCAN_S) {
            L->cursor = (k + 1) % (WXR_N * WXR_N);
            *i = ii; *j = jj;
            return 1;
        }
    }
    return 0;
}

/* Reflectivity and turbulence at (lat, lon) for the beam [lo, hi]: bilinear over the four nodes; -1
 * when none of them is known yet. */
static inline float wxr_level_sample(const WxrLevel *L, double lat, double lon, float lo_ft, float hi_ft, float *turb)
{
    double fi, fj;
    int i0, j0, a, b, known = 0;
    float r = 0.0f, t = 0.0f;
    wxr_level_fraction(L, lat, lon, &fi, &fj);
    i0 = (int)floor(fi); j0 = (int)floor(fj);
    for (b = 0; b < 2; ++b) for (a = 0; a < 2; ++a) {
        int i = i0 + a, j = j0 + b;
        float wgt = (float)((a ? fi - i0 : 1.0 - (fi - i0)) * (b ? fj - j0 : 1.0 - (fj - j0)));
        const WxrWeather *w;
        if (i < 0 || j < 0 || i >= WXR_N || j >= WXR_N) continue;
        w = &L->node[j][i];
        if (!w->valid) continue;
        ++known;
        r += wgt * wxr_reflectivity(w, lo_ft, hi_ft);
        t += wgt * wxr_clamp01(w->turb_alt);
    }
    *turb = t;
    return known ? r : -1.0f;
}

/* ---- display (TerrDisplay with wx = 1) -------------------------------------------------------- */
static inline int wxr_display_build(TerrDisplay *d, const WxrLevel *L, int budget)
{
    const int total = d->geo.rows * d->geo.cols;
    while (budget-- > 0 && d->build_index < total) {
        int row = d->build_index / d->geo.cols, col = d->build_index % d->geo.cols, cls = TERR_NONE;
        float x, y;
        ++d->build_index;
        terr_cell_center(&d->geo, row, col, &x, &y);
        if (L && terr_in_clip(d->geo.arc, x, y)) {
            double lat, lon;
            float dist = hypotf(x - d->geo.ac_x, y - d->geo.ac_y) / d->geo.px_per_nm, band = wxr_band_ft(dist), turb = 0.0f, refl;
            terr_display_cell_latlon(d, row, col, &lat, &lon);
            refl = wxr_level_sample(L, lat, lon, d->snap.altitude_ft - band, d->snap.altitude_ft + band, &turb);
            ++d->visible_cells;
            if (refl >= 0.0f) { ++d->data_cells; cls = wxr_class(refl, turb, dist); }
        }
        d->next[row][col] = (uint8_t)cls;
    }
    return d->build_index >= total;
}

/* One simulator frame of an ND's weather display (terr_display_update's cycle with the WX build): a new
 * frame every TERR_CYCLE_S, revealed bottom-up by the scan line. Returns 1 when something visible changed. */
static inline int wxr_display_update(TerrDisplay *d, int mode, float range_nm, const TerrAircraft *ac,
                                     const WxrLevel *L, double now, int budget)
{
    TerrGeometry g;
    int changed = 0;
    if (!ac || !terr_geometry(mode, range_nm, &g)) {
        if (!d->on) return 0;
        terr_display_reset(d);
        return 1;
    }
    if (!d->on || !d->wx || d->geo.mode != g.mode || d->geo.range_nm != g.range_nm) {
        terr_display_reset(d);
        d->on = 1; d->wx = 1; d->geo = g; d->cycle_start = now - 2.0 * TERR_CYCLE_S;
        changed = 1;
    }
    if (d->phase == TERR_IDLE && now - d->cycle_start >= TERR_CYCLE_S) {
        d->cycle_start = now; d->snap = *ac;
        terr_display_lattice(d);
        d->phase = TERR_BUILD; d->build_index = 0; d->visible_cells = d->data_cells = 0;
    }
    if (d->phase == TERR_BUILD && wxr_display_build(d, L, budget)) {
        d->phase = TERR_TRANSITION; d->transition_start = now; d->border_y = TERR_IMAGE_BOTTOM + 1;
    }
    changed |= terr_display_reveal(d, now);
    if (changed) ++d->rev;
    return changed;
}
#endif
