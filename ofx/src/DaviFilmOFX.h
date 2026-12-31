// =============================================================================
//  DaviFilmOFX.h  -  OFX plumbing shared by every DaviFilm effect
// =============================================================================
#pragma once
#include <atomic>
#include <memory>

#include "ofxsImageEffect.h"

#include "dctl_compat.h"
#include "df_engine.h"
#include "df_info.h"

// Metal render (DaVinci Resolve on macOS)
#if defined(__APPLE__) && !defined(DF_HAS_METAL)
#define DF_HAS_METAL 1
#endif

#define DF_VERSION_MAJOR 1
#define DF_VERSION_MINOR 5

void dfDescribeCommon(OFX::ImageEffectDescriptor& desc, const char* label, const char* description, const char* group);
// effects that render through the engine (renderPipe) also take GPU images (Metal, macOS)
void dfDescribeGpu(OFX::ImageEffectDescriptor& desc);
void dfDefineClips(OFX::ImageEffectDescriptor& desc);
void dfRegisterAllInOne(OFX::PluginFactoryArray& ids);

// one frame being rendered: source / destination images (local to each render call,
// so the host may render several frames of one instance at the same time)
struct DFFrameIO {
    std::unique_ptr<OFX::Image> src, dst;
    int sc = 4, dc = 4, width = 0, height = 0;
    int wx1 = 0, wx2 = 0, wy1 = 0, wy2 = 0;
    OfxRectI b = {0, 0, 0, 0};

    bool open(OFX::Clip* srcClip, OFX::Clip* dstClip, const OFX::RenderArguments& args);
    // yTop = 0 is the top row of the picture (OFX rows go bottom-up)
    void readRow(int yTop, float3* row) const;
    void writeRow(int yTop, const float3* row) const;
};

class DFEffectBase : public OFX::ImageEffect {
public:
    explicit DFEffectBase(OfxImageEffectHandle h);
    void getRegionsOfInterest(const OFX::RegionsOfInterestArguments& args, OFX::RegionOfInterestSetter& rois) override;

protected:
    // run the DaviFilm engine on the source clip
    void renderPipe(const OFX::RenderArguments& args, const DFPipe& P);
#ifdef DF_HAS_METAL
    // the same with the host's Metal images (GPU kernels, or the CPU engine on copies)
    void renderPipeMetal(const OFX::RenderArguments& args, const DFPipe& P);
#endif

    // per pixel colour function f(x, yTop, w, h, rgb) -> rgb
    template <class F>
    void renderPixels(const OFX::RenderArguments& args, F&& f) {
        DFFrameIO io;
        if (!io.open(srcClip_, dstClip_, args)) return;
        dfParallel(io.height, [&](int y) {
            thread_local std::vector<float3> row;
            row.resize(io.width);
            io.readRow(y, row.data());
            for (int x = 0; x < io.width; x++) row[x] = f(x, y, io.width, io.height, row[x]);
            io.writeRow(y, row.data());
        });
    }

    OFX::Clip* dstClip_ = nullptr;
    OFX::Clip* srcClip_ = nullptr;
    DFLutCache& luts_ = DFLutCache::global();

private:
    // "Performance Info": the lines written on the picture
    DFInfoBox infoBox(const char* engine, int w, int h, double ms);
    DFRate rate_;
    std::atomic<double> cpuMs_{0.0};               // CPU engine: time of the last frame
};
