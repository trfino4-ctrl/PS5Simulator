#include "guest_cpu.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

typedef struct {
    uint64_t expected_pc;
    uint64_t increment;
    uint32_t calls;
} CalloutTestContext;

static ApexGuestCpuCalloutAction add_callout(
    A64CpuState *state, ApexGuestAddressSpace *space, void *opaque) {
    CalloutTestContext *context = (CalloutTestContext *)opaque;
    (void)space;
    if (state == NULL || context == NULL ||
        state->pc != context->expected_pc)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    state->x[0] += context->increment;
    ++context->calls;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction branch_callout(
    A64CpuState *state, ApexGuestAddressSpace *space, void *opaque) {
    uint64_t target = *(const uint64_t *)opaque;
    (void)space;
    if (state == NULL || target == 0u)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    state->pc = target;
    return APEX_GUEST_CPU_CALLOUT_BRANCH;
}

static ApexGuestCpuCalloutAction fail_callout(
    A64CpuState *state, ApexGuestAddressSpace *space, void *opaque) {
    (void)state;
    (void)space;
    (void)opaque;
    return APEX_GUEST_CPU_CALLOUT_ERROR;
}

static void test_bl_dispatches_to_registered_host_callout(void) {
    ApexGuestAddressSpace space;
    ApexGuestCpuRunner runner;
    ApexGuestCpuStats stats;
    A64CpuState initial;
    CalloutTestContext context;
    uint8_t code[16];
    const uint64_t code_base = UINT64_C(0xb0000000);
    const uint64_t callout_address = code_base + UINT64_C(0x100);
    const uint64_t stop_pc = UINT64_C(0xdeadbeef3000);

    memset(code, 0, sizeof(code));
    put32(code, 0x94000040u);      /* BL +0x100 */
    put32(code + 4u, 0xd61f0260u); /* BR X19 */
    memset(&initial, 0, sizeof(initial));
    initial.pc = code_base;
    initial.x[0] = 35u;
    initial.x[19] = stop_pc;
    initial.x[30] = stop_pc;

    context.expected_pc = callout_address;
    context.increment = 7u;
    context.calls = 0u;

    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code), code,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(&runner, &space, &initial, stop_pc) ==
           APEX_GUEST_CPU_OK);

    assert(apex_guest_cpu_register_callout(&runner, callout_address,
        add_callout, &context) == APEX_GUEST_CPU_OK);
    assert(apex_guest_cpu_register_callout(&runner, callout_address,
        add_callout, &context) == APEX_GUEST_CPU_ERR_CALLOUT_DUPLICATE);
    assert(apex_guest_cpu_run(&runner, 16u, &stats) == APEX_GUEST_CPU_HALTED);
    assert(runner.state.x[0] == 42u);
    assert(runner.state.x[30] == code_base + 4u);
    assert(runner.state.pc == stop_pc);
    assert(context.calls == 1u);
    assert(stats.callouts_executed == 1u);
    assert(stats.instructions_executed == 2u);
    assert(stats.blocks_executed == 2u);

    assert(apex_guest_cpu_unregister_callout(&runner, callout_address) ==
           APEX_GUEST_CPU_OK);
    assert(apex_guest_cpu_unregister_callout(&runner, callout_address) ==
           APEX_GUEST_CPU_ERR_CALLOUT);
    apex_guest_cpu_runner_destroy(&runner);
    apex_guest_address_space_reset(&space);
}

static void test_callout_can_branch_or_fail_explicitly(void) {
    ApexGuestAddressSpace space;
    ApexGuestCpuRunner runner;
    ApexGuestCpuStats stats;
    A64CpuState initial;
    uint8_t code[8];
    const uint64_t code_base = UINT64_C(0xc0000000);
    const uint64_t callout_address = code_base + UINT64_C(0x100);
    const uint64_t stop_pc = UINT64_C(0xdeadbeef4000);

    memset(code, 0, sizeof(code));
    put32(code, 0x94000040u); /* BL +0x100 */
    memset(&initial, 0, sizeof(initial));
    initial.pc = code_base;
    initial.x[19] = stop_pc;

    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code), code,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(&runner, &space, &initial, stop_pc) ==
           APEX_GUEST_CPU_OK);
    assert(apex_guest_cpu_register_callout(&runner, callout_address,
        branch_callout, (void *)&stop_pc) == APEX_GUEST_CPU_OK);
    assert(apex_guest_cpu_run(&runner, 8u, &stats) == APEX_GUEST_CPU_HALTED);
    assert(runner.state.pc == stop_pc);
    assert(stats.callouts_executed == 1u);
    apex_guest_cpu_runner_destroy(&runner);

    memset(&initial, 0, sizeof(initial));
    initial.pc = code_base;
    apex_guest_address_space_reset(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code), code,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(&runner, &space, &initial, 0u) ==
           APEX_GUEST_CPU_OK);
    assert(apex_guest_cpu_register_callout(&runner, callout_address,
        fail_callout, NULL) == APEX_GUEST_CPU_OK);
    assert(apex_guest_cpu_run(&runner, 8u, &stats) ==
           APEX_GUEST_CPU_ERR_CALLOUT);
    assert(stats.last_error_pc == callout_address);
    apex_guest_cpu_runner_destroy(&runner);
    apex_guest_address_space_reset(&space);
}

static void test_register_only_block_uses_jit(void) {
    ApexGuestAddressSpace space;
    ApexGuestCpuRunner runner;
    ApexGuestCpuStats stats;
    A64CpuState initial;
    uint8_t code[64];
    const uint64_t code_base = UINT64_C(0x50000000);
    const uint64_t stop_pc = UINT64_C(0xdeadbeef0000);

    memset(code, 0, sizeof(code));
    put32(code, 0xd2800540u);     /* MOVZ X0, #42 */
    put32(code + 4u, 0xd65f03c0u); /* RET X30 */
    memset(&initial, 0, sizeof(initial));
    initial.pc = code_base;
    initial.x[30] = stop_pc;

    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code), code,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(&runner, &space, &initial, stop_pc) ==
           APEX_GUEST_CPU_OK);

    assert(apex_guest_cpu_run(&runner, 16u, &stats) == APEX_GUEST_CPU_HALTED);
    assert(runner.state.x[0] == 42u);
    assert(runner.state.pc == stop_pc);
    assert(stats.instructions_executed == 2u);
    assert(stats.blocks_executed == 1u);
    assert(stats.jit_blocks_executed == 1u);
    assert(stats.cache_misses == 1u);

    apex_guest_cpu_runner_destroy(&runner);
    apex_guest_address_space_reset(&space);
}

static void test_memory_block_runs_through_checked_interpreter(void) {
    ApexGuestAddressSpace space;
    ApexGuestCpuRunner runner;
    ApexGuestCpuStats stats;
    A64CpuState initial;
    uint8_t code[64], data[64];
    uint64_t stored = 0u;
    const uint64_t code_base = UINT64_C(0x60000000);
    const uint64_t data_base = UINT64_C(0x70000000);
    const uint64_t stop_pc = UINT64_C(0xdeadbeef1000);

    memset(code, 0, sizeof(code));
    memset(data, 0, sizeof(data));
    put32(code, 0xf90003e0u);      /* STR X0, [SP] */
    put32(code + 4u, 0xf94003e1u); /* LDR X1, [SP] */
    put32(code + 8u, 0xd65f03c0u); /* RET X30 */
    memset(&initial, 0, sizeof(initial));
    initial.pc = code_base;
    initial.sp = data_base + 8u;
    initial.x[0] = UINT64_C(0x123456789abcdef0);
    initial.x[30] = stop_pc;

    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code), code,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_map(&space, data_base, sizeof(data), data,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(&runner, &space, &initial, stop_pc) ==
           APEX_GUEST_CPU_OK);

    assert(apex_guest_cpu_run(&runner, 16u, &stats) == APEX_GUEST_CPU_HALTED);
    assert(runner.state.x[1] == initial.x[0]);
    assert(runner.state.pc == stop_pc);
    assert(stats.instructions_executed == 3u);
    assert(stats.blocks_executed == 1u);
    assert(stats.jit_blocks_executed == 0u);
    memcpy(&stored, data + 8u, sizeof(stored));
    assert(stored == initial.x[0]);

    apex_guest_cpu_runner_destroy(&runner);
    apex_guest_address_space_reset(&space);
}

static void test_budget_and_code_generation_invalidation(void) {
    ApexGuestAddressSpace space;
    ApexGuestCpuRunner runner;
    ApexGuestCpuStats stats;
    A64CpuState initial;
    uint8_t code[32];
    const uint64_t code_base = UINT64_C(0x80000000);
    const uint64_t stop_pc = UINT64_C(0xdeadbeef2000);

    memset(code, 0, sizeof(code));
    put32(code, 0xd2800540u);      /* MOVZ X0, #42 */
    put32(code + 4u, 0xd65f03c0u); /* RET X30 */
    memset(&initial, 0, sizeof(initial));
    initial.pc = code_base;
    initial.x[30] = stop_pc;

    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code), code,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE |
        APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(&runner, &space, &initial, stop_pc) ==
           APEX_GUEST_CPU_OK);

    assert(apex_guest_cpu_run(&runner, 1u, &stats) ==
           APEX_GUEST_CPU_BUDGET_EXHAUSTED);
    assert(runner.state.x[0] == 42u);
    assert(stats.instructions_executed == 1u);
    assert(stats.cache_misses == 1u);

    put32(code, 0xd2800160u); /* MOVZ X0, #11 */
    assert(apex_guest_address_space_write(&space, code_base, code, 4u) ==
           APEX_GUEST_MEMORY_OK);
    assert(space.code_generation != runner.code_generation);
    runner.state.pc = code_base;
    runner.state.x[0] = 0u;

    assert(apex_guest_cpu_run(&runner, 16u, &stats) == APEX_GUEST_CPU_HALTED);
    assert(runner.state.x[0] == 11u);
    assert(stats.cache_misses == 1u);
    assert(runner.code_generation == space.code_generation);

    apex_guest_cpu_runner_destroy(&runner);
    apex_guest_address_space_reset(&space);
}

static void test_self_branch_is_bounded_by_instruction_budget(void) {
    ApexGuestAddressSpace space;
    ApexGuestCpuRunner runner;
    ApexGuestCpuStats stats;
    A64CpuState initial;
    uint8_t code[16];
    const uint64_t code_base = UINT64_C(0xa0000000);

    memset(code, 0, sizeof(code));
    put32(code, 0x14000000u); /* B . */
    memset(&initial, 0, sizeof(initial));
    initial.pc = code_base;

    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code), code,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(&runner, &space, &initial, 0u) ==
           APEX_GUEST_CPU_OK);

    assert(apex_guest_cpu_run(&runner, 5u, &stats) ==
           APEX_GUEST_CPU_BUDGET_EXHAUSTED);
    assert(runner.state.pc == code_base);
    assert(stats.instructions_executed == 5u);
    assert(stats.blocks_executed == 5u);
    assert(stats.cache_misses == 1u);
    assert(stats.cache_hits == 4u);

    apex_guest_cpu_runner_destroy(&runner);
    apex_guest_address_space_reset(&space);
}

static void test_unsupported_instruction_fails_explicitly(void) {
    ApexGuestAddressSpace space;
    ApexGuestCpuRunner runner;
    ApexGuestCpuStats stats;
    A64CpuState initial;
    uint8_t code[8];
    const uint64_t code_base = UINT64_C(0x90000000);

    memset(code, 0, sizeof(code));
    put32(code, UINT32_C(0xffffffff));
    memset(&initial, 0, sizeof(initial));
    initial.pc = code_base;

    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code), code,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(&runner, &space, &initial, 0u) ==
           APEX_GUEST_CPU_OK);
    assert(apex_guest_cpu_run(&runner, 8u, &stats) ==
           APEX_GUEST_CPU_ERR_UNSUPPORTED);
    assert(stats.last_error_pc == code_base);
    assert(stats.last_error_instruction == UINT32_C(0xffffffff));

    apex_guest_cpu_runner_destroy(&runner);
    apex_guest_address_space_reset(&space);
}

int main(void) {
    test_bl_dispatches_to_registered_host_callout();
    test_callout_can_branch_or_fail_explicitly();
    test_register_only_block_uses_jit();
    test_memory_block_runs_through_checked_interpreter();
    test_budget_and_code_generation_invalidation();
    test_self_branch_is_bounded_by_instruction_budget();
    test_unsupported_instruction_fails_explicitly();
    puts("AArch64 guest CPU dispatcher: all tests passed");
    return 0;
}
