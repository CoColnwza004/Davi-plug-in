// GPU render path test: the GPU kernels (df_gpu_kernels.h) against the CPU engine (dfRender).
//   * every OS: the kernels run on the CPU (dfGpuEmulate) - checks the GPU maths
//   * macOS (built with DF_TEST_METAL and df_metal.mm): the same plan on the GPU with Metal,
//     and its speed
// The CPU engine computes the few LUT cells it flags as inaccurate exactly, the GPU always
// interpolates: the test builds the CPU engine with the GPU's LUT rule (DF_LUT_GPU_EMU) so the
// kernels must match it closely, and reports the difference to the exact engine separately.
//   c++ -std=c++14 -O2 -pthread -I../ofx/src -I../dctl/DaviFilm gpu_test.cpp && ./a.out
#ifndef DF_LUT_GPU_EMU
#define DF_LUT_GPU_EMU 1
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "dctl_compat.h"
#include "DaviFilm_Core.h"
#include "df_gpu.h"
#ifdef DF_TEST_METAL
#include "df_metal.h"
#endif

static double nowMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// synthetic DI picture (RGBA, OFX row order: row 0 = bottom): ramps, highlights, saturated colours, noise
static std::vector<float> makePicture(int W, int H) {
    std::vector<float> img((size_t)W * H * 4);
    unsigned s = 12345u;
    auto rnd = [&]() { s = s * 1664525u + 1013904223u; return (float)(s >> 8) / 16777216.0f - 0.5f; };
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float u = (float)x / W, v = (float)y / H;
            float3 lin = make_float3(0.18f * (0.4f + 1.6f * u), 0.18f * (0.5f + v), 0.18f * (1.2f - 0.8f * u * v));
            if (v > 0.75f) {                                                  // saturated hue sweep
                float h = u * 6.2831853f;
                lin = make_float3(0.3f + 0.3f * std::cos(h), 0.3f + 0.3f * std::cos(h - 2.094f), 0.3f + 0.3f * std::cos(h + 2.094f)) * (v * 2.0f);
            }
            float dx = u - 0.7f, dy = v - 0.3f;
            if (dx * dx + dy * dy < 0.002f) lin = lin * 40.0f;                // a lamp
            if (((x / 97) + (y / 61)) % 23 == 0) lin = lin * 12.0f;          // small highlights
            float3 d = df_di_encode3(lin);
            d = d + make_float3(rnd(), rnd(), rnd()) * 0.01f;                  // sensor noise
            float* p = &img[((size_t)y * W + x) * 4];
            p[0] = d.x; p[1] = d.y; p[2] = d.z; p[3] = 0.25f + 0.5f * u;
        }
    return img;
}

static DFPipe basePipe(int W, int stock, int print, int disp) {
    DFPipe P;
    const float expo = 0.2f;
    P.grade.name = "gputest.grade";
    P.grade.fn = [=](float3 c) { return df_di_encode3(df_saturation(df_di_decode3(c) * _exp2f(expo), 1.05f)); };
    P.grade.key = {expo};
    P.film.name = "film";
    P.film.fn = [=](float3 d) { return df_di_encode3(df_negative(df_di_decode3(d), stock, 0, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0)); };
    P.film.key = {(double)stock};
    P.output.name = "print";
    P.output.fn = [=](float3 d) {
        return df_print(df_di_decode3(d), disp, print, 0.0f, make_float3(0, 0, 0), 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0, 0.5f, 0);
    };
    P.output.key = {(double)disp, (double)print};
    P.output.encode = disp;
    P.output.gamut = 1.0f;
    DFStock neg = df_neg_stock(stock);
    P.halOn = true; P.halAmt = 0.35f * neg.halation; P.halRad = 1.2f * df_format_halation_scale(DF_FORMAT_35);
    P.bloomOn = false;
    P.grainOn = true; P.grainAmt = 0.35f * neg.grain * df_format_grain_gain(DF_FORMAT_35);
    P.grainSize = df_format_grain_px(DF_FORMAT_35, neg.grainUm, (float)W);
    P.grainChroma = 0.3f;
    P.seed = 4242;
    return P;
}

struct Case { std::string name; DFPipe P; };

static std::vector<Case> cases(int W) {
    std::vector<Case> c;
    c.push_back({"default (halation + grain)", basePipe(W, 11, 1, DF_DISP_REC709_G24)});
    { DFPipe P = basePipe(W, 11, 1, DF_DISP_REC709_G24); P.bloomOn = true; P.bloomAmt = 0.3f; P.bloomRad = 3.0f; P.bloomThr = 1.5f;
      c.push_back({"+ bloom", P}); }
    { DFPipe P = basePipe(W, 17, 6, DF_DISP_REC709_G24); P.halCore = 0.4f; P.halCoreHue = 20.0f; P.grainRough = make_float3(0.6f, 0.5f, 0.75f);
      c.push_back({"halation core + rough grain", P}); }
    { DFPipe P = basePipe(W, 13, 2, DF_DISP_SRGB); P.weaveX = 0.37f; P.weaveY = -0.61f; P.flicker = 0.004f;
      c.push_back({"gate weave + flicker", P}); }
    { DFPipe P = basePipe(W, 24, 1, DF_DISP_REC709_G24); P.grainChroma = 0.0f; c.push_back({"mono grain", P}); }
    { DFPipe P = basePipe(W, 11, 1, DF_DISP_REC709_G24); P.grainChroma = 1.0f; c.push_back({"full colour grain", P}); }
    { DFPipe P = basePipe(W, 11, 1, DF_DISP_REC709_G24); P.output = DFStage(); P.halAmt = 1.0f; c.push_back({"no output stage (DI out)", P}); }
    { DFPipe P = basePipe(W, 11, 1, DF_DISP_REC709_G24); P.grade = DFStage(); P.film = DFStage(); P.grainOn = false;
      c.push_back({"output only", P}); }
    { DFPipe P = basePipe(W, 33, 11, DF_DISP_REC709_G24);
      P.energySrc.name = "gputest.energy";
      P.energySrc.fn = [](float3 c) { return df_di_encode3(df_di_decode3(c) * 1.3f); };
      P.energySrc.key = {1.3};
      P.bloomOn = true; P.bloomAmt = 0.2f;
      c.push_back({"energy source LUT (RapidGrade)", P}); }
    { DFPipe P = basePipe(W, 11, 1, DF_DISP_REC709_G24); P.halOn = false; P.grainOn = false; c.push_back({"colour only", P}); }
    { DFPipe P = basePipe(W, 11, 1, DF_DISP_REC709_G24); P.residual = true; P.weaveX = 0.3f; P.weaveY = 0.2f; c.push_back({"residual (Texture) + weave", P}); }
    return c;
}

struct Stats { double maxd = 0, mean = 0, over = 0; };
static Stats compare(const std::vector<float>& a, const std::vector<float>& b, int W, int H) {
    Stats s;
    size_t over = 0;
    for (size_t i = 0; i < (size_t)W * H; i++) {
        double m = 0;
        for (int c = 0; c < 4; c++) m = std::max(m, (double)std::fabs(a[i * 4 + c] - b[i * 4 + c]));
        s.maxd = std::max(s.maxd, m);
        s.mean += m;
        if (m > 1.0 / 255.0) over++;
    }
    s.mean /= (double)W * H;
    s.over = 100.0 * over / ((double)W * H);
    return s;
}

int main(int argc, char** argv) {
    int W = 1280, H = 720;
    if (argc > 2) { W = std::atoi(argv[1]); H = std::atoi(argv[2]); }
    const std::vector<float> src = makePicture(W, H);
    DFLutCache cache;
    DFGpuImages im;
    im.W = W; im.H = H; im.sc = 4; im.dc = 4; im.srcRow = W * 4; im.dstRow = W * 4;
    im.dstW = W; im.dstH = H; im.winX1 = W; im.winY1 = H;
    int fails = 0;
#ifdef DF_TEST_METAL
    void* gpu = dfMetalTestOpen();
    if (!gpu) std::printf("NOTE: no Metal device on this machine - GPU run skipped (emulation still tested)\n");
#endif
    for (auto& cs : cases(W)) {
        const DFPipe& P = cs.P;
        // CPU engine
        std::vector<float> cpu((size_t)W * H * 4, -1.0f);
        dfRender(P, cache, W, H,
                 [&](int y, float3* row) {
                     const float* r = &src[(size_t)(H - 1 - y) * W * 4];
                     for (int x = 0; x < W; x++) row[x] = make_float3(r[x * 4], r[x * 4 + 1], r[x * 4 + 2]);
                 },
                 [&](int y, const float3* row) {
                     float* d = &cpu[(size_t)(H - 1 - y) * W * 4];
                     const float* s = &src[(size_t)(H - 1 - y) * W * 4];
                     for (int x = 0; x < W; x++) { d[x * 4] = row[x].x; d[x * 4 + 1] = row[x].y; d[x * 4 + 2] = row[x].z; d[x * 4 + 3] = s[x * 4 + 3]; }
                 });
        // GPU kernels, emulated on the CPU
        DFGpuPlan plan;
        if (!dfGpuPlan(P, cache, im, plan)) { std::printf("FAIL %s: no GPU plan\n", cs.name.c_str()); fails++; continue; }
        std::vector<float> emu((size_t)W * H * 4, -1.0f);
        double t0 = nowMs();
        dfGpuEmulate(plan, src.data(), emu.data());
        double te = nowMs() - t0;
        Stats s = compare(cpu, emu, W, H);
        // the CPU engine with the same LUT rule: only rounding (the CPU's DI tables, sums in another order)
        const bool ok = s.maxd < 5.0e-3 && s.over < 0.01 && s.mean < 1.0e-5;
        std::printf("%s  emulated  %-32s max %.5f  mean %.7f  >1/255 %.4f%%   (%.1f ms)\n", ok ? "ok  " : "FAIL", cs.name.c_str(),
                    s.maxd, s.mean, s.over, te);
        if (!ok) fails++;
#ifdef DF_TEST_METAL
        if (gpu) {
            std::vector<float> met((size_t)W * H * 4, -1.0f);
            double best = 1e30, gms = 1e30;
            bool ran = true;
            for (int k = 0; k < 6 && ran; k++) {
                double g1 = 0, t1 = nowMs();
                ran = dfMetalTestRun(gpu, plan, src.data(), met.data(), W, H, &g1);
                best = std::min(best, nowMs() - t1);
                gms = std::min(gms, g1);
            }
            if (!ran) { std::printf("FAIL metal     %-32s did not run\n", cs.name.c_str()); fails++; continue; }
            Stats g = compare(emu, met, W, H);
            const bool gok = g.maxd < 5.0e-3 && g.over < 0.01 && g.mean < 1.0e-5;
            std::printf("%s  metal     %-32s vs emulated: max %.6f  mean %.7f  >1/255 %.4f%%   (GPU %.2f ms, %.2f ms with copies)\n",
                        gok ? "ok  " : "FAIL", cs.name.c_str(), g.maxd, g.mean, g.over, gms, best);
            if (!gok) fails++;
        }
#endif
    }
#ifdef DF_TEST_METAL
    if (gpu) {
        // speed: the GPU at UHD / HD for each part of the look, and the CPU engine
        const int sizes[2][2] = {{3840, 2160}, {1920, 1080}};
        for (auto& sz : sizes) {
            const int UW = sz[0], UH = sz[1];
            const std::vector<float> usrc = makePicture(UW, UH);
            DFGpuImages ui = im;
            ui.W = UW; ui.H = UH; ui.srcRow = ui.dstRow = UW * 4; ui.dstW = UW; ui.dstH = UH; ui.winX1 = UW; ui.winY1 = UH;
            std::printf("SPEED %4d x %4d  GPU copy only %6.2f ms/frame\n", UW, UH, dfMetalTestSpeed(gpu, nullptr, usrc.data(), UW, UH, 8, 0));
            for (int v = 0; v < 5; v++) {
                DFPipe P = basePipe(UW, 11, 1, DF_DISP_REC709_G24);
                static const char* names[5] = {"colour only", "+ grain", "+ halation", "+ grain + halation (default look)", "+ bloom + halation core (everything)"};
                P.grainOn = v == 1 || v >= 3;
                P.halOn = v >= 2;
                if (v == 4) { P.bloomOn = true; P.bloomAmt = 0.2f; P.halCore = 0.4f; }
                DFGpuPlan plan;
                dfGpuPlan(P, cache, ui, plan);
                std::printf("SPEED %4d x %4d  GPU ms/frame half %6.2f  float %6.2f  float+vec %6.2f  float+vec no fast math %6.2f", UW, UH,
                            dfMetalTestSpeed(gpu, &plan, usrc.data(), UW, UH, 8, 1), dfMetalTestSpeed(gpu, &plan, usrc.data(), UW, UH, 8, 0),
                            dfMetalTestSpeed(gpu, &plan, usrc.data(), UW, UH, 8, 2), dfMetalTestSpeed(gpu, &plan, usrc.data(), UW, UH, 8, 6));
                if (v >= 3) {
                    double cbest = 1e30;
                    for (int k = 0; k < 3; k++) {
                        double t0 = nowMs();
                        dfRender(P, cache, UW, UH, [&](int y, float3* row) { for (int x = 0; x < UW; x++) row[x] = make_float3(usrc[((size_t)y * UW + x) * 4], usrc[((size_t)y * UW + x) * 4 + 1], usrc[((size_t)y * UW + x) * 4 + 2]); },
                                 [&](int, const float3*) {});
                        cbest = std::min(cbest, nowMs() - t0);
                    }
                    std::printf("   CPU engine %6.1f", cbest);
                }
                std::printf("   %s\n", names[v]);
            }
        }
        dfMetalTestClose(gpu);
    }
#endif
    DFThreadPool::get().shutdown();
    std::printf(fails ? "GPU TEST FAILED (%d)\n" : "GPU TEST PASSED\n", fails);
    return fails ? 1 : 0;
}
