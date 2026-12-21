#include "guest_memory.h"
#include "a64_jit.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void make_store_load_block(A64Block *block, uint64_t address) {
    memset(block, 0, sizeof(*block));
    block->count = 2u;
    block->ops[0].opcode = A64_OP_STR;
    block->ops[0].rd = 0u;
    block->ops[0].rn = 31u;
    block->ops[0].width = 8u;
    block->ops[0].shift_type = 0u;
    block->ops[0].pc = UINT64_C(0x4000);
    block->ops[0].immediate = 0u;
    block->ops[1].opcode = A64_OP_LDR;
    block->ops[1].rd = 1u;
    block->ops[1].rn = 31u;
    block->ops[1].width = 8u;
    block->ops[1].shift_type = 0u;
    block->ops[1].pc = UINT64_C(0x4004);
    block->ops[1].immediate = 0u;
    block->start_pc = UINT64_C(0x4000);
    block->next_pc = UINT64_C(0x4008);
    (void)address;
}

static void test_sparse_region_access_and_permissions(void) {
    ApexGuestAddressSpace space;
    uint8_t first[32], second[32];
    uint8_t bytes[8];
    const uint64_t first_base = UINT64_C(0x100000);
    const uint64_t second_base = UINT64_C(0x300000);
    uint64_t value = UINT64_C(0x8877665544332211);

    memset(first, 0, sizeof(first));
    memset(second, 0, sizeof(second));
    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, first_base, sizeof(first),
        first, APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE |
               APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_map(&space, second_base, sizeof(second),
        second, APEX_GUEST_MEM_READ) == APEX_GUEST_MEMORY_OK);
    assert(space.region_count == 2u);

    assert(apex_guest_address_space_write(&space, first_base + 8u,
        &value, sizeof(value)) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_read(&space, first_base + 8u,
        bytes, sizeof(bytes)) == APEX_GUEST_MEMORY_OK);
    assert(memcmp(bytes, &value, sizeof(bytes)) == 0);

    assert(apex_guest_address_space_check(&space, second_base, 8u,
        APEX_GUEST_MEM_READ) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_check(&space, second_base, 8u,
        APEX_GUEST_MEM_WRITE) == APEX_GUEST_MEMORY_ERR_ACCESS);
    assert(apex_guest_address_space_read(&space, first_base + 28u,
        bytes, sizeof(bytes)) == APEX_GUEST_MEMORY_ERR_RANGE);
    assert(apex_guest_address_space_read(&space, first_base + 32u,
        bytes, sizeof(bytes)) == APEX_GUEST_MEMORY_ERR_NOT_FOUND);

    assert(apex_guest_address_space_map(&space, first_base + 16u, 8u,
        first, APEX_GUEST_MEM_READ) == APEX_GUEST_MEMORY_ERR_OVERLAP);
    assert(apex_guest_address_space_map(&space, UINT64_MAX - 3u, 8u,
        first, APEX_GUEST_MEM_READ) == APEX_GUEST_MEMORY_ERR_RANGE);

    assert(apex_guest_address_space_unmap(&space, second_base,
        sizeof(second)) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_unmap(&space, second_base,
        sizeof(second)) == APEX_GUEST_MEMORY_ERR_NOT_FOUND);
    assert(space.region_count == 1u);
    apex_guest_address_space_reset(&space);
    assert(space.region_count == 0u);
}

static void test_interpreter_reads_and_writes_sparse_guest_memory(void) {
    ApexGuestAddressSpace space;
    A64Memory memory;
    A64CpuState cpu;
    A64Block block;
    uint8_t code_region[64];
    uint8_t data_region[64];
    uint64_t actual = 0u;
    const uint64_t code_base = UINT64_C(0x100000000);
    const uint64_t data_base = UINT64_C(0x200000000);

    memset(code_region, 0, sizeof(code_region));
    memset(data_region, 0, sizeof(data_region));
    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, code_base, sizeof(code_region),
        code_region, APEX_GUEST_MEM_READ | APEX_GUEST_MEM_EXEC) ==
        APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_map(&space, data_base, sizeof(data_region),
        data_region, APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE) ==
        APEX_GUEST_MEMORY_OK);
    apex_guest_address_space_bind_a64(&space, &memory);

    memset(&cpu, 0, sizeof(cpu));
    cpu.sp = data_base + 8u;
    cpu.x[0] = UINT64_C(0x123456789abcdef0);
    make_store_load_block(&block, data_base + 8u);
    assert(a64_execute_block(&block, &cpu, &memory) == 0);
    assert(cpu.x[1] == UINT64_C(0x123456789abcdef0));
    assert(apex_guest_address_space_read(&space, data_base + 8u,
        &actual, sizeof(actual)) == APEX_GUEST_MEMORY_OK);
    assert(actual == cpu.x[0]);

    /* Executable guest regions are readable but reject writes by default. */
    assert(apex_guest_address_space_check(&space, code_base, 4u,
        APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_check(&space, code_base, 4u,
        APEX_GUEST_MEM_WRITE) == APEX_GUEST_MEMORY_ERR_ACCESS);
}

static void test_jit_routes_sparse_memory_to_checked_interpreter(void) {
    ApexGuestAddressSpace space;
    A64Memory memory;
    A64CpuState cpu;
    A64Block block;
    A64JitAllocator allocator;
    A64JitCode code;
    uint8_t backing[64];
    int result;

    memset(backing, 0, sizeof(backing));
    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, UINT64_C(0x400000000),
        sizeof(backing), backing,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE) == APEX_GUEST_MEMORY_OK);
    apex_guest_address_space_bind_a64(&space, &memory);

    memset(&cpu, 0, sizeof(cpu));
    cpu.sp = UINT64_C(0x400000008);
    cpu.x[0] = UINT64_C(0xfeedfacecafebeef);
    make_store_load_block(&block, cpu.sp);

    a64_jit_native_allocator(&allocator);
    assert(a64_jit_compile(&block, &allocator, &code) == A64_JIT_OK);
    result = a64_jit_execute(&code, &cpu, &memory);
    assert(result == 0);
    assert(cpu.x[1] == UINT64_C(0xfeedfacecafebeef));
    a64_jit_destroy(&code);
}

static void test_region_capacity_supports_multiple_native_libraries(void) {
    ApexGuestAddressSpace space;
    uint8_t backing[40];
    unsigned i;
    memset(backing, 0, sizeof(backing));
    apex_guest_address_space_init(&space);
    for (i = 0u; i < 40u; ++i) {
        uint64_t address = UINT64_C(0x700000000) + (uint64_t)i * 0x1000u;
        assert(apex_guest_address_space_map(&space, address, 1u,
            &backing[i], APEX_GUEST_MEM_READ) == APEX_GUEST_MEMORY_OK);
    }
    assert(space.region_count == 40u);
    assert(apex_guest_address_space_check(&space, UINT64_C(0x700000000) +
        39u * 0x1000u, 1u, APEX_GUEST_MEM_READ) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_check(&space, UINT64_C(0x700000000) +
        39u * 0x1000u, 1u, APEX_GUEST_MEM_WRITE) ==
        APEX_GUEST_MEMORY_ERR_ACCESS);
    apex_guest_address_space_reset(&space);
}

static void test_invalid_memory_bind_cannot_access_guest(void) {
    ApexGuestAddressSpace space;
    A64Memory memory;
    A64CpuState cpu;
    A64Block block;
    uint8_t bytes[16];
    memset(bytes, 0, sizeof(bytes));
    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(&space, UINT64_C(0x9000),
        sizeof(bytes), bytes, APEX_GUEST_MEM_READ) == APEX_GUEST_MEMORY_OK);
    apex_guest_address_space_bind_a64(&space, &memory);
    memset(&cpu, 0, sizeof(cpu));
    cpu.sp = UINT64_C(0x9000);
    cpu.x[0] = 77u;
    make_store_load_block(&block, cpu.sp);
    assert(a64_execute_block(&block, &cpu, &memory) == A64_ERR_MEMORY);
    assert(bytes[0] == 0u);
}

int main(void) {
    test_sparse_region_access_and_permissions();
    test_interpreter_reads_and_writes_sparse_guest_memory();
    test_jit_routes_sparse_memory_to_checked_interpreter();
    test_invalid_memory_bind_cannot_access_guest();
    test_region_capacity_supports_multiple_native_libraries();
    puts("Sparse guest memory and AArch64 integration: all tests passed");
    return 0;
}
