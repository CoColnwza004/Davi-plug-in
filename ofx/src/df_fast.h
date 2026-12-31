// =============================================================================
//  df_fast.h  -  CPU speed-ups for the DaviFilm OFX plug-in
//
//    * DFThreadPool : one persistent worker pool (no thread start-up per pass)
//    * DFLut3D      : 3D LUT with tetrahedral interpolation.  A colour-only
//                     chain (that does not depend on the pixel position) is
//                     baked once when its parameters change and then costs a
//                     single lookup per pixel.  Pixels outside the LUT domain
//                     are computed exactly, so nothing is clipped.
//    * DFBlur       : gaussian blur on a reduced-resolution grid for the wide
//                     halation / bloom kernels (box-average down, 3 x box blur,
//                     bilinear up) - same look, a fraction of the work.
//    * df_grain_row : the DCTL df_grain() for a whole row, re-using the noise
//                     lattice between neighbouring pixels (bit-identical
//                     result, several times fewer hashes).
// =============================================================================
#pragma once
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cmath>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "dctl_compat.h"

// hot per-pixel helpers must be inlined (MSVC and gcc do not always do it by themselves)
#if defined(_MSC_VER)
#define DF_INLINE __forceinline
#else
#define DF_INLINE inline __attribute__((always_inline))
#endif

// ---------------------------------------------------------------------------
//  thread pool
// ---------------------------------------------------------------------------
class DFThreadPool {
public:
    static DFThreadPool& get() {
        static DFThreadPool pool;
        return pool;
    }

    // run f(i) for i in [0,n) on all cores; blocks until done.  Re-entrant:
    // concurrent callers (several frames rendering at once) share the pool.
    template <class F>
    void run(int n, F&& f, int grain = 1) {
        if (n <= 0) return;
        if (n <= grain || !start()) { for (int i = 0; i < n; i++) f(i); return; }
        Job job;
        job.n = n; job.grain = std::max(1, grain);
        job.fn = [&f](int i) { f(i); };
        {
            std::lock_guard<std::mutex> lk(m_);
            jobs_.push_back(&job);
        }
        cv_.notify_all();
        work(job);                               // the caller helps
        std::unique_lock<std::mutex> lk(m_);
        doneCv_.wait(lk, [&] { return job.active == 0 && job.next.load() >= job.n; });
        jobs_.erase(std::find(jobs_.begin(), jobs_.end(), &job));
        lk.unlock();
        if (job.error) std::rethrow_exception(job.error);
    }

    // stop the workers (OFX unload action).  The pool restarts by itself if needed.
    void shutdown() {
        std::vector<std::thread> ws;
        {
            std::lock_guard<std::mutex> lk(m_);
            quit_ = true;
            ws.swap(workers_);
        }
        cv_.notify_all();
        for (auto& t : ws) t.join();
        std::lock_guard<std::mutex> lk(m_);
        quit_ = false;
    }

    ~DFThreadPool() {
        // normally already stopped by the unload action; at process exit just let go
        { std::lock_guard<std::mutex> lk(m_); quit_ = true; }
        cv_.notify_all();
        for (auto& t : workers_) {
#ifdef _WIN32
            t.detach();                          // joining under the DLL loader lock can dead-lock
#else
            t.join();
#endif
        }
    }

private:
    struct Job {
        int n = 0, grain = 1;
        std::atomic<int> next{0};
        int active = 0;                          // guarded by m_
        std::function<void(int)> fn;
        std::mutex errM;
        std::exception_ptr error;
    };

    DFThreadPool() = default;

    // start the workers on first use; false = single threaded machine
    bool start() {
        std::lock_guard<std::mutex> lk(m_);
        if (!workers_.empty()) return true;
        if (quit_) return false;
        unsigned hw = std::thread::hardware_concurrency();
        int nt = (int)std::max(1u, std::min(hw == 0 ? 4u : hw, 64u)) - 1;
        for (int i = 0; i < nt; i++) workers_.emplace_back([this] { loop(); });
        return !workers_.empty();
    }

    void work(Job& job) {
        for (;;) {
            int s = job.next.fetch_add(job.grain);
            if (s >= job.n) break;
            int e = std::min(job.n, s + job.grain);
            try {
                for (int i = s; i < e; i++) job.fn(i);
            } catch (...) {                      // never let an exception kill the host:
                std::lock_guard<std::mutex> lk(job.errM);   // hand it to the caller
                if (!job.error) job.error = std::current_exception();
                job.next.store(job.n);           // stop handing out more work
            }
        }
    }

    void loop() {
        std::unique_lock<std::mutex> lk(m_);
        for (;;) {
            // take the job found by the wait itself: 'next' moves without the lock,
            // so asking pending() a second time can already give nullptr
            Job* job = nullptr;
            cv_.wait(lk, [&] { return quit_ || (job = pending()) != nullptr; });
            if (quit_) return;
            job->active++;
            lk.unlock();
            work(*job);
            lk.lock();
            job->active--;
            if (job->active == 0) doneCv_.notify_all();
        }
    }

    Job* pending() {
        for (Job* j : jobs_) if (j->next.load() < j->n) return j;
        return nullptr;
    }

    std::vector<std::thread> workers_;
    std::vector<Job*> jobs_;
    std::mutex m_;
    std::condition_variable cv_, doneCv_;
    bool quit_ = false;
};

template <class F>
inline void dfParallel(int n, F&& f, int grain = 1) { DFThreadPool::get().run(n, std::forward<F>(f), grain); }

// ---------------------------------------------------------------------------
//  3D LUT, tetrahedral interpolation
// ---------------------------------------------------------------------------
struct DFLut3D {
    int n = 0;                 // points per axis
    float lo = 0.0f, hi = 1.0f, scale = 0.0f;
    std::vector<float> d;      // rgb, r fastest
    std::vector<uint8_t> bad;  // per cell: 1 = LUT not accurate here -> compute exactly
    float flagged = 0.0f;      // fraction of cells computed exactly
    float exact = 0.0f;        // fraction of cells whose accuracy had to be tested with the exact function

    // f: the exact colour function.  tol: largest interpolation error accepted
    // (checked at 3 points inside every cell); worse cells use f directly.
    // post: maps values to the units the error is judged in (e.g. display code values)
    template <class F>
    void build(int size, float domainLo, float domainHi, float tol, F&& f) {
        build(size, domainLo, domainHi, tol, f, [](float3 c) { return c; });
    }
    template <class F, class Post>
    void build(int size, float domainLo, float domainHi, float tol, F&& f, Post&& post) {
        n = size; lo = domainLo; hi = domainHi;
        scale = (float)(n - 1) / (hi - lo);
        d.assign((size_t)n * n * n * 3, 0.0f);
        const float step = (hi - lo) / (float)(n - 1);
        dfParallel(n * n, [&](int bg) {
            int g = bg % n, b = bg / n;
            for (int r = 0; r < n; r++) {
                float3 o = f(make_float3(lo + r * step, lo + g * step, lo + b * step));
                if (!std::isfinite(o.x) || !std::isfinite(o.y) || !std::isfinite(o.z)) o = make_float3(0.0f, 0.0f, 0.0f);
                size_t i = (((size_t)b * n + g) * n + r) * 3;
                d[i] = o.x; d[i + 1] = o.y; d[i + 2] = o.z;
            }
        }, 4);
        const int m = n - 1;
        bad.assign((size_t)m * m * m, 0);
        // the grid in the units the error is judged in (post), for the error estimate below
        std::vector<float> pv(d.size());
        dfParallel(n * n, [&](int bg) {
            const size_t i0 = (size_t)bg * n * 3;
            for (int r = 0; r < n; r++) {
                const size_t i = i0 + (size_t)r * 3;
                float3 p = post(make_float3(d[i], d[i + 1], d[i + 2]));
                pv[i] = p.x; pv[i + 1] = p.y; pv[i + 2] = p.z;
            }
        }, 4);
        const size_t dd = 3 + (size_t)n * 3 + (size_t)n * n * 3;   // one step along r / along the cube diagonal
        std::atomic<int> nbad(0), nexact(0);
        dfParallel(m * m, [&](int bg) {
            int g = bg % m, b = bg / m, cnt = 0, ex = 0;
            for (int r = 0; r < m; r++) {
                // test points: the cell centre (largest interpolation error of a smooth function);
                // cells on / next to the grey axis also test 2 points along the diagonal
                static const float pts[3][3] = {{0.5f, 0.5f, 0.5f}, {0.25f, 0.3f, 0.2f}, {0.75f, 0.7f, 0.8f}};
                const int np = (std::abs(r - g) <= 2 && std::abs(g - b) <= 2) ? 3 : 1;
                // Shortcut: the centre lies on the cell diagonal, where the tetrahedral LUT is the straight
                // line between corners 000 and 111.  Its error there is 1/8 of the grid's second difference
                // e along that diagonal for a smooth function, and at most e / 2 for a kink or a step
                // inside the cell.  So where e <= tol the centre is within tol / 2 (smooth: tol / 8) and
                // need not be computed.  Elsewhere - and on the grey axis, at the cube border - it is.
                if (np == 1 && r >= 1 && g >= 1 && b >= 1 && r <= m - 2 && g <= m - 2 && b <= m - 2) {
                    const size_t i = (((size_t)b * n + g) * n + r) * 3;
                    float e = 0.0f;
                    for (int c = 0; c < 3; c++) {
                        const float p0 = pv[i - dd + c], p1 = pv[i + c], p2 = pv[i + dd + c], p3 = pv[i + 2 * dd + c];
                        const float e0 = std::fabs(p0 - 2.0f * p1 + p2), e1 = std::fabs(p1 - 2.0f * p2 + p3);
                        if (!(e0 <= e)) e = e0;                   // (keeps a NaN)
                        if (!(e1 <= e)) e = e1;
                    }
                    if (e <= tol) continue;                       // (NaN: falls through to the exact test)
                }
                ex++;
                bool isBad = false;
                for (int k = 0; k < np && !isBad; k++) {
                    float3 c = make_float3(lo + (r + pts[k][0]) * step, lo + (g + pts[k][1]) * step, lo + (b + pts[k][2]) * step);
                    float3 e = post(f(c)), a = post(apply(c));
                    float err = std::max(std::fabs(e.x - a.x), std::max(std::fabs(e.y - a.y), std::fabs(e.z - a.z)));
                    if (!(err <= tol)) isBad = true;   // also catches NaN / inf
                }
                if (isBad) { bad[((size_t)b * m + g) * m + r] = 1; cnt++; }
            }
            nbad += cnt;
            nexact += ex;
        }, 2);
        exact = (float)nexact.load() / (float)bad.size();
        flagged = (float)nbad.load() / (float)bad.size();
    }

    // LUT value, or false when c is outside the domain or in a cell that must be exact
    DF_INLINE bool lookup(float3 c, float3& out) const {
#ifdef DF_LUT_GPU_EMU
        // test builds only (tests/gpu_test.cpp): the GPU rule - always the LUT, input clamped to the domain
        const float3 k = make_float3(c.x > lo ? (c.x < hi ? c.x : hi) : lo, c.y > lo ? (c.y < hi ? c.y : hi) : lo,
                                     c.z > lo ? (c.z < hi ? c.z : hi) : lo);
        out = apply(k);
        return true;
#endif
        if (!(c.x >= lo && c.x <= hi && c.y >= lo && c.y <= hi && c.z >= lo && c.z <= hi)) return false;
        const float fx = (c.x - lo) * scale, fy = (c.y - lo) * scale, fz = (c.z - lo) * scale;
        int x = std::min((int)fx, n - 2), y = std::min((int)fy, n - 2), z = std::min((int)fz, n - 2);
        if (bad[((size_t)z * (n - 1) + y) * (n - 1) + x]) return false;
        out = interp(x, y, z, fx - x, fy - y, fz - z);
        return true;
    }

    // plain interpolation (c inside the domain)
    DF_INLINE float3 apply(float3 c) const {
        const float fx = (c.x - lo) * scale, fy = (c.y - lo) * scale, fz = (c.z - lo) * scale;
        int x = std::min((int)fx, n - 2), y = std::min((int)fy, n - 2), z = std::min((int)fz, n - 2);
        return interp(x, y, z, fx - x, fy - y, fz - z);
    }

private:
    DF_INLINE float3 interp(int x, int y, int z, float dx, float dy, float dz) const {
        const size_t sx = 3, sy = (size_t)n * 3, sz = (size_t)n * n * 3;
        const float* p = &d[(size_t)z * sz + (size_t)y * sy + (size_t)x * sx];
        // the 6 tetrahedra of the cube: walk from corner 000 along the axis of the largest
        // fraction (a), then the middle one (b), to 111.  Weights from the sorted fractions; no
        // branches (with grain in the picture the tetrahedron changes randomly pixel to pixel).
        // Ties pick any of the tied axes: their weight is 0.
        const float hi = std::max(dx, std::max(dy, dz)), lo = std::min(dx, std::min(dy, dz));
        const float mid = std::max(std::min(dx, dy), std::min(std::max(dx, dy), dz));
        const size_t a = (dx >= dy && dx >= dz) ? sx : (dy >= dz ? sy : sz);
        const size_t l = (dx <= dy && dx <= dz && a != sx) ? sx : ((dy <= dz && a != sy) ? sy : (a != sz ? sz : sy));
        const size_t b = sx + sy + sz - l;
        const float w0 = 1 - hi, w1 = hi - mid, w2 = mid - lo, w3 = lo;
        const float* q = p + sx + sy + sz;
        return make_float3(w0 * p[0] + w1 * p[a] + w2 * p[b] + w3 * q[0],
                           w0 * p[1] + w1 * p[a + 1] + w2 * p[b + 1] + w3 * q[1],
                           w0 * p[2] + w1 * p[a + 2] + w2 * p[b + 2] + w3 * q[2]);
    }
};

// colour function evaluated through a LUT where that is accurate, exactly elsewhere
template <class F>
DF_INLINE float3 dfLutOr(const DFLut3D& L, float3 c, F&& f) {
    float3 o;
    if (L.lookup(c, o)) return o;
    return f(c);
}

// ---------------------------------------------------------------------------
//  blur
// ---------------------------------------------------------------------------
// one box blur pass of radius r along x (rows) or y (columns), C channels interleaved
inline void dfBoxPass(std::vector<float>& buf, std::vector<float>& tmp, int w, int h, int C, int r, bool horizontal) {
    if (r <= 0) return;
    tmp.resize(buf.size());
    const float inv = 1.0f / (float)(2 * r + 1);
    if (horizontal) {
        dfParallel(h, [&](int y) {
            const float* s = &buf[(size_t)y * w * C];
            float* d = &tmp[(size_t)y * w * C];
            for (int c = 0; c < C; c++) {
                float acc = 0.0f;
                for (int i = -r; i <= r; i++) acc += s[std::min(std::max(i, 0), w - 1) * C + c];
                for (int x = 0; x < w; x++) {
                    d[x * C + c] = acc * inv;
                    acc += s[std::min(x + r + 1, w - 1) * C + c] - s[std::max(x - r, 0) * C + c];
                }
            }
        }, 4);
    } else {
        // columns processed as blocks of whole rows: cache friendly running sums
        const int rowLen = w * C, block = 64;
        int nb = (rowLen + block - 1) / block;
        dfParallel(nb, [&](int bi) {
            int c0 = bi * block, c1 = std::min(rowLen, c0 + block), len = c1 - c0;
            float acc[64];
            for (int k = 0; k < len; k++) acc[k] = 0.0f;
            for (int i = -r; i <= r; i++) {
                const float* s = &buf[(size_t)std::min(std::max(i, 0), h - 1) * rowLen + c0];
                for (int k = 0; k < len; k++) acc[k] += s[k];
            }
            for (int y = 0; y < h; y++) {
                float* d = &tmp[(size_t)y * rowLen + c0];
                const float* add = &buf[(size_t)std::min(y + r + 1, h - 1) * rowLen + c0];
                const float* sub = &buf[(size_t)std::max(y - r, 0) * rowLen + c0];
                for (int k = 0; k < len; k++) { d[k] = acc[k] * inv; acc[k] += add[k] - sub[k]; }
            }
        });
    }
    buf.swap(tmp);
}

// gaussian blur approximated by 3 box blurs with matching variance: the box radii
// (false: sigma too small, no blur)
inline bool dfGaussianRadii(float sigma, int r[3]) {
    if (sigma < 0.5f) return false;
    const int n = 3;
    float wIdeal = std::sqrt(12.0f * sigma * sigma / n + 1.0f);
    int wl = (int)std::floor(wIdeal); if (wl % 2 == 0) wl--;
    int wu = wl + 2;
    float mIdeal = (12.0f * sigma * sigma - n * wl * wl - 4.0f * n * wl - 3.0f * n) / (-4.0f * wl - 4.0f);
    int m = (int)std::round(mIdeal);
    for (int i = 0; i < n; i++) r[i] = ((i < m ? wl : wu) - 1) / 2;
    return true;
}
// The border pixels repeat outside the picture (once, before the 3 passes): the same result as one
// pass with the combined kernel, which is what the GPU does (dfBlurKernel)
inline void dfGaussian(std::vector<float>& buf, int w, int h, int C, float sigma) {
    int r[3];
    if (!dfGaussianRadii(sigma, r)) return;
    const int pad = r[0] + r[1] + r[2], pw = w + 2 * pad, ph = h + 2 * pad;
    std::vector<float> big((size_t)pw * ph * C), tmp;
    dfParallel(ph, [&](int y) {
        const float* s = &buf[(size_t)std::min(std::max(y - pad, 0), h - 1) * w * C];
        float* d = &big[(size_t)y * pw * C];
        for (int x = 0; x < pad; x++) for (int c = 0; c < C; c++) d[x * C + c] = s[c];
        std::copy(s, s + (size_t)w * C, d + (size_t)pad * C);
        for (int x = pad + w; x < pw; x++) for (int c = 0; c < C; c++) d[x * C + c] = s[(w - 1) * C + c];
    }, 8);
    for (int i = 0; i < 3; i++) {
        dfBoxPass(big, tmp, pw, ph, C, r[i], true);
        dfBoxPass(big, tmp, pw, ph, C, r[i], false);
    }
    dfParallel(h, [&](int y) {
        const float* s = &big[((size_t)(y + pad) * pw + pad) * C];
        std::copy(s, s + (size_t)w * C, &buf[(size_t)y * w * C]);
    }, 8);
}

// Wide gaussian on a reduced grid.  The caller fills the grid with
// accumulate(); blur(); then reads it back with sample() at full resolution.
struct DFBlurGrid {
    int W = 0, H = 0;          // full resolution
    int f = 1;                 // reduction factor
    int w = 0, h = 0, C = 1;   // grid size, channels
    std::vector<float> g;

    // sigma in full resolution pixels
    // reduction factor that keeps >= ~3 grid pixels of sigma (smooth bilinear read-back)
    static int factorFor(float sigma) { return std::max(1, std::min(16, (int)std::floor(sigma / 3.0f))); }
    void init(int fullW, int fullH, int channels, float sigma, int factor = 0) {
        W = fullW; H = fullH; C = channels;
        f = factor > 0 ? factor : factorFor(sigma);
        w = (W + f - 1) / f; h = (H + f - 1) / f;
        g.assign((size_t)w * h * C, 0.0f);
        sigma_ = sigma;
        x0_.resize(W); tx_.resize(W);
        for (int x = 0; x < W; x++) {
            float gx = ((float)x + 0.5f) / (float)f - 0.5f;
            gx = std::min(std::max(gx, 0.0f), (float)(w - 1));
            x0_[x] = std::min((int)gx, w - 2 < 0 ? 0 : w - 2);
            tx_[x] = gx - x0_[x];
        }
    }
    // add the values of one full-res row (C floats per pixel) into the grid
    // rows of one grid line must be added by the same thread
    void accumulateRow(int y, const float* vals) {
        float* d = &g[(size_t)(y / f) * w * C];
        for (int gx = 0; gx < w; gx++) {                 // grid cell by grid cell (no division per pixel)
            const int x0 = gx * f, x1 = std::min(W, x0 + f);
            for (int c = 0; c < C; c++) {
                float a = 0.0f;
                for (int x = x0; x < x1; x++) a += vals[x * C + c];
                d[gx * C + c] += a;
            }
        }
    }
    void blur() {
        // normalise the box sums (edge cells hold fewer pixels)
        dfParallel(h, [&](int gy) {
            int ny = std::min(f, H - gy * f);
            for (int gx = 0; gx < w; gx++) {
                int nx = std::min(f, W - gx * f);
                float inv = 1.0f / (float)(nx * ny);
                for (int c = 0; c < C; c++) g[((size_t)gy * w + gx) * C + c] *= inv;
            }
        }, 8);
        dfGaussian(g, w, h, C, gridSigma(sigma_, f));
    }
    // box-down + bilinear-up add ~f^2/6 of variance: take it off the blur (sigma in grid cells)
    static float gridSigma(float sigma, int f) {
        float s2 = sigma * sigma - (f > 1 ? (float)(f * f) / 6.0f : 0.0f);
        return std::sqrt(std::max(s2, 0.0f)) / (float)f;
    }
    // bilinear read-back of a whole full resolution row y into out (W * C floats).
    // false (and out untouched) when the row receives nothing - far from highlights
    bool sampleRow(int y, float* out, std::vector<float>& tmp) const {
        float gy = ((float)y + 0.5f) / (float)f - 0.5f;
        gy = std::min(std::max(gy, 0.0f), (float)(h - 1));
        int y0 = std::min((int)gy, h - 2 < 0 ? 0 : h - 2), y1 = std::min(y0 + 1, h - 1);
        const float ty = gy - y0;
        const size_t n = (size_t)w * C;
        tmp.resize(n);
        const float* r0 = &g[(size_t)y0 * n];
        const float* r1 = &g[(size_t)y1 * n];
        float any = 0.0f;
        for (size_t i = 0; i < n; i++) { float v = r0[i] * (1 - ty) + r1[i] * ty; tmp[i] = v; any += std::fabs(v); }
        if (!(any > 0.0f)) return false;
        if (C == 1) {                                     // (halation: one channel, the common case)
            const float* t = tmp.data();
            const int* x0 = x0_.data();
            const float* tx = tx_.data();
            const int last = w - 1;
            for (int x = 0; x < W; x++) {
                const int a = x0[x], b = a < last ? a + 1 : last;
                out[x] = t[a] + (t[b] - t[a]) * tx[x];
            }
            return true;
        }
        for (int x = 0; x < W; x++) {
            const int x0 = x0_[x], x1 = std::min(x0 + 1, w - 1);
            const float tx = tx_[x];
            for (int c = 0; c < C; c++) out[x * C + c] = tmp[x0 * C + c] * (1 - tx) + tmp[x1 * C + c] * tx;
        }
        return true;
    }

    // bilinear read-back at full resolution pixel (x,y), channel c
    float sample(int x, int y, int c) const {
        float gx = ((float)x + 0.5f) / (float)f - 0.5f, gy = ((float)y + 0.5f) / (float)f - 0.5f;
        gx = std::min(std::max(gx, 0.0f), (float)(w - 1));
        gy = std::min(std::max(gy, 0.0f), (float)(h - 1));
        int x0 = std::min((int)gx, w - 2 < 0 ? 0 : w - 2), y0 = std::min((int)gy, h - 2 < 0 ? 0 : h - 2);
        int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
        float tx = gx - x0, ty = gy - y0;
        auto at = [&](int xx, int yy) { return g[((size_t)yy * w + xx) * C + c]; };
        return (at(x0, y0) * (1 - tx) + at(x1, y0) * tx) * (1 - ty) + (at(x0, y1) * (1 - tx) + at(x1, y1) * tx) * ty;
    }

private:
    float sigma_ = 0.0f;
    std::vector<int> x0_;      // read-back: left grid column and weight per full resolution x
    std::vector<float> tx_;
};
