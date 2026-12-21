#ifndef A64_JIT_H
#define A64_JIT_H

#include "a64_translate.h"

#ifdef __cplusplus
extern "C" {
#endif

#define A64_JIT_DEFAULT_CAPACITY 32768u

typedef enum {
    A64_JIT_OK = 0,
    A64_JIT_ERR_ARGUMENT = -100,
    A64_JIT_ERR_ALLOC = -101,
    A64_JIT_ERR_CAPACITY = -102,
    A64_JIT_ERR_PROTECTION = -103,
    A64_JIT_ERR_UNSUPPORTED = -104,
    A64_JIT_ERR_PLATFORM = -105
} A64JitStatus;

typedef int (*A64JitFunction)(A64CpuState *state, A64Memory *memory);

typedef struct {
    uint8_t *writable;
    void *executable;
    size_t capacity;
    void *opaque;
} A64JitBuffer;

typedef struct {
    int (*allocate)(void *context, size_t capacity, A64JitBuffer *buffer);
    int (*seal)(void *context, A64JitBuffer *buffer, size_t code_size);
    void (*release)(void *context, A64JitBuffer *buffer);
    void *context;
} A64JitAllocator;

typedef struct {
    A64JitBuffer buffer;
    A64JitAllocator allocator;
    size_t code_size;
    A64Block fallback_block;
} A64JitCode;

/*
 * Build native x86-64 code from an already translated A64 IR block.
 * The generated function uses the System V ABI:
 *     int generated(A64CpuState *state, A64Memory *memory)
 *
 * The allocator must provide writable memory and convert it to executable
 * memory in seal() without ever leaving a writable+executable mapping.
 */
A64JitStatus a64_jit_compile(const A64Block *block,
                             const A64JitAllocator *allocator,
                             A64JitCode *out);
int a64_jit_execute(const A64JitCode *code, A64CpuState *state,
                    A64Memory *memory);
void a64_jit_destroy(A64JitCode *code);

/* POSIX/Orbis native allocator: RW mapping -> RX mapping at seal time. */
void a64_jit_native_allocator(A64JitAllocator *out);

#ifdef __cplusplus
}
#endif

#endif
