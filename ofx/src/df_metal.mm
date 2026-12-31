// =============================================================================
//  df_metal.mm  -  Metal back end of the DaviFilm engine (see df_metal.h)
//
//  Kernels: df_gpu_kernels.h, compiled at run time (embedded as source text by
//  CMake, df_gpu_kernels_msl.inc).  Per device: the compiled pipelines, the
//  uploaded LUTs / grain plates / display tables (re-used while the CPU LUT
//  cache holds them) and a pool of scratch buffers recycled when a frame's
//  command buffer completes.
// =============================================================================
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "dctl_compat.h"
#include "DaviFilm_Core.h"
#include "df_gpu.h"
#include "df_metal.h"

#if !__has_feature(objc_arc)
#error "df_metal.mm needs ARC (-fobjc-arc)"
#endif

namespace {

#include "df_gpu_kernels_msl.inc"     // static const char* kDFMetalSource

struct DFKInfo { int x, top, w, h, dstRow, dc, dstW, dstH; };      // as in the kernel source

// float -> half (round to nearest even), for the tables the GPU reads as half floats
uint16_t toHalf(float f) {
    uint32_t b; std::memcpy(&b, &f, 4);
    const uint32_t sign = (b >> 16) & 0x8000u;
    b &= 0x7fffffffu;
    if (b >= 0x7f800000u) return (uint16_t)(sign | (b > 0x7f800000u ? 0u : 0x7bffu));   // NaN -> 0, inf -> max
    if (b >= 0x477ff000u) return (uint16_t)(sign | 0x7bffu);
    if (b < 0x38800000u) {                                           // subnormal half: units of 2^-24
        float a; std::memcpy(&a, &b, 4);
        return (uint16_t)(sign | (uint32_t)std::lrint((double)a * 16777216.0));
    }
    uint32_t h = (b - 0x38000000u) >> 13;
    const uint32_t rest = b & 0x1fffu;
    if (rest > 0x1000u || (rest == 0x1000u && (h & 1u))) h++;
    return (uint16_t)(sign | h);
}

// speed of the recent frames, for the Performance Info view
struct Meter {
    std::mutex m;
    double gpuMs = 0.0;
    void add(double ms) { std::lock_guard<std::mutex> lk(m); gpuMs = gpuMs > 0.0 ? gpuMs * 0.9 + ms * 0.1 : ms; }
    double get() { std::lock_guard<std::mutex> lk(m); return gpuMs; }
};
std::atomic<double> gLastMs{0.0};                // GPU time of the last finished frame (tests)
int gCfg = 2;
Meter& meter() { static Meter t; return t; }

class DFMtlDevice {
public:
    id<MTLDevice> dev = nil;
    id<MTLComputePipelineState> energy = nil, down = nil, blur = nil, fin = nil, info = nil;
    id<MTLBuffer> dummy = nil;
    bool ok = false;

    int cfg;
    DFMtlDevice(id<MTLDevice> d, int c) : dev(d), cfg(c) {
        @autoreleasepool {
            MTLCompileOptions* opt = [MTLCompileOptions new];      // (fast math, the default)
            NSMutableDictionary* mac = [NSMutableDictionary new];
            if (cfg & 1) mac[@"DFK_LUT_HALF"] = @"1";
            if (cfg & 2) mac[@"DFK_VEC"] = @"1";
            if (cfg & 4) opt.fastMathEnabled = NO;
            opt.preprocessorMacros = mac;
            NSError* err = nil;
            id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:kDFMetalSource] options:opt error:&err];
            if (!lib) {
                std::fprintf(stderr, "DaviFilm: Metal kernels did not compile (%s) - using the CPU\n",
                             err ? [[err localizedDescription] UTF8String] : "?");
                return;
            }
            energy = pipe(lib, @"dfk_energy");
            down = pipe(lib, @"dfk_down");
            blur = pipe(lib, @"dfk_blur");
            info = pipe(lib, @"dfk_info");
            fin = pipe(lib, @"dfk_final");
            dummy = [dev newBufferWithLength:64 options:MTLResourceStorageModeShared];
            ok = energy && down && blur && fin && info && dummy;
        }
    }

    // GPU copy of CPU data that lives as long as 'owner' (a LUT, the grain plates) or forever (owner empty)
    // fill(void*) writes the 'bytes' bytes of the GPU copy (called once per upload)
    template <class F>
    id<MTLBuffer> upload(const void* key, const std::shared_ptr<const void>& owner, size_t bytes, F&& fill) {
        std::lock_guard<std::mutex> lk(m_);
        for (auto& e : data_)
            if (e.key == key && e.bytes == bytes && (e.forever || !e.owner.expired())) { e.age = ++clock_; return e.buf; }
        // drop entries whose CPU data is gone, then the least recently used beyond the budget
        data_.erase(std::remove_if(data_.begin(), data_.end(), [](const Data& e) { return !e.forever && e.owner.expired(); }), data_.end());
        while (data_.size() > 72) {
            auto old = std::min_element(data_.begin(), data_.end(), [](const Data& a, const Data& b) {
                return (a.forever ? ~0ul : a.age) < (b.forever ? ~0ul : b.age); });
            if (old->forever) break;
            data_.erase(old);
        }
        const MTLResourceOptions o = dev.hasUnifiedMemory ? MTLResourceStorageModeShared : MTLResourceStorageModeManaged;
        id<MTLBuffer> b = [dev newBufferWithLength:bytes options:o];
        if (!b) return nil;
        fill(b.contents);
        if (!dev.hasUnifiedMemory) [b didModifyRange:NSMakeRange(0, bytes)];
        Data e;
        e.key = key; e.owner = owner; e.forever = !owner; e.buf = b; e.bytes = bytes; e.age = ++clock_;
        data_.push_back(e);
        return b;
    }

    // scratch buffer (GPU only memory, or shared for the CPU fallback), back to the pool by release()
    id<MTLBuffer> acquire(size_t bytes, bool shared) {
        bytes = std::max<size_t>(bytes, 16);
        {
            std::lock_guard<std::mutex> lk(m_);
            for (auto& s : scratch_)
                if (!s.inUse && s.shared == shared && s.buf.length >= bytes && s.buf.length <= bytes + bytes / 4) { s.inUse = true; return s.buf; }
        }
        id<MTLBuffer> b = [dev newBufferWithLength:bytes options:shared ? MTLResourceStorageModeShared : MTLResourceStorageModePrivate];
        if (!b) return nil;
        std::lock_guard<std::mutex> lk(m_);
        scratch_.push_back(Scratch{b, true, shared});
        return b;
    }
    void release(const std::vector<id<MTLBuffer>>& bufs) {
        std::lock_guard<std::mutex> lk(m_);
        for (id<MTLBuffer> b : bufs)
            for (auto& s : scratch_) if (s.buf == b) s.inUse = false;
        // keep a few idle buffers (frames in flight re-use them), free the rest
        int idle = 0;
        for (size_t i = scratch_.size(); i-- > 0;)
            if (!scratch_[i].inUse && ++idle > 10) scratch_.erase(scratch_.begin() + (long)i);
    }

private:
    id<MTLComputePipelineState> pipe(id<MTLLibrary> lib, NSString* name) {
        id<MTLFunction> f = [lib newFunctionWithName:name];
        if (!f) return nil;
        NSError* err = nil;
        id<MTLComputePipelineState> p = [dev newComputePipelineStateWithFunction:f error:&err];
        if (!p) std::fprintf(stderr, "DaviFilm: Metal pipeline %s failed\n", [name UTF8String]);
        return p;
    }
    struct Data {
        const void* key = nullptr;
        std::weak_ptr<const void> owner;
        bool forever = false;
        id<MTLBuffer> buf = nil;
        size_t bytes = 0;
        unsigned long age = 0;
    };
    struct Scratch { id<MTLBuffer> buf; bool inUse; bool shared; };
    std::mutex m_;
    std::vector<Data> data_;
    std::vector<Scratch> scratch_;
    unsigned long clock_ = 0;
};

DFMtlDevice* deviceFor(id<MTLDevice> dev) {
    static std::mutex m;
    static std::vector<std::unique_ptr<DFMtlDevice>> all;
    if (!dev) return nullptr;
    std::lock_guard<std::mutex> lk(m);
    for (auto& d : all) if (d->dev == dev && d->cfg == gCfg) return d->ok ? d.get() : nullptr;
    all.emplace_back(new DFMtlDevice(dev, gCfg));
    return all.back()->ok ? all.back().get() : nullptr;
}

void dispatch2D(id<MTLComputeCommandEncoder> ce, id<MTLComputePipelineState> ps, int w, int h) {
    const NSUInteger tw = std::max<NSUInteger>(1, ps.threadExecutionWidth);
    const NSUInteger th = std::max<NSUInteger>(1, ps.maxTotalThreadsPerThreadgroup / tw);
    [ce dispatchThreadgroups:MTLSizeMake(((NSUInteger)w + tw - 1) / tw, ((NSUInteger)h + th - 1) / th, 1)
       threadsPerThreadgroup:MTLSizeMake(tw, th, 1)];
}
// encode the frame into cb; scratch buffers to give back when it completes go to 'used'
bool encodeFrame(DFMtlDevice* D, const DFGpuPlan& plan, id<MTLCommandBuffer> cb, id<MTLBuffer> src, id<MTLBuffer> dst,
                 std::vector<id<MTLBuffer>>& used, const DFInfoBox* box) {
    const DFKParams& p = plan.p;
    const int W = p.W, H = p.H;
    // read-only data
    id<MTLBuffer> lut[4];
    for (int k = 0; k < 4; k++) {
        lut[k] = D->dummy;
        if (!plan.lut[k]) continue;
        const DFLut3D* L = plan.lut[k].get();
        const size_t n = L->d.size() / 3;
        if (!(D->cfg & 1)) lut[k] = D->upload(L, plan.lut[k], n * 16, [&](void* to) {
            float* h = (float*)to;
            const float* v = L->d.data();
            for (size_t i = 0; i < n; i++, h += 4, v += 3) { h[0] = v[0]; h[1] = v[1]; h[2] = v[2]; h[3] = 0.0f; }
        });
        else lut[k] = D->upload(L, plan.lut[k], n * 8, [&](void* to) {
            uint16_t* h = (uint16_t*)to;
            const float* v = L->d.data();
            for (size_t i = 0; i < n; i++, h += 4, v += 3) { h[0] = toHalf(v[0]); h[1] = toHalf(v[1]); h[2] = toHalf(v[2]); h[3] = 0; }
        });
        if (!lut[k]) return false;
    }
    id<MTLBuffer> enc = D->dummy, plA = D->dummy, plB = D->dummy;
    if (plan.enc) {
        const size_t bytes = sizeof(float) * DFEncoder::kTableSize;
        enc = D->upload(plan.enc, nullptr, bytes, [&](void* to) { std::memcpy(to, plan.enc, bytes); });
        if (!enc) return false;
    }
    static const float zero = 0.0f;
    if (p.grainOn) {
        const DFGrainPlates* pl = plan.plates.get();
        auto plate = [&](const float* v, size_t n) {
            return D->upload(v, plan.plates, n * 2, [&](void* to) { uint16_t* h = (uint16_t*)to; for (size_t i = 0; i < n; i++) h[i] = toHalf(v[i]); });
        };
        plA = plate(pl->plateA(), (size_t)DFK_NA * DFK_NA);
        plB = plate(pl->plateB(), (size_t)DFK_NB * DFK_NB);
        if (!plA || !plB) return false;
    }
    // scratch: only the small blur grids
    const bool fx = p.halOn || p.bloomOn;
    id<MTLBuffer> cell = D->dummy, grid[3] = {D->dummy, D->dummy, D->dummy}, tmp = D->dummy;
    auto take = [&](size_t cells) { id<MTLBuffer> b = D->acquire(cells * 16, false); if (b) used.push_back(b); return b; };
    if (fx && !(cell = take((size_t)p.cellW * p.cellH))) return false;
    size_t maxGrid = 0;
    for (int k = 0; k < 3; k++) {
        if (!p.gridOn[k]) continue;
        const size_t n = (size_t)p.gridW[k] * p.gridH[k];
        if (!(grid[k] = take(n))) return false;
        maxGrid = std::max(maxGrid, n);
    }
    if (maxGrid && !(tmp = take(maxGrid))) return false;

    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];        // serial: each pass sees the last one's writes
    if (!ce) return false;
    if (fx) {
        [ce setComputePipelineState:D->energy];
        [ce setBytes:&p length:sizeof(p) atIndex:0];
        [ce setBuffer:src offset:0 atIndex:1];
        [ce setBuffer:lut[0] offset:0 atIndex:2];
        [ce setBuffer:lut[1] offset:0 atIndex:3];
        [ce setBuffer:cell offset:0 atIndex:4];
        dispatch2D(ce, D->energy, p.cellW, p.cellH);
    }
    for (int k = 0; k < 3; k++) {
        if (!p.gridOn[k]) continue;
        const int w = p.gridW[k], h = p.gridH[k];
        id<MTLBuffer> from = cell;
        if (p.gridF[k] != p.cellF) {
            [ce setComputePipelineState:D->down];
            [ce setBytes:&p length:sizeof(p) atIndex:0];
            [ce setBytes:&k length:sizeof(k) atIndex:1];
            [ce setBuffer:cell offset:0 atIndex:2];
            [ce setBuffer:grid[k] offset:0 atIndex:3];
            dispatch2D(ce, D->down, w, h);
            from = grid[k];
        }
        // the half kernel: a buffer when it is too long for setBytes (4 KB)
        const std::vector<float>& K = plan.blurK[k];
        const size_t kb = K.size() * sizeof(float);
        id<MTLBuffer> kbuf = kb > 4096 ? [D->dev newBufferWithBytes:K.data() length:kb options:MTLResourceStorageModeShared] : nil;
        if (kb > 4096 && !kbuf) { [ce endEncoding]; return false; }
        [ce setComputePipelineState:D->blur];
        if (kbuf) [ce setBuffer:kbuf offset:0 atIndex:1];
        else [ce setBytes:K.data() length:kb atIndex:1];
        for (int dir = 0; dir < 2; dir++) {
            const DFKBlur a{w, h, (int)K.size() - 1, dir};
            [ce setBytes:&a length:sizeof(a) atIndex:0];
            [ce setBuffer:(dir ? tmp : from) offset:0 atIndex:2];
            [ce setBuffer:(dir ? grid[k] : tmp) offset:0 atIndex:3];
            dispatch2D(ce, D->blur, w, h);
        }
    }
    [ce setComputePipelineState:D->fin];
    [ce setBytes:&p length:sizeof(p) atIndex:0];
    [ce setBuffer:src offset:0 atIndex:1];
    [ce setBuffer:dst offset:0 atIndex:2];
    [ce setBuffer:lut[0] offset:0 atIndex:3];
    [ce setBuffer:lut[2] offset:0 atIndex:4];
    [ce setBuffer:lut[3] offset:0 atIndex:5];
    [ce setBuffer:enc offset:0 atIndex:6];
    if (p.grainOn) {                                                     // (4104 bytes: just over the setBytes limit)
        id<MTLBuffer> resp = [D->dev newBufferWithBytes:plan.resp.data() length:plan.resp.size() * sizeof(float) options:MTLResourceStorageModeShared];
        if (!resp) { [ce endEncoding]; return false; }
        [ce setBuffer:resp offset:0 atIndex:7];
    } else [ce setBytes:&zero length:sizeof(zero) atIndex:7];
    [ce setBuffer:plA offset:0 atIndex:8];
    [ce setBuffer:plB offset:0 atIndex:9];
    [ce setBuffer:grid[0] offset:0 atIndex:10];
    [ce setBuffer:grid[1] offset:0 atIndex:11];
    [ce setBuffer:grid[2] offset:0 atIndex:12];
    dispatch2D(ce, D->fin, W, H);
    if (box && box->w > 0) {                                             // Performance Info text
        const DFKInfo a{8, p.dstH - 1 - 8, box->w, box->h, p.dstRow, p.dc, p.dstW, p.dstH};
        id<MTLBuffer> mask = [D->dev newBufferWithBytes:box->px.data() length:box->px.size() options:MTLResourceStorageModeShared];
        if (mask) {
            [ce setComputePipelineState:D->info];
            [ce setBytes:&a length:sizeof(a) atIndex:0];
            [ce setBuffer:mask offset:0 atIndex:1];
            [ce setBuffer:dst offset:0 atIndex:2];
            dispatch2D(ce, D->info, a.w, a.h);
        }
    }
    [ce endEncoding];
    return true;
}

// the largest float index a kernel reads / writes must lie inside the host's buffers
bool layoutFits(const DFKParams& p, id<MTLBuffer> src, id<MTLBuffer> dst) {
    const size_t srcNeed = ((size_t)(p.H - 1) * p.srcRow + (size_t)p.W * p.sc) * sizeof(float);
    const size_t dstNeed = ((size_t)(p.dstH - 1) * p.dstRow + (size_t)p.dstW * p.dc) * sizeof(float);
    return src.length >= srcNeed && dst.length >= dstNeed;
}

}  // namespace

double dfMetalFrameMs() { return meter().get(); }

bool dfMetalRender(const DFGpuPlan& plan, void* queue, void* srcBuffer, void* dstBuffer, const DFInfoBox* box) {
    @autoreleasepool {
        id<MTLCommandQueue> q = (__bridge id<MTLCommandQueue>)queue;
        id<MTLBuffer> src = (__bridge id<MTLBuffer>)srcBuffer;
        id<MTLBuffer> dst = (__bridge id<MTLBuffer>)dstBuffer;
        if (!q || !src || !dst || !layoutFits(plan.p, src, dst)) return false;
        DFMtlDevice* D = deviceFor(q.device);
        if (!D) return false;
        id<MTLCommandBuffer> cb = [q commandBuffer];
        if (!cb) return false;
        std::vector<id<MTLBuffer>> used;
        if (!encodeFrame(D, plan, cb, src, dst, used, box)) {
            D->release(used);
            return false;                                 // (nothing committed)
        }
        [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
            const double ms = (done.GPUEndTime - done.GPUStartTime) * 1000.0;
            if (ms > 0.0) meter().add(ms);
            gLastMs = ms;
            D->release(used);
        }];
        [cb commit];
        return true;
    }
}

bool dfMetalCpuFallback(void* queue, void* srcBuffer, void* dstBuffer,
                        const std::function<void(const float* src, float* dst)>& render) {
    @autoreleasepool {
        id<MTLCommandQueue> q = (__bridge id<MTLCommandQueue>)queue;
        id<MTLBuffer> src = (__bridge id<MTLBuffer>)srcBuffer;
        id<MTLBuffer> dst = (__bridge id<MTLBuffer>)dstBuffer;
        if (!q || !src || !dst) return false;
        id<MTLDevice> dev = q.device;
        DFMtlDevice* D = deviceFor(dev);
        std::vector<id<MTLBuffer>> used;
        id<MTLBuffer> hs = D ? D->acquire(src.length, true) : [dev newBufferWithLength:src.length options:MTLResourceStorageModeShared];
        id<MTLBuffer> hd = D ? D->acquire(dst.length, true) : [dev newBufferWithLength:dst.length options:MTLResourceStorageModeShared];
        if (hs && D) used.push_back(hs);
        if (hd && D) used.push_back(hd);
        bool ok = hs && hd;
        if (ok) {
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
            [bl copyFromBuffer:src sourceOffset:0 toBuffer:hs destinationOffset:0 size:src.length];
            [bl copyFromBuffer:dst sourceOffset:0 toBuffer:hd destinationOffset:0 size:dst.length];
            [bl endEncoding];
            [cb commit];
            [cb waitUntilCompleted];
            ok = cb.status == MTLCommandBufferStatusCompleted;
        }
        if (ok) {
            render((const float*)hs.contents, (float*)hd.contents);
            id<MTLCommandBuffer> cb = [q commandBuffer];
            id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
            [bl copyFromBuffer:hd sourceOffset:0 toBuffer:dst destinationOffset:0 size:dst.length];
            [bl endEncoding];
            if (D) [cb addCompletedHandler:^(id<MTLCommandBuffer>) { D->release(used); }];
            [cb commit];
            return true;
        }
        if (D) D->release(used);
        return false;
    }
}

// ---------------------------------------------------------------------------
//  tests
// ---------------------------------------------------------------------------
namespace {
struct DFMtlTest { id<MTLDevice> dev; id<MTLCommandQueue> q; };
}

void* dfMetalTestOpen() {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) return nullptr;
        std::printf("Metal device: %s\n", [[dev name] UTF8String]);
        if (!deviceFor(dev)) { std::printf("Metal kernels did not build\n"); return nullptr; }
        DFMtlTest* t = new DFMtlTest;
        t->dev = dev;
        t->q = [dev newCommandQueue];
        return t;
    }
}

bool dfMetalTestRun(void* ctx, const DFGpuPlan& plan, const float* src, float* dst, int W, int H, double* gpuMs) {
    @autoreleasepool {
        DFMtlTest* t = (DFMtlTest*)ctx;
        const size_t bytes = (size_t)W * H * 4 * sizeof(float);
        id<MTLBuffer> s = [t->dev newBufferWithBytes:src length:bytes options:MTLResourceStorageModeShared];
        id<MTLBuffer> d = [t->dev newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        std::memset(d.contents, 0, bytes);
        gLastMs = 0.0;
        if (!dfMetalRender(plan, (__bridge void*)t->q, (__bridge void*)s, (__bridge void*)d, nullptr)) return false;
        id<MTLCommandBuffer> cb = [t->q commandBuffer];               // the queue runs in order: wait for the frame
        [cb commit];
        [cb waitUntilCompleted];
        for (int i = 0; i < 1000 && gLastMs <= 0.0; i++) std::this_thread::sleep_for(std::chrono::microseconds(100));  // (handler runs on another thread)
        if (gpuMs) *gpuMs = gLastMs;
        std::memcpy(dst, d.contents, bytes);
        return true;
    }
}

// throughput: 'frames' frames queued back to back (as in playback), ms per frame.  plan null: a kernel
// that only copies the picture - the floor of this machine.  cfg: kernel build options under test
double dfMetalTestSpeed(void* ctx, const DFGpuPlan* plan, const float* src, int W, int H, int frames, int cfg) {
    @autoreleasepool {
        DFMtlTest* t = (DFMtlTest*)ctx;
        const size_t bytes = (size_t)W * H * 4 * sizeof(float);
        id<MTLBuffer> s = [t->dev newBufferWithBytes:src length:bytes options:MTLResourceStorageModeShared];
        id<MTLBuffer> d = [t->dev newBufferWithLength:bytes options:MTLResourceStorageModePrivate];
        id<MTLComputePipelineState> ps = nil;
        if (!plan) {
            NSError* err = nil;
            id<MTLLibrary> lib = [t->dev newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;\nkernel void c(device const float4* s [[buffer(0)]], device float4* d [[buffer(1)]], uint i [[thread_position_in_grid]]) { d[i] = s[i]; }" options:nil error:&err];
            ps = [t->dev newComputePipelineStateWithFunction:[lib newFunctionWithName:@"c"] error:&err];
            if (!ps) return -1.0;
        }
        const int keep = gCfg;
        gCfg = cfg;
        double best = 1e30;
        for (int round = 0; round < 4; round++) {                       // (the first one warms up)
            const auto t0 = std::chrono::steady_clock::now();
            id<MTLCommandBuffer> last = nil;
            for (int f = 0; f < frames; f++) {
                if (plan) { if (!dfMetalRender(*plan, (__bridge void*)t->q, (__bridge void*)s, (__bridge void*)d, nullptr)) return -1.0; continue; }
                id<MTLCommandBuffer> cb = [t->q commandBuffer];
                id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];
                [ce setComputePipelineState:ps];
                [ce setBuffer:s offset:0 atIndex:0];
                [ce setBuffer:d offset:0 atIndex:1];
                [ce dispatchThreadgroups:MTLSizeMake((NSUInteger)W * H / 512, 1, 1) threadsPerThreadgroup:MTLSizeMake(512, 1, 1)];
                [ce endEncoding];
                [cb commit];
            }
            last = [t->q commandBuffer];
            [last commit];
            [last waitUntilCompleted];
            if (round) best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / frames);
        }
        gCfg = keep;
        return best;
    }
}

void dfMetalTestClose(void* ctx) { delete (DFMtlTest*)ctx; }
