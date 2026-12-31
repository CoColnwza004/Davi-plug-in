// =============================================================================
//  DaviFilm OFX  -  OpenFX plug-in bundle for DaVinci Resolve (and other hosts)
//
//  Group "DaviFilm"        : DaviFilm All-in-One (every tool in one node)
//                            DaviFilm Color + DaviFilm Texture (the same, split in two)
//                            DaviFilm RapidGrade
//  Group "DaviFilm Nodes"  : one effect per DCTL, for the node-by-node PowerGrade
//
//  The colour code is the DCTL code itself (DaviFilm_Core.h, the .dctl bodies
//  via tools/gen_ofx_nodes.py).  Speed (see df_fast.h / df_engine.h):
//    * colour-only nodes are baked into a 3D LUT when a parameter changes
//    * spatial nodes (film look, halation, grain, RapidGrade, All-in-One) run
//      on the DaviFilm engine: LUT colour stages, reduced-grid blur, row grain
//    * one persistent thread pool for everything
// =============================================================================
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

#include "ofxsImageEffect.h"

#include "dctl_compat.h"
#include "DaviFilm_Core.h"
#include "DaviFilm_Film.h"
#include "df_nodes.inc"
#include "df_engine.h"
#include "DaviFilmOFX.h"
#ifdef DF_HAS_METAL
#include "df_gpu.h"
#include "df_metal.h"
#endif

namespace {

// the display a node encodes for (its "Display" menu), or -1
template <class T> auto nodeDisplayImpl(const T& n, int) -> decltype((int)n.uiDisplay) { return (int)n.uiDisplay; }
template <class T> int nodeDisplayImpl(const T&, long) { return -1; }
template <class T> int nodeDisplay(const T& n, int) { return nodeDisplayImpl(n, 0); }

// ---------------------------------------------------------------------------
//  the spatial DCTL nodes mapped onto the engine
// ---------------------------------------------------------------------------
template <class N>
bool dfMakePipe(const N&, DFPipe&, float) { return false; }

bool dfMakePipe(const DFN_07_DaviFilm_FilmLook& n, DFPipe& P, float renderScale) {
    const float expo = _exp2f(n.uiExposure);
    if (expo != 1.0f) {
        P.grade.name = "filmlook.expo";
        P.grade.fn = [expo](float3 c) { return df_di_encode3(df_di_decode3(c) * expo); };
        P.grade.key = {(double)expo};
    }
    const int stock = n.uiStock;
    const float st = n.uiStrength, co = n.uiContrast, sa = n.uiSat, wa = n.uiWarmth;
    P.film.name = "film";
    P.film.fn = [=](float3 d) { return df_di_encode3(df_film_look(df_di_decode3(d), stock, st, co, sa, wa)); };
    P.film.key = {(double)stock, st, co, sa, wa};
    const bool card = n.uiView == 5;
    P.halOn = n.uiHalAmt > 0.0f && !card;
    P.halAmt = n.uiHalAmt; P.halRad = n.uiHalRad; P.halThr = n.uiHalThr; P.halHue = n.uiHalHue; P.halSat = 1.0f;
    P.bloomOn = n.uiBloomAmt > 0.0f && !card;
    P.bloomAmt = n.uiBloomAmt; P.bloomRad = n.uiBloomRad; P.bloomThr = n.uiBloomThr;
    P.grainOn = true; P.grainAmt = n.uiGrainAmt; P.grainSize = std::max(0.5f, n.uiGrainSize * renderScale);
    P.grainChroma = n.uiGrainChroma; P.grainShadow = n.uiGrainShadow; P.seed = n.uiSeed;
    P.cardGrainScale = n.uiBoost * 0.5f;
    P.view = n.uiView;                                   // FilmLook views == engine views 0..8
    P.split = n.uiSplit; P.boost = n.uiBoost;
    return true;
}

bool dfMakePipe(const DFN_DaviFilm_Halation& n, DFPipe& P, float) {
    P.halOn = true;
    P.halAmt = n.uiHalAmt; P.halRad = n.uiHalRad; P.halThr = n.uiHalThr; P.halHue = n.uiHalHue; P.halSat = n.uiHalSat;
    P.bloomOn = n.uiBloomAmt > 0.0f;
    P.bloomAmt = n.uiBloomAmt; P.bloomRad = n.uiBloomRad; P.bloomThr = n.uiHalThr + 0.5f;
    P.haloViewWithBloom = true;
    static const int views[] = {DV_FINAL, DV_SPLIT, DV_HALO, DV_MASK, DV_DIFF};
    P.view = views[std::min(std::max(n.uiView, 0), 4)];
    P.split = n.uiSplit; P.boost = n.uiBoost;
    return true;
}

bool dfMakePipe(const DFN_DaviFilm_Grain& n, DFPipe& P, float renderScale) {
    P.grainOn = true; P.grainAmt = n.uiAmt; P.grainSize = std::max(0.5f, n.uiSize * renderScale);
    P.grainChroma = n.uiChroma; P.grainShadow = n.uiShadow; P.seed = n.uiSeed;
    P.cardGrainScale = 1.0f;
    static const int views[] = {DV_FINAL, DV_SPLIT, DV_GRAIN, DV_CARD};
    P.view = views[std::min(std::max(n.uiView, 0), 3)];
    P.split = n.uiSplit; P.boost = n.uiBoost;
    return true;
}

bool dfMakePipe(const DFN_DaviFilm_RapidGrade& n, DFPipe& P, float renderScale) {
    const int cam = n.uiCam;
    const float expo = _exp2f(n.uiExposure), temp = n.uiTemp, tint = n.uiTint, con = n.uiContrast;
    const float sh = n.uiShadows, hi = n.uiHighlights, sat = n.uiSat;
    P.grade.name = "rapid.grade";
    P.grade.fn = [=](float3 c) {
        float3 lin = df_white_balance(df_camera_to_lin_dwg(c, cam) * expo, temp, tint);
        float3 di = df_contrast(df_di_encode3(lin), con, DF_DI_MID, sh, hi, 0.0f, 0.0f, 0);
        return df_di_encode3(df_saturation(df_di_decode3(di), sat));
    };
    P.grade.key = {(double)cam, expo, temp, tint, con, sh, hi, sat};
    // halation is fed by the exposed camera light (before the grade), as in the DCTL
    P.energySrc.name = "camera.expo";
    P.energySrc.fn = [=](float3 c) { return df_di_encode3(df_camera_to_lin_dwg(c, cam) * expo); };
    P.energySrc.key = {(double)cam, expo};
    const int stock = n.uiStock;
    const float strength = n.uiStrength;
    P.film.name = "film";
    P.film.fn = [=](float3 d) { return df_di_encode3(df_film_look(df_di_decode3(d), stock, strength, 1.0f, 1.0f, 0.0f)); };
    P.film.key = {(double)stock, strength, 1.0, 1.0, 0.0};
    const int disp = n.uiDisplay, curve = n.uiCurve;
    P.output.name = "tonemap";
    P.output.fn = [=](float3 d) {
        return df_output_tonemap(df_di_decode3(d), disp, curve, 1.0f, 42.0f, DF_TONE_TOE, DF_TONE_WHITE, 1.0f, 0.25f);
    };
    P.output.key = {(double)disp, (double)curve, 1.0, 42.0, DF_TONE_TOE, DF_TONE_WHITE, 1.0, 0.25};
    P.output.encode = disp;
    P.output.gamut = 1.0f;
    P.halOn = n.uiHalAmt > 0.0f;
    P.halAmt = n.uiHalAmt; P.halRad = n.uiHalRad; P.halThr = 2.0f; P.halHue = 12.0f; P.halSat = 1.0f;
    P.grainOn = true; P.grainAmt = n.uiGrainAmt; P.grainSize = std::max(0.5f, n.uiGrainSize * renderScale);
    P.grainChroma = 0.3f; P.grainShadow = 0.0f; P.seed = n.uiSeed;
    static const int views[] = {DV_FINAL, DV_SPLIT, DV_HALO, DV_GRAIN, DV_FC_IRE, DV_FC_STOPS, DV_GREY, DV_ZEBRA};
    P.view = views[std::min(std::max(n.uiView, 0), 7)];
    P.split = n.uiSplit; P.boost = 2.0f;
    P.legend = true; P.zebraHi = 95.0f; P.zebraLo = 3.0f;
    return true;
}

// the Output node: tone map in a LUT, gamut mapping + display encoding per pixel
bool dfMakePipe(const DFN_08_DaviFilm_Output& n, DFPipe& P, float) {
    const int disp = n.uiDisplay, curve = n.uiCurve;
    const float co = n.uiContrast, mid = n.uiMidpct, toe = n.uiToe, wh = n.uiWhite, sa = n.uiSat, hp = n.uiHuep;
    P.output.name = "tonemap";
    P.output.fn = [=](float3 d) { return df_output_tonemap(df_di_decode3(d), disp, curve, co, mid, toe, wh, sa, hp); };
    P.output.key = {(double)disp, (double)curve, co, mid, toe, wh, sa, hp};
    P.output.encode = disp;
    P.output.gamut = n.uiGamut;
    return true;
}

// ---------------------------------------------------------------------------
//  OFX effect for a generated DCTL node
// ---------------------------------------------------------------------------
const char* kAnimateGrain = "dfAnimateGrain";

// nodes rendered by the engine (dfMakePipe above): these can render on the GPU
template <class N> struct DFUsesEngine { static const bool value = false; };
template <> struct DFUsesEngine<DFN_07_DaviFilm_FilmLook> { static const bool value = true; };
template <> struct DFUsesEngine<DFN_DaviFilm_Halation> { static const bool value = true; };
template <> struct DFUsesEngine<DFN_DaviFilm_Grain> { static const bool value = true; };
template <> struct DFUsesEngine<DFN_DaviFilm_RapidGrade> { static const bool value = true; };
template <> struct DFUsesEngine<DFN_08_DaviFilm_Output> { static const bool value = true; };

template <class N>
class DFEffect : public DFEffectBase {
public:
    explicit DFEffect(OfxImageEffectHandle h) : DFEffectBase(h) {}

    void render(const OFX::RenderArguments& args) override {
        N node;
        node.fetch(*this, args.time);
        if (N::hasSeed) {
            bool animate = true;
            fetchBooleanParam(kAnimateGrain)->getValueAtTime(args.time, animate);
            if (animate) node.addSeed((int)std::floor(args.time) * 7919);
        }
        DFPipe P;
        if (dfMakePipe(node, P, (float)args.renderScale.x)) renderPipe(args, P);
        else renderPerPixel(args, node, std::integral_constant<bool, N::textured>());
    }

private:
    // spatial (textured) nodes all run on the engine (dfMakePipe above)
    void renderPerPixel(const OFX::RenderArguments&, N&, std::true_type) { OFX::throwSuiteStatusException(kOfxStatFailed); }

    void renderPerPixel(const OFX::RenderArguments& args, N& node, std::false_type) {
#ifdef DF_HAS_METAL
        if (N::pure && args.isEnabledMetalRender) {       // GPU images: the same LUT in the GPU kernels
            DFPipe P;
            DFStage& st = P.output;
            st.name = N::file();
            node.key(st.key);
            const int disp = nodeDisplay(node, 0);
            if (disp >= 0) {
                st.fn = [node, disp](float3 c) mutable {
                    float3 o = node.transform(0, 0, 0, 0, c.x, c.y, c.z);
                    return make_float3(df_display_decode(o.x, disp), df_display_decode(o.y, disp), df_display_decode(o.z, disp));
                };
                st.encode = disp;
                st.gamut = 0.0f;
            } else {
                st.fn = [node](float3 c) mutable { return node.transform(0, 0, 0, 0, c.x, c.y, c.z); };
            }
            renderPipe(args, P);
            return;
        }
#endif
        if (N::pure) {
            // colour-only node: one 3D LUT lookup per pixel (exact where a LUT is not accurate)
            DFStage st;
            st.name = N::file();
            node.key(st.key);
            const int disp = nodeDisplay(node, 0);
            if (disp >= 0) {
                // display-referred node: the LUT holds display-LINEAR light (smooth near black),
                // encoded per pixel afterwards - gamma-encoded values interpolate badly in the shadows
                st.fn = [node, disp](float3 c) mutable {
                    float3 o = node.transform(0, 0, 0, 0, c.x, c.y, c.z);
                    return make_float3(df_display_decode(o.x, disp), df_display_decode(o.y, disp), df_display_decode(o.z, disp));
                };
                st.encode = disp;
                st.gamut = 0.0f;
                auto lut = luts_.get(0, st);
                const DFEncoder enc(disp, 0.0f);
                auto exact = [node](float3 c) mutable { return node.transform(0, 0, 0, 0, c.x, c.y, c.z); };
                renderPixels(args, [&](int, int, int, int, float3 c) {
                    float3 o;
                    return lut->lookup(c, o) ? enc(o) : exact(c);
                });
            } else {
                st.fn = [node](float3 c) mutable { return node.transform(0, 0, 0, 0, c.x, c.y, c.z); };
                auto lut = luts_.get(0, st);
                renderPixels(args, [&](int, int, int, int, float3 c) { return dfLutOr(*lut, c, st.fn); });
            }
        } else {
            renderPixels(args, [&](int x, int y, int w, int h, float3 c) { return node.transform(w, h, x, y, c.x, c.y, c.z); });
        }
    }
};

std::string pluginIdFor(const char* file) {
    std::string s(file);
    s = s.substr(0, s.rfind('.'));
    for (auto& ch : s) if (!isalnum((unsigned char)ch)) ch = '_';
    return "com.davifilm." + s;
}

template <class N>
class DFFactory : public OFX::PluginFactoryHelper<DFFactory<N>> {
public:
    DFFactory() : OFX::PluginFactoryHelper<DFFactory<N>>(pluginIdFor(N::file()), DF_VERSION_MAJOR, DF_VERSION_MINOR) {}
    void load() override {}
    void unload() override { DFThreadPool::get().shutdown(); DFFrameBuffer::purge(); }

    void describe(OFX::ImageEffectDescriptor& desc) override {
        const bool rapid = std::strstr(N::file(), "RapidGrade") != nullptr;
        dfDescribeCommon(desc, N::label(), N::description(), rapid ? "DaviFilm" : "DaviFilm Nodes");
        if (DFUsesEngine<N>::value || (N::pure && !N::textured)) dfDescribeGpu(desc);
    }

    void describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum) override {
        dfDefineClips(desc);
        OFX::PageParamDescriptor* page = desc.definePageParam("Controls");
        N::describe(desc, page);
        if (N::hasSeed) {
            OFX::BooleanParamDescriptor* a = desc.defineBooleanParam(kAnimateGrain);
            a->setLabels("Animate Grain", "Animate Grain", "Animate Grain");
            a->setHint("New grain pattern on every frame (Seed is added to the frame number).");
            a->setDefault(true);
            a->setAnimates(false);
            if (page) page->addChild(*a);
        }
    }

    OFX::ImageEffect* createInstance(OfxImageEffectHandle handle, OFX::ContextEnum) override {
        return new DFEffect<N>(handle);
    }
};

}  // namespace

// ---------------------------------------------------------------------------
//  shared OFX plumbing
// ---------------------------------------------------------------------------
void dfDescribeCommon(OFX::ImageEffectDescriptor& desc, const char* label, const char* description, const char* group) {
    desc.setLabels(label, label, label);
    desc.setPluginGrouping(group);
    desc.setPluginDescription(description);
    desc.addSupportedContext(OFX::eContextFilter);
    desc.addSupportedContext(OFX::eContextGeneral);
    desc.addSupportedBitDepth(OFX::eBitDepthFloat);
    desc.setSingleInstance(false);
    desc.setHostFrameThreading(false);
    desc.setSupportsMultiResolution(false);
    desc.setSupportsTiles(false);
    desc.setTemporalClipAccess(false);
    desc.setRenderTwiceAlways(false);
    desc.setSupportsMultipleClipPARs(false);
    desc.setRenderThreadSafety(OFX::eRenderFullySafe);
}

void dfDescribeGpu(OFX::ImageEffectDescriptor& desc) {
#ifdef DF_HAS_METAL
    // a host without Metal render ignores it (DaVinci Resolve then passes Metal buffers)
    desc.setSupportsMetalRender(true);
#else
    (void)desc;
#endif
}

void dfDefineClips(OFX::ImageEffectDescriptor& desc) {
    OFX::ClipDescriptor* src = desc.defineClip(kOfxImageEffectSimpleSourceClipName);
    src->addSupportedComponent(OFX::ePixelComponentRGBA);
    src->addSupportedComponent(OFX::ePixelComponentRGB);
    src->setTemporalClipAccess(false);
    src->setSupportsTiles(false);
    src->setIsMask(false);
    OFX::ClipDescriptor* dst = desc.defineClip(kOfxImageEffectOutputClipName);
    dst->addSupportedComponent(OFX::ePixelComponentRGBA);
    dst->addSupportedComponent(OFX::ePixelComponentRGB);
    dst->setSupportsTiles(false);
}

DFEffectBase::DFEffectBase(OfxImageEffectHandle h) : OFX::ImageEffect(h) {
    dstClip_ = fetchClip(kOfxImageEffectOutputClipName);
    srcClip_ = fetchClip(kOfxImageEffectSimpleSourceClipName);
}

void DFEffectBase::getRegionsOfInterest(const OFX::RegionsOfInterestArguments& args, OFX::RegionOfInterestSetter& rois) {
    // spatial effects need the whole frame
    rois.setRegionOfInterest(*srcClip_, srcClip_->getRegionOfDefinition(args.time));
}

bool DFFrameIO::open(OFX::Clip* srcClip, OFX::Clip* dstClip, const OFX::RenderArguments& args) {
    src.reset(srcClip->fetchImage(args.time));
    dst.reset(dstClip->fetchImage(args.time));
    if (!dst || !src) OFX::throwSuiteStatusException(kOfxStatFailed);
    if (src->getPixelDepth() != OFX::eBitDepthFloat || dst->getPixelDepth() != OFX::eBitDepthFloat)
        OFX::throwSuiteStatusException(kOfxStatErrImageFormat);
    sc = src->getPixelComponents() == OFX::ePixelComponentRGBA ? 4 : 3;
    dc = dst->getPixelComponents() == OFX::ePixelComponentRGBA ? 4 : 3;
    b = src->getBounds();
    width = b.x2 - b.x1; height = b.y2 - b.y1;
    const OfxRectI& rw = args.renderWindow;
    const OfxRectI db = dst->getBounds();
    wx1 = std::max(rw.x1, std::max(db.x1, b.x1)); wx2 = std::min(rw.x2, std::min(db.x2, b.x2));
    wy1 = std::max(rw.y1, std::max(db.y1, b.y1)); wy2 = std::min(rw.y2, std::min(db.y2, b.y2));
    return width > 0 && height > 0;
}

// footage can hold NaN / Inf / absurd values (RAW debayer, other effects, full
// resolution media): they would poison the blur and the lookup tables
static inline float dfSane(float v) { return v > -1.0e4f ? (v < 1.0e4f ? v : 1.0e4f) : (v == v ? -1.0e4f : 0.0f); }
static inline float dfSaneOut(float v) { return v == v ? (v > -65504.0f ? (v < 65504.0f ? v : 65504.0f) : -65504.0f) : 0.0f; }

void DFFrameIO::readRow(int yTop, float3* row) const {
    const float* p = (const float*)src->getPixelAddress(b.x1, b.y2 - 1 - yTop);
    for (int x = 0; x < width; x++) row[x] = make_float3(dfSane(p[x * sc]), dfSane(p[x * sc + 1]), dfSane(p[x * sc + 2]));
}

void DFFrameIO::writeRow(int yTop, const float3* row) const {
    const int y = b.y2 - 1 - yTop;
    if (y < wy1 || y >= wy2 || wx1 >= wx2) return;
    float* d = (float*)dst->getPixelAddress(wx1, y);
    const float* s = (const float*)src->getPixelAddress(wx1, y);
    const float3* o = row + (wx1 - b.x1);
    for (int x = 0; x < wx2 - wx1; x++) {
        d[x * dc] = dfSaneOut(o[x].x); d[x * dc + 1] = dfSaneOut(o[x].y); d[x * dc + 2] = dfSaneOut(o[x].z);
        if (dc == 4) d[x * dc + 3] = (sc == 4) ? s[x * sc + 3] : 1.0f;
    }
}

static double nowMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

DFInfoBox DFEffectBase::infoBox(const char* engine, int w, int h, double ms) {
    char t[3][64];
    std::snprintf(t[0], sizeof t[0], "SIZE: %d X %d", w, h);
    if (ms > 0.0) std::snprintf(t[1], sizeof t[1], "DAVIFILM: %.1f MS PER FRAME", ms);
    else std::snprintf(t[1], sizeof t[1], "DAVIFILM: -");
    const double fps = rate_.tick();
    if (fps > 0.0) std::snprintf(t[2], sizeof t[2], "PLAYBACK: %.1f FPS", fps);
    else std::snprintf(t[2], sizeof t[2], "PLAYBACK: PRESS PLAY");
    return dfInfoBox({std::string("ENGINE: ") + engine, t[0], t[1], t[2]}, w);
}

// text box at the top left of a picture in host memory
static void drawInfo(const DFInfoBox& box, float* dst, int row, int dc, int w, int h) {
    for (int y = 0; y < box.h; y++) for (int x = 0; x < box.w; x++) {
        const int r = h - 9 - y, c = 8 + x;
        if (r < 0 || c >= w) continue;
        float* o = dst + (size_t)r * row + (size_t)c * dc;
        for (int k = 0; k < 3; k++) o[k] = box.px[(size_t)y * box.w + x] ? 0.9f : o[k] * 0.2f;
    }
}

void DFEffectBase::renderPipe(const OFX::RenderArguments& args, const DFPipe& P) {
#ifdef DF_HAS_METAL
    if (args.isEnabledMetalRender) { renderPipeMetal(args, P); return; }
#endif
    DFProfile prof;
    DFFrameIO io;
    if (!io.open(srcClip_, dstClip_, args)) return;
    prof.lap("fetch images");
    const double t0 = nowMs();
    dfRender(P, luts_, io.width, io.height,
             [&io](int y, float3* row) { io.readRow(y, row); },
             [&io](int y, const float3* row) { io.writeRow(y, row); });
    cpuMs_ = nowMs() - t0;
    if (P.info) {
        const OfxRectI d = io.dst->getBounds();
        float* o = (float*)io.dst->getPixelAddress(d.x1, d.y1);
        if (o) drawInfo(infoBox("CPU", io.width, io.height, cpuMs_), o, io.dst->getRowBytes() / 4, io.dc, d.x2 - d.x1, d.y2 - d.y1);
    }
}

#ifdef DF_HAS_METAL
// ---------------------------------------------------------------------------
//  Metal images (DaVinci Resolve on macOS): the frame stays on the GPU
// ---------------------------------------------------------------------------
void DFEffectBase::renderPipeMetal(const OFX::RenderArguments& args, const DFPipe& P) {
    DFProfile prof;
    std::unique_ptr<OFX::Image> src(srcClip_->fetchImage(args.time)), dst(dstClip_->fetchImage(args.time));
    if (!dst || !src || !args.pMetalCmdQ) OFX::throwSuiteStatusException(kOfxStatFailed);
    if (src->getPixelDepth() != OFX::eBitDepthFloat || dst->getPixelDepth() != OFX::eBitDepthFloat)
        OFX::throwSuiteStatusException(kOfxStatErrImageFormat);
    const OfxRectI b = src->getBounds(), db = dst->getBounds();
    DFGpuImages im;
    im.W = b.x2 - b.x1; im.H = b.y2 - b.y1;
    if (im.W <= 0 || im.H <= 0) return;
    im.sc = src->getPixelComponents() == OFX::ePixelComponentRGBA ? 4 : 3;
    im.dc = dst->getPixelComponents() == OFX::ePixelComponentRGBA ? 4 : 3;
    // row strides: GPU images are packed rows unless the host says otherwise
    const int srb = src->getRowBytes(), drb = dst->getRowBytes();
    im.srcRow = (srb > 0 && srb % 4 == 0 && srb / 4 >= im.W * im.sc) ? srb / 4 : im.W * im.sc;
    im.dstW = db.x2 - db.x1; im.dstH = db.y2 - db.y1;
    im.dstRow = (drb > 0 && drb % 4 == 0 && drb / 4 >= im.dstW * im.dc) ? drb / 4 : im.dstW * im.dc;
    im.dstX0 = db.x1 - b.x1; im.dstY0 = db.y1 - b.y1;
    const OfxRectI& rw = args.renderWindow;
    im.winX0 = std::max(rw.x1, db.x1) - b.x1; im.winX1 = std::min(rw.x2, db.x2) - b.x1;
    im.winY0 = std::max(rw.y1, db.y1) - b.y1; im.winY1 = std::min(rw.y2, db.y2) - b.y1;
    void* sbuf = src->getPixelData();
    void* dbuf = dst->getPixelData();
    prof.lap("fetch images");
    DFGpuPlan plan;
    if (P.gpu && dfGpuPlan(P, luts_, im, plan)) {
        prof.lap("luts");
        DFInfoBox box;
        if (P.info) box = infoBox("GPU (METAL)", im.W, im.H, dfMetalFrameMs());
        if (dfMetalRender(plan, args.pMetalCmdQ, sbuf, dbuf, P.info ? &box : nullptr)) { prof.lap("gpu (enqueued)"); return; }
    }
    // views / settings the GPU does not cover: the CPU engine on host copies of the images
    const DFGpuImages L = im;
    const double t0 = nowMs();
    const bool ok = dfMetalCpuFallback(args.pMetalCmdQ, sbuf, dbuf, [&](const float* s, float* d) {
        dfRender(P, luts_, L.W, L.H,
                 [&](int y, float3* row) {
                     const float* p = s + (size_t)(L.H - 1 - y) * L.srcRow;
                     for (int x = 0; x < L.W; x++)
                         row[x] = make_float3(dfSane(p[x * L.sc]), dfSane(p[x * L.sc + 1]), dfSane(p[x * L.sc + 2]));
                 },
                 [&](int y, const float3* row) {
                     const int r = L.H - 1 - y;                       // buffer row (bottom-up)
                     if (r < L.winY0 || r >= L.winY1 || r < L.dstY0 || r >= L.dstY0 + L.dstH) return;
                     const float* sp = s + (size_t)r * L.srcRow;
                     float* dp = d + (size_t)(r - L.dstY0) * L.dstRow;
                     const int x0 = std::max(L.winX0, L.dstX0), x1 = std::min(L.winX1, L.dstX0 + L.dstW);
                     for (int x = std::max(x0, 0); x < std::min(x1, L.W); x++) {
                         float* o = dp + (size_t)(x - L.dstX0) * L.dc;
                         o[0] = dfSaneOut(row[x].x); o[1] = dfSaneOut(row[x].y); o[2] = dfSaneOut(row[x].z);
                         if (L.dc == 4) o[3] = L.sc == 4 ? sp[x * L.sc + 3] : 1.0f;
                     }
                 });
        cpuMs_ = nowMs() - t0;
        if (P.info) drawInfo(infoBox("CPU (COPIED FROM GPU)", L.W, L.H, cpuMs_), d, L.dstRow, L.dc, L.dstW, L.dstH);
    });
    if (!ok) OFX::throwSuiteStatusException(kOfxStatFailed);
    prof.lap("cpu on gpu images");
}
#endif

// ---------------------------------------------------------------------------
//  plug-in list
// ---------------------------------------------------------------------------
namespace OFX {
namespace Plugin {
void getPluginIDs(OFX::PluginFactoryArray& ids) {
    dfRegisterAllInOne(ids);
#define DF_REGISTER(i, CLS) { static DFFactory<CLS> f; ids.push_back(&f); }
    DF_FOR_EACH_NODE(DF_REGISTER)
#undef DF_REGISTER
}
}  // namespace Plugin
}  // namespace OFX
