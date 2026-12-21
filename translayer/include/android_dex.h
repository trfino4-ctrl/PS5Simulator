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
    APEX_ANDROID_DEX_ERR_MAP = -1712,
    APEX_ANDROID_DEX_ERR_METHOD_INDEX = -1713,
    APEX_ANDROID_DEX_ERR_CLASS_DATA = -1714,
    APEX_ANDROID_DEX_ERR_METHOD_NOT_FOUND = -1715,
    APEX_ANDROID_DEX_ERR_NO_CODE = -1716,
    APEX_ANDROID_DEX_ERR_METHOD_AMBIGUOUS = -1717,
    APEX_ANDROID_DEX_ERR_CLASS_NOT_FOUND = -1718,
    APEX_ANDROID_DEX_ERR_STRING_DATA = -1719
} ApexAndroidDexStatus;
typedef struct {
    uint32_t version, file_size, header_size, map_offset;
    uint32_t string_ids_count, type_ids_count, proto_ids_count;
    uint32_t field_ids_count, method_ids_count, class_defs_count;
    uint32_t data_size, data_offset;
} ApexAndroidDexInfo;
typedef struct {
    uint8_t *data;
    size_t size;
    ApexAndroidDexInfo info;
} ApexAndroidDexImage;

typedef struct {
    uint32_t method_idx;
    uint32_t class_idx;
    uint32_t proto_idx;
    uint32_t name_idx;
    uint32_t access_flags;
    uint32_t code_offset;
    uint8_t is_direct; /* 1: direct method; 0: virtual method */
} ApexAndroidDexMethodInfo;
typedef struct {
    uint32_t dex_file_count, validated_file_count, first_version;
    uint64_t total_uncompressed_bytes;
    ApexAndroidDexStatus status;
} ApexAndroidDexArchiveInfo;
ApexAndroidDexStatus apex_android_dex_inspect_header(
    const uint8_t *header, size_t header_size, uint64_t archive_file_size,
    ApexAndroidDexInfo *out_info);
/* Resolve a DEX class descriptor (for example Lcom/example/Game;) to type_idx. */
ApexAndroidDexStatus apex_android_dex_find_class_by_descriptor(
    const uint8_t *dex_data, size_t dex_size, const char *descriptor,
    uint32_t *out_class_idx);

/* Resolve a unique method name in a class. Use UINT32_MAX for any prototype;
 * overloaded names then return APEX_ANDROID_DEX_ERR_METHOD_AMBIGUOUS. */
ApexAndroidDexStatus apex_android_dex_find_method_by_name(
    const uint8_t *dex_data, size_t dex_size, uint32_t class_idx,
    const char *method_name, uint32_t prototype_idx,
    ApexAndroidDexMethodInfo *out_info);

/* Resolve a method_id through its owning class_data_item to code_off. */
ApexAndroidDexStatus apex_android_dex_find_method_by_index(
    const uint8_t *dex_data, size_t dex_size, uint32_t method_idx,
    ApexAndroidDexMethodInfo *out_info);

/* Validate a complete in-memory DEX including Adler-32 and map_list. */
ApexAndroidDexStatus apex_android_dex_inspect_buffer(
    const uint8_t *dex_data, size_t dex_size,
    ApexAndroidDexInfo *out_info);

/* Load and validate one classes*.dex entry from an APK. max_bytes is mandatory. */
ApexAndroidDexStatus apex_android_dex_image_open_apk_entry(
    const char *apk_path, const char *entry_name, uint64_t max_bytes,
    ApexAndroidDexImage *out_image);
void apex_android_dex_image_close(ApexAndroidDexImage *image);

/* Search classes*.dex in archive order for a class descriptor. On success,
 * the returned image owns the matching DEX bytes and out_entry_name identifies
 * the APK entry that contains the class. */
ApexAndroidDexStatus apex_android_dex_image_open_class_apk(
    const char *apk_path, const char *class_descriptor, uint64_t max_bytes,
    ApexAndroidDexImage *out_image, char *out_entry_name,
    size_t entry_name_capacity);

ApexAndroidDexStatus apex_android_dex_image_find_method(
    const ApexAndroidDexImage *image, const char *class_descriptor,
    const char *method_name, uint32_t prototype_idx,
    ApexAndroidDexMethodInfo *out_info);

ApexAndroidDexStatus apex_android_dex_inspect_apk(
    const char *apk_path, ApexAndroidDexArchiveInfo *out_info);
const char *apex_android_dex_status_string(ApexAndroidDexStatus status);
#ifdef __cplusplus
}
#endif
#endif
