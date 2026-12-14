// =============================================================================
//  dctl_compat.h  -  lets DCTL-dialect code (DaviFilm_Core.h and the .dctl
//  files) compile as plain C++.  Used by the OFX plug-in, the LUT generator
//  and the offline test harness.
// =============================================================================
#pragma once
#include <cmath>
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

static inline float _powf(float a, float b) { return std::pow(a, b); }
static inline float _expf(float a) { return std::exp(a); }
static inline float _exp2f(float a) { return std::exp2(a); }
static inline float _logf(float a) { return std::log(a); }
static inline float _log2f(float a) { return std::log2(a); }
static inline float _log10f(float a) { return std::log10(a); }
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
