// =============================================================================
//  DaviFilm OFX  -  OpenFX plug-in bundle for DaVinci Resolve (and other hosts)
//
//  Every DaviFilm DCTL becomes one OFX effect in the "DaviFilm" category.
//  The colour code is the DCTL code itself (see tools/gen_ofx_nodes.py):
//    * per-pixel nodes call the DCTL transform() directly
//    * halation / bloom nodes replace the DCTL's GPU spiral sampling with an
//      exact-sigma separable gaussian (3x box blur) - same look, much faster
//      on the CPU, and the grain is animated automatically per frame.
// =============================================================================
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

#include "ofxsImageEffect.h"

#include "dctl_compat.h"
#include "DaviFilm_Core.h"
#include "df_nodes.inc"

#define DF_VERSION_MAJOR 1
#define DF_VERSION_MINOR 0

namespace {

// ---------------------------------------------------------------------------
//  helpers
// ---------------------------------------------------------------------------
template <class F>
void parallelFor(int n, F&& f) {
    unsigned nt = std::max(1u, std::thread::hardware_concurrency());
    if (n < 64 || nt == 1) { for (int i = 0; i < n; i++) f(i); return; }
    std::atomic<int> next(0);
    std::vector<std::thread> pool;
    for (unsigned t = 0; t < nt; t++)
        pool.emplace_back([&]() {
            for (;;) {
                int start = next.fetch_add(16);
                if (start >= n) break;
                int end = std::min(n, start + 16);
                for (int i = start; i < end; i++) f(i);
            }
        });
    for (auto& th : pool) th.join();
}

// one box blur pass (radius r) along x or y, C interleaved channels
void boxPass(std::vector<float>& buf, std::vector<float>& tmp, int w, int h, int C, int r, bool horizontal) {
    if (r <= 0) return;
    tmp.resize(buf.size());
    const float inv = 1.0f / (float)(2 * r + 1);
    int lines = horizontal ? h : w, len = horizontal ? w : h;
    parallelFor(lines, [&](int line) {
        auto idx = [&](int i) -> size_t {
            i = i < 0 ? 0 : (i >= len ? len - 1 : i);
            return horizontal ? ((size_t)line * w + i) * C : ((size_t)i * w + line) * C;
        };
        for (int c = 0; c < C; c++) {
            float acc = 0.0f;
            for (int i = -r; i <= r; i++) acc += buf[idx(i) + c];
            for (int i = 0; i < len; i++) {
                tmp[idx(i) + c] = acc * inv;
                acc += buf[idx(i + r + 1) + c] - buf[idx(i - r) + c];
            }
        }
    });
    buf.swap(tmp);
}

// gaussian blur approximated by 3 box blurs with matching variance
void gaussianBlur(std::vector<float>& buf, int w, int h, int C, float sigma) {
    if (sigma < 0.5f) return;
    const int n = 3;
    float wIdeal = std::sqrt(12.0f * sigma * sigma / n + 1.0f);
    int wl = (int)std::floor(wIdeal); if (wl % 2 == 0) wl--;
    int wu = wl + 2;
    float mIdeal = (12.0f * sigma * sigma - n * wl * wl - 4.0f * n * wl - 3.0f * n) / (-4.0f * wl - 4.0f);
    int m = (int)std::round(mIdeal);
    std::vector<float> tmp;
    for (int i = 0; i < n; i++) {
        int r = ((i < m ? wl : wu) - 1) / 2;
        boxPass(buf, tmp, w, h, C, r, true);
        boxPass(buf, tmp, w, h, C, r, false);
    }
}

// float RGB frame, row 0 = top of the picture (DCTL convention)
struct Frame {
    int w = 0, h = 0;
    std::vector<float> rgb;
};

// ---------------------------------------------------------------------------
//  processing: per-pixel nodes run the DCTL transform() directly
// ---------------------------------------------------------------------------
template <class N>
void processPixels(N& node, const Frame& src, Frame& dst, std::false_type /*textured*/) {
    parallelFor(src.h, [&](int y) {
        for (int x = 0; x < src.w; x++) {
            size_t i = ((size_t)y * src.w + x) * 3;
            float3 c = node.transform(src.w, src.h, x, y, src.rgb[i], src.rgb[i + 1], src.rgb[i + 2]);
            dst.rgb[i] = c.x; dst.rgb[i + 1] = c.y; dst.rgb[i + 2] = c.z;
        }
    });
}

// spatial nodes: energy -> gaussian blur -> DCTL dfx_finish()
template <class N>
void processPixels(N& node, const Frame& src, Frame& dst, std::true_type /*textured*/) {
    auto P = node.dfx_params();
    const int W = src.w, H = src.h;
    const size_t n = (size_t)W * H;
    std::vector<float> halo, bloom;
    auto px = [&](size_t i) { return make_float3(src.rgb[i * 3], src.rgb[i * 3 + 1], src.rgb[i * 3 + 2]); };
    if (P.halOn) {
        halo.resize(n);
        parallelFor(H, [&](int y) { for (int x = 0; x < W; x++) { size_t i = (size_t)y * W + x; halo[i] = node.dfx_halo_energy(P, px(i)); } });
        // spiral weights exp(-3 r^2/R^2) == gaussian with sigma = R / sqrt(6)
        gaussianBlur(halo, W, H, 1, P.halRad * 0.01f * (float)W * 0.40825f);
    }
    if (P.bloomOn) {
        bloom.resize(n * 3);
        parallelFor(H, [&](int y) {
            for (int x = 0; x < W; x++) {
                size_t i = (size_t)y * W + x;
                float3 e = node.dfx_bloom_energy(P, px(i));
                bloom[i * 3] = e.x; bloom[i * 3 + 1] = e.y; bloom[i * 3 + 2] = e.z;
            }
        });
        gaussianBlur(bloom, W, H, 3, P.bloomRad * 0.01f * (float)W * 0.40825f);
    }
    parallelFor(H, [&](int y) {
        for (int x = 0; x < W; x++) {
            size_t i = (size_t)y * W + x;
            float hv = halo.empty() ? 0.0f : halo[i];
            float3 bv = bloom.empty() ? df_f3(0.0f) : make_float3(bloom[i * 3], bloom[i * 3 + 1], bloom[i * 3 + 2]);
            float3 c = node.dfx_finish(P, px(i), hv, bv, x, y, W, H);
            dst.rgb[i * 3] = c.x; dst.rgb[i * 3 + 1] = c.y; dst.rgb[i * 3 + 2] = c.z;
        }
    });
}

// ---------------------------------------------------------------------------
//  OFX effect instance
// ---------------------------------------------------------------------------
const char* kAnimateGrain = "dfAnimateGrain";

template <class N>
class DFEffect : public OFX::ImageEffect {
public:
    explicit DFEffect(OfxImageEffectHandle h) : OFX::ImageEffect(h) {
        dstClip_ = fetchClip(kOfxImageEffectOutputClipName);
        srcClip_ = fetchClip(kOfxImageEffectSimpleSourceClipName);
    }

    void getRegionsOfInterest(const OFX::RegionsOfInterestArguments& args, OFX::RegionOfInterestSetter& rois) override {
        // spatial effects need the whole frame
        rois.setRegionOfInterest(*srcClip_, srcClip_->getRegionOfDefinition(args.time));
    }

    void render(const OFX::RenderArguments& args) override {
        std::unique_ptr<OFX::Image> dst(dstClip_->fetchImage(args.time));
        std::unique_ptr<OFX::Image> src(srcClip_->fetchImage(args.time));
        if (!dst || !src) OFX::throwSuiteStatusException(kOfxStatFailed);
        if (src->getPixelDepth() != OFX::eBitDepthFloat || dst->getPixelDepth() != OFX::eBitDepthFloat)
            OFX::throwSuiteStatusException(kOfxStatErrImageFormat);
        const int sc = src->getPixelComponents() == OFX::ePixelComponentRGBA ? 4 : 3;
        const int dc = dst->getPixelComponents() == OFX::ePixelComponentRGBA ? 4 : 3;

        N node;
        node.fetch(*this, args.time);
        if (N::hasSeed) {
            bool animate = true;
            fetchBooleanParam(kAnimateGrain)->getValueAtTime(args.time, animate);
            if (animate) node.addSeed((int)std::floor(args.time) * 7919);
        }

        const OfxRectI b = src->getBounds();
        Frame in;
        in.w = b.x2 - b.x1; in.h = b.y2 - b.y1;
        if (in.w <= 0 || in.h <= 0) return;
        in.rgb.resize((size_t)in.w * in.h * 3);
        parallelFor(in.h, [&](int ty) {                 // OFX rows go bottom-up -> flip
            const float* p = (const float*)src->getPixelAddress(b.x1, b.y2 - 1 - ty);
            float* q = &in.rgb[(size_t)ty * in.w * 3];
            for (int x = 0; x < in.w; x++) { q[x * 3] = p[x * sc]; q[x * 3 + 1] = p[x * sc + 1]; q[x * 3 + 2] = p[x * sc + 2]; }
        });
        Frame out = in;
        processPixels(node, in, out, std::integral_constant<bool, N::textured>());

        const OfxRectI& rw = args.renderWindow;
        const OfxRectI db = dst->getBounds();
        int x1 = std::max(rw.x1, std::max(db.x1, b.x1)), x2 = std::min(rw.x2, std::min(db.x2, b.x2));
        int y1 = std::max(rw.y1, std::max(db.y1, b.y1)), y2 = std::min(rw.y2, std::min(db.y2, b.y2));
        if (x1 >= x2 || y1 >= y2) return;
        parallelFor(y2 - y1, [&](int j) {
            int y = y1 + j, ty = b.y2 - 1 - y;
            float* d = (float*)dst->getPixelAddress(x1, y);
            const float* s = (const float*)src->getPixelAddress(x1, y);
            const float* o = &out.rgb[((size_t)ty * out.w + (x1 - b.x1)) * 3];
            for (int x = 0; x < x2 - x1; x++) {
                d[x * dc] = o[x * 3]; d[x * dc + 1] = o[x * 3 + 1]; d[x * dc + 2] = o[x * 3 + 2];
                if (dc == 4) d[x * dc + 3] = (sc == 4) ? s[x * sc + 3] : 1.0f;
            }
        });
    }

private:
    OFX::Clip* dstClip_;
    OFX::Clip* srcClip_;
};

std::string pluginIdFor(const char* file) {
    std::string s(file);
    s = s.substr(0, s.rfind('.'));
    for (auto& ch : s) if (!isalnum((unsigned char)ch)) ch = '_';
    return "com.davifilm." + s;
}

// ---------------------------------------------------------------------------
//  factory
// ---------------------------------------------------------------------------
template <class N>
class DFFactory : public OFX::PluginFactoryHelper<DFFactory<N>> {
public:
    DFFactory() : OFX::PluginFactoryHelper<DFFactory<N>>(pluginIdFor(N::file()), DF_VERSION_MAJOR, DF_VERSION_MINOR) {}
    void load() override {}
    void unload() override {}

    void describe(OFX::ImageEffectDescriptor& desc) override {
        desc.setLabels(N::label(), N::label(), N::label());
        desc.setPluginGrouping("DaviFilm");
        desc.setPluginDescription(N::description());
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

    void describeInContext(OFX::ImageEffectDescriptor& desc, OFX::ContextEnum) override {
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

namespace OFX {
namespace Plugin {
void getPluginIDs(OFX::PluginFactoryArray& ids) {
#define DF_REGISTER(i, CLS) { static DFFactory<CLS> f; ids.push_back(&f); }
    DF_FOR_EACH_NODE(DF_REGISTER)
#undef DF_REGISTER
}
}  // namespace Plugin
}  // namespace OFX
