#ifndef APEX_ANDROID_PACKAGE_H
#define APEX_ANDROID_PACKAGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    APEX_PACKAGE_OK = 0,
    APEX_PACKAGE_ERR_ARGUMENT = -300,
    APEX_PACKAGE_ERR_IO = -301,
    APEX_PACKAGE_ERR_CORRUPT = -302,
    APEX_PACKAGE_ERR_UNSUPPORTED = -303,
    APEX_PACKAGE_ERR_LIMIT = -304
} ApexPackageStatus;

typedef struct {
    uint32_t container_entries;
    uint32_t nested_apk_count;
    uint32_t inspected_apk_count;
    uint32_t skipped_apk_count;
    uint32_t apk_entries;
    uint32_t manifest_count;
    uint32_t dex_file_count;
    uint32_t arm64_library_count;
    uint32_t x86_64_library_count;
    uint32_t armv7_library_count;
    uint32_t asset_file_count;
    uint32_t packed_asset_count;
    uint64_t native_library_bytes;
    uint64_t asset_bytes;
    uint8_t is_xapk;
    uint8_t zip_valid;
    uint8_t has_manifest;
    uint8_t has_dex;
} ApexPackageInfo;

/*
 * Inspect an APK or XAPK without loading the complete archive into memory.
 * XAPK members are inspected only when the embedded APK is stored (ZIP method
 * 0). Compressed or encrypted nested APKs are counted as skipped, never
 * interpreted as if they had been inspected. Zip64 and multi-disk ZIP files
 * are explicitly unsupported.
 */
ApexPackageStatus apex_package_inspect_path(const char *path,
                                             ApexPackageInfo *out);
const char *apex_package_status_string(ApexPackageStatus status);

#ifdef __cplusplus
}
#endif

#endif
