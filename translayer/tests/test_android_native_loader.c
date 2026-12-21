#include "android_native_loader.h"
#include "guest_memory.h"
#include "guest_cpu.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FILE_SIZE 0x700u
#define DYNAMIC_OFFSET 0x180u
#define HASH_OFFSET 0x2c0u
#define SYMBOL_OFFSET 0x300u
#define STRING_OFFSET 0x360u
#define VERSION_OFFSET 0x3a0u
#define VERSION_NEED_OFFSET 0x3a8u
#define VERSION_DEF_OFFSET 0x4a0u
#define RELA_OFFSET 0x440u
#define JMP_OFFSET 0x470u

static void put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void put64(uint8_t *p, uint64_t value) {
    put32(p, (uint32_t)value);
    put32(p + 4, (uint32_t)(value >> 32));
}

static uint64_t get64(const uint8_t *p) {
    return (uint64_t)p[0] | ((uint64_t)p[1] << 8) |
           ((uint64_t)p[2] << 16) | ((uint64_t)p[3] << 24) |
           ((uint64_t)p[4] << 32) | ((uint64_t)p[5] << 40) |
           ((uint64_t)p[6] << 48) | ((uint64_t)p[7] << 56);
}

static void make_module(uint8_t file[FILE_SIZE], int root_module) {
    static const char strings[] =
        "\0external_fn\0internal_data\0LIBC\0libprovider.so\0";
    uint8_t *program, *dynamic;
    unsigned i;
    const uint64_t tags[19][2] = {
        {5u, STRING_OFFSET}, {10u, sizeof(strings)},
        {6u, SYMBOL_OFFSET}, {11u, 24u},
        {UINT64_C(0x6ffffef5), HASH_OFFSET},
        {UINT64_C(0x6ffffff0), VERSION_OFFSET},
        {UINT64_C(0x6ffffffe), VERSION_NEED_OFFSET},
        {UINT64_C(0x6fffffff), 1u},
        {UINT64_C(0x6ffffffc), VERSION_DEF_OFFSET},
        {UINT64_C(0x6ffffffd), 1u},
        {7u, RELA_OFFSET}, {8u, 48u}, {9u, 24u},
        {23u, JMP_OFFSET}, {2u, 24u}, {20u, 7u},
        {14u, root_module ? 13u : 32u}, {12u, 0x120u}, {0u, 0u}
    };

    memset(file, 0, FILE_SIZE);
    file[0] = 0x7fu; file[1] = 'E'; file[2] = 'L'; file[3] = 'F';
    file[4] = 2u; file[5] = 1u; file[6] = 1u;
    put16(file + 16u, 3u);
    put16(file + 18u, 183u);
    put32(file + 20u, 1u);
    put64(file + 32u, 64u);
    put16(file + 52u, 64u);
    put16(file + 54u, 56u);
    put16(file + 56u, 2u);

    program = file + 64u;
    put32(program, 1u); put32(program + 4u, 7u);
    put64(program + 32u, FILE_SIZE);
    put64(program + 40u, 0x800u);
    put64(program + 48u, 0x1000u);

    program += 56u;
    put32(program, 2u); put32(program + 4u, 6u);
    put64(program + 8u, DYNAMIC_OFFSET);
    put64(program + 16u, DYNAMIC_OFFSET);
    put64(program + 32u, root_module ? 320u : 304u);
    put64(program + 40u, root_module ? 320u : 304u);
    put64(program + 48u, 8u);

    dynamic = file + DYNAMIC_OFFSET;
    for (i = 0u; i < 19u; ++i) {
        put64(dynamic + i * 16u, tags[i][0]);
        put64(dynamic + i * 16u + 8u, tags[i][1]);
    }
    if (root_module) {
        /* Add DT_NEEDED(libprovider.so), followed by the real DT_NULL. */
        put64(dynamic + 18u * 16u, 1u);
        put64(dynamic + 18u * 16u + 8u, 32u);
        put64(dynamic + 19u * 16u, 0u);
        put64(dynamic + 19u * 16u + 8u, 0u);
    }

    put32(file + HASH_OFFSET, 1u);
    put32(file + HASH_OFFSET + 4u, 1u);
    put32(file + HASH_OFFSET + 8u, 1u);
    put32(file + HASH_OFFSET + 12u, 5u);
    put32(file + HASH_OFFSET + 24u, 1u);
    put32(file + HASH_OFFSET + 28u, 0u);
    put32(file + HASH_OFFSET + 32u, 1u);

    put32(file + SYMBOL_OFFSET + 24u, 1u);
    file[SYMBOL_OFFSET + 28u] = 0x12u; /* global function */
    put32(file + SYMBOL_OFFSET + 48u, 13u);
    file[SYMBOL_OFFSET + 52u] = 0x11u;
    put16(file + SYMBOL_OFFSET + 54u, 0xfff1u); /* ABS symbol 2 */
    put64(file + SYMBOL_OFFSET + 56u, 0x7770u);
    put64(file + SYMBOL_OFFSET + 64u, 8u);
    memcpy(file + STRING_OFFSET, strings, sizeof(strings));

    /* Tiny executable guest function used by the loader-to-CPU integration test. */
    put32(file + 0x100u, UINT32_C(0xd2800540)); /* MOVZ X0, #42 */
    put32(file + 0x104u, UINT32_C(0xd65f03c0)); /* RET X30 */
    /* Constructors set X19 differently so dependency-first order is observable. */
    put32(file + 0x120u, root_module ? UINT32_C(0xd2800053) :
                                      UINT32_C(0xd2800033)); /* MOVZ X19, #2/#1 */
    put32(file + 0x124u, UINT32_C(0xd65f03c0)); /* RET X30 */

    /* Symbol 1 is an undefined versioned import in root, a provider export in dependency. */
    put16(file + SYMBOL_OFFSET + 30u, root_module ? 0u : 1u);
    if (!root_module) put64(file + SYMBOL_OFFSET + 32u, 0x80u);

    put16(file + VERSION_OFFSET + 2u, 2u);
    put16(file + VERSION_OFFSET + 4u, 1u);
    put16(file + VERSION_NEED_OFFSET, 1u);
    put16(file + VERSION_NEED_OFFSET + 2u, 1u);
    put32(file + VERSION_NEED_OFFSET + 4u, 32u); /* libprovider.so */
    put32(file + VERSION_NEED_OFFSET + 8u, 16u);
    put32(file + VERSION_NEED_OFFSET + 16u, 0u);
    put16(file + VERSION_NEED_OFFSET + 22u, 2u);
    put32(file + VERSION_NEED_OFFSET + 24u, 27u); /* LIBC */
    put16(file + VERSION_DEF_OFFSET, 1u);
    put16(file + VERSION_DEF_OFFSET + 4u, 2u);
    put16(file + VERSION_DEF_OFFSET + 6u, 1u);
    put32(file + VERSION_DEF_OFFSET + 12u, 20u);
    put32(file + VERSION_DEF_OFFSET + 20u, 27u);

    put64(file + RELA_OFFSET, 0x600u);
    put64(file + RELA_OFFSET + 8u, (UINT64_C(2) << 32) | 257u);
    put64(file + RELA_OFFSET + 16u, 4u);
    put64(file + RELA_OFFSET + 24u, 0x608u);
    put64(file + RELA_OFFSET + 32u, (UINT64_C(1) << 32) | 1025u);
    put64(file + JMP_OFFSET, 0x610u);
    put64(file + JMP_OFFSET + 8u, (UINT64_C(1) << 32) | 1026u);
}

static void write_module(const char *path, int root_module) {
    uint8_t bytes[FILE_SIZE];
    FILE *file;
    make_module(bytes, root_module);
    file = fopen(path, "wb");
    assert(file != NULL);
    assert(fwrite(bytes, 1u, sizeof(bytes), file) == sizeof(bytes));
    assert(fclose(file) == 0);
}

static void clear_modules(void) {
    (void)unlink("build/native_map/libroot.so");
    (void)unlink("build/native_map/libprovider.so");
}

static void test_cross_module_symbol_relocations(void) {
    ApexAndroidNativeLoadMap map;
    const ApexAndroidLoadedNativeModule *root, *provider;
    uint64_t provider_function;

    clear_modules();
    write_module("build/native_map/libroot.so", 1);
    write_module("build/native_map/libprovider.so", 0);
    memset(&map, 0, sizeof(map));

    assert(apex_android_native_load_map_create(
        "build/native_map", "libroot.so", UINT64_C(0x1000000000), &map) ==
        APEX_NATIVE_LOAD_OK);
    assert(map.module_count == 2u);
    assert(map.root_module_index < map.module_count);
    assert(map.dependency_cycle_count == 0u);

    root = &map.modules[map.root_module_index];
    provider = apex_android_native_load_map_find(&map, "libprovider.so");
    assert(provider != NULL && root->image_bytes != NULL &&
           provider->image_bytes != NULL);
    assert(root->elf.loaded && provider->elf.loaded);
    assert(provider->guest_end < root->guest_start);
    assert(root->image_size == 0x800u && provider->image_size == 0x800u);

    provider_function = provider->load_bias + 0x80u;
    /* ABS64 uses the absolute symbol plus its addend. */
    assert(get64(root->image_bytes + 0x600u) == UINT64_C(0x7774));
    /* GLOB_DAT and JUMP_SLOT resolve the versioned symbol from libprovider.so. */
    assert(get64(root->image_bytes + 0x608u) == provider_function);
    assert(get64(root->image_bytes + 0x610u) == provider_function);
    /* The provider's own relocations also target its loaded export. */
    assert(get64(provider->image_bytes + 0x608u) == provider_function);
    assert(get64(provider->image_bytes + 0x610u) == provider_function);

    apex_android_native_load_map_destroy(&map);
    assert(map.module_count == 0u);
}

static void test_loaded_pt_load_segments_bind_to_a64_memory(void) {
    ApexAndroidNativeLoadMap map;
    ApexGuestAddressSpace address_space;
    A64Memory memory;
    A64CpuState cpu;
    A64Block block;
    const ApexAndroidLoadedNativeModule *root;
    uint64_t address, stored = 0u;

    clear_modules();
    write_module("build/native_map/libroot.so", 1);
    write_module("build/native_map/libprovider.so", 0);
    memset(&map, 0, sizeof(map));
    apex_guest_address_space_init(&address_space);
    assert(apex_android_native_load_map_create(
        "build/native_map", "libroot.so", UINT64_C(0x2000000000), &map) ==
        APEX_NATIVE_LOAD_OK);
    assert(apex_android_native_load_map_map_guest(&map, &address_space) ==
           APEX_NATIVE_LOAD_OK);
    assert(address_space.region_count == 2u);

    root = &map.modules[map.root_module_index];
    address = root->guest_start + UINT64_C(0x650);
    assert(apex_guest_address_space_check(&address_space, root->guest_start,
        4u, APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_check(&address_space, address, 8u,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE) ==
        APEX_GUEST_MEMORY_OK);

    apex_guest_address_space_bind_a64(&address_space, &memory);
    memset(&cpu, 0, sizeof(cpu));
    cpu.sp = address;
    cpu.x[0] = UINT64_C(0xa55aa55adeadbeef);
    memset(&block, 0, sizeof(block));
    block.count = 2u;
    block.ops[0].opcode = A64_OP_STR;
    block.ops[0].rd = 0u;
    block.ops[0].rn = 31u;
    block.ops[0].width = 8u;
    block.ops[0].pc = UINT64_C(0x8000);
    block.ops[1].opcode = A64_OP_LDR;
    block.ops[1].rd = 1u;
    block.ops[1].rn = 31u;
    block.ops[1].width = 8u;
    block.ops[1].pc = UINT64_C(0x8004);
    assert(a64_execute_block(&block, &cpu, &memory) == 0);
    assert(cpu.x[1] == cpu.x[0]);
    assert(apex_guest_address_space_read(&address_space, address, &stored,
        sizeof(stored)) == APEX_GUEST_MEMORY_OK);
    assert(stored == cpu.x[0]);

    assert(apex_android_native_load_map_unmap_guest(&map, &address_space) ==
           APEX_NATIVE_LOAD_OK);
    assert(address_space.region_count == 0u);
    assert(apex_guest_address_space_check(&address_space, address, 8u,
        APEX_GUEST_MEM_READ) == APEX_GUEST_MEMORY_ERR_NOT_FOUND);

    apex_guest_address_space_reset(&address_space);
    apex_android_native_load_map_destroy(&map);
}


static void test_loaded_native_image_executes_through_guest_cpu(void) {
    ApexAndroidNativeLoadMap map;
    ApexGuestAddressSpace address_space;
    ApexGuestCpuRunner runner;
    ApexGuestCpuStats stats;
    A64CpuState initial;
    const ApexAndroidLoadedNativeModule *root;
    uint64_t function_address, stop_address;

    clear_modules();
    write_module("build/native_map/libroot.so", 1);
    write_module("build/native_map/libprovider.so", 0);
    memset(&map, 0, sizeof(map));
    apex_guest_address_space_init(&address_space);

    assert(apex_android_native_load_map_create(
        "build/native_map", "libroot.so", UINT64_C(0x3000000000), &map) ==
        APEX_NATIVE_LOAD_OK);
    assert(apex_android_native_load_map_map_guest(&map, &address_space) ==
           APEX_NATIVE_LOAD_OK);
    root = &map.modules[map.root_module_index];
    function_address = root->load_bias + UINT64_C(0x100);
    stop_address = function_address + UINT64_C(0x108);

    memset(&initial, 0, sizeof(initial));
    initial.pc = function_address;
    initial.x[30] = stop_address;
    assert(apex_guest_cpu_runner_init(
        &runner, &address_space, &initial, stop_address) == APEX_GUEST_CPU_OK);

    assert(apex_guest_cpu_run(&runner, 16u, &stats) == APEX_GUEST_CPU_HALTED);
    assert(runner.state.x[0] == 42u);
    assert(runner.state.pc == stop_address);
    assert(stats.instructions_executed == 2u);
    assert(stats.blocks_executed == 1u);
    assert(stats.jit_blocks_executed == 1u);

    apex_guest_cpu_runner_destroy(&runner);
    assert(apex_android_native_load_map_unmap_guest(&map, &address_space) ==
           APEX_NATIVE_LOAD_OK);
    assert(address_space.region_count == 0u);
    apex_guest_address_space_reset(&address_space);
    apex_android_native_load_map_destroy(&map);
}

static void test_native_constructors_execute_dependency_first(void) {
    ApexAndroidNativeLoadMap map;
    ApexGuestAddressSpace address_space;
    ApexGuestCpuRunner runner;
    A64CpuState initial;
    uint8_t stack[4096];
    const uint64_t stack_base = UINT64_C(0x5000000000);
    uint32_t executed = 0u;

    clear_modules();
    write_module("build/native_map/libroot.so", 1);
    write_module("build/native_map/libprovider.so", 0);
    memset(&map, 0, sizeof(map));
    apex_guest_address_space_init(&address_space);
    assert(apex_android_native_load_map_create(
        "build/native_map", "libroot.so", UINT64_C(0x4000000000), &map) ==
        APEX_NATIVE_LOAD_OK);
    assert(apex_android_native_load_map_map_guest(&map, &address_space) ==
           APEX_NATIVE_LOAD_OK);
    assert(apex_guest_address_space_map(&address_space, stack_base,
        sizeof(stack), stack, APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE) ==
        APEX_GUEST_MEMORY_OK);

    memset(&initial, 0, sizeof(initial));
    initial.sp = stack_base + sizeof(stack);
    assert(apex_guest_cpu_runner_init(&runner, &address_space, &initial,
        APEX_ANDROID_NATIVE_CONSTRUCTOR_RETURN_PC) == APEX_GUEST_CPU_OK);
    assert(apex_android_native_load_map_run_constructors(&map, &runner,
        1u, 0u, 0u, 16u, &executed) == APEX_NATIVE_LOAD_OK);
    assert(executed == 2u);
    /* Provider writes 1 first; root writes 2 afterwards. */
    assert(runner.state.x[19] == 2u);
    assert(runner.state.pc == APEX_ANDROID_NATIVE_CONSTRUCTOR_RETURN_PC);

    apex_guest_cpu_runner_destroy(&runner);
    assert(apex_guest_address_space_unmap(&address_space, stack_base,
        sizeof(stack)) == APEX_GUEST_MEMORY_OK);
    assert(apex_android_native_load_map_unmap_guest(&map, &address_space) ==
           APEX_NATIVE_LOAD_OK);
    apex_android_native_load_map_destroy(&map);
}

static void test_virtual_platform_provider_satisfies_needed_and_relocation(void) {
    ApexAndroidNativeLoadMap map;
    ApexAndroidLinker platform_linker;
    ApexElfSymbol imported;
    const ApexAndroidLoadedNativeModule *root;
    uint64_t address = 0u;
    char missing[APEX_ELF_NAME_CAPACITY];
    const uint64_t callout_address = UINT64_C(0x7f0000000100);

    clear_modules();
    write_module("build/native_map/libroot.so", 1);
    memset(&map, 0, sizeof(map));
    apex_android_linker_reset(&platform_linker);
    assert(apex_android_linker_add_callout(&platform_linker,
        "libprovider.so", "external_fn", "LIBC", callout_address) ==
        APEX_LINKER_OK);

    assert(apex_android_native_load_map_create_with_linker(
        "build/native_map", "libroot.so", UINT64_C(0x1000000000),
        &platform_linker, &map) == APEX_NATIVE_LOAD_OK);
    assert(map.module_count == 1u);
    assert(map.linker.count == 1u);
    assert(map.linker.callout_count == 1u);

    root = &map.modules[map.root_module_index];
    assert(root->elf.loaded && root->elf.needed_count == 1u);
    assert(strcmp(root->elf.needed[0], "libprovider.so") == 0);
    assert(apex_android_linker_check_dependencies(&map.linker, &root->elf,
        missing, sizeof(missing)) == APEX_LINKER_OK);
    assert(missing[0] == '\0');

    /* The imported versioned symbol is relocated to the virtual guest export. */
    assert(get64(root->image_bytes + 0x608u) == callout_address);
    assert(get64(root->image_bytes + 0x610u) == callout_address);

    memset(&imported, 0, sizeof(imported));
    strcpy(imported.name, "external_fn");
    strcpy(imported.version_name, "LIBC");
    strcpy(imported.version_library, "libprovider.so");
    imported.binding = 1u;
    imported.type = 2u;
    assert(apex_android_linker_resolve(&map.linker, &imported, &address) == 1);
    assert(address == callout_address);

    apex_android_native_load_map_destroy(&map);
    apex_android_linker_reset(&platform_linker);
}

static void test_missing_dependency_is_not_mapped(void) {
    ApexAndroidNativeLoadMap map;
    uint8_t file_bytes[FILE_SIZE];
    FILE *file;
    make_module(file_bytes, 1);
    /* Keep DT_NEEDED(libprovider.so), but omit the provider file. */
    file = fopen("build/native_map/libroot.so", "wb");
    assert(file != NULL);
    assert(fwrite(file_bytes, 1u, sizeof(file_bytes), file) == sizeof(file_bytes));
    assert(fclose(file) == 0);
    memset(&map, 0, sizeof(map));

    assert(apex_android_native_load_map_create(
        "build/native_map", "libroot.so", UINT64_C(0x1000000000), &map) ==
        APEX_NATIVE_LOAD_ERR_DEPENDENCY);
    assert(map.module_count == 0u);
    assert(strcmp(map.first_missing_soname, "libprovider.so") == 0);
    apex_android_native_load_map_destroy(&map);
}

static void test_unresolved_symbol_fails_closed(void) {
    ApexAndroidNativeLoadMap map;
    uint8_t root_bytes[FILE_SIZE], provider_bytes[FILE_SIZE];
    FILE *file;

    make_module(root_bytes, 1);
    make_module(provider_bytes, 0);
    /* The provider file is present but its symbol 1 is undefined as well. */
    put16(provider_bytes + SYMBOL_OFFSET + 30u, 0u);

    file = fopen("build/native_map/libroot.so", "wb");
    assert(file != NULL);
    assert(fwrite(root_bytes, 1u, sizeof(root_bytes), file) == sizeof(root_bytes));
    assert(fclose(file) == 0);
    file = fopen("build/native_map/libprovider.so", "wb");
    assert(file != NULL);
    assert(fwrite(provider_bytes, 1u, sizeof(provider_bytes), file) == sizeof(provider_bytes));
    assert(fclose(file) == 0);

    memset(&map, 0, sizeof(map));
    assert(apex_android_native_load_map_create(
        "build/native_map", "libroot.so", UINT64_C(0x1000000000), &map) ==
        APEX_NATIVE_LOAD_ERR_SYMBOL);
    assert(map.module_count == 0u);
}

int main(void) {
    assert(mkdir("build", 0700) == 0 || access("build", F_OK) == 0);
    assert(mkdir("build/native_map", 0700) == 0 ||
           access("build/native_map", F_OK) == 0);

    test_cross_module_symbol_relocations();
    test_loaded_pt_load_segments_bind_to_a64_memory();
    test_loaded_native_image_executes_through_guest_cpu();
    test_native_constructors_execute_dependency_first();
    clear_modules();
    test_virtual_platform_provider_satisfies_needed_and_relocation();
    test_missing_dependency_is_not_mapped();
    clear_modules();
    write_module("build/native_map/libroot.so", 1);
    write_module("build/native_map/libprovider.so", 0);
    test_unresolved_symbol_fails_closed();

    clear_modules();
    (void)rmdir("build/native_map");
    puts("Android native multi-module ELF load map: all tests passed");
    return 0;
}
