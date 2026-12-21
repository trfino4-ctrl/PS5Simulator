#ifndef APEX_ANDROID_NATIVE_LIBS_H
#define APEX_ANDROID_NATIVE_LIBS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_NATIVE_MAX_LIBRARIES 32u
#define APEX_ANDROID_NATIVE_NAME_CAPACITY 256u
#define APEX_ANDROID_NATIVE_PATH_CAPACITY 768u
#define APEX_ANDROID_NATIVE_MAX_LIBRARY_SIZE (128u * 1024u * 1024u)
#define APEX_ANDROID_NATIVE_MAX_TOTAL_SIZE (512u * 1024u * 1024u)

typedef enum {
    APEX_NATIVE_OK = 0,
    APEX_NATIVE_ERR_ARGUMENT = -1100,
    APEX_NATIVE_ERR_IO = -1101,
    APEX_NATIVE_ERR_ZIP = -1102,
    APEX_NATIVE_ERR_PATH = -1103,
    APEX_NATIVE_ERR_LIMIT = -1104,
    APEX_NATIVE_ERR_EXISTS = -1105
} ApexAndroidNativeStatus;

typedef struct {
    char file_name[APEX_ANDROID_NATIVE_NAME_CAPACITY];
    char file_path[APEX_ANDROID_NATIVE_PATH_CAPACITY];
    uint64_t file_size;
} ApexAndroidNativeLibrary;

typedef struct {
    uint32_t archive_entry_count;
    uint32_t native_candidate_count;
    uint32_t arm64_candidate_count;
    uint32_t other_abi_skipped_count;
    uint32_t invalid_elf_skipped_count;
    uint32_t extracted_count;
    uint64_t extracted_bytes;
    ApexAndroidNativeLibrary libraries[APEX_ANDROID_NATIVE_MAX_LIBRARIES];
} ApexAndroidNativeLibrarySet;

/*
 * Extract the top-level APK's lib/arm64-v8a/*.so entries into a caller-owned
 * staging directory. ZIP data is streamed and CRC-checked. Only flat,
 * basename-safe ARM64 ELF64 little-endian ET_DYN/ET_EXEC libraries are kept.
 * Other ABIs are counted but not extracted. Existing output files are never
 * overwritten. This is a staging/preflight API, not a dynamic linker: it does
 * not map segments, resolve DT_NEEDED, run constructors or execute guest code.
 */
ApexAndroidNativeStatus apex_android_native_extract_apk(
    const char *apk_path, const char *destination_dir,
    ApexAndroidNativeLibrarySet *out_set);
const char *apex_android_native_status_string(ApexAndroidNativeStatus status);

#ifdef __cplusplus
}
#endif

#endif
