#ifndef APEX_ANDROID_NATIVE_DEPS_H
#define APEX_ANDROID_NATIVE_DEPS_H

#include "android_elf.h"
#include "android_linker.h"
#include "android_native_libs.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_DEPS_MAX_MODULES APEX_ANDROID_NATIVE_MAX_LIBRARIES
#define APEX_ANDROID_DEPS_NO_PROVIDER UINT8_MAX
#define APEX_ANDROID_DEPS_EXTERNAL_PROVIDER (UINT8_MAX - 1u)

typedef enum {
    APEX_DEPS_OK = 0,
    APEX_DEPS_ERR_ARGUMENT = -1200,
    APEX_DEPS_ERR_IO = -1201,
    APEX_DEPS_ERR_ELF = -1202,
    APEX_DEPS_ERR_LIMIT = -1203,
    APEX_DEPS_ERR_DUPLICATE_SONAME = -1204,
    APEX_DEPS_ERR_ROOT_NOT_FOUND = -1205,
    APEX_DEPS_ERR_MISSING = -1206
} ApexAndroidDependencyStatus;

typedef struct {
    char file_name[APEX_ANDROID_NATIVE_NAME_CAPACITY];
    ApexElfInfo elf;
    uint8_t needed_provider[APEX_ELF_MAX_NEEDED];
} ApexAndroidDependencyNode;

/*
 * A bounded dependency plan for the libraries already extracted from one APK.
 * load_order is dependency-first for acyclic edges. All modules must still be
 * mapped before any symbol relocations are applied, because ELF dependency
 * cycles are legal and must be resolved against the complete link map.
 */
typedef struct {
    uint32_t discovered_count;
    uint32_t reachable_count;
    uint32_t load_order_count;
    uint32_t missing_dependency_count;
    uint32_t cycle_count;
    uint8_t root_index;
    char first_missing_from_soname[APEX_ELF_NAME_CAPACITY];
    char first_missing_soname[APEX_ELF_NAME_CAPACITY];
    ApexAndroidDependencyNode nodes[APEX_ANDROID_DEPS_MAX_MODULES];
    uint8_t load_order[APEX_ANDROID_DEPS_MAX_MODULES];
} ApexAndroidDependencyPlan;

/*
 * Scan one flat staging directory for bounded ARM64 ELF shared objects,
 * identify modules by DT_SONAME, and build the transitive DT_NEEDED closure
 * for root_file_name. Files are inspected, never mapped or executed.
 * Missing dependencies are reported explicitly (typically Android system
 * libraries that still need a platform-provider implementation). Dependency
 * cycles are recorded but are not rejected.
 */
ApexAndroidDependencyStatus apex_android_native_build_dependency_plan(
    const char *staging_directory, const char *root_file_name,
    ApexAndroidDependencyPlan *out_plan);
ApexAndroidDependencyStatus apex_android_native_build_dependency_plan_with_linker(
    const char *staging_directory, const char *root_file_name,
    const ApexAndroidLinker *platform_linker,
    ApexAndroidDependencyPlan *out_plan);
const char *apex_android_dependency_status_string(
    ApexAndroidDependencyStatus status);

#ifdef __cplusplus
}
#endif

#endif
