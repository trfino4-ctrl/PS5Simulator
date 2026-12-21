#include "android_manifest.h"

#include <string.h>

#define AXML_RES_XML_TYPE UINT16_C(0x0003)
#define AXML_STRING_POOL_TYPE UINT16_C(0x0001)
#define AXML_RESOURCE_MAP_TYPE UINT16_C(0x0180)
#define AXML_START_NAMESPACE_TYPE UINT16_C(0x0100)
#define AXML_END_NAMESPACE_TYPE UINT16_C(0x0101)
#define AXML_START_ELEMENT_TYPE UINT16_C(0x0102)
#define AXML_END_ELEMENT_TYPE UINT16_C(0x0103)
#define AXML_CDATA_TYPE UINT16_C(0x0104)
#define AXML_NO_INDEX UINT32_C(0xffffffff)
#define AXML_UTF8_FLAG UINT32_C(0x00000100)
#define AXML_MAX_ATTRIBUTES 256u
#define AXML_MAX_DEPTH 64u
#define AXML_NODE_HEADER_SIZE 16u
#define AXML_ATTRIBUTE_SIZE 20u
#define AXML_ATTR_EXT_SIZE 20u
#define AXML_TYPE_STRING UINT8_C(0x03)
#define AXML_TYPE_INT_DEC UINT8_C(0x10)
#define AXML_TYPE_INT_HEX UINT8_C(0x11)
#define AXML_TYPE_INT_BOOLEAN UINT8_C(0x12)

typedef struct {
    const uint8_t *data;
    size_t size;
    uint16_t header_size;
    uint32_t string_count;
    uint32_t flags;
    uint32_t strings_start;
} AxmlStringPool;

typedef struct {
    uint16_t type;
    uint16_t header_size;
    uint32_t size;
} AxmlChunk;

static uint16_t read_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int range_valid(size_t total, size_t offset, size_t length) {
    return offset <= total && length <= total - offset;
}

static int read_chunk(const uint8_t *data, size_t size, size_t offset,
                      AxmlChunk *out) {
    if (data == NULL || out == NULL ||
        !range_valid(size, offset, 8u)) return 0;
    out->type = read_u16(data + offset);
    out->header_size = read_u16(data + offset + 2u);
    out->size = read_u32(data + offset + 4u);
    if (out->header_size < 8u || out->size < out->header_size ||
        !range_valid(size, offset, out->size)) return 0;
    return 1;
}

static int decode_length8(const uint8_t *data, size_t size, size_t *cursor,
                          uint32_t *out_length) {
    uint8_t first;
    if (data == NULL || cursor == NULL || out_length == NULL ||
        !range_valid(size, *cursor, 1u)) return 0;
    first = data[(*cursor)++];
    if ((first & 0x80u) == 0u) {
        *out_length = first;
        return 1;
    }
    if (!range_valid(size, *cursor, 1u)) return 0;
    *out_length = ((uint32_t)(first & 0x7fu) << 8) | data[(*cursor)++];
    return 1;
}

static int decode_length16(const uint8_t *data, size_t size, size_t *cursor,
                           uint32_t *out_length) {
    uint16_t first;
    if (data == NULL || cursor == NULL || out_length == NULL ||
        !range_valid(size, *cursor, 2u)) return 0;
    first = read_u16(data + *cursor);
    *cursor += 2u;
    if ((first & 0x8000u) == 0u) {
        *out_length = first;
        return 1;
    }
    if (!range_valid(size, *cursor, 2u)) return 0;
    *out_length = ((uint32_t)(first & 0x7fffu) << 16) |
                  read_u16(data + *cursor);
    *cursor += 2u;
    return 1;
}

static int append_utf8(char *out, size_t capacity, size_t *used,
                       uint32_t codepoint) {
    uint8_t bytes[4];
    size_t count;

    if (codepoint <= 0x7fu) {
        bytes[0] = (uint8_t)codepoint;
        count = 1u;
    } else if (codepoint <= 0x7ffu) {
        bytes[0] = (uint8_t)(0xc0u | (codepoint >> 6));
        bytes[1] = (uint8_t)(0x80u | (codepoint & 0x3fu));
        count = 2u;
    } else if (codepoint <= 0xffffu &&
               !(codepoint >= 0xd800u && codepoint <= 0xdfffu)) {
        bytes[0] = (uint8_t)(0xe0u | (codepoint >> 12));
        bytes[1] = (uint8_t)(0x80u | ((codepoint >> 6) & 0x3fu));
        bytes[2] = (uint8_t)(0x80u | (codepoint & 0x3fu));
        count = 3u;
    } else if (codepoint <= 0x10ffffu) {
        bytes[0] = (uint8_t)(0xf0u | (codepoint >> 18));
        bytes[1] = (uint8_t)(0x80u | ((codepoint >> 12) & 0x3fu));
        bytes[2] = (uint8_t)(0x80u | ((codepoint >> 6) & 0x3fu));
        bytes[3] = (uint8_t)(0x80u | (codepoint & 0x3fu));
        count = 4u;
    } else {
        return 0;
    }

    if (*used > capacity || count >= capacity - *used) return 0;
    memcpy(out + *used, bytes, count);
    *used += count;
    return 1;
}

static int pool_init(const uint8_t *data, size_t size, size_t offset,
                     const AxmlChunk *chunk, AxmlStringPool *out) {
    uint32_t string_count, style_count, strings_start, styles_start;
    uint64_t index_bytes;

    if (data == NULL || chunk == NULL || out == NULL ||
        chunk->type != AXML_STRING_POOL_TYPE ||
        chunk->header_size < 28u || chunk->size < 28u ||
        !range_valid(size, offset, chunk->size)) return 0;

    string_count = read_u32(data + offset + 8u);
    style_count = read_u32(data + offset + 12u);
    out->flags = read_u32(data + offset + 16u);
    strings_start = read_u32(data + offset + 20u);
    styles_start = read_u32(data + offset + 24u);

    if (string_count > 65536u || style_count > 65536u) return 0;
    index_bytes = (uint64_t)string_count * 4u +
                  (uint64_t)style_count * 4u;
    if (index_bytes > UINT32_MAX ||
        (uint64_t)chunk->header_size + index_bytes > chunk->size)
        return 0;
    if (strings_start < (uint64_t)chunk->header_size + index_bytes ||
        strings_start >= chunk->size) return 0;
    if (styles_start != 0u && styles_start > chunk->size) return 0;

    out->data = data + offset;
    out->size = chunk->size;
    out->header_size = chunk->header_size;
    out->string_count = string_count;
    out->strings_start = strings_start;
    return 1;
}

static ApexManifestStatus pool_string(const AxmlStringPool *pool,
                                      uint32_t index, char *out,
                                      size_t capacity) {
    uint32_t relative_offset;
    size_t cursor;
    size_t used = 0;
    size_t offsets_start;
    size_t data_start;
    uint32_t string_length;
    uint32_t byte_length;

    if (pool == NULL || out == NULL || capacity == 0u)
        return APEX_MANIFEST_ERR_ARGUMENT;
    out[0] = '\0';
    if (index == AXML_NO_INDEX || index >= pool->string_count)
        return APEX_MANIFEST_ERR_STRING;

    offsets_start = pool->header_size + (size_t)index * 4u;
    if (!range_valid(pool->size, offsets_start, 4u))
        return APEX_MANIFEST_ERR_RANGE;
    relative_offset = read_u32(pool->data + offsets_start);
    data_start = pool->strings_start;
    if (!range_valid(pool->size, data_start, relative_offset))
        return APEX_MANIFEST_ERR_RANGE;
    cursor = data_start + relative_offset;

    if ((pool->flags & AXML_UTF8_FLAG) != 0u) {
        if (!decode_length8(pool->data, pool->size, &cursor, &string_length) ||
            !decode_length8(pool->data, pool->size, &cursor, &byte_length))
            return APEX_MANIFEST_ERR_STRING;
        (void)string_length;
        if (!range_valid(pool->size, cursor, (size_t)byte_length + 1u) ||
            pool->data[cursor + byte_length] != 0u)
            return APEX_MANIFEST_ERR_STRING;
        if ((size_t)byte_length >= capacity)
            return APEX_MANIFEST_ERR_LIMIT;
        memcpy(out, pool->data + cursor, byte_length);
        out[byte_length] = '\0';
        return APEX_MANIFEST_OK;
    }

    if (!decode_length16(pool->data, pool->size, &cursor, &string_length))
        return APEX_MANIFEST_ERR_STRING;
    if (string_length > 65536u) return APEX_MANIFEST_ERR_LIMIT;
    {
        uint32_t i;
        for (i = 0; i < string_length; ++i) {
            uint32_t codepoint;
            uint16_t first;
            if (!range_valid(pool->size, cursor, 2u))
                return APEX_MANIFEST_ERR_STRING;
            first = read_u16(pool->data + cursor);
            cursor += 2u;
            if (first == 0u) return APEX_MANIFEST_ERR_STRING;

            if (first >= 0xd800u && first <= 0xdbffu) {
                uint16_t second;
                if (i + 1u >= string_length ||
                    !range_valid(pool->size, cursor, 2u))
                    return APEX_MANIFEST_ERR_STRING;
                second = read_u16(pool->data + cursor);
                cursor += 2u;
                if (second < 0xdc00u || second > 0xdfffu)
                    return APEX_MANIFEST_ERR_STRING;
                ++i;
                codepoint = UINT32_C(0x10000) +
                    (((uint32_t)first - 0xd800u) << 10) +
                    ((uint32_t)second - 0xdc00u);
            } else if (first >= 0xdc00u && first <= 0xdfffu) {
                return APEX_MANIFEST_ERR_STRING;
            } else {
                codepoint = first;
            }
            if (!append_utf8(out, capacity, &used, codepoint))
                return APEX_MANIFEST_ERR_LIMIT;
        }
        if (!range_valid(pool->size, cursor, 2u) ||
            read_u16(pool->data + cursor) != 0u)
            return APEX_MANIFEST_ERR_STRING;
    }
    out[used] = '\0';
    return APEX_MANIFEST_OK;
}

static int parse_decimal(const char *text, uint32_t *out_value) {
    uint64_t value = 0;
    size_t i = 0;

    if (text == NULL || out_value == NULL || text[0] == '\0') return 0;
    while (text[i] != '\0') {
        unsigned digit;
        if (text[i] < '0' || text[i] > '9') return 0;
        digit = (unsigned)(text[i] - '0');
        value = value * 10u + digit;
        if (value > UINT32_MAX) return 0;
        ++i;
    }
    *out_value = (uint32_t)value;
    return 1;
}

static ApexManifestStatus attribute_value(const AxmlStringPool *pool,
    const uint8_t *attribute, char *text, size_t text_capacity,
    uint32_t *integer_value, int *is_integer) {
    uint32_t raw_index = read_u32(attribute + 8u);
    uint16_t value_size = read_u16(attribute + 12u);
    uint8_t value_type = attribute[15u];
    uint32_t value_data = read_u32(attribute + 16u);

    if (integer_value != NULL) *integer_value = 0u;
    if (is_integer != NULL) *is_integer = 0;
    if (text != NULL && text_capacity > 0u) text[0] = '\0';

    if (value_size != 8u) return APEX_MANIFEST_ERR_FORMAT;
    if (raw_index != AXML_NO_INDEX) {
        if (text == NULL) return APEX_MANIFEST_ERR_ARGUMENT;
        return pool_string(pool, raw_index, text, text_capacity);
    }
    if (value_type == AXML_TYPE_STRING) {
        if (text == NULL) return APEX_MANIFEST_ERR_ARGUMENT;
        return pool_string(pool, value_data, text, text_capacity);
    }
    if (value_type == AXML_TYPE_INT_DEC || value_type == AXML_TYPE_INT_HEX ||
        value_type == AXML_TYPE_INT_BOOLEAN) {
        if (integer_value == NULL || is_integer == NULL)
            return APEX_MANIFEST_ERR_ARGUMENT;
        *integer_value = value_data;
        *is_integer = 1;
        return APEX_MANIFEST_OK;
    }
    return APEX_MANIFEST_ERR_STRING;
}

static ApexManifestStatus read_numeric_attribute(const AxmlStringPool *pool,
    const uint8_t *attribute, uint32_t *out_value) {
    char text[64];
    uint32_t integer_value = 0;
    int is_integer = 0;
    ApexManifestStatus status;

    status = attribute_value(pool, attribute, text, sizeof(text),
                             &integer_value, &is_integer);
    if (status != APEX_MANIFEST_OK) return status;
    if (is_integer) {
        *out_value = integer_value;
        return APEX_MANIFEST_OK;
    }
    if (!parse_decimal(text, out_value)) return APEX_MANIFEST_ERR_STRING;
    return APEX_MANIFEST_OK;
}

static ApexManifestStatus read_boolean_attribute(
    const AxmlStringPool *pool, const uint8_t *attribute, uint8_t *out_value) {
    uint32_t raw_index, value_data;
    uint16_t value_size;
    uint8_t value_type;
    char text[32];

    if (pool == NULL || attribute == NULL || out_value == NULL)
        return APEX_MANIFEST_ERR_ARGUMENT;
    *out_value = 0u;
    raw_index = read_u32(attribute + 8u);
    value_size = read_u16(attribute + 12u);
    value_type = attribute[15u];
    value_data = read_u32(attribute + 16u);
    if (value_size != 8u) return APEX_MANIFEST_ERR_FORMAT;

    if (raw_index != AXML_NO_INDEX || value_type == AXML_TYPE_STRING) {
        ApexManifestStatus status;
        if (raw_index != AXML_NO_INDEX)
            status = pool_string(pool, raw_index, text, sizeof(text));
        else
            status = pool_string(pool, value_data, text, sizeof(text));
        if (status != APEX_MANIFEST_OK) return status;
        if (strcmp(text, "true") == 0 || strcmp(text, "1") == 0) {
            *out_value = 1u;
            return APEX_MANIFEST_OK;
        }
        if (strcmp(text, "false") == 0 || strcmp(text, "0") == 0) {
            *out_value = 0u;
            return APEX_MANIFEST_OK;
        }
        return APEX_MANIFEST_ERR_STRING;
    }

    if (value_type == AXML_TYPE_INT_BOOLEAN) {
        if (value_data == 0u) *out_value = 0u;
        else if (value_data == UINT32_MAX || value_data == 1u)
            *out_value = 1u;
        else
            return APEX_MANIFEST_ERR_FORMAT;
        return APEX_MANIFEST_OK;
    }
    if (value_type == AXML_TYPE_INT_DEC || value_type == AXML_TYPE_INT_HEX) {
        if (value_data > 1u) return APEX_MANIFEST_ERR_FORMAT;
        *out_value = (uint8_t)value_data;
        return APEX_MANIFEST_OK;
    }
    return APEX_MANIFEST_ERR_STRING;
}

static ApexManifestStatus read_text_attribute(const AxmlStringPool *pool,
    const uint8_t *attribute, char *out, size_t capacity) {
    uint32_t ignored_integer;
    int ignored_is_integer;
    return attribute_value(pool, attribute, out, capacity,
                           &ignored_integer, &ignored_is_integer);
}

static ApexManifestStatus parse_attributes(const AxmlStringPool *pool,
    const uint8_t *chunk, const AxmlChunk *meta, char *element_name,
    size_t element_name_capacity, ApexManifestInfo *info) {
    const uint8_t *extension;
    uint16_t attribute_start, attribute_size, attribute_count;
    size_t attributes_offset;
    size_t i;
    uint32_t element_name_index;
    int uses_split_name_found = 0;

    if (meta->header_size < AXML_NODE_HEADER_SIZE ||
        meta->size < (uint32_t)meta->header_size + AXML_ATTR_EXT_SIZE)
        return APEX_MANIFEST_ERR_FORMAT;

    extension = chunk + meta->header_size;
    element_name_index = read_u32(extension + 4u);
    {
        ApexManifestStatus status = pool_string(pool, element_name_index,
                                                element_name,
                                                element_name_capacity);
        if (status != APEX_MANIFEST_OK) return status;
    }

    attribute_start = read_u16(extension + 8u);
    attribute_size = read_u16(extension + 10u);
    attribute_count = read_u16(extension + 12u);

    if (attribute_count > AXML_MAX_ATTRIBUTES)
        return APEX_MANIFEST_ERR_LIMIT;
    if (attribute_size < AXML_ATTRIBUTE_SIZE ||
        attribute_start < AXML_ATTR_EXT_SIZE)
        return APEX_MANIFEST_ERR_FORMAT;

    attributes_offset = (size_t)meta->header_size + attribute_start;
    if (!range_valid(meta->size, attributes_offset,
                     (size_t)attribute_count * attribute_size))
        return APEX_MANIFEST_ERR_RANGE;

    if (strcmp(element_name, "manifest") == 0) {
        if (info->package_name[0] != '\0')
            return APEX_MANIFEST_ERR_DUPLICATE;
    } else if (strcmp(element_name, "uses-sdk") == 0) {
        if (info->has_min_sdk || info->has_target_sdk)
            return APEX_MANIFEST_ERR_DUPLICATE;
    } else if (strcmp(element_name, "application") == 0) {
        if (info->has_application) return APEX_MANIFEST_ERR_DUPLICATE;
        info->has_application = 1u;
    } else if (strcmp(element_name, "activity") == 0 ||
               strcmp(element_name, "activity-alias") == 0) {
        info->has_activity = 1u;
    }

    for (i = 0; i < attribute_count; ++i) {
        const uint8_t *attribute = chunk + attributes_offset +
                                   i * attribute_size;
        uint32_t name_index = read_u32(attribute + 4u);
        char attribute_name[96];
        ApexManifestStatus status;

        status = pool_string(pool, name_index, attribute_name,
                             sizeof(attribute_name));
        if (status != APEX_MANIFEST_OK) return status;

        if (strcmp(element_name, "manifest") == 0 &&
            strcmp(attribute_name, "package") == 0) {
            status = read_text_attribute(pool, attribute, info->package_name,
                                         sizeof(info->package_name));
            if (status != APEX_MANIFEST_OK) return status;
            if (info->package_name[0] == '\0')
                return APEX_MANIFEST_ERR_REQUIRED;
        } else if (strcmp(element_name, "manifest") == 0 &&
                   strcmp(attribute_name, "versionCode") == 0) {
            if (info->has_version_code) return APEX_MANIFEST_ERR_DUPLICATE;
            status = read_numeric_attribute(pool, attribute,
                                             &info->version_code);
            if (status != APEX_MANIFEST_OK) return status;
            info->has_version_code = 1u;
        } else if (strcmp(element_name, "manifest") == 0 &&
                   strcmp(attribute_name, "split") == 0) {
            if (info->has_split) return APEX_MANIFEST_ERR_DUPLICATE;
            status = read_text_attribute(pool, attribute, info->split_name,
                                         sizeof(info->split_name));
            if (status != APEX_MANIFEST_OK) return status;
            if (info->split_name[0] == '\0')
                return APEX_MANIFEST_ERR_REQUIRED;
            info->has_split = 1u;
        } else if (strcmp(element_name, "manifest") == 0 &&
                   strcmp(attribute_name, "configForSplit") == 0) {
            if (info->has_config_for_split)
                return APEX_MANIFEST_ERR_DUPLICATE;
            status = read_text_attribute(pool, attribute,
                                         info->config_for_split,
                                         sizeof(info->config_for_split));
            if (status != APEX_MANIFEST_OK) return status;
            info->has_config_for_split = 1u;
        } else if (strcmp(element_name, "manifest") == 0 &&
                   strcmp(attribute_name, "isFeatureSplit") == 0) {
            uint8_t feature_value;
            if (info->has_is_feature_split)
                return APEX_MANIFEST_ERR_DUPLICATE;
            status = read_boolean_attribute(pool, attribute, &feature_value);
            if (status != APEX_MANIFEST_OK) return status;
            info->has_is_feature_split = 1u;
            info->is_feature_split = feature_value;
        } else if (strcmp(element_name, "uses-sdk") == 0 &&
                   strcmp(attribute_name, "minSdkVersion") == 0) {
            status = read_numeric_attribute(pool, attribute, &info->min_sdk);
            if (status != APEX_MANIFEST_OK) return status;
            info->has_min_sdk = 1u;
        } else if (strcmp(element_name, "uses-sdk") == 0 &&
                   strcmp(attribute_name, "targetSdkVersion") == 0) {
            status = read_numeric_attribute(pool, attribute, &info->target_sdk);
            if (status != APEX_MANIFEST_OK) return status;
            info->has_target_sdk = 1u;
        } else if (strcmp(element_name, "application") == 0 &&
                   strcmp(attribute_name, "hasCode") == 0) {
            uint8_t has_code;
            if (info->has_application_has_code)
                return APEX_MANIFEST_ERR_DUPLICATE;
            status = read_boolean_attribute(pool, attribute, &has_code);
            if (status != APEX_MANIFEST_OK) return status;
            info->has_application_has_code = 1u;
            info->application_has_code = has_code;
        } else if (strcmp(element_name, "uses-split") == 0 &&
                   strcmp(attribute_name, "name") == 0) {
            char split_dependency[APEX_MANIFEST_SPLIT_CAPACITY];
            uint32_t dependency_index;
            status = read_text_attribute(pool, attribute, split_dependency,
                                         sizeof(split_dependency));
            if (status != APEX_MANIFEST_OK) return status;
            if (split_dependency[0] == '\0')
                return APEX_MANIFEST_ERR_REQUIRED;
            if (info->uses_split_count >= APEX_MANIFEST_MAX_USES_SPLITS)
                return APEX_MANIFEST_ERR_LIMIT;
            for (dependency_index = 0u;
                 dependency_index < info->uses_split_count;
                 ++dependency_index) {
                if (strcmp(info->uses_splits[dependency_index],
                           split_dependency) == 0)
                    return APEX_MANIFEST_ERR_DUPLICATE;
            }
            memcpy(info->uses_splits[info->uses_split_count],
                   split_dependency, strlen(split_dependency) + 1u);
            ++info->uses_split_count;
            uses_split_name_found = 1;
        } else if ((strcmp(element_name, "activity") == 0 ||
                    strcmp(element_name, "activity-alias") == 0) &&
                   strcmp(attribute_name, "name") == 0) {
            char activity_name[APEX_MANIFEST_COMPONENT_CAPACITY];
            status = read_text_attribute(pool, attribute, activity_name,
                                         sizeof(activity_name));
            if (status != APEX_MANIFEST_OK) return status;
            if (activity_name[0] != '\0' && info->main_activity[0] == '\0') {
                memcpy(info->main_activity, activity_name,
                       strlen(activity_name) + 1u);
            }
            if (strcmp(activity_name, "android.app.NativeActivity") == 0)
                info->has_native_activity = 1u;
        }
    }

    if (strcmp(element_name, "manifest") == 0 &&
        info->package_name[0] == '\0') return APEX_MANIFEST_ERR_REQUIRED;
    if (strcmp(element_name, "uses-split") == 0 &&
        !uses_split_name_found) return APEX_MANIFEST_ERR_REQUIRED;
    return APEX_MANIFEST_OK;
}

ApexManifestStatus apex_manifest_parse(const uint8_t *data, size_t size,
                                        ApexManifestInfo *out) {
    AxmlChunk root;
    AxmlStringPool pool;
    size_t offset;
    uint32_t element_stack[AXML_MAX_DEPTH];
    uint32_t depth = 0;
    int have_pool = 0;
    int have_root = 0;
    int root_closed = 0;
    ApexManifestStatus status = APEX_MANIFEST_OK;

    if (out != NULL) memset(out, 0, sizeof(*out));
    if (data == NULL || out == NULL || size < 8u)
        return APEX_MANIFEST_ERR_ARGUMENT;
    if (!read_chunk(data, size, 0u, &root) ||
        root.type != AXML_RES_XML_TYPE || root.header_size != 8u ||
        root.size != size)
        return APEX_MANIFEST_ERR_FORMAT;

    offset = root.header_size;
    while (offset < root.size) {
        AxmlChunk chunk;
        const uint8_t *chunk_data = data + offset;

        if (!read_chunk(data, size, offset, &chunk))
            return APEX_MANIFEST_ERR_RANGE;

        if (chunk.type == AXML_STRING_POOL_TYPE) {
            if (have_pool || have_root ||
                !pool_init(data, size, offset, &chunk, &pool))
                return APEX_MANIFEST_ERR_FORMAT;
            have_pool = 1;
        } else if (chunk.type == AXML_RESOURCE_MAP_TYPE) {
            if (!have_pool || chunk.header_size < 8u ||
                ((chunk.size - chunk.header_size) % 4u) != 0u)
                return APEX_MANIFEST_ERR_FORMAT;
        } else if (chunk.type == AXML_START_ELEMENT_TYPE) {
            char element_name[96];
            uint32_t element_index;

            if (!have_pool || root_closed) return APEX_MANIFEST_ERR_FORMAT;
            if (depth >= AXML_MAX_DEPTH) return APEX_MANIFEST_ERR_LIMIT;
            if (chunk.header_size < AXML_NODE_HEADER_SIZE ||
                chunk.size < (uint32_t)chunk.header_size + AXML_ATTR_EXT_SIZE)
                return APEX_MANIFEST_ERR_FORMAT;

            status = parse_attributes(&pool, chunk_data, &chunk,
                                      element_name, sizeof(element_name), out);
            if (status != APEX_MANIFEST_OK) return status;

            element_index = read_u32(chunk_data + chunk.header_size + 4u);
            if (depth == 0u) {
                if (have_root || strcmp(element_name, "manifest") != 0)
                    return APEX_MANIFEST_ERR_FORMAT;
                have_root = 1;
            }
            element_stack[depth++] = element_index;
        } else if (chunk.type == AXML_END_ELEMENT_TYPE) {
            uint32_t name_index;
            char element_name[96];

            if (!have_pool || depth == 0u ||
                chunk.header_size < AXML_NODE_HEADER_SIZE ||
                chunk.size < (uint32_t)chunk.header_size + 8u)
                return APEX_MANIFEST_ERR_FORMAT;
            name_index = read_u32(chunk_data + chunk.header_size + 4u);
            if (name_index != element_stack[depth - 1u])
                return APEX_MANIFEST_ERR_FORMAT;
            status = pool_string(&pool, name_index, element_name,
                                 sizeof(element_name));
            if (status != APEX_MANIFEST_OK) return status;
            --depth;
            if (depth == 0u) {
                if (strcmp(element_name, "manifest") != 0)
                    return APEX_MANIFEST_ERR_FORMAT;
                root_closed = 1;
            }
        } else if (chunk.type == AXML_START_NAMESPACE_TYPE ||
                   chunk.type == AXML_END_NAMESPACE_TYPE ||
                   chunk.type == AXML_CDATA_TYPE) {
            if (!have_pool) return APEX_MANIFEST_ERR_FORMAT;
        }

        if (chunk.size == 0u) return APEX_MANIFEST_ERR_FORMAT;
        offset += chunk.size;
    }

    if (offset != root.size || !have_pool || !have_root ||
        !root_closed || depth != 0u)
        return APEX_MANIFEST_ERR_REQUIRED;
    return APEX_MANIFEST_OK;
}

const char *apex_manifest_status_string(ApexManifestStatus status) {
    switch (status) {
        case APEX_MANIFEST_OK: return "ok";
        case APEX_MANIFEST_ERR_ARGUMENT: return "invalid argument";
        case APEX_MANIFEST_ERR_FORMAT: return "invalid Android binary XML structure";
        case APEX_MANIFEST_ERR_RANGE: return "Android binary XML offset out of range";
        case APEX_MANIFEST_ERR_LIMIT: return "Android manifest exceeds parser limits";
        case APEX_MANIFEST_ERR_STRING: return "unsupported or invalid manifest string/value";
        case APEX_MANIFEST_ERR_REQUIRED: return "required manifest metadata is missing";
        case APEX_MANIFEST_ERR_DUPLICATE: return "duplicate manifest metadata element";
        default: return "unknown manifest status";
    }
}
