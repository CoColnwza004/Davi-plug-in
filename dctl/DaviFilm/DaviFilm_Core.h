// =============================================================================
//  DaviFilm Core  -  shared colour engine for the DaviFilm DCTL + OFX suite
// -----------------------------------------------------------------------------
//  This file is written in the DCTL dialect (DaVinci Color Transform Language)
//  so that it can be #included by every .dctl in this folder.  The very same
//  file is compiled into the C++ OFX plug-in through ofx/src/dctl_compat.h,
//  so the DCTL and OFX versions produce the same colour.
//
//  Rules for this file (needed for CUDA / OpenCL / Metal back-ends):
//    * every function is prefixed df_ and never overloaded
//    * float literals always carry the f suffix (no doubles)
//    * no pointers / references, no compound assignment on float3
//
//  Working space of the suite:
//    DaVinci Wide Gamut primaries + DaVinci Intermediate log encoding
//    ("DWG / DI").  Node 01 converts camera log into DWG/DI, nodes 02..07
//    work in DWG/DI, node 08 converts DWG/DI into the display.
// =============================================================================
#ifndef DAVIFILM_CORE_H
#define DAVIFILM_CORE_H

#define DF_MID_GREY   0.18f
#define DF_DI_MID     0.33604f      // DaVinci Intermediate code value of 18% grey
#define DF_DI_STOP    0.07329248f   // DI code values per stop
#define DF_PI         3.14159265f
#define DF_EPS        1.0e-6f

// ---------------------------------------------------------------------------
//  Small math helpers
// ---------------------------------------------------------------------------
__DEVICE__ float df_clamp(float x, float a, float b) { return _fminf(_fmaxf(x, a), b); }
__DEVICE__ float df_sat01(float x) { return df_clamp(x, 0.0f, 1.0f); }
__DEVICE__ float df_lerp(float a, float b, float t) { return a + (b - a) * t; }
__DEVICE__ float3 df_lerp3(float3 a, float3 b, float t) { return a + (b - a) * t; }
__DEVICE__ float df_smooth(float e0, float e1, float x) {
    float t = df_sat01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}
__DEVICE__ float df_max3(float3 c) { return _fmaxf(c.x, _fmaxf(c.y, c.z)); }
__DEVICE__ float df_min3(float3 c) { return _fminf(c.x, _fminf(c.y, c.z)); }
__DEVICE__ float df_dot3(float3 a, float3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
__DEVICE__ float3 df_f3(float v) { return make_float3(v, v, v); }
__DEVICE__ float3 df_clamp3(float3 c, float a, float b) {
    return make_float3(df_clamp(c.x, a, b), df_clamp(c.y, a, b), df_clamp(c.z, a, b));
}
__DEVICE__ float df_fract(float x) { return x - _floor(x); }
__DEVICE__ float df_spow(float x, float p) {   // sign-preserving power
    if (x < 0.0f) return -_powf(-x, p);
    return _powf(x, p);
}

// Luminance weights of DaVinci Wide Gamut (Y row of DWG->XYZ)
__DEVICE__ float df_luma_dwg(float3 c) { return 0.27411851f * c.x + 0.87363190f * c.y - 0.14775041f * c.z; }
// Rec.709 luma weights (for display referred values)
__DEVICE__ float df_luma_709(float3 c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }

// ---------------------------------------------------------------------------
//  3x3 matrices
// ---------------------------------------------------------------------------
typedef struct { float3 r0; float3 r1; float3 r2; } DFMat3;

__DEVICE__ DFMat3 df_m3(float a, float b, float c, float d, float e, float f, float g, float h, float i) {
    DFMat3 m;
    m.r0 = make_float3(a, b, c);
    m.r1 = make_float3(d, e, f);
    m.r2 = make_float3(g, h, i);
    return m;
}
__DEVICE__ float3 df_mul(DFMat3 m, float3 c) {
    return make_float3(df_dot3(m.r0, c), df_dot3(m.r1, c), df_dot3(m.r2, c));
}
__DEVICE__ DFMat3 df_identity(void) { return df_m3(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f); }

// ---------------------------------------------------------------------------
//  DaVinci Intermediate (log) <-> linear
// ---------------------------------------------------------------------------
__DEVICE__ float df_di_decode(float t) {
    if (t <= 0.02740668f) return t / 10.44426855f;
    return _exp2f(t / 0.07329248f - 7.0f) - 0.0075f;
}
__DEVICE__ float df_di_encode(float x) {
    if (x <= 0.00262409f) return x * 10.44426855f;
    return (_log2f(x + 0.0075f) + 7.0f) * 0.07329248f;
}
__DEVICE__ float3 df_di_decode3(float3 c) { return make_float3(df_di_decode(c.x), df_di_decode(c.y), df_di_decode(c.z)); }
__DEVICE__ float3 df_di_encode3(float3 c) { return make_float3(df_di_encode(c.x), df_di_encode(c.y), df_di_encode(c.z)); }

// "Stops" relative to 18% grey, measured through the DI curve
// (log above ~ -6 stops, linear toe below -> negative values are safe)
// NOTE: DI is log2(x + 0.0075), so these two are exact around grey but drift in deep
// shadows - fine for the film model; use df_stops_from_lin / df_di_from_true_stops to measure
__DEVICE__ float df_stops_from_di(float t) { return (t - DF_DI_MID) / DF_DI_STOP; }
// true exposure in stops relative to 18% grey (for false colour / test cards)
__DEVICE__ float df_stops_from_lin(float lin) { return _log2f(_fmaxf(lin, 1.0e-6f) / DF_MID_GREY); }
__DEVICE__ float df_di_from_stops(float s) { return s * DF_DI_STOP + DF_DI_MID; }
__DEVICE__ float df_di_from_true_stops(float s) { return df_di_encode(DF_MID_GREY * _exp2f(s)); }

// ---------------------------------------------------------------------------
//  Camera log curves  ->  scene linear
// ---------------------------------------------------------------------------
#define DF_CURVE_DI        0
#define DF_CURVE_LOGC3     1
#define DF_CURVE_LOGC4     2
#define DF_CURVE_SLOG3     3
#define DF_CURVE_VLOG      4
#define DF_CURVE_CLOG3     5
#define DF_CURVE_FLOG      6
#define DF_CURVE_FLOG2     7
#define DF_CURVE_APPLELOG  8
#define DF_CURVE_NLOG      9
#define DF_CURVE_BMDFILM5  10
#define DF_CURVE_LOG3G10   11
#define DF_CURVE_LINEAR    12

__DEVICE__ float df_curve_decode(float t, int curve) {
    if (curve == DF_CURVE_DI) return df_di_decode(t);
    if (curve == DF_CURVE_LOGC3) {               // ARRI LogC3, EI 800
        if (t > 0.149658f) return (_powf(10.0f, (t - 0.385537f) / 0.247190f) - 0.052272f) / 5.555556f;
        return (t - 0.092809f) / 5.367655f;
    }
    if (curve == DF_CURVE_LOGC4) {               // ARRI LogC4
        const float a = 2231.82630906f, b = 0.90713587f, c = 0.09286413f;
        const float s = 0.11359721f, tt = -0.01805700f;
        if (t >= 0.0f) return (_exp2f(14.0f * (t - c) / b + 6.0f) - 64.0f) / a;
        return t * s + tt;
    }
    if (curve == DF_CURVE_SLOG3) {               // Sony S-Log3
        if (t >= 171.2102946929f / 1023.0f) return _powf(10.0f, (t * 1023.0f - 420.0f) / 261.5f) * 0.19f - 0.01f;
        return (t * 1023.0f - 95.0f) * 0.01125f / (171.2102946929f - 95.0f);
    }
    if (curve == DF_CURVE_VLOG) {                // Panasonic V-Log
        if (t < 0.181f) return (t - 0.125f) / 5.6f;
        return _powf(10.0f, (t - 0.598206f) / 0.241514f) - 0.00873f;
    }
    if (curve == DF_CURVE_CLOG3) {               // Canon Log 3
        float x;
        if (t < 0.097465473f) x = -(_powf(10.0f, (0.12783901f - t) / 0.36726845f) - 1.0f) / 14.98325f;
        else if (t <= 0.15277891f) x = (t - 0.12512219f) / 1.9754798f;
        else x = (_powf(10.0f, (t - 0.12240537f) / 0.36726845f) - 1.0f) / 14.98325f;
        return x * 0.9f;
    }
    if (curve == DF_CURVE_FLOG) {                // Fujifilm F-Log
        if (t >= 0.100537775f) return (_powf(10.0f, (t - 0.790453f) / 0.344676f) - 0.009468f) / 0.555556f;
        return (t - 0.092864f) / 8.735631f;
    }
    if (curve == DF_CURVE_FLOG2) {               // Fujifilm F-Log2
        if (t >= 0.100686685f) return (_powf(10.0f, (t - 0.384316f) / 0.245281f) - 0.064829f) / 5.555556f;
        return (t - 0.092864f) / 8.799461f;
    }
    if (curve == DF_CURVE_APPLELOG) {            // Apple Log
        const float R0 = -0.05641088f, c = 47.28711236f, b = 0.00964052f, g = 0.08550479f, d = 0.69336945f;
        const float Pt = 0.20855532f;
        if (t >= Pt) return _exp2f((t - d) / g) - b;
        if (t >= 0.0f) return _sqrtf(t / c) + R0;
        return R0;
    }
    if (curve == DF_CURVE_NLOG) {                // Nikon N-Log
        if (t < 452.0f / 1023.0f) { float v = t * 1023.0f / 650.0f; return v * v * v - 0.0075f; }
        return _expf((t * 1023.0f - 619.0f) / 150.0f);
    }
    if (curve == DF_CURVE_BMDFILM5) {            // Blackmagic Film Gen 5
        if (t < 0.13388378f) return (t - 0.09246575f) / 8.28360593f;
        return _expf((t - 0.53001334f) / 0.08692876f) - 0.00549407f;
    }
    if (curve == DF_CURVE_LOG3G10) {             // RED Log3G10
        if (t < 0.0f) return t / 15.1927f - 0.01f;
        return (_powf(10.0f, t / 0.224282f) - 1.0f) / 155.975327f - 0.01f;
    }
    return t;                                    // linear
}

// ---------------------------------------------------------------------------
//  Gamuts -> DaVinci Wide Gamut (all D65, computed from published primaries)
// ---------------------------------------------------------------------------
#define DF_GAMUT_DWG      0
#define DF_GAMUT_AWG3     1
#define DF_GAMUT_AWG4     2
#define DF_GAMUT_SG3C     3
#define DF_GAMUT_SG3      4
#define DF_GAMUT_VGAMUT   5
#define DF_GAMUT_CINEMA   6
#define DF_GAMUT_REC2020  7
#define DF_GAMUT_BMDWG5   8
#define DF_GAMUT_RWG      9
#define DF_GAMUT_REC709   10

__DEVICE__ DFMat3 df_gamut_to_dwg(int g) {
    if (g == DF_GAMUT_AWG3)    return df_m3(0.88505849f, 0.10359376f, 0.01134774f, 0.06922662f, 0.91943152f, 0.01134186f, 0.07536848f, 0.05279596f, 0.87183556f);
    if (g == DF_GAMUT_AWG4)    return df_m3(0.99739594f, -0.02316501f, 0.02576907f, -0.00918308f, 0.91763203f, 0.09155105f, 0.07348799f, 0.09370480f, 0.83280721f);
    if (g == DF_GAMUT_SG3C)    return df_m3(0.85278723f, 0.13247579f, 0.01473698f, -0.01498119f, 0.98702901f, 0.02795218f, 0.03790785f, 0.09167887f, 0.87041328f);
    if (g == DF_GAMUT_SG3)     return df_m3(0.99665004f, -0.02673952f, 0.03008948f, 0.00896200f, 0.92530063f, 0.06573737f, 0.06802042f, 0.09770487f, 0.83427471f);
    if (g == DF_GAMUT_VGAMUT)  return df_m3(0.95878877f, 0.01341688f, 0.02779436f, 0.00862155f, 0.89814902f, 0.09322943f, 0.06543643f, 0.09093024f, 0.84363334f);
    if (g == DF_GAMUT_CINEMA)  return df_m3(1.01389521f, -0.01334367f, -0.00055155f, -0.00764730f, 0.98664179f, 0.02100550f, 0.06758132f, -0.07673855f, 1.00915723f);
    if (g == DF_GAMUT_REC2020) return df_m3(0.89211212f, 0.02436918f, 0.08351870f, 0.03261660f, 0.78613752f, 0.18124588f, 0.06997705f, 0.10474949f, 0.82527346f);
    if (g == DF_GAMUT_BMDWG5)  return df_m3(0.84881264f, 0.11262231f, 0.03856505f, 0.04823363f, 0.92450033f, 0.02726605f, 0.04616402f, 0.03923120f, 0.91460478f);
    if (g == DF_GAMUT_RWG)     return df_m3(1.04618350f, -0.08217532f, 0.03599182f, 0.00299882f, 0.96228146f, 0.03471972f, 0.01830134f, -0.16802076f, 1.14971942f);
    if (g == DF_GAMUT_REC709)  return df_m3(0.56276746f, 0.32351659f, 0.11371596f, 0.07775464f, 0.74957735f, 0.17266802f, 0.06466920f, 0.19199869f, 0.74333211f);
    return df_identity();
}

// ---------------------------------------------------------------------------
//  Camera presets  (curve + gamut).  Order == combo box order in the DCTLs
// ---------------------------------------------------------------------------
#define DF_CAM_DI          0
#define DF_CAM_LOGC3       1
#define DF_CAM_LOGC4       2
#define DF_CAM_SLOG3_SG3C  3
#define DF_CAM_SLOG3_SG3   4
#define DF_CAM_VLOG        5
#define DF_CAM_CLOG3       6
#define DF_CAM_FLOG        7
#define DF_CAM_FLOG2       8
#define DF_CAM_APPLELOG    9
#define DF_CAM_NLOG        10
#define DF_CAM_BMDFILM5    11
#define DF_CAM_LOG3G10     12
#define DF_CAM_REC709      13
#define DF_CAM_COUNT       14

__DEVICE__ int df_cam_curve(int cam) {
    if (cam == DF_CAM_LOGC3) return DF_CURVE_LOGC3;
    if (cam == DF_CAM_LOGC4) return DF_CURVE_LOGC4;
    if (cam == DF_CAM_SLOG3_SG3C || cam == DF_CAM_SLOG3_SG3) return DF_CURVE_SLOG3;
    if (cam == DF_CAM_VLOG) return DF_CURVE_VLOG;
    if (cam == DF_CAM_CLOG3) return DF_CURVE_CLOG3;
    if (cam == DF_CAM_FLOG) return DF_CURVE_FLOG;
    if (cam == DF_CAM_FLOG2) return DF_CURVE_FLOG2;
    if (cam == DF_CAM_APPLELOG) return DF_CURVE_APPLELOG;
    if (cam == DF_CAM_NLOG) return DF_CURVE_NLOG;
    if (cam == DF_CAM_BMDFILM5) return DF_CURVE_BMDFILM5;
    if (cam == DF_CAM_LOG3G10) return DF_CURVE_LOG3G10;
    return DF_CURVE_DI;
}
__DEVICE__ int df_cam_gamut(int cam) {
    if (cam == DF_CAM_LOGC3) return DF_GAMUT_AWG3;
    if (cam == DF_CAM_LOGC4) return DF_GAMUT_AWG4;
    if (cam == DF_CAM_SLOG3_SG3C) return DF_GAMUT_SG3C;
    if (cam == DF_CAM_SLOG3_SG3) return DF_GAMUT_SG3;
    if (cam == DF_CAM_VLOG) return DF_GAMUT_VGAMUT;
    if (cam == DF_CAM_CLOG3) return DF_GAMUT_CINEMA;
    if (cam == DF_CAM_FLOG || cam == DF_CAM_FLOG2 || cam == DF_CAM_APPLELOG || cam == DF_CAM_NLOG) return DF_GAMUT_REC2020;
    if (cam == DF_CAM_BMDFILM5) return DF_GAMUT_BMDWG5;
    if (cam == DF_CAM_LOG3G10) return DF_GAMUT_RWG;
    if (cam == DF_CAM_REC709) return DF_GAMUT_REC709;
    return DF_GAMUT_DWG;
}

// ---------------------------------------------------------------------------
//  Display side: tone curve (Michaelis-Menten with toe), display encodings
// ---------------------------------------------------------------------------
#define DF_DISP_REC709_G24   0
#define DF_DISP_SRGB         1
#define DF_DISP_REC709_G22   2
#define DF_DISP_P3D65_G26    3
#define DF_DISP_DISPLAYP3    4
#define DF_DISP_REC2020_G24  5

__DEVICE__ DFMat3 df_dwg_to_display(int disp) {
    if (disp == DF_DISP_P3D65_G26 || disp == DF_DISP_DISPLAYP3)
        return df_m3(1.53154371f, -0.38718496f, -0.14435875f, -0.10031767f, 1.41325474f, -0.31293708f, -0.09046195f, -0.19316357f, 1.28362552f);
    if (disp == DF_DISP_REC2020_G24)
        return df_m3(1.13030218f, -0.02039285f, -0.10990933f, -0.02554706f, 1.31084932f, -0.28530226f, -0.09259861f, -0.16465302f, 1.25725163f);
    return df_m3(1.89861490f, -0.79217618f, -0.10643872f, -0.16894879f, 1.48897575f, -0.32002697f, -0.12153916f, -0.31567585f, 1.43721501f);
}

__DEVICE__ float df_srgb_oetf(float x) {
    if (x <= 0.0031308f) return x * 12.92f;
    return 1.055f * _powf(x, 1.0f / 2.4f) - 0.055f;
}
__DEVICE__ float df_srgb_eotf(float v) {
    if (v <= 0.04045f) return v / 12.92f;
    return _powf((v + 0.055f) / 1.055f, 2.4f);
}
__DEVICE__ float df_display_encode(float x, int disp) {
    x = _fmaxf(x, 0.0f);
    if (disp == DF_DISP_SRGB || disp == DF_DISP_DISPLAYP3) return df_srgb_oetf(x);
    if (disp == DF_DISP_REC709_G22) return _powf(x, 1.0f / 2.2f);
    if (disp == DF_DISP_P3D65_G26) return _powf(x, 1.0f / 2.6f);
    return _powf(x, 1.0f / 2.4f);
}
__DEVICE__ float df_display_decode(float v, int disp) {
    v = _fmaxf(v, 0.0f);
    if (disp == DF_DISP_SRGB || disp == DF_DISP_DISPLAYP3) return df_srgb_eotf(v);
    if (disp == DF_DISP_REC709_G22) return _powf(v, 2.2f);
    if (disp == DF_DISP_P3D65_G26) return _powf(v, 2.6f);
    return _powf(v, 2.4f);
}

// Tone curve parameters.  mid = display-linear value for 18% grey.
//   d(x) = x^c / (x^c + k^c)            (Michaelis-Menten / "filmic" sigmoid)
//   then toe/flare:  d' = d^2 / (d + toe)
//   then normalised so that "white" (stops above grey) reaches 1.0
__DEVICE__ float df_mm_raw(float x, float c, float k) {
    if (x <= 0.0f) return 0.0f;
    float xc = _powf(x, c);
    return xc / (xc + _powf(k, c));
}
__DEVICE__ float df_tone_k(float c, float mid, float toe) {
    // pre-toe target so that after the toe 18% lands on 'mid'
    float m = 0.5f * (mid + _sqrtf(mid * mid + 4.0f * mid * toe));
    m = df_clamp(m, 0.001f, 0.95f);
    return DF_MID_GREY * _powf((1.0f - m) / m, 1.0f / c);
}
__DEVICE__ float df_tone_apply(float x, float c, float mid, float toe, float whiteStops) {
    float k = df_tone_k(c, mid, toe);
    float d = df_mm_raw(x, c, k);
    d = d * d / (d + toe);
    float w = df_mm_raw(DF_MID_GREY * _exp2f(whiteStops), c, k);
    w = w * w / (w + toe);
    return d / w;
}
__DEVICE__ float df_tone_inverse(float y, float c, float mid, float toe, float whiteStops) {
    float k = df_tone_k(c, mid, toe);
    float w = df_mm_raw(DF_MID_GREY * _exp2f(whiteStops), c, k);
    w = w * w / (w + toe);
    float dp = _fmaxf(y, 0.0f) * w;
    float d = 0.5f * (dp + _sqrtf(dp * dp + 4.0f * dp * toe));
    d = df_clamp(d, 0.0f, 0.9995f);
    return k * _powf(d / (1.0f - d), 1.0f / c);
}

// Neutral defaults used by the whole suite (and by the Rec.709 input inverse)
#define DF_TONE_C      1.25f
#define DF_TONE_MID    0.1246f   // = 0.42^2.4 -> 18% grey sits at ~42% on a Rec.709 display
#define DF_TONE_TOE    0.008f
#define DF_TONE_WHITE  6.5f

// Rec.709 (gamma 2.4, display referred) -> scene linear DWG, per-channel approximation
__DEVICE__ float3 df_rec709_to_lin_dwg_approx(float3 v) {
    float3 l = make_float3(
        df_tone_inverse(df_display_decode(v.x, DF_DISP_REC709_G24), DF_TONE_C, DF_TONE_MID, DF_TONE_TOE, DF_TONE_WHITE),
        df_tone_inverse(df_display_decode(v.y, DF_DISP_REC709_G24), DF_TONE_C, DF_TONE_MID, DF_TONE_TOE, DF_TONE_WHITE),
        df_tone_inverse(df_display_decode(v.z, DF_DISP_REC709_G24), DF_TONE_C, DF_TONE_MID, DF_TONE_TOE, DF_TONE_WHITE));
    return df_mul(df_gamut_to_dwg(DF_GAMUT_REC709), l);
}


// ---------------------------------------------------------------------------
//  White balance (CAT02 von Kries in DWG linear)
// ---------------------------------------------------------------------------
__DEVICE__ float2 df_planck_xy(float T) {
    T = df_clamp(T, 1667.0f, 25000.0f);
    float it = 1000.0f / T;           // 1e3/T, so it^3 * 1e9 == 1e9/T^3
    float x;
    if (T <= 4000.0f) x = -0.2661239f * it * it * it - 0.2343589f * it * it + 0.8776956f * it + 0.179910f;
    else              x = -3.0258469f * it * it * it + 2.1070379f * it * it + 0.2226347f * it + 0.240390f;
    float y;
    if (T <= 2222.0f)      y = -1.1063814f * x * x * x - 1.34811020f * x * x + 2.18555832f * x - 0.20219683f;
    else if (T <= 4000.0f) y = -0.9549476f * x * x * x - 1.37418593f * x * x + 2.09137015f * x - 0.16748867f;
    else                   y =  3.0817580f * x * x * x - 5.87338670f * x * x + 3.75112997f * x - 0.37001483f;
    return make_float2(x, y);
}
__DEVICE__ float2 df_xy_to_uv(float2 xy) {
    float d = -2.0f * xy.x + 12.0f * xy.y + 3.0f;
    return make_float2(4.0f * xy.x / d, 6.0f * xy.y / d);
}
__DEVICE__ float2 df_uv_to_xy(float2 uv) {
    float d = 2.0f * uv.x - 8.0f * uv.y + 4.0f;
    return make_float2(3.0f * uv.x / d, 2.0f * uv.y / d);
}
__DEVICE__ float3 df_xy_to_lms(float2 xy) {
    float3 XYZ = make_float3(xy.x / xy.y, 1.0f, (1.0f - xy.x - xy.y) / xy.y);
    DFMat3 cat = df_m3(0.7328f, 0.4296f, -0.1624f, -0.7036f, 1.6975f, 0.0061f, 0.0030f, 0.0136f, 0.9834f);
    return df_mul(cat, XYZ);
}
// temp, tint in -100..+100.  +temp = warmer, +tint = more magenta.
__DEVICE__ float3 df_white_balance(float3 lin, float temp, float tint) {
    if (_fabs(temp) < 0.001f && _fabs(tint) < 0.001f) return lin;
    float mired = 1.0e6f / 6504.0f - temp * 1.0f;
    mired = df_clamp(mired, 40.0f, 600.0f);
    float2 uvT = df_xy_to_uv(df_planck_xy(1.0e6f / mired));
    float2 uvR = df_xy_to_uv(df_planck_xy(6504.0f));
    float2 uvD = df_xy_to_uv(make_float2(0.3127f, 0.3290f));
    float2 uvS = make_float2(uvD.x + uvT.x - uvR.x, uvD.y + uvT.y - uvR.y + tint * 0.00012f);
    float3 lmsS = df_xy_to_lms(df_uv_to_xy(uvS));
    float3 lmsD = df_xy_to_lms(make_float2(0.3127f, 0.3290f));
    DFMat3 toLMS = df_m3(0.64724898f, 0.50672865f, -0.20474650f, -0.02824542f, 1.37747102f, -0.31382314f, -0.09149025f, -0.12327854f, 1.30219955f);
    DFMat3 toDWG = df_m3(1.53598035f, -0.55540460f, 0.10765461f, 0.05731779f, 0.72124512f, 0.18282837f, 0.11334152f, 0.02925814f, 0.79280335f);
    float3 lms = df_mul(toLMS, lin);
    lms = make_float3(lms.x * lmsD.x / lmsS.x, lms.y * lmsD.y / lmsS.y, lms.z * lmsD.z / lmsS.z);
    return df_mul(toDWG, lms);
}

// ---------------------------------------------------------------------------
//  Contrast in DI log space
//  mode 0 = per channel (film-like, adds saturation with contrast)
//  mode 1 = luminance only (keeps saturation)
// ---------------------------------------------------------------------------
__DEVICE__ float df_contrast_curve(float t, float contrast, float pivot, float shadows, float highlights, float blackPt, float softClip) {
    float y = pivot + (t - pivot) * contrast;
    // shadow / highlight range adjustments (like log wheels), +-1 = +-1 stop
    float ws = 1.0f - df_smooth(pivot - 0.25f, pivot + 0.05f, t);
    float wh = df_smooth(pivot - 0.05f, pivot + 0.30f, t);
    y = y + shadows * DF_DI_STOP * ws + highlights * DF_DI_STOP * wh;
    // black point: shifts the floor, faded out towards the pivot
    y = y + blackPt * 0.1f * (1.0f - df_smooth(0.0f, pivot, t));
    // soft highlight clip in log: compress everything above 'top'
    if (softClip > 0.0f) {
        float top = df_lerp(1.2f, 0.62f, softClip);
        if (y > top) { float r = 1.0f - top + 0.25f; y = top + r * (1.0f - _expf(-(y - top) / r)); }
    }
    return y;
}
__DEVICE__ float3 df_contrast(float3 di, float contrast, float pivot, float shadows, float highlights, float blackPt, float softClip, int mode) {
    if (mode == 1) {
        float3 lin = df_di_decode3(di);
        float L = _fmaxf(df_luma_dwg(lin), 1.0e-5f);
        float Lt = df_di_encode(L);
        float Ln = df_di_decode(df_contrast_curve(Lt, contrast, pivot, shadows, highlights, blackPt, softClip));
        return df_di_encode3(lin * (Ln / L));
    }
    return make_float3(df_contrast_curve(di.x, contrast, pivot, shadows, highlights, blackPt, softClip),
                       df_contrast_curve(di.y, contrast, pivot, shadows, highlights, blackPt, softClip),
                       df_contrast_curve(di.z, contrast, pivot, shadows, highlights, blackPt, softClip));
}

// ---------------------------------------------------------------------------
//  Saturation helpers (linear DWG)
// ---------------------------------------------------------------------------
__DEVICE__ float3 df_saturation(float3 lin, float sat) {
    float Y = df_luma_dwg(lin);
    return df_f3(Y) + (lin - df_f3(Y)) * sat;
}
// hexcone chroma plane: u = R-(G+B)/2, v = (G-B)*sqrt3/2 ; mean preserved
__DEVICE__ float3 df_uv_from_rgb(float3 c) {
    return make_float3((c.x + c.y + c.z) / 3.0f, c.x - 0.5f * (c.y + c.z), 0.8660254f * (c.y - c.z));
}
__DEVICE__ float3 df_rgb_from_uv(float3 m) {   // m = (mean, u, v)
    return make_float3(m.x + 0.6666667f * m.y,
                       m.x - 0.3333333f * m.y + 0.5773503f * m.z,
                       m.x - 0.3333333f * m.y - 0.5773503f * m.z);
}
// hue (degrees) -> unit offset vector in RGB that keeps the mean
__DEVICE__ float3 df_hue_vector(float hueDeg) {
    float a = hueDeg * DF_PI / 180.0f;
    return df_rgb_from_uv(make_float3(0.0f, _cosf(a), _sinf(a)));
}
__DEVICE__ float3 df_vibrance(float3 lin, float vib) {
    float mx = df_max3(lin), mn = df_min3(lin);
    float s = (mx - mn) / (_fabs(mx) + 1.0e-4f);
    float amt = 1.0f + vib * (1.0f - df_sat01(s));
    return df_saturation(lin, amt);
}

// ---------------------------------------------------------------------------
//  RGB mixer (linear DWG) + per channel lift/gain/contrast (DI)
// ---------------------------------------------------------------------------
__DEVICE__ float3 df_rgb_mixer(float3 lin, float3 rr, float3 gg, float3 bb, int preserveLum) {
    if (preserveLum != 0) {
        float sr = rr.x + rr.y + rr.z, sg = gg.x + gg.y + gg.z, sb = bb.x + bb.y + bb.z;
        if (_fabs(sr) > 1.0e-4f) rr = rr / sr;
        if (_fabs(sg) > 1.0e-4f) gg = gg / sg;
        if (_fabs(sb) > 1.0e-4f) bb = bb / sb;
    }
    return make_float3(df_dot3(rr, lin), df_dot3(gg, lin), df_dot3(bb, lin));
}

// ---------------------------------------------------------------------------
//  6-vector colour separation (works on DI log values)
//  hues: 0 Red, 1 Yellow, 2 Green, 3 Cyan, 4 Blue, 5 Magenta (60 deg apart)
// ---------------------------------------------------------------------------
__DEVICE__ float df_hue_weight(float hueDeg, float centre, float width) {
    float d = hueDeg - centre;
    d = d - 360.0f * _floor((d + 180.0f) / 360.0f);
    float a = df_sat01(_fabs(d) / width);
    return 0.5f + 0.5f * _cosf(a * DF_PI);
}
// accumulate one vector: hue shift (deg), sat (multiplier-1), lum (stops)
__DEVICE__ float3 df_color_band(float3 acc, float hueDeg, float chroma, float centre,
                                float hShift, float sat, float lum) {
    float w = df_hue_weight(hueDeg, centre, 60.0f) * df_smooth(0.0f, 0.06f, chroma);
    return make_float3(acc.x + w * hShift, acc.y + w * sat, acc.z + w * lum);
}
__DEVICE__ float3 df_color_separation(float3 di, float3 adjR, float3 adjY, float3 adjG, float3 adjC, float3 adjB, float3 adjM, float globalSat) {
    float3 m = df_uv_from_rgb(di);
    float chroma = _sqrtf(m.y * m.y + m.z * m.z);
    float hue = _atan2f(m.z, m.y) * 180.0f / DF_PI;
    if (hue < 0.0f) hue = hue + 360.0f;
    float3 acc = make_float3(0.0f, 0.0f, 0.0f);
    acc = df_color_band(acc, hue, chroma, 0.0f,   adjR.x, adjR.y, adjR.z);
    acc = df_color_band(acc, hue, chroma, 60.0f,  adjY.x, adjY.y, adjY.z);
    acc = df_color_band(acc, hue, chroma, 120.0f, adjG.x, adjG.y, adjG.z);
    acc = df_color_band(acc, hue, chroma, 180.0f, adjC.x, adjC.y, adjC.z);
    acc = df_color_band(acc, hue, chroma, 240.0f, adjB.x, adjB.y, adjB.z);
    acc = df_color_band(acc, hue, chroma, 300.0f, adjM.x, adjM.y, adjM.z);
    float nh = (hue + acc.x) * DF_PI / 180.0f;
    float nc = chroma * _fmaxf(0.0f, 1.0f + acc.y) * globalSat;
    float mean = m.x + acc.z * DF_DI_STOP;
    return df_rgb_from_uv(make_float3(mean, nc * _cosf(nh), nc * _sinf(nh)));
}

// ---------------------------------------------------------------------------
//  Tone node: split toning / fade / saturation (DI log)
// ---------------------------------------------------------------------------
__DEVICE__ float3 df_tone(float3 di,
                          float shHue, float shAmt, float midHue, float midAmt, float hiHue, float hiAmt,
                          float balance, float fade, float sat, float vib, float density) {
    float l = (di.x + di.y + di.z) / 3.0f;
    float b = balance * 0.12f;
    float ws = 1.0f - df_smooth(0.10f + b, DF_DI_MID + 0.08f + b, l);
    float wh = df_smooth(DF_DI_MID - 0.06f + b, 0.70f + b, l);
    float wm = df_sat01(1.0f - ws - wh);
    float3 o = df_hue_vector(shHue) * (shAmt * ws * 0.06f)
             + df_hue_vector(midHue) * (midAmt * wm * 0.06f)
             + df_hue_vector(hiHue) * (hiAmt * wh * 0.06f);
    float3 r = di + o;
    // saturation / vibrance / density in linear
    float3 lin = df_di_decode3(r);
    lin = df_saturation(lin, sat);
    if (vib != 0.0f) lin = df_vibrance(lin, vib);
    if (density != 0.0f) {   // subtractive "film density": saturated colours get darker
        float mx = df_max3(lin), mn = df_min3(lin);
        float ch = df_sat01((mx - mn) / (_fabs(mx) + 1.0e-4f));
        lin = lin * (1.0f - density * 0.4f * ch);
    }
    r = df_di_encode3(lin);
    // fade: lifts the blacks in a soft, matte way
    if (fade > 0.0f) {
        float lift = fade * 0.10f;
        r = make_float3(r.x + lift * (1.0f - df_smooth(0.0f, DF_DI_MID + 0.05f, r.x)),
                        r.y + lift * (1.0f - df_smooth(0.0f, DF_DI_MID + 0.05f, r.y)),
                        r.z + lift * (1.0f - df_smooth(0.0f, DF_DI_MID + 0.05f, r.z)));
    }
    return r;
}

// ---------------------------------------------------------------------------
//  Film stocks  (original DaviFilm characters - not copies of any product)
// ---------------------------------------------------------------------------
typedef struct {
    float3 slope;      // per channel contrast in stops domain
    float3 offset;     // per channel balance (stops)
    float3 toe;        // shadow compression
    float3 shoulder;   // highlight compression
    DFMat3 xtalk;      // dye crosstalk (in stops domain, rows sum to 1)
    float  sat;        // saturation
    float  subtr;      // subtractive density
    float3 shTint;     // shadow tint (stops)
    float3 hiTint;     // highlight tint (stops)
    float  mono;       // 1 = black & white
    float  grain;      // grain strength relative to a 500-speed cine negative (1.0)
    float  grainUm;    // typical grain clump size on the film (micrometres)
    float  halation;   // halation tendency (1 = normal anti-halation backing)
    float  reversal;   // 1 = slide / reversal film (a positive: no print needed)
} DFStock;

#define DF_STOCK_NEUTRAL     0
#define DF_STOCK_D250        1
#define DF_STOCK_T500        2
#define DF_STOCK_P400        3
#define DF_STOCK_G200        4
#define DF_STOCK_S100        5
#define DF_STOCK_N800        6
#define DF_STOCK_BLEACH      7
#define DF_STOCK_XPRO        8
#define DF_STOCK_BW400       9
#define DF_STOCK_COUNT       10

__DEVICE__ DFStock df_stock(int id) {
    DFStock s;
    s.slope = df_f3(1.0f); s.offset = df_f3(0.0f); s.toe = df_f3(0.3f); s.shoulder = df_f3(0.3f);
    s.xtalk = df_identity(); s.sat = 1.0f; s.subtr = 0.1f;
    s.shTint = df_f3(0.0f); s.hiTint = df_f3(0.0f); s.mono = 0.0f;
    s.grain = 1.0f; s.grainUm = 8.0f; s.halation = 1.0f; s.reversal = 0.0f;
    if (id == DF_STOCK_D250) {          // "DV-250D Daylight": clean, warm highlights, cool deep shadows
        s.slope = make_float3(1.00f, 0.98f, 0.94f); s.offset = make_float3(0.04f, 0.0f, -0.06f);
        s.toe = make_float3(0.40f, 0.40f, 0.34f); s.shoulder = make_float3(0.50f, 0.52f, 0.62f);
        s.xtalk = df_m3(0.93f, 0.05f, 0.02f, 0.04f, 0.92f, 0.04f, 0.01f, 0.07f, 0.92f);
        s.sat = 1.05f; s.subtr = 0.25f;
        s.shTint = make_float3(-0.04f, 0.0f, 0.06f); s.hiTint = make_float3(0.08f, 0.03f, -0.07f);
    } else if (id == DF_STOCK_T500) {   // "DV-500T Tungsten Cine": teal shadows, amber highlights
        s.slope = make_float3(0.97f, 1.0f, 1.04f); s.offset = make_float3(-0.05f, 0.0f, 0.06f);
        s.toe = make_float3(0.50f, 0.48f, 0.45f); s.shoulder = make_float3(0.65f, 0.70f, 0.80f);
        s.xtalk = df_m3(0.94f, 0.04f, 0.02f, 0.02f, 0.93f, 0.05f, 0.01f, 0.06f, 0.93f);
        s.sat = 0.95f; s.subtr = 0.30f;
        s.shTint = make_float3(-0.14f, 0.03f, 0.12f); s.hiTint = make_float3(0.12f, 0.04f, -0.08f);
    } else if (id == DF_STOCK_P400) {   // "DV-400 Portrait": soft, pastel, flattering skin
        s.slope = make_float3(0.90f, 0.90f, 0.88f); s.offset = make_float3(0.05f, 0.02f, -0.03f);
        s.toe = make_float3(0.60f, 0.60f, 0.60f); s.shoulder = make_float3(0.80f, 0.80f, 0.85f);
        s.xtalk = df_m3(0.90f, 0.07f, 0.03f, 0.05f, 0.90f, 0.05f, 0.02f, 0.08f, 0.90f);
        s.sat = 0.88f; s.subtr = 0.15f;
        s.shTint = make_float3(0.0f, 0.02f, 0.03f); s.hiTint = make_float3(0.06f, 0.03f, -0.02f);
    } else if (id == DF_STOCK_G200) {   // "DV-200 Golden": consumer warmth, yellow-greens
        s.slope = make_float3(1.03f, 1.0f, 0.93f); s.offset = make_float3(0.07f, 0.04f, -0.10f);
        s.toe = make_float3(0.40f, 0.42f, 0.36f); s.shoulder = make_float3(0.50f, 0.55f, 0.70f);
        s.xtalk = df_m3(0.95f, 0.03f, 0.02f, 0.08f, 0.89f, 0.03f, 0.02f, 0.06f, 0.92f);
        s.sat = 1.12f; s.subtr = 0.30f;
        s.shTint = make_float3(0.02f, 0.01f, -0.02f); s.hiTint = make_float3(0.10f, 0.06f, -0.10f);
    } else if (id == DF_STOCK_S100) {   // "DV-100 Slide": dense, saturated reversal
        s.slope = make_float3(1.15f, 1.15f, 1.18f); s.offset = make_float3(0.0f, 0.0f, 0.02f);
        s.toe = make_float3(0.25f, 0.25f, 0.22f); s.shoulder = make_float3(0.35f, 0.35f, 0.35f);
        s.xtalk = df_m3(1.08f, -0.05f, -0.03f, -0.04f, 1.07f, -0.03f, -0.02f, -0.05f, 1.07f);
        s.sat = 1.25f; s.subtr = 0.45f;
        s.shTint = make_float3(-0.03f, -0.01f, 0.06f); s.hiTint = make_float3(0.02f, 0.02f, -0.02f);
    } else if (id == DF_STOCK_N800) {   // "DV-800 Night": low contrast, green-teal shadows
        s.slope = make_float3(0.94f, 0.95f, 0.96f); s.offset = make_float3(-0.02f, 0.02f, 0.04f);
        s.toe = make_float3(0.70f, 0.66f, 0.62f); s.shoulder = make_float3(0.70f, 0.70f, 0.75f);
        s.xtalk = df_m3(0.92f, 0.06f, 0.02f, 0.03f, 0.93f, 0.04f, 0.02f, 0.06f, 0.92f);
        s.sat = 0.90f; s.subtr = 0.20f;
        s.shTint = make_float3(-0.08f, 0.06f, 0.07f); s.hiTint = make_float3(0.06f, 0.03f, -0.05f);
    } else if (id == DF_STOCK_BLEACH) { // "Bleach Bypass": silver retained, gritty
        s.slope = make_float3(1.22f, 1.22f, 1.22f); s.toe = df_f3(0.2f); s.shoulder = df_f3(0.25f);
        s.sat = 0.45f; s.subtr = 0.0f; s.hiTint = make_float3(0.02f, 0.02f, 0.0f);
    } else if (id == DF_STOCK_XPRO) {   // "Cross Process": cyan shadows, yellow highs
        s.slope = make_float3(1.12f, 1.06f, 0.84f); s.offset = make_float3(0.0f, 0.06f, -0.08f);
        s.toe = make_float3(0.25f, 0.30f, 0.45f); s.shoulder = make_float3(0.40f, 0.40f, 0.70f);
        s.xtalk = df_m3(1.05f, -0.03f, -0.02f, -0.02f, 1.06f, -0.04f, -0.03f, -0.03f, 1.06f);
        s.sat = 1.20f; s.subtr = 0.35f;
        s.shTint = make_float3(-0.10f, 0.05f, 0.14f); s.hiTint = make_float3(0.06f, 0.10f, -0.14f);
    } else if (id == DF_STOCK_BW400) {  // "DV-400 Mono": panchromatic B&W
        s.slope = df_f3(1.10f); s.toe = df_f3(0.40f); s.shoulder = df_f3(0.45f);
        s.mono = 1.0f; s.sat = 0.0f; s.subtr = 0.0f;
    }
    return s;
}

__DEVICE__ float df_film_channel(float e, float slope, float offset, float toe, float shoulder, float shT, float hiT) {
    float y = e * slope + offset;
    if (y > 0.0f) y = y / (1.0f + shoulder * y / 8.0f);
    else          y = y / (1.0f - toe * y / 8.0f);
    float ws = 1.0f - df_smooth(-5.0f, 0.0f, y);
    float wh = df_smooth(0.0f, 4.0f, y);
    return y + shT * ws + hiT * wh;
}

// Film negative character.  Input/Output: scene linear DWG
//  strength 0..1, contrast / sat multipliers around the stock values
__DEVICE__ float3 df_film_apply(float3 lin, DFStock s, float strength, float contrast, float satMul, float warmth) {
    float3 di = df_di_encode3(lin);
    float3 e = make_float3(df_stops_from_di(di.x), df_stops_from_di(di.y), df_stops_from_di(di.z));
    if (s.mono > 0.5f) {
        float m = 0.25f * e.x + 0.62f * e.y + 0.13f * e.z;
        e = df_f3(m);
    }
    e = df_mul(s.xtalk, e);
    float3 slope = s.slope * contrast;
    float3 off = s.offset + make_float3(warmth * 0.08f, 0.0f, -warmth * 0.08f);
    float3 y = make_float3(df_film_channel(e.x, slope.x, off.x, s.toe.x, s.shoulder.x, s.shTint.x, s.hiTint.x),
                           df_film_channel(e.y, slope.y, off.y, s.toe.y, s.shoulder.y, s.shTint.y, s.hiTint.y),
                           df_film_channel(e.z, slope.z, off.z, s.toe.z, s.shoulder.z, s.shTint.z, s.hiTint.z));
    float3 f = df_di_decode3(make_float3(df_di_from_stops(y.x), df_di_from_stops(y.y), df_di_from_stops(y.z)));
    if (s.mono > 0.5f) {
        float Y = df_luma_dwg(f);
        f = df_f3(Y);
    } else {
        f = df_saturation(f, s.sat * satMul);
        float mx = df_max3(f), mn = df_min3(f);
        float ch = df_sat01((mx - mn) / (_fabs(mx) + 1.0e-4f));
        f = f * (1.0f - s.subtr * 0.35f * ch);
    }
    if (strength >= 0.999f) return f;
    return df_di_decode3(df_lerp3(di, df_di_encode3(f), strength));
}
__DEVICE__ float3 df_film_look(float3 lin, int stockId, float strength, float contrast, float satMul, float warmth) {
    return df_film_apply(lin, df_stock(stockId), strength, contrast, satMul, warmth);
}


// ---------------------------------------------------------------------------
//  Halation / bloom  (energy masks are blurred by the caller)
// ---------------------------------------------------------------------------
// bright energy that feeds halation (film: mostly the red-sensitive layer)
// halation / bloom saturate towards this much energy (linear, ~5 stops over grey),
// whatever the threshold - so a higher threshold always means less glow
#define DF_HAL_CAP 5.76f
// t = linear threshold (df_halation_threshold), precomputed once per frame
__DEVICE__ float df_halation_threshold(float thresholdStops) { return DF_MID_GREY * _exp2f(thresholdStops); }
__DEVICE__ float df_halation_energy_t(float3 lin, float t) {
    float l = 0.55f * lin.x + 0.35f * lin.y + 0.10f * lin.z;
    float k = t * 0.5f;                             // soft knee
    float x = l - t + k;
    float e;
    if (x <= 0.0f) return 0.0f;
    if (x < 2.0f * k) e = x * x / (4.0f * k);
    else e = l - t;
    return e / (1.0f + e / DF_HAL_CAP);            // film saturates: compress huge highlights
}
__DEVICE__ float df_halation_energy(float3 lin, float thresholdStops) {
    return df_halation_energy_t(lin, df_halation_threshold(thresholdStops));
}
__DEVICE__ float3 df_bloom_energy_t(float3 lin, float t) {
    float3 e = make_float3(_fmaxf(lin.x - t, 0.0f), _fmaxf(lin.y - t, 0.0f), _fmaxf(lin.z - t, 0.0f));
    float c = DF_HAL_CAP;
    return make_float3(e.x / (1.0f + e.x / c), e.y / (1.0f + e.y / c), e.z / (1.0f + e.z / c));
}
__DEVICE__ float3 df_bloom_energy(float3 lin, float thresholdStops) {
    return df_bloom_energy_t(lin, df_halation_threshold(thresholdStops));
}
// halation tint from hue (deg): 0 = red, 20 = orange-red, 40 = orange
__DEVICE__ float3 df_halation_tint(float hueDeg, float sat) {
    float3 v = df_hue_vector(hueDeg);
    float3 t = df_f3(1.0f) + v * (1.5f * sat);
    t = make_float3(_fmaxf(t.x, 0.0f), _fmaxf(t.y, 0.0f), _fmaxf(t.z, 0.0f));
    return t / _fmaxf(df_max3(t), 1.0e-4f);
}
// gaussian sampling pattern (golden angle spiral); i in [0,n)
// returns offset in pixels (x,y); weight via df_spiral_weight
__DEVICE__ float2 df_spiral_offset(int i, int n, float radius, float rot) {
    float r = _sqrtf(((float)i + 0.5f) / (float)n) * radius;
    float a = (float)i * 2.39996323f + rot;
    return make_float2(r * _cosf(a), r * _sinf(a));
}
__DEVICE__ float df_spiral_weight(int i, int n) {
    // equal-area spiral already has uniform density -> gaussian weight by radius
    float rr = ((float)i + 0.5f) / (float)n;      // (r/radius)^2
    return _expf(-rr * 3.0f);
}

// ---------------------------------------------------------------------------
//  Film grain
// ---------------------------------------------------------------------------
__DEVICE__ unsigned int df_hash_u(unsigned int x) {
    x = x ^ (x >> 16); x = x * 0x7feb352du;
    x = x ^ (x >> 15); x = x * 0x846ca68bu;
    x = x ^ (x >> 16);
    return x;
}
__DEVICE__ float df_hash2(int x, int y, int s) {
    unsigned int h = df_hash_u((unsigned int)x * 1597334677u ^ df_hash_u((unsigned int)y * 3812015801u + (unsigned int)s * 2654435761u));
    return (float)(h & 0x00FFFFFFu) / 16777216.0f;
}
// approx. gaussian N(0,1): sum of 3 uniforms taken from ONE hash (3 x 10 bits)
__DEVICE__ float df_gauss2(int x, int y, int s) {
    unsigned int h = df_hash_u((unsigned int)x * 1597334677u ^ df_hash_u((unsigned int)y * 3812015801u + (unsigned int)s * 2654435761u));
    float a = (float)(h & 1023u), b = (float)((h >> 10) & 1023u), c = (float)((h >> 20) & 1023u);
    return ((a + b + c + 1.5f) * 0.0009765625f - 1.5f) * 2.0f;
}
// value noise with grain size in pixels (>= 0.5)
__DEVICE__ float df_value_noise(float x, float y, float size, int seed) {
    if (size <= 1.0f) {
        float g = df_gauss2((int)x, (int)y, seed);
        return g;
    }
    float fx = x / size, fy = y / size;
    float ix = _floor(fx), iy = _floor(fy);
    float tx = fx - ix, ty = fy - iy;
    tx = tx * tx * (3.0f - 2.0f * tx); ty = ty * ty * (3.0f - 2.0f * ty);
    int X = (int)ix, Y = (int)iy;
    float a = df_gauss2(X, Y, seed), b = df_gauss2(X + 1, Y, seed);
    float c = df_gauss2(X, Y + 1, seed), d = df_gauss2(X + 1, Y + 1, seed);
    float v = df_lerp(df_lerp(a, b, tx), df_lerp(c, d, tx), ty);
    // bilinear interpolation lowers the variance; compensate
    float var = ((1.0f - tx) * (1.0f - tx) + tx * tx) * ((1.0f - ty) * (1.0f - ty) + ty * ty);
    return v / _sqrtf(_fmaxf(var, 0.25f));
}
// two octaves, offset grids to hide lattice
__DEVICE__ float df_grain_field(float x, float y, float size, int seed) {
    float a = df_value_noise(x, y, size, seed);
    float b = df_value_noise(x + 17.31f, y + 5.77f, size * 0.55f + 0.5f, seed + 7919);
    return (a * 0.75f + b * 0.45f) / 0.87f;
}
// grain response: how visible grain is at a given exposure (stops from 18%)
__DEVICE__ float df_grain_response(float stops, float shadowBias) {
    float c = -0.6f - shadowBias * 1.5f;
    float w = _expf(-((stops - c) * (stops - c)) / (2.0f * 2.6f * 2.6f));
    float hi = 1.0f - df_smooth(3.0f, 6.0f, stops) * 0.7f;
    return (0.25f + 0.75f * w) * hi;
}
// returns grain offset to ADD to DI values
__DEVICE__ float3 df_grain(float3 di, float px, float py, float amount, float size, float chroma, float shadowBias, int seed) {
    if (amount <= 0.0f) return df_f3(0.0f);
    float mono = df_grain_field(px, py, size, seed);
    float3 col = make_float3(df_grain_field(px, py, size, seed + 1013),
                             df_grain_field(px, py, size, seed + 2027),
                             df_grain_field(px, py, size, seed + 3041));
    float3 n = df_f3(mono) * (1.0f - chroma) + col * chroma;
    float l = (di.x + di.y + di.z) / 3.0f;
    float r = df_grain_response(df_stops_from_di(l), shadowBias);
    return n * (amount * 0.030f * r);
}

// ---------------------------------------------------------------------------
//  Output transform: scene linear DWG -> display code values
// ---------------------------------------------------------------------------
#define DF_CURVE_FILMIC     0
#define DF_CURVE_SOFT       1
#define DF_CURVE_CONTRAST   2
#define DF_CURVE_WARM       3
#define DF_CURVE_COOL       4
#define DF_CURVE_CLIP       5

__DEVICE__ float3 df_gamut_compress(float3 c, float amount) {
    // pull negative channels back toward luminance (soft)
    float Y = _fmaxf(df_luma_709(c), 0.0f);
    float mn = df_min3(c);
    if (mn >= 0.0f || amount <= 0.0f) return c;
    float t = Y / (Y - mn + 1.0e-6f);                   // factor that would make min == 0
    t = df_lerp(1.0f, t, amount);
    return df_f3(Y) + (c - df_f3(Y)) * t;
}

// Output transform, part 1: scene linear DWG -> display linear RGB (tone mapped, before gamut mapping)
__DEVICE__ float3 df_output_tonemap(float3 lin, int disp, int curve, float contrast, float midPct, float toe,
                                    float whiteStops, float sat, float huePreserve) {
    float3 cm = df_f3(DF_TONE_C);
    float3 mm = df_f3(1.0f);
    if (curve == DF_CURVE_SOFT)     cm = df_f3(1.05f);
    if (curve == DF_CURVE_CONTRAST) cm = df_f3(1.45f);
    if (curve == DF_CURVE_WARM)   { cm = make_float3(1.32f, 1.30f, 1.40f); mm = make_float3(1.05f, 1.0f, 0.93f); }
    if (curve == DF_CURVE_COOL)   { cm = make_float3(1.36f, 1.30f, 1.28f); mm = make_float3(0.95f, 1.0f, 1.06f); }
    cm = cm * contrast;
    float mid = _powf(df_clamp(midPct, 5.0f, 80.0f) / 100.0f, 2.4f);
    lin = df_saturation(lin, sat);
    float3 d;
    if (curve == DF_CURVE_CLIP) {
        d = lin * (mid / DF_MID_GREY);
    } else {
        float3 pc = make_float3(df_tone_apply(lin.x, cm.x, mid * mm.x, toe, whiteStops),
                                df_tone_apply(lin.y, cm.y, mid * mm.y, toe, whiteStops),
                                df_tone_apply(lin.z, cm.z, mid * mm.z, toe, whiteStops));
        if (huePreserve > 0.0f) {
            float Y = _fmaxf(df_luma_dwg(lin), 1.0e-6f);
            float Yt = df_tone_apply(Y, cm.y, mid, toe, whiteStops);
            float3 lp = lin * (Yt / Y);
            pc = df_lerp3(pc, lp, huePreserve);
        }
        d = pc;
    }
    return df_mul(df_dwg_to_display(disp), d);
}
// display linear, gamut mapped (not yet clipped)
__DEVICE__ float3 df_output_linear(float3 lin, int disp, int curve, float contrast, float midPct, float toe,
                                   float whiteStops, float sat, float huePreserve, float gamutAmt) {
    return df_gamut_compress(df_output_tonemap(lin, disp, curve, contrast, midPct, toe, whiteStops, sat, huePreserve), gamutAmt);
}
// Output transform, part 2: clip + display encoding (gamma / sRGB curve)
__DEVICE__ float3 df_output_encode(float3 o, int disp) {
    o = df_clamp3(o, 0.0f, 1.0f);
    return make_float3(df_display_encode(o.x, disp), df_display_encode(o.y, disp), df_display_encode(o.z, disp));
}
// Output transform: scene linear DWG -> display code values
__DEVICE__ float3 df_output(float3 lin, int disp, int curve, float contrast, float midPct, float toe,
                            float whiteStops, float sat, float huePreserve, float gamutAmt) {
    return df_output_encode(df_output_linear(lin, disp, curve, contrast, midPct, toe, whiteStops, sat, huePreserve, gamutAmt), disp);
}

// Rec.709 video -> scene linear DWG: exact inverse of the neutral df_output()
// (fixed-point refinement of the per-channel approximation)
__DEVICE__ float3 df_rec709_to_lin_dwg(float3 v) {
    float3 a = df_rec709_to_lin_dwg_approx(v);
    float3 x = a;
    for (int i = 0; i < 4; i++) {
        float3 y = df_output(x, DF_DISP_REC709_G24, DF_CURVE_FILMIC, 1.0f, 42.0f, DF_TONE_TOE, DF_TONE_WHITE, 1.0f, 0.25f, 1.0f);
        x = x + (a - df_rec709_to_lin_dwg_approx(y));
    }
    return x;
}

// Camera code values -> scene linear DWG
__DEVICE__ float3 df_camera_to_lin_dwg(float3 rgb, int cam) {
    if (cam == DF_CAM_REC709) return df_rec709_to_lin_dwg(rgb);
    int cv = df_cam_curve(cam);
    float3 lin = make_float3(df_curve_decode(rgb.x, cv), df_curve_decode(rgb.y, cv), df_curve_decode(rgb.z, cv));
    return df_mul(df_gamut_to_dwg(df_cam_gamut(cam)), lin);
}

// ---------------------------------------------------------------------------
//  Film stock library  (All-in-One: negative -> process -> print)
//
//  Characters are approximations of how each film is generally described and
//  looks in use (colour bias, contrast, saturation, grain, halation), built for
//  grading - they are not measured from manufacturer data, and DaviFilm is not
//  affiliated with any film maker.  Ids 0..9 are the original DaviFilm stocks.
// ---------------------------------------------------------------------------
#define DF_NEG_COUNT 74

__DEVICE__ DFMat3 df_xt(float k) {   // dye crosstalk: k > 0 softer colour, k < 0 more separation
    return df_m3(1.0f - 2.0f * k, k, k, k, 1.0f - 2.0f * k, k, k, k, 1.0f - 2.0f * k);
}
__DEVICE__ DFStock df_mkc(float3 slope, float3 off, float toe, float sh, float xt, float sat, float subtr,
                          float3 shT, float3 hiT, float grain, float um, float hal, float rev) {
    DFStock s = df_stock(DF_STOCK_NEUTRAL);
    s.slope = slope; s.offset = off; s.toe = df_f3(toe); s.shoulder = df_f3(sh); s.xtalk = df_xt(xt);
    s.sat = sat; s.subtr = subtr; s.shTint = shT; s.hiTint = hiT;
    s.grain = grain; s.grainUm = um; s.halation = hal; s.reversal = rev;
    return s;
}
__DEVICE__ DFStock df_mkbw(float slope, float toe, float sh, float grain, float um, float hal) {
    DFStock s = df_stock(DF_STOCK_BW400);
    s.slope = df_f3(slope); s.toe = df_f3(toe); s.shoulder = df_f3(sh);
    s.grain = grain; s.grainUm = um; s.halation = hal;
    return s;
}

__DEVICE__ DFStock df_neg_stock(int id) {
    if (id < DF_STOCK_COUNT) {          // DaviFilm originals keep their old character
        DFStock s = df_stock(id);
        if (id == DF_STOCK_S100) { s.grain = 0.45f; s.grainUm = 5.0f; s.reversal = 1.0f; }
        if (id == DF_STOCK_N800) { s.grain = 1.2f; s.grainUm = 9.5f; }
        if (id == DF_STOCK_BW400) { s.grain = 1.15f; s.grainUm = 9.0f; s.halation = 0.8f; }
        return s;
    }
    // ---- Kodak motion picture -------------------------------------------------
    if (id == 10) return df_mkc(make_float3(1.00f, 1.00f, 0.98f), make_float3(0.02f, 0.0f, -0.02f), 0.30f, 0.35f, 0.03f, 1.06f, 0.20f,
                                make_float3(-0.02f, 0.0f, 0.03f), make_float3(0.04f, 0.02f, -0.03f), 0.45f, 5.0f, 1.0f, 0.0f);   // Vision3 50D 5203
    if (id == 11) return df_mkc(make_float3(1.00f, 0.99f, 0.96f), make_float3(0.03f, 0.0f, -0.04f), 0.35f, 0.45f, 0.04f, 1.02f, 0.22f,
                                make_float3(-0.04f, 0.0f, 0.05f), make_float3(0.06f, 0.03f, -0.05f), 0.70f, 6.5f, 1.0f, 0.0f);   // Vision3 250D 5207
    if (id == 12) return df_mkc(make_float3(0.99f, 1.00f, 1.01f), make_float3(-0.01f, 0.0f, 0.02f), 0.38f, 0.45f, 0.04f, 1.00f, 0.22f,
                                make_float3(-0.07f, 0.01f, 0.07f), make_float3(0.05f, 0.03f, -0.04f), 0.65f, 6.0f, 1.0f, 0.0f);  // Vision3 200T 5213
    if (id == 13) return df_mkc(make_float3(0.97f, 1.00f, 1.03f), make_float3(-0.04f, 0.0f, 0.05f), 0.48f, 0.60f, 0.05f, 0.95f, 0.28f,
                                make_float3(-0.13f, 0.03f, 0.11f), make_float3(0.11f, 0.04f, -0.07f), 1.00f, 8.0f, 1.0f, 0.0f);  // Vision3 500T 5219
    if (id == 14) return df_mkc(make_float3(1.18f, 1.18f, 1.20f), make_float3(-0.02f, 0.0f, 0.04f), 0.22f, 0.30f, -0.05f, 1.22f, 0.40f,
                                make_float3(-0.04f, 0.0f, 0.07f), make_float3(0.0f, 0.01f, 0.0f), 0.50f, 5.5f, 0.7f, 1.0f);      // Ektachrome 100D (reversal)
    if (id == 15) return df_mkbw(1.15f, 0.35f, 0.45f, 1.30f, 9.0f, 0.8f);                                                   // Double-X 5222
    // ---- Kodak stills ----------------------------------------------------------
    if (id == 16) return df_mkc(make_float3(0.92f, 0.92f, 0.90f), make_float3(0.04f, 0.02f, -0.02f), 0.55f, 0.75f, 0.06f, 0.92f, 0.12f,
                                make_float3(0.0f, 0.01f, 0.02f), make_float3(0.05f, 0.03f, -0.02f), 0.55f, 5.5f, 1.0f, 0.0f);    // Portra 160
    if (id == 17) return df_mkc(make_float3(0.91f, 0.90f, 0.87f), make_float3(0.07f, 0.03f, -0.04f), 0.58f, 0.85f, 0.06f, 0.96f, 0.12f,
                                make_float3(0.02f, 0.02f, 0.01f), make_float3(0.08f, 0.04f, -0.04f), 0.75f, 7.0f, 1.0f, 0.0f);    // Portra 400
    if (id == 18) return df_mkc(make_float3(0.95f, 0.94f, 0.92f), make_float3(0.06f, 0.02f, -0.04f), 0.55f, 0.70f, 0.06f, 0.98f, 0.18f,
                                make_float3(0.0f, 0.02f, 0.02f), make_float3(0.08f, 0.04f, -0.04f), 0.95f, 8.5f, 1.0f, 0.0f);    // Portra 800
    if (id == 19) return df_mkc(make_float3(1.08f, 1.08f, 1.10f), make_float3(0.02f, 0.0f, -0.01f), 0.30f, 0.40f, -0.04f, 1.28f, 0.35f,
                                make_float3(-0.02f, 0.0f, 0.04f), make_float3(0.02f, 0.01f, -0.02f), 0.40f, 4.5f, 1.0f, 0.0f);   // Ektar 100
    if (id == 20) return df_mkc(make_float3(1.03f, 1.00f, 0.93f), make_float3(0.08f, 0.04f, -0.10f), 0.40f, 0.55f, 0.04f, 1.12f, 0.30f,
                                make_float3(0.02f, 0.01f, -0.02f), make_float3(0.10f, 0.06f, -0.10f), 0.85f, 7.5f, 1.0f, 0.0f);   // Gold 200
    if (id == 21) return df_mkc(make_float3(1.05f, 1.03f, 0.97f), make_float3(0.07f, 0.03f, -0.06f), 0.38f, 0.50f, 0.03f, 1.15f, 0.30f,
                                make_float3(0.0f, 0.02f, 0.0f), make_float3(0.08f, 0.05f, -0.07f), 0.95f, 8.0f, 1.0f, 0.0f);     // UltraMax 400
    if (id == 22) return df_mkc(make_float3(1.00f, 0.98f, 0.94f), make_float3(0.07f, 0.03f, -0.06f), 0.45f, 0.60f, 0.06f, 1.05f, 0.25f,
                                make_float3(0.02f, 0.02f, -0.01f), make_float3(0.08f, 0.05f, -0.06f), 0.90f, 8.0f, 1.0f, 0.0f);   // ColorPlus 200
    if (id == 23) return df_mkc(make_float3(1.16f, 1.16f, 1.18f), make_float3(-0.02f, 0.0f, 0.05f), 0.22f, 0.32f, -0.05f, 1.20f, 0.40f,
                                make_float3(-0.03f, 0.0f, 0.06f), make_float3(-0.01f, 0.0f, 0.02f), 0.40f, 5.0f, 0.7f, 1.0f);    // Ektachrome E100
    if (id == 24) return df_mkbw(1.12f, 0.32f, 0.45f, 1.25f, 10.0f, 0.8f);                                                  // Tri-X 400
    if (id == 25) return df_mkbw(1.05f, 0.40f, 0.50f, 0.80f, 7.0f, 0.8f);                                                   // T-Max 400
    // ---- Fujifilm ----------------------------------------------------------------
    if (id == 26) return df_mkc(make_float3(0.92f, 0.93f, 0.94f), make_float3(-0.02f, 0.02f, 0.02f), 0.60f, 0.70f, 0.08f, 0.82f, 0.15f,
                                make_float3(-0.08f, 0.05f, 0.05f), make_float3(0.04f, 0.03f, -0.02f), 0.95f, 8.0f, 1.0f, 0.0f);  // Eterna 500T
    if (id == 27) return df_mkc(make_float3(1.00f, 1.00f, 1.00f), make_float3(-0.01f, 0.01f, 0.02f), 0.45f, 0.60f, 0.04f, 1.05f, 0.25f,
                                make_float3(-0.07f, 0.04f, 0.05f), make_float3(0.06f, 0.03f, -0.03f), 0.95f, 8.0f, 1.0f, 0.0f);  // Eterna Vivid 500
    if (id == 28) return df_mkc(make_float3(0.97f, 0.97f, 0.97f), make_float3(0.0f, 0.02f, 0.0f), 0.48f, 0.60f, 0.05f, 0.97f, 0.20f,
                                make_float3(-0.04f, 0.04f, 0.02f), make_float3(0.04f, 0.03f, -0.02f), 0.85f, 7.5f, 1.0f, 0.0f);  // Reala 500D
    if (id == 29) return df_mkc(make_float3(0.88f, 0.90f, 0.90f), make_float3(-0.01f, 0.03f, 0.02f), 0.65f, 0.85f, 0.07f, 0.88f, 0.12f,
                                make_float3(-0.04f, 0.05f, 0.04f), make_float3(0.02f, 0.03f, 0.0f), 0.80f, 7.0f, 1.0f, 0.0f);    // Pro 400H
    if (id == 30) return df_mkc(make_float3(1.00f, 1.02f, 1.00f), make_float3(0.0f, 0.04f, 0.0f), 0.42f, 0.55f, 0.04f, 1.08f, 0.25f,
                                make_float3(-0.05f, 0.06f, 0.02f), make_float3(0.04f, 0.03f, -0.03f), 0.95f, 8.0f, 1.0f, 0.0f);  // Superia X-TRA 400
    if (id == 31) return df_mkc(make_float3(1.00f, 1.00f, 1.00f), make_float3(-0.01f, 0.03f, 0.02f), 0.42f, 0.55f, 0.05f, 1.02f, 0.22f,
                                make_float3(-0.04f, 0.04f, 0.03f), make_float3(0.03f, 0.03f, -0.02f), 0.90f, 7.5f, 1.0f, 0.0f);  // Fujicolor C200
    if (id == 32) return df_mkc(make_float3(1.25f, 1.25f, 1.28f), make_float3(0.0f, -0.02f, 0.03f), 0.20f, 0.28f, -0.08f, 1.45f, 0.50f,
                                make_float3(0.02f, -0.04f, 0.07f), make_float3(0.0f, 0.0f, 0.01f), 0.30f, 4.0f, 0.7f, 1.0f);     // Velvia 50
    if (id == 33) return df_mkc(make_float3(1.15f, 1.15f, 1.16f), make_float3(0.0f, 0.0f, 0.01f), 0.24f, 0.32f, -0.05f, 1.18f, 0.38f,
                                make_float3(-0.02f, 0.0f, 0.04f), make_float3(0.0f, 0.0f, 0.0f), 0.35f, 4.5f, 0.7f, 1.0f);       // Provia 100F
    if (id == 34) return df_mkbw(1.06f, 0.38f, 0.42f, 0.40f, 5.0f, 0.7f);                                                   // Acros 100 II
    // ---- CineStill (motion picture film without the anti-halation layer) ----------
    if (id == 35) return df_mkc(make_float3(1.04f, 1.06f, 1.10f), make_float3(-0.08f, 0.02f, 0.10f), 0.40f, 0.55f, 0.03f, 1.02f, 0.30f,
                                make_float3(-0.16f, 0.06f, 0.14f), make_float3(0.14f, 0.05f, -0.06f), 1.05f, 8.5f, 3.0f, 0.0f);  // CineStill 800T
    if (id == 36) return df_mkc(make_float3(1.06f, 1.05f, 1.02f), make_float3(0.05f, 0.01f, -0.04f), 0.26f, 0.34f, 0.02f, 1.12f, 0.26f,
                                make_float3(-0.03f, 0.01f, 0.04f), make_float3(0.07f, 0.03f, -0.04f), 0.45f, 5.0f, 2.0f, 0.0f);   // CineStill 50D
    if (id == 37) return df_mkc(make_float3(1.00f, 0.99f, 0.96f), make_float3(0.05f, 0.01f, -0.04f), 0.40f, 0.50f, 0.04f, 1.06f, 0.24f,
                                make_float3(-0.03f, 0.01f, 0.04f), make_float3(0.08f, 0.04f, -0.05f), 0.80f, 7.0f, 2.3f, 0.0f);  // CineStill 400D
    // ---- Lomography ----------------------------------------------------------------
    if (id == 38) return df_mkc(make_float3(1.04f, 1.02f, 1.00f), make_float3(0.06f, 0.02f, -0.04f), 0.38f, 0.50f, 0.02f, 1.15f, 0.30f,
                                make_float3(0.0f, 0.02f, 0.02f), make_float3(0.07f, 0.04f, -0.05f), 0.70f, 6.5f, 1.0f, 0.0f);    // Color Negative 100
    if (id == 39) return df_mkc(make_float3(1.05f, 1.03f, 1.00f), make_float3(0.08f, 0.02f, -0.04f), 0.38f, 0.50f, 0.02f, 1.18f, 0.30f,
                                make_float3(-0.02f, 0.03f, 0.03f), make_float3(0.09f, 0.04f, -0.05f), 1.05f, 8.5f, 1.0f, 0.0f);  // Color Negative 400
    if (id == 40) return df_mkc(make_float3(1.02f, 1.00f, 0.98f), make_float3(0.07f, 0.03f, -0.03f), 0.45f, 0.55f, 0.03f, 1.12f, 0.28f,
                                make_float3(-0.04f, 0.05f, 0.03f), make_float3(0.09f, 0.05f, -0.05f), 1.30f, 10.0f, 1.1f, 0.0f); // Color Negative 800
    if (id == 41) {                     // LomoChrome Purple: greens turn purple, blues turn green-teal
        DFStock s = df_mkc(make_float3(1.05f, 1.05f, 1.05f), make_float3(0.02f, 0.0f, 0.02f), 0.35f, 0.50f, 0.0f, 1.15f, 0.25f,
                           make_float3(0.02f, -0.02f, 0.04f), make_float3(0.04f, 0.0f, 0.02f), 0.95f, 8.0f, 1.0f, 0.0f);
        s.xtalk = df_m3(0.45f, 0.55f, 0.0f, 0.15f, 0.10f, 0.75f, 0.05f, 0.55f, 0.40f);
        return s;
    }
    if (id == 42) return df_mkc(make_float3(1.12f, 1.12f, 1.12f), make_float3(0.02f, 0.02f, -0.02f), 0.30f, 0.45f, 0.10f, 0.45f, 0.10f,
                                make_float3(-0.02f, 0.02f, 0.0f), make_float3(0.05f, 0.05f, -0.02f), 0.95f, 8.0f, 1.0f, 0.0f);   // LomoChrome Metropolis
    if (id == 43) {                     // LomoChrome Turquoise: warm tones turn turquoise, blue skies turn golden
        DFStock s = df_mkc(make_float3(1.05f, 1.05f, 1.05f), make_float3(0.0f, 0.02f, 0.02f), 0.35f, 0.50f, 0.0f, 1.10f, 0.25f,
                           make_float3(-0.02f, 0.02f, 0.03f), make_float3(0.04f, 0.03f, -0.02f), 0.95f, 8.0f, 1.0f, 0.0f);
        s.xtalk = df_m3(0.15f, 0.15f, 0.70f, 0.20f, 0.60f, 0.20f, 0.70f, 0.15f, 0.15f);
        return s;
    }
    if (id == 44) return df_mkbw(0.98f, 0.50f, 0.55f, 1.10f, 9.0f, 0.8f);                                                   // Berlin Kino 400
    if (id == 45) return df_mkbw(1.06f, 0.40f, 0.50f, 1.20f, 9.5f, 0.8f);                                                   // Lady Grey 400
    // ---- Ilford / Harman ------------------------------------------------------------
    if (id == 46) return df_mkbw(1.02f, 0.40f, 0.50f, 1.20f, 10.0f, 0.8f);                                                  // HP5 Plus 400
    if (id == 47) return df_mkbw(1.06f, 0.35f, 0.45f, 0.60f, 6.0f, 0.8f);                                                   // FP4 Plus 125
    if (id == 48) return df_mkbw(0.95f, 0.55f, 0.55f, 1.90f, 14.0f, 0.8f);                                                  // Delta 3200
    if (id == 49) return df_mkbw(1.20f, 0.28f, 0.38f, 0.35f, 4.0f, 0.7f);                                                   // Pan F Plus 50
    if (id == 50) return df_mkbw(0.96f, 0.50f, 0.60f, 0.70f, 6.5f, 0.8f);                                                   // XP2 Super 400
    if (id == 51) return df_mkc(make_float3(1.18f, 1.12f, 1.06f), make_float3(0.08f, 0.0f, -0.06f), 0.25f, 0.35f, -0.02f, 1.15f, 0.35f,
                                make_float3(-0.06f, 0.0f, 0.06f), make_float3(0.12f, 0.04f, -0.08f), 1.35f, 11.0f, 2.6f, 0.0f);  // Harman Phoenix 200
    // ---- v1.4 additions ----------------------------------------------------------------
    if (id == 52) return df_mkc(make_float3(1.20f, 1.17f, 1.15f), make_float3(0.04f, 0.0f, -0.02f), 0.22f, 0.30f, -0.06f, 1.30f, 0.45f,
                                make_float3(0.03f, 0.0f, -0.02f), make_float3(0.02f, 0.01f, -0.01f), 0.35f, 4.0f, 0.7f, 1.0f);   // Kodachrome 64
    if (id == 53) return df_mkc(make_float3(1.03f, 1.01f, 0.96f), make_float3(0.06f, 0.03f, -0.05f), 0.38f, 0.50f, 0.02f, 1.15f, 0.28f,
                                make_float3(0.01f, 0.01f, -0.01f), make_float3(0.08f, 0.05f, -0.06f), 0.50f, 5.5f, 1.0f, 0.0f);   // Pro Image 100
    if (id == 54) {                     // Aerochrome-style infrared: foliage turns red / magenta
        DFStock s = df_mkc(make_float3(1.08f, 1.08f, 1.08f), make_float3(0.02f, 0.0f, 0.0f), 0.32f, 0.45f, 0.0f, 1.25f, 0.30f,
                           make_float3(0.0f, 0.0f, 0.03f), make_float3(0.02f, 0.02f, 0.0f), 0.80f, 7.5f, 1.2f, 0.0f);
        s.xtalk = df_m3(0.30f, 0.70f, 0.0f, 0.80f, 0.10f, 0.10f, 0.0f, 0.35f, 0.65f);
        return s;
    }
    if (id == 55) return df_mkc(make_float3(1.22f, 1.22f, 1.24f), make_float3(0.0f, -0.01f, 0.02f), 0.22f, 0.30f, -0.07f, 1.38f, 0.48f,
                                make_float3(0.01f, -0.03f, 0.06f), make_float3(0.0f, 0.0f, 0.0f), 0.32f, 4.2f, 0.7f, 1.0f);      // Velvia 100
    if (id == 56) return df_mkc(make_float3(0.93f, 0.95f, 0.95f), make_float3(-0.01f, 0.03f, 0.02f), 0.55f, 0.65f, 0.07f, 0.90f, 0.15f,
                                make_float3(-0.04f, 0.05f, 0.04f), make_float3(0.02f, 0.03f, -0.01f), 1.50f, 11.5f, 1.0f, 0.0f); // Natura 1600
    if (id == 57) return df_mkc(make_float3(1.00f, 1.02f, 1.00f), make_float3(0.0f, 0.04f, 0.01f), 0.42f, 0.55f, 0.04f, 1.06f, 0.24f,
                                make_float3(-0.05f, 0.05f, 0.03f), make_float3(0.03f, 0.03f, -0.02f), 0.75f, 7.0f, 1.0f, 0.0f);  // Superia 200
    if (id == 58) return df_mkc(make_float3(1.05f, 1.02f, 1.00f), make_float3(0.03f, 0.0f, 0.0f), 0.40f, 0.52f, -0.01f, 1.20f, 0.30f,
                                make_float3(-0.03f, 0.01f, 0.05f), make_float3(0.04f, 0.02f, -0.02f), 0.80f, 7.5f, 1.0f, 0.0f);  // Agfa Vista 200
    if (id == 59) return df_mkc(make_float3(1.15f, 1.16f, 1.14f), make_float3(0.0f, 0.01f, 0.03f), 0.24f, 0.32f, -0.04f, 1.18f, 0.38f,
                                make_float3(-0.02f, 0.01f, 0.05f), make_float3(0.0f, 0.0f, 0.01f), 0.38f, 4.8f, 0.7f, 1.0f);    // Agfa Precisa CT 100
    if (id == 60) return df_mkbw(1.10f, 0.34f, 0.44f, 0.50f, 5.5f, 0.8f);                                                   // Agfa APX 100
    if (id == 61) return df_mkc(make_float3(0.95f, 1.00f, 1.10f), make_float3(0.35f, -0.05f, -0.60f), 0.40f, 0.50f, 0.15f, 1.10f, 0.30f,
                                make_float3(0.15f, -0.05f, -0.15f), make_float3(0.12f, 0.10f, -0.20f), 0.90f, 8.0f, 1.0f, 0.0f); // Redscale XR 50-200
    if (id == 62) return df_mkc(make_float3(0.92f, 0.90f, 0.86f), make_float3(0.05f, 0.04f, -0.06f), 0.55f, 0.70f, 0.08f, 0.88f, 0.15f,
                                make_float3(0.02f, 0.03f, -0.01f), make_float3(0.06f, 0.05f, -0.06f), 1.00f, 8.5f, 1.0f, 0.0f);  // LomoChrome Color '92
    if (id == 63) return df_mkc(make_float3(1.20f, 1.18f, 1.00f), make_float3(0.02f, 0.06f, -0.12f), 0.20f, 0.35f, -0.06f, 1.35f, 0.40f,
                                make_float3(-0.06f, 0.04f, 0.12f), make_float3(0.06f, 0.08f, -0.10f), 0.75f, 7.5f, 1.0f, 0.0f);  // X-Pro Slide 200 (cross)
    if (id == 64) return df_mkbw(1.02f, 0.40f, 0.50f, 0.60f, 6.0f, 0.8f);                                                   // Earl Grey 100
    if (id == 65) return df_mkbw(1.12f, 0.32f, 0.42f, 0.50f, 5.5f, 0.8f);                                                   // Potsdam Kino 100
    if (id == 66) return df_mkbw(1.45f, 0.20f, 0.30f, 0.45f, 5.0f, 0.8f);                                                   // Fantome Kino 8
    if (id == 67) return df_mkbw(1.18f, 0.30f, 0.40f, 0.40f, 4.5f, 0.8f);                                                   // Rollei Retro 80S
    if (id == 68) return df_mkbw(1.15f, 0.30f, 0.40f, 0.90f, 8.5f, 1.2f);                                                   // Rollei Infrared 400
    if (id == 69) return df_mkbw(1.05f, 0.40f, 0.48f, 0.55f, 6.0f, 0.8f);                                                   // Fomapan 100
    if (id == 70) return df_mkbw(1.00f, 0.45f, 0.52f, 1.25f, 10.0f, 0.8f);                                                  // Fomapan 400
    if (id == 71) return df_mkbw(1.02f, 0.42f, 0.50f, 1.15f, 9.5f, 0.8f);                                                   // Kentmere Pan 400
    if (id == 72) return df_mkbw(1.10f, 0.32f, 0.42f, 0.45f, 5.0f, 0.8f);                                                   // Ilford Ortho Plus 80
    if (id == 73) return df_mkbw(1.12f, 0.36f, 0.46f, 1.30f, 9.0f, 1.6f);                                                   // CineStill BwXX
    return df_stock(DF_STOCK_NEUTRAL);
}

// ---------------------------------------------------------------------------
//  Grain + halation character of each stock (used with either colour science)
//    rough   0 = fine, smooth T-grain ... 1 = coarse, clumpy cubic grain
//    chroma  colour-grain multiplier (dye clouds; 0 for B&W)
//    hue     halation hue offset (deg): - = deeper red (no anti-halation layer), + = more orange
//    rad     halation spread multiplier
//    core    share of the bright, tight halation core (warmer) vs the soft red tail
// ---------------------------------------------------------------------------
typedef struct { float rough, chroma, hue, rad, core; } DFStockFx;
__DEVICE__ DFStockFx df_mkfx(float rough, float chroma, float hue, float rad, float core) {
    DFStockFx x; x.rough = rough; x.chroma = chroma; x.hue = hue; x.rad = rad; x.core = core; return x;
}
__DEVICE__ DFStockFx df_stock_fx(int id) {
    // B&W: T-grain (T-Max, Delta, Acros, Pan F, XP2, Ortho, Retro) is smooth; cubic grain clumps
    if (id == 9 || id == 15 || id == 73) return df_mkfx(0.65f, 0.0f, 0.0f, id == 73 ? 1.35f : 1.0f, id == 73 ? 0.55f : 0.3f);
    if (id == 24 || id == 46 || id == 68 || id == 71) return df_mkfx(0.72f, 0.0f, 0.0f, 1.0f, 0.3f);
    if (id == 25 || id == 34 || id == 49 || id == 50 || id == 67 || id == 72) return df_mkfx(0.18f, 0.0f, 0.0f, 0.9f, 0.25f);
    if (id == 48) return df_mkfx(0.78f, 0.0f, 0.0f, 1.0f, 0.3f);                       // Delta 3200
    if (id == 70) return df_mkfx(0.82f, 0.0f, 0.0f, 1.0f, 0.3f);                       // Fomapan 400
    if (id == 44 || id == 45 || id == 64 || id == 65 || id == 66 || id == 60 || id == 69)
        return df_mkfx(id == 66 ? 0.35f : 0.5f, 0.0f, 0.0f, 1.0f, 0.3f);
    // slides: fine, low colour grain, tight halation
    if (id == 5 || id == 14 || id == 23 || id == 32 || id == 33 || id == 52 || id == 55 || id == 59)
        return df_mkfx(0.28f, 0.6f, 10.0f, 0.8f, 0.25f);
    // Kodak Vision3: very fine; 500T a little coarser
    if (id == 10) return df_mkfx(0.20f, 0.8f, 0.0f, 1.0f, 0.30f);
    if (id == 11 || id == 12 || id == 1) return df_mkfx(0.30f, 0.9f, 0.0f, 1.0f, 0.32f);
    if (id == 13 || id == 2) return df_mkfx(0.45f, 1.0f, -2.0f, 1.05f, 0.35f);
    // CineStill: no anti-halation layer -> deep red, wide glow with a hot core
    if (id == 35 || id == 36 || id == 37) return df_mkfx(0.50f, 1.05f, -10.0f, 1.35f, 0.55f);
    if (id == 51) return df_mkfx(0.75f, 1.5f, -6.0f, 1.25f, 0.50f);                    // Harman Phoenix
    // Kodak stills
    if (id >= 16 && id <= 18) return df_mkfx(0.35f, 0.8f, 6.0f, 1.0f, 0.30f);          // Portra
    if (id == 19) return df_mkfx(0.25f, 0.7f, 4.0f, 1.0f, 0.30f);                      // Ektar
    if ((id >= 20 && id <= 22) || id == 53 || id == 4) return df_mkfx(0.55f, 1.1f, 8.0f, 1.0f, 0.35f);
    // Fujifilm negatives (Natura 1600 grainier)
    if (id == 56) return df_mkfx(0.70f, 1.2f, 2.0f, 1.0f, 0.35f);
    if ((id >= 26 && id <= 31) || id == 57 || id == 6) return df_mkfx(0.40f, 0.9f, 2.0f, 1.0f, 0.32f);
    // Lomography / experimental: clumpy, colourful grain
    if ((id >= 38 && id <= 43) || (id >= 61 && id <= 63) || id == 54 || id == 58) return df_mkfx(0.65f, 1.35f, 4.0f, 1.05f, 0.38f);
    return df_mkfx(0.45f, 1.0f, 0.0f, 1.0f, 0.35f);
}

// ---------------------------------------------------------------------------
//  Development (lab process)
// ---------------------------------------------------------------------------
#define DF_PROC_NORMAL   0
#define DF_PROC_PUSH1    1
#define DF_PROC_PUSH2    2
#define DF_PROC_PUSH3    3
#define DF_PROC_PULL1    4
#define DF_PROC_PULL2    5
#define DF_PROC_BLEACH   6      // bleach bypass / skip bleach: all silver kept
#define DF_PROC_ENR      7      // partial silver retention (ENR / CCE style)
#define DF_PROC_CROSS    8      // cross processing (slide in C-41 / negative in E-6)
#define DF_PROC_FLASH    9      // flashed negative (pre-exposure lifts the shadows)

__DEVICE__ float df_process_stops(int proc) {
    if (proc == DF_PROC_PUSH1) return 1.0f;
    if (proc == DF_PROC_PUSH2) return 2.0f;
    if (proc == DF_PROC_PUSH3) return 3.0f;
    if (proc == DF_PROC_PULL1) return -1.0f;
    if (proc == DF_PROC_PULL2) return -2.0f;
    return 0.0f;
}
// changes the stock character (contrast, toe, saturation, grain) - amt 0..1
__DEVICE__ DFStock df_process_stock(DFStock s, int proc, float amt) {
    float n = df_process_stops(proc) * amt;
    if (n > 0.0f) {                                   // push: more contrast, denser blacks, more grain
        s.slope = s.slope * (1.0f + 0.10f * n);
        s.toe = s.toe * (1.0f + 0.22f * n);
        s.sat = s.sat * (1.0f + 0.04f * n);
        s.grain = s.grain * (1.0f + 0.30f * n);
        s.grainUm = s.grainUm * (1.0f + 0.12f * n);
    } else if (n < 0.0f) {                            // pull: flatter, finer grain
        float m = -n;
        s.slope = s.slope * (1.0f - 0.09f * m);
        s.toe = s.toe * (1.0f - 0.15f * m);
        s.shoulder = s.shoulder * (1.0f + 0.15f * m);
        s.sat = s.sat * (1.0f - 0.05f * m);
        s.grain = s.grain * (1.0f - 0.15f * m);
    }
    if (proc == DF_PROC_BLEACH || proc == DF_PROC_ENR) {
        float k = (proc == DF_PROC_BLEACH ? 1.0f : 0.45f) * amt;
        s.slope = s.slope * (1.0f + 0.18f * k);
        s.toe = s.toe * (1.0f - 0.30f * k);
        s.grain = s.grain * (1.0f + 0.15f * k);
    }
    if (proc == DF_PROC_CROSS && s.mono < 0.5f) {
        s.slope = s.slope * df_lerp3(df_f3(1.0f), make_float3(1.12f, 1.06f, 0.84f), amt);
        s.offset = s.offset + make_float3(0.0f, 0.06f, -0.08f) * amt;
        s.toe = df_lerp3(s.toe, make_float3(0.25f, 0.30f, 0.45f), amt);
        s.sat = s.sat * (1.0f + 0.20f * amt);
        s.subtr = s.subtr + 0.10f * amt;
        s.shTint = s.shTint + make_float3(-0.10f, 0.05f, 0.14f) * amt;
        s.hiTint = s.hiTint + make_float3(0.06f, 0.10f, -0.14f) * amt;
        s.grain = s.grain * (1.0f + 0.15f * amt);
    }
    return s;
}

// negative: stock + process.  Input / output scene linear DWG.  forceMono = black & white result
__DEVICE__ float3 df_negative(float3 lin, int negId, int proc, float procAmt, float strength, float contrast,
                              float satMul, float warmth, int forceMono) {
    DFStock s = df_process_stock(df_neg_stock(negId), proc, procAmt);
    if (forceMono != 0) s.mono = 1.0f;
    if (proc == DF_PROC_FLASH) lin = lin + df_f3(DF_MID_GREY * 0.044f * procAmt);   // ~4.5 stops under grey
    float3 f = df_film_apply(lin, s, strength, contrast, satMul, warmth);
    if (proc == DF_PROC_BLEACH || proc == DF_PROC_ENR) {
        float k = (proc == DF_PROC_BLEACH ? 1.0f : 0.45f) * procAmt;
        f = df_saturation(f, 1.0f - 0.55f * k);         // retained silver = neutral density over the dyes
    }
    if (s.mono > 0.5f) f = df_f3(df_luma_dwg(f));
    return f;
}

// ---------------------------------------------------------------------------
//  Print stocks  (negative -> positive -> display)
// ---------------------------------------------------------------------------
typedef struct {
    float3 c;          // per channel contrast of the print curve
    float  toe;        // black toe (flare / Dmax)
    float  white;      // stops above grey that reach print white
    float  sat;        // print saturation
    float3 shT;        // shadow colour (stops)
    float3 hiT;        // highlight colour (stops)
    float  mono;       // black & white print
    float  mid;        // display % for 18% grey
} DFPrint;

#define DF_PRINT_NONE   0
#define DF_PRINT_COUNT  12

__DEVICE__ DFPrint df_mkprint(float3 c, float toe, float white, float sat, float3 shT, float3 hiT, float mono, float mid) {
    DFPrint p;
    p.c = c; p.toe = toe; p.white = white; p.sat = sat; p.shT = shT; p.hiT = hiT; p.mono = mono; p.mid = mid;
    return p;
}
__DEVICE__ DFPrint df_print_stock(int id) {
    float3 z = df_f3(0.0f);
    if (id == 1) return df_mkprint(make_float3(1.48f, 1.45f, 1.50f), 0.012f, 6.0f, 1.06f,      // Kodak Vision 2383
                                   make_float3(-0.10f, 0.0f, 0.06f), make_float3(0.06f, 0.03f, -0.05f), 0.0f, 40.0f);
    if (id == 2) return df_mkprint(make_float3(1.55f, 1.52f, 1.58f), 0.010f, 6.2f, 1.12f,      // Kodak Vision Premier 2393
                                   make_float3(-0.08f, 0.0f, 0.05f), make_float3(0.05f, 0.03f, -0.04f), 0.0f, 40.0f);
    if (id == 3) return df_mkprint(make_float3(1.38f, 1.36f, 1.36f), 0.014f, 6.4f, 0.96f,      // Fujifilm Eterna-CP 3513DI
                                   make_float3(-0.06f, 0.04f, 0.03f), make_float3(0.0f, 0.02f, 0.0f), 0.0f, 41.0f);
    if (id == 4) return df_mkprint(make_float3(1.50f, 1.48f, 1.48f), 0.011f, 6.2f, 1.02f,      // Fujifilm 3521XD
                                   make_float3(-0.07f, 0.03f, 0.04f), make_float3(0.02f, 0.02f, -0.01f), 0.0f, 40.0f);
    if (id == 5) return df_mkprint(df_f3(1.50f), 0.010f, 6.2f, 0.0f, z, z, 1.0f, 40.0f);       // Kodak 2302 B&W print
    if (id == 6) return df_mkprint(make_float3(1.36f, 1.36f, 1.34f), 0.013f, 6.4f, 1.10f,      // lab scan, Frontier style
                                   make_float3(-0.04f, 0.04f, 0.03f), make_float3(-0.01f, 0.02f, 0.01f), 0.0f, 42.0f);
    if (id == 7) return df_mkprint(make_float3(1.24f, 1.24f, 1.24f), 0.012f, 7.0f, 1.00f,      // lab scan, Noritsu style
                                   make_float3(0.01f, 0.0f, 0.0f), make_float3(0.04f, 0.02f, -0.02f), 0.0f, 43.0f);
    if (id == 8) return df_mkprint(make_float3(1.32f, 1.30f, 1.30f), 0.015f, 6.8f, 1.04f,      // Kodak Endura paper
                                   make_float3(0.0f, 0.01f, 0.02f), make_float3(0.04f, 0.02f, -0.02f), 0.0f, 42.0f);
    if (id == 9) return df_mkprint(make_float3(1.34f, 1.33f, 1.32f), 0.014f, 6.6f, 1.08f,      // Fujifilm Crystal Archive paper
                                   make_float3(-0.03f, 0.03f, 0.03f), make_float3(0.0f, 0.02f, 0.0f), 0.0f, 42.0f);
    if (id == 10) return df_mkprint(df_f3(1.38f), 0.013f, 6.6f, 0.0f, z, z, 1.0f, 42.0f);       // Ilford Multigrade B&W paper
    if (id == 11) return df_mkprint(df_f3(1.20f), 0.009f, 6.8f, 1.00f, z, z, 0.0f, 41.0f);      // slide projection
    return df_mkprint(df_f3(DF_TONE_C), DF_TONE_TOE, DF_TONE_WHITE, 1.0f, z, z, 0.0f, 42.0f);
}

// B&W / print toning
#define DF_TONING_NONE      0
#define DF_TONING_SEPIA     1
#define DF_TONING_SELENIUM  2
#define DF_TONING_GOLD      3
#define DF_TONING_CYANOTYPE 4
__DEVICE__ float3 df_toning(float3 d, int toning, float amt) {
    if (toning == DF_TONING_NONE || amt <= 0.0f) return d;
    float Y = df_luma_dwg(d);
    float3 t = make_float3(1.00f, 0.80f, 0.58f);                         // sepia
    if (toning == DF_TONING_SELENIUM)  t = make_float3(0.92f, 0.80f, 0.86f);
    if (toning == DF_TONING_GOLD)      t = make_float3(0.84f, 0.92f, 1.08f);
    if (toning == DF_TONING_CYANOTYPE) t = make_float3(0.45f, 0.72f, 1.10f);
    t = t / _fmaxf(df_luma_dwg(t), 1.0e-4f);
    float w = amt;
    if (toning == DF_TONING_SELENIUM) w = amt * (1.0f - df_smooth(0.0f, 0.6f, Y));   // selenium tones the shadows
    return df_lerp3(d, t * Y, df_sat01(w));
}

// display tone curve for a black & white picture: the green curve on luminance (neutral)
__DEVICE__ float3 df_output_tonemap_mono(float3 lin, int disp, int curve, float contrast, float midPct, float toe, float whiteStops) {
    float c = DF_TONE_C;
    if (curve == DF_CURVE_SOFT) c = 1.05f;
    if (curve == DF_CURVE_CONTRAST) c = 1.45f;
    if (curve == DF_CURVE_WARM || curve == DF_CURVE_COOL) c = 1.30f;
    float mid = _powf(df_clamp(midPct, 5.0f, 80.0f) / 100.0f, 2.4f);
    float Y = df_luma_dwg(lin);
    float y = (curve == DF_CURVE_CLIP) ? Y * (mid / DF_MID_GREY) : df_tone_apply(Y, c * contrast, mid, toe, whiteStops);
    return df_mul(df_dwg_to_display(disp), df_f3(y));
}

__DEVICE__ float df_print_roll(float x, float k) {
    if (x <= DF_MID_GREY) return x;
    float st = _log2f(x / DF_MID_GREY);
    st = k > 0.0f ? st / (1.0f + k * st) : st * (1.0f - k);
    return DF_MID_GREY * _exp2f(st);
}

// Print: scene linear DWG (the developed negative) -> display linear (display primaries, not gamut mapped)
//   expo       print exposure (stops, + = brighter print)
//   lights     printer lights in points, 12 points = 1 stop (+ = more of that colour)
//   pcon       print contrast multiplier       black  black density (-1 lifted .. +1 deeper)
//   roll       highlight rolloff: + softer / longer highlights, - harder   psat   print saturation
//   flash      print flash (milky blacks)      mono   black & white picture
__DEVICE__ float3 df_print(float3 lin, int disp, int pid, float expo, float3 lights, float pcon, float black, float roll,
                           float psat, float flash, int toning, float toneAmt, int mono) {
    DFPrint P = df_print_stock(pid);
    float e = _exp2f(expo);
    float3 x = make_float3(lin.x * e * _exp2f(lights.x / 12.0f), lin.y * e * _exp2f(lights.y / 12.0f), lin.z * e * _exp2f(lights.z / 12.0f));
    float3 c = P.c * pcon;
    float toe = P.toe * _exp2f(black * 1.5f);
    float white = P.white;
    if (roll != 0.0f) {                     // shoulder: only exposures above mid grey are compressed / expanded
        float k = roll > 0.0f ? 0.07f * roll : 0.06f * roll;
        x = make_float3(df_print_roll(x.x, k), df_print_roll(x.y, k), df_print_roll(x.z, k));
    }
    float mid = _powf(P.mid / 100.0f, 2.4f);
    float3 d;
    if (mono != 0 || P.mono > 0.5f) {
        float Y = df_tone_apply(_fmaxf(df_luma_dwg(x), 0.0f), (c.x + c.y + c.z) / 3.0f, mid, toe, white);
        d = df_f3(Y);
    } else {
        d = make_float3(df_tone_apply(x.x, c.x, mid, toe, white), df_tone_apply(x.y, c.y, mid, toe, white),
                        df_tone_apply(x.z, c.z, mid, toe, white));
        float st = df_stops_from_lin(df_luma_dwg(x));
        float ws = 1.0f - df_smooth(-4.0f, 0.0f, st), wh = df_smooth(0.0f, 4.0f, st);
        d = make_float3(d.x * _exp2f(P.shT.x * ws + P.hiT.x * wh), d.y * _exp2f(P.shT.y * ws + P.hiT.y * wh),
                        d.z * _exp2f(P.shT.z * ws + P.hiT.z * wh));
        d = df_saturation(d, P.sat * psat);
    }
    d = d + (df_f3(1.0f) - d) * (0.006f * flash);
    d = df_toning(d, toning, toneAmt);
    return df_mul(df_dwg_to_display(disp), d);
}

// ---------------------------------------------------------------------------
//  Film format (gauge): grain size and halation spread scale with the frame
// ---------------------------------------------------------------------------
#define DF_FORMAT_S8     0
#define DF_FORMAT_16     1
#define DF_FORMAT_S16    2
#define DF_FORMAT_35     3
#define DF_FORMAT_35FF   4
#define DF_FORMAT_65     5
#define DF_FORMAT_IMAX   6
__DEVICE__ float df_format_width_mm(int f) {
    if (f == DF_FORMAT_S8)   return 5.79f;
    if (f == DF_FORMAT_16)   return 10.26f;
    if (f == DF_FORMAT_S16)  return 12.52f;
    if (f == DF_FORMAT_35FF) return 36.0f;
    if (f == DF_FORMAT_65)   return 52.48f;
    if (f == DF_FORMAT_IMAX) return 70.41f;
    return 24.89f;                                   // Super 35
}
// grain size in pixels for a picture 'widthPx' wide
__DEVICE__ float df_format_grain_px(int f, float grainUm, float widthPx) {
    return df_clamp(grainUm * 0.001f * widthPx / df_format_width_mm(f), 0.5f, 12.0f);
}
// grain strength relative to 35mm (smaller film = more enlargement = more grain)
__DEVICE__ float df_format_grain_gain(int f) { return _powf(24.89f / df_format_width_mm(f), 0.8f); }
// halation spread relative to 35mm
__DEVICE__ float df_format_halation_scale(int f) { return _powf(24.89f / df_format_width_mm(f), 0.6f); }

// ---------------------------------------------------------------------------
//  Inspector: false colour palettes
// ---------------------------------------------------------------------------
// IRE false colour on display luma (0..100+)
__DEVICE__ float3 df_false_color_ire(float ire, float grey) {
    float3 g = df_f3(grey * 0.85f);
    if (ire < 2.5f)  return make_float3(0.45f, 0.0f, 0.60f);   // crushed
    if (ire < 10.0f) return make_float3(0.0f, 0.15f, 0.75f);   // deep shadow
    if (ire < 20.0f) return make_float3(0.10f, 0.50f, 1.0f);   // shadow detail
    if (ire < 38.0f) return g;
    if (ire < 46.0f) return make_float3(0.20f, 0.80f, 0.20f);  // 18% grey
    if (ire < 52.0f) return g;
    if (ire < 62.0f) return make_float3(1.0f, 0.55f, 0.75f);   // skin
    if (ire < 84.0f) return g;
    if (ire < 93.0f) return make_float3(0.95f, 0.95f, 0.55f);  // bright
    if (ire < 99.0f) return make_float3(1.0f, 0.80f, 0.0f);    // near clip
    return make_float3(1.0f, 0.0f, 0.0f);                      // clipped
}
// false colour by scene stops relative to 18% grey
__DEVICE__ float3 df_false_color_stops(float st) {
    float b = _floor(st + 0.5f);
    if (b <= -6.0f) return make_float3(0.25f, 0.0f, 0.35f);
    if (b == -5.0f) return make_float3(0.20f, 0.0f, 0.65f);
    if (b == -4.0f) return make_float3(0.0f, 0.20f, 0.85f);
    if (b == -3.0f) return make_float3(0.0f, 0.55f, 1.0f);
    if (b == -2.0f) return make_float3(0.0f, 0.75f, 0.75f);
    if (b == -1.0f) return make_float3(0.35f, 0.62f, 0.38f);
    if (b ==  0.0f) return make_float3(0.15f, 0.88f, 0.15f);
    if (b ==  1.0f) return make_float3(1.0f, 0.60f, 0.75f);
    if (b ==  2.0f) return make_float3(0.95f, 0.92f, 0.55f);
    if (b ==  3.0f) return make_float3(1.0f, 0.80f, 0.0f);
    if (b ==  4.0f) return make_float3(1.0f, 0.45f, 0.0f);
    if (b ==  5.0f) return make_float3(1.0f, 0.0f, 0.0f);
    return make_float3(1.0f, 1.0f, 1.0f);
}
// heat map 0..1 (saturation / generic)
__DEVICE__ float3 df_heat(float t) {
    t = df_sat01(t);
    float3 c0 = make_float3(0.05f, 0.05f, 0.25f), c1 = make_float3(0.0f, 0.55f, 0.95f);
    float3 c2 = make_float3(0.20f, 0.85f, 0.25f), c3 = make_float3(1.0f, 0.85f, 0.0f), c4 = make_float3(1.0f, 0.1f, 0.05f);
    if (t < 0.25f) return df_lerp3(c0, c1, t / 0.25f);
    if (t < 0.50f) return df_lerp3(c1, c2, (t - 0.25f) / 0.25f);
    if (t < 0.75f) return df_lerp3(c2, c3, (t - 0.50f) / 0.25f);
    return df_lerp3(c3, c4, (t - 0.75f) / 0.25f);
}

#define DF_INS_OFF          0
#define DF_INS_FC_IRE       1
#define DF_INS_FC_STOPS     2
#define DF_INS_GREY         3
#define DF_INS_ZONES        4
#define DF_INS_ZEBRA        5
#define DF_INS_CLIP         6
#define DF_INS_RED          7
#define DF_INS_GREEN        8
#define DF_INS_BLUE         9
#define DF_INS_SAT          10

// v: display code values (what you see), stops: scene exposure in stops
__DEVICE__ float3 df_inspect(float3 v, float stops, int mode, int x, int y, int w, int h,
                             float zebraHi, float zebraLo, int legend) {
    float luma = df_luma_709(v);
    float ire = luma * 100.0f;
    // legend strip at the bottom 4% of the frame
    if (legend != 0 && (mode == DF_INS_FC_IRE || mode == DF_INS_FC_STOPS || mode == DF_INS_ZONES) && y > (int)((float)h * 0.955f)) {
        float u = ((float)x + 0.5f) / (float)w;
        float3 c;
        if (mode == DF_INS_FC_IRE) c = df_false_color_ire(u * 105.0f - 2.0f, u);
        else if (mode == DF_INS_FC_STOPS) c = df_false_color_stops(u * 14.0f - 7.0f);
        else c = df_f3(_floor(u * 11.0f) / 10.0f);
        // tick marks
        float ticks = (mode == DF_INS_FC_IRE) ? 10.5f : ((mode == DF_INS_FC_STOPS) ? 14.0f : 11.0f);
        float f = df_fract(u * ticks);
        if (f < 0.012f && y > (int)((float)h * 0.975f)) c = df_f3(0.0f);
        return c;
    }
    if (mode == DF_INS_FC_IRE)   return df_false_color_ire(ire, luma);
    if (mode == DF_INS_FC_STOPS) return df_false_color_stops(stops);
    if (mode == DF_INS_GREY)     return df_f3(luma);
    if (mode == DF_INS_ZONES)    return df_f3(df_clamp(_floor(luma * 10.0f + 0.5f) / 10.0f, 0.0f, 1.0f));
    if (mode == DF_INS_ZEBRA) {
        int stripe = ((x + y) / 6) % 2;
        if (ire >= zebraHi && stripe == 0) return make_float3(1.0f, 0.15f, 0.15f);
        if (ire <= zebraLo && stripe == 1) return make_float3(0.15f, 0.35f, 1.0f);
        return v;
    }
    if (mode == DF_INS_CLIP) {
        float3 o = df_f3(luma * 0.35f);
        int hiR = v.x >= 0.995f ? 1 : 0, hiG = v.y >= 0.995f ? 1 : 0, hiB = v.z >= 0.995f ? 1 : 0;
        if (hiR + hiG + hiB == 3) return df_f3(1.0f);
        if (hiR + hiG + hiB > 0) return make_float3((float)hiR, (float)hiG, (float)hiB);
        if (df_max3(v) <= 0.005f) return make_float3(0.1f, 0.2f, 1.0f);
        return o;
    }
    if (mode == DF_INS_RED)   return df_f3(v.x);
    if (mode == DF_INS_GREEN) return df_f3(v.y);
    if (mode == DF_INS_BLUE)  return df_f3(v.z);
    if (mode == DF_INS_SAT) {
        float mx = df_max3(v), mn = df_min3(v);
        float s = (mx - mn) / (mx + 1.0e-4f);
        return df_heat(s);
    }
    return v;
}

#endif // DAVIFILM_CORE_H
