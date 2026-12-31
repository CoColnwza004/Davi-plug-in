#include "host_metal.h"
void* hostMetalQueue() { return nullptr; }
void* hostMetalBuffer(const float*, size_t) { return nullptr; }
void hostMetalRead(void*, float*, size_t) {}
void hostMetalFree(void*) {}
