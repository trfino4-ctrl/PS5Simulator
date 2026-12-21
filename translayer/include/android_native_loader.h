#ifndef APEX_ANDROID_NATIVE_LOADER_H
#define APEX_ANDROID_NATIVE_LOADER_H

#include "android_linker.h"
#include "android_native_deps.h"
#include "guest_memory.h"
#include "guest_cpu.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_NATIVE_LOADER_MAX_IMAGE_BYTES APEX_ANDROID_NATIVE_MAX_LIBRARY_SIZE
#define APEX_ANDROID_NATIVE_LOADER_MAX_TOTAL_IMAGE_BYTES APEX_ANDROID_NATIVE_MAX_TOTAL_SIZE
#define APEX_ANDROID_NATIVE_CONSTRUCTOR_RETURN_PC UINT64_MAX
#define APEX_ANDROID_NATIVE_MAX_CONSTRUCTORS 16384u

typedef enum {
    APEX_NATIVE_LOAD_OK = 0,
    APEX_NATIVE_LOAD_ERR_ARGUMENT = -1300,
    APEX_NATIVE_LOAD_ERR_DEPENDENCY = -1301,
    APEX_NATIVE_LOAD_ERR_IO = -1302,
    APEX_NATIVE_LOAD_ERR_ELF = -1303,
    APEX_NATIVE_LOAD_ERR_SYMBOL = -1304,
    APEX_NATIVE_LOAD_ERR_LIMIT = -1305,
    APEX_NATIVE_LOAD_ERR_MEMORY = -1306,
    APEX_NATIVE_LOAD_ERR_LINKER = -1307,
    APEX_NATIVE_LOAD_ERR_CONSTRUCTOR = -1308,
    APEX_NATIVE_LOAD_ERR_CONSTRUCTOR_BUDGET = -1309
} ApexAndroidNativeLoadStatus;

typedef struct {
    char file_name[APEX_ANDROID_NATIVE_NAME_CAPACITY];
    char soname[APEX_ELF_NAME_CAPACITY];
    const uint8_t *file_bytes;
    size_t file_size;
    uint8_t *image_bytes;
    size_t image_size;
    uint64_t load_bias;
    uint64_t guest_start;
    uint64_t guest_end;
    ApexElfInfo elf;
} ApexAndroidLoadedNativeModule;

/*
 * Owns staged ELF file buffers and relocated guest-image buffers. All modules
 * are registered in one linker scope before symbol relocations are applied,
 * so intra-APK symbol references can resolve across the complete DT_NEEDED map.
 * guest_start/end are guest virtual addresses only: this API does not mmap
 * executable memory, run constructors, create ABI trampolines or execute code.
 * The linker-aware create variant borrows external module buffers from the
 * platform linker; the source platform linker must outlive the resulting map.
 */
typedef struct {
    uint32_t module_count;
    uint32_t root_module_index;
    uint32_t dependency_cycle_count;
    uint64_t guest_base;
    uint64_t guest_end;
    uint64_t total_image_bytes;
    char first_missing_from_soname[APEX_ELF_NAME_CAPACITY];
    char first_missing_soname[APEX_ELF_NAME_CAPACITY];
    ApexAndroidLinker linker;
    ApexAndroidLoadedNativeModule modules[APEX_ANDROID_DEPS_MAX_MODULES];
} ApexAndroidNativeLoadMap;

/*
 * Build a complete local native-library map for one root .so in a staged
 * directory. The linker-aware variant also accepts already registered platform
 * SONAME providers and virtual callout exports; the original function keeps
 * strict local-only dependency validation. guest_base is a synthetic
 * guest virtual address, not a host pointer.
 *
 * The output map must be zero-initialized before first use. Call destroy on a
 * successful map before reusing or releasing it.
 */
ApexAndroidNativeLoadStatus apex_android_native_load_map_create(
    const char *staging_directory, const char *root_file_name,
    uint64_t guest_base, ApexAndroidNativeLoadMap *out_map);
ApexAndroidNativeLoadStatus apex_android_native_load_map_create_with_linker(
    const char *staging_directory, const char *root_file_name,
    uint64_t guest_base, const ApexAndroidLinker *platform_linker,
    ApexAndroidNativeLoadMap *out_map);
void apex_android_native_load_map_destroy(ApexAndroidNativeLoadMap *map);
/* Run DT_INIT and DT_INIT_ARRAY in dependency-first module order. The caller
 * maps the load map into runner->space, provides a writable aligned guest
 * stack, and initializes runner with the constructor return sentinel below.
 * Register required Bionic/JNI callouts first; unsupported calls fail closed. */
ApexAndroidNativeLoadStatus apex_android_native_load_map_run_constructors(
    const ApexAndroidNativeLoadMap *map, ApexGuestCpuRunner *runner,
    uint64_t argc, uint64_t argv, uint64_t envp,
    uint64_t instruction_budget_per_constructor, uint32_t *out_executed);
/* Map each PT_LOAD segment with ELF-derived R/W/X permissions. Mapping is
 * transactional: on failure, every segment added by this call is removed. */
ApexAndroidNativeLoadStatus apex_android_native_load_map_map_guest(
    const ApexAndroidNativeLoadMap *map, ApexGuestAddressSpace *space);
ApexAndroidNativeLoadStatus apex_android_native_load_map_unmap_guest(
    const ApexAndroidNativeLoadMap *map, ApexGuestAddressSpace *space);
const ApexAndroidLoadedNativeModule *apex_android_native_load_map_find(
    const ApexAndroidNativeLoadMap *map, const char *soname);
const char *apex_android_native_load_status_string(
    ApexAndroidNativeLoadStatus status);

#ifdef __cplusplus
}
#endif

#endif
