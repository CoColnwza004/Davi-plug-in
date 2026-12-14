// =============================================================================
//  DaviFilm_Film.h  -  physical film model (v1.3), DCTL dialect, used by the OFX
//  plug-in and by DaviFilm_Negative.dctl / DaviFilm_Print.dctl.
//
//    scene light -> negative (3 layers: spectral sensitivity, D-log E curve,
//    DIR inter-image effect, dyes + orange mask) -> printer (spectral printing
//    through the negative dyes, printer lights) -> print film / paper (D-log E
//    curve per layer, print dyes) -> projector / viewing light -> display
//    or:  negative -> lab scanner (narrow band densities, inversion, lab look)
//
//  The film stage hands the developed film on as "encoded densities":
//    v = 0.18 * 10^(s * (D - Dgrey) / enc)     (s = -1 for slide film)
//  so it stays a normal log-like picture (grain is added there, and with no
//  print stock the display curve shows a scan of the negative).
//
//  Reference implementation + tables: tools/filmsim (filmsim.py, stocks.py).
// =============================================================================
#ifndef DAVIFILM_FILM_H
#define DAVIFILM_FILM_H

#include "DaviFilm_FilmData.h"

#define DF_FS_NEG 0
#define DF_FS_REV 1
#define DF_FS_BW  2
#define DF_FS_PK_FILM  0
#define DF_FS_PK_PAPER 1
#define DF_FS_PK_BW    2
#define DF_FS_PK_SCAN  3
#define DF_FS_LOG2_10  3.32192809f

__DEVICE__ float df_fs_exp10(float x) { return _exp2f(x * DF_FS_LOG2_10); }
__DEVICE__ float df_fs_log10(float x) { return _log2f(x) * 0.30103f; }
// 10^x of the spectral sums (the OFX plug-in swaps in a faster, equally precise exp2)
#ifndef DF_FS_SPECTRAL_EXP10
#define DF_FS_SPECTRAL_EXP10(x) df_fs_exp10(x)
#endif
__DEVICE__ float df_fs_softplus(float x) { return x > 20.0f ? x : _logf(1.0f + _expf(x)); }
// max(x, 0) with the corner rounded over |x| < 0.15 (smooth, so LUTs interpolate it well)
__DEVICE__ float df_fs_ramp(float x) {
    if (x <= -0.15f) return 0.0f;
    if (x >= 0.15f) return x;
    return (x + 0.15f) * (x + 0.15f) / 0.6f;
}

// characteristic curve: straight line of slope gamma through dmid at x = 0 (grey),
// soft toe down to dmin, soft shoulder up to dmax
__DEVICE__ float df_fs_hd(float x, float gamma, float dmin, float dmid, float dmax, float toe, float sh) {
    float d1 = toe * df_fs_softplus((dmid - dmin + gamma * x) / toe);
    float top = dmax - dmin;
    return dmin + top - sh * df_fs_softplus((top - d1) / sh);
}

__DEVICE__ float df_fs_s(int id, int k) { return DF_FS_STOCK[id * DF_FS_STK + k]; }
__DEVICE__ float3 df_fs_s3(int id, int k) { return make_float3(df_fs_s(id, k), df_fs_s(id, k + 1), df_fs_s(id, k + 2)); }
__DEVICE__ DFMat3 df_fs_s9(int id, int k) {
    return df_m3(df_fs_s(id, k), df_fs_s(id, k + 1), df_fs_s(id, k + 2), df_fs_s(id, k + 3), df_fs_s(id, k + 4),
                 df_fs_s(id, k + 5), df_fs_s(id, k + 6), df_fs_s(id, k + 7), df_fs_s(id, k + 8));
}
__DEVICE__ float df_fs_p(int id, int k) { return DF_FS_PRINT[id * DF_FS_PRT + k]; }

// a camera film with its lab process applied
typedef struct {
    int id;            // stock id
    int kind;          // what the developed film is: negative, slide (positive) or B&W
    int stockKind;     // what the stock is
    int dyes;          // dye set id
    int crossed;       // slide film developed as a negative
    float mask, enc, silver, flash, toe, sh, dir;
    float3 gamma, dmin, dmid, dmax, Dg0, Dg, Abase, tsh, thi, cast;
    DFMat3 M, P, Ainv;
} DFFilm;

__DEVICE__ float3 df_fs_curve(DFFilm f, float3 x) {
    float s = f.kind == DF_FS_REV ? -1.0f : 1.0f;
    return make_float3(df_fs_hd(s * x.x, f.gamma.x, f.dmin.x, f.dmid.x, f.dmax.x, f.toe, f.sh),
                       df_fs_hd(s * x.y, f.gamma.y, f.dmin.y, f.dmid.y, f.dmax.y, f.toe, f.sh),
                       df_fs_hd(s * x.z, f.gamma.z, f.dmin.z, f.dmid.z, f.dmax.z, f.toe, f.sh));
}

// bleach bypass / ENR: retained silver = neutral density where the film is dense
__DEVICE__ float3 df_fs_silver(DFFilm f, float3 D) {
    if (f.silver <= 0.0f) return D;
    float mn = _fminf(f.dmin.x, _fminf(f.dmin.y, f.dmin.z));
    return D + df_f3(f.silver * df_fs_ramp((D.x + D.y + D.z) / 3.0f - mn));
}

// proc: 0 normal, 1..3 push, 4..5 pull, 6 bleach bypass, 7 silver retention, 8 cross, 9 flash
__DEVICE__ DFFilm df_fs_prepare(int id, int proc, float amt, float contrast) {
    DFFilm f;
    id = id < 0 ? 0 : (id >= DF_FS_NSTOCK ? DF_FS_NSTOCK - 1 : id);
    f.id = id;
    f.stockKind = (int)(df_fs_s(id, 0) + 0.5f);
    f.kind = f.stockKind;
    f.dyes = (int)(df_fs_s(id, 1) + 0.5f);
    f.mask = df_fs_s(id, 2); f.enc = df_fs_s(id, 3); f.silver = df_fs_s(id, 4);
    f.crossed = df_fs_s(id, 5) > 0.5f ? 1 : 0;
    f.toe = df_fs_s(id, 6); f.sh = df_fs_s(id, 7); f.dir = df_fs_s(id, 8);
    f.M = df_fs_s9(id, 9);
    f.gamma = df_fs_s3(id, 18); f.dmin = df_fs_s3(id, 21); f.dmid = df_fs_s3(id, 24); f.dmax = df_fs_s3(id, 27);
    f.P = df_fs_s9(id, 30);
    f.tsh = df_fs_s3(id, 63); f.thi = df_fs_s3(id, 66); f.cast = df_fs_s3(id, 69);
    f.flash = 0.0f;
    float n = 0.0f;
    if (proc == 1) n = 1.0f;
    if (proc == 2) n = 2.0f;
    if (proc == 3) n = 3.0f;
    if (proc == 4) n = -1.0f;
    if (proc == 5) n = -2.0f;
    n = n * amt;
    if (n > 0.0f) { f.gamma = f.gamma * (1.0f + 0.14f * n); f.dmin = f.dmin + 0.03f * n; }
    if (n < 0.0f) { f.gamma = f.gamma * (1.0f + 0.10f * n); f.dmin = f.dmin + 0.015f * n; }
    if (proc == 6) f.silver += 0.7f * amt;
    if (proc == 7) f.silver += 0.35f * amt;
    if (proc == 8) {
        if (f.stockKind == DF_FS_REV) { if (amt >= 0.5f) f.crossed = 1; }
        else if (f.stockKind == DF_FS_NEG) {
            f.gamma = f.gamma * make_float3(1.0f, 1.0f + 0.08f * amt, 1.0f + 0.22f * amt);
            f.dir += 0.15f * amt;
        }
    }
    if (proc == 9) f.flash = amt;
    if (f.stockKind != DF_FS_REV) f.crossed = 0;
    if (f.crossed != 0) {                       // slide film in C-41: a negative without the orange mask
        f.kind = DF_FS_NEG;
        f.gamma = f.gamma * (0.95f / 1.8f);
        f.dmin = df_f3(0.20f); f.dmid = df_f3(1.10f); f.dmax = df_f3(3.4f);
        f.toe = 0.10f; f.sh = 0.30f;
        f.Ainv = df_fs_s9(id, 51); f.Abase = df_fs_s3(id, 60);
    } else {
        f.Ainv = df_fs_s9(id, 39); f.Abase = df_fs_s3(id, 48);
    }
    f.gamma = f.gamma * contrast;
    f.Dg0 = df_fs_curve(f, df_f3(0.0f));
    f.Dg = df_fs_silver(f, f.Dg0);
    return f;
}

// the prepared film of the last call, per thread (CPU builds: the Film Print node computes every
// colour of its LUT with the same film; the DCTL on the GPU just prepares it per pixel)
__DEVICE__ DFFilm df_fs_prepare_cached(int id, int proc, float amt, float contrast) {
#ifdef DF_FS_CPU_SPECTRAL
    thread_local int kId = -1, kProc = 0;
    thread_local float kAmt = 0.0f, kCon = 0.0f;
    thread_local DFFilm kF;
    if (id != kId || proc != kProc || amt != kAmt || contrast != kCon) {
        kF = df_fs_prepare(id, proc, amt, contrast);
        kId = id; kProc = proc; kAmt = amt; kCon = contrast;
    }
    return kF;
#else
    return df_fs_prepare(id, proc, amt, contrast);
#endif
}

// scene linear DWG -> channel densities of the developed film
__DEVICE__ float3 df_fs_develop(DFFilm f, float3 lin, float sat, float warmth, int mono) {
    float3 E = df_mul(f.M, lin) + df_f3(f.flash * 0.18f * 0.04419417f);
    E = E * make_float3(_exp2f(0.3f * warmth), 1.0f, _exp2f(-0.3f * warmth));
    float3 x = make_float3(df_fs_log10(_fmaxf(E.x, 1.0e-7f) / 0.18f), df_fs_log10(_fmaxf(E.y, 1.0e-7f) / 0.18f),
                           df_fs_log10(_fmaxf(E.z, 1.0e-7f) / 0.18f));
    if (mono != 0 && f.stockKind != DF_FS_BW) x = df_f3(0.25f * x.x + 0.62f * x.y + 0.13f * x.z);
    float3 D = df_fs_curve(f, x);
    float xm = (x.x + x.y + x.z) / 3.0f;            // the stock's own shadow / highlight colour
    float ws = 1.0f - df_smooth(-1.2f, 0.0f, xm), wh = df_smooth(0.0f, 1.2f, xm);
    D = D + (f.tsh * ws + f.thi * wh + f.cast) * (f.kind == DF_FS_REV ? -1.0f : 1.0f);
    float3 g = f.kind == DF_FS_REV ? f.gamma * -1.0f : f.gamma;
    float3 n = (D - f.Dg0) / g;
    n = n + (n - df_mul(f.P, n)) * f.dir;           // inter-image effect: colour differences grow, greys stay
    float m = (n.x + n.y + n.z) / 3.0f;
    n = df_f3(m) + (n - df_f3(m)) * (sat * _fmaxf(1.0f - 0.45f * f.silver, 0.2f));   // retained silver hides the dyes
    return df_fs_silver(f, f.Dg0 + n * g);
}

__DEVICE__ float3 df_fs_encode(DFFilm f, float3 D) {
    float s = (f.kind == DF_FS_REV ? -1.0f : 1.0f) / f.enc;
    return make_float3(0.18f * df_fs_exp10(s * (D.x - f.Dg.x)), 0.18f * df_fs_exp10(s * (D.y - f.Dg.y)),
                       0.18f * df_fs_exp10(s * (D.z - f.Dg.z)));
}
__DEVICE__ float3 df_fs_decode(DFFilm f, float3 v) {
    float s = (f.kind == DF_FS_REV ? -1.0f : 1.0f) * f.enc;
    return make_float3(f.Dg.x + s * df_fs_log10(_fmaxf(v.x, 1.0e-10f) / 0.18f),
                       f.Dg.y + s * df_fs_log10(_fmaxf(v.y, 1.0e-10f) / 0.18f),
                       f.Dg.z + s * df_fs_log10(_fmaxf(v.z, 1.0e-10f) / 0.18f));
}

// the film stage: scene linear DWG -> encoded densities (see top)
// (f = df_fs_prepare(...): the OFX plug-in prepares the film once per frame, not per colour)
__DEVICE__ float3 df_fs_negative_with(DFFilm f, float3 lin, float sat, float warmth, int mono) {
    float3 v = df_fs_encode(f, df_fs_develop(f, lin, sat, warmth, mono));
    if (mono != 0 || f.stockKind == DF_FS_BW) v = df_f3((v.x + v.y + v.z) / 3.0f);
    return v;
}
__DEVICE__ float3 df_fs_negative(float3 lin, int id, int proc, float amt, float contrast, float sat, float warmth, int mono) {
    return df_fs_negative_with(df_fs_prepare_cached(id, proc, amt, contrast), lin, sat, warmth, mono);
}

// neutral table lookup (dye amount of layer c for a visual density)
__DEVICE__ float df_fs_tab(int which, int set, int c, float dv) {
    float fi = _fminf(_fmaxf(dv / DF_FS_DVSTEP, 0.0f), (float)(DF_FS_NDV - 1) - 0.0001f);
    int i = (int)fi;
    float t = fi - (float)i;
    int b = (set * DF_FS_NDV + i) * 3 + c;
    float a0 = which == 0 ? DF_FS_REV_TAB[b] : DF_FS_PRINT_TAB[b];
    float a1 = which == 0 ? DF_FS_REV_TAB[b + 3] : DF_FS_PRINT_TAB[b + 3];
    return a0 + (a1 - a0) * t;
}

// dye amounts of the developed film (negative: from printing density, slide: from the neutral table)
__DEVICE__ float3 df_fs_dyes(DFFilm f, float3 D) {
    if (f.kind == DF_FS_REV)
        return make_float3(df_fs_tab(0, f.dyes, 0, D.x), df_fs_tab(0, f.dyes, 1, D.y), df_fs_tab(0, f.dyes, 2, D.z));
    return df_mul(f.Ainv, D - f.Abase);
}

// spectral density of the developed film at wavelength sample k (dye = df_fs_dyes)
__DEVICE__ float df_fs_spec(DFFilm f, float3 D, float3 dye, int k) {
    float d;
    if (f.stockKind == DF_FS_BW) {
        d = (D.x + D.y + D.z) / 3.0f * (1.0f + 0.0006f * (180.0f - 10.0f * (float)k));
    } else {
        int b = f.dyes * 3 * DF_FS_NWL + k;
        float m0 = DF_FS_DYE_MAIN[b], m1 = DF_FS_DYE_MAIN[b + DF_FS_NWL], m2 = DF_FS_DYE_MAIN[b + 2 * DF_FS_NWL];
        float s0 = DF_FS_DYE_SIDE[b], s1 = DF_FS_DYE_SIDE[b + DF_FS_NWL], s2 = DF_FS_DYE_SIDE[b + 2 * DF_FS_NWL];
        float um = (f.kind == DF_FS_REV || f.crossed != 0) ? 0.0f : f.mask;     // mask only on a real negative
        d = dye.x * (m0 + (1.0f - um) * s0) + dye.y * (m1 + (1.0f - um) * s1) + dye.z * (m2 + (1.0f - um) * s2)
            + 0.04f + um * 1.1f * (s0 + s1 + s2);
    }
    return d;
}

// the film seen through three spectral weightings w (3 x NWL table at 'base'): sum_k w_c(k) 10^-D(k)
#ifdef DF_FS_CPU_SPECTRAL
// CPU build (OFX plug-in, tools): the sums are written as straight loops over the wavelengths
// (no per-sample branches, 4 partial sums), which the compiler turns into SIMD code
__DEVICE__ float3 df_fs_wsum(const float* w0, const float* T) {
    const float* w1 = w0 + DF_FS_NWL;
    const float* w2 = w0 + 2 * DF_FS_NWL;
    float a0[4] = {0.0f, 0.0f, 0.0f, 0.0f}, a1[4] = {0.0f, 0.0f, 0.0f, 0.0f}, a2[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    for (int k = 0; k + 4 <= DF_FS_NWL; k += 4)
        for (int j = 0; j < 4; j++) {
            a0[j] += w0[k + j] * T[k + j];
            a1[j] += w1[k + j] * T[k + j];
            a2[j] += w2[k + j] * T[k + j];
        }
    for (int k = DF_FS_NWL - DF_FS_NWL % 4; k < DF_FS_NWL; k++) {
        a0[0] += w0[k] * T[k]; a1[0] += w1[k] * T[k]; a2[0] += w2[k] * T[k];
    }
    return make_float3((a0[0] + a0[1]) + (a0[2] + a0[3]), (a1[0] + a1[1]) + (a1[2] + a1[3]), (a2[0] + a2[1]) + (a2[2] + a2[3]));
}
#endif
__DEVICE__ float3 df_fs_weigh(DFFilm f, float3 D, int table, int base) {
#ifdef DF_FS_CPU_SPECTRAL
    float T[DF_FS_NWL];
    if (f.stockKind == DF_FS_BW) {
        const float m = (D.x + D.y + D.z) / 3.0f;
        for (int k = 0; k < DF_FS_NWL; k++) T[k] = DF_FS_SPECTRAL_EXP10(-(m * (1.0f + 0.0006f * (180.0f - 10.0f * (float)k))));
    } else {
        const float3 dye = df_fs_dyes(f, D);
        const float um = (f.kind == DF_FS_REV || f.crossed != 0) ? 0.0f : f.mask;
        const float* M = &DF_FS_DYE_MAIN[f.dyes * 3 * DF_FS_NWL];
        const float* S = &DF_FS_DYE_SIDE[f.dyes * 3 * DF_FS_NWL];
        for (int k = 0; k < DF_FS_NWL; k++) {
            const float s0 = S[k], s1 = S[k + DF_FS_NWL], s2 = S[k + 2 * DF_FS_NWL];
            const float d = dye.x * (M[k] + (1.0f - um) * s0) + dye.y * (M[k + DF_FS_NWL] + (1.0f - um) * s1)
                          + dye.z * (M[k + 2 * DF_FS_NWL] + (1.0f - um) * s2) + 0.04f + um * 1.1f * (s0 + s1 + s2);
            T[k] = DF_FS_SPECTRAL_EXP10(-d);
        }
    }
    const float* w = table == 0 ? &DF_FS_PRINT_W[base] : (table == 1 ? DF_FS_SCAN_W : &DF_FS_REV_K[base]);
    return df_fs_wsum(w, T);
#else
    float3 dye = df_fs_dyes(f, D);
    float3 acc = df_f3(0.0f);
    for (int k = 0; k < DF_FS_NWL; k++) {
        float T = DF_FS_SPECTRAL_EXP10(-df_fs_spec(f, D, dye, k));
        float w0, w1, w2;
        if (table == 0) { w0 = DF_FS_PRINT_W[base + k]; w1 = DF_FS_PRINT_W[base + DF_FS_NWL + k]; w2 = DF_FS_PRINT_W[base + 2 * DF_FS_NWL + k]; }
        else if (table == 1) { w0 = DF_FS_SCAN_W[k]; w1 = DF_FS_SCAN_W[DF_FS_NWL + k]; w2 = DF_FS_SCAN_W[2 * DF_FS_NWL + k]; }
        else { w0 = DF_FS_REV_K[base + k]; w1 = DF_FS_REV_K[base + DF_FS_NWL + k]; w2 = DF_FS_REV_K[base + 2 * DF_FS_NWL + k]; }
        acc = acc + make_float3(w0, w1, w2) * T;
    }
    return acc;
#endif
}

// light through the developed print (print dyes 'dye', + base density) at print id wb = pid * 3 * NWL
__DEVICE__ float3 df_fs_print_light(int wb, float3 dye, float base) {
#ifdef DF_FS_CPU_SPECTRAL
    float T[DF_FS_NWL];
    const float* P = &DF_FS_PRINT_DYE[wb];
    for (int k = 0; k < DF_FS_NWL; k++)
        T[k] = DF_FS_SPECTRAL_EXP10(-(dye.x * P[k] + dye.y * P[k + DF_FS_NWL] + dye.z * P[k + 2 * DF_FS_NWL] + base));
    return df_fs_wsum(&DF_FS_PRINT_K[wb], T);
#else
    float3 o = df_f3(0.0f);
    for (int k = 0; k < DF_FS_NWL; k++) {
        float d = dye.x * DF_FS_PRINT_DYE[wb + k] + dye.y * DF_FS_PRINT_DYE[wb + DF_FS_NWL + k]
                + dye.z * DF_FS_PRINT_DYE[wb + 2 * DF_FS_NWL + k] + base;
        float T = DF_FS_SPECTRAL_EXP10(-d);
        o = o + make_float3(DF_FS_PRINT_K[wb + k], DF_FS_PRINT_K[wb + DF_FS_NWL + k], DF_FS_PRINT_K[wb + 2 * DF_FS_NWL + k]) * T;
    }
    return o;
#endif
}

__DEVICE__ float3 df_fs_log3(float3 c) {
    return make_float3(df_fs_log10(_fmaxf(c.x, 1.0e-14f)), df_fs_log10(_fmaxf(c.y, 1.0e-14f)), df_fs_log10(_fmaxf(c.z, 1.0e-14f)));
}

// Print / scan / projection:  encoded densities (film stage output) -> display linear DWG (not encoded)
//   lights  printer lights in points (0.025 log E each, + = more of that colour on screen)
//   pexpo   print exposure (stops)      pcon   print contrast       black  deeper (+) / lifted (-) blacks
//   roll    + softer highlights         flash  print pre-flash      psilver  silver kept in the print (bleach bypass)
// reference values of a film / print pair that do not depend on the pixel (computed once per frame by the
// OFX plug-in, per pixel by the DCTL): the grey's printing exposure, or the scanner's grey and slope
typedef struct { float3 a; float3 b; } DFPrintRef;

__DEVICE__ DFPrintRef df_fs_print_ref(DFFilm f, int pid) {
    DFPrintRef r;
    pid = pid < 1 ? 1 : (pid >= DF_FS_NPRINT ? DF_FS_NPRINT - 1 : pid);
    if ((int)(df_fs_p(pid, 0) + 0.5f) == DF_FS_PK_SCAN) {
        float h = 0.150515f;                    // half a stop in log10
        r.a = df_fs_log3(df_fs_weigh(f, f.Dg, 1, 0)) * -1.0f;
        float3 sa = df_fs_log3(df_fs_weigh(f, df_fs_silver(f, df_fs_curve(f, df_f3(h))), 1, 0)) * -1.0f;
        float3 sb = df_fs_log3(df_fs_weigh(f, df_fs_silver(f, df_fs_curve(f, df_f3(-h))), 1, 0)) * -1.0f;
        r.b = (sa - sb) / (2.0f * h);
    } else {
        r.a = df_fs_weigh(f, f.Dg, 0, pid * 3 * DF_FS_NWL);
        r.b = df_f3(0.0f);
    }
    return r;
}

__DEVICE__ float3 df_fs_print_with(DFFilm f, DFPrintRef ref, float3 v, int pid, float3 lights, float pexpo,
                                   float pcon, float black, float roll, float flash, float psilver, int mono) {
    float3 D = df_fs_decode(f, v);
    pid = pid < 1 ? 1 : (pid >= DF_FS_NPRINT ? DF_FS_NPRINT - 1 : pid);
    int pk = (int)(df_fs_p(pid, 0) + 0.5f);
    float flare = df_fs_p(pid, 5);
    if (f.kind == DF_FS_REV && pk != DF_FS_PK_BW) {     // slide (projected or scanned): the film itself is the picture
        float3 o = df_fs_weigh(f, D, 2, f.dyes * 3 * DF_FS_NWL) * _exp2f(pexpo) + df_f3(flare);
        if (mono != 0) o = df_f3(df_luma_dwg(o));
        return o;
    }
    if (pk == DF_FS_PK_SCAN) {                  // lab scanner: narrow band densities, inverted per channel
        float3 sd = df_fs_log3(df_fs_weigh(f, D, 1, 0)) * -1.0f;
        float3 x = (sd - ref.a) / ref.b;
        float con = df_fs_p(pid, 12) * pcon, sat = df_fs_p(pid, 13), c = df_fs_p(pid, 14);
        float3 bal = make_float3(df_fs_p(pid, 15), df_fs_p(pid, 16), df_fs_p(pid, 17)) + lights * 0.025f;
        float e = _exp2f(pexpo);
        float3 y = make_float3(0.18f * df_fs_exp10(x.x * con + bal.x) * e, 0.18f * df_fs_exp10(x.y * con + bal.y) * e,
                               0.18f * df_fs_exp10(x.z * con + bal.z) * e);
        if (mono != 0) y = df_f3((y.x + y.y + y.z) / 3.0f);
        float m = (y.x + y.y + y.z) / 3.0f;
        y = df_f3(m) + (y - df_f3(m)) * sat;
        y = make_float3(df_tone_apply(_fmaxf(y.x, 0.0f), c, 0.1246f, 0.008f, 6.5f), df_tone_apply(_fmaxf(y.y, 0.0f), c, 0.1246f, 0.008f, 6.5f),
                        df_tone_apply(_fmaxf(y.z, 0.0f), c, 0.1246f, 0.008f, 6.5f));
        return df_mul(df_m3(0.56276746f, 0.32351659f, 0.11371596f, 0.07775464f, 0.74957735f, 0.17266802f,
                            0.06466920f, 0.19199869f, 0.74333211f), y);           // Rec.709 -> DWG
    }
    int wb = pid * 3 * DF_FS_NWL;
    float3 E = df_fs_weigh(f, D, 0, wb);
    float3 Eg = ref.a;
    float e = _exp2f(-pexpo);                   // more printer light = darker print
    float3 x = make_float3(E.x / Eg.x * df_fs_exp10(-0.025f * lights.x) * e + 0.06f * flash,
                           E.y / Eg.y * df_fs_exp10(-0.025f * lights.y) * e + 0.06f * flash,
                           E.z / Eg.z * df_fs_exp10(-0.025f * lights.z) * e + 0.06f * flash);
    x = df_fs_log3(x);
    float pdmin = df_fs_p(pid, 1), aim = df_fs_p(pid, 4), sh = df_fs_p(pid, 3);
    float toe = _fmaxf(df_fs_p(pid, 2) * (1.0f + 0.6f * roll), 0.04f);
    float kb = 1.0f + 0.15f * black;
    float3 Dv = make_float3(df_fs_hd(x.x, df_fs_p(pid, 6) * pcon, 0.0f, aim, (df_fs_p(pid, 9) - pdmin) * kb, toe, sh),
                            df_fs_hd(x.y, df_fs_p(pid, 7) * pcon, 0.0f, aim, (df_fs_p(pid, 10) - pdmin) * kb, toe, sh),
                            df_fs_hd(x.z, df_fs_p(pid, 8) * pcon, 0.0f, aim, (df_fs_p(pid, 11) - pdmin) * kb, toe, sh));
    Dv = Dv + make_float3(df_fs_ramp(Dv.x - aim), df_fs_ramp(Dv.y - aim), df_fs_ramp(Dv.z - aim)) * (0.3f * black);   // deeper / lifted blacks
    if (mono != 0 || pk == DF_FS_PK_BW) Dv = df_f3((Dv.x + Dv.y + Dv.z) / 3.0f);
    float sil = psilver * 0.6f * df_fs_ramp((Dv.x + Dv.y + Dv.z) / 3.0f - aim);   // silver kept where the print is dense
    if (pk == DF_FS_PK_BW) return df_f3(df_fs_exp10(-(Dv.x + sil)) + flare);
    float3 dye = make_float3(df_fs_tab(1, pid, 0, Dv.x), df_fs_tab(1, pid, 1, Dv.y), df_fs_tab(1, pid, 2, Dv.z));
    return df_fs_print_light(wb, dye, pdmin + sil) + df_f3(flare);
}

// the print reference of the last call, per thread (CPU builds; f = df_fs_prepare(id, proc, amt, contrast))
__DEVICE__ DFPrintRef df_fs_print_ref_cached(DFFilm f, int id, int proc, float amt, float contrast, int pid) {
#ifdef DF_FS_CPU_SPECTRAL
    thread_local int kId = -1, kProc = 0, kPid = -1;
    thread_local float kAmt = 0.0f, kCon = 0.0f;
    thread_local DFPrintRef kRef;
    if (id != kId || proc != kProc || amt != kAmt || contrast != kCon || pid != kPid) {
        kRef = df_fs_print_ref(f, pid);
        kId = id; kProc = proc; kAmt = amt; kCon = contrast; kPid = pid;
    }
    return kRef;
#else
    return df_fs_print_ref(f, pid);
#endif
}

__DEVICE__ float3 df_fs_print(float3 v, int id, int proc, float amt, float contrast, int pid, float3 lights, float pexpo,
                              float pcon, float black, float roll, float flash, float psilver, int mono) {
    DFFilm f = df_fs_prepare_cached(id, proc, amt, contrast);
    const DFPrintRef ref = df_fs_print_ref_cached(f, id, proc, amt, contrast, pid);
    return df_fs_print_with(f, ref, v, pid, lights, pexpo, pcon, black, roll, flash, psilver, mono);
}

// stock / print properties for the host
__DEVICE__ int df_fs_stock_kind(int id) { return (int)(df_fs_s(id < 0 ? 0 : (id >= DF_FS_NSTOCK ? DF_FS_NSTOCK - 1 : id), 0) + 0.5f); }
__DEVICE__ int df_fs_print_kind(int pid) { return pid < 1 || pid >= DF_FS_NPRINT ? -1 : (int)(df_fs_p(pid, 0) + 0.5f); }

#endif
