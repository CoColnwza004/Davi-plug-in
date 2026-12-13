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
    float cardGrainScale = 1.0f;             // grain amount multiplier in the test card
    int view = DV_FINAL; float split = 0.5f, boost = 2.0f;
    bool splitBeforeIsSource = true;         // split left side: source, or the grade without film effects
    bool legend = true; float zebraHi = 95.0f, zebraLo = 3.0f;
    bool inspectBeforeGrain = false;         // measuring views ignore the grain
    DFStage beforeOut;                       // split view 'before' output (default: the output stage)
};

// ---------------------------------------------------------------------------
//  display encoding (clip + gamma) through a fine 1D table: u = o^(1/4) makes
//  the curve smooth near black, 4096 steps keep it within 1e-6 of the formula
// ---------------------------------------------------------------------------
class DFEncoder {
public:
    DFEncoder(int disp, float gamut) : gamut_(gamut) {
        t_.resize(kN + 2);
        for (int i = 0; i <= kN; i++) {
            float u = (float)i / (float)kN;
            t_[i] = df_display_encode(u * u * u * u, disp);
        }
        t_[kN + 1] = t_[kN];
    }
    float enc(float o) const {
        o = o > 0.0f ? (o < 1.0f ? o : 1.0f) : 0.0f;          // NaN -> 0
        float u = std::sqrt(std::sqrt(o)) * (float)kN;
        int i = (int)u;
        float f = u - (float)i;
        return t_[i] + (t_[i + 1] - t_[i]) * f;
    }
    float3 operator()(float3 o) const {
        o = df_gamut_compress(o, gamut_);
        return make_float3(enc(o.x), enc(o.y), enc(o.z));
    }

private:
    float gamut_;
    static const int kN = 4096;
    std::vector<float> t_;
};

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
    void fieldRow(float* out, int W, int y, unsigned key) const {
        unsigned h1 = df_hash_u(key * 2654435761u + 0x68e31da4u);
        unsigned h2 = df_hash_u(h1 ^ 0xb5297a4du);
        unsigned h3 = df_hash_u(h2 + 0x1b56c4e9u);
        const int axo = (int)(h1 & (NA - 1)), ayo = (int)((h1 >> 16) & (NA - 1));
        const int bxo = (int)(h2 % NB), byo = (int)(h3 % NB);
        const float* ra = &A_[(size_t)((y + ayo) & (NA - 1)) * NA];
        const float* rb = &B_[(size_t)((y + byo) % NB) * NB];
        int ib = bxo;
        for (int x = 0; x < W; x++) {
            float av = ra[(x + axo) & (NA - 1)], bv = rb[ib];
            if (++ib == NB) ib = 0;
            out[x] = (av * 0.75f + bv * 0.45f) / 0.87f;
        }
    }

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

private:
    static constexpr float kLo = -16.0f, kHi = 16.0f;
    static const int kN = 1024;
    float t_[kN + 2];
};

struct DFGrainScratch { std::vector<float> f; std::vector<float3> n; };

// grain noise n for row y:  grain = n * (amount * 0.030 * response)
inline void dfGrainRow(const DFGrainPlates& pl, DFGrainScratch& s, int W, int y, float chroma, int seed) {
    s.f.resize(W); s.n.resize(W);
    float* f = s.f.data();
    const unsigned k = (unsigned)seed * 4u;
    if (chroma < 1.0f) {
        pl.fieldRow(f, W, y, k);
        for (int x = 0; x < W; x++) s.n[x] = df_f3(f[x] * (1.0f - chroma));
    } else {
        for (int x = 0; x < W; x++) s.n[x] = df_f3(0.0f);
    }
    if (chroma > 0.0f) {
        pl.fieldRow(f, W, y, k + 1u); for (int x = 0; x < W; x++) s.n[x].x += f[x] * chroma;
        pl.fieldRow(f, W, y, k + 2u); for (int x = 0; x < W; x++) s.n[x].y += f[x] * chroma;
        pl.fieldRow(f, W, y, k + 3u); for (int x = 0; x < W; x++) s.n[x].z += f[x] * chroma;
    }
}

// ---------------------------------------------------------------------------
//  LUT cache (per effect instance, shared by concurrent renders)
// ---------------------------------------------------------------------------
// One cache for the whole plug-in: every clip / node instance shares it, and it
// holds at most kMax LUTs (~3.5 MB each), least recently used thrown out first.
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
        if (enc >= 0) lut->build(size, -0.0625f, 1.0625f, tol, st.fn,
                                 [enc, gam](float3 c) { return df_output_encode(df_gamut_compress(c, gam), enc); });
        else lut->build(size, -0.0625f, 1.0625f, tol, st.fn);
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
        static std::shared_ptr<const DFGrainPlates> recent[2];
        std::lock_guard<std::mutex> lk(m);
        for (auto& p : recent) if (p && p->size == size) return p;
        auto p = std::make_shared<DFGrainPlates>();
        p->build(size);
        recent[1] = recent[0];
        recent[0] = p;
        return p;
    }

private:
    static const size_t kMax = 24;
    struct Entry { std::vector<double> key; std::shared_ptr<const DFLut3D> lut; unsigned long age; };
    std::mutex m_;
    std::vector<Entry> entries_;
    unsigned long clock_ = 0;
};

// ---------------------------------------------------------------------------
//  the renderer
// ---------------------------------------------------------------------------
//  readRow(y, float3* row)        : source row y (y = 0 is the TOP of the picture)
//  writeRow(y, const float3* row) : result row y
template <class Read, class Write>
void dfRender(const DFPipe& P, DFLutCache& cache, int W, int H, Read&& readRow, Write&& writeRow) {
    if (W <= 0 || H <= 0) return;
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

    prof.lap("luts");
    std::atomic<long> miss[3] = {{0}, {0}, {0}};
    auto lutOr = [&](const DFLut3D& L, float3 c, const DFColorFn& fn, int k) {
        float3 o;
        if (L.lookup(c, o)) return o;
        if (prof.on) miss[k]++;
        return fn(c);
    };
    auto grade = [&](float3 s) { return gradeL ? lutOr(*gradeL, s, P.grade.fn, 0) : s; };
    auto film = [&](float3 d) { return filmL ? lutOr(*filmL, d, P.film.fn, 1) : d; };
    std::unique_ptr<DFEncoder> outEnc, inspEnc;
    if (outL && P.output.encode >= 0) outEnc.reset(new DFEncoder(P.output.encode, P.output.gamut));
    if (inspL && P.inspectOut.encode >= 0) inspEnc.reset(new DFEncoder(P.inspectOut.encode, P.inspectOut.gamut));
    std::unique_ptr<DFEncoder> beforeEnc;
    if (beforeL && P.beforeOut.encode >= 0) beforeEnc.reset(new DFEncoder(P.beforeOut.encode, P.beforeOut.gamut));
    auto out = [&](float3 d) {
        if (!outL) return d;
        float3 o = lutOr(*outL, d, P.output.fn, 2);
        return outEnc ? (*outEnc)(o) : o;
    };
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
    DFBlurGrid halo, bloom;
    if (needFx) {
        const float sh = P.halRad * 0.01f * (float)W * 0.40825f;     // spiral R -> gaussian sigma
        const float sb = P.bloomRad * 0.01f * (float)W * 0.40825f;
        // both grids use the same reduction so they share the row grouping
        int f = DFBlurGrid::factorFor(P.halOn ? sh : sb);
        if (P.halOn && P.bloomOn) f = std::min(DFBlurGrid::factorFor(sh), DFBlurGrid::factorFor(sb));
        if (P.halOn) halo.init(W, H, 1, sh, f);
        if (P.bloomOn) bloom.init(W, H, 3, sb, f);
        const int gh = (H + f - 1) / f;
        dfParallel(gh, [&](int gy) {
            std::vector<float3> src(W);
            std::vector<float> he(P.halOn ? W : 0), be(P.bloomOn ? W * 3 : 0);
            for (int y = gy * f; y < std::min(H, gy * f + f); y++) {
                readRow(y, src.data());
                for (int x = 0; x < W; x++) {
                    float3 d = energyL ? dfLutOr(*energyL, src[x], P.energySrc.fn) : grade(src[x]);
                    float3 lin = df_di_decode3(d);
                    if (P.halOn) he[x] = df_halation_energy_t(lin, halT);
                    if (P.bloomOn) { float3 e = df_bloom_energy_t(lin, bloomT); be[x * 3] = e.x; be[x * 3 + 1] = e.y; be[x * 3 + 2] = e.z; }
                }
                if (P.halOn) halo.accumulateRow(y, he.data());
                if (P.bloomOn) bloom.accumulateRow(y, be.data());
            }
        });
        prof.lap("energy");
        if (P.halOn) halo.blur();
        if (P.bloomOn) bloom.blur();
        prof.lap("blur");
    }

    const float3 tint = df_halation_tint(P.halHue, P.halSat);
    const bool needGrain = (P.grainOn || view == DV_CARD) && P.grainAmt > 0.0f;
    std::shared_ptr<const DFGrainPlates> plates;
    std::unique_ptr<DFGrainResponse> resp;
    if (needGrain) { plates = cache.grainPlates(P.grainSize); resp.reset(new DFGrainResponse(P.grainShadow)); }
    prof.lap("grain plates");
    const int splitX = (int)(P.split * (float)W);
    const float card = P.grainAmt * P.cardGrainScale;

    // ---- per row ----------------------------------------------------------
    dfParallel(H, [&](int y) {
        thread_local DFGrainScratch gs;
        thread_local std::vector<float3> src, dst;
        src.resize(W); dst.resize(W);
        readRow(y, src.data());
        if (needGrain) dfGrainRow(*plates, gs, W, y, P.grainChroma, P.seed);
        const bool grainRow = needGrain;
        for (int x = 0; x < W; x++) {
            const float3 s = src[x];
            if (view == DV_CARD) {                         // grain test card (ignores the picture)
                float u = ((float)x + 0.5f) / (float)W;
                float st;
                if (y < H / 2) st = (u < 0.333f) ? -3.0f : ((u < 0.666f) ? 0.0f : 3.0f);
                else st = u * 12.0f - 6.0f;
                float3 c = df_f3(df_di_from_true_stops(st));
                float3 g = df_f3(0.0f);
                if (grainRow) {
                    float l = (c.x + c.y + c.z) / 3.0f;
                    g = gs.n[x] * (card * 0.030f * (*resp)(df_stops_from_di(l)));
                }
                dst[x] = out(c + g);
                continue;
            }
            const float3 a = grade(s);
            float3 lin = df_f3(0.0f), haloC = df_f3(0.0f), bloomC = df_f3(0.0f), tdi = a;
            if (view == DV_MASK) lin = df_di_decode3(a);
            if (needFx) {
                float hv = P.halOn ? halo.sample(x, y, 0) : 0.0f;
                float3 bv = P.bloomOn ? make_float3(bloom.sample(x, y, 0), bloom.sample(x, y, 1), bloom.sample(x, y, 2)) : df_f3(0.0f);
                if (hv != 0.0f || bv.x != 0.0f || bv.y != 0.0f || bv.z != 0.0f) {   // far from highlights nothing is added
                    if (view != DV_MASK) lin = df_di_decode3(a);
                    haloC = tint * (hv * P.halAmt);
                    bloomC = bv * P.bloomAmt;
                    tdi = df_di_encode3(lin + haloC + bloomC);
                }
            }
            const float3 fdi = film(tdi);
            float3 g = df_f3(0.0f);
            if (P.grainOn && grainRow) {
                float l = (fdi.x + fdi.y + fdi.z) / 3.0f;
                g = gs.n[x] * (P.grainAmt * 0.030f * (*resp)(df_stops_from_di(l)));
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
        writeRow(y, dst.data());
    });
    prof.lap("pixels");
    if (prof.on)
        std::fprintf(stderr, "  [df] exact (no LUT) pixels: grade %.2f%%  film %.2f%%  output %.2f%%  (cells flagged %.1f / %.1f / %.1f %%)\n",
                     100.0 * miss[0] / ((double)W * H), 100.0 * miss[1] / ((double)W * H), 100.0 * miss[2] / ((double)W * H),
                     gradeL ? 100 * gradeL->flagged : 0.f, filmL ? 100 * filmL->flagged : 0.f, outL ? 100 * outL->flagged : 0.f);
}
