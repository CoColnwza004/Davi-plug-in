// =============================================================================
//  dctl_compat.h  -  lets DCTL-dialect code (DaviFilm_Core.h and the .dctl
//  files) compile as plain C++.  Used by the OFX plug-in, the LUT generator
//  and the offline test harness.
// =============================================================================
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>

struct float2 { float x, y; };
struct float3 { float x, y, z; };

static inline float2 make_float2(float x, float y) { return float2{x, y}; }
static inline float3 make_float3(float x, float y, float z) { return float3{x, y, z}; }

static inline float3 operator+(float3 a, float3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static inline float3 operator-(float3 a, float3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static inline float3 operator*(float3 a, float3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
static inline float3 operator/(float3 a, float3 b) { return {a.x / b.x, a.y / b.y, a.z / b.z}; }
static inline float3 operator*(float3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static inline float3 operator*(float s, float3 a) { return {a.x * s, a.y * s, a.z * s}; }
static inline float3 operator/(float3 a, float s) { return {a.x / s, a.y / s, a.z / s}; }
static inline float3 operator+(float3 a, float s) { return {a.x + s, a.y + s, a.z + s}; }
static inline float3 operator-(float3 a, float s) { return {a.x - s, a.y - s, a.z - s}; }
static inline float3 operator-(float3 a) { return {-a.x, -a.y, -a.z}; }

#define __DEVICE__ static inline
#define __CONSTANT__ static const

// exp / log / pow.  On Windows the C runtime versions are slow and never inlined
// (they made LUT baking ~3x slower than with gcc / clang), so the MSVC build uses
// its own: computed in double precision, within 1 ulp of the correctly rounded
// float result; special values (<= 0, inf, NaN, huge exponents) still go to the
// runtime.  DF_FAST_MATH=1 / 0 forces either version on any compiler.
#ifndef DF_FAST_MATH
#if defined(_MSC_VER)
#define DF_FAST_MATH 1
#else
#define DF_FAST_MATH 0
#endif
#endif
#if DF_FAST_MATH
namespace dfm {
static inline double asDouble(uint64_t u) { double d; std::memcpy(&d, &u, 8); return d; }
static inline uint64_t asBits(double d) { uint64_t u; std::memcpy(&u, &d, 8); return u; }
// log2 of a positive, finite double
static inline double log2Pos(double x) {
    const uint64_t u = asBits(x);
    int e = (int)((u >> 52) & 0x7ff) - 1023;
    double m = asDouble((u & 0x000fffffffffffffull) | 0x3ff0000000000000ull);   // [1, 2)
    if (m > 1.4142135623730951) { m *= 0.5; e++; }                             // [0.707, 1.414)
    const double s = (m - 1.0) / (m + 1.0), z = s * s;                          // |s| < 0.1716
    // ln(m) = 2 atanh(s) = 2 (s + s^3/3 + s^5/5 + ...); error < 1e-11
    const double ln = 2.0 * s * (1.0 + z * (1.0 / 3 + z * (1.0 / 5 + z * (1.0 / 7 + z * (1.0 / 9 + z * (1.0 / 11 + z * (1.0 / 13)))))));
    return (double)e + ln * 1.4426950408889634;
}
// 2^y for -1000 < y < 1000
static inline double exp2Mid(double y) {
    const double r = y + 0.5;
    int n = (int)r;
    if ((double)n > r) n--;                                                     // floor
    const double t = (y - (double)n) * 0.6931471805599453;                      // |t| <= 0.347
    // e^t, Taylor to t^10: error < 1e-12
    const double p = 1.0 + t * (1.0 + t * (1.0 / 2 + t * (1.0 / 6 + t * (1.0 / 24 + t * (1.0 / 120 + t * (1.0 / 720 +
                     t * (1.0 / 5040 + t * (1.0 / 40320 + t * (1.0 / 362880 + t * (1.0 / 3628800))))))))));
    return p * asDouble((uint64_t)(n + 1023) << 52);
}
// float inputs: a float is never a double denormal, so log2Pos needs no denormal case
static inline bool posFinite(float a) { return a > 0.0f && a <= 3.4028234e38f; }
static inline bool midRange(double y) { return y > -1000.0 && y < 1000.0; }
}  // namespace dfm

static inline float _log2f(float a) { return dfm::posFinite(a) ? (float)dfm::log2Pos((double)a) : std::log2(a); }
static inline float _logf(float a) { return dfm::posFinite(a) ? (float)(dfm::log2Pos((double)a) * 0.6931471805599453) : std::log(a); }
static inline float _log10f(float a) { return dfm::posFinite(a) ? (float)(dfm::log2Pos((double)a) * 0.30102999566398120) : std::log10(a); }
static inline float _exp2f(float a) { return dfm::midRange((double)a) ? (float)dfm::exp2Mid((double)a) : std::exp2(a); }
static inline float _expf(float a) {
    const double y = (double)a * 1.4426950408889634;
    return dfm::midRange(y) ? (float)dfm::exp2Mid(y) : std::exp(a);
}
static inline float _powf(float a, float b) {
    if (dfm::posFinite(a) && b >= -3.4028234e38f && b <= 3.4028234e38f) {
        const double y = (double)b * dfm::log2Pos((double)a);
        if (dfm::midRange(y)) return (float)dfm::exp2Mid(y);
    }
    return std::pow(a, b);
}
#else
static inline float _powf(float a, float b) { return std::pow(a, b); }
static inline float _expf(float a) { return std::exp(a); }
static inline float _exp2f(float a) { return std::exp2(a); }
static inline float _logf(float a) { return std::log(a); }
static inline float _log2f(float a) { return std::log2(a); }
static inline float _log10f(float a) { return std::log10(a); }
#endif
static inline float _sqrtf(float a) { return std::sqrt(a); }
static inline float _fabs(float a) { return std::fabs(a); }
// fmin / fmax without a library call (MSVC and gcc call into the C runtime for
// std::fmin / std::fmax); same NaN rule: a NaN argument gives the other one
static inline float _fminf(float a, float b) { return (a < b || b != b) ? a : b; }
static inline float _fmaxf(float a, float b) { return (a > b || b != b) ? a : b; }
static inline float _floor(float a) { return std::floor(a); }
static inline float _ceil(float a) { return std::ceil(a); }
static inline float _sinf(float a) { return std::sin(a); }
static inline float _cosf(float a) { return std::cos(a); }
static inline float _atan2f(float y, float x) { return std::atan2(y, x); }
static inline float _clampf(float x, float a, float b) { return std::min(std::max(x, a), b); }
static inline float _saturatef(float x) { return std::min(std::max(x, 0.0f), 1.0f); }

// DCTL texture access (__TEXTURE__ / _tex2D) on an interleaved RGB float buffer, edge clamped
struct DFTex {
    const float* d; int w, h, c;
    float at(int x, int y) const {
        x = x < 0 ? 0 : (x >= w ? w - 1 : x);
        y = y < 0 ? 0 : (y >= h ? h - 1 : y);
        return d[((size_t)y * w + x) * 3 + c];
    }
};
#define __TEXTURE__ const DFTex&
#define _tex2D(t, x, y) (t).at((x), (y))
