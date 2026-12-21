#include "android_native_deps.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FIXTURE_SIZE 0x800u
#define DYNAMIC_OFFSET 0x180u
#define STRING_OFFSET 0x400u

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

static void put_dynamic(uint8_t *file, unsigned index,
                        uint64_t tag, uint64_t value) {
    uint8_t *entry = file + DYNAMIC_OFFSET + index * 16u;
    put64(entry, tag);
    put64(entry + 8u, value);
}

static void make_library(uint8_t file[FIXTURE_SIZE], const char *soname,
                         const char *const *needed, size_t needed_count) {
    uint8_t *program, strings[512];
    uint64_t needed_offsets[APEX_ELF_MAX_NEEDED];
    size_t cursor = 1u, soname_offset;
    unsigned dynamic_index = 0u;
    size_t i;
    assert(soname != NULL && needed_count <= APEX_ELF_MAX_NEEDED);
    memset(file, 0, FIXTURE_SIZE);
    memset(strings, 0, sizeof(strings));

    soname_offset = cursor;
    memcpy(strings + cursor, soname, strlen(soname) + 1u);
    cursor += strlen(soname) + 1u;
    for (i = 0u; i < needed_count; ++i) {
        needed_offsets[i] = cursor;
        memcpy(strings + cursor, needed[i], strlen(needed[i]) + 1u);
        cursor += strlen(needed[i]) + 1u;
    }
    assert(cursor <= sizeof(strings));

    file[0] = 0x7fu; file[1] = 'E'; file[2] = 'L'; file[3] = 'F';
    file[4] = 2u; file[5] = 1u; file[6] = 1u;
    put16(file + 16u, 3u);       /* ET_DYN */
    put16(file + 18u, 183u);     /* EM_AARCH64 */
    put32(file + 20u, 1u);
    put64(file + 32u, 64u);
    put16(file + 52u, 64u);
    put16(file + 54u, 56u);
    put16(file + 56u, 2u);

    program = file + 64u;
    put32(program, 1u);          /* PT_LOAD */
    put32(program + 4u, 7u);     /* PF_R | PF_W | PF_X */
    put64(program + 8u, 0u);
    put64(program + 16u, 0u);
    put64(program + 32u, FIXTURE_SIZE);
    put64(program + 40u, 0x1000u);
    put64(program + 48u, 0x1000u);

    program += 56u;
    put32(program, 2u);          /* PT_DYNAMIC */
    put32(program + 4u, 6u);
    put64(program + 8u, DYNAMIC_OFFSET);
    put64(program + 16u, DYNAMIC_OFFSET);
    put64(program + 32u, (uint64_t)(4u + needed_count) * 16u);
    put64(program + 40u, (uint64_t)(4u + needed_count) * 16u);
    put64(program + 48u, 8u);

    put_dynamic(file, dynamic_index++, 5u, STRING_OFFSET); /* DT_STRTAB */
    put_dynamic(file, dynamic_index++, 10u, cursor);        /* DT_STRSZ */
    put_dynamic(file, dynamic_index++, 14u, soname_offset); /* DT_SONAME */
    for (i = 0u; i < needed_count; ++i)
        put_dynamic(file, dynamic_index++, 1u, needed_offsets[i]); /* DT_NEEDED */
    put_dynamic(file, dynamic_index, 0u, 0u); /* DT_NULL */
    memcpy(file + STRING_OFFSET, strings, cursor);
}

static void write_library(const char *file_name, const char *soname,
                          const char *const *needed, size_t needed_count) {
    uint8_t file_bytes[FIXTURE_SIZE];
    FILE *file;
    make_library(file_bytes, soname, needed, needed_count);
    file = fopen(file_name, "wb");
    assert(file != NULL);
    assert(fwrite(file_bytes, 1u, sizeof(file_bytes), file) == sizeof(file_bytes));
    assert(fclose(file) == 0);
}

static void clear_directory(void) {
    (void)unlink("build/native_deps/libroot.so");
    (void)unlink("build/native_deps/libalpha.so");
    (void)unlink("build/native_deps/libbeta.so");
    (void)unlink("build/native_deps/libcommon.so");
    (void)unlink("build/native_deps/libcyclea.so");
    (void)unlink("build/native_deps/libcycleb.so");
    (void)unlink("build/native_deps/libduplicate.so");
}

static int node_for_soname(const ApexAndroidDependencyPlan *plan,
                           const char *soname) {
    uint32_t i;
    for (i = 0u; i < plan->discovered_count; ++i)
        if (strcmp(plan->nodes[i].elf.soname, soname) == 0) return (int)i;
    return -1;
}

static int order_position(const ApexAndroidDependencyPlan *plan,
                          uint8_t node_index) {
    uint32_t i;
    for (i = 0u; i < plan->load_order_count; ++i)
        if (plan->load_order[i] == node_index) return (int)i;
    return -1;
}

static void test_transitive_dag_and_shared_dependency(void) {
    static const char *root_needed[] = {"libalpha.so", "libbeta.so"};
    static const char *alpha_needed[] = {"libcommon.so"};
    static const char *beta_needed[] = {"libcommon.so"};
    ApexAndroidDependencyPlan plan;
    int root, alpha, beta, common;

    clear_directory();
    write_library("build/native_deps/libroot.so", "libroot.so",
                  root_needed, 2u);
    write_library("build/native_deps/libalpha.so", "libalpha.so",
                  alpha_needed, 1u);
    write_library("build/native_deps/libbeta.so", "libbeta.so",
                  beta_needed, 1u);
    write_library("build/native_deps/libcommon.so", "libcommon.so", NULL, 0u);

    assert(apex_android_native_build_dependency_plan(
        "build/native_deps", "libroot.so", &plan) == APEX_DEPS_OK);
    assert(plan.discovered_count == 4u);
    assert(plan.reachable_count == 4u);
    assert(plan.load_order_count == 4u);
    assert(plan.missing_dependency_count == 0u);
    assert(plan.cycle_count == 0u);

    root = node_for_soname(&plan, "libroot.so");
    alpha = node_for_soname(&plan, "libalpha.so");
    beta = node_for_soname(&plan, "libbeta.so");
    common = node_for_soname(&plan, "libcommon.so");
    assert(root >= 0 && alpha >= 0 && beta >= 0 && common >= 0);
    assert(plan.root_index == (uint8_t)root);
    assert(order_position(&plan, (uint8_t)common) <
           order_position(&plan, (uint8_t)alpha));
    assert(order_position(&plan, (uint8_t)common) <
           order_position(&plan, (uint8_t)beta));
    assert(order_position(&plan, (uint8_t)alpha) <
           order_position(&plan, (uint8_t)root));
    assert(order_position(&plan, (uint8_t)beta) <
           order_position(&plan, (uint8_t)root));
    assert(plan.nodes[root].needed_provider[0] == (uint8_t)alpha);
    assert(plan.nodes[root].needed_provider[1] == (uint8_t)beta);
    assert(plan.nodes[alpha].needed_provider[0] == (uint8_t)common);
    assert(plan.nodes[beta].needed_provider[0] == (uint8_t)common);
}

static void test_missing_android_system_library(void) {
    static const char *needed[] = {"libandroid.so", "liblog.so"};
    ApexAndroidDependencyPlan plan;
    clear_directory();
    write_library("build/native_deps/libroot.so", "libroot.so", needed, 2u);

    assert(apex_android_native_build_dependency_plan(
        "build/native_deps", "libroot.so", &plan) == APEX_DEPS_ERR_MISSING);
    assert(plan.discovered_count == 1u);
    assert(plan.reachable_count == 1u && plan.load_order_count == 1u);
    assert(plan.missing_dependency_count == 2u);
    assert(strcmp(plan.first_missing_from_soname, "libroot.so") == 0);
    assert(strcmp(plan.first_missing_soname, "libandroid.so") == 0);
    assert(plan.nodes[plan.root_index].needed_provider[0] ==
           APEX_ANDROID_DEPS_NO_PROVIDER);
}

static void test_dependency_cycle_is_recorded_not_rejected(void) {
    static const char *a_needed[] = {"libcycleb.so"};
    static const char *b_needed[] = {"libcyclea.so"};
    ApexAndroidDependencyPlan plan;
    int a, b;
    clear_directory();
    write_library("build/native_deps/libcyclea.so", "libcyclea.so",
                  a_needed, 1u);
    write_library("build/native_deps/libcycleb.so", "libcycleb.so",
                  b_needed, 1u);

    assert(apex_android_native_build_dependency_plan(
        "build/native_deps", "libcyclea.so", &plan) == APEX_DEPS_OK);
    assert(plan.discovered_count == 2u && plan.reachable_count == 2u);
    assert(plan.load_order_count == 2u && plan.cycle_count == 1u);
    a = node_for_soname(&plan, "libcyclea.so");
    b = node_for_soname(&plan, "libcycleb.so");
    assert(a >= 0 && b >= 0);
    assert(order_position(&plan, (uint8_t)b) <
           order_position(&plan, (uint8_t)a));
}

static void test_duplicate_soname_and_missing_root(void) {
    ApexAndroidDependencyPlan plan;
    clear_directory();
    write_library("build/native_deps/libalpha.so", "libsame.so", NULL, 0u);
    write_library("build/native_deps/libbeta.so", "libsame.so", NULL, 0u);
    assert(apex_android_native_build_dependency_plan(
        "build/native_deps", "libalpha.so", &plan) ==
        APEX_DEPS_ERR_DUPLICATE_SONAME);
    clear_directory();
    assert(apex_android_native_build_dependency_plan(
        "build/native_deps", "libnotfound.so", &plan) ==
        APEX_DEPS_ERR_ROOT_NOT_FOUND);
}

int main(void) {
    assert(mkdir("build", 0700) == 0 || access("build", F_OK) == 0);
    assert(mkdir("build/native_deps", 0700) == 0 ||
           access("build/native_deps", F_OK) == 0);
    test_transitive_dag_and_shared_dependency();
    test_missing_android_system_library();
    test_dependency_cycle_is_recorded_not_rejected();
    test_duplicate_soname_and_missing_root();
    clear_directory();
    (void)rmdir("build/native_deps");
    puts("Android native DT_NEEDED dependency planning: all tests passed");
    return 0;
}
