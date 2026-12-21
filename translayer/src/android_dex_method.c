#include "android_dex.h"

#include <limits.h>
#include <string.h>

static uint16_t dex_method_read_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t dex_method_read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int dex_method_range(size_t file_size, uint64_t offset,
                            uint64_t length) {
    return offset <= (uint64_t)file_size &&
           length <= (uint64_t)file_size - offset;
}

static int dex_method_read_uleb128(const uint8_t *data, size_t data_size,
                                   size_t *cursor, uint32_t *out_value) {
    uint32_t value = 0u;
    uint32_t shift;
    if (data == NULL || cursor == NULL || out_value == NULL) return 0;

    for (shift = 0u; shift < 35u; shift += 7u) {
        uint8_t byte;
        if (*cursor >= data_size) return 0;
        byte = data[(*cursor)++];
        if (shift == 28u && (byte & UINT8_C(0x70)) != 0u) return 0;
        value |= (uint32_t)(byte & UINT8_C(0x7f)) << shift;
        if ((byte & UINT8_C(0x80)) == 0u) {
            *out_value = value;
            return 1;
        }
    }
    return 0;
}

static ApexAndroidDexStatus dex_method_skip_fields(
    const uint8_t *data, size_t data_size, size_t *cursor,
    uint32_t field_count, uint32_t declared_field_count) {
    uint32_t i, field_index = 0u;
    if (declared_field_count > field_count)
        return APEX_ANDROID_DEX_ERR_CLASS_DATA;

    for (i = 0u; i < declared_field_count; ++i) {
        uint32_t difference, access_flags;
        if (!dex_method_read_uleb128(data, data_size, cursor, &difference) ||
            !dex_method_read_uleb128(data, data_size, cursor, &access_flags))
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;
        (void)access_flags;
        if ((i != 0u && difference == 0u) ||
            difference > UINT32_MAX - field_index)
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;
        field_index += difference;
        if (field_index >= field_count)
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;
    }
    return APEX_ANDROID_DEX_OK;
}

static ApexAndroidDexStatus dex_method_read_method_list(
    const uint8_t *data, size_t data_size, size_t *cursor,
    uint32_t method_count, uint32_t declared_method_count,
    uint32_t wanted_method_idx, uint32_t data_offset,
    uint32_t file_size, uint32_t class_idx, uint16_t proto_idx,
    uint32_t name_idx, uint8_t is_direct,
    ApexAndroidDexMethodInfo *out_info, int *out_found) {
    uint32_t i, method_index = 0u;
    if (out_found == NULL || out_info == NULL)
        return APEX_ANDROID_DEX_ERR_ARGUMENT;
    if (declared_method_count > method_count)
        return APEX_ANDROID_DEX_ERR_CLASS_DATA;

    for (i = 0u; i < declared_method_count; ++i) {
        uint32_t difference, access_flags, code_offset;
        if (!dex_method_read_uleb128(data, data_size, cursor, &difference) ||
            !dex_method_read_uleb128(data, data_size, cursor, &access_flags) ||
            !dex_method_read_uleb128(data, data_size, cursor, &code_offset))
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;

        if ((i != 0u && difference == 0u) ||
            difference > UINT32_MAX - method_index)
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;
        method_index += difference;
        if (method_index >= method_count)
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;

        if (method_index == wanted_method_idx) {
            if (*out_found) return APEX_ANDROID_DEX_ERR_CLASS_DATA;
            out_info->method_idx = method_index;
            out_info->class_idx = class_idx;
            out_info->proto_idx = proto_idx;
            out_info->name_idx = name_idx;
            out_info->access_flags = access_flags;
            out_info->code_offset = code_offset;
            out_info->is_direct = is_direct;
            *out_found = 1;
        }

        if (code_offset != 0u &&
            ((code_offset & 3u) != 0u || code_offset < data_offset ||
             !dex_method_range(file_size, code_offset, 16u)))
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;
    }
    return APEX_ANDROID_DEX_OK;
}


static int dex_method_mutf8_read_unit(const uint8_t *data, size_t data_size,
                                      size_t *cursor, uint16_t *out_unit) {
    uint8_t first;
    uint32_t value;
    if (data == NULL || cursor == NULL || out_unit == NULL ||
        *cursor >= data_size)
        return 0;
    first = data[(*cursor)++];
    if (first == 0u) return 0;

    if (first <= 0x7fu) {
        *out_unit = first;
        return 1;
    }
    if ((first & 0xe0u) == 0xc0u) {
        uint8_t second;
        if (*cursor >= data_size) return 0;
        second = data[(*cursor)++];
        if ((second & 0xc0u) != 0x80u) return 0;
        value = ((uint32_t)(first & 0x1fu) << 6) |
                (uint32_t)(second & 0x3fu);
        if (value == 0u) {
            if (first != 0xc0u || second != 0x80u) return 0;
        } else if (value < 0x80u) {
            return 0;
        }
        *out_unit = (uint16_t)value;
        return 1;
    }
    if ((first & 0xf0u) == 0xe0u) {
        uint8_t second, third;
        if (data_size - *cursor < 2u) return 0;
        second = data[(*cursor)++];
        third = data[(*cursor)++];
        if ((second & 0xc0u) != 0x80u ||
            (third & 0xc0u) != 0x80u)
            return 0;
        value = ((uint32_t)(first & 0x0fu) << 12) |
                ((uint32_t)(second & 0x3fu) << 6) |
                (uint32_t)(third & 0x3fu);
        if (value < 0x800u || value > 0xffffu) return 0;
        *out_unit = (uint16_t)value;
        return 1;
    }
    return 0;
}

static size_t dex_method_utf8_encode(uint32_t codepoint, uint8_t out[4]) {
    if (codepoint <= 0x7fu) {
        out[0] = (uint8_t)codepoint;
        return 1u;
    }
    if (codepoint <= 0x7ffu) {
        out[0] = (uint8_t)(0xc0u | (codepoint >> 6));
        out[1] = (uint8_t)(0x80u | (codepoint & 0x3fu));
        return 2u;
    }
    if (codepoint <= 0xffffu) {
        out[0] = (uint8_t)(0xe0u | (codepoint >> 12));
        out[1] = (uint8_t)(0x80u | ((codepoint >> 6) & 0x3fu));
        out[2] = (uint8_t)(0x80u | (codepoint & 0x3fu));
        return 3u;
    }
    if (codepoint <= 0x10ffffu) {
        out[0] = (uint8_t)(0xf0u | (codepoint >> 18));
        out[1] = (uint8_t)(0x80u | ((codepoint >> 12) & 0x3fu));
        out[2] = (uint8_t)(0x80u | ((codepoint >> 6) & 0x3fu));
        out[3] = (uint8_t)(0x80u | (codepoint & 0x3fu));
        return 4u;
    }
    return 0u;
}

static ApexAndroidDexStatus dex_method_string_equals(
    const uint8_t *dex_data, size_t dex_size,
    const ApexAndroidDexInfo *dex_info, uint32_t string_idx,
    const char *expected, int *out_equal) {
    uint32_t string_ids_offset, string_data_offset, utf16_length;
    uint32_t utf16_seen = 0u;
    size_t cursor, expected_length, expected_cursor = 0u;
    int equal = 1;

    if (out_equal != NULL) *out_equal = 0;
    if (dex_data == NULL || dex_info == NULL ||
        expected == NULL || out_equal == NULL)
        return APEX_ANDROID_DEX_ERR_ARGUMENT;
    if (string_idx >= dex_info->string_ids_count)
        return APEX_ANDROID_DEX_ERR_RANGE;

    string_ids_offset = dex_method_read_u32(dex_data + 60u);
    if (!dex_method_range(dex_size,
            (uint64_t)string_ids_offset + (uint64_t)string_idx * 4u, 4u))
        return APEX_ANDROID_DEX_ERR_RANGE;
    string_data_offset = dex_method_read_u32(
        dex_data + string_ids_offset + (size_t)string_idx * 4u);
    if (string_data_offset < dex_info->data_offset ||
        string_data_offset >= dex_info->file_size)
        return APEX_ANDROID_DEX_ERR_STRING_DATA;

    cursor = string_data_offset;
    if (!dex_method_read_uleb128(dex_data, dex_size, &cursor,
                                 &utf16_length) ||
        utf16_length > dex_info->file_size - string_data_offset)
        return APEX_ANDROID_DEX_ERR_STRING_DATA;
    expected_length = strlen(expected);

    for (;;) {
        uint16_t first_unit;
        uint32_t codepoint;
        uint8_t encoded[4];
        size_t encoded_size;

        if (cursor >= dex_size)
            return APEX_ANDROID_DEX_ERR_STRING_DATA;
        if (dex_data[cursor] == 0u) {
            ++cursor;
            *out_equal = equal && utf16_seen == utf16_length &&
                         expected_cursor == expected_length;
            return APEX_ANDROID_DEX_OK;
        }
        if (!dex_method_mutf8_read_unit(dex_data, dex_size, &cursor,
                                        &first_unit))
            return APEX_ANDROID_DEX_ERR_STRING_DATA;
        if (utf16_seen >= utf16_length)
            return APEX_ANDROID_DEX_ERR_STRING_DATA;
        ++utf16_seen;

        if (first_unit >= 0xd800u && first_unit <= 0xdbffu) {
            uint16_t second_unit;
            if (!dex_method_mutf8_read_unit(dex_data, dex_size, &cursor,
                                            &second_unit) ||
                second_unit < 0xdc00u || second_unit > 0xdfffu ||
                utf16_seen >= utf16_length)
                return APEX_ANDROID_DEX_ERR_STRING_DATA;
            ++utf16_seen;
            codepoint = UINT32_C(0x10000) +
                (((uint32_t)first_unit - UINT32_C(0xd800)) << 10) +
                ((uint32_t)second_unit - UINT32_C(0xdc00));
        } else if (first_unit >= 0xdc00u && first_unit <= 0xdfffu) {
            return APEX_ANDROID_DEX_ERR_STRING_DATA;
        } else {
            codepoint = first_unit;
        }

        encoded_size = dex_method_utf8_encode(codepoint, encoded);
        if (encoded_size == 0u)
            return APEX_ANDROID_DEX_ERR_STRING_DATA;
        if (expected_length - expected_cursor < encoded_size ||
            memcmp(expected + expected_cursor, encoded, encoded_size) != 0)
            equal = 0;
        if (expected_length - expected_cursor >= encoded_size)
            expected_cursor += encoded_size;
        else
            expected_cursor = expected_length;
    }
}

ApexAndroidDexStatus apex_android_dex_find_class_by_descriptor(
    const uint8_t *dex_data, size_t dex_size, const char *descriptor,
    uint32_t *out_class_idx) {
    ApexAndroidDexInfo dex_info;
    ApexAndroidDexStatus status;
    uint32_t type_ids_offset, class_defs_offset;
    uint32_t i, candidate = UINT32_MAX, definitions = 0u;

    if (out_class_idx != NULL) *out_class_idx = UINT32_MAX;
    if (dex_data == NULL || descriptor == NULL || out_class_idx == NULL)
        return APEX_ANDROID_DEX_ERR_ARGUMENT;
    status = apex_android_dex_inspect_header(
        dex_data, APEX_ANDROID_DEX_HEADER_SIZE, dex_size, &dex_info);
    if (status != APEX_ANDROID_DEX_OK) return status;

    type_ids_offset = dex_method_read_u32(dex_data + 68u);
    class_defs_offset = dex_method_read_u32(dex_data + 100u);
    for (i = 0u; i < dex_info.type_ids_count; ++i) {
        uint32_t descriptor_idx = dex_method_read_u32(
            dex_data + type_ids_offset + (size_t)i * 4u);
        int equal = 0;
        status = dex_method_string_equals(dex_data, dex_size, &dex_info,
                                          descriptor_idx, descriptor, &equal);
        if (status != APEX_ANDROID_DEX_OK) return status;
        if (equal) {
            if (candidate != UINT32_MAX)
                return APEX_ANDROID_DEX_ERR_CLASS_DATA;
            candidate = i;
        }
    }
    if (candidate == UINT32_MAX)
        return APEX_ANDROID_DEX_ERR_CLASS_NOT_FOUND;

    for (i = 0u; i < dex_info.class_defs_count; ++i) {
        uint32_t class_idx = dex_method_read_u32(
            dex_data + class_defs_offset + (size_t)i * 32u);
        if (class_idx == candidate) ++definitions;
    }
    if (definitions == 0u)
        return APEX_ANDROID_DEX_ERR_CLASS_NOT_FOUND;
    if (definitions != 1u)
        return APEX_ANDROID_DEX_ERR_CLASS_DATA;
    *out_class_idx = candidate;
    return APEX_ANDROID_DEX_OK;
}

ApexAndroidDexStatus apex_android_dex_find_method_by_name(
    const uint8_t *dex_data, size_t dex_size, uint32_t class_idx,
    const char *method_name, uint32_t prototype_idx,
    ApexAndroidDexMethodInfo *out_info) {
    ApexAndroidDexInfo dex_info;
    ApexAndroidDexStatus status;
    uint32_t method_ids_offset, i, candidate = UINT32_MAX;

    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (dex_data == NULL || method_name == NULL || out_info == NULL)
        return APEX_ANDROID_DEX_ERR_ARGUMENT;
    status = apex_android_dex_inspect_header(
        dex_data, APEX_ANDROID_DEX_HEADER_SIZE, dex_size, &dex_info);
    if (status != APEX_ANDROID_DEX_OK) return status;
    if (class_idx >= dex_info.type_ids_count ||
        (prototype_idx != UINT32_MAX &&
         prototype_idx >= dex_info.proto_ids_count))
        return APEX_ANDROID_DEX_ERR_RANGE;

    method_ids_offset = dex_method_read_u32(dex_data + 92u);
    for (i = 0u; i < dex_info.method_ids_count; ++i) {
        const uint8_t *method_id =
            dex_data + method_ids_offset + (size_t)i * 8u;
        uint32_t method_class = dex_method_read_u16(method_id);
        uint32_t method_proto = dex_method_read_u16(method_id + 2u);
        uint32_t name_idx = dex_method_read_u32(method_id + 4u);
        int equal = 0;

        if (method_class != class_idx ||
            (prototype_idx != UINT32_MAX &&
             method_proto != prototype_idx))
            continue;

        status = dex_method_string_equals(dex_data, dex_size, &dex_info,
                                          name_idx, method_name, &equal);
        if (status != APEX_ANDROID_DEX_OK) return status;
        if (!equal) continue;
        if (candidate != UINT32_MAX)
            return APEX_ANDROID_DEX_ERR_METHOD_AMBIGUOUS;
        candidate = i;
    }
    if (candidate == UINT32_MAX)
        return APEX_ANDROID_DEX_ERR_METHOD_NOT_FOUND;
    return apex_android_dex_find_method_by_index(
        dex_data, dex_size, candidate, out_info);
}

ApexAndroidDexStatus apex_android_dex_find_method_by_index(
    const uint8_t *dex_data, size_t dex_size, uint32_t method_idx,
    ApexAndroidDexMethodInfo *out_info) {
    ApexAndroidDexInfo dex_info;
    ApexAndroidDexMethodInfo info;
    ApexAndroidDexStatus status;
    uint32_t method_ids_offset, class_defs_offset;
    uint32_t wanted_class_idx, wanted_proto_idx, wanted_name_idx;
    uint32_t class_number, matching_class_defs = 0u;
    int found = 0;

    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (dex_data == NULL || out_info == NULL ||
        dex_size < APEX_ANDROID_DEX_HEADER_SIZE)
        return APEX_ANDROID_DEX_ERR_ARGUMENT;

    status = apex_android_dex_inspect_header(
        dex_data, APEX_ANDROID_DEX_HEADER_SIZE, dex_size, &dex_info);
    if (status != APEX_ANDROID_DEX_OK) return status;
    if (method_idx >= dex_info.method_ids_count)
        return APEX_ANDROID_DEX_ERR_METHOD_INDEX;

    method_ids_offset = dex_method_read_u32(dex_data + 92u);
    class_defs_offset = dex_method_read_u32(dex_data + 100u);
    if (!dex_method_range(dex_size, method_ids_offset +
            (uint64_t)method_idx * 8u, 8u) ||
        !dex_method_range(dex_size, class_defs_offset,
            (uint64_t)dex_info.class_defs_count * 32u))
        return APEX_ANDROID_DEX_ERR_RANGE;

    {
        const uint8_t *method_id =
            dex_data + method_ids_offset + (size_t)method_idx * 8u;
        wanted_class_idx = dex_method_read_u16(method_id);
        wanted_proto_idx = dex_method_read_u16(method_id + 2u);
        wanted_name_idx = dex_method_read_u32(method_id + 4u);
    }
    if (wanted_class_idx >= dex_info.type_ids_count ||
        wanted_proto_idx >= dex_info.proto_ids_count ||
        wanted_name_idx >= dex_info.string_ids_count)
        return APEX_ANDROID_DEX_ERR_RANGE;

    memset(&info, 0, sizeof(info));
    for (class_number = 0u; class_number < dex_info.class_defs_count;
         ++class_number) {
        const uint8_t *class_def =
            dex_data + class_defs_offset + (size_t)class_number * 32u;
        uint32_t class_idx = dex_method_read_u32(class_def);
        uint32_t class_data_offset;
        size_t cursor;
        uint32_t static_fields, instance_fields;
        uint32_t direct_methods, virtual_methods;

        if (class_idx != wanted_class_idx) continue;
        ++matching_class_defs;
        if (matching_class_defs != 1u)
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;

        class_data_offset = dex_method_read_u32(class_def + 24u);
        if (class_data_offset == 0u)
            return APEX_ANDROID_DEX_ERR_METHOD_NOT_FOUND;
        if (class_data_offset < dex_info.data_offset ||
            class_data_offset >= dex_info.file_size)
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;

        cursor = class_data_offset;
        if (!dex_method_read_uleb128(dex_data, dex_size, &cursor,
                                     &static_fields) ||
            !dex_method_read_uleb128(dex_data, dex_size, &cursor,
                                     &instance_fields) ||
            !dex_method_read_uleb128(dex_data, dex_size, &cursor,
                                     &direct_methods) ||
            !dex_method_read_uleb128(dex_data, dex_size, &cursor,
                                     &virtual_methods))
            return APEX_ANDROID_DEX_ERR_CLASS_DATA;

        status = dex_method_skip_fields(dex_data, dex_size, &cursor,
            dex_info.field_ids_count, static_fields);
        if (status != APEX_ANDROID_DEX_OK) return status;
        status = dex_method_skip_fields(dex_data, dex_size, &cursor,
            dex_info.field_ids_count, instance_fields);
        if (status != APEX_ANDROID_DEX_OK) return status;

        status = dex_method_read_method_list(dex_data, dex_size, &cursor,
            dex_info.method_ids_count, direct_methods, method_idx,
            dex_info.data_offset, dex_info.file_size, wanted_class_idx,
            (uint16_t)wanted_proto_idx, wanted_name_idx, 1u, &info, &found);
        if (status != APEX_ANDROID_DEX_OK) return status;

        status = dex_method_read_method_list(dex_data, dex_size, &cursor,
            dex_info.method_ids_count, virtual_methods, method_idx,
            dex_info.data_offset, dex_info.file_size, wanted_class_idx,
            (uint16_t)wanted_proto_idx, wanted_name_idx, 0u, &info, &found);
        if (status != APEX_ANDROID_DEX_OK) return status;
    }

    if (matching_class_defs == 0u || !found)
        return APEX_ANDROID_DEX_ERR_METHOD_NOT_FOUND;
    if (info.code_offset == 0u)
        return APEX_ANDROID_DEX_ERR_NO_CODE;

    *out_info = info;
    return APEX_ANDROID_DEX_OK;
}
