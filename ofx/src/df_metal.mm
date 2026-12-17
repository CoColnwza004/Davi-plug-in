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
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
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

struct DFKBox { int w, h, C, r; };
struct DFKGrid { int k; };

class DFMtlDevice {
public:
    id<MTLDevice> dev = nil;
    id<MTLComputePipelineState> grade = nil, energy = nil, boxH = nil, boxV = nil, fin = nil;
    id<MTLBuffer> dummy = nil;
    bool ok = false;

    explicit DFMtlDevice(id<MTLDevice> d) : dev(d) {
        @autoreleasepool {
            MTLCompileOptions* opt = [MTLCompileOptions new];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            opt.fastMathEnabled = NO;                      // same float results as the CPU engine
#pragma clang diagnostic pop
            NSError* err = nil;
            id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:kDFMetalSource] options:opt error:&err];
            if (!lib) {
                std::fprintf(stderr, "DaviFilm: Metal kernels did not compile (%s) - using the CPU\n",
                             err ? [[err localizedDescription] UTF8String] : "?");
                return;
            }
            grade = pipe(lib, @"dfk_grade");
            energy = pipe(lib, @"dfk_energy");
            boxH = pipe(lib, @"dfk_box_h");
            boxV = pipe(lib, @"dfk_box_v");
            fin = pipe(lib, @"dfk_final");
            dummy = [dev newBufferWithLength:64 options:MTLResourceStorageModeShared];
            ok = grade && energy && boxH && boxV && fin && dummy;
        }
    }

    // GPU copy of CPU data that lives as long as 'owner' (a LUT, the grain plates) or forever (owner empty)
    id<MTLBuffer> upload(const void* key, const std::shared_ptr<const void>& owner, const void* data, size_t bytes) {
        std::lock_guard<std::mutex> lk(m_);
        for (auto& e : data_)
            if (e.key == key && e.bytes == bytes && (e.forever || !e.owner.expired())) { e.age = ++clock_; return e.buf; }
        // drop entries whose CPU data is gone, then the least recently used beyond the budget
        data_.erase(std::remove_if(data_.begin(), data_.end(), [](const Data& e) { return !e.forever && e.owner.expired(); }), data_.end());
        while (data_.size() > 24) {
            auto old = std::min_element(data_.begin(), data_.end(), [](const Data& a, const Data& b) {
                return (a.forever ? ~0ul : a.age) < (b.forever ? ~0ul : b.age); });
            if (old->forever) break;
            data_.erase(old);
        }
        const MTLResourceOptions o = dev.hasUnifiedMemory ? MTLResourceStorageModeShared : MTLResourceStorageModeManaged;
        id<MTLBuffer> b = [dev newBufferWithBytes:data length:bytes options:o];
        if (!b) return nil;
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
    for (auto& d : all) if (d->dev == dev) return d->ok ? d.get() : nullptr;
    all.emplace_back(new DFMtlDevice(dev));
    return all.back()->ok ? all.back().get() : nullptr;
}

void dispatch2D(id<MTLComputeCommandEncoder> ce, id<MTLComputePipelineState> ps, int w, int h) {
    const NSUInteger tw = std::max<NSUInteger>(1, ps.threadExecutionWidth);
    const NSUInteger th = std::max<NSUInteger>(1, ps.maxTotalThreadsPerThreadgroup / tw);
    [ce dispatchThreadgroups:MTLSizeMake(((NSUInteger)w + tw - 1) / tw, ((NSUInteger)h + th - 1) / th, 1)
       threadsPerThreadgroup:MTLSizeMake(tw, th, 1)];
}
void dispatch1D(id<MTLComputeCommandEncoder> ce, id<MTLComputePipelineState> ps, int n) {
    const NSUInteger tw = std::max<NSUInteger>(1, std::min<NSUInteger>(ps.maxTotalThreadsPerThreadgroup, 64));
    [ce dispatchThreadgroups:MTLSizeMake(((NSUInteger)n + tw - 1) / tw, 1, 1) threadsPerThreadgroup:MTLSizeMake(tw, 1, 1)];
}

// encode the frame into cb; scratch buffers to give back when it completes go to 'used'
bool encodeFrame(DFMtlDevice* D, const DFGpuPlan& plan, id<MTLCommandBuffer> cb, id<MTLBuffer> src, id<MTLBuffer> dst,
                 std::vector<id<MTLBuffer>>& used) {
    const DFKParams& p = plan.p;
    const int W = p.W, H = p.H;
    // read-only data
    id<MTLBuffer> lut[4];
    for (int k = 0; k < 4; k++) {
        lut[k] = D->dummy;
        if (!plan.lut[k]) continue;
        const DFLut3D* L = plan.lut[k].get();
        lut[k] = D->upload(L, plan.lut[k], L->d.data(), L->d.size() * sizeof(float));
        if (!lut[k]) return false;
    }
    id<MTLBuffer> enc = D->dummy, resp = D->dummy, plA = D->dummy, plB = D->dummy;
    if (plan.enc) {
        enc = D->upload(plan.enc, nullptr, plan.enc, sizeof(float) * DFEncoder::kTableSize);
        if (!enc) return false;
    }
    if (p.grainOn) {
        resp = [D->dev newBufferWithBytes:plan.resp.data() length:plan.resp.size() * sizeof(float) options:MTLResourceStorageModeShared];
        const DFGrainPlates* pl = plan.plates.get();
        plA = D->upload(pl->plateA(), plan.plates, pl->plateA(), sizeof(float) * DFK_NA * DFK_NA);
        plB = D->upload(pl->plateB(), plan.plates, pl->plateB(), sizeof(float) * DFK_NB * DFK_NB);
        if (!resp || !plA || !plB) return false;
    }
    // scratch
    id<MTLBuffer> G = D->dummy, grid[3] = {D->dummy, D->dummy, D->dummy}, tmp = D->dummy;
    auto take = [&](size_t bytes) { id<MTLBuffer> b = D->acquire(bytes, false); if (b) used.push_back(b); return b; };
    if (p.graded && !(G = take((size_t)W * H * 3 * sizeof(float)))) return false;
    size_t maxGrid = 0;
    for (int k = 0; k < 3; k++) {
        if (!p.gridOn[k]) continue;
        const size_t n = (size_t)p.gridW[k] * p.gridH[k] * p.gridC[k] * sizeof(float);
        if (!(grid[k] = take(n))) return false;
        maxGrid = std::max(maxGrid, n);
    }
    if (maxGrid && !(tmp = take(maxGrid))) return false;

    id<MTLComputeCommandEncoder> ce = [cb computeCommandEncoder];        // serial: each pass sees the last one's writes
    if (!ce) return false;
    if (p.graded) {
        [ce setComputePipelineState:D->grade];
        [ce setBytes:&p length:sizeof(p) atIndex:0];
        [ce setBuffer:src offset:0 atIndex:1];
        [ce setBuffer:lut[0] offset:0 atIndex:2];
        [ce setBuffer:G offset:0 atIndex:3];
        dispatch2D(ce, D->grade, W, H);
    }
    for (int k = 0; k < 3; k++) {
        if (!p.gridOn[k]) continue;
        const DFKGrid a{k};
        [ce setComputePipelineState:D->energy];
        [ce setBytes:&p length:sizeof(p) atIndex:0];
        [ce setBuffer:src offset:0 atIndex:1];
        [ce setBuffer:G offset:0 atIndex:2];
        [ce setBuffer:lut[1] offset:0 atIndex:3];
        [ce setBuffer:grid[k] offset:0 atIndex:4];
        [ce setBytes:&a length:sizeof(a) atIndex:5];
        dispatch2D(ce, D->energy, p.gridW[k], p.gridH[k]);
        for (int i = 0; i < plan.blurN[k]; i++) {
            const DFKBox b{p.gridW[k], p.gridH[k], p.gridC[k], plan.blurR[k][i]};
            if (b.r <= 0) continue;
            [ce setComputePipelineState:D->boxH];
            [ce setBytes:&b length:sizeof(b) atIndex:0];
            [ce setBuffer:grid[k] offset:0 atIndex:1];
            [ce setBuffer:tmp offset:0 atIndex:2];
            dispatch1D(ce, D->boxH, b.h * b.C);
            [ce setComputePipelineState:D->boxV];
            [ce setBuffer:tmp offset:0 atIndex:1];
            [ce setBuffer:grid[k] offset:0 atIndex:2];
            dispatch1D(ce, D->boxV, b.w * b.C);
        }
    }
    [ce setComputePipelineState:D->fin];
    [ce setBytes:&p length:sizeof(p) atIndex:0];
    [ce setBuffer:src offset:0 atIndex:1];
    [ce setBuffer:dst offset:0 atIndex:2];
    [ce setBuffer:G offset:0 atIndex:3];
    [ce setBuffer:lut[0] offset:0 atIndex:4];
    [ce setBuffer:lut[2] offset:0 atIndex:5];
    [ce setBuffer:lut[3] offset:0 atIndex:6];
    [ce setBuffer:enc offset:0 atIndex:7];
    [ce setBuffer:resp offset:0 atIndex:8];
    [ce setBuffer:plA offset:0 atIndex:9];
    [ce setBuffer:plB offset:0 atIndex:10];
    [ce setBuffer:grid[0] offset:0 atIndex:11];
    [ce setBuffer:grid[1] offset:0 atIndex:12];
    [ce setBuffer:grid[2] offset:0 atIndex:13];
    dispatch2D(ce, D->fin, W, H);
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

bool dfMetalRender(const DFGpuPlan& plan, void* queue, void* srcBuffer, void* dstBuffer) {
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
        if (!encodeFrame(D, plan, cb, src, dst, used)) {
            D->release(used);
            return false;                                 // (nothing committed)
        }
        [cb addCompletedHandler:^(id<MTLCommandBuffer>) { D->release(used); }];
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
        const auto t0 = std::chrono::steady_clock::now();
        if (!dfMetalRender(plan, (__bridge void*)t->q, (__bridge void*)s, (__bridge void*)d)) return false;
        id<MTLCommandBuffer> cb = [t->q commandBuffer];               // the queue runs in order: wait for the frame
        [cb commit];
        [cb waitUntilCompleted];
        if (gpuMs) *gpuMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::memcpy(dst, d.contents, bytes);
        return true;
    }
}

void dfMetalTestClose(void* ctx) { delete (DFMtlTest*)ctx; }
