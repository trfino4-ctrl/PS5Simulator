#ifndef APEX_ANDROID_DEX_H
#define APEX_ANDROID_DEX_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define APEX_ANDROID_DEX_HEADER_SIZE 112u
#define APEX_ANDROID_DEX_MAX_FILES 128u
#define APEX_ANDROID_DEX_MAX_TOTAL_BYTES (512u * 1024u * 1024u)
typedef enum {
    APEX_ANDROID_DEX_OK = 0,
    APEX_ANDROID_DEX_ERR_ARGUMENT = -1700,
    APEX_ANDROID_DEX_ERR_ARCHIVE = -1701,
    APEX_ANDROID_DEX_ERR_TRUNCATED = -1702,
    APEX_ANDROID_DEX_ERR_MAGIC = -1703,
    APEX_ANDROID_DEX_ERR_VERSION = -1704,
    APEX_ANDROID_DEX_ERR_UNSUPPORTED_VERSION = -1705,
    APEX_ANDROID_DEX_ERR_HEADER = -1706,
    APEX_ANDROID_DEX_ERR_ENDIAN = -1707,
    APEX_ANDROID_DEX_ERR_SIZE = -1708,
    APEX_ANDROID_DEX_ERR_RANGE = -1709,
    APEX_ANDROID_DEX_ERR_CHECKSUM = -1710,
    APEX_ANDROID_DEX_ERR_LIMIT = -1711,
    APEX_ANDROID_DEX_ERR_MAP = -1712
} ApexAndroidDexStatus;
typedef struct {
    uint32_t version, file_size, header_size, map_offset;
    uint32_t string_ids_count, type_ids_count, proto_ids_count;
    uint32_t field_ids_count, method_ids_count, class_defs_count;
    uint32_t data_size, data_offset;
} ApexAndroidDexInfo;
typedef struct {
    uint32_t dex_file_count, validated_file_count, first_version;
    uint64_t total_uncompressed_bytes;
    ApexAndroidDexStatus status;
} ApexAndroidDexArchiveInfo;
ApexAndroidDexStatus apex_android_dex_inspect_header(
    const uint8_t *header, size_t header_size, uint64_t archive_file_size,
    ApexAndroidDexInfo *out_info);
ApexAndroidDexStatus apex_android_dex_inspect_apk(
    const char *apk_path, ApexAndroidDexArchiveInfo *out_info);
const char *apex_android_dex_status_string(ApexAndroidDexStatus status);
#ifdef __cplusplus
}
#endif
#endif
