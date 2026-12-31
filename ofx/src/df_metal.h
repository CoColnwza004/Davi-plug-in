// =============================================================================
//  df_metal.h  -  Metal (Apple GPU) back end of the DaviFilm engine (macOS)
//
//  DaVinci Resolve on a Mac renders on the GPU with Metal.  A CPU plug-in makes
//  it copy every frame from the GPU to the CPU and back, and waits for the CPU
//  to finish - the main cost when several effects are stacked.  With Metal the
//  frame stays on the GPU: the plug-in only adds its kernels to Resolve's own
//  command queue.  The LUTs are still built on the CPU (when a parameter
//  changes) and then uploaded once.
// =============================================================================
#pragma once
#include <cstddef>
#include <functional>

#include "df_info.h"

struct DFGpuPlan;

// Enqueue one frame on the host's queue (id<MTLCommandQueue>); src / dst are the
// host's id<MTLBuffer> images.  Does not wait for the GPU.  false: nothing was
// enqueued (no Metal, kernels failed to compile ...) - use dfMetalCpuFallback.
bool dfMetalRender(const DFGpuPlan& plan, void* queue, void* srcBuffer, void* dstBuffer, const DFInfoBox* box = nullptr);
// GPU time of a frame (ms, average of the recent ones; every DaviFilm node of the process), 0: none yet
double dfMetalFrameMs();

// Run a CPU render on Metal images: copies both buffers to host memory, calls
// render(srcHost, dstHost) and copies the destination back.  For the views and
// settings the GPU path does not cover.
bool dfMetalCpuFallback(void* queue, void* srcBuffer, void* dstBuffer,
                        const std::function<void(const float* src, float* dst)>& render);

// tests (tests/gpu_test.cpp): own device + queue, shared buffers, waits for the result
void* dfMetalTestOpen();
// gpuMs: time the GPU spent on the frame
bool dfMetalTestRun(void* ctx, const DFGpuPlan& plan, const float* src, float* dst, int W, int H, double* gpuMs);
double dfMetalTestSpeed(void* ctx, const DFGpuPlan* plan, const float* src, int W, int H, int frames, int cfg);
void dfMetalTestClose(void* ctx);
