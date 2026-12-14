// Engine speed benchmark without an OFX host: renders the All-in-One default look
// (grade, film negative, halation, bloom, grain, print) on a synthetic picture and
// prints milliseconds per frame.  Built and run by CI on every OS, so the speed of
// each compiler (MSVC, clang, gcc) can be compared on the same pipeline.
//   c++ -std=c++14 -O3 -pthread -I../ofx/src -I../dctl/DaviFilm engine_bench.cpp && ./a.out
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "dctl_compat.h"
#include "DaviFilm_Core.h"
#include "df_engine.h"

static double nowMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// synthetic DI picture: smooth colour ramps, a darker half, a few bright highlights
static std::vector<float3> makePicture(int W, int H) {
    std::vector<float3> img((size_t)W * H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float u = (float)x / W, v = (float)y / H;
            float3 lin = make_float3(0.18f * (0.4f + 1.6f * u), 0.18f * (0.5f + v), 0.18f * (1.2f - 0.8f * u * v));
            float dx = u - 0.7f, dy = v - 0.3f;
            if (dx * dx + dy * dy < 0.002f) lin = lin * 40.0f;            // a lamp
            if (((x / 97) + (y / 61)) % 23 == 0) lin = lin * 12.0f;        // small highlights
            img[(size_t)y * W + x] = df_di_encode3(lin);
        }
    return img;
}

static DFPipe defaultPipe(int W) {
    DFPipe P;
    const float expo = 0.0f, con = 1.0f;
    P.grade.name = "bench.grade";
    P.grade.fn = [=](float3 c) { return df_di_encode3(df_saturation(df_di_decode3(c) * _exp2f(expo), 1.05f)); };
    P.grade.key = {expo, con};
    const int stock = 11, print = 1, disp = DF_DISP_REC709_G24;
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
    P.bloomOn = true; P.bloomAmt = 0.0f; P.bloomRad = 3.0f;
    P.bloomOn = false;
    P.grainOn = true; P.grainAmt = 0.35f * neg.grain * df_format_grain_gain(DF_FORMAT_35);
    P.grainSize = df_format_grain_px(DF_FORMAT_35, neg.grainUm, (float)W);
    P.grainChroma = 0.3f;
    return P;
}

// optional real picture: a PFM file (DaVinci Intermediate / DWG), resized to W x H (nearest)
static std::vector<float3> g_pfm;
static int g_pw = 0, g_ph = 0;
static bool readPFM(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    char t[3] = {0};
    float scale = 0;
    if (std::fscanf(f, "%2s %d %d %f", t, &g_pw, &g_ph, &scale) != 4 || std::strcmp(t, "PF")) { std::fclose(f); return false; }
    std::fgetc(f);
    g_pfm.resize((size_t)g_pw * g_ph);
    for (int y = g_ph - 1; y >= 0; y--) {                       // PFM rows go bottom to top
        if (std::fread(&g_pfm[(size_t)y * g_pw], sizeof(float3), g_pw, f) != (size_t)g_pw) { std::fclose(f); return false; }
    }
    std::fclose(f);
    return true;
}
static std::vector<float3> picture(int W, int H) {
    if (g_pfm.empty()) return makePicture(W, H);
    std::vector<float3> img((size_t)W * H);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) img[(size_t)y * W + x] = g_pfm[(size_t)(y * g_ph / H) * g_pw + (x * g_pw / W)];
    return img;
}

static void bench(const char* label, int W, int H, int frames, bool bloom) {
    std::vector<float3> src = picture(W, H), dst((size_t)W * H);
    DFLutCache cache;
    double first = 0, sum = 0;
    std::vector<double> times;
    for (int k = 0; k < frames; k++) {
        DFPipe P = defaultPipe(W);
        if (bloom) { P.bloomOn = true; P.bloomAmt = 0.25f; }
        if (std::getenv("NOHAL")) P.halOn = false;
        if (std::getenv("NOGRAIN")) P.grainOn = false;
        if (std::getenv("NOFILM")) P.film = DFStage();
        if (std::getenv("NOOUT")) P.output = DFStage();
        P.seed = k * 7919;
        double t0 = nowMs();
        dfRender(P, cache, W, H,
                 [&](int y, float3* row) { std::memcpy(row, &src[(size_t)y * W], sizeof(float3) * W); },
                 [&](int y, const float3* row) { std::memcpy(&dst[(size_t)y * W], row, sizeof(float3) * W); });
        double ms = nowMs() - t0;
        if (k == 0) first = ms; else times.push_back(ms);
    }
    std::sort(times.begin(), times.end());
    for (size_t i = 0; i < dst.size(); i += 997) sum += dst[i].x + dst[i].y + dst[i].z;
    std::printf("%-22s %4dx%-4d  first frame %7.1f ms (builds the LUTs)   then %6.1f ms/frame (best)  [check %.4f]\n",
                label, W, H, first, times[0], sum);
}

int main(int argc, char** argv) {
    int frames = argc > 1 ? std::max(2, std::atoi(argv[1])) : 8;
    if (argc > 2 && !readPFM(argv[2])) { std::fprintf(stderr, "cannot read %s\n", argv[2]); return 1; }
    std::printf("threads: %u\n", std::thread::hardware_concurrency());
    bench("default look", 1920, 1080, frames, false);
    bench("default look + bloom", 1920, 1080, frames, true);
    bench("default look", 3840, 2160, std::max(2, frames / 2), false);
    DFThreadPool::get().shutdown();
    return 0;
}
