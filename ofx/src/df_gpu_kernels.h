// =============================================================================
//  df_gpu_kernels.h  -  the per pixel work of the DaviFilm engine (df_engine.h
//  dfRender, normal view) as GPU kernels.
//
//  One source, two compilers:
//    * Metal (macOS): compiled at run time by df_metal.mm; the image stays on
//      the GPU in DaVinci Resolve (no copy to the CPU and back per frame)
//    * C++: dfGpuEmulate() in df_gpu.h runs the same functions on the CPU, so
//      the kernels are tested against dfRender on every OS (tests/gpu_test.cpp)
//
//  Written for the unified memory of Apple chips, where bandwidth is shared
//  with the video decoder and every other effect: the picture is read twice
//  and written once, there is NO full resolution scratch buffer, tables are
//  half floats read as vectors, and indices are 32 bit (64 bit integers are
//  emulated on the GPU).
//
//    energy : one thread per small cell: grade its pixels, box average of the
//             halation / bloom light                       (only with halation / bloom)
//    down   : coarser grid from the small cells
//    blur   : separable, on the reduced grids
//    final  : grade -> + glow -> film -> + grain -> output -> display
// =============================================================================
#ifndef DF_GPU_KERNELS_H
#define DF_GPU_KERNELS_H

#ifdef __METAL_VERSION__
#include <metal_stdlib>
using namespace metal;
#define DFK_DEV device
#define DFK_CON constant
#define DFK_F3(x, y, z) float3((x), (y), (z))
#define DFK_XYZ(v) float3((v).xyz)
#define DFK_FLOOR(v) floor(v)
#define DFK_EXP2(v) exp2(v)
#define DFK_LOG2(v) log2(v)
#define DFK_BITS(v) as_type<uint>(v)
typedef uint dfk_uint;
typedef float4 dfk4;                 // grid cell: halation light, bloom r g b
#if DFK_LUT_HALF
typedef half4 dfk_lut_t;             // LUT node
#else
typedef float4 dfk_lut_t;
#endif
typedef half dfk_plate_t;            // grain plate value
#define DFK_MAKE4(a, b, c, d) float4((a), (b), (c), (d))
#else
#include <cmath>
#include <cstdint>
#include <cstring>
#define DFK_DEV
#define DFK_CON
#define DFK_F3(x, y, z) make_float3((x), (y), (z))
#define DFK_XYZ(v) make_float3((v).x, (v).y, (v).z)
#define DFK_FLOOR(v) std::floor(v)
#define DFK_EXP2(v) std::exp2(v)
#define DFK_LOG2(v) std::log2(v)
static inline uint32_t dfk_bits(float v) { uint32_t b; std::memcpy(&b, &v, 4); return b; }
#define DFK_BITS(v) dfk_bits(v)
typedef uint32_t dfk_uint;
struct dfk4 { float x, y, z, w; };
static inline dfk4 DFK_MAKE4(float a, float b, float c, float d) { return dfk4{a, b, c, d}; }
static inline dfk4 operator+(dfk4 a, dfk4 b) { return dfk4{a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
static inline dfk4 operator-(dfk4 a, dfk4 b) { return dfk4{a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w}; }
static inline dfk4 operator*(dfk4 a, float s) { return dfk4{a.x * s, a.y * s, a.z * s, a.w * s}; }
typedef dfk4 dfk_lut_t;
typedef float dfk_plate_t;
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
    int residual;                  // result = source + (output with effects - output without)
    float gamut;
    // energy cells, and the blurred grids: 0 halation, 1 halation core, 2 bloom
    int cellF, cellW, cellH;
    int gridOn[3], gridF[3], gridW[3], gridH[3];
    int halOn, bloomOn;
    float eDI, halT, bloomT;
    float tintR, tintG, tintB, coreR, coreG, coreB;   // times the halation amount
    float bloomAmt;
    // grain
    int grainOn, grainMode;        // mode 0 mono, 1 one layer per channel, 2 mix
    float chroma, grainK;
    int ayo, byo;
    int axo[4], bxo[4];
    float wa[4], wb[4], gk[4];
};
struct DFKBlur { int w, h, R, dir; };           // dir 0 = along x, 1 = along y

// ---------------------------------------------------------------------------
//  helpers
// ---------------------------------------------------------------------------
// NaN is found from the bits: fast math may assume there is none
inline bool dfk_isnan(float v) { return (DFK_BITS(v) & 0x7fffffffu) > 0x7f800000u; }
inline float dfk_clampf(float v, float a, float b) { return v > a ? (v < b ? v : b) : a; }
inline float dfk_sane(float v) { return dfk_isnan(v) ? 0.0f : dfk_clampf(v, -1.0e4f, 1.0e4f); }
inline float dfk_sane_out(float v) { return dfk_isnan(v) ? 0.0f : dfk_clampf(v, -65504.0f, 65504.0f); }
inline int dfk_clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }

inline float dfk_di_decode(float t) {
    if (t <= 0.02740668f) return t * (1.0f / 10.44426855f);
    return DFK_EXP2(t * (1.0f / 0.07329248f) - 7.0f) - 0.0075f;
}
inline float dfk_di_encode(float x) {
    if (x <= 0.00262409f) return x * 10.44426855f;
    return (DFK_LOG2(x + 0.0075f) + 7.0f) * 0.07329248f;
}
inline float3 dfk_decode3(float3 c) { return DFK_F3(dfk_di_decode(c.x), dfk_di_decode(c.y), dfk_di_decode(c.z)); }
inline float3 dfk_encode3(float3 c) { return DFK_F3(dfk_di_encode(c.x), dfk_di_encode(c.y), dfk_di_encode(c.z)); }

// source pixel (x, yTop), yTop = 0 is the top row of the picture
inline float3 dfk_src(DFK_CON const DFKParams& p, DFK_DEV const float* s, int x, int yTop) {
    const int i = (p.H - 1 - yTop) * p.srcRow + x * p.sc;
#ifdef DFK_VEC
    const float3 v = float3(*(device const packed_float3*)(s + i));
    return DFK_F3(dfk_sane(v.x), dfk_sane(v.y), dfk_sane(v.z));
#endif
    return DFK_F3(dfk_sane(s[i]), dfk_sane(s[i + 1]), dfk_sane(s[i + 2]));
}

// source pixel with the gate weave of the frame (as dfRender's readRow)
inline float3 dfk_read(DFK_CON const DFKParams& p, DFK_DEV const float* s, int x, int y) {
    if (p.weave == 0) return dfk_src(p, s, x, y);
    const float fy = (float)y - p.weaveY;
    const int y0 = (int)DFK_FLOOR(fy);
    const float ty = fy - (float)y0;
    const int ya = dfk_clampi(y0, 0, p.H - 1), yb = dfk_clampi(y0 + 1, 0, p.H - 1);
    const int xa = dfk_clampi(x - p.weaveSX - 1, 0, p.W - 1), xb = dfk_clampi(x - p.weaveSX, 0, p.W - 1);
    float3 a = dfk_src(p, s, xa, ya), b = dfk_src(p, s, xb, ya);
    a = a + (dfk_src(p, s, xa, yb) - a) * ty;
    b = b + (dfk_src(p, s, xb, yb) - b) * ty;
    return b + (a - b) * p.weaveTX;
}

// 3D LUT, tetrahedral (DFLut3D::apply), input clamped to the LUT domain
inline float3 dfk_lut(DFK_CON const DFKParams& p, int k, DFK_DEV const dfk_lut_t* d, float3 c) {
    const float lo = p.lutLo[k], hi = p.lutHi[k], sc = p.lutScale[k];
    const int n = p.lutN[k];
    const float fx = (dfk_clampf(c.x, lo, hi) - lo) * sc, fy = (dfk_clampf(c.y, lo, hi) - lo) * sc,
                fz = (dfk_clampf(c.z, lo, hi) - lo) * sc;
    const int x = min((int)fx, n - 2), y = min((int)fy, n - 2), z = min((int)fz, n - 2);
    const float dx = fx - (float)x, dy = fy - (float)y, dz = fz - (float)z;
    const int sy = n, sz = n * n;
    const int o = z * sz + y * sy + x;
    const float hiF = max(dx, max(dy, dz)), loF = min(dx, min(dy, dz));
    const float mid = max(min(dx, dy), min(max(dx, dy), dz));
    const int a = (dx >= dy && dx >= dz) ? 1 : (dy >= dz ? sy : sz);
    const int l = (dx <= dy && dx <= dz && a != 1) ? 1 : ((dy <= dz && a != sy) ? sy : (a != sz ? sz : sy));
    const int all = 1 + sy + sz;
    return DFK_XYZ(d[o]) * (1.0f - hiF) + DFK_XYZ(d[o + a]) * (hiF - mid) + DFK_XYZ(d[o + all - l]) * (mid - loF) + DFK_XYZ(d[o + all]) * loF;
}

// display encoding through the DFEncoder table
inline float dfk_enc1(DFK_DEV const float* t, float o) {
    o = dfk_isnan(o) ? 0.0f : dfk_clampf(o, 0.0f, 1.0f);
    if (o < DFK_ENC_MIN) return t[0];
    const dfk_uint b = DFK_BITS(o);
    const dfk_uint i = (b >> DFK_ENC_SHIFT) - DFK_ENC_BASE;
    const float f = (float)(b & ((1u << DFK_ENC_SHIFT) - 1u)) * (1.0f / (float)(1u << DFK_ENC_SHIFT));
    const float a = t[i + 2];
    return a + (t[i + 3] - a) * f;
}
inline float3 dfk_encode_display(DFK_CON const DFKParams& p, DFK_DEV const float* t, float3 o) {
    const float mn = min(o.x, min(o.y, o.z));
    if (mn < 0.0f && p.gamut > 0.0f) {                                     // df_gamut_compress
        const float Y = max(0.2126f * o.x + 0.7152f * o.y + 0.0722f * o.z, 0.0f);
        const float k = 1.0f + (Y / (Y - mn + 1.0e-6f) - 1.0f) * p.gamut;
        o = DFK_F3(Y + (o.x - Y) * k, Y + (o.y - Y) * k, Y + (o.z - Y) * k);
    }
    return DFK_F3(dfk_enc1(t, o.x), dfk_enc1(t, o.y), dfk_enc1(t, o.z));
}

inline float dfk_resp(DFK_DEV const float* t, float stops) {
    const float u = dfk_clampf((stops - DFK_RESP_LO) * ((float)DFK_RESP_N / (DFK_RESP_HI - DFK_RESP_LO)), 0.0f, (float)DFK_RESP_N);
    const int i = (int)u;
    return t[i] + (t[i + 1] - t[i]) * (u - (float)i);
}

// one grain layer value (DFGrainPlates::Layer) at (x, y), colour layer 'slot'
inline float dfk_layer(DFK_CON const DFKParams& p, DFK_DEV const dfk_plate_t* A, DFK_DEV const dfk_plate_t* B, int ra, int rb, int slot, int x) {
    const float v = (float)A[ra + ((p.axo[slot] + x) & (DFK_NA - 1))] * p.wa[slot] + (float)B[rb + (p.bxo[slot] + x) % DFK_NB] * p.wb[slot];
    return v + p.gk[slot] * (v * v - 1.0f);
}
inline float3 dfk_grain_noise(DFK_CON const DFKParams& p, DFK_DEV const dfk_plate_t* A, DFK_DEV const dfk_plate_t* B, int x, int y) {
    const int ra = ((y + p.ayo) & (DFK_NA - 1)) * DFK_NA, rb = ((y + p.byo) % DFK_NB) * DFK_NB;
    const float vm = p.grainMode == 1 ? 0.0f : dfk_layer(p, A, B, ra, rb, 0, x) * (1.0f - p.chroma);
    if (p.grainMode == 0) return DFK_F3(vm, vm, vm);
    return DFK_F3(vm + dfk_layer(p, A, B, ra, rb, 1, x) * p.chroma, vm + dfk_layer(p, A, B, ra, rb, 2, x) * p.chroma,
                  vm + dfk_layer(p, A, B, ra, rb, 3, x) * p.chroma);
}

// bilinear read-back of a blurred grid at full resolution pixel (x, y) (DFBlurGrid::sampleRow)
inline dfk4 dfk_grid(DFK_CON const DFKParams& p, int k, DFK_DEV const dfk4* g, int x, int y) {
    const int w = p.gridW[k], h = p.gridH[k];
    const float inv = 1.0f / (float)p.gridF[k];
    const float gy = dfk_clampf(((float)y + 0.5f) * inv - 0.5f, 0.0f, (float)(h - 1));
    const float gx = dfk_clampf(((float)x + 0.5f) * inv - 0.5f, 0.0f, (float)(w - 1));
    const int y0 = (int)gy, x0 = (int)gx;
    const int y1 = min(y0 + 1, h - 1) * w, x1 = min(x0 + 1, w - 1), r0 = y0 * w;
    const float ty = gy - (float)y0, tx = gx - (float)x0;
    const dfk4 a = g[r0 + x0], b = g[r0 + x1], c = g[y1 + x0], d = g[y1 + x1];
    const dfk4 t = a + (b - a) * tx, u = c + (d - c) * tx;
    return t + (u - t) * ty;
}

// ---------------------------------------------------------------------------
//  the passes (one call = one thread)
// ---------------------------------------------------------------------------
// halation / bloom light of one cell (average of its pixels)
inline void dfk_energy_cell(DFK_CON const DFKParams& p, DFK_DEV const float* src, DFK_DEV const dfk_lut_t* lutG,
                            DFK_DEV const dfk_lut_t* lutE, DFK_DEV dfk4* cell, int gx, int gy) {
    const int f = p.cellF;
    const int xs = gx * f, ys = gy * f, xe = min(p.W, xs + f), ye = min(p.H, ys + f);
    float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
    const float kk = p.halT * 0.5f;
    for (int y = ys; y < ye; y++) {
        for (int x = xs; x < xe; x++) {
            float3 d = dfk_read(p, src, x, y);
            if (p.lutOn[1] != 0) d = dfk_lut(p, 1, lutE, d);
            else if (p.lutOn[0] != 0) d = dfk_lut(p, 0, lutG, d);
            if (max(d.x, max(d.y, d.z)) < p.eDI) continue;       // no light from this pixel
            const float3 lin = dfk_decode3(d);
            if (p.halOn != 0) {                                  // df_halation_energy_t
                const float l = 0.55f * lin.x + 0.35f * lin.y + 0.10f * lin.z;
                const float v = l - p.halT + kk;
                const float e = v <= 0.0f ? 0.0f : (v < 2.0f * kk ? v * v / (4.0f * kk) : l - p.halT);
                s0 += e / (1.0f + e * (1.0f / 5.76f));
            }
            if (p.bloomOn != 0) {                                // df_bloom_energy_t
                const float ex = max(lin.x - p.bloomT, 0.0f), ey = max(lin.y - p.bloomT, 0.0f), ez = max(lin.z - p.bloomT, 0.0f);
                s1 += ex / (1.0f + ex * (1.0f / 5.76f));
                s2 += ey / (1.0f + ey * (1.0f / 5.76f));
                s3 += ez / (1.0f + ez * (1.0f / 5.76f));
            }
        }
    }
    const float inv = 1.0f / (float)((xe - xs) * (ye - ys));
    cell[gy * p.cellW + gx] = DFK_MAKE4(s0 * inv, s1 * inv, s2 * inv, s3 * inv);
}

// grid k (a whole number of cells per grid pixel) from the cells
inline void dfk_down_cell(DFK_CON const DFKParams& p, int k, DFK_DEV const dfk4* cell, DFK_DEV dfk4* grid, int gx, int gy) {
    const int f = p.cellF, m = p.gridF[k] / f;
    dfk4 s = DFK_MAKE4(0.0f, 0.0f, 0.0f, 0.0f);
    float n = 0.0f;
    for (int cy = gy * m; cy < min(p.cellH, gy * m + m); cy++)
        for (int cx = gx * m; cx < min(p.cellW, gx * m + m); cx++) {
            const float a = (float)(min(p.W - cx * f, f) * min(p.H - cy * f, f));     // pixels in the cell
            s = s + cell[cy * p.cellW + cx] * a;
            n += a;
        }
    grid[gy * p.gridW[k] + gx] = s * (1.0f / n);
}

// one direction of the separable blur; K[0..R] = the half kernel
inline void dfk_blur_px(DFK_CON const DFKBlur& a, DFK_CON const float* K, DFK_DEV const dfk4* s, DFK_DEV dfk4* d, int x, int y) {
    dfk4 v = s[y * a.w + x] * K[0];
    if (a.dir == 0) {
        for (int i = 1; i <= a.R; i++) v = v + (s[y * a.w + max(x - i, 0)] + s[y * a.w + min(x + i, a.w - 1)]) * K[i];
    } else {
        for (int i = 1; i <= a.R; i++) v = v + (s[max(y - i, 0) * a.w + x] + s[min(y + i, a.h - 1) * a.w + x]) * K[i];
    }
    d[y * a.w + x] = v;
}

// the picture: grade -> + halation / bloom -> film -> + grain -> output -> display
inline void dfk_final_px(DFK_CON const DFKParams& p, DFK_DEV const float* src, DFK_DEV float* dst,
                         DFK_DEV const dfk_lut_t* lutG, DFK_DEV const dfk_lut_t* lutF, DFK_DEV const dfk_lut_t* lutO,
                         DFK_DEV const float* enc, DFK_DEV const float* resp, DFK_DEV const dfk_plate_t* plA, DFK_DEV const dfk_plate_t* plB,
                         DFK_DEV const dfk4* gH, DFK_DEV const dfk4* gC, DFK_DEV const dfk4* gB, int x, int y) {
    const int row = p.H - 1 - y;                                // buffer row
    if (x < p.winX0 || x >= p.winX1 || row < p.winY0 || row >= p.winY1) return;
    const int dx = x - p.dstX0, dy = row - p.dstY0;
    if (dx < 0 || dx >= p.dstW || dy < 0 || dy >= p.dstH) return;
    const float3 s = dfk_read(p, src, x, y);
    float3 t = s;
    if (p.lutOn[0] != 0) t = dfk_lut(p, 0, lutG, t);
    const float3 clean = t;
    t = t + p.flicker;
    if (p.gridOn[0] != 0 || p.gridOn[2] != 0) {
        const float hv = p.gridOn[0] != 0 ? dfk_grid(p, 0, gH, x, y).x : 0.0f;
        const float cv = p.gridOn[1] != 0 ? dfk_grid(p, 1, gC, x, y).x : 0.0f;
        float3 add = DFK_F3(p.tintR * hv + p.coreR * cv, p.tintG * hv + p.coreG * cv, p.tintB * hv + p.coreB * cv);
        if (p.gridOn[2] != 0) {
            const dfk4 b = dfk_grid(p, 2, gB, x, y);
            add = add + DFK_F3(b.y, b.z, b.w) * p.bloomAmt;
        }
        if (max(add.x, max(add.y, add.z)) > 0.0f) t = dfk_encode3(dfk_decode3(t) + add);
    }
    if (p.lutOn[2] != 0) t = dfk_lut(p, 2, lutF, t);
    if (p.grainOn != 0) {
        const float l = (t.x + t.y + t.z) * (1.0f / 3.0f);
        t = t + dfk_grain_noise(p, plA, plB, x, y) * (p.grainK * dfk_resp(resp, (l - 0.33604f) * (1.0f / 0.07329248f)));
    }
    if (p.lutOn[3] != 0) {
        t = dfk_lut(p, 3, lutO, t);
        if (p.encOn != 0) t = dfk_encode_display(p, enc, t);
        if (p.residual != 0) {
            float3 b = dfk_lut(p, 3, lutO, clean);
            if (p.encOn != 0) b = dfk_encode_display(p, enc, b);
            t = s + (t - b);
        }
    }
    const int o = dy * p.dstRow + dx * p.dc;
#ifdef DFK_VEC
    if (p.dc == 4) {
        *(device packed_float4*)(dst + o) = packed_float4(dfk_sane_out(t.x), dfk_sane_out(t.y), dfk_sane_out(t.z), p.sc == 4 ? src[row * p.srcRow + x * p.sc + 3] : 1.0f);
        return;
    }
#endif
    dst[o] = dfk_sane_out(t.x); dst[o + 1] = dfk_sane_out(t.y); dst[o + 2] = dfk_sane_out(t.z);
    if (p.dc == 4) dst[o + 3] = p.sc == 4 ? src[row * p.srcRow + x * p.sc + 3] : 1.0f;
}

#ifdef __METAL_VERSION__
// ---------------------------------------------------------------------------
//  Metal entry points
// ---------------------------------------------------------------------------
kernel void dfk_energy(constant DFKParams& p [[buffer(0)]], device const float* src [[buffer(1)]], device const dfk_lut_t* lutG [[buffer(2)]],
                       device const dfk_lut_t* lutE [[buffer(3)]], device float4* cell [[buffer(4)]], uint2 id [[thread_position_in_grid]]) {
    if ((int)id.x >= p.cellW || (int)id.y >= p.cellH) return;
    dfk_energy_cell(p, src, lutG, lutE, cell, (int)id.x, (int)id.y);
}
kernel void dfk_down(constant DFKParams& p [[buffer(0)]], constant int& k [[buffer(1)]], device const float4* cell [[buffer(2)]],
                     device float4* grid [[buffer(3)]], uint2 id [[thread_position_in_grid]]) {
    if ((int)id.x >= p.gridW[k] || (int)id.y >= p.gridH[k]) return;
    dfk_down_cell(p, k, cell, grid, (int)id.x, (int)id.y);
}
kernel void dfk_blur(constant DFKBlur& a [[buffer(0)]], constant float* K [[buffer(1)]], device const float4* s [[buffer(2)]],
                     device float4* d [[buffer(3)]], uint2 id [[thread_position_in_grid]]) {
    if ((int)id.x >= a.w || (int)id.y >= a.h) return;
    dfk_blur_px(a, K, s, d, (int)id.x, (int)id.y);
}
kernel void dfk_final(constant DFKParams& p [[buffer(0)]], device const float* src [[buffer(1)]], device float* dst [[buffer(2)]],
                      device const dfk_lut_t* lutG [[buffer(3)]], device const dfk_lut_t* lutF [[buffer(4)]], device const dfk_lut_t* lutO [[buffer(5)]],
                      device const float* enc [[buffer(6)]], device const float* resp [[buffer(7)]], device const half* plA [[buffer(8)]],
                      device const half* plB [[buffer(9)]], device const float4* gH [[buffer(10)]], device const float4* gC [[buffer(11)]],
                      device const float4* gB [[buffer(12)]], uint2 id [[thread_position_in_grid]]) {
    if ((int)id.x >= p.W || (int)id.y >= p.H) return;
    dfk_final_px(p, src, dst, lutG, lutF, lutO, enc, resp, plA, plB, gH, gC, gB, (int)id.x, (int)id.y);
}
// text box of the "Performance Info" view: a = x, y (buffer row of its top line), w, h of the mask
struct DFKInfo { int x, top, w, h, dstRow, dc, dstW, dstH; };
kernel void dfk_info(constant DFKInfo& a [[buffer(0)]], device const uchar* mask [[buffer(1)]], device float* dst [[buffer(2)]],
                     uint2 id [[thread_position_in_grid]]) {
    const int x = a.x + (int)id.x, r = a.top - (int)id.y;
    if ((int)id.x >= a.w || (int)id.y >= a.h || x < 0 || x >= a.dstW || r < 0 || r >= a.dstH) return;
    const int o = r * a.dstRow + x * a.dc;
    const float m = (float)mask[(int)id.y * a.w + (int)id.x];
    for (int c = 0; c < 3; c++) dst[o + c] = m > 0.0f ? 0.9f : dst[o + c] * 0.2f;
}
#endif
#endif
