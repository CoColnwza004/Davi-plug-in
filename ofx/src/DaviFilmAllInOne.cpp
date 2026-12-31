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
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "ofxsImageEffect.h"

#include "dctl_compat.h"
#include "DaviFilm_Core.h"
#include "DaviFilm_Film.h"
#include "df_engine.h"
#include "DaviFilmOFX.h"

namespace {

enum Param {
    VIEW, SPLIT, BOOST, LEGEND, ZEBRA_HI, ZEBRA_LO, GPU_ON,
    LOOK_PRESET, NODE_ROLE,
    CAMERA, EXPOSURE,
    WB_ON, TEMP, TINT, GAIN_R, GAIN_G, GAIN_B,
    CON_ON, CONTRAST, PIVOT, SHADOWS, HIGHLIGHTS, BLACK_POINT, ROLLOFF, CON_MODE,
    MIX_ON, M_RR, M_RG, M_RB, M_GR, M_GG, M_GB, M_BR, M_BG, M_BB, PRESERVE,
    OFF_R, OFF_G, OFF_B, CON_R, CON_G, CON_B, MONO,
    SEP_ON, S_RH, S_RS, S_RL, S_YH, S_YS, S_YL, S_GH, S_GS, S_GL, S_CH, S_CS, S_CL,
    S_BH, S_BS, S_BL, S_MH, S_MS, S_ML, GLOBAL_SAT,
    TONE_ON, SH_HUE, SH_AMT, MID_HUE, MID_AMT, HI_HUE, HI_AMT, BALANCE, FADE, TONE_SAT, VIBRANCE, DENSITY,
    FILM_ON, FILM_MODEL, STOCK, PROCESS, PROC_AMT, STRENGTH, FILM_EXPO, FILM_CON, FILM_SAT, WARMTH,
    PRINT, PRINT_EXPO, LIGHT_R, LIGHT_G, LIGHT_B, PRINT_CON, PRINT_BLACK, PRINT_ROLL, PRINT_SAT, PRINT_FLASH,
    PRINT_PROC, PRINT_SILVER, TONING, TONE_AMT, PRINT_MIX,
    HAL_ON, HAL_AMT, HAL_RAD, HAL_THR, HAL_HUE, HAL_SAT,
    BLOOM_ON, BLOOM_AMT, BLOOM_RAD, BLOOM_THR,
    GRAIN_ON, GRAIN_AMT, FORMAT, GRAIN_COLOR, GRAIN_SHADOW, GRAIN_SEED, GRAIN_ANIMATE, GRAIN_TEXTURE, GATE_WEAVE, FLICKER,
    OUT_ON, DISPLAY, CURVE, OUT_CON, MID_GREY, TOE, WHITE, OUT_SAT, HUE_PRESERVE, GAMUT,
    PARAM_COUNT
};

enum Group { G_VIEW, G_PRESET, G_INPUT, G_WB, G_CON, G_MIX, G_SEP, G_TONE, G_FILM, G_PRINT, G_HAL, G_BLOOM, G_GRAIN, G_OUT, G_COUNT };

const char* kGroupNames[G_COUNT][3] = {   // id, label, open by default
    {"grpView", "View / Inspector", "1"}, {"grpPreset", "Look Preset / Node Role", "1"},
    {"grpInput", "1. Input  (camera log)", "1"},
    {"grpWB", "2. White Balance", "0"}, {"grpContrast", "3. Contrast", "0"}, {"grpMixer", "4. RGB Mixer", "0"},
    {"grpSep", "5. Color Separation", "0"}, {"grpTone", "6. Tone", "0"},
    {"grpFilm", "7. Film Negative + Development", "1"}, {"grpPrint", "8. Print", "1"},
    {"grpHal", "9. Halation", "0"}, {"grpBloom", "10. Bloom", "0"}, {"grpGrain", "11. Grain", "1"},
    {"grpOutput", "12. Output  (display)", "0"},
};

struct Def {
    Param id; const char* name; const char* label; char type;   // d double, i int, b bool, c choice
    double def, lo, hi; int group; const char* options; const char* hint;
};

#define CAMS "DaVinci Intermediate - DWG|ARRI LogC3 - AWG3|ARRI LogC4 - AWG4|Sony S-Log3 - S-Gamut3.Cine|Sony S-Log3 - S-Gamut3|" \
             "Panasonic V-Log - V-Gamut|Canon Log3 - Cinema Gamut|Fujifilm F-Log - F-Gamut|Fujifilm F-Log2 - F-Gamut|" \
             "Apple Log - Rec.2020|Nikon N-Log - Rec.2020|Blackmagic Film Gen5|RED Log3G10 - RWG|Rec.709 - Video"
// negative stocks: ids match df_neg_stock() (0..9 = original DaviFilm stocks)
#define STOCKS "DaviFilm Clean Neutral|DaviFilm DV-250D Daylight|DaviFilm DV-500T Tungsten Cine|DaviFilm DV-400 Portrait|" \
    "DaviFilm DV-200 Golden|DaviFilm DV-100 Slide|DaviFilm DV-800 Night|DaviFilm Bleach Bypass|DaviFilm Cross Process|" \
    "DaviFilm DV-400 Mono BW|" \
    "Kodak Vision3 50D 5203|Kodak Vision3 250D 5207|Kodak Vision3 200T 5213|Kodak Vision3 500T 5219|" \
    "Kodak Ektachrome 100D (reversal)|Kodak Double-X 5222 (B&W)|" \
    "Kodak Portra 160|Kodak Portra 400|Kodak Portra 800|Kodak Ektar 100|Kodak Gold 200|Kodak UltraMax 400|" \
    "Kodak ColorPlus 200|Kodak Ektachrome E100 (slide)|Kodak Tri-X 400 (B&W)|Kodak T-Max 400 (B&W)|" \
    "Fujifilm Eterna 500T|Fujifilm Eterna Vivid 500|Fujifilm Reala 500D|Fujifilm Pro 400H|Fujifilm Superia X-TRA 400|" \
    "Fujifilm Fujicolor C200|Fujifilm Velvia 50 (slide)|Fujifilm Provia 100F (slide)|Fujifilm Acros 100 II (B&W)|" \
    "CineStill 800T|CineStill 50D|CineStill 400D|" \
    "Lomography Color Negative 100|Lomography Color Negative 400|Lomography Color Negative 800|" \
    "LomoChrome Purple|LomoChrome Metropolis|LomoChrome Turquoise|Lomography Berlin Kino 400 (B&W)|" \
    "Lomography Lady Grey 400 (B&W)|" \
    "Ilford HP5 Plus 400 (B&W)|Ilford FP4 Plus 125 (B&W)|Ilford Delta 3200 (B&W)|Ilford Pan F Plus 50 (B&W)|" \
    "Ilford XP2 Super 400 (B&W)|Harman Phoenix 200|" \
    "Kodak Kodachrome 64 (slide)|Kodak Pro Image 100|Kodak Aerochrome III (infrared)|Fujifilm Velvia 100 (slide)|" \
    "Fujifilm Natura 1600|Fujifilm Superia 200|Agfa Vista 200|Agfa Precisa CT 100 (slide)|Agfa APX 100 (B&W)|" \
    "Lomography Redscale XR 50-200|LomoChrome Color '92|Lomography X-Pro Slide 200 (cross)|" \
    "Lomography Earl Grey 100 (B&W)|Lomography Potsdam Kino 100 (B&W)|Lomography Fantome Kino 8 (B&W)|" \
    "Rollei Retro 80S (B&W)|Rollei Infrared 400 (B&W)|Fomapan 100 Classic (B&W)|Fomapan 400 Action (B&W)|" \
    "Kentmere Pan 400 (B&W)|Ilford Ortho Plus 80 (B&W)|CineStill BwXX (B&W)"
#define PROCESSES "Normal|Push +1|Push +2|Push +3|Pull -1|Pull -2|Bleach Bypass (skip bleach)|" \
    "Silver Retention (ENR / CCE)|Cross Process|Flashed Negative"
#define PRINTS "None - Display Curve (Output section)|Kodak Vision 2383|Kodak Vision Premier 2393|" \
    "Fujifilm Eterna-CP 3513DI|Fujifilm 3521XD|Kodak 2302 B&W Print|Lab Scan - Frontier style|Lab Scan - Noritsu style|" \
    "Kodak Endura Paper|Fujifilm Crystal Archive Paper|Ilford Multigrade B&W Paper|Slide Projection"
#define PRINT_PROCS "Normal|Bleach Bypass (skip bleach)|ENR / CCE (silver retention)"
#define FILM_MODELS "Physical Film (spectral negative + print, v1.3)|Classic DaviFilm (v1.2 look)"
#define FORMATS "Super 8mm|16mm|Super 16mm|35mm (Super 35)|35mm Stills (Full Frame)|65mm|IMAX 15/70"
#define TONINGS "None|Sepia|Selenium|Gold|Cyanotype"
#define ROLES "Custom (no change)|Node 1 - Input + Balance (log out)|Node 2 - Film + Print + Output (log in)|" \
    "Everything in this node"
#define VIEWS "Final|Split Before-After|Halation Only|Bloom Only|Grain Only|Grain Test Card|Difference (film FX)|" \
              "Halation Mask|Look Without Halation-Bloom-Grain|False Color IRE|False Color Stops|Greyscale Luma|" \
              "Greyscale Zones|Zebra|Clipping Check|Red Channel|Green Channel|Blue Channel|Saturation Map|Performance Info (GPU - CPU, speed)"

const Def kDefs[PARAM_COUNT] = {
    {VIEW, "view", "View", 'c', 0, 0, 0, G_VIEW, VIEWS,
     "What you see.  Final = the grade.  The other views show what halation, bloom and grain do, "
     "or analyse the picture (false colour, greyscale, zebra ...).  Performance Info = the final picture with the "
     "engine in use (GPU or CPU), the time this plug-in needs and the real playback speed.  Set back to Final before rendering."},
    {SPLIT, "split", "Split Position", 'd', 0.5, 0, 1, G_VIEW, nullptr, "Split view: left = grade without film effects, right = final."},
    {BOOST, "viewBoost", "View Boost", 'd', 2, 1, 10, G_VIEW, nullptr, "Makes halation / bloom / grain views easier to see."},
    {LEGEND, "legend", "Show Legend", 'b', 1, 0, 1, G_VIEW, nullptr, "Colour legend at the bottom of false colour views."},
    {ZEBRA_HI, "zebraHi", "Zebra High IRE", 'd', 95, 50, 100, G_VIEW, nullptr, nullptr},
    {ZEBRA_LO, "zebraLo", "Zebra Low IRE", 'd', 3, 0, 20, G_VIEW, nullptr, nullptr},
    {GPU_ON, "gpu", "GPU Acceleration (Metal)", 'b', 1, 0, 1, G_VIEW, nullptr,
     "Mac: the picture stays on the GPU (much smoother playback with other effects).  The colour stages are "
     "their lookup tables there; off = the CPU, which computes the rare extreme-saturation colours exactly. "
     "No effect on Windows / Linux."},

    {LOOK_PRESET, "lookPreset", "Look Preset", 'c', 0, 0, 0, G_PRESET, nullptr,
     "Picks negative, development, print, film format, grain and halation in one go - then fine tune below. "
     "Custom = leave the settings as they are."},
    {NODE_ROLE, "nodeRole", "Node Role", 'c', 0, 0, 0, G_PRESET, ROLES,
     "Sets which sections this node runs, for the DaviFilm PowerGrade: node 1 decodes the camera and balances "
     "(outputs log), node 2 is the film look, print and display output (reads log from node 1)."},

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

    {FILM_ON, "filmOn", "Enable Film Negative", 'b', 1, 0, 1, G_FILM, nullptr, nullptr},
    {FILM_MODEL, "filmModel", "Color Science", 'c', 0, 0, 0, G_FILM, FILM_MODELS,
     "Physical Film: every stock is simulated as real film - layer sensitivities, D-log E curves, inter-layer "
     "effects, dyes and orange mask, then printed through real printer lights onto the print stock. "
     "Classic: the v1.2 look (for old projects)."},
    {STOCK, "stock", "Negative Film Stock", 'c', 11, 0, 0, G_FILM, STOCKS,
     "Camera film.  Grain, halation and colour follow the stock.  Slide films are positives: use print "
     "'Slide Projection' or 'None'."},
    {PROCESS, "process", "Development", 'c', 0, 0, 0, G_FILM, PROCESSES,
     "Lab process: push = more contrast + grain, pull = softer, bleach bypass = silver kept (desaturated, hard), "
     "cross process = shifted colours, flashed = lifted shadows."},
    {PROC_AMT, "processAmount", "Development Strength", 'd', 1, 0, 1, G_FILM, nullptr, nullptr},
    {STRENGTH, "strength", "Look Strength", 'd', 1, 0, 1, G_FILM, nullptr, nullptr},
    {FILM_EXPO, "filmExposure", "Film Exposure", 'd', 0, -3, 3, G_FILM, nullptr, nullptr},
    {FILM_CON, "filmContrast", "Film Contrast (gamma)", 'd', 1, 0.5, 1.5, G_FILM, nullptr,
     "Development gamma of the negative layers."},
    {FILM_SAT, "filmSat", "Film Color Density", 'd', 1, 0, 2, G_FILM, nullptr,
     "Colour separation of the negative (inter-layer effect).  0 = black & white, 1 = the stock."},
    {WARMTH, "warmth", "Camera Filter Warm-Cool", 'd', 0, -1, 1, G_FILM, nullptr,
     "Like an 85 / 80 filter on the lens: + warmer, - cooler exposure of the negative."},

    {PRINT, "print", "Print Stock", 'c', 1, 0, 0, G_PRINT, PRINTS,
     "Positive the negative is printed / scanned to.  Needs Output on.  None = use the Output tone curve."},
    {PRINT_EXPO, "printExposure", "Print Exposure Stops", 'd', 0, -2, 2, G_PRINT, nullptr, "+ = brighter print (printer light density)."},
    {LIGHT_R, "printerRed", "Printer Light Red", 'd', 0, -24, 24, G_PRINT, nullptr,
     "Printer points (0.025 log E each, about 12 points = 1 stop).  + = more red on screen (less red printer light)."},
    {LIGHT_G, "printerGreen", "Printer Light Green", 'd', 0, -24, 24, G_PRINT, nullptr, "+ = more green, - = more magenta."},
    {LIGHT_B, "printerBlue", "Printer Light Blue", 'd', 0, -24, 24, G_PRINT, nullptr, "+ = more blue, - = more yellow."},
    {PRINT_CON, "printContrast", "Print Contrast", 'd', 1, 0.6, 1.5, G_PRINT, nullptr, nullptr},
    {PRINT_BLACK, "printBlack", "Print Black Density", 'd', 0, -1, 1, G_PRINT, nullptr, "+ = deeper blacks, - = lifted / faded blacks."},
    {PRINT_ROLL, "printRolloff", "Print Highlight Rolloff", 'd', 0, -2, 3, G_PRINT, nullptr, "+ = softer, longer highlights (stops)."},
    {PRINT_SAT, "printSat", "Print Saturation", 'd', 1, 0, 2, G_PRINT, nullptr, nullptr},
    {PRINT_FLASH, "printFlash", "Print Flash", 'd', 0, 0, 1, G_PRINT, nullptr, "Pre-flash of the print stock: softer, greyer highlights."},
    {PRINT_PROC, "printProcess", "Print Process", 'c', 0, 0, 0, G_PRINT, PRINT_PROCS,
     "Lab process of the print: bleach bypass / ENR keep silver in the print = deeper blacks, less colour, more contrast."},
    {PRINT_SILVER, "printSilver", "Print Silver Retention", 'd', 1, 0, 1, G_PRINT, nullptr,
     "How much silver the print process keeps (ENR / CCE are partial)."},
    {TONING, "toning", "Toning", 'c', 0, 0, 0, G_PRINT, TONINGS, "Print toning (strongest on black & white)."},
    {TONE_AMT, "toningAmount", "Toning Amount", 'd', 0.5, 0, 1, G_PRINT, nullptr, nullptr},
    {PRINT_MIX, "printStrength", "Print Strength", 'd', 1, 0, 1, G_PRINT, nullptr, "0 = neutral display curve, 1 = full print."},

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
    {GRAIN_AMT, "grainAmount", "Grain Amount", 'd', 0.35, 0, 2, G_GRAIN, nullptr,
     "Scales the grain of the chosen stock (500-speed film at 35mm = this amount)."},
    {FORMAT, "filmFormat", "Film Format", 'c', 3, 0, 0, G_GRAIN, FORMATS,
     "Film gauge: smaller film is enlarged more, so its grain is bigger and stronger (and halation spreads further). "
     "Grain size follows the stock and the picture resolution."},
    {GRAIN_COLOR, "grainColor", "Grain Color", 'd', 0.3, 0, 1, G_GRAIN, nullptr, nullptr},
    {GRAIN_SHADOW, "grainShadow", "Grain Shadow Bias", 'd', 0, -1, 1, G_GRAIN, nullptr, nullptr},
    {GRAIN_SEED, "grainSeed", "Grain Seed", 'i', 0, 0, 10000, G_GRAIN, nullptr, nullptr},
    {GRAIN_ANIMATE, "grainAnimate", "Animate Grain", 'b', 1, 0, 1, G_GRAIN, nullptr, "New grain pattern on every frame."},
    {GRAIN_TEXTURE, "grainTexture", "Grain Texture", 'd', 0, -1, 1, G_GRAIN, nullptr,
     "0 = the stock's own grain (T-grain films smooth, cubic-grain / Lomography films clumpy).  + = coarser, "
     "clumpier dye clouds, - = finer and smoother."},
    {GATE_WEAVE, "gateWeave", "Gate Weave", 'd', 0, 0, 1, G_GRAIN, nullptr,
     "Film moving in the camera / projector gate: the picture drifts a fraction of a pixel from frame to frame."},
    {FLICKER, "flicker", "Exposure Flicker", 'd', 0, 0, 1, G_GRAIN, nullptr,
     "Small frame-to-frame exposure changes (hand-cranked / old cameras, uneven development)."},

    {OUT_ON, "outOn", "Enable Output Transform", 'b', 1, 0, 1, G_OUT, nullptr,
     "On: log -> display (normal colour).  Off: the node outputs DaVinci Intermediate log."},
    {DISPLAY, "display", "Display", 'c', 0, 0, 0, G_OUT, "Rec.709 Gamma 2.4|sRGB|Rec.709 Gamma 2.2|P3-D65 Gamma 2.6|Display P3|Rec.2020 Gamma 2.4", nullptr},
    {CURVE, "curve", "Display Curve", 'c', 0, 0, 0, G_OUT, "Filmic Neutral|Soft|Contrast|Warm Cine|Cool Cine|Linear Clip",
     "Used when Print Stock = None.  With a print stock the print makes the curve."},
    {OUT_CON, "outContrast", "Output Contrast", 'd', 1, 0.6, 1.6, G_OUT, nullptr, nullptr},
    {MID_GREY, "midGrey", "Mid Grey Level", 'd', 42, 25, 60, G_OUT, nullptr, "Display % for 18% grey."},
    {TOE, "toe", "Black Toe", 'd', 0.008, 0, 0.05, G_OUT, nullptr, nullptr},
    {WHITE, "white", "White Point Stops", 'd', 6.5, 3, 10, G_OUT, nullptr, nullptr},
    {OUT_SAT, "outSat", "Output Saturation", 'd', 1, 0, 2, G_OUT, nullptr, nullptr},
    {HUE_PRESERVE, "huePreserve", "Hue Preserve", 'd', 0.25, 0, 1, G_OUT, nullptr, nullptr},
    {GAMUT, "gamutCompress", "Gamut Compress", 'd', 1, 0, 1, G_OUT, nullptr, nullptr},
};

// ---------------------------------------------------------------------------
//  Look presets: popular film looks (negative + development + print + gauge).
//  Picking one fills in the film / print / grain / halation settings.
// ---------------------------------------------------------------------------
struct LookPreset {
    const char* name;
    int stock, process, print, format;
    double grain, halation, bloom;
    int toning; double toningAmount;
    // creative grade on top of the film: "param=value ..." (tone, colour separation, printer lights ...)
    const char* grade;
};
// print ids: 1 2383, 2 2393, 3 3513DI, 4 3521XD, 5 2302 B&W, 6 Frontier scan, 7 Noritsu scan,
//            8 Endura, 9 Crystal Archive, 10 Ilford paper, 11 slide projection
// format ids: 0 Super 8, 1 16mm, 2 Super 16, 3 35mm, 4 35mm stills, 5 65mm, 6 IMAX
const LookPreset kPresets[] = {
    {"Custom (keep my settings)", 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {"Cinema Night - Vision3 500T + 2383 (35mm)", 13, 0, 1, 3, 0.35, 0.40, 0.10, 0, 0},
    {"Cinema Day - Vision3 250D + 2383 (35mm)", 11, 0, 1, 3, 0.30, 0.30, 0.05, 0, 0},
    {"Clean Commercial - Vision3 50D + 2393 (35mm)", 10, 0, 2, 3, 0.25, 0.25, 0.0, 0, 0},
    {"Epic Large Format - Vision3 250D + 2383 (65mm)", 11, 0, 1, 5, 0.35, 0.30, 0.05, 0, 0},
    {"IMAX Night - Vision3 500T + 2383 (IMAX 15/70)", 13, 0, 1, 6, 0.35, 0.35, 0.10, 0, 0},
    {"Indie 16mm - Vision3 500T Push +1 + 2383", 13, 1, 1, 1, 0.35, 0.45, 0.10, 0, 0},
    {"Documentary Super 16 - Vision3 250D + 3513", 11, 0, 3, 2, 0.35, 0.35, 0.05, 0, 0},
    {"Home Movie Super 8 - Ektachrome 100D", 14, 0, 11, 0, 0.35, 0.30, 0.10, 0, 0},
    {"Soft Cinema - Fuji Eterna 500T + 3513", 26, 0, 3, 3, 0.30, 0.30, 0.05, 0, 0},
    {"Vivid 16mm - Fuji Eterna Vivid 500 + 3521XD", 27, 0, 4, 1, 0.35, 0.40, 0.05, 0, 0},
    {"Gritty War - Vision3 500T Bleach Bypass + 2383", 13, 6, 1, 3, 0.45, 0.30, 0.0, 0, 0},
    {"Silver Drama - Vision3 250D Silver Retention + 2393", 11, 7, 2, 3, 0.35, 0.30, 0.0, 0, 0},
    {"Neon Night - CineStill 800T (Frontier scan)", 35, 0, 6, 4, 0.35, 0.45, 0.15, 0, 0},
    {"Daylight Glow - CineStill 50D (Noritsu scan)", 36, 0, 7, 4, 0.25, 0.40, 0.10, 0, 0},
    {"Portrait - Kodak Portra 400 (Noritsu scan)", 17, 0, 7, 4, 0.30, 0.30, 0.05, 0, 0},
    {"Fine Portrait - Kodak Portra 160 (Endura print)", 16, 0, 8, 4, 0.25, 0.30, 0.05, 0, 0},
    {"Pastel - Fujifilm Pro 400H (Frontier scan)", 29, 0, 6, 4, 0.30, 0.30, 0.05, 0, 0},
    {"Golden Summer - Kodak Gold 200 (Frontier scan)", 20, 0, 6, 4, 0.35, 0.30, 0.05, 0, 0},
    {"Vivid Landscape - Kodak Ektar 100 (Noritsu scan)", 19, 0, 7, 4, 0.20, 0.30, 0.0, 0, 0},
    {"Everyday Fuji - Superia X-TRA 400 (Frontier scan)", 30, 0, 6, 4, 0.35, 0.30, 0.05, 0, 0},
    {"Slide Film - Fujifilm Velvia 50 (projection)", 32, 0, 11, 4, 0.20, 0.20, 0.0, 0, 0},
    {"Cross Process - Ektachrome E100 in C-41", 23, 8, 6, 4, 0.35, 0.30, 0.05, 0, 0},
    {"Purple Dream - LomoChrome Purple", 41, 0, 7, 4, 0.35, 0.30, 0.05, 0, 0},
    {"Muted City - LomoChrome Metropolis", 42, 0, 7, 4, 0.35, 0.30, 0.0, 0, 0},
    {"Lomo Street - Lomography Color Negative 400", 39, 0, 6, 4, 0.40, 0.30, 0.05, 0, 0},
    {"Experimental Glow - Harman Phoenix 200", 51, 0, 6, 4, 0.40, 0.45, 0.10, 0, 0},
    {"Film Noir 35mm - Double-X 5222 + 2302", 15, 0, 5, 3, 0.40, 0.30, 0.0, 0, 0},
    {"Street B&W - Tri-X 400 Push +1", 24, 1, 10, 4, 0.40, 0.25, 0.0, 0, 0},
    {"Moody B&W - Ilford HP5 Plus Push +2", 46, 2, 10, 4, 0.40, 0.25, 0.0, 0, 0},
    {"Low Light B&W - Ilford Delta 3200", 48, 0, 10, 4, 0.40, 0.25, 0.0, 0, 0},
    {"Fine Art B&W - Acros 100 II (selenium)", 34, 0, 10, 4, 0.30, 0.20, 0.0, 2, 0.40},
    {"Vintage Sepia - Tri-X 400 (sepia)", 24, 0, 10, 4, 0.40, 0.25, 0.0, 1, 0.60},    // ---- v1.4: new film stocks ------------------------------------------------------------------------
    {"Landscape Slide - Fujifilm Velvia 100 (projection)", 55, 0, 11, 4, 0.20, 0.20, 0.0, 0, 0},
    {"Kodachrome Memories - Kodachrome 64 (projection)", 52, 0, 11, 4, 0.25, 0.20, 0.0, 0, 0},
    {"Infrared Dream - Aerochrome III (Noritsu scan)", 54, 0, 7, 4, 0.40, 0.30, 0.05, 0, 0},
    {"Redscale Sunset - Lomography Redscale XR", 61, 0, 6, 4, 0.45, 0.30, 0.05, 0, 0},
    {"Vintage '92 - LomoChrome Color '92 (Frontier scan)", 62, 0, 6, 4, 0.40, 0.30, 0.05, 0, 0},
    {"Lomo Cross Pop - X-Pro Slide 200 in C-41", 63, 0, 6, 4, 0.40, 0.30, 0.05, 0, 0},
    {"Euro Street - Agfa Vista 200 (Frontier scan)", 58, 0, 6, 4, 0.40, 0.30, 0.05, 0, 0},
    {"Night Snap - Fujifilm Natura 1600 (Frontier scan)", 56, 0, 6, 4, 0.45, 0.35, 0.10, 0, 0},
    {"Tropical Warm - Kodak Pro Image 100 (Noritsu scan)", 53, 0, 7, 4, 0.30, 0.30, 0.05, 0, 0},
    {"Ortho B&W Portrait - Ilford Ortho Plus 80", 72, 0, 10, 4, 0.30, 0.20, 0.0, 0, 0},
    {"Infrared B&W Landscape - Rollei Infrared 400", 68, 0, 10, 4, 0.45, 0.35, 0.10, 0, 0},
    {"Hard Noir - Lomography Fantome Kino 8", 66, 0, 10, 4, 0.35, 0.20, 0.0, 0, 0},
    {"Gritty B&W - Fomapan 400 Push +1", 70, 1, 10, 4, 0.45, 0.25, 0.0, 0, 0},
    // ---- v1.4: colour grades in the style of popular films (film + creative grade) ------------------------
    {"Grade - Blockbuster Teal & Orange", 13, 0, 1, 3, 0.30, 0.35, 0.05, 0, 0,
     "shHue=195 shAmt=0.35 hiHue=35 hiAmt=0.25 sepYH=-4 sepYS=0.1 sepCS=0.15 sepBH=-8 sepGS=-0.25 printerBlue=1"},
    {"Grade - Desert Epic (warm sand, muted sky)", 11, 0, 1, 5, 0.30, 0.30, 0.05, 0, 0,
     "hiHue=40 hiAmt=0.3 shHue=30 shAmt=0.15 sepBS=-0.35 sepGS=-0.4 toneSat=0.9 printerRed=2 printerBlue=-3"},
    {"Grade - Neon Noir (amber haze, 2049 style)", 13, 0, 1, 3, 0.30, 0.40, 0.15, 0, 0,
     "hiHue=32 hiAmt=0.45 shHue=20 shAmt=0.2 sepBH=10 sepBS=-0.3 fade=0.1 toneSat=0.9"},
    {"Grade - Code Green (Matrix style)", 13, 0, 1, 3, 0.35, 0.30, 0.0, 0, 0,
     "shHue=120 shAmt=0.35 midHue=110 midAmt=0.2 hiHue=90 hiAmt=0.15 toneSat=0.8 printerGreen=4"},
    {"Grade - Thriller Yellow-Green (Fincher style)", 11, 7, 2, 3, 0.30, 0.25, 0.0, 0, 0,
     "shHue=160 shAmt=0.2 hiHue=70 hiAmt=0.25 toneSat=0.75 sepYH=6 printBlack=0.3"},
    {"Grade - Symmetric Pastel (Wes style)", 16, 0, 1, 3, 0.25, 0.25, 0.0, 0, 0,
     "hiHue=45 hiAmt=0.2 midHue=20 midAmt=0.1 sepRS=0.1 sepYS=0.2 sepBS=-0.2 sepCH=-8 fade=0.15 printContrast=0.9"},
    {"Grade - Moonlight Duotone (cyan-magenta)", 13, 0, 1, 3, 0.35, 0.35, 0.05, 0, 0,
     "shHue=190 shAmt=0.4 hiHue=320 hiAmt=0.2 sepMS=0.2 sepCS=0.2 toneSat=1.1"},
    {"Grade - Sepia Heat (Mexico filter)", 11, 0, 1, 3, 0.35, 0.30, 0.05, 0, 0,
     "hiHue=45 hiAmt=0.55 midHue=40 midAmt=0.35 shHue=35 shAmt=0.25 toneSat=0.85 printerBlue=-6"},
    {"Grade - Cold Thriller Blue", 13, 0, 1, 3, 0.35, 0.30, 0.0, 0, 0,
     "shHue=210 shAmt=0.4 hiHue=200 hiAmt=0.2 toneSat=0.7 printerBlue=4 printerRed=-2"},
    {"Grade - Hong Kong Neon (green-red, Wong Kar-wai style)", 35, 1, 6, 3, 0.40, 0.45, 0.15, 0, 0,
     "shHue=150 shAmt=0.3 hiHue=15 hiAmt=0.2 sepRS=0.2 sepGH=-10 sepGS=0.2"},
    {"Grade - Pink Dream (Barbie style)", 19, 0, 7, 4, 0.20, 0.25, 0.05, 0, 0,
     "midHue=330 midAmt=0.2 hiHue=340 hiAmt=0.2 sepMS=0.4 sepRH=-8 sepRS=0.2 vibrance=0.3"},
    {"Grade - Purple Glitter Night (Euphoria style)", 35, 0, 7, 4, 0.35, 0.45, 0.20, 0, 0,
     "shHue=270 shAmt=0.4 hiHue=300 hiAmt=0.25 sepMS=0.3 sepBH=15 vibrance=0.2"},
    {"Grade - 80s Retro (Stranger style 16mm)", 20, 0, 1, 1, 0.40, 0.35, 0.10, 0, 0,
     "shHue=230 shAmt=0.25 hiHue=20 hiAmt=0.25 sepRS=0.2 fade=0.1"},
    {"Grade - Post-Apocalypse Orange-Teal (high contrast)", 11, 0, 2, 3, 0.30, 0.30, 0.05, 0, 0,
     "shHue=190 shAmt=0.45 hiHue=30 hiAmt=0.45 toneSat=1.25 printContrast=1.1"},
    {"Grade - IMAX Black & White Epic", 15, 0, 5, 6, 0.30, 0.25, 0.0, 0, 0, "printContrast=1.05"},
    {"Grade - French Romance (green-red, Amelie style)", 20, 0, 1, 3, 0.35, 0.30, 0.05, 0, 0,
     "shHue=100 shAmt=0.25 hiHue=45 hiAmt=0.3 sepRS=0.3 sepGH=-12 sepGS=0.25 sepBS=-0.4"},
    {"Grade - Seoul Thriller (cool green, Parasite style)", 26, 0, 3, 3, 0.30, 0.25, 0.0, 0, 0,
     "shHue=160 shAmt=0.25 hiHue=80 hiAmt=0.1 toneSat=0.85"},
    {"Grade - 70s Gangster Amber (Godfather style)", 13, 1, 1, 3, 0.40, 0.30, 0.05, 0, 0,
     "hiHue=40 hiAmt=0.4 midHue=35 midAmt=0.25 shHue=30 shAmt=0.2 printBlack=0.4 toneSat=0.85 printerBlue=-5"},
    {"Grade - Spaghetti Western", 11, 1, 1, 1, 0.40, 0.30, 0.05, 0, 0,
     "hiHue=38 hiAmt=0.35 sepBS=-0.3 printContrast=1.1 fade=0.05"},
    // ---- v1.4: popular social media grades ------------------------------------------------------------
    {"Social - Kodak Summer Vibes", 17, 0, 7, 4, 0.30, 0.30, 0.05, 0, 0, "hiHue=40 hiAmt=0.15 vibrance=0.15 printExposure=0.3"},
    {"Social - Classic Chrome (muted)", 28, 0, 6, 4, 0.30, 0.25, 0.0, 0, 0,
     "toneSat=0.75 sepRS=-0.1 sepBH=-6 sepCS=-0.1 shHue=200 shAmt=0.1 printBlack=0.2"},
    {"Social - Classic Neg (Fuji style)", 30, 0, 6, 4, 0.35, 0.30, 0.0, 0, 0,
     "shHue=170 shAmt=0.2 hiHue=40 hiAmt=0.15 sepRS=0.1 sepGH=8 printContrast=1.08"},
    {"Social - Moody Teal (faded)", 18, 0, 7, 4, 0.35, 0.30, 0.0, 0, 0,
     "shHue=195 shAmt=0.3 fade=0.25 toneSat=0.8 sepGS=-0.4 sepBH=-6 printExposure=-0.3"},
    {"Social - Clean Girl Soft", 16, 0, 7, 4, 0.20, 0.25, 0.05, 0, 0,
     "printExposure=0.35 fade=0.1 toneSat=0.9 hiHue=30 hiAmt=0.1 sepYS=-0.1 printContrast=0.9"},
    {"Social - Golden Hour Glow", 20, 0, 6, 4, 0.30, 0.40, 0.25, 0, 0, "hiHue=38 hiAmt=0.35 midHue=30 midAmt=0.15 vibrance=0.1"},
    {"Social - Dark Academia (brown vintage)", 22, 0, 8, 4, 0.40, 0.30, 0.0, 0, 0,
     "hiHue=35 hiAmt=0.3 shHue=25 shAmt=0.2 toneSat=0.7 fade=0.12 sepGS=-0.4 sepBS=-0.4"},
    {"Social - Cottagecore Pastel", 29, 0, 6, 4, 0.30, 0.30, 0.05, 0, 0,
     "printExposure=0.3 fade=0.15 sepGH=6 sepGS=-0.15 hiHue=50 hiAmt=0.15 toneSat=0.9"},
    {"Social - Korean Cafe (airy bright)", 29, 0, 7, 4, 0.25, 0.25, 0.05, 0, 0,
     "printExposure=0.45 printContrast=0.85 toneSat=0.85 shHue=190 shAmt=0.1 hiHue=40 hiAmt=0.1"},
    {"Social - Japanese Airy (overexposed film)", 31, 0, 6, 4, 0.30, 0.25, 0.05, 0, 0,
     "printExposure=0.6 printContrast=0.85 sepGH=10 sepCS=0.1 shHue=180 shAmt=0.15 fade=0.1"},
    {"Social - Tokyo Night Neon", 35, 0, 6, 4, 0.35, 0.45, 0.20, 0, 0, "shHue=210 shAmt=0.3 sepMS=0.2 sepCS=0.2 vibrance=0.2"},
    {"Social - Y2K Digicam Flash", 0, 0, 7, 4, 0.10, 0.10, 0.0, 0, 0,
     "hiHue=210 hiAmt=0.1 shHue=220 shAmt=0.2 printContrast=1.15 vibrance=0.2"},
    {"Social - 90s Disposable Camera", 31, 1, 6, 4, 0.45, 0.35, 0.05, 0, 0,
     "sepGH=8 shHue=160 shAmt=0.2 hiHue=45 hiAmt=0.15 printContrast=1.1 fade=0.05"},
    {"Social - Faded Matte Film", 17, 0, 7, 4, 0.30, 0.25, 0.0, 0, 0, "fade=0.35 toneSat=0.85 shHue=200 shAmt=0.15"},
    {"Social - Wedding Soft Warm", 16, 0, 8, 4, 0.20, 0.25, 0.05, 0, 0, "hiHue=35 hiAmt=0.15 printContrast=0.92 sepYS=-0.05 vibrance=0.05"},
    {"Social - Street Night Cinematic", 13, 0, 7, 4, 0.35, 0.35, 0.10, 0, 0, "shHue=190 shAmt=0.35 hiHue=30 hiAmt=0.2 sepGS=-0.3 sepYS=0.1"},
    {"Social - Travel Vivid", 19, 0, 7, 4, 0.20, 0.25, 0.0, 0, 0, "vibrance=0.25 sepBS=0.15 sepCS=0.15 sepGS=0.1 printContrast=1.05"},
    {"Social - Autumn Warm Leaves", 20, 0, 6, 4, 0.35, 0.30, 0.05, 0, 0, "sepGH=-12 sepGS=-0.2 sepYS=0.2 sepRS=0.15 hiHue=35 hiAmt=0.2"},
    {"Social - Winter Cold Film", 30, 0, 6, 4, 0.35, 0.25, 0.0, 0, 0, "shHue=210 shAmt=0.3 hiHue=200 hiAmt=0.1 toneSat=0.8 printerBlue=3"},
};
const int kPresetCount = (int)(sizeof(kPresets) / sizeof(kPresets[0]));

std::string presetOptions() {
    std::string o;
    for (int i = 0; i < kPresetCount; i++) { if (i) o += '|'; o += kPresets[i].name; }
    return o;
}

// ---------------------------------------------------------------------------
//  colour stages (exactly the chain of DCTL nodes 01..07 / 08)
// ---------------------------------------------------------------------------
//  The plug-ins made from the table above:
//    All-in-One : everything
//    Color      : log -> grade -> film -> print -> display.  No halation / bloom / grain: per pixel
//                 colour only, the lightest node
//    Texture    : halation, bloom, grain, gate weave on a graded (display) picture; goes after Color,
//                 on one clip or once on a whole timeline / adjustment clip
//  Parameters a plug-in does not show keep a fixed value.
// ---------------------------------------------------------------------------
enum Variant { V_ALL, V_COLOR, V_TEXTURE, V_COUNT };
struct VariantInfo { const char* id; const char* label; const char* description; };
const VariantInfo kVariants[V_COUNT] = {
    {"com.davifilm.AllInOne", "DaviFilm All-in-One",
     "Every DaviFilm tool in one node: camera log input, white balance, contrast, RGB mixer, "
     "colour separation, tone, film stock, halation, bloom, grain, display output, plus "
     "false colour / greyscale / effect views."},
    {"com.davifilm.Color", "DaviFilm Color (light)",
     "The colour half of DaviFilm All-in-One: camera log input, balance, contrast, colour tools, film negative, "
     "print and display output - without halation, bloom and grain.  Very light.  Add DaviFilm Texture on the "
     "next node for those."},
    {"com.davifilm.Texture", "DaviFilm Texture (halation + grain)",
     "The texture half of DaviFilm All-in-One: halation, bloom, grain, gate weave and flicker with the character "
     "of the chosen stock, for a picture that is already graded (Rec.709 ...).  Put it after DaviFilm Color or any "
     "other grade, or once on an adjustment clip; switch it off while editing."},
};
bool shows(Variant k, const Def& d) {
    const bool texture = d.group == G_HAL || d.group == G_BLOOM || d.group == G_GRAIN;
    if (k == V_ALL) return true;
    if (d.id == NODE_ROLE) return false;
    if (k == V_COLOR) return !texture;
    return texture || d.group == G_VIEW || d.id == LOOK_PRESET || d.id == STOCK || d.id == PROCESS || d.id == PROC_AMT || d.id == DISPLAY;
}
// value of a parameter the plug-in does not show
double hiddenValue(Variant k, const Def& d) {
    if (k == V_COLOR && (d.id == HAL_ON || d.id == BLOOM_ON || d.id == GRAIN_ON || d.id == GATE_WEAVE || d.id == FLICKER)) return 0.0;
    return d.def;
}
const char* groupLabel(Variant k, int g) {
    if (k != V_ALL && g == G_PRESET) return "Look Preset";
    if (k == V_TEXTURE && g == G_FILM) return "Film Stock  (grain + halation character)";
    if (k == V_TEXTURE && g == G_OUT) return "Picture Format  (of the graded picture)";
    const char* l = kGroupNames[g][1];
    if (k == V_TEXTURE) if (const char* dot = std::strstr(l, ". ")) return dot + 2;       // no section numbers
    return l;
}

// DaviFilm Texture: graded display picture <-> scene light in DaVinci Intermediate, exact inverses
// of each other (the neutral film curve per channel), so highlights glow like light, not like paint
// white of the display curve: 4.5 stops over grey (a print's white), so halation and bloom are as strong
// as in the All-in-One node, where they see the camera's light
const float kTextureWhite = 4.5f;
DFMat3 invert(const DFMat3& m) {
    const float3 a = df_mul(m, make_float3(1, 0, 0)), b = df_mul(m, make_float3(0, 1, 0)), c = df_mul(m, make_float3(0, 0, 1));
    auto cross = [](float3 p, float3 q) { return make_float3(p.y * q.z - p.z * q.y, p.z * q.x - p.x * q.z, p.x * q.y - p.y * q.x); };
    const float3 r0 = cross(b, c), r1 = cross(c, a), r2 = cross(a, b);
    const float d = 1.0f / (a.x * r0.x + a.y * r0.y + a.z * r0.z);
    return df_m3(r0.x * d, r0.y * d, r0.z * d, r1.x * d, r1.y * d, r1.z * d, r2.x * d, r2.y * d, r2.z * d);
}
float3 displayToDI(float3 v, int disp, const DFMat3& toDwg) {
    auto inv = [&](float x) { return df_tone_inverse(df_display_decode(x, disp), DF_TONE_C, DF_TONE_MID, DF_TONE_TOE, kTextureWhite); };
    // smooth past black and white: a picture is full of pixels at exactly 0 and 1, and a corner in
    // the curve there would sit inside a LUT cell (wrong light for every clipped highlight)
    const float w = inv(1.0f), slope = std::log(w / inv(0.98f)) / 0.02f;
    auto f = [&](float x) { return x < 0.0f ? -inv(-x) : (x > 1.0f ? w * std::exp((x - 1.0f) * slope) : inv(x)); };
    return df_di_encode3(df_mul(toDwg, make_float3(f(v.x), f(v.y), f(v.z))));
}
float3 diToDisplayLinear(float3 di, const DFMat3& toDisplay) {
    const float3 l = df_mul(toDisplay, df_di_decode3(di));
    auto f = [](float x) { return x <= 0.0f ? x : df_tone_apply(x, DF_TONE_C, DF_TONE_MID, DF_TONE_TOE, kTextureWhite); };
    return make_float3(f(l.x), f(l.y), f(l.z));
}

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
    AllInOneEffect(OfxImageEffectHandle h, Variant k) : DFEffectBase(h), kind_(k) {}

    void render(const OFX::RenderArguments& args) override {
        GradeParams g;
        fetchAll(args.time, g.v);
        const double* v = g.v;
        auto f = [&](Param p) { return (float)v[p]; };
        auto on = [&](Param p) { return v[p] > 0.5; };

        const bool texture = kind_ == V_TEXTURE;       // the picture is graded already: no colour stages
        DFPipe P;
        if (texture) {
            const int disp = (int)v[DISPLAY];
            const DFMat3 toDwg = invert(df_dwg_to_display(disp));
            P.grade.name = "texture.in";
            P.grade.fn = [=](float3 c) { return displayToDI(c, disp, toDwg); };
            P.grade.key = {(double)disp};
        } else {
            P.grade.name = "aio.grade";
            P.grade.fn = [g](float3 c) { return aioGrade(g, c); };
            for (int p = CAMERA; p <= DENSITY; p++) P.grade.key.push_back(v[p]);
            P.grade.key.push_back(on(FILM_ON) ? v[FILM_EXPO] : 0.0);
        }

        // black & white picture: monochrome switch, a B&W negative or a B&W print.
        // Everything after it stays neutral (no colour grain, halation, print tint).
        const int stock = std::min(std::max((int)v[STOCK], 0), DF_NEG_COUNT - 1);
        const int proc = (int)v[PROCESS];
        const float procAmt = f(PROC_AMT);
        const int print = std::min(std::max((int)v[PRINT], 0), DF_PRINT_COUNT - 1);
        const bool monoSwitch = on(MIX_ON) && on(MONO);
        DFStock neg = df_process_stock(df_neg_stock(on(FILM_ON) ? stock : DF_STOCK_NEUTRAL), on(FILM_ON) ? proc : 0, procAmt);
        const bool printOn = !texture && on(OUT_ON) && print != DF_PRINT_NONE;
        const bool mono = monoSwitch || (on(FILM_ON) && neg.mono > 0.5f) || (printOn && df_print_stock(print).mono > 0.5f);

        const bool phys = (int)v[FILM_MODEL] == 0;
        const int fm = monoSwitch ? 1 : 0;
        // the negative the print stage reads (no film section = the ideal neutral negative)
        const int pStock = on(FILM_ON) ? stock : 0, pProc = on(FILM_ON) ? proc : 0;
        const float pAmt = on(FILM_ON) ? procAmt : 1.0f, pCon = on(FILM_ON) ? f(FILM_CON) : 1.0f;
        if (on(FILM_ON) && !texture) {
            const float st = f(STRENGTH), co = f(FILM_CON), sa = f(FILM_SAT), wa = f(WARMTH);
            P.film.name = phys ? "film.phys" : "film";
            if (phys) {
                const DFFilm nf = df_fs_prepare(stock, proc, procAmt, co);
                P.film.fn = [=](float3 d) {
                    float3 o = df_di_encode3(df_fs_negative_with(nf, df_di_decode3(d), sa, wa, fm));
                    return st >= 0.999f ? o : df_lerp3(d, o, st);
                };
            } else {
                P.film.fn = [=](float3 d) { return df_di_encode3(df_negative(df_di_decode3(d), stock, proc, procAmt, st, co, sa, wa, fm)); };
            }
            P.film.key = {(double)stock, (double)proc, procAmt, st, co, sa, wa, (double)fm};
        }
        if (texture) {
            const int disp = (int)v[DISPLAY];
            const DFMat3 toDisplay = df_dwg_to_display(disp);
            P.output.name = "texture.out";
            P.output.fn = [=](float3 d) { return diToDisplayLinear(d, toDisplay); };
            P.output.key = {(double)disp};
            P.output.encode = disp;
            P.output.gamut = 1.0f;
        } else if (on(OUT_ON)) {
            const int disp = (int)v[DISPLAY], curve = (int)v[CURVE];
            const float oc = f(OUT_CON), mid = f(MID_GREY), toe = f(TOE), wh = f(WHITE), os = f(OUT_SAT), hp = f(HUE_PRESERVE), ga = f(GAMUT);
            const int mo = mono ? 1 : 0;
            if (printOn) {
                const float pe = f(PRINT_EXPO), lr = f(LIGHT_R), lg = f(LIGHT_G), lb = f(LIGHT_B), pc = f(PRINT_CON),
                            pk = f(PRINT_BLACK), pr = f(PRINT_ROLL), ps = f(PRINT_SAT), pf = f(PRINT_FLASH), ta = f(TONE_AMT),
                            pm = f(PRINT_MIX);
                const int tn = (int)v[TONING];
                const int pproc = (int)v[PRINT_PROC];
                const float psil = pproc == 1 ? f(PRINT_SILVER) : (pproc == 2 ? 0.45f * f(PRINT_SILVER) : 0.0f);
                P.output.name = phys ? "print.phys" : "print";
                // steep print curves (slides, bleach bypass): accept LUT error under 1 code value of 8 bits (smooth, invisible)
                if (phys) P.output.tol = 4.0e-3f;
                const DFFilm pf0 = df_fs_prepare(pStock, pProc, pAmt, pCon);
                const DFPrintRef pref = df_fs_print_ref(pf0, print);
                P.output.fn = [=](float3 d) {
                    float3 l = df_di_decode3(d);
                    float3 o;
                    if (phys) {
                        float3 w = df_fs_print_with(pf0, pref, l, print, make_float3(lr, lg, lb), pe, pc, pk, pr, pf, psil, mo);
                        if (ps != 1.0f) w = df_saturation(w, ps);
                        w = df_toning(w, tn, ta);
                        o = df_mul(df_dwg_to_display(disp), w);
                    } else {
                        o = df_print(l, disp, print, pe, make_float3(lr, lg, lb), pc, pk, pr, ps, pf, tn, ta, mo);
                    }
                    if (pm < 0.999f) {
                        float3 n = mo ? df_output_tonemap_mono(l, disp, curve, oc, mid, toe, wh)
                                      : df_output_tonemap(l, disp, curve, oc, mid, toe, wh, os, hp);
                        o = df_lerp3(n, o, pm);
                    }
                    return o;
                };
                P.output.key = {(double)disp, (double)print, pe, lr, lg, lb, pc, pk, pr, ps, pf, (double)tn, ta, pm, (double)mo,
                                phys ? 1.0 : 0.0, (double)pStock, (double)pProc, pAmt, pCon, psil};
                if (pm < 0.999f) for (double x : {(double)curve, (double)oc, (double)mid, (double)toe, (double)wh, (double)os, (double)hp})
                    P.output.key.push_back(x);
                // split view 'before': the display curve without the print
                P.beforeOut.name = "tonemap";
                P.beforeOut.fn = [=](float3 d) {
                    float3 l = df_di_decode3(d);
                    return mo ? df_output_tonemap_mono(l, disp, curve, oc, mid, toe, wh)
                              : df_output_tonemap(l, disp, curve, oc, mid, toe, wh, os, hp);
                };
                P.beforeOut.key = {(double)disp, (double)curve, oc, mid, toe, wh, os, hp, (double)mo};
                P.beforeOut.encode = disp;
                P.beforeOut.gamut = ga;
            } else {
                P.output.name = "tonemap";
                P.output.fn = [=](float3 d) {
                    float3 l = df_di_decode3(d);
                    return mo ? df_output_tonemap_mono(l, disp, curve, oc, mid, toe, wh)
                              : df_output_tonemap(l, disp, curve, oc, mid, toe, wh, os, hp);
                };
                P.output.key = {(double)disp, (double)curve, oc, mid, toe, wh, os, hp, (double)mo};
            }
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
        P.info = (int)v[VIEW] == DV_COUNT;             // Performance Info = the final picture + text
        const int view = P.info ? DV_FINAL : (int)v[VIEW];
        const bool card = view == DV_CARD;
        // film format: grain size (from the stock and the picture width) and strength, halation spread
        const int fmt = (int)v[FORMAT];
        const OfxRectD rod = srcClip_->getRegionOfDefinition(args.time);
        const float widthPx = std::max(1.0f, (float)((rod.x2 - rod.x1) * args.renderScale.x));
        // grain / halation character of the stock (also with the Film section off: neutral values)
        const DFStockFx fx = on(FILM_ON) ? df_stock_fx(stock) : df_mkfx(0.45f, 1.0f, 0.0f, 1.0f, 0.0f);
        P.halOn = on(HAL_ON) && f(HAL_AMT) > 0.0f && neg.halation > 0.0f && !card;
        P.halAmt = f(HAL_AMT) * neg.halation;
        P.halRad = f(HAL_RAD) * df_format_halation_scale(fmt) * fx.rad;
        P.halThr = f(HAL_THR); P.halHue = f(HAL_HUE) + fx.hue; P.halSat = mono ? 0.0f : f(HAL_SAT);
        P.halCore = fx.core;
        P.bloomOn = on(BLOOM_ON) && f(BLOOM_AMT) > 0.0f && !card;
        P.bloomAmt = f(BLOOM_AMT); P.bloomRad = f(BLOOM_RAD); P.bloomThr = f(BLOOM_THR);
        P.grainOn = on(GRAIN_ON);
        P.grainAmt = f(GRAIN_AMT) * neg.grain * df_format_grain_gain(fmt);
        P.grainSize = df_format_grain_px(fmt, neg.grainUm, widthPx);
        P.grainChroma = mono ? 0.0f : std::min(f(GRAIN_COLOR) * fx.chroma, 1.0f); P.grainShadow = f(GRAIN_SHADOW);
        {
            // colour film: the blue-sensitive (top, fastest) layer has the coarsest grain, green the finest
            const float r = fx.rough + 0.45f * f(GRAIN_TEXTURE);
            P.grainRough = mono ? df_f3(r) : make_float3(r, r - 0.08f, r + 0.15f);
        }
        {
            // gate weave + flicker: smooth drift (incommensurate sines) + a little frame-to-frame jitter
            const double t = args.time;
            auto jit = [](double tt, unsigned k) { return (float)(df_hash_u((unsigned)(int)std::floor(tt) * 2654435761u + k) & 0xFFFFu) / 32767.5f - 1.0f; };
            const float A = f(GATE_WEAVE) * 0.0009f * widthPx;
            P.weaveX = A * (0.5f * (float)std::sin(0.73 * t + 1.3) + 0.3f * (float)std::sin(1.91 * t + 4.1) + 0.2f * jit(t, 11u));
            P.weaveY = 0.6f * A * (0.5f * (float)std::sin(0.57 * t + 2.2) + 0.3f * (float)std::sin(2.37 * t + 0.7) + 0.2f * jit(t, 23u));
            P.flicker = f(FLICKER) * 0.06f * DF_DI_STOP * (0.6f * jit(t, 37u) + 0.4f * (float)std::sin(1.3 * t));
        }
        int seed = (int)v[GRAIN_SEED];
        if (on(GRAIN_ANIMATE)) seed = (int)(((unsigned)seed + (unsigned)((int)std::floor(args.time) * 7919)) % 1000003u);
        P.seed = seed;
        P.cardGrainScale = f(BOOST) * 0.5f;
        P.view = view; P.split = f(SPLIT); P.boost = f(BOOST);
        P.gpu = on(GPU_ON);
        P.residual = texture;
        P.splitBeforeIsSource = texture;
        P.legend = on(LEGEND); P.zebraHi = f(ZEBRA_HI); P.zebraLo = f(ZEBRA_LO);
        P.inspectBeforeGrain = true;
        renderPipe(args, P);
    }

    // a look preset / node role fills in other parameters (only when the user picks it)
    void changedParam(const OFX::InstanceChangedArgs& args, const std::string& name) override {
        if (args.reason != OFX::eChangeUserEdit) return;
        if (name == "lookPreset") {
            int i = 0; fetchChoiceParam(name)->getValue(i);
            if (i > 0 && i < kPresetCount) applyPreset(kPresets[i]);
        } else if (name == "nodeRole") {
            int r = 0; fetchChoiceParam(name)->getValue(r);
            applyRole(r);
        }
    }

private:
    // (a preset also sets parameters this plug-in does not have)
    bool has(const std::string& n) const {
        for (const Def& d : kDefs) if (n == d.name) return shows(kind_, d);
        return false;
    }
    void setB(const char* n, bool x) { if (has(n)) fetchBooleanParam(n)->setValue(x); }
    void setC(const char* n, int x) { if (has(n)) fetchChoiceParam(n)->setValue(x); }
    void setD(const char* n, double x) { if (has(n)) fetchDoubleParam(n)->setValue(x); }
    void setI(const char* n, int x) { if (has(n)) fetchIntParam(n)->setValue(x); }

    void applyPreset(const LookPreset& L) {
        setB("filmOn", true); setC("stock", L.stock); setC("process", L.process); setD("processAmount", 1);
        setD("strength", 1); setD("filmContrast", 1); setD("filmSat", 1); setD("warmth", 0);
        setB("outOn", true); setC("print", L.print); setD("printExposure", 0);
        setD("printerRed", 0); setD("printerGreen", 0); setD("printerBlue", 0);
        setD("printContrast", 1); setD("printBlack", 0); setD("printRolloff", 0); setD("printSat", 1);
        setD("printFlash", 0); setC("toning", L.toning); setD("toningAmount", L.toning ? L.toningAmount : 0.5);
        setD("printStrength", 1);
        setC("filmFormat", L.format); setB("grainOn", true); setD("grainAmount", L.grain);
        setB("halOn", true); setD("halAmount", L.halation);
        setB("bloomOn", L.bloom > 0); setD("bloomAmount", L.bloom);
        // creative grade: reset the tone + colour separation sections (exposure, white balance and contrast
        // of the shot stay), then apply the preset's own values
        for (const Def& d : kDefs)
            if ((d.id >= SH_HUE && d.id <= DENSITY) || (d.id >= S_RH && d.id <= GLOBAL_SAT)) setD(d.name, d.def);
        setB("toneOn", true); setB("sepOn", true);
        for (const char* g = L.grade; g && *g;) {
            while (*g == ' ') g++;
            const char* eq = std::strchr(g, '=');
            if (!eq) break;
            const std::string key(g, eq - g);
            char* end = nullptr;
            const double x = std::strtod(eq + 1, &end);
            if (end == eq + 1) break;
            g = end;
            for (const Def& d : kDefs) {
                if (key != d.name) continue;
                if (d.type == 'd') setD(d.name, x);
                else if (d.type == 'b') setB(d.name, x > 0.5);
                else if (d.type == 'c') setC(d.name, (int)x);
                else setI(d.name, (int)x);
            }
        }
    }

    void applyRole(int r) {
        static const char* grade[] = {"wbOn", "conOn", "mixOn", "sepOn", "toneOn"};
        static const char* look[] = {"filmOn", "halOn", "bloomOn", "grainOn", "outOn"};
        if (r == 1) {                       // node 1: camera decode + balance, outputs DaVinci Intermediate log
            for (const char* n : grade) setB(n, true);
            for (const char* n : look) setB(n, false);
        } else if (r == 2) {                // node 2: reads DaVinci Intermediate from node 1, film look -> display
            setC("camera", 0); setD("exposure", 0);
            for (const char* n : grade) setB(n, false);
            for (const char* n : look) setB(n, true);
        } else if (r == 3) {
            for (const char* n : grade) setB(n, true);
            for (const char* n : look) setB(n, true);
        }
    }

    void fetchAll(double t, double* v) {
        for (const Def& d : kDefs) {
            if (!shows(kind_, d)) { v[d.id] = hiddenValue(kind_, d); continue; }
            switch (d.type) {
            case 'd': { double x = 0; fetchDoubleParam(d.name)->getValueAtTime(t, x); v[d.id] = x; break; }
            case 'i': { int x = 0; fetchIntParam(d.name)->getValueAtTime(t, x); v[d.id] = x; break; }
            case 'b': { bool x = false; fetchBooleanParam(d.name)->getValueAtTime(t, x); v[d.id] = x ? 1.0 : 0.0; break; }
            default:  { int x = 0; fetchChoiceParam(d.name)->getValueAtTime(t, x); v[d.id] = x; break; }
            }
        }
    }

    const Variant kind_;
};

template <Variant K>
class AllInOneFactory : public OFX::PluginFactoryHelper<AllInOneFactory<K>> {
public:
    AllInOneFactory() : OFX::PluginFactoryHelper<AllInOneFactory<K>>(kVariants[K].id, DF_VERSION_MAJOR, DF_VERSION_MINOR) {}
    void load() override {}
    void unload() override { DFThreadPool::get().shutdown(); DFFrameBuffer::purge(); }

    void describe(OFX::ImageEffectDescriptor& desc) override {
        dfDescribeCommon(desc, kVariants[K].label, kVariants[K].description, "DaviFilm");
        dfDescribeGpu(desc);
    }

    void describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum) override {
        dfDefineClips(desc);
        OFX::PageParamDescriptor* page = desc.definePageParam("Controls");
        OFX::GroupParamDescriptor* groups[G_COUNT];
        for (int i = 0; i < G_COUNT; i++) {
            groups[i] = nullptr;
            bool used = false;
            for (const Def& d : kDefs) used = used || (d.group == i && shows(K, d));
            if (!used) continue;
            const char* label = groupLabel(K, i);
            groups[i] = desc.defineGroupParam(kGroupNames[i][0]);
            groups[i]->setLabels(label, label, label);
            groups[i]->setOpen(kGroupNames[i][2][0] == '1' || K == V_TEXTURE);
            if (page) page->addChild(*groups[i]);
        }
        for (const Def& d : kDefs) {
            if (!shows(K, d)) continue;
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
                std::string opts(d.id == LOOK_PRESET ? presetOptions() : std::string(d.options));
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
        return new AllInOneEffect(handle, K);
    }
};

}  // namespace

void dfRegisterAllInOne(OFX::PluginFactoryArray& ids) {
    static AllInOneFactory<V_ALL> all;
    static AllInOneFactory<V_COLOR> color;
    static AllInOneFactory<V_TEXTURE> texture;
    ids.push_back(&all);
    ids.push_back(&color);
    ids.push_back(&texture);
}
