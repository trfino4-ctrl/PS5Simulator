#ifndef APEX_ANDROID_PACKAGE_H
#define APEX_ANDROID_PACKAGE_H

#include <stdint.h>
#include "android_manifest.h"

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
    uint32_t base_apk_count;
    uint32_t config_split_apk_count;
    uint32_t feature_split_apk_count;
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
    uint8_t manifest_parsed;
    ApexManifestStatus manifest_status;
    ApexManifestInfo manifest;
} ApexPackageInfo;

/*
 * Inspect an APK or XAPK without loading the complete archive into memory.
 * Embedded XAPK APK members may use stored (method 0) or raw DEFLATE (method
 * 8) compression. Members are streamed to a temporary file for central-
 * directory inspection, with a 512 MiB uncompressed-size cap. Encrypted,
 * Zip64, multi-disk and unsupported compression entries are counted as
 * skipped; malformed or CRC-invalid entries are never inventoried. A valid
 * AndroidManifest.xml entry is also decoded into manifest metadata when its
 * uncompressed size is at most 4 MiB. Resource-table references are not
 * resolved.
 */
ApexPackageStatus apex_package_inspect_path(const char *path,
                                             ApexPackageInfo *out);
const char *apex_package_status_string(ApexPackageStatus status);

#ifdef __cplusplus
}
#endif

#endif
