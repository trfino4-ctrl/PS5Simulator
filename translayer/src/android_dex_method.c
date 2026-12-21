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
