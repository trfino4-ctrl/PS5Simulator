#include "a64_jit.h"

#include <stddef.h>
#include <sys/mman.h>

#ifndef MAP_ANON
#error "The native JIT allocator requires anonymous mmap support"
#endif

static int native_allocate(void *context, size_t capacity,
                           A64JitBuffer *buffer) {
    void *mapping;
    (void)context;
    if (!buffer || capacity == 0) return -1;

    mapping = mmap(NULL, capacity, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANON, -1, 0);
    if (mapping == MAP_FAILED) return -1;

    buffer->writable = (uint8_t *)mapping;
    buffer->executable = mapping;
    buffer->capacity = capacity;
    buffer->opaque = NULL;
    return 0;
}

static int native_seal(void *context, A64JitBuffer *buffer,
                       size_t code_size) {
    (void)context;
    if (!buffer || !buffer->writable || !buffer->executable ||
        code_size == 0 || code_size > buffer->capacity)
        return -1;

    /* Strict W^X: remove write permission before granting execute permission. */
    return mprotect(buffer->executable, buffer->capacity,
                    PROT_READ | PROT_EXEC);
}

static void native_release(void *context, A64JitBuffer *buffer) {
    (void)context;
    if (!buffer) return;
    if (buffer->executable && buffer->capacity != 0)
        munmap(buffer->executable, buffer->capacity);
    buffer->writable = NULL;
    buffer->executable = NULL;
    buffer->capacity = 0;
    buffer->opaque = NULL;
}

void a64_jit_native_allocator(A64JitAllocator *out) {
    if (!out) return;
    out->allocate = native_allocate;
    out->seal = native_seal;
    out->release = native_release;
    out->context = NULL;
}
