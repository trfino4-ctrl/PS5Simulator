#include "guest_cpu.h"

#include <string.h>

static void clear_cache_entry(ApexGuestCpuCacheEntry *entry) {
    if (entry == NULL) return;
    if (entry->jit_ready) a64_jit_destroy(&entry->jit);
    memset(entry, 0, sizeof(*entry));
}

static void clear_cache(ApexGuestCpuRunner *runner) {
    uint32_t i;
    if (runner == NULL) return;
    for (i = 0u; i < APEX_GUEST_CPU_CACHE_ENTRIES; ++i)
        clear_cache_entry(&runner->cache[i]);
}

static int block_uses_memory(const A64Block *block) {
    uint32_t i;
    if (block == NULL) return 0;
    for (i = 0u; i < block->count; ++i) {
        switch ((A64IROpcode)block->ops[i].opcode) {
            case A64_OP_LDR:
            case A64_OP_STR:
            case A64_OP_LDP:
            case A64_OP_STP:
            case A64_OP_LDR_LITERAL:
            case A64_OP_LDR_SIGNED:
                return 1;
            default:
                break;
        }
    }
    return 0;
}

static ApexGuestCpuCallout *find_callout(
    ApexGuestCpuRunner *runner, uint64_t guest_address) {
    uint32_t i;
    if (runner == NULL || guest_address == 0u) return NULL;
    for (i = 0u; i < runner->callout_count; ++i) {
        if (runner->callouts[i].guest_address == guest_address)
            return &runner->callouts[i];
    }
    return NULL;
}

ApexGuestCpuStatus apex_guest_cpu_register_callout(
    ApexGuestCpuRunner *runner, uint64_t guest_address,
    ApexGuestCpuCalloutFn callback, void *context) {
    ApexGuestCpuCallout *callout;
    if (runner == NULL || !runner->initialized ||
        guest_address == 0u || callback == NULL)
        return APEX_GUEST_CPU_ERR_ARGUMENT;
    if (find_callout(runner, guest_address) != NULL)
        return APEX_GUEST_CPU_ERR_CALLOUT_DUPLICATE;
    if (runner->callout_count >= APEX_GUEST_CPU_MAX_CALLOUTS)
        return APEX_GUEST_CPU_ERR_CALLOUT_LIMIT;
    callout = &runner->callouts[runner->callout_count++];
    callout->guest_address = guest_address;
    callout->callback = callback;
    callout->context = context;
    return APEX_GUEST_CPU_OK;
}

ApexGuestCpuStatus apex_guest_cpu_unregister_callout(
    ApexGuestCpuRunner *runner, uint64_t guest_address) {
    uint32_t i;
    if (runner == NULL || !runner->initialized || guest_address == 0u)
        return APEX_GUEST_CPU_ERR_ARGUMENT;
    for (i = 0u; i < runner->callout_count; ++i) {
        if (runner->callouts[i].guest_address == guest_address) {
            uint32_t j;
            for (j = i + 1u; j < runner->callout_count; ++j)
                runner->callouts[j - 1u] = runner->callouts[j];
            --runner->callout_count;
            memset(&runner->callouts[runner->callout_count], 0,
                   sizeof(runner->callouts[0]));
            return APEX_GUEST_CPU_OK;
        }
    }
    return APEX_GUEST_CPU_ERR_CALLOUT;
}

void apex_guest_cpu_clear_callouts(ApexGuestCpuRunner *runner) {
    if (runner == NULL) return;
    memset(runner->callouts, 0, sizeof(runner->callouts));
    runner->callout_count = 0u;
}

static ApexGuestCpuCacheEntry *find_cached_block(
    ApexGuestCpuRunner *runner, uint64_t guest_pc) {
    uint32_t i;
    for (i = 0u; i < APEX_GUEST_CPU_CACHE_ENTRIES; ++i) {
        ApexGuestCpuCacheEntry *entry = &runner->cache[i];
        if (entry->valid && entry->guest_pc == guest_pc &&
            entry->code_generation == runner->code_generation)
            return entry;
    }
    return NULL;
}

static ApexGuestCpuStatus translate_and_cache_block(
    ApexGuestCpuRunner *runner, uint64_t guest_pc,
    uint64_t remaining_budget, ApexGuestCpuStats *stats,
    ApexGuestCpuCacheEntry **out_entry) {
    uint8_t code[A64_MAX_BLOCK_OPS * 4u];
    size_t requested, fetched = 0u, code_size;
    uint64_t requested_instructions;
    ApexGuestMemoryStatus memory_status;
    A64Block block;
    A64Status translate_status;
    ApexGuestCpuCacheEntry *entry;
    A64JitStatus jit_status;

    if (out_entry != NULL) *out_entry = NULL;
    if (runner == NULL || out_entry == NULL || remaining_budget == 0u)
        return APEX_GUEST_CPU_ERR_ARGUMENT;

    requested_instructions = remaining_budget > A64_MAX_BLOCK_OPS ?
        A64_MAX_BLOCK_OPS : remaining_budget;
    requested = (size_t)requested_instructions * 4u;
    memory_status = apex_guest_address_space_fetch(
        runner->space, guest_pc, code, requested, &fetched);
    if (memory_status != APEX_GUEST_MEMORY_OK) {
        if (stats != NULL) stats->last_error_pc = guest_pc;
        return APEX_GUEST_CPU_ERR_FETCH;
    }
    code_size = fetched & ~(size_t)3u;
    if (code_size < 4u) {
        if (stats != NULL) stats->last_error_pc = guest_pc;
        return APEX_GUEST_CPU_ERR_FETCH;
    }

    memset(&block, 0, sizeof(block));
    translate_status = a64_translate_block(code, code_size, guest_pc, &block);
    if (translate_status != A64_OK || block.count == 0u) {
        if (stats != NULL) {
            stats->last_error_pc = block.error_pc != 0u ?
                                   block.error_pc : guest_pc;
            stats->last_error_instruction = block.error_instruction;
        }
        return translate_status == A64_ERR_SHORT_INSTRUCTION ||
               translate_status == A64_ERR_MEMORY ?
               APEX_GUEST_CPU_ERR_FETCH :
               translate_status == A64_ERR_UNSUPPORTED ?
               APEX_GUEST_CPU_ERR_UNSUPPORTED :
               APEX_GUEST_CPU_ERR_INTERNAL;
    }

    entry = &runner->cache[runner->next_victim];
    runner->next_victim = (runner->next_victim + 1u) %
                          APEX_GUEST_CPU_CACHE_ENTRIES;
    clear_cache_entry(entry);
    entry->guest_pc = guest_pc;
    entry->code_generation = runner->code_generation;
    entry->block = block;
    entry->uses_memory = (uint8_t)block_uses_memory(&block);
    entry->valid = 1u;

    /* Native JIT is used for register/control-flow-only blocks. Memory-bearing
     * blocks use the checked callback interpreter until JIT call stubs exist. */
    if (!entry->uses_memory) {
        jit_status = a64_jit_compile(&entry->block, &runner->allocator,
                                     &entry->jit);
        if (jit_status == A64_JIT_OK) entry->jit_ready = 1u;
    }

    *out_entry = entry;
    return APEX_GUEST_CPU_OK;
}

ApexGuestCpuStatus apex_guest_cpu_runner_init(
    ApexGuestCpuRunner *runner, ApexGuestAddressSpace *space,
    const A64CpuState *initial_state, uint64_t stop_pc) {
    if (runner == NULL || space == NULL || initial_state == NULL ||
        space->region_count > APEX_GUEST_MEMORY_MAX_REGIONS)
        return APEX_GUEST_CPU_ERR_ARGUMENT;
    memset(runner, 0, sizeof(*runner));
    runner->space = space;
    runner->state = *initial_state;
    runner->stop_pc = stop_pc;
    runner->code_generation = space->code_generation;
    apex_guest_address_space_bind_a64(space, &runner->memory);
    a64_jit_native_allocator(&runner->allocator);
    runner->initialized = 1u;
    return APEX_GUEST_CPU_OK;
}

void apex_guest_cpu_runner_destroy(ApexGuestCpuRunner *runner) {
    if (runner == NULL) return;
    clear_cache(runner);
    memset(runner, 0, sizeof(*runner));
}

ApexGuestCpuStatus apex_guest_cpu_run(
    ApexGuestCpuRunner *runner, uint64_t instruction_budget,
    ApexGuestCpuStats *out_stats) {
    ApexGuestCpuStats local_stats;
    ApexGuestCpuStats *stats = out_stats != NULL ? out_stats : &local_stats;
    if (stats != NULL) memset(stats, 0, sizeof(*stats));
    if (runner == NULL || !runner->initialized || runner->space == NULL ||
        instruction_budget == 0u)
        return APEX_GUEST_CPU_ERR_ARGUMENT;

    if (runner->code_generation != runner->space->code_generation) {
        clear_cache(runner);
        runner->code_generation = runner->space->code_generation;
    }

    while (stats->instructions_executed < instruction_budget) {
        uint64_t current_pc = runner->state.pc;
        uint64_t remaining = instruction_budget - stats->instructions_executed;
        ApexGuestCpuCacheEntry *entry;
        ApexGuestCpuStatus cache_status;
        int execute_status;

        if (runner->stop_pc != 0u && current_pc == runner->stop_pc)
            return APEX_GUEST_CPU_HALTED;

        {
            ApexGuestCpuCallout *callout = find_callout(runner, current_pc);
            if (callout != NULL) {
                ApexGuestCpuCalloutFn callback = callout->callback;
                void *context = callout->context;
                ApexGuestCpuCalloutAction action;
                if (stats->callouts_executed >= instruction_budget)
                    return APEX_GUEST_CPU_BUDGET_EXHAUSTED;
                action = callback(&runner->state, runner->space, context);
                ++stats->callouts_executed;
                if (action == APEX_GUEST_CPU_CALLOUT_RETURN) {
                    runner->state.pc = runner->state.x[30];
                } else if (action != APEX_GUEST_CPU_CALLOUT_BRANCH) {
                    stats->last_error_pc = current_pc;
                    return APEX_GUEST_CPU_ERR_CALLOUT;
                }
                if (runner->stop_pc != 0u &&
                    runner->state.pc == runner->stop_pc)
                    return APEX_GUEST_CPU_HALTED;
                continue;
            }
        }

        if (runner->code_generation != runner->space->code_generation) {
            clear_cache(runner);
            runner->code_generation = runner->space->code_generation;
        }

        entry = find_cached_block(runner, current_pc);
        if (entry != NULL) {
            ++stats->cache_hits;
        } else {
            ++stats->cache_misses;
            cache_status = translate_and_cache_block(
                runner, current_pc, remaining, stats, &entry);
            if (cache_status != APEX_GUEST_CPU_OK)
                return cache_status;
        }

        stats->last_block_pc = current_pc;
        if (entry->jit_ready && !entry->uses_memory) {
            execute_status = a64_jit_execute(&entry->jit,
                                             &runner->state, NULL);
            ++stats->jit_blocks_executed;
        } else {
            execute_status = a64_execute_block(&entry->block,
                                               &runner->state,
                                               &runner->memory);
        }
        if (execute_status < 0) {
            if (execute_status == A64_ERR_MEMORY)
                return APEX_GUEST_CPU_ERR_MEMORY;
            return APEX_GUEST_CPU_ERR_INTERNAL;
        }
        if (entry->block.count == 0u ||
            stats->instructions_executed >
                UINT64_MAX - entry->block.count)
            return APEX_GUEST_CPU_ERR_INTERNAL;
        stats->instructions_executed += entry->block.count;
        ++stats->blocks_executed;

        if (runner->stop_pc != 0u && runner->state.pc == runner->stop_pc)
            return APEX_GUEST_CPU_HALTED;
    }

    return APEX_GUEST_CPU_BUDGET_EXHAUSTED;
}

const char *apex_guest_cpu_status_string(ApexGuestCpuStatus status) {
    switch (status) {
        case APEX_GUEST_CPU_OK: return "ok";
        case APEX_GUEST_CPU_HALTED: return "guest reached its stop address";
        case APEX_GUEST_CPU_BUDGET_EXHAUSTED: return "guest instruction budget exhausted";
        case APEX_GUEST_CPU_ERR_ARGUMENT: return "invalid guest CPU runner argument";
        case APEX_GUEST_CPU_ERR_FETCH: return "guest instruction fetch failed";
        case APEX_GUEST_CPU_ERR_UNSUPPORTED: return "unsupported AArch64 instruction";
        case APEX_GUEST_CPU_ERR_MEMORY: return "guest data memory access failed";
        case APEX_GUEST_CPU_ERR_INTERNAL: return "guest CPU execution failed";
        case APEX_GUEST_CPU_ERR_CALLOUT: return "guest native callout failed";
        case APEX_GUEST_CPU_ERR_CALLOUT_LIMIT: return "guest native callout limit reached";
        case APEX_GUEST_CPU_ERR_CALLOUT_DUPLICATE: return "guest native callout address is already registered";
        default: return "unknown guest CPU status";
    }
}
