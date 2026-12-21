#ifndef APEX_ANDROID_LINKER_H
#define APEX_ANDROID_LINKER_H

#include "android_elf.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_LINKER_MAX_MODULES 32u
#define APEX_ANDROID_LINKER_MAX_CALLOUTS 128u

typedef enum {
    APEX_LINKER_OK = 0,
    APEX_LINKER_ERR_ARGUMENT = -800,
    APEX_LINKER_ERR_LIMIT = -801,
    APEX_LINKER_ERR_DUPLICATE = -802,
    APEX_LINKER_ERR_MODULE = -803,
    APEX_LINKER_ERR_DEPENDENCY = -804,
    APEX_LINKER_ERR_CALLOUT_DUPLICATE = -805,
    APEX_LINKER_ERR_CALLOUT_LIMIT = -806
} ApexAndroidLinkerStatus;

/*
 * Bounded symbol scope for already staged AArch64 ELF modules.
 * File buffers are borrowed and must outlive the registration.
 * Global/default-or-protected exports are resolved by symbol and, when
 * requested, by DT_VERNEED/DT_VERDEF version name and provider SONAME.
 * This registry does not load DT_NEEDED dependencies or execute constructors.
 */
typedef struct {
    const uint8_t *file;
    size_t file_size;
    ApexElfInfo elf;
    uint8_t active;
} ApexAndroidLinkerModule;

typedef struct {
    char provider_soname[APEX_ELF_NAME_CAPACITY];
    char symbol_name[APEX_ELF_SYMBOL_NAME_CAPACITY];
    char version_name[APEX_ELF_VERSION_NAME_CAPACITY];
    uint64_t guest_address;
    uint8_t active;
} ApexAndroidLinkerCallout;

typedef struct {
    uint32_t count;
    ApexAndroidLinkerModule modules[APEX_ANDROID_LINKER_MAX_MODULES];
    uint32_t callout_count;
    ApexAndroidLinkerCallout callouts[APEX_ANDROID_LINKER_MAX_CALLOUTS];
} ApexAndroidLinker;

void apex_android_linker_reset(ApexAndroidLinker *linker);
ApexAndroidLinkerStatus apex_android_linker_add_loaded(
    ApexAndroidLinker *linker, const uint8_t *file, size_t file_size,
    const ApexElfInfo *loaded_info);
ApexAndroidLinkerStatus apex_android_linker_add_callout(
    ApexAndroidLinker *linker, const char *provider_soname,
    const char *symbol_name, const char *version_name,
    uint64_t guest_address);
int apex_android_linker_has_provider(const ApexAndroidLinker *linker,
    const char *provider_soname);
int apex_android_linker_resolve(void *context, const ApexElfSymbol *imported,
    uint64_t *out_guest_address);
ApexAndroidLinkerStatus apex_android_linker_check_dependencies(
    const ApexAndroidLinker *linker, const ApexElfInfo *module,
    char *missing_soname, size_t missing_capacity);
const char *apex_android_linker_status_string(ApexAndroidLinkerStatus status);

#ifdef __cplusplus
}
#endif

#endif
