// Metal mode of the test host (macOS): images are GPU buffers and the render action carries a
// command queue, as in DaVinci Resolve.  On with DF_HOST_METAL=1.
#pragma once
#include <cstddef>
void* hostMetalQueue();                                      // id<MTLCommandQueue>, null: CPU images
void* hostMetalBuffer(const float* data, size_t bytes);      // new id<MTLBuffer> in GPU memory holding data
void hostMetalRead(void* buffer, float* data, size_t bytes); // waits for the queue, then copies back
void hostMetalFree(void* buffer);
