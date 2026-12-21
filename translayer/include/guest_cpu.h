#ifndef APEX_GUEST_CPU_H
#define APEX_GUEST_CPU_H

#include "a64_jit.h"
#include "guest_memory.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_GUEST_CPU_CACHE_ENTRIES 32u
#define APEX_GUEST_CPU_MAX_CALLOUTS 64u

typedef enum {
    APEX_GUEST_CPU_OK = 0,
    APEX_GUEST_CPU_HALTED = 1,
    APEX_GUEST_CPU_BUDGET_EXHAUSTED = 2,
    APEX_GUEST_CPU_ERR_ARGUMENT = -1500,
    APEX_GUEST_CPU_ERR_FETCH = -1501,
    APEX_GUEST_CPU_ERR_UNSUPPORTED = -1502,
    APEX_GUEST_CPU_ERR_MEMORY = -1503,
    APEX_GUEST_CPU_ERR_INTERNAL = -1504,
    APEX_GUEST_CPU_ERR_CALLOUT = -1505,
    APEX_GUEST_CPU_ERR_CALLOUT_LIMIT = -1506,
    APEX_GUEST_CPU_ERR_CALLOUT_DUPLICATE = -1507
} ApexGuestCpuStatus;

typedef enum {
    APEX_GUEST_CPU_CALLOUT_RETURN = 0,
    APEX_GUEST_CPU_CALLOUT_BRANCH = 1,
    APEX_GUEST_CPU_CALLOUT_ERROR = -1
} ApexGuestCpuCalloutAction;

typedef ApexGuestCpuCalloutAction (*ApexGuestCpuCalloutFn)(
    A64CpuState *state, ApexGuestAddressSpace *space, void *context);

typedef struct {
    uint64_t guest_address;
    ApexGuestCpuCalloutFn callback;
    void *context;
} ApexGuestCpuCallout;

typedef struct {
    uint64_t guest_pc;
    uint64_t code_generation;
    A64Block block;
    A64JitCode jit;
    uint8_t valid;
    uint8_t jit_ready;
    uint8_t uses_memory;
} ApexGuestCpuCacheEntry;

typedef struct {
    uint64_t instructions_executed;
    uint64_t blocks_executed;
    uint64_t jit_blocks_executed;
    uint64_t callouts_executed;
    uint64_t cache_hits;
    uint64_t cache_misses;
    uint64_t last_block_pc;
    uint64_t last_error_pc;
    uint32_t last_error_instruction;
} ApexGuestCpuStats;

/*
 * Bounded AArch64 guest dispatcher. It fetches executable bytes from sparse
 * guest memory, translates up to 64 instructions into IR, caches blocks, and
 * executes supported blocks with the x86-64 JIT or checked interpreter.
 * Blocks containing guest loads/stores use the callback-backed interpreter
 * path. Unknown ARM64 instructions fail explicitly; there is no silent skip.
 */
typedef struct {
    A64CpuState state;
    ApexGuestAddressSpace *space;
    A64Memory memory;
    A64JitAllocator allocator;
    ApexGuestCpuCacheEntry cache[APEX_GUEST_CPU_CACHE_ENTRIES];
    uint32_t next_victim;
    uint32_t callout_count;
    ApexGuestCpuCallout callouts[APEX_GUEST_CPU_MAX_CALLOUTS];
    uint64_t code_generation;
    uint64_t stop_pc;
    uint8_t initialized;
} ApexGuestCpuRunner;

ApexGuestCpuStatus apex_guest_cpu_runner_init(
    ApexGuestCpuRunner *runner, ApexGuestAddressSpace *space,
    const A64CpuState *initial_state, uint64_t stop_pc);
void apex_guest_cpu_runner_destroy(ApexGuestCpuRunner *runner);
ApexGuestCpuStatus apex_guest_cpu_register_callout(
    ApexGuestCpuRunner *runner, uint64_t guest_address,
    ApexGuestCpuCalloutFn callback, void *context);
ApexGuestCpuStatus apex_guest_cpu_unregister_callout(
    ApexGuestCpuRunner *runner, uint64_t guest_address);
void apex_guest_cpu_clear_callouts(ApexGuestCpuRunner *runner);
ApexGuestCpuStatus apex_guest_cpu_run(
    ApexGuestCpuRunner *runner, uint64_t instruction_budget,
    ApexGuestCpuStats *out_stats);
const char *apex_guest_cpu_status_string(ApexGuestCpuStatus status);

#ifdef __cplusplus
}
#endif

#endif
