// =============================================================================
//  df_gpu_kernels.h  -  the per pixel work of the DaviFilm engine (df_engine.h
//  dfRender, normal view) as GPU kernels.
//
//  One source, two compilers:
//    * Metal (macOS): compiled at run time by df_metal.mm; the image stays on
//      the GPU in DaVinci Resolve (no copy to the CPU and back per frame)
//    * C++: dfGpuEmulate() in df_gpu.h runs the same functions on the CPU, so
//      the kernels are tested against dfRender on every OS (tests/gpu_test.cpp)
//  The colour stages are the CPU engine's 3D LUTs (built on the CPU when a
//  parameter changes), the display tables, grain plates and blur grids are the
//  same data as well: only the per pixel arithmetic moves to the GPU.
//  Keep this file plain: scalar parameters, float3 maths, no library calls
//  beyond floor / exp2 / log2.
// =============================================================================
#ifndef DF_GPU_KERNELS_H
#define DF_GPU_KERNELS_H

#ifdef __METAL_VERSION__
#include <metal_stdlib>
using namespace metal;
#define DFK_DEV device
#define DFK_CON constant
#define DFK_F3(x, y, z) float3((x), (y), (z))
#define DFK_FLOOR(v) floor(v)
#define DFK_EXP2(v) precise::exp2(v)
#define DFK_LOG2(v) precise::log2(v)
#define DFK_BITS(v) as_type<uint>(v)
typedef uint dfk_uint;
#else
#include <cmath>
#include <cstdint>
#include <cstring>
#define DFK_DEV
#define DFK_CON
#define DFK_F3(x, y, z) make_float3((x), (y), (z))
#define DFK_FLOOR(v) std::floor(v)
#define DFK_EXP2(v) std::exp2(v)
#define DFK_LOG2(v) std::log2(v)
static inline uint32_t dfk_bits(float v) { uint32_t b; std::memcpy(&b, &v, 4); return b; }
#define DFK_BITS(v) dfk_bits(v)
typedef uint32_t dfk_uint;
#endif

// grain plate sizes (DFGrainPlates::NA / NB)
#define DFK_NA 2048
#define DFK_NB 1531
// display table (DFEncoder) and grain response table (DFGrainResponse) layouts
#define DFK_ENC_SHIFT 15
#define DFK_ENC_BASE ((dfk_uint)(127 - 60) << 8)
#define DFK_ENC_MIN 8.67361738e-19f
#define DFK_RESP_LO (-16.0f)
#define DFK_RESP_HI 16.0f
#define DFK_RESP_N 1024

// every value one frame needs (scalars only: the same layout in C++ and Metal)
struct DFKParams {
    // picture (= source image bounds) and the buffers
    int W, H;
    int sc, dc;                    // components per pixel (3 or 4)
    int srcRow, dstRow;            // row strides in floats (buffer row 0 = bottom of the picture)
    int dstX0, dstY0;              // destination bounds origin, relative to the source bounds
    int dstW, dstH;                // destination bounds size
    int winX0, winY0, winX1, winY1;  // render window, relative to the source bounds (buffer rows)
    // gate weave (whole picture shift, bilinear)
    int weave, weaveSX;
    float weaveTX, weaveY;
    float flicker;
    // colour stages: 0 grade, 1 energy source, 2 film, 3 output
    int lutOn[4], lutN[4];
    float lutLo[4], lutHi[4], lutScale[4];
    int encOn;                     // output LUT gives display linear light: gamut map + encode
    float gamut;
    // halation / bloom grids: 0 halation, 1 halation core, 2 bloom
    int gridOn[3], gridF[3], gridW[3], gridH[3], gridC[3];
    int graded;                    // the graded picture is kept in a buffer (energy pass)
    float eDI, halT, bloomT;
    float tintR, tintG, tintB, coreR, coreG, coreB;
    float halAmt, bloomAmt;
    // grain
    int grainOn, grainMode;        // mode 0 mono, 1 one layer per channel, 2 mix
    float chroma, grainK;
    int ayo, byo;
    int axo[4], bxo[4];
    float wa[4], wb[4], gk[4];
};

// ---------------------------------------------------------------------------
//  helpers
// ---------------------------------------------------------------------------
inline float dfk_sane(float v) { return v > -1.0e4f ? (v < 1.0e4f ? v : 1.0e4f) : (v == v ? -1.0e4f : 0.0f); }
inline float dfk_sane_out(float v) { return v == v ? (v > -65504.0f ? (v < 65504.0f ? v : 65504.0f) : -65504.0f) : 0.0f; }
inline int dfk_clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }
inline float dfk_fmin(float a, float b) { return (a < b || b != b) ? a : b; }
inline float dfk_fmax(float a, float b) { return (a > b || b != b) ? a : b; }

inline float dfk_di_decode(float t) {
    if (t <= 0.02740668f) return t / 10.44426855f;
    return DFK_EXP2(t / 0.07329248f - 7.0f) - 0.0075f;
}
inline float dfk_di_encode(float x) {
    if (x <= 0.00262409f) return x * 10.44426855f;
    return (DFK_LOG2(x + 0.0075f) + 7.0f) * 0.07329248f;
}
inline float3 dfk_decode3(float3 c) { return DFK_F3(dfk_di_decode(c.x), dfk_di_decode(c.y), dfk_di_decode(c.z)); }
inline float3 dfk_encode3(float3 c) { return DFK_F3(dfk_di_encode(c.x), dfk_di_encode(c.y), dfk_di_encode(c.z)); }

// source pixel (x, yTop), yTop = 0 is the top row of the picture
inline float3 dfk_src(DFK_CON const DFKParams& p, DFK_DEV const float* s, int x, int yTop) {
    const long i = (long)(p.H - 1 - yTop) * p.srcRow + (long)x * p.sc;
    return DFK_F3(dfk_sane(s[i]), dfk_sane(s[i + 1]), dfk_sane(s[i + 2]));
}

// source pixel with the gate weave of the frame (as dfRender's readRow)
inline float3 dfk_read(DFK_CON const DFKParams& p, DFK_DEV const float* s, int x, int y) {
    if (p.weave == 0) return dfk_src(p, s, x, y);
    const float fy = (float)y - p.weaveY;
    const int y0 = (int)DFK_FLOOR(fy);
    const float ty = fy - (float)y0;
    const int ya = dfk_clampi(y0, 0, p.H - 1), yb = dfk_clampi(y0 + 1, 0, p.H - 1);
    const bool two = ty > 1.0e-4f && yb != ya;
    const int xa = dfk_clampi(x - p.weaveSX - 1, 0, p.W - 1), xb = dfk_clampi(x - p.weaveSX, 0, p.W - 1);
    float3 a = dfk_src(p, s, xa, ya), b = dfk_src(p, s, xb, ya);
    if (two) {
        a = a + (dfk_src(p, s, xa, yb) - a) * ty;
        b = b + (dfk_src(p, s, xb, yb) - b) * ty;
    }
    return b + (a - b) * p.weaveTX;
}

// 3D LUT, tetrahedral (DFLut3D::apply), input clamped to the LUT domain
inline float3 dfk_lut(DFK_CON const DFKParams& p, int k, DFK_DEV const float* d, float3 c) {
    const float lo = p.lutLo[k], hi = p.lutHi[k], sc = p.lutScale[k];
    const int n = p.lutN[k];
    c = DFK_F3(c.x > lo ? (c.x < hi ? c.x : hi) : lo, c.y > lo ? (c.y < hi ? c.y : hi) : lo,
               c.z > lo ? (c.z < hi ? c.z : hi) : lo);
    const float fx = (c.x - lo) * sc, fy = (c.y - lo) * sc, fz = (c.z - lo) * sc;
    const int x = min((int)fx, n - 2), y = min((int)fy, n - 2), z = min((int)fz, n - 2);
    const float dx = fx - (float)x, dy = fy - (float)y, dz = fz - (float)z;
    const long sx = 3, sy = (long)n * 3, sz = (long)n * n * 3;
    const long b0 = (long)z * sz + (long)y * sy + (long)x * sx;
    const float hiF = max(dx, max(dy, dz)), loF = min(dx, min(dy, dz));
    const float mid = max(min(dx, dy), min(max(dx, dy), dz));
    const long a = (dx >= dy && dx >= dz) ? sx : (dy >= dz ? sy : sz);
    const long l = (dx <= dy && dx <= dz && a != sx) ? sx : ((dy <= dz && a != sy) ? sy : (a != sz ? sz : sy));
    const long b = sx + sy + sz - l;
    const float w0 = 1.0f - hiF, w1 = hiF - mid, w2 = mid - loF, w3 = loF;
    const long q = b0 + sx + sy + sz;
    return DFK_F3(w0 * d[b0] + w1 * d[b0 + a] + w2 * d[b0 + b] + w3 * d[q],
                  w0 * d[b0 + 1] + w1 * d[b0 + a + 1] + w2 * d[b0 + b + 1] + w3 * d[q + 1],
                  w0 * d[b0 + 2] + w1 * d[b0 + a + 2] + w2 * d[b0 + b + 2] + w3 * d[q + 2]);
}

// display encoding through the DFEncoder table
inline float dfk_enc1(DFK_DEV const float* t, float o) {
    o = o > 0.0f ? (o < 1.0f ? o : 1.0f) : 0.0f;
    if (o < DFK_ENC_MIN) return t[0] + (t[1] - t[0]) * (o * (1.0f / DFK_ENC_MIN));
    const dfk_uint b = DFK_BITS(o);
    const dfk_uint i = (b >> DFK_ENC_SHIFT) - DFK_ENC_BASE;
    const float f = (float)(b & ((1u << DFK_ENC_SHIFT) - 1u)) * (1.0f / (float)(1u << DFK_ENC_SHIFT));
    return t[i + 2] + (t[i + 3] - t[i + 2]) * f;
}
inline float3 dfk_encode_display(DFK_CON const DFKParams& p, DFK_DEV const float* t, float3 o) {
    if (!(o.x >= 0.0f && o.y >= 0.0f && o.z >= 0.0f) && p.gamut > 0.0f) {       // df_gamut_compress
        const float Y = dfk_fmax(0.2126f * o.x + 0.7152f * o.y + 0.0722f * o.z, 0.0f);
        const float mn = dfk_fmin(o.x, dfk_fmin(o.y, o.z));
        if (!(mn >= 0.0f)) {
            float k = Y / (Y - mn + 1.0e-6f);
            k = 1.0f + (k - 1.0f) * p.gamut;
            o = DFK_F3(Y + (o.x - Y) * k, Y + (o.y - Y) * k, Y + (o.z - Y) * k);
        }
    }
    return DFK_F3(dfk_enc1(t, o.x), dfk_enc1(t, o.y), dfk_enc1(t, o.z));
}

inline float dfk_resp(DFK_DEV const float* t, float stops) {
    float u = (stops - DFK_RESP_LO) * ((float)DFK_RESP_N / (DFK_RESP_HI - DFK_RESP_LO));
    u = u > 0.0f ? (u < (float)DFK_RESP_N ? u : (float)DFK_RESP_N) : 0.0f;
    const int i = (int)u;
    return t[i] + (t[i + 1] - t[i]) * (u - (float)i);
}

// one grain layer value (DFGrainPlates::Layer) at (x, y), colour layer 'slot'
inline float dfk_layer(DFK_CON const DFKParams& p, DFK_DEV const float* A, DFK_DEV const float* B, int slot, int x, int y) {
    const long ra = (long)((y + p.ayo) & (DFK_NA - 1)) * DFK_NA, rb = (long)((y + p.byo) % DFK_NB) * DFK_NB;
    float v = A[ra + ((p.axo[slot] + x) & (DFK_NA - 1))] * p.wa[slot] + B[rb + (p.bxo[slot] + x) % DFK_NB] * p.wb[slot];
    if (p.gk[slot] != 0.0f) v = v + p.gk[slot] * (v * v - 1.0f);
    return v;
}
inline float3 dfk_grain_noise(DFK_CON const DFKParams& p, DFK_DEV const float* A, DFK_DEV const float* B, int x, int y) {
    const float cm = 1.0f - p.chroma;
    if (p.grainMode == 0) { const float v = dfk_layer(p, A, B, 0, x, y) * cm; return DFK_F3(v, v, v); }
    const float r = dfk_layer(p, A, B, 1, x, y), g = dfk_layer(p, A, B, 2, x, y), b = dfk_layer(p, A, B, 3, x, y);
    if (p.grainMode == 1) return DFK_F3(r * p.chroma, g * p.chroma, b * p.chroma);
    const float vm = dfk_layer(p, A, B, 0, x, y) * cm;
    return DFK_F3(vm + r * p.chroma, vm + g * p.chroma, vm + b * p.chroma);
}

// bilinear read-back of a blur grid at full resolution pixel (x, y), channel c (DFBlurGrid::sampleRow)
inline float dfk_grid(DFK_CON const DFKParams& p, int k, DFK_DEV const float* g, int x, int y, int c) {
    const int f = p.gridF[k], w = p.gridW[k], h = p.gridH[k], C = p.gridC[k];
    float gy = ((float)y + 0.5f) / (float)f - 0.5f;
    gy = min(max(gy, 0.0f), (float)(h - 1));
    const int y0 = min((int)gy, h - 2 < 0 ? 0 : h - 2), y1 = min(y0 + 1, h - 1);
    const float ty = gy - (float)y0;
    float gx = ((float)x + 0.5f) / (float)f - 0.5f;
    gx = min(max(gx, 0.0f), (float)(w - 1));
    const int x0 = min((int)gx, w - 2 < 0 ? 0 : w - 2);
    const float tx = gx - (float)x0;
    const int x1 = C == 1 ? (x0 < w - 1 ? x0 + 1 : w - 1) : min(x0 + 1, w - 1);
    const long r0 = (long)y0 * w * C, r1 = (long)y1 * w * C;
    const float a = g[r0 + x0 * C + c] * (1.0f - ty) + g[r1 + x0 * C + c] * ty;
    const float b = g[r0 + x1 * C + c] * (1.0f - ty) + g[r1 + x1 * C + c] * ty;
    return C == 1 ? a + (b - a) * tx : a * (1.0f - tx) + b * tx;
}

// ---------------------------------------------------------------------------
//  the passes (one call = one thread)
// ---------------------------------------------------------------------------
// 1. graded picture (kept for the energy pass and the pixel pass)
inline void dfk_grade_px(DFK_CON const DFKParams& p, DFK_DEV const float* src, DFK_DEV const float* lutG,
                         DFK_DEV float* G, int x, int y) {
    float3 c = dfk_read(p, src, x, y);
    if (p.lutOn[0] != 0) c = dfk_lut(p, 0, lutG, c);
    const long i = ((long)y * p.W + x) * 3;
    G[i] = c.x; G[i + 1] = c.y; G[i + 2] = c.z;
}

// 2. halation / bloom energy of one grid cell (box average of its pixels)
inline void dfk_energy_cell(DFK_CON const DFKParams& p, int k, DFK_DEV const float* src, DFK_DEV const float* G,
                            DFK_DEV const float* lutE, DFK_DEV float* grid, int gx, int gy) {
    const int f = p.gridF[k];
    const int xe = min(p.W, gx * f + f), ye = min(p.H, gy * f + f);
    float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f;
    for (int y = gy * f; y < ye; y++) {
        float r0 = 0.0f, r1 = 0.0f, r2 = 0.0f;
        for (int x = gx * f; x < xe; x++) {
            float3 d;
            if (p.lutOn[1] != 0) d = dfk_lut(p, 1, lutE, dfk_read(p, src, x, y));
            else { const long i = ((long)y * p.W + x) * 3; d = DFK_F3(G[i], G[i + 1], G[i + 2]); }
            if (!(d.x >= p.eDI || d.y >= p.eDI || d.z >= p.eDI)) continue;
            const float3 lin = dfk_decode3(d);
            if (k == 2) {                                       // df_bloom_energy_t
                const float ex = max(lin.x - p.bloomT, 0.0f), ey = max(lin.y - p.bloomT, 0.0f), ez = max(lin.z - p.bloomT, 0.0f);
                r0 += ex / (1.0f + ex / 5.76f); r1 += ey / (1.0f + ey / 5.76f); r2 += ez / (1.0f + ez / 5.76f);
            } else {                                            // df_halation_energy_t
                const float l = 0.55f * lin.x + 0.35f * lin.y + 0.10f * lin.z;
                const float kk = p.halT * 0.5f, v = l - p.halT + kk;
                if (v <= 0.0f) continue;
                const float e = v < 2.0f * kk ? v * v / (4.0f * kk) : l - p.halT;
                r0 += e / (1.0f + e / 5.76f);
            }
        }
        s0 += r0; s1 += r1; s2 += r2;
    }
    const float inv = 1.0f / (float)((xe - gx * f) * (ye - gy * f));
    const int C = p.gridC[k];
    const long o = ((long)gy * p.gridW[k] + gx) * C;
    grid[o] = s0 * inv;
    if (C == 3) { grid[o + 1] = s1 * inv; grid[o + 2] = s2 * inv; }
}

// 3. one box blur pass (dfBoxPass): along a row (horizontal) or a column, one channel
inline void dfk_box_row(int w, int C, int r, DFK_DEV const float* s, DFK_DEV float* d, int y, int c) {
    const float inv = 1.0f / (float)(2 * r + 1);
    s += (long)y * w * C; d += (long)y * w * C;
    float acc = 0.0f;
    for (int i = -r; i <= r; i++) acc += s[dfk_clampi(i, 0, w - 1) * C + c];
    for (int x = 0; x < w; x++) {
        d[x * C + c] = acc * inv;
        acc += s[min(x + r + 1, w - 1) * C + c] - s[max(x - r, 0) * C + c];
    }
}
inline void dfk_box_col(int w, int h, int C, int r, DFK_DEV const float* s, DFK_DEV float* d, int k) {
    const float inv = 1.0f / (float)(2 * r + 1);
    const long rowLen = (long)w * C;
    float acc = 0.0f;
    for (int i = -r; i <= r; i++) acc += s[(long)dfk_clampi(i, 0, h - 1) * rowLen + k];
    for (int y = 0; y < h; y++) {
        d[(long)y * rowLen + k] = acc * inv;
        acc += s[(long)min(y + r + 1, h - 1) * rowLen + k] - s[(long)max(y - r, 0) * rowLen + k];
    }
}

// 4. the picture: grade -> + halation / bloom -> film -> + grain -> output -> display
inline void dfk_final_px(DFK_CON const DFKParams& p, DFK_DEV const float* src, DFK_DEV float* dst, DFK_DEV const float* G,
                         DFK_DEV const float* lutG, DFK_DEV const float* lutF, DFK_DEV const float* lutO,
                         DFK_DEV const float* enc, DFK_DEV const float* resp, DFK_DEV const float* plA, DFK_DEV const float* plB,
                         DFK_DEV const float* gH, DFK_DEV const float* gC, DFK_DEV const float* gB, int x, int y) {
    const int row = p.H - 1 - y;                                // buffer row
    if (x < p.winX0 || x >= p.winX1 || row < p.winY0 || row >= p.winY1) return;
    const int dx = x - p.dstX0, dy = row - p.dstY0;
    if (dx < 0 || dx >= p.dstW || dy < 0 || dy >= p.dstH) return;
    float3 t;
    if (p.graded != 0) { const long i = ((long)y * p.W + x) * 3; t = DFK_F3(G[i], G[i + 1], G[i + 2]); }
    else {
        t = dfk_read(p, src, x, y);
        if (p.lutOn[0] != 0) t = dfk_lut(p, 0, lutG, t);
    }
    t = t + p.flicker;
    const float hv = p.gridOn[0] != 0 ? dfk_grid(p, 0, gH, x, y, 0) : 0.0f;
    const float cv = p.gridOn[1] != 0 ? dfk_grid(p, 1, gC, x, y, 0) : 0.0f;
    float bx = 0.0f, by = 0.0f, bz = 0.0f;
    if (p.gridOn[2] != 0) { bx = dfk_grid(p, 2, gB, x, y, 0); by = dfk_grid(p, 2, gB, x, y, 1); bz = dfk_grid(p, 2, gB, x, y, 2); }
    if (hv != 0.0f || cv != 0.0f || bx != 0.0f || by != 0.0f || bz != 0.0f) {
        const float3 add = DFK_F3((p.tintR * hv + p.coreR * cv) * p.halAmt + bx * p.bloomAmt,
                                  (p.tintG * hv + p.coreG * cv) * p.halAmt + by * p.bloomAmt,
                                  (p.tintB * hv + p.coreB * cv) * p.halAmt + bz * p.bloomAmt);
        t = dfk_encode3(dfk_decode3(t) + add);
    }
    if (p.lutOn[2] != 0) t = dfk_lut(p, 2, lutF, t);
    if (p.grainOn != 0) {
        const float l = (t.x + t.y + t.z) * (1.0f / 3.0f);
        t = t + dfk_grain_noise(p, plA, plB, x, y) * (p.grainK * dfk_resp(resp, (l - 0.33604f) * (1.0f / 0.07329248f)));
    }
    if (p.lutOn[3] != 0) {
        t = dfk_lut(p, 3, lutO, t);
        if (p.encOn != 0) t = dfk_encode_display(p, enc, t);
    }
    const long o = (long)dy * p.dstRow + (long)dx * p.dc;
    dst[o] = dfk_sane_out(t.x); dst[o + 1] = dfk_sane_out(t.y); dst[o + 2] = dfk_sane_out(t.z);
    if (p.dc == 4) dst[o + 3] = p.sc == 4 ? src[(long)row * p.srcRow + (long)x * p.sc + 3] : 1.0f;
}

#ifdef __METAL_VERSION__
// ---------------------------------------------------------------------------
//  Metal entry points
// ---------------------------------------------------------------------------
kernel void dfk_grade(constant DFKParams& p [[buffer(0)]], device const float* src [[buffer(1)]],
                      device const float* lutG [[buffer(2)]], device float* G [[buffer(3)]], uint2 id [[thread_position_in_grid]]) {
    if ((int)id.x >= p.W || (int)id.y >= p.H) return;
    dfk_grade_px(p, src, lutG, G, (int)id.x, (int)id.y);
}
struct DFKGridArgs { int k; };
kernel void dfk_energy(constant DFKParams& p [[buffer(0)]], device const float* src [[buffer(1)]],
                       device const float* G [[buffer(2)]], device const float* lutE [[buffer(3)]], device float* grid [[buffer(4)]],
                       constant DFKGridArgs& a [[buffer(5)]], uint2 id [[thread_position_in_grid]]) {
    if ((int)id.x >= p.gridW[a.k] || (int)id.y >= p.gridH[a.k]) return;
    dfk_energy_cell(p, a.k, src, G, lutE, grid, (int)id.x, (int)id.y);
}
struct DFKBoxArgs { int w, h, C, r; };
kernel void dfk_box_h(constant DFKBoxArgs& a [[buffer(0)]], device const float* s [[buffer(1)]], device float* d [[buffer(2)]],
                      uint id [[thread_position_in_grid]]) {
    if ((int)id >= a.h * a.C) return;
    dfk_box_row(a.w, a.C, a.r, s, d, (int)id / a.C, (int)id % a.C);
}
kernel void dfk_box_v(constant DFKBoxArgs& a [[buffer(0)]], device const float* s [[buffer(1)]], device float* d [[buffer(2)]],
                      uint id [[thread_position_in_grid]]) {
    if ((int)id >= a.w * a.C) return;
    dfk_box_col(a.w, a.h, a.C, a.r, s, d, (int)id);
}
kernel void dfk_final(constant DFKParams& p [[buffer(0)]], device const float* src [[buffer(1)]], device float* dst [[buffer(2)]],
                      device const float* G [[buffer(3)]], device const float* lutG [[buffer(4)]], device const float* lutF [[buffer(5)]],
                      device const float* lutO [[buffer(6)]], device const float* enc [[buffer(7)]], device const float* resp [[buffer(8)]],
                      device const float* plA [[buffer(9)]], device const float* plB [[buffer(10)]], device const float* gH [[buffer(11)]],
                      device const float* gC [[buffer(12)]], device const float* gB [[buffer(13)]], uint2 id [[thread_position_in_grid]]) {
    if ((int)id.x >= p.W || (int)id.y >= p.H) return;
    dfk_final_px(p, src, dst, G, lutG, lutF, lutO, enc, resp, plA, plB, gH, gC, gB, (int)id.x, (int)id.y);
}
#endif
#endif
