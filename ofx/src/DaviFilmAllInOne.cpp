// =============================================================================
//  DaviFilm All-in-One  -  every DaviFilm tool in ONE OFX node
//
//    Input (camera log) -> White Balance -> Contrast -> RGB Mixer ->
//    Color Separation -> Tone -> Film Stock -> Halation -> Bloom -> Grain ->
//    Output (display) -> View / Inspector (false colour, greyscale, ...)
//
//  Same maths as the node-by-node PowerGrade (DCTL nodes 01..09), rendered
//  in one pass by the DaviFilm engine.  Every section can be switched off.
// =============================================================================
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"

#include "dctl_compat.h"
#include "DaviFilm_Core.h"
#include "df_engine.h"
#include "DaviFilmOFX.h"

namespace {

enum Param {
    VIEW, SPLIT, BOOST, LEGEND, ZEBRA_HI, ZEBRA_LO,
    CAMERA, EXPOSURE,
    WB_ON, TEMP, TINT, GAIN_R, GAIN_G, GAIN_B,
    CON_ON, CONTRAST, PIVOT, SHADOWS, HIGHLIGHTS, BLACK_POINT, ROLLOFF, CON_MODE,
    MIX_ON, M_RR, M_RG, M_RB, M_GR, M_GG, M_GB, M_BR, M_BG, M_BB, PRESERVE,
    OFF_R, OFF_G, OFF_B, CON_R, CON_G, CON_B, MONO,
    SEP_ON, S_RH, S_RS, S_RL, S_YH, S_YS, S_YL, S_GH, S_GS, S_GL, S_CH, S_CS, S_CL,
    S_BH, S_BS, S_BL, S_MH, S_MS, S_ML, GLOBAL_SAT,
    TONE_ON, SH_HUE, SH_AMT, MID_HUE, MID_AMT, HI_HUE, HI_AMT, BALANCE, FADE, TONE_SAT, VIBRANCE, DENSITY,
    FILM_ON, STOCK, STRENGTH, FILM_EXPO, FILM_CON, FILM_SAT, WARMTH,
    HAL_ON, HAL_AMT, HAL_RAD, HAL_THR, HAL_HUE, HAL_SAT,
    BLOOM_ON, BLOOM_AMT, BLOOM_RAD, BLOOM_THR,
    GRAIN_ON, GRAIN_AMT, GRAIN_SIZE, GRAIN_COLOR, GRAIN_SHADOW, GRAIN_SEED, GRAIN_ANIMATE,
    OUT_ON, DISPLAY, CURVE, OUT_CON, MID_GREY, TOE, WHITE, OUT_SAT, HUE_PRESERVE, GAMUT,
    PARAM_COUNT
};

enum Group { G_VIEW, G_INPUT, G_WB, G_CON, G_MIX, G_SEP, G_TONE, G_FILM, G_HAL, G_BLOOM, G_GRAIN, G_OUT, G_COUNT };

const char* kGroupNames[G_COUNT][3] = {   // id, label, open by default
    {"grpView", "View / Inspector", "1"}, {"grpInput", "1. Input  (camera log)", "1"},
    {"grpWB", "2. White Balance", "0"}, {"grpContrast", "3. Contrast", "0"}, {"grpMixer", "4. RGB Mixer", "0"},
    {"grpSep", "5. Color Separation", "0"}, {"grpTone", "6. Tone", "0"}, {"grpFilm", "7. Film Stock", "1"},
    {"grpHal", "8. Halation", "1"}, {"grpBloom", "9. Bloom", "0"}, {"grpGrain", "10. Grain", "1"},
    {"grpOutput", "11. Output  (display)", "0"},
};

struct Def {
    Param id; const char* name; const char* label; char type;   // d double, i int, b bool, c choice
    double def, lo, hi; int group; const char* options; const char* hint;
};

#define CAMS "DaVinci Intermediate - DWG|ARRI LogC3 - AWG3|ARRI LogC4 - AWG4|Sony S-Log3 - S-Gamut3.Cine|Sony S-Log3 - S-Gamut3|" \
             "Panasonic V-Log - V-Gamut|Canon Log3 - Cinema Gamut|Fujifilm F-Log - F-Gamut|Fujifilm F-Log2 - F-Gamut|" \
             "Apple Log - Rec.2020|Nikon N-Log - Rec.2020|Blackmagic Film Gen5|RED Log3G10 - RWG|Rec.709 - Video"
#define STOCKS "Clean Neutral|DV-250D Daylight|DV-500T Tungsten Cine|DV-400 Portrait|DV-200 Golden|DV-100 Slide|" \
               "DV-800 Night|Bleach Bypass|Cross Process|DV-400 Mono BW"
#define VIEWS "Final|Split Before-After|Halation Only|Bloom Only|Grain Only|Grain Test Card|Difference (film FX)|" \
              "Halation Mask|Look Without Halation-Bloom-Grain|False Color IRE|False Color Stops|Greyscale Luma|" \
              "Greyscale Zones|Zebra|Clipping Check|Red Channel|Green Channel|Blue Channel|Saturation Map"

const Def kDefs[PARAM_COUNT] = {
    {VIEW, "view", "View", 'c', 0, 0, 0, G_VIEW, VIEWS,
     "What you see.  Final = the grade.  The other views show what halation, bloom and grain do, "
     "or analyse the picture (false colour, greyscale, zebra ...).  Set back to Final before rendering."},
    {SPLIT, "split", "Split Position", 'd', 0.5, 0, 1, G_VIEW, nullptr, "Split view: left = grade without film effects, right = final."},
    {BOOST, "viewBoost", "View Boost", 'd', 2, 1, 10, G_VIEW, nullptr, "Makes halation / bloom / grain views easier to see."},
    {LEGEND, "legend", "Show Legend", 'b', 1, 0, 1, G_VIEW, nullptr, "Colour legend at the bottom of false colour views."},
    {ZEBRA_HI, "zebraHi", "Zebra High IRE", 'd', 95, 50, 100, G_VIEW, nullptr, nullptr},
    {ZEBRA_LO, "zebraLo", "Zebra Low IRE", 'd', 3, 0, 20, G_VIEW, nullptr, nullptr},

    {CAMERA, "camera", "Camera Log", 'c', 1, 0, 0, G_INPUT, CAMS, "Log curve + gamut of the footage (set the clip to no colour conversion)."},
    {EXPOSURE, "exposure", "Exposure Stops", 'd', 0, -4, 4, G_INPUT, nullptr, nullptr},

    {WB_ON, "wbOn", "Enable White Balance", 'b', 1, 0, 1, G_WB, nullptr, nullptr},
    {TEMP, "temp", "Temperature Warm", 'd', 0, -100, 100, G_WB, nullptr, "+ warmer, - cooler (CAT02 along the Planckian locus)."},
    {TINT, "tint", "Tint Magenta", 'd', 0, -100, 100, G_WB, nullptr, "+ magenta, - green."},
    {GAIN_R, "gainR", "Red Gain", 'd', 1, 0.5, 1.5, G_WB, nullptr, nullptr},
    {GAIN_G, "gainG", "Green Gain", 'd', 1, 0.5, 1.5, G_WB, nullptr, nullptr},
    {GAIN_B, "gainB", "Blue Gain", 'd', 1, 0.5, 1.5, G_WB, nullptr, nullptr},

    {CON_ON, "conOn", "Enable Contrast", 'b', 1, 0, 1, G_CON, nullptr, nullptr},
    {CONTRAST, "contrast", "Contrast", 'd', 1, 0.3, 2.5, G_CON, nullptr, nullptr},
    {PIVOT, "pivot", "Pivot", 'd', 0.336, 0.1, 0.7, G_CON, nullptr, "0.336 = 18% grey."},
    {SHADOWS, "shadows", "Shadows Stops", 'd', 0, -2, 2, G_CON, nullptr, nullptr},
    {HIGHLIGHTS, "highlights", "Highlights Stops", 'd', 0, -2, 2, G_CON, nullptr, nullptr},
    {BLACK_POINT, "blackPoint", "Black Point", 'd', 0, -1, 1, G_CON, nullptr, nullptr},
    {ROLLOFF, "rolloff", "Highlight Rolloff", 'd', 0, 0, 1, G_CON, nullptr, nullptr},
    {CON_MODE, "contrastMode", "Contrast Mode", 'c', 0, 0, 0, G_CON, "Per Channel - Film|Luminance Only", nullptr},

    {MIX_ON, "mixOn", "Enable RGB Mixer", 'b', 1, 0, 1, G_MIX, nullptr, nullptr},
    {M_RR, "mixRR", "Red from Red", 'd', 1, -1, 2, G_MIX, nullptr, nullptr},
    {M_RG, "mixRG", "Red from Green", 'd', 0, -1, 2, G_MIX, nullptr, nullptr},
    {M_RB, "mixRB", "Red from Blue", 'd', 0, -1, 2, G_MIX, nullptr, nullptr},
    {M_GR, "mixGR", "Green from Red", 'd', 0, -1, 2, G_MIX, nullptr, nullptr},
    {M_GG, "mixGG", "Green from Green", 'd', 1, -1, 2, G_MIX, nullptr, nullptr},
    {M_GB, "mixGB", "Green from Blue", 'd', 0, -1, 2, G_MIX, nullptr, nullptr},
    {M_BR, "mixBR", "Blue from Red", 'd', 0, -1, 2, G_MIX, nullptr, nullptr},
    {M_BG, "mixBG", "Blue from Green", 'd', 0, -1, 2, G_MIX, nullptr, nullptr},
    {M_BB, "mixBB", "Blue from Blue", 'd', 1, -1, 2, G_MIX, nullptr, nullptr},
    {PRESERVE, "mixPreserve", "Preserve Brightness", 'b', 1, 0, 1, G_MIX, nullptr, nullptr},
    {OFF_R, "offR", "Red Offset", 'd', 0, -0.1, 0.1, G_MIX, nullptr, nullptr},
    {OFF_G, "offG", "Green Offset", 'd', 0, -0.1, 0.1, G_MIX, nullptr, nullptr},
    {OFF_B, "offB", "Blue Offset", 'd', 0, -0.1, 0.1, G_MIX, nullptr, nullptr},
    {CON_R, "conR", "Red Contrast", 'd', 1, 0.5, 1.5, G_MIX, nullptr, nullptr},
    {CON_G, "conG", "Green Contrast", 'd', 1, 0.5, 1.5, G_MIX, nullptr, nullptr},
    {CON_B, "conB", "Blue Contrast", 'd', 1, 0.5, 1.5, G_MIX, nullptr, nullptr},
    {MONO, "mono", "Monochrome", 'b', 0, 0, 1, G_MIX, nullptr, nullptr},

    {SEP_ON, "sepOn", "Enable Color Separation", 'b', 1, 0, 1, G_SEP, nullptr, nullptr},
    {S_RH, "sepRH", "Red Hue", 'd', 0, -30, 30, G_SEP, nullptr, nullptr},
    {S_RS, "sepRS", "Red Sat", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_RL, "sepRL", "Red Lum", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_YH, "sepYH", "Yellow Skin Hue", 'd', 0, -30, 30, G_SEP, nullptr, nullptr},
    {S_YS, "sepYS", "Yellow Skin Sat", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_YL, "sepYL", "Yellow Skin Lum", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_GH, "sepGH", "Green Hue", 'd', 0, -30, 30, G_SEP, nullptr, nullptr},
    {S_GS, "sepGS", "Green Sat", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_GL, "sepGL", "Green Lum", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_CH, "sepCH", "Cyan Hue", 'd', 0, -30, 30, G_SEP, nullptr, nullptr},
    {S_CS, "sepCS", "Cyan Sat", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_CL, "sepCL", "Cyan Lum", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_BH, "sepBH", "Blue Hue", 'd', 0, -30, 30, G_SEP, nullptr, nullptr},
    {S_BS, "sepBS", "Blue Sat", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_BL, "sepBL", "Blue Lum", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_MH, "sepMH", "Magenta Hue", 'd', 0, -30, 30, G_SEP, nullptr, nullptr},
    {S_MS, "sepMS", "Magenta Sat", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {S_ML, "sepML", "Magenta Lum", 'd', 0, -1, 1, G_SEP, nullptr, nullptr},
    {GLOBAL_SAT, "sepGlobalSat", "Global Saturation", 'd', 1, 0, 2, G_SEP, nullptr, nullptr},

    {TONE_ON, "toneOn", "Enable Tone", 'b', 1, 0, 1, G_TONE, nullptr, nullptr},
    {SH_HUE, "shHue", "Shadow Hue", 'd', 190, 0, 360, G_TONE, nullptr, "0 red, 60 yellow, 120 green, 180 cyan, 240 blue, 300 magenta."},
    {SH_AMT, "shAmt", "Shadow Amount", 'd', 0, 0, 1, G_TONE, nullptr, nullptr},
    {MID_HUE, "midHue", "Midtone Hue", 'd', 30, 0, 360, G_TONE, nullptr, nullptr},
    {MID_AMT, "midAmt", "Midtone Amount", 'd', 0, 0, 1, G_TONE, nullptr, nullptr},
    {HI_HUE, "hiHue", "Highlight Hue", 'd', 35, 0, 360, G_TONE, nullptr, nullptr},
    {HI_AMT, "hiAmt", "Highlight Amount", 'd', 0, 0, 1, G_TONE, nullptr, nullptr},
    {BALANCE, "balance", "Balance", 'd', 0, -1, 1, G_TONE, nullptr, nullptr},
    {FADE, "fade", "Fade Matte Blacks", 'd', 0, 0, 1, G_TONE, nullptr, nullptr},
    {TONE_SAT, "toneSat", "Saturation", 'd', 1, 0, 2, G_TONE, nullptr, nullptr},
    {VIBRANCE, "vibrance", "Vibrance", 'd', 0, -1, 1, G_TONE, nullptr, nullptr},
    {DENSITY, "density", "Color Density", 'd', 0, 0, 1, G_TONE, nullptr, nullptr},

    {FILM_ON, "filmOn", "Enable Film Stock", 'b', 1, 0, 1, G_FILM, nullptr, nullptr},
    {STOCK, "stock", "Film Stock", 'c', 1, 0, 0, G_FILM, STOCKS, nullptr},
    {STRENGTH, "strength", "Look Strength", 'd', 1, 0, 1, G_FILM, nullptr, nullptr},
    {FILM_EXPO, "filmExposure", "Film Exposure", 'd', 0, -3, 3, G_FILM, nullptr, nullptr},
    {FILM_CON, "filmContrast", "Film Contrast", 'd', 1, 0.5, 1.5, G_FILM, nullptr, nullptr},
    {FILM_SAT, "filmSat", "Film Saturation", 'd', 1, 0, 2, G_FILM, nullptr, nullptr},
    {WARMTH, "warmth", "Printer Warmth", 'd', 0, -1, 1, G_FILM, nullptr, nullptr},

    {HAL_ON, "halOn", "Enable Halation", 'b', 1, 0, 1, G_HAL, nullptr, nullptr},
    {HAL_AMT, "halAmount", "Halation Amount", 'd', 0.35, 0, 2, G_HAL, nullptr, nullptr},
    {HAL_RAD, "halRadius", "Halation Radius", 'd', 1.2, 0.1, 5, G_HAL, nullptr, "Percent of the picture width."},
    {HAL_THR, "halThreshold", "Halation Threshold Stops", 'd', 2, -1, 6, G_HAL, nullptr, "Stops above 18% grey where halation starts."},
    {HAL_HUE, "halHue", "Halation Hue", 'd', 12, -30, 60, G_HAL, nullptr, nullptr},
    {HAL_SAT, "halSat", "Halation Saturation", 'd', 1, 0, 1.5, G_HAL, nullptr, nullptr},

    {BLOOM_ON, "bloomOn", "Enable Bloom", 'b', 1, 0, 1, G_BLOOM, nullptr, nullptr},
    {BLOOM_AMT, "bloomAmount", "Bloom Amount", 'd', 0, 0, 2, G_BLOOM, nullptr, nullptr},
    {BLOOM_RAD, "bloomRadius", "Bloom Radius", 'd', 3, 0.2, 10, G_BLOOM, nullptr, "Percent of the picture width."},
    {BLOOM_THR, "bloomThreshold", "Bloom Threshold Stops", 'd', 2.5, -1, 6, G_BLOOM, nullptr, nullptr},

    {GRAIN_ON, "grainOn", "Enable Grain", 'b', 1, 0, 1, G_GRAIN, nullptr, nullptr},
    {GRAIN_AMT, "grainAmount", "Grain Amount", 'd', 0.35, 0, 2, G_GRAIN, nullptr, nullptr},
    {GRAIN_SIZE, "grainSize", "Grain Size", 'd', 1.4, 0.5, 6, G_GRAIN, nullptr, "Pixels."},
    {GRAIN_COLOR, "grainColor", "Grain Color", 'd', 0.3, 0, 1, G_GRAIN, nullptr, nullptr},
    {GRAIN_SHADOW, "grainShadow", "Grain Shadow Bias", 'd', 0, -1, 1, G_GRAIN, nullptr, nullptr},
    {GRAIN_SEED, "grainSeed", "Grain Seed", 'i', 0, 0, 10000, G_GRAIN, nullptr, nullptr},
    {GRAIN_ANIMATE, "grainAnimate", "Animate Grain", 'b', 1, 0, 1, G_GRAIN, nullptr, "New grain pattern on every frame."},

    {OUT_ON, "outOn", "Enable Output Transform", 'b', 1, 0, 1, G_OUT, nullptr,
     "On: log -> display (normal colour).  Off: the node outputs DaVinci Intermediate log."},
    {DISPLAY, "display", "Display", 'c', 0, 0, 0, G_OUT, "Rec.709 Gamma 2.4|sRGB|Rec.709 Gamma 2.2|P3-D65 Gamma 2.6|Display P3|Rec.2020 Gamma 2.4", nullptr},
    {CURVE, "curve", "Tone Curve", 'c', 0, 0, 0, G_OUT, "Filmic Neutral|Print Soft|Print Contrast|Print Warm Cine|Print Cool Cine|Linear Clip", nullptr},
    {OUT_CON, "outContrast", "Output Contrast", 'd', 1, 0.6, 1.6, G_OUT, nullptr, nullptr},
    {MID_GREY, "midGrey", "Mid Grey Level", 'd', 42, 25, 60, G_OUT, nullptr, "Display % for 18% grey."},
    {TOE, "toe", "Black Toe", 'd', 0.008, 0, 0.05, G_OUT, nullptr, nullptr},
    {WHITE, "white", "White Point Stops", 'd', 6.5, 3, 10, G_OUT, nullptr, nullptr},
    {OUT_SAT, "outSat", "Output Saturation", 'd', 1, 0, 2, G_OUT, nullptr, nullptr},
    {HUE_PRESERVE, "huePreserve", "Hue Preserve", 'd', 0.25, 0, 1, G_OUT, nullptr, nullptr},
    {GAMUT, "gamutCompress", "Gamut Compress", 'd', 1, 0, 1, G_OUT, nullptr, nullptr},
};

// ---------------------------------------------------------------------------
//  colour stages (exactly the chain of DCTL nodes 01..07 / 08)
// ---------------------------------------------------------------------------
struct GradeParams { double v[PARAM_COUNT]; };

// sections left at their neutral values are skipped (they would not change the picture)
struct GradeActive { bool con, mix, sep, tone; };

GradeActive aioActive(const double* v) {
    auto on = [&](Param p) { return v[p] > 0.5; };
    auto is = [&](Param p, double x) { return std::fabs(v[p] - x) < 1e-9; };
    GradeActive a;
    a.con = on(CON_ON) && !(is(CONTRAST, 1) && is(SHADOWS, 0) && is(HIGHLIGHTS, 0) && is(BLACK_POINT, 0) && is(ROLLOFF, 0));
    a.mix = on(MIX_ON) && !(is(M_RR, 1) && is(M_RG, 0) && is(M_RB, 0) && is(M_GR, 0) && is(M_GG, 1) && is(M_GB, 0) &&
                             is(M_BR, 0) && is(M_BG, 0) && is(M_BB, 1) && is(OFF_R, 0) && is(OFF_G, 0) && is(OFF_B, 0) &&
                             is(CON_R, 1) && is(CON_G, 1) && is(CON_B, 1) && !on(MONO));
    bool sepZero = is(GLOBAL_SAT, 1);
    for (int p = S_RH; p <= S_ML; p++) sepZero = sepZero && is((Param)p, 0);
    a.sep = on(SEP_ON) && !sepZero;
    a.tone = on(TONE_ON) && !(is(SH_AMT, 0) && is(MID_AMT, 0) && is(HI_AMT, 0) && is(FADE, 0) && is(TONE_SAT, 1) &&
                              is(VIBRANCE, 0) && is(DENSITY, 0));
    return a;
}

float3 aioGrade(const GradeParams& g, float3 c) {
    const double* v = g.v;
    auto f = [&](Param p) { return (float)v[p]; };
    auto on = [&](Param p) { return v[p] > 0.5; };
    const GradeActive act = aioActive(v);
    float3 lin = df_camera_to_lin_dwg(c, (int)v[CAMERA]) * _exp2f(f(EXPOSURE));          // 01 Input
    if (on(WB_ON)) {                                                                       // 02 White balance
        lin = df_white_balance(lin, f(TEMP), f(TINT));
        lin = make_float3(lin.x * f(GAIN_R), lin.y * f(GAIN_G), lin.z * f(GAIN_B));
    }
    float3 di = df_di_encode3(lin);
    if (act.con)                                                                           // 03 Contrast
        di = df_contrast(di, f(CONTRAST), f(PIVOT), f(SHADOWS), f(HIGHLIGHTS), f(BLACK_POINT), f(ROLLOFF), (int)v[CON_MODE]);
    if (act.mix) {                                                                         // 04 RGB mixer
        float3 l = df_rgb_mixer(df_di_decode3(di), make_float3(f(M_RR), f(M_RG), f(M_RB)),
                                make_float3(f(M_GR), f(M_GG), f(M_GB)), make_float3(f(M_BR), f(M_BG), f(M_BB)), on(PRESERVE) ? 1 : 0);
        di = df_di_encode3(l);
        di = make_float3(DF_DI_MID + (di.x - DF_DI_MID) * f(CON_R) + f(OFF_R),
                         DF_DI_MID + (di.y - DF_DI_MID) * f(CON_G) + f(OFF_G),
                         DF_DI_MID + (di.z - DF_DI_MID) * f(CON_B) + f(OFF_B));
        if (on(MONO)) di = df_f3(df_di_encode(_fmaxf(df_luma_dwg(df_di_decode3(di)), 0.0f)));
    }
    if (act.sep)                                                                           // 05 Color separation
        di = df_color_separation(di, make_float3(f(S_RH), f(S_RS), f(S_RL)), make_float3(f(S_YH), f(S_YS), f(S_YL)),
                                 make_float3(f(S_GH), f(S_GS), f(S_GL)), make_float3(f(S_CH), f(S_CS), f(S_CL)),
                                 make_float3(f(S_BH), f(S_BS), f(S_BL)), make_float3(f(S_MH), f(S_MS), f(S_ML)), f(GLOBAL_SAT));
    if (act.tone)                                                                          // 06 Tone
        di = df_tone(di, f(SH_HUE), f(SH_AMT), f(MID_HUE), f(MID_AMT), f(HI_HUE), f(HI_AMT), f(BALANCE), f(FADE),
                     f(TONE_SAT), f(VIBRANCE), f(DENSITY));
    if (on(FILM_ON) && f(FILM_EXPO) != 0.0f)                                               // 07 film exposure
        di = df_di_encode3(df_di_decode3(di) * _exp2f(f(FILM_EXPO)));
    return di;
}

class AllInOneEffect : public DFEffectBase {
public:
    explicit AllInOneEffect(OfxImageEffectHandle h) : DFEffectBase(h) {}

    void render(const OFX::RenderArguments& args) override {
        GradeParams g;
        fetchAll(args.time, g.v);
        const double* v = g.v;
        auto f = [&](Param p) { return (float)v[p]; };
        auto on = [&](Param p) { return v[p] > 0.5; };

        DFPipe P;
        P.grade.name = "aio.grade";
        P.grade.fn = [g](float3 c) { return aioGrade(g, c); };
        for (int p = CAMERA; p <= DENSITY; p++) P.grade.key.push_back(v[p]);
        P.grade.key.push_back(on(FILM_ON) ? v[FILM_EXPO] : 0.0);

        if (on(FILM_ON)) {
            const int stock = (int)v[STOCK];
            const float st = f(STRENGTH), co = f(FILM_CON), sa = f(FILM_SAT), wa = f(WARMTH);
            P.film.name = "film";
            P.film.fn = [=](float3 d) { return df_di_encode3(df_film_look(df_di_decode3(d), stock, st, co, sa, wa)); };
            P.film.key = {(double)stock, st, co, sa, wa};
        }
        if (on(OUT_ON)) {
            const int disp = (int)v[DISPLAY], curve = (int)v[CURVE];
            const float oc = f(OUT_CON), mid = f(MID_GREY), toe = f(TOE), wh = f(WHITE), os = f(OUT_SAT), hp = f(HUE_PRESERVE), ga = f(GAMUT);
            P.output.name = "tonemap";
            P.output.fn = [=](float3 d) { return df_output_tonemap(df_di_decode3(d), disp, curve, oc, mid, toe, wh, os, hp); };
            P.output.key = {(double)disp, (double)curve, oc, mid, toe, wh, os, hp};
            P.output.encode = disp;
            P.output.gamut = ga;
        } else {
            P.inspectOut.name = "tonemap";
            P.inspectOut.fn = [](float3 d) {
                return df_output_tonemap(df_di_decode3(d), DF_DISP_REC709_G24, DF_CURVE_FILMIC, 1.0f, 42.0f, DF_TONE_TOE, DF_TONE_WHITE, 1.0f, 0.25f);
            };
            P.inspectOut.key = {(double)DF_DISP_REC709_G24, (double)DF_CURVE_FILMIC, 1.0, 42.0, DF_TONE_TOE, DF_TONE_WHITE, 1.0, 0.25};
            P.inspectOut.encode = DF_DISP_REC709_G24;
            P.inspectOut.gamut = 1.0f;
        }
        const int view = (int)v[VIEW];
        const bool card = view == DV_CARD;
        P.halOn = on(HAL_ON) && f(HAL_AMT) > 0.0f && !card;
        P.halAmt = f(HAL_AMT); P.halRad = f(HAL_RAD); P.halThr = f(HAL_THR); P.halHue = f(HAL_HUE); P.halSat = f(HAL_SAT);
        P.bloomOn = on(BLOOM_ON) && f(BLOOM_AMT) > 0.0f && !card;
        P.bloomAmt = f(BLOOM_AMT); P.bloomRad = f(BLOOM_RAD); P.bloomThr = f(BLOOM_THR);
        P.grainOn = on(GRAIN_ON);
        P.grainAmt = f(GRAIN_AMT);
        P.grainSize = std::max(0.5f, f(GRAIN_SIZE) * (float)args.renderScale.x);
        P.grainChroma = f(GRAIN_COLOR); P.grainShadow = f(GRAIN_SHADOW);
        int seed = (int)v[GRAIN_SEED];
        if (on(GRAIN_ANIMATE)) seed = (int)(((unsigned)seed + (unsigned)((int)std::floor(args.time) * 7919)) % 1000003u);
        P.seed = seed;
        P.cardGrainScale = f(BOOST) * 0.5f;
        P.view = view; P.split = f(SPLIT); P.boost = f(BOOST);
        P.splitBeforeIsSource = false;
        P.legend = on(LEGEND); P.zebraHi = f(ZEBRA_HI); P.zebraLo = f(ZEBRA_LO);
        P.inspectBeforeGrain = true;
        renderPipe(args, P);
    }

private:
    void fetchAll(double t, double* v) {
        for (const Def& d : kDefs) {
            switch (d.type) {
            case 'd': { double x = 0; fetchDoubleParam(d.name)->getValueAtTime(t, x); v[d.id] = x; break; }
            case 'i': { int x = 0; fetchIntParam(d.name)->getValueAtTime(t, x); v[d.id] = x; break; }
            case 'b': { bool x = false; fetchBooleanParam(d.name)->getValueAtTime(t, x); v[d.id] = x ? 1.0 : 0.0; break; }
            default:  { int x = 0; fetchChoiceParam(d.name)->getValueAtTime(t, x); v[d.id] = x; break; }
            }
        }
    }
};

class AllInOneFactory : public OFX::PluginFactoryHelper<AllInOneFactory> {
public:
    AllInOneFactory() : OFX::PluginFactoryHelper<AllInOneFactory>("com.davifilm.AllInOne", DF_VERSION_MAJOR, DF_VERSION_MINOR) {}
    void load() override {}
    void unload() override { DFThreadPool::get().shutdown(); }

    void describe(OFX::ImageEffectDescriptor& desc) override {
        dfDescribeCommon(desc, "DaviFilm All-in-One",
                         "Every DaviFilm tool in one node: camera log input, white balance, contrast, RGB mixer, "
                         "colour separation, tone, film stock, halation, bloom, grain, display output, plus "
                         "false colour / greyscale / effect views.", "DaviFilm");
    }

    void describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum) override {
        dfDefineClips(desc);
        OFX::PageParamDescriptor* page = desc.definePageParam("Controls");
        OFX::GroupParamDescriptor* groups[G_COUNT];
        for (int i = 0; i < G_COUNT; i++) {
            groups[i] = desc.defineGroupParam(kGroupNames[i][0]);
            groups[i]->setLabels(kGroupNames[i][1], kGroupNames[i][1], kGroupNames[i][1]);
            groups[i]->setOpen(kGroupNames[i][2][0] == '1');
            if (page) page->addChild(*groups[i]);
        }
        for (const Def& d : kDefs) {
            OFX::ParamDescriptor* pd = nullptr;
            if (d.type == 'd') {
                OFX::DoubleParamDescriptor* p = desc.defineDoubleParam(d.name);
                p->setDefault(d.def); p->setRange(d.lo, d.hi); p->setDisplayRange(d.lo, d.hi);
                p->setIncrement((d.hi - d.lo) > 20 ? 0.5 : 0.01);
                p->setDoubleType(OFX::eDoubleTypePlain);
                pd = p;
            } else if (d.type == 'i') {
                OFX::IntParamDescriptor* p = desc.defineIntParam(d.name);
                p->setDefault((int)d.def); p->setRange((int)d.lo, (int)d.hi); p->setDisplayRange((int)d.lo, (int)d.hi);
                pd = p;
            } else if (d.type == 'b') {
                OFX::BooleanParamDescriptor* p = desc.defineBooleanParam(d.name);
                p->setDefault(d.def > 0.5);
                p->setAnimates(false);
                pd = p;
            } else {
                OFX::ChoiceParamDescriptor* p = desc.defineChoiceParam(d.name);
                std::string opts(d.options);
                size_t s = 0;
                for (;;) {
                    size_t e = opts.find('|', s);
                    p->appendOption(opts.substr(s, e == std::string::npos ? std::string::npos : e - s));
                    if (e == std::string::npos) break;
                    s = e + 1;
                }
                p->setDefault((int)d.def);
                p->setAnimates(false);
                pd = p;
            }
            pd->setLabels(d.label, d.label, d.label);
            if (d.hint) pd->setHint(d.hint);
            pd->setParent(*groups[d.group]);
            if (page) page->addChild(*pd);
        }
    }

    OFX::ImageEffect* createInstance(OfxImageEffectHandle handle, OFX::ContextEnum) override {
        return new AllInOneEffect(handle);
    }
};

}  // namespace

void dfRegisterAllInOne(OFX::PluginFactoryArray& ids) {
    static AllInOneFactory f;
    ids.push_back(&f);
}
