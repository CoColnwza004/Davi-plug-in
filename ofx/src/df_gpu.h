// =============================================================================
//  df_gpu.h  -  GPU render plan for the DaviFilm engine
//
//  dfGpuPlan() prepares everything one frame needs on the GPU from a DFPipe:
//  the colour LUTs (shared with the CPU engine's LUT cache), the display and
//  grain tables, the grain plates, the blur grids and every scalar of the
//  frame (DFKParams).  df_metal.mm runs the plan with Metal; dfGpuEmulate()
//  runs the very same kernel functions on the CPU (tests, and other OSes).
//
//  Only the normal view runs on the GPU; the measuring / split views use the
//  CPU engine.  On the GPU every colour stage is its LUT (the CPU engine
//  computes the few LUT cells it flags as inaccurate exactly).
// =============================================================================
#pragma once
#include <memory>
#include <vector>

#include "df_engine.h"
#ifndef __METAL_VERSION__
using std::max;
using std::min;
#endif
#include "df_gpu_kernels.h"

struct DFGpuPlan {
    DFKParams p;
    std::shared_ptr<const DFLut3D> lut[4];         // grade, energy source, film, output
    const float* enc = nullptr;                    // display table (DFEncoder), DFEncoder::kTableSize floats
    std::vector<float> resp;                       // grain response table, DFK_RESP_N + 2 floats
    std::shared_ptr<const DFGrainPlates> plates;
    int blurN[3] = {0, 0, 0};                      // box blur passes per grid (0 = no blur)
    int blurR[3][3] = {{0}};
};

// the buffer layout of one frame: source / destination images in host memory or GPU buffers
// (rows bottom-up as OFX images; strides in floats)
struct DFGpuImages {
    int W = 0, H = 0, sc = 4, dc = 4, srcRow = 0, dstRow = 0;
    int dstX0 = 0, dstY0 = 0, dstW = 0, dstH = 0;      // relative to the source bounds
    int winX0 = 0, winY0 = 0, winX1 = 0, winY1 = 0;    // render window, relative to the source bounds
};

// false: this pipe / view has to run on the CPU engine
inline bool dfGpuPlan(const DFPipe& P, DFLutCache& cache, const DFGpuImages& im, DFGpuPlan& plan) {
    if (P.view != DV_FINAL || im.W <= 0 || im.H <= 0) return false;
    if (im.sc < 3 || im.dc < 3) return false;
    const int W = im.W, H = im.H;
    DFKParams& p = plan.p;
    p = DFKParams();
    p.W = W; p.H = H; p.sc = im.sc; p.dc = im.dc; p.srcRow = im.srcRow; p.dstRow = im.dstRow;
    p.dstX0 = im.dstX0; p.dstY0 = im.dstY0; p.dstW = im.dstW; p.dstH = im.dstH;
    p.winX0 = im.winX0; p.winY0 = im.winY0; p.winX1 = im.winX1; p.winY1 = im.winY1;
    // gate weave, flicker
    p.weave = ((P.weaveX != 0.0f || P.weaveY != 0.0f) && W > 2 && H > 2) ? 1 : 0;
    p.weaveSX = (int)std::floor(P.weaveX);
    p.weaveTX = P.weaveX - (float)p.weaveSX;
    p.weaveY = P.weaveY;
    p.flicker = P.flicker;
    // colour stages (same cache tags as dfRender: the LUTs are shared)
    const bool needFx = P.halOn || P.bloomOn;
    if (P.grade) plan.lut[0] = cache.get(0, P.grade);
    if (needFx && P.energySrc) plan.lut[1] = cache.get(1, P.energySrc);
    if (P.film) plan.lut[2] = cache.get(2, P.film);
    if (P.output) plan.lut[3] = cache.get(3, P.output);
    for (int k = 0; k < 4; k++) {
        const DFLut3D* L = plan.lut[k].get();
        p.lutOn[k] = L ? 1 : 0;
        p.lutN[k] = L ? L->n : 2;
        p.lutLo[k] = L ? L->lo : 0.0f;
        p.lutHi[k] = L ? L->hi : 1.0f;
        p.lutScale[k] = L ? L->scale : 1.0f;
    }
    if (plan.lut[3] && P.output.encode >= 0) {
        p.encOn = 1;
        p.gamut = P.output.gamut;
        plan.enc = DFEncoder::tableFor(P.output.encode);
    }
    // halation / bloom
    const DFFxGeom geo = dfFxGeom(P, W);
    p.graded = (needFx && !plan.lut[1]) ? 1 : 0;
    const float sig[3] = {geo.sh, geo.sh * 0.3f, geo.sb};
    const bool on[3] = {geo.hal, geo.core, geo.bloom};
    const int fac[3] = {geo.f, geo.fc, geo.f};
    for (int k = 0; k < 3; k++) {
        p.gridOn[k] = on[k] ? 1 : 0;
        p.gridF[k] = on[k] ? fac[k] : 1;
        p.gridC[k] = k == 2 ? 3 : 1;
        p.gridW[k] = on[k] ? (W + fac[k] - 1) / fac[k] : 1;
        p.gridH[k] = on[k] ? (H + fac[k] - 1) / fac[k] : 1;
        plan.blurN[k] = 0;
        int r[3];
        if (on[k] && dfGaussianRadii(DFBlurGrid::gridSigma(sig[k], fac[k]), r)) {
            plan.blurN[k] = 3;
            for (int i = 0; i < 3; i++) plan.blurR[k][i] = r[i];
        }
    }
    const float halT = df_halation_threshold(P.halThr), bloomT = df_halation_threshold(P.bloomThr);
    float eLin = 1.0e30f;
    if (P.halOn) eLin = std::min(eLin, halT * 0.5f);
    if (P.bloomOn) eLin = std::min(eLin, bloomT);
    p.eDI = needFx ? df_di_encode(eLin) - 1.0e-4f : 1.0e30f;
    p.halT = halT; p.bloomT = bloomT;
    const float3 tint = df_halation_tint(P.halHue, P.halSat) * (1.0f - (geo.core ? P.halCore : 0.0f));
    const float3 tintCore = df_halation_tint(P.halHue + P.halCoreHue, P.halSat * 0.85f) * (geo.core ? P.halCore : 0.0f);
    p.tintR = tint.x; p.tintG = tint.y; p.tintB = tint.z;
    p.coreR = tintCore.x; p.coreG = tintCore.y; p.coreB = tintCore.z;
    p.halAmt = P.halAmt; p.bloomAmt = P.bloomAmt;
    // grain
    p.grainOn = (P.grainOn && P.grainAmt > 0.0f) ? 1 : 0;
    if (p.grainOn) {
        plan.plates = cache.grainPlates(P.grainSize);
        const DFGrainResponse resp(P.grainShadow);
        plan.resp.assign(resp.data(), resp.data() + DFK_RESP_N + 2);
        p.grainK = P.grainAmt * 0.030f;
        p.chroma = P.grainChroma;
        p.grainMode = P.grainChroma <= 0.0f ? 0 : (P.grainChroma >= 1.0f ? 1 : 2);
        // colour layer of each plate slot (dfGrainRow): 0 mono (rough.x alone, rough.y mixed in), 1-3 r g b
        const float rough[4] = {p.grainMode == 0 ? P.grainRough.x : P.grainRough.y, P.grainRough.x, P.grainRough.y, P.grainRough.z};
        for (int s = 0; s < 4; s++) {
            int ayo, byo;
            DFGrainPlates::offsets((unsigned)P.seed, s, p.axo[s], ayo, p.bxo[s], byo);
            p.ayo = ayo; p.byo = byo;                      // (the same for every slot)
            DFGrainPlates::weights(rough[s], p.wa[s], p.wb[s], p.gk[s]);
        }
    }
    return true;
}

// The plan run on the CPU with the kernel functions themselves (same passes, same order as the GPU).
// src / dst: the image buffers as described by the plan's DFGpuImages.
inline void dfGpuEmulate(const DFGpuPlan& plan, const float* src, float* dst) {
    const DFKParams& p = plan.p;
    const int W = p.W, H = p.H;
    static const float zero[4] = {0, 0, 0, 0};
    auto lut = [&](int k) { return plan.lut[k] ? plan.lut[k]->d.data() : zero; };
    std::vector<float> G;
    if (p.graded) {
        G.resize((size_t)W * H * 3);
        dfParallel(H, [&](int y) { for (int x = 0; x < W; x++) dfk_grade_px(p, src, lut(0), G.data(), x, y); });
    }
    std::vector<float> grid[3], tmp;
    for (int k = 0; k < 3; k++) {
        if (!p.gridOn[k]) { grid[k].assign(4, 0.0f); continue; }
        const int w = p.gridW[k], h = p.gridH[k], C = p.gridC[k];
        grid[k].assign((size_t)w * h * C, 0.0f);
        dfParallel(h, [&](int gy) { for (int gx = 0; gx < w; gx++) dfk_energy_cell(p, k, src, G.empty() ? zero : G.data(), lut(1), grid[k].data(), gx, gy); });
        tmp.resize(grid[k].size());
        for (int i = 0; i < plan.blurN[k]; i++) {
            const int r = plan.blurR[k][i];
            if (r <= 0) continue;
            dfParallel(h * C, [&](int j) { dfk_box_row(w, C, r, grid[k].data(), tmp.data(), j / C, j % C); });
            grid[k].swap(tmp);
            dfParallel(w * C, [&](int j) { dfk_box_col(w, h, C, r, grid[k].data(), tmp.data(), j); });
            grid[k].swap(tmp);
        }
    }
    const float* plA = plan.plates ? plan.plates->plateA() : zero;
    const float* plB = plan.plates ? plan.plates->plateB() : zero;
    dfParallel(H, [&](int y) {
        for (int x = 0; x < W; x++)
            dfk_final_px(p, src, dst, G.empty() ? zero : G.data(), lut(0), lut(2), lut(3), plan.enc ? plan.enc : zero,
                         plan.resp.empty() ? zero : plan.resp.data(), plA, plB, grid[0].data(), grid[1].data(), grid[2].data(), x, y);
    });
}
