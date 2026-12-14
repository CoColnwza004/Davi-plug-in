// =============================================================================
//  DaviFilm OFX  -  OpenFX plug-in bundle for DaVinci Resolve (and other hosts)
//
//  Group "DaviFilm"        : DaviFilm All-in-One (every tool in one node)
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

void DFEffectBase::renderPipe(const OFX::RenderArguments& args, const DFPipe& P) {
    DFProfile prof;
    DFFrameIO io;
    if (!io.open(srcClip_, dstClip_, args)) return;
    prof.lap("fetch images");
    dfRender(P, luts_, io.width, io.height,
             [&io](int y, float3* row) { io.readRow(y, row); },
             [&io](int y, const float3* row) { io.writeRow(y, row); });
}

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
