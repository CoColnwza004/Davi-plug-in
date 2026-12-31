#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <cstdlib>
#include <cstring>
#include "host_metal.h"

static id<MTLCommandQueue> queue() {
    static id<MTLCommandQueue> q = [] () -> id<MTLCommandQueue> {
        const char* e = getenv("DF_HOST_METAL");
        if (!e || *e != '1') return nil;
        return [MTLCreateSystemDefaultDevice() newCommandQueue];
    }();
    return q;
}
void* hostMetalQueue() { return (__bridge void*)queue(); }

static void copy(id<MTLBuffer> from, id<MTLBuffer> to, size_t bytes) {
    id<MTLCommandBuffer> cb = [queue() commandBuffer];
    id<MTLBlitCommandEncoder> b = [cb blitCommandEncoder];
    [b copyFromBuffer:from sourceOffset:0 toBuffer:to destinationOffset:0 size:bytes];
    [b endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
}
void* hostMetalBuffer(const float* data, size_t bytes) {
    @autoreleasepool {
        id<MTLDevice> dev = queue().device;
        id<MTLBuffer> up = [dev newBufferWithBytes:data length:bytes options:MTLResourceStorageModeShared];
        id<MTLBuffer> b = [dev newBufferWithLength:bytes options:MTLResourceStorageModePrivate];     // no CPU access, as in Resolve
        copy(up, b, bytes);
        return (__bridge_retained void*)b;
    }
}
void hostMetalRead(void* buffer, float* data, size_t bytes) {
    @autoreleasepool {
        id<MTLBuffer> down = [queue().device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        copy((__bridge id<MTLBuffer>)buffer, down, bytes);
        std::memcpy(data, down.contents, bytes);
    }
}
void hostMetalFree(void* buffer) { if (buffer) { id<MTLBuffer> b = (__bridge_transfer id<MTLBuffer>)buffer; (void)b; } }
