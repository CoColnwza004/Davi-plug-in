// =============================================================================
//  df_engine.h  -  the fast DaviFilm render engine (CPU, OFX)
//
//  One pipeline for every spatial DaviFilm effect: All-in-One, RapidGrade,
//  Film Look, Halation and Grain.  Per pixel it runs
//
//     source --[grade LUT]--> DI --(+ halation + bloom)--> [film LUT]
//            --(+ grain)--> [output LUT] --> view / inspector
//
//  * colour stages are baked into 3D LUTs (re-baked only when a parameter
//    changes; cells where a LUT would not be accurate are computed exactly)
//  * halation / bloom energy is blurred on a reduced grid
//  * grain noise is generated per row with a shared noise lattice
//  The maths is the DCTL maths (DaviFilm_Core.h), so the OFX plug-in and the
//  DCTL files give the same picture.
// =============================================================================
#pragma once
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include "df_fast.h"

// DF_PROFILE=1 in the environment prints per-phase timings to stderr (development aid)
#include <chrono>
#include <cstdio>
#include <cstdlib>
struct DFProfile {
    bool on = std::getenv("DF_PROFILE") != nullptr;
    std::chrono::steady_clock::time_point t = std::chrono::steady_clock::now();
    void lap(const char* what) {
        if (!on) return;
        auto n = std::chrono::steady_clock::now();
        std::fprintf(stderr, "  [df] %-12s %7.2f ms\n", what, std::chrono::duration<double, std::milli>(n - t).count());
        t = n;
    }
};

// views (same order as the All-in-One "View" menu)
enum DFView {
    DV_FINAL = 0, DV_SPLIT, DV_HALO, DV_BLOOM, DV_GRAIN, DV_CARD, DV_DIFF, DV_MASK, DV_NOFX,
    DV_FC_IRE, DV_FC_STOPS, DV_GREY, DV_ZONES, DV_ZEBRA, DV_CLIP, DV_RED, DV_GREEN, DV_BLUE, DV_SAT,
    DV_COUNT
};

typedef std::function<float3(float3)> DFColorFn;

// one colour stage: the exact function and the values that define it
struct DFStage {
    const char* name = "";      // which function this is (part of the cache key)
    DFColorFn fn;               // empty = stage not used
    std::vector<double> key;    // every parameter the function depends on
    float tol = 2.0e-3f;        // accepted LUT error (output units)
    int encode = -1;            // >= 0: fn gives display LINEAR light (df_output_tonemap); the
                                // engine gamut maps, clips and encodes it for display (DF_DISP_*)
                                // per pixel, which keeps the LUT smooth and accurate
    float gamut = 0.0f;         // gamut compression amount used with 'encode'

    explicit operator bool() const { return (bool)fn; }
};

struct DFPipe {
    DFStage grade;              // source code values -> working DI (empty = source is DI)
    DFStage energySrc;          // optional: source -> DI that feeds halation / bloom
    DFStage film;               // DI -> DI
    DFStage output;             // DI -> display (empty = the result stays DI)
    DFStage inspectOut;         // DI -> display for the inspector when there is no output stage

    bool halOn = false;  float halAmt = 0, halRad = 1.2f, halThr = 2, halHue = 12, halSat = 1;
    bool bloomOn = false; float bloomAmt = 0, bloomRad = 3, bloomThr = 2.5f;
    bool haloViewWithBloom = false;          // "Halation Only" shows halation + bloom
    bool grainOn = false; float grainAmt = 0, grainSize = 1.4f, grainChroma = 0.3f, grainShadow = 0; int seed = 0;
    // grain character per colour layer (0 = fine smooth T-grain .. 1 = coarse clumpy grain);
    // x = red / mono layer, y = green, z = blue (the blue layer of colour film is the coarsest)
    float3 grainRough = {0.45f, 0.45f, 0.45f};
    float halCore = 0.0f;                    // share of the tight, warmer halation core (0 = one soft glow)
    float halCoreHue = 20.0f;                // extra hue of the core (deg, + = more orange)
    float weaveX = 0.0f, weaveY = 0.0f;      // gate weave of this frame (pixels)
    float flicker = 0.0f;                    // exposure flicker of this frame (DI code value offset)
    float cardGrainScale = 1.0f;             // grain amount multiplier in the test card
    int view = DV_FINAL; float split = 0.5f, boost = 2.0f;
    bool splitBeforeIsSource = true;         // split left side: source, or the grade without film effects
    bool legend = true; float zebraHi = 95.0f, zebraLo = 3.0f;
    bool inspectBeforeGrain = false;         // measuring views ignore the grain
    DFStage beforeOut;                       // split view 'before' output (default: the output stage)
    bool residual = false;                   // source and output are the same kind of picture: result = source +
                                             // (output with the effects - output without), so a pixel without
                                             // effects keeps its exact value
    bool info = false;                       // the plug-in writes how the frame was rendered on the picture
    bool gpu = true;                         // the GPU (Metal) may render it when the host offers GPU images
};

// ---------------------------------------------------------------------------
//  display encoding (clip + gamma) through a fine 1D table indexed by the bits
//  of the float: 256 linear steps per octave from 2^-60 to 1 (no sqrt / pow per
//  pixel), within ~1e-6 of the formula.  The table of each display is built
//  once and shared.
// ---------------------------------------------------------------------------
class DFEncoder {
public:
    DFEncoder(int disp, float gamut) : gamut_(gamut), t_(table(disp)) {}
    DF_INLINE float enc(float o) const {
        o = o > 0.0f ? (o < 1.0f ? o : 1.0f) : 0.0f;          // NaN -> 0
        if (o < kMin) return t_[0] + (t_[1] - t_[0]) * (o * (1.0f / kMin));
        uint32_t b;
        std::memcpy(&b, &o, 4);
        const uint32_t i = (b >> kShift) - kBase;               // octave and top 8 mantissa bits
        const float f = (float)(b & ((1u << kShift) - 1u)) * (1.0f / (float)(1u << kShift));
        return t_[i + 2] + (t_[i + 3] - t_[i + 2]) * f;
    }
    DF_INLINE float3 operator()(float3 o) const {
        if (!(o.x >= 0.0f && o.y >= 0.0f && o.z >= 0.0f)) o = df_gamut_compress(o, gamut_);   // (no-op otherwise)
        return make_float3(enc(o.x), enc(o.y), enc(o.z));
    }

    // the shared table of a display (GPU path: same table on the GPU)
    static const float* tableFor(int disp) { return table(disp); }
    static const int kTableSize = 60 * 256 + 4;

private:
    static constexpr float kMin = 8.67361738e-19f;              // 2^-60
    static const int kShift = 15;                               // 23 - 8 mantissa bits
    static const uint32_t kBase = (uint32_t)(127 - 60) << 8;   // index of 2^-60
    static const int kN = 60 * 256;                             // entries from 2^-60 to 1
    // t[0] = encode(0), t[1] = encode(2^-60) (= t[2]); t[i + 2] = encode(value with bits (i + kBase) << 15)
    static const float* table(int disp) {
        static std::mutex m;
        static std::vector<std::pair<int, std::unique_ptr<float[]>>> all;
        std::lock_guard<std::mutex> lk(m);
        for (auto& e : all) if (e.first == disp) return e.second.get();
        std::unique_ptr<float[]> t(new float[kN + 4]);
        t[0] = df_display_encode(0.0f, disp);
        for (int i = 0; i <= kN + 1; i++) {
            const uint32_t b = ((uint32_t)i + kBase) << kShift;
            float v;
            std::memcpy(&v, &b, 4);
            t[i + 2] = df_display_encode(std::min(v, 1.0f), disp);
        }
        t[1] = t[2];
        all.emplace_back(disp, std::move(t));
        return all.back().second.get();
    }
    float gamut_;
    const float* t_;
};

// ---------------------------------------------------------------------------
//  DaVinci Intermediate <-> linear through small tables (no exp2 / log2 calls).
//  Same curve as df_di_decode / df_di_encode to ~1e-7 relative; used per pixel
//  where halation / bloom light is added (most of the picture near highlights).
// ---------------------------------------------------------------------------
class DFDiCodec {
public:
    DFDiCodec() {
        for (int i = 0; i <= kN; i++) {
            exp2T_[i] = std::exp2((float)((double)i / kN));
            log2T_[i] = std::log2((float)(1.0 + (double)i / kN));
        }
    }
    float decode(float t) const {
        if (t <= 0.02740668f) return t * (1.0f / 10.44426855f);
        const float y = t * (1.0f / 0.07329248f) - 7.0f;
        if (!(y < 120.0f)) return df_di_decode(t);
        int n = (int)y;
        if ((float)n > y) n--;
        const float u = (y - (float)n) * (float)kN;
        const int i = std::min((int)u, kN - 1);
        const float m = exp2T_[i] + (exp2T_[i + 1] - exp2T_[i]) * (u - (float)i);
        return m * pow2(n) - 0.0075f;
    }
    float encode(float x) const {
        if (x <= 0.00262409f) return x * 10.44426855f;
        const float v = x + 0.0075f;
        if (!(v < 1.0e30f)) return df_di_encode(x);
        uint32_t b;
        std::memcpy(&b, &v, 4);
        const int e = (int)(b >> 23) - 127;
        const uint32_t mb = b & 0x7fffffu;
        const int i = (int)(mb >> 13);                           // top 10 mantissa bits
        const float f = (float)(mb & 0x1fffu) * (1.0f / 8192.0f);
        const float l = (float)e + log2T_[i] + (log2T_[i + 1] - log2T_[i]) * f;
        return (l + 7.0f) * 0.07329248f;
    }
    float3 decode3(float3 c) const { return make_float3(decode(c.x), decode(c.y), decode(c.z)); }
    float3 encode3(float3 c) const { return make_float3(encode(c.x), encode(c.y), encode(c.z)); }

private:
    static float pow2(int n) {                                   // 2^n, n in [-126, 127]
        n = std::max(-126, std::min(127, n));
        const uint32_t b = (uint32_t)(n + 127) << 23;
        float f;
        std::memcpy(&f, &b, 4);
        return f;
    }
    static const int kN = 1024;
    float exp2T_[kN + 1], log2T_[kN + 1];
};

inline const DFDiCodec& dfDiCodec() {
    static const DFDiCodec c;
    return c;
}

// ---------------------------------------------------------------------------
//  grain plates
//  The DCTL grain (df_grain) hashes 4 colour layers x 2 octaves x 4 lattice
//  corners for every pixel - fine on a GPU, slow on a CPU.  Here the two
//  octaves of df_grain_field are rendered ONCE into seamless "plates" (the same
//  value noise, sizes 2048 and 1531 px so their repeats never line up) and
//  every frame / colour layer reads them at its own random offset.  Same grain
//  size, colour and exposure response as the DCTL, about 10x less work.
// ---------------------------------------------------------------------------
class DFGrainPlates {
public:
    static const int NA = 2048, NB = 1531;
    float size = -1.0f;

    void build(float sz) {
        size = sz;
        makePlate(A_, NA, sz, 7);
        makePlate(B_, NB, sz * 0.55f + 0.5f, 7 + 7919);
    }

    // one grain layer (df_grain_field) for row y, layer key = seed and colour layer
    struct Layer {
        const float* ra; const float* rb;
        int axo, ib;
        float wa, wb, k;                          // octave weights, clumping (skew)
        float at(int x) {                         // call with x = 0, 1, 2, ... in order
            float v = ra[(x + axo) & (NA - 1)] * wa + rb[ib] * wb;
            if (++ib == NB) ib = 0;
            return k != 0.0f ? v + k * (v * v - 1.0f) : v;
        }
        // the whole row at once: o[x] = at(x) for x = 0 .. W-1 (straight runs between the plate
        // wrap points, so the compiler can use SIMD)
        void fill(float* o, int W) const {
            int x = 0, ia = axo & (NA - 1), jb = ib;
            while (x < W) {
                const int len = std::min(W - x, std::min(NA - ia, NB - jb));
                const float* pa = ra + ia;
                const float* pb = rb + jb;
                float* po = o + x;
                for (int j = 0; j < len; j++) po[j] = pa[j] * wa + pb[j] * wb;
                x += len;
                ia = (ia + len) & (NA - 1);
                jb += len;
                if (jb == NB) jb = 0;
            }
            if (k != 0.0f)
                for (int j = 0; j < W; j++) o[j] = o[j] + k * (o[j] * o[j] - 1.0f);
        }
    };
    // rough 0.45 = the classic DaviFilm grain (same as the DCTL); more = the coarse octave dominates and
    // the grain clumps (dye clouds: a skewed, not gaussian, distribution); less = finer, smoother grain
    static void weights(float rough, float& wa, float& wb, float& k) {
        rough = rough < 0.0f ? 0.0f : (rough > 1.0f ? 1.0f : rough);
        const float a = 0.75f + 0.55f * (rough - 0.45f), b = 0.45f - 0.45f * (rough - 0.45f);
        const float n = 0.87f * std::sqrt((a * a + b * b) / (0.75f * 0.75f + 0.45f * 0.45f));
        wa = a / n; wb = b / n;
        k = 0.28f * std::max(rough - 0.45f, 0.0f);
    }
    // key = frame seed; slot = colour layer 0..3.  The layers of one frame read the SAME plate rows
    // at x offsets 1/4 plate apart (independent noise, and the 4 layers share one row in the CPU
    // cache instead of reading 4 random rows of the 25 MB plates per picture row)
    // where a layer reads the plates: x offsets (per colour layer) and row offsets (per frame)
    static void offsets(unsigned key, int slot, int& axo, int& ayo, int& bxo, int& byo) {
        unsigned h1 = df_hash_u(key * 2654435761u + 0x68e31da4u);
        unsigned h2 = df_hash_u(h1 ^ 0xb5297a4du);
        unsigned h3 = df_hash_u(h2 + 0x1b56c4e9u);
        axo = (int)((h1 + (unsigned)slot * (NA / 4)) & (NA - 1)); ayo = (int)((h1 >> 16) & (NA - 1));
        bxo = (int)((h2 % NB + (unsigned)slot * (NB / 4)) % NB); byo = (int)(h3 % NB);
    }
    Layer layer(int y, unsigned key, float rough = 0.45f, int slot = 0) const {
        int axo, ayo, bxo, byo;
        offsets(key, slot, axo, ayo, bxo, byo);
        Layer L{&A_[(size_t)((y + ayo) & (NA - 1)) * NA], &B_[(size_t)((y + byo) % NB) * NB], axo, bxo, 0.0f, 0.0f, 0.0f};
        weights(rough, L.wa, L.wb, L.k);
        return L;
    }
    void fieldRow(float* out, int W, int y, unsigned key) const {
        Layer L = layer(y, key);
        for (int x = 0; x < W; x++) out[x] = L.at(x);
    }

    const float* plateA() const { return A_.data(); }
    const float* plateB() const { return B_.data(); }

private:
    // seamless df_value_noise(): the lattice wraps every n pixels
    static void makePlate(std::vector<float>& t, int n, float size, int seed) {
        t.assign((size_t)n * n, 0.0f);
        if (size <= 1.0f) {
            dfParallel(n, [&](int y) { for (int x = 0; x < n; x++) t[(size_t)y * n + x] = df_gauss2(x, y, seed); }, 8);
            return;
        }
        const int P = std::max(2, (int)std::lround((float)n / size));   // lattice cells per plate
        const float s = (float)n / (float)P;                              // = size, adjusted to wrap
        dfParallel(n, [&](int y) {
            std::vector<float> l0(P + 1), l1(P + 1);
            float fy = (float)y / s, iy = std::floor(fy), ty = fy - iy;
            ty = ty * ty * (3.0f - 2.0f * ty);
            int Y0 = ((int)iy) % P, Y1 = (Y0 + 1) % P;
            for (int X = 0; X <= P; X++) { l0[X] = df_gauss2(X % P, Y0, seed); l1[X] = df_gauss2(X % P, Y1, seed); }
            const float vy = (1.0f - ty) * (1.0f - ty) + ty * ty;
            for (int x = 0; x < n; x++) {
                float fx = (float)x / s, ix = std::floor(fx), tx = fx - ix;
                tx = tx * tx * (3.0f - 2.0f * tx);
                int X = std::min((int)ix, P - 1);
                float v = df_lerp(df_lerp(l0[X], l0[X + 1], tx), df_lerp(l1[X], l1[X + 1], tx), ty);
                float var = ((1.0f - tx) * (1.0f - tx) + tx * tx) * vy;
                t[(size_t)y * n + x] = v / std::sqrt(std::max(var, 0.25f));
            }
        }, 4);
    }

    std::vector<float> A_, B_;
};

// df_grain_response() as a table over exposure (stops from 18% grey)
class DFGrainResponse {
public:
    explicit DFGrainResponse(float shadowBias) {
        for (int i = 0; i <= kN; i++) t_[i] = df_grain_response(kLo + (kHi - kLo) * (float)i / (float)kN, shadowBias);
        t_[kN + 1] = t_[kN];
    }
    float operator()(float stops) const {
        float u = (stops - kLo) * ((float)kN / (kHi - kLo));
        u = u > 0.0f ? (u < (float)kN ? u : (float)kN) : 0.0f;  // NaN -> 0
        int i = (int)u;
        return t_[i] + (t_[i + 1] - t_[i]) * (u - (float)i);
    }

    const float* data() const { return t_; }

private:
    static constexpr float kLo = -16.0f, kHi = 16.0f;
    static const int kN = 1024;
    float t_[kN + 2];
};

struct DFGrainScratch { std::vector<float> f; std::vector<float3> n; };

// per thread row buffers of the pixel pass
struct DFRowScratch {
    DFGrainScratch grain;
    std::vector<float3> src, dst;
    std::vector<float> hal, halCore, bloom, tmp;
};

// grain noise n for row y:  grain = n * (amount * 0.030 * response)
// (mono layer * (1 - chroma) + one layer per channel * chroma, in one sweep)
inline void dfGrainRow(const DFGrainPlates& pl, DFGrainScratch& s, int W, int y, float chroma, int seed,
                       float3 rough = make_float3(0.45f, 0.45f, 0.45f)) {
    s.n.resize(W);
    s.f.resize((size_t)W * 4);
    float3* n = s.n.data();
    float* fm = s.f.data();
    float* fr = fm + W;
    float* fg = fr + W;
    float* fb = fg + W;
    const unsigned k = (unsigned)seed;
    const float cm = 1.0f - chroma;
    if (chroma <= 0.0f) {
        pl.layer(y, k, rough.x, 0).fill(fm, W);
        for (int x = 0; x < W; x++) n[x] = df_f3(fm[x] * cm);
        return;
    }
    pl.layer(y, k, rough.x, 1).fill(fr, W);
    pl.layer(y, k, rough.y, 2).fill(fg, W);
    pl.layer(y, k, rough.z, 3).fill(fb, W);
    if (chroma >= 1.0f) {
        for (int x = 0; x < W; x++) n[x] = make_float3(fr[x] * chroma, fg[x] * chroma, fb[x] * chroma);
    } else {
        pl.layer(y, k, rough.y, 0).fill(fm, W);
        for (int x = 0; x < W; x++) {
            const float vm = fm[x] * cm;
            n[x] = make_float3(vm + fr[x] * chroma, vm + fg[x] * chroma, vm + fb[x] * chroma);
        }
    }
}

// ---------------------------------------------------------------------------
//  LUT cache (per effect instance, shared by concurrent renders)
// ---------------------------------------------------------------------------
// One cache for the whole plug-in: every clip / node instance shares it, and it
// holds at most kMax LUTs (~3.6 MB each, 20 different looks), least recently used thrown out first: enough
// for a timeline of graded clips to play without re-baking LUTs at every cut.
class DFLutCache {
public:
    static DFLutCache& global() {
        static DFLutCache c;
        return c;
    }

    std::shared_ptr<const DFLut3D> get(int tag, const DFStage& st, int size = 65) {
        std::vector<double> key = st.key;
        for (const char* c = st.name; *c; c++) key.push_back((double)(unsigned char)*c);
        key.push_back((double)tag);
        key.push_back((double)st.tol);
        key.push_back((double)size);
        key.push_back((double)st.encode);
        key.push_back((double)st.gamut);
        {
            std::lock_guard<std::mutex> lk(m_);
            for (auto& e : entries_)
                if (e.key == key) { e.age = ++clock_; return e.lut; }
        }
        // build outside the lock: other stages / frames keep rendering
        auto lut = std::make_shared<DFLut3D>();
        const int enc = st.encode;
        const float tol = st.tol;
        const float gam = st.gamut;
        if (enc >= 0) lut->build(size, kLoDisplay, kHi, tol, st.fn,
                                 [enc, gam](float3 c) { return df_output_encode(df_gamut_compress(c, gam), enc); });
        else lut->build(size, kLo, kHi, tol, st.fn);
        std::lock_guard<std::mutex> lk(m_);
        for (auto& e : entries_)                      // built by another thread meanwhile
            if (e.key == key) { e.age = ++clock_; return e.lut; }
        if (entries_.size() >= kMax) {
            auto old = std::min_element(entries_.begin(), entries_.end(),
                                        [](const Entry& a, const Entry& b) { return a.age < b.age; });
            entries_.erase(old);
        }
        entries_.push_back(Entry{key, lut, ++clock_});
        return lut;
    }

    // grain plates depend only on the grain size: shared by every instance of every effect
    static std::shared_ptr<const DFGrainPlates> grainPlates(float size) {
        static std::mutex m;
        static std::shared_ptr<const DFGrainPlates> recent[4];
        std::lock_guard<std::mutex> lk(m);
        for (auto& p : recent) if (p && p->size == size) return p;
        auto p = std::make_shared<DFGrainPlates>();
        p->build(size);
        recent[3] = recent[2];
        recent[2] = recent[1];
        recent[1] = recent[0];
        recent[0] = p;
        return p;
    }

    // LUT input range (DI code values): from below black - noise and lifted blacks in
    // log footage often grade to negative values - to well above diffuse white.
    // The display stage is steep near black: it keeps the finer grid of a smaller range.
    static constexpr float kLo = -0.125f, kLoDisplay = -0.0625f, kHi = 1.0625f;

private:
    static const size_t kMax = 60;
    struct Entry { std::vector<double> key; std::shared_ptr<const DFLut3D> lut; unsigned long age; };
    std::mutex m_;
    std::vector<Entry> entries_;
    unsigned long clock_ = 0;
};

// ---------------------------------------------------------------------------
//  whole-frame scratch buffer, recycled between frames: a fresh 100 MB block per
//  UHD frame costs page faults every time.  Two buffers stay around (frames
//  rendered at the same time); purge() frees them when the plug-in is unloaded.
// ---------------------------------------------------------------------------
class DFFrameBuffer {
public:
    DFFrameBuffer() = default;
    DFFrameBuffer(const DFFrameBuffer&) = delete;
    DFFrameBuffer& operator=(const DFFrameBuffer&) = delete;
    ~DFFrameBuffer() { release(); }

    void acquire(size_t n) {
        release();
        {
            std::lock_guard<std::mutex> lk(poolMutex());
            auto& pool = freeList();
            for (size_t i = 0; i < pool.size(); i++)
                if (pool[i].n >= n && pool[i].n <= n + n / 4) { buf_ = std::move(pool[i]); pool.erase(pool.begin() + i); break; }
        }
        if (!buf_.p) { buf_.p.reset(new float3[n]); buf_.n = n; }
    }
    float3* data() const { return buf_.p.get(); }
    explicit operator bool() const { return (bool)buf_.p; }
    static void purge() {
        std::lock_guard<std::mutex> lk(poolMutex());
        freeList().clear();
    }

private:
    struct Block { std::unique_ptr<float3[]> p; size_t n = 0; };
    void release() {
        if (!buf_.p) return;
        std::lock_guard<std::mutex> lk(poolMutex());
        auto& pool = freeList();
        pool.push_back(std::move(buf_));
        buf_ = Block();
        while (pool.size() > 2) pool.erase(pool.begin());          // oldest first
    }
    static std::mutex& poolMutex() { static std::mutex m; return m; }
    static std::vector<Block>& freeList() { static std::vector<Block> v; return v; }
    Block buf_;
};

// one colour stage per pixel: LUT where accurate, else the exact function; then (optional)
// display encoding.  No LUT = the stage is not used (identity).
struct DFStageEval {
    const DFLut3D* L;
    const DFColorFn* fn;
    std::atomic<long>* miss;                 // counts exact pixels (DF_PROFILE)
    const DFEncoder* enc;
    DFStageEval(const DFLut3D* l, const DFColorFn* f, std::atomic<long>* m, const DFEncoder* e = nullptr)
        : L(l), fn(f), miss(m), enc(e) {}
    DF_INLINE float3 operator()(float3 c) const {
        if (!L) return c;
        float3 o;
        if (!L->lookup(c, o)) {
            if (miss) (*miss)++;
            o = (*fn)(c);
        }
        return enc ? (*enc)(o) : o;
    }
};

// ---------------------------------------------------------------------------
//  halation / bloom blur geometry of a frame (shared by the CPU and GPU paths)
// ---------------------------------------------------------------------------
struct DFFxGeom {
    bool hal = false, core = false, bloom = false;
    int f = 1, fb = 1, fc = 1;           // grid reduction of the halation, the bloom, the halation core
    int cell = 1, group = 1;             // smallest / largest of them: every factor is a multiple of
                                         // 'cell' and divides 'group'
    float sh = 0.0f, sb = 0.0f;          // gaussian sigma (full resolution pixels)
};
inline DFFxGeom dfFxGeom(const DFPipe& P, int W) {
    DFFxGeom g;
    g.hal = P.halOn; g.bloom = P.bloomOn; g.core = P.halOn && P.halCore > 0.0f;
    if (!g.hal && !g.bloom) return g;
    g.sh = P.halRad * 0.01f * (float)W * 0.40825f;     // spiral R -> gaussian sigma
    g.sb = P.bloomRad * 0.01f * (float)W * 0.40825f;
    // each blur on a grid that suits its own width (a wide blur on a fine grid is slow); the
    // larger factor is a multiple of the smaller one so the energy pass fills both together
    const int nh = g.hal ? DFBlurGrid::factorFor(g.sh) : 16, nb = g.bloom ? DFBlurGrid::factorFor(g.sb) : 16;
    int base = std::min(nh, nb);
    if (g.hal) g.f = base * (nh / base);
    if (g.bloom) g.fb = base * (nb / base);
    if (g.core) {
        // own (finer) grid; its factor divides the others
        // (a gaussian of >= 0.75 grid cells still samples smoothly with the bilinear read-back)
        int fc = base;
        while (fc > 1 && (base % fc || g.sh * 0.3f / (float)fc < 0.75f)) fc--;
        g.fc = fc;
        base = fc;
    }
    g.cell = base;
    g.group = std::max(g.hal ? g.f : 1, g.bloom ? g.fb : 1);
    return g;
}

// ---------------------------------------------------------------------------
//  the renderer
// ---------------------------------------------------------------------------
//  readRow(y, float3* row)        : source row y (y = 0 is the TOP of the picture)
//  writeRow(y, const float3* row) : result row y
template <class Read, class Write>
void dfRender(const DFPipe& P, DFLutCache& cache, int W, int H, Read&& readSrc, Write&& writeRow) {
    if (W <= 0 || H <= 0) return;
    // gate weave: the whole picture moves a fraction of a pixel per frame (bilinear resample)
    const bool weave = (P.weaveX != 0.0f || P.weaveY != 0.0f) && W > 2 && H > 2;
    auto readRow = [&](int y, float3* out) {
        if (!weave) { readSrc(y, out); return; }
        thread_local std::vector<float3> r0, r1;
        r0.resize(W); r1.resize(W);
        const float fy = (float)y - P.weaveY;
        int y0 = (int)std::floor(fy);
        const float ty = fy - (float)y0;
        const int ya = std::min(std::max(y0, 0), H - 1), yb = std::min(std::max(y0 + 1, 0), H - 1);
        readSrc(ya, r0.data());
        if (ty > 1.0e-4f && yb != ya) {
            readSrc(yb, r1.data());
            for (int x = 0; x < W; x++) r0[x] = r0[x] + (r1[x] - r0[x]) * ty;
        }
        const int sx = (int)std::floor(P.weaveX);
        const float tx = P.weaveX - (float)sx;              // out[x] = in[x - weaveX]
        for (int x = 0; x < W; x++) {
            const int xa = std::min(std::max(x - sx - 1, 0), W - 1), xb = std::min(std::max(x - sx, 0), W - 1);
            out[x] = r0[xb] + (r0[xa] - r0[xb]) * tx;
        }
    };
    const int view = (P.view >= 0 && P.view < DV_COUNT) ? P.view : DV_FINAL;
    DFProfile prof;

    std::shared_ptr<const DFLut3D> gradeL, energyL, filmL, outL, inspL;
    if (P.grade) gradeL = cache.get(0, P.grade);
    const bool needFx = P.halOn || P.bloomOn;
    if (needFx && P.energySrc) energyL = cache.get(1, P.energySrc);
    if (P.film) filmL = cache.get(2, P.film);
    if (P.output) outL = cache.get(3, P.output);
    const bool inspector = view >= DV_FC_IRE;
    if (inspector && !P.output && P.inspectOut) inspL = cache.get(4, P.inspectOut);
    std::shared_ptr<const DFLut3D> beforeL;
    if (view == DV_SPLIT && P.beforeOut) beforeL = cache.get(5, P.beforeOut);

    if (prof.on)
        for (const DFLut3D* L : {gradeL.get(), filmL.get(), outL.get()})
            if (L) std::fprintf(stderr, "  [df] lut: cells tested exactly %.1f %%, flagged %.2f %%\n", 100.0 * L->exact, 100.0 * L->flagged);
    prof.lap("luts");
    std::atomic<long> miss[3] = {{0}, {0}, {0}};
    // the per pixel stage calls are small structs with forced-inline calls (lambdas calling
    // lambdas were left as real function calls by the compilers: ~1/3 of the pixel time)
    const DFStageEval grade(gradeL.get(), &P.grade.fn, prof.on ? &miss[0] : nullptr);
    const DFStageEval film(filmL.get(), &P.film.fn, prof.on ? &miss[1] : nullptr);
    std::unique_ptr<DFEncoder> outEnc, inspEnc;
    if (outL && P.output.encode >= 0) outEnc.reset(new DFEncoder(P.output.encode, P.output.gamut));
    if (inspL && P.inspectOut.encode >= 0) inspEnc.reset(new DFEncoder(P.inspectOut.encode, P.inspectOut.gamut));
    std::unique_ptr<DFEncoder> beforeEnc;
    if (beforeL && P.beforeOut.encode >= 0) beforeEnc.reset(new DFEncoder(P.beforeOut.encode, P.beforeOut.gamut));
    const DFStageEval out(outL.get(), &P.output.fn, prof.on ? &miss[2] : nullptr, outEnc.get());
    auto before = [&](float3 d) {               // split view, left side: no film look, no print
        if (!beforeL) return out(d);
        float3 o = dfLutOr(*beforeL, d, P.beforeOut.fn);
        return beforeEnc ? (*beforeEnc)(o) : o;
    };
    auto disp = [&](float3 d) {
        if (outL) return out(d);
        if (inspL) { float3 o = dfLutOr(*inspL, d, P.inspectOut.fn); return inspEnc ? (*inspEnc)(o) : o; }
        return d;
    };

    // ---- halation / bloom energy on a reduced grid -------------------------
    const float halT = df_halation_threshold(P.halThr), bloomT = df_halation_threshold(P.bloomThr);
    const DFDiCodec& di = dfDiCodec();
    DFBlurGrid halo, haloCore, bloom;
    const bool core = P.halOn && P.halCore > 0.0f;
    // the energy pass grades every pixel anyway: keep the result for the pixel pass
    // (saves a second grade lookup and source read per pixel)
    DFFrameBuffer graded;
    if (needFx && !energyL && view != DV_CARD) graded.acquire((size_t)W * H);
    if (needFx) {
        const DFFxGeom geo = dfFxGeom(P, W);
        const int f = geo.group;                 // rows handled by one thread: no two threads share a grid row
        if (P.halOn) halo.init(W, H, 1, geo.sh, geo.f);
        if (core) haloCore.init(W, H, 1, geo.sh * 0.3f, geo.fc);
        if (P.bloomOn) bloom.init(W, H, 3, geo.sb, geo.fb);
        const int gh = (H + f - 1) / f;
        // below this DI code value a pixel gives no energy at all (halation starts at
        // half its threshold - soft knee - on the luma, bloom at its threshold per channel):
        // dark pixels skip the decode
        float eLin = 1.0e30f;
        if (P.halOn) eLin = std::min(eLin, halT * 0.5f);
        if (P.bloomOn) eLin = std::min(eLin, bloomT);
        const float eDI = df_di_encode(eLin) - 1.0e-4f;
        dfParallel(gh, [&](int gy) {
            std::vector<float3> src(W);
            std::vector<float> he(P.halOn ? W : 0), be(P.bloomOn ? W * 3 : 0);
            for (int y = gy * f; y < std::min(H, gy * f + f); y++) {
                readRow(y, src.data());
                float3* gr = graded ? graded.data() + (size_t)y * W : nullptr;
                // two short loops (see the pixel pass): grade the row, then find its energy
                float3* dr = gr ? gr : src.data();
                if (energyL) for (int x = 0; x < W; x++) dr[x] = dfLutOr(*energyL, src[x], P.energySrc.fn);
                else for (int x = 0; x < W; x++) dr[x] = grade(src[x]);
                for (int x = 0; x < W; x++) {
                    const float3 d = dr[x];
                    if (!(d.x >= eDI || d.y >= eDI || d.z >= eDI)) {
                        if (P.halOn) he[x] = 0.0f;
                        if (P.bloomOn) { be[x * 3] = 0.0f; be[x * 3 + 1] = 0.0f; be[x * 3 + 2] = 0.0f; }
                        continue;
                    }
                    float3 lin = di.decode3(d);
                    if (P.halOn) he[x] = df_halation_energy_t(lin, halT);
                    if (P.bloomOn) { float3 e = df_bloom_energy_t(lin, bloomT); be[x * 3] = e.x; be[x * 3 + 1] = e.y; be[x * 3 + 2] = e.z; }
                }
                if (P.halOn) halo.accumulateRow(y, he.data());
                if (core) haloCore.accumulateRow(y, he.data());
                if (P.bloomOn) bloom.accumulateRow(y, be.data());
            }
        });
        prof.lap("energy");
        if (P.halOn) halo.blur();
        if (core) haloCore.blur();
        if (P.bloomOn) bloom.blur();
        prof.lap("blur");
    }

    // halation: a soft red tail + (film stocks) a tight, hotter and more orange core
    const float3 tint = df_halation_tint(P.halHue, P.halSat) * (1.0f - (core ? P.halCore : 0.0f));
    const float3 tintCore = df_halation_tint(P.halHue + P.halCoreHue, P.halSat * 0.85f) * (core ? P.halCore : 0.0f);
    const bool needGrain = (P.grainOn || view == DV_CARD) && P.grainAmt > 0.0f;
    std::shared_ptr<const DFGrainPlates> plates;
    const DFGrainResponse resp(needGrain ? P.grainShadow : 0.0f);
    if (needGrain) plates = cache.grainPlates(P.grainSize);
    const float grainK = P.grainAmt * 0.030f;
    prof.lap("grain plates");
    const int splitX = (int)(P.split * (float)W);
    const float card = P.grainAmt * P.cardGrainScale;

    // ---- per row ----------------------------------------------------------
    dfParallel(H, [&](int y) {
        thread_local DFRowScratch tls;
        DFRowScratch& rs = tls;                            // one TLS lookup per row, not per pixel
        DFGrainScratch& gs = rs.grain;
        rs.src.resize(W); rs.dst.resize(W);
        float3* src = rs.src.data();
        float3* dst = rs.dst.data();
        const float3* gr = graded ? graded.data() + (size_t)y * W : nullptr;
        const bool residual = P.residual && view == DV_FINAL && outL;
        if (!gr || residual || (view == DV_SPLIT && P.splitBeforeIsSource)) readRow(y, src);
        if (needGrain) dfGrainRow(*plates, gs, W, y, P.grainChroma, P.seed, P.grainRough);
        const bool grainRow = needGrain;
        const float3* gn = needGrain ? gs.n.data() : nullptr;
        // halation / bloom for the whole row (nullptr: nothing reaches this row)
        const float* hrow = nullptr;
        const float* crow = nullptr;
        const float* brow = nullptr;
        if (P.halOn) { rs.hal.resize(W); if (halo.sampleRow(y, rs.hal.data(), rs.tmp)) hrow = rs.hal.data(); }
        if (core) { rs.halCore.resize(W); if (haloCore.sampleRow(y, rs.halCore.data(), rs.tmp)) crow = rs.halCore.data(); }
        if (P.bloomOn) { rs.bloom.resize((size_t)W * 3); if (bloom.sampleRow(y, rs.bloom.data(), rs.tmp)) brow = rs.bloom.data(); }
        const bool fxRow = hrow || crow || brow;
        const float3 flick = df_f3(P.flicker);
        if (view == DV_FINAL) {
            // The normal view, one stage at a time over the row (same maths as the loop below).  A
            // pixel is one long chain of dependent table reads (grade -> halation -> film LUT ->
            // grain -> output LUT -> display table); in short separate loops the CPU works on
            // several pixels at once instead of waiting on each read.
            float3* t = dst;                                   // the row as it moves through the stages
            for (int x = 0; x < W; x++) t[x] = (gr ? gr[x] : grade(src[x])) + flick;
            if (fxRow) {
                for (int x = 0; x < W; x++) {
                    const float hv = hrow ? hrow[x] : 0.0f;
                    const float cv = crow ? crow[x] : 0.0f;
                    const float3 bv = brow ? make_float3(brow[x * 3], brow[x * 3 + 1], brow[x * 3 + 2]) : df_f3(0.0f);
                    if (hv != 0.0f || cv != 0.0f || bv.x != 0.0f || bv.y != 0.0f || bv.z != 0.0f)
                        t[x] = di.encode3(di.decode3(t[x]) + (tint * hv + tintCore * cv) * P.halAmt + bv * P.bloomAmt);
                }
            }
            if (filmL) for (int x = 0; x < W; x++) t[x] = film(t[x]);
            if (P.grainOn && grainRow) {
                for (int x = 0; x < W; x++) {
                    const float l = (t[x].x + t[x].y + t[x].z) * (1.0f / 3.0f);
                    t[x] = t[x] + gn[x] * (grainK * resp((l - DF_DI_MID) * (1.0f / DF_DI_STOP)));
                }
            }
            if (residual) for (int x = 0; x < W; x++) t[x] = src[x] + (out(t[x]) - out(gr ? gr[x] : grade(src[x])));
            else if (outL) for (int x = 0; x < W; x++) t[x] = out(t[x]);
            writeRow(y, dst);
            return;
        }
        for (int x = 0; x < W; x++) {
            const float3 s = src[x];                       // (not read when 'graded' holds the row)
            if (view == DV_CARD) {                         // grain test card (ignores the picture)
                float u = ((float)x + 0.5f) / (float)W;
                float st;
                if (y < H / 2) st = (u < 0.333f) ? -3.0f : ((u < 0.666f) ? 0.0f : 3.0f);
                else st = u * 12.0f - 6.0f;
                float3 c = df_f3(df_di_from_true_stops(st));
                float3 g = df_f3(0.0f);
                if (grainRow) {
                    float l = (c.x + c.y + c.z) * (1.0f / 3.0f);
                    g = gn[x] * (card * 0.030f * resp((l - DF_DI_MID) * (1.0f / DF_DI_STOP)));
                }
                dst[x] = out(c + g);
                continue;
            }
            const float3 a = (gr ? gr[x] : grade(s)) + flick;
            float3 lin = df_f3(0.0f), haloC = df_f3(0.0f), bloomC = df_f3(0.0f), tdi = a;
            if (view == DV_MASK) lin = df_di_decode3(a);
            if (fxRow) {
                float hv = hrow ? hrow[x] : 0.0f;
                float cv = crow ? crow[x] : 0.0f;
                float3 bv = brow ? make_float3(brow[x * 3], brow[x * 3 + 1], brow[x * 3 + 2]) : df_f3(0.0f);
                if (hv != 0.0f || cv != 0.0f || bv.x != 0.0f || bv.y != 0.0f || bv.z != 0.0f) {   // far from highlights nothing is added
                    if (view != DV_MASK) lin = di.decode3(a);
                    haloC = (tint * hv + tintCore * cv) * P.halAmt;
                    bloomC = bv * P.bloomAmt;
                    tdi = di.encode3(lin + haloC + bloomC);
                }
            }
            const float3 fdi = film(tdi);
            float3 g = df_f3(0.0f);
            if (P.grainOn && grainRow) {
                float l = (fdi.x + fdi.y + fdi.z) * (1.0f / 3.0f);
                g = gn[x] * (grainK * resp((l - DF_DI_MID) * (1.0f / DF_DI_STOP)));
            }
            const float3 odi = fdi + g;
            float3 r;
            switch (view) {
            case DV_SPLIT:
                if (x == splitX || x == splitX + 1) r = df_f3(0.75f);
                else if (x < splitX) r = P.splitBeforeIsSource ? s : before(a);
                else r = out(odi);
                break;
            case DV_HALO:  r = out(df_di_encode3((P.haloViewWithBloom ? haloC + bloomC : haloC) * P.boost)); break;
            case DV_BLOOM: r = out(df_di_encode3(bloomC * P.boost)); break;
            case DV_GRAIN: r = out(df_f3(DF_DI_MID) + g * P.boost); break;
            case DV_DIFF:  r = out(df_f3(DF_DI_MID) + (odi - film(a)) * P.boost); break;
            case DV_MASK:  r = out(df_di_encode3(df_f3(df_halation_energy_t(lin, halT) * P.boost))); break;
            case DV_NOFX:  r = out(film(a)); break;
            case DV_FINAL: r = out(odi); break;
            default: {                                     // inspector views
                static const int modes[] = {DF_INS_FC_IRE, DF_INS_FC_STOPS, DF_INS_GREY, DF_INS_ZONES, DF_INS_ZEBRA,
                                            DF_INS_CLIP, DF_INS_RED, DF_INS_GREEN, DF_INS_BLUE, DF_INS_SAT};
                // measuring views (false colour, zones, zebra, clipping, saturation) read the picture
                // before grain so flat areas do not speckle; the greyscale / channel views show it with grain
                const int mode = modes[view - DV_FC_IRE];
                const bool picture = mode == DF_INS_GREY || mode == DF_INS_RED || mode == DF_INS_GREEN || mode == DF_INS_BLUE;
                const float3 m = (picture || !P.inspectBeforeGrain) ? odi : fdi;
                float3 v = disp(m);
                float st = df_stops_from_lin(df_luma_dwg(df_di_decode3(m)));
                r = df_inspect(v, st, mode, x, y, W, H, P.zebraHi, P.zebraLo, P.legend ? 1 : 0);
            }
            }
            dst[x] = r;
        }
        writeRow(y, dst);
    });
    prof.lap("pixels");
    if (prof.on)
        std::fprintf(stderr, "  [df] exact (no LUT) pixels: grade %.2f%%  film %.2f%%  output %.2f%%  (cells flagged %.1f / %.1f / %.1f %%)\n",
                     100.0 * miss[0] / ((double)W * H), 100.0 * miss[1] / ((double)W * H), 100.0 * miss[2] / ((double)W * H),
                     gradeL ? 100 * gradeL->flagged : 0.f, filmL ? 100 * filmL->flagged : 0.f, outL ? 100 * outL->flagged : 0.f);
}
