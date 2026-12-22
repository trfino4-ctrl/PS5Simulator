#include "android_art.h"

#include <stdlib.h>
#include <string.h>

static uint16_t art_read_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static ApexAndroidArtStatus art_execute_internal(
    ApexAndroidArtSession *session, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    ApexAndroidArtResult *out_result);

static uint32_t art_read_u32(const uint8_t *p);
static int art_field_owner_class(const ApexAndroidArtSession *session,
                                 uint32_t field_idx, uint32_t *out_class_idx);

static int art_type_is_instantiable(
    const ApexAndroidArtSession *session, uint32_t type_idx);
static int art_array_component_type(
    const ApexAndroidArtSession *session, uint32_t array_type_idx,
    uint32_t *out_component_type_idx);
static int art_class_allows_active_use(
    const ApexAndroidArtSession *session, uint32_t class_idx);

static ApexAndroidDexVmStatus art_object_operation(
    void *user_data, uint8_t operation, uint32_t object_ref,
    uint32_t member_index, uint32_t argument, uint64_t value,
    uint64_t *out_value) {
    ApexAndroidArtSession *session = (ApexAndroidArtSession *)user_data;
    ApexAndroidArtHeapStatus heap_status;
    uint64_t stored = value;
    uint32_t handle = 0u, length = 0u;
    if (out_value != NULL) *out_value = 0u;
    if (session == NULL || session->image == NULL || out_value == NULL ||
        session->heap == NULL || session->heap->objects == NULL ||
        session->heap->classes == NULL)
        return APEX_ANDROID_DEX_VM_ERR_OBJECT;

    switch (operation) {
        case APEX_ANDROID_DEX_OBJECT_NEW_INSTANCE:
            if (!art_type_is_instantiable(session, member_index) ||
                !art_class_allows_active_use(session, member_index))
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            heap_status = apex_android_art_heap_alloc_object(
                session->heap, member_index, APEX_ANDROID_ART_HEAP_MAX_FIELDS,
                &handle);
            if (heap_status != APEX_ANDROID_ART_HEAP_OK)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            *out_value = handle;
            return APEX_ANDROID_DEX_VM_OK;

        case APEX_ANDROID_DEX_OBJECT_NEW_ARRAY: {
            uint32_t component_type_idx = 0u;
            if (argument > APEX_ANDROID_ART_HEAP_MAX_ARRAY_LENGTH ||
                !art_array_component_type(
                    session, member_index, &component_type_idx))
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            heap_status = apex_android_art_heap_alloc_array(
                session->heap, member_index, component_type_idx,
                argument, &handle);
            if (heap_status != APEX_ANDROID_ART_HEAP_OK)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            *out_value = handle;
            return APEX_ANDROID_DEX_VM_OK;
        }

        case APEX_ANDROID_DEX_OBJECT_ARRAY_LENGTH:
            heap_status = apex_android_art_heap_array_length(
                session->heap, object_ref, &length);
            if (heap_status != APEX_ANDROID_ART_HEAP_OK)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            *out_value = length;
            return APEX_ANDROID_DEX_VM_OK;

        case APEX_ANDROID_DEX_OBJECT_ARRAY_GET:
            if (argument > APEX_ANDROID_DEX_VALUE_SHORT)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            heap_status = apex_android_art_heap_array_get_wide(
                session->heap, object_ref, member_index, &stored);
            if (heap_status != APEX_ANDROID_ART_HEAP_OK)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            switch (argument) {
                case APEX_ANDROID_DEX_VALUE_WIDE: *out_value = stored; break;
                case APEX_ANDROID_DEX_VALUE_BOOLEAN: *out_value = stored & 1u; break;
                case APEX_ANDROID_DEX_VALUE_BYTE:
                    *out_value = (uint64_t)(int64_t)(int8_t)(uint8_t)stored;
                    break;
                case APEX_ANDROID_DEX_VALUE_CHAR: *out_value = (uint16_t)stored; break;
                case APEX_ANDROID_DEX_VALUE_SHORT:
                    *out_value = (uint64_t)(int64_t)(int16_t)(uint16_t)stored;
                    break;
                default: *out_value = (uint32_t)stored; break;
            }
            return APEX_ANDROID_DEX_VM_OK;

        case APEX_ANDROID_DEX_OBJECT_ARRAY_SET:
            if (argument > APEX_ANDROID_DEX_VALUE_SHORT)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            switch (argument) {
                case APEX_ANDROID_DEX_VALUE_BOOLEAN: stored &= 1u; break;
                case APEX_ANDROID_DEX_VALUE_BYTE: stored &= UINT8_MAX; break;
                case APEX_ANDROID_DEX_VALUE_CHAR:
                case APEX_ANDROID_DEX_VALUE_SHORT: stored &= UINT16_MAX; break;
                case APEX_ANDROID_DEX_VALUE_INT:
                case APEX_ANDROID_DEX_VALUE_OBJECT: stored &= UINT32_MAX; break;
                default: break;
            }
            heap_status = apex_android_art_heap_array_set_wide(
                session->heap, object_ref, member_index, stored);
            return heap_status == APEX_ANDROID_ART_HEAP_OK ?
                APEX_ANDROID_DEX_VM_OK : APEX_ANDROID_DEX_VM_ERR_OBJECT;

        case APEX_ANDROID_DEX_OBJECT_INSTANCE_GET:
            if (member_index >= session->dex_info.field_ids_count ||
                argument > APEX_ANDROID_DEX_VALUE_SHORT)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            heap_status = apex_android_art_heap_get_field_wide(
                session->heap, object_ref, member_index, &stored);
            if (heap_status != APEX_ANDROID_ART_HEAP_OK)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            switch (argument) {
                case APEX_ANDROID_DEX_VALUE_WIDE: *out_value = stored; break;
                case APEX_ANDROID_DEX_VALUE_BOOLEAN: *out_value = stored & 1u; break;
                case APEX_ANDROID_DEX_VALUE_BYTE:
                    *out_value = (uint64_t)(int64_t)(int8_t)(uint8_t)stored;
                    break;
                case APEX_ANDROID_DEX_VALUE_CHAR: *out_value = (uint16_t)stored; break;
                case APEX_ANDROID_DEX_VALUE_SHORT:
                    *out_value = (uint64_t)(int64_t)(int16_t)(uint16_t)stored;
                    break;
                default: *out_value = (uint32_t)stored; break;
            }
            return APEX_ANDROID_DEX_VM_OK;

        case APEX_ANDROID_DEX_OBJECT_INSTANCE_SET:
            if (member_index >= session->dex_info.field_ids_count ||
                argument > APEX_ANDROID_DEX_VALUE_SHORT)
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            switch (argument) {
                case APEX_ANDROID_DEX_VALUE_BOOLEAN: stored &= 1u; break;
                case APEX_ANDROID_DEX_VALUE_BYTE: stored &= UINT8_MAX; break;
                case APEX_ANDROID_DEX_VALUE_CHAR:
                case APEX_ANDROID_DEX_VALUE_SHORT: stored &= UINT16_MAX; break;
                case APEX_ANDROID_DEX_VALUE_INT:
                case APEX_ANDROID_DEX_VALUE_OBJECT: stored &= UINT32_MAX; break;
                default: break;
            }
            heap_status = apex_android_art_heap_set_field_wide(
                session->heap, object_ref, member_index, stored);
            return heap_status == APEX_ANDROID_ART_HEAP_OK ?
                APEX_ANDROID_DEX_VM_OK : APEX_ANDROID_DEX_VM_ERR_OBJECT;

        case APEX_ANDROID_DEX_OBJECT_STATIC_GET:
        case APEX_ANDROID_DEX_OBJECT_STATIC_SET: {
            uint32_t owner_class;
            if (member_index >= session->dex_info.field_ids_count ||
                argument > APEX_ANDROID_DEX_VALUE_SHORT ||
                !art_field_owner_class(session, member_index, &owner_class) ||
                !art_class_allows_active_use(session, owner_class))
                return APEX_ANDROID_DEX_VM_ERR_OBJECT;
            if (operation == APEX_ANDROID_DEX_OBJECT_STATIC_GET) {
                heap_status = apex_android_art_heap_get_static_field_wide(
                    session->heap, owner_class, member_index, &stored);
                if (heap_status != APEX_ANDROID_ART_HEAP_OK)
                    return APEX_ANDROID_DEX_VM_ERR_OBJECT;
                switch (argument) {
                    case APEX_ANDROID_DEX_VALUE_WIDE: *out_value = stored; break;
                    case APEX_ANDROID_DEX_VALUE_BOOLEAN: *out_value = stored & 1u; break;
                    case APEX_ANDROID_DEX_VALUE_BYTE:
                        *out_value = (uint64_t)(int64_t)(int8_t)(uint8_t)stored;
                        break;
                    case APEX_ANDROID_DEX_VALUE_CHAR: *out_value = (uint16_t)stored; break;
                    case APEX_ANDROID_DEX_VALUE_SHORT:
                        *out_value = (uint64_t)(int64_t)(int16_t)(uint16_t)stored;
                        break;
                    default: *out_value = (uint32_t)stored; break;
                }
                return APEX_ANDROID_DEX_VM_OK;
            }
            switch (argument) {
                case APEX_ANDROID_DEX_VALUE_BOOLEAN: stored &= 1u; break;
                case APEX_ANDROID_DEX_VALUE_BYTE: stored &= UINT8_MAX; break;
                case APEX_ANDROID_DEX_VALUE_CHAR:
                case APEX_ANDROID_DEX_VALUE_SHORT: stored &= UINT16_MAX; break;
                case APEX_ANDROID_DEX_VALUE_INT:
                case APEX_ANDROID_DEX_VALUE_OBJECT: stored &= UINT32_MAX; break;
                default: break;
            }
            heap_status = apex_android_art_heap_set_static_field_wide(
                session->heap, owner_class, member_index, stored);
            return heap_status == APEX_ANDROID_ART_HEAP_OK ?
                APEX_ANDROID_DEX_VM_OK : APEX_ANDROID_DEX_VM_ERR_OBJECT;
        }

        default:
            return APEX_ANDROID_DEX_VM_ERR_OBJECT;
    }
}

static ApexAndroidDexVmStatus art_invoke(
    void *user_data, uint8_t opcode, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    uint32_t *out_return_value, uint64_t *out_return_value_wide,
    uint8_t *out_return_is_void, uint8_t *out_return_is_wide) {
    ApexAndroidArtSession *session = (ApexAndroidArtSession *)user_data;
    ApexAndroidArtResult nested;
    ApexAndroidArtStatus status;

    if (session == NULL || out_return_value == NULL ||
        out_return_value_wide == NULL || out_return_is_void == NULL ||
        out_return_is_wide == NULL)
        return APEX_ANDROID_DEX_VM_ERR_ARGUMENT;

    /* invoke-polymorphic/custom require call-site and proto semantics that
       this first same-DEX interpreter layer does not implement. */
    if (opcode == 0xfau || opcode == 0xfbu ||
        opcode == 0xfcu || opcode == 0xfdu)
        return APEX_ANDROID_DEX_VM_ERR_INVOKE;

    status = art_execute_internal(session, method_idx, arguments,
                                  argument_count, &nested);
    if (status != APEX_ANDROID_ART_OK)
        return APEX_ANDROID_DEX_VM_ERR_INVOKE;
    *out_return_value = nested.return_value;
    *out_return_value_wide = nested.return_value_wide;
    *out_return_is_void = nested.return_is_void;
    *out_return_is_wide = nested.return_is_wide;
    return APEX_ANDROID_DEX_VM_OK;
}

ApexAndroidArtStatus apex_android_art_session_init(
    ApexAndroidArtSession *session, const ApexAndroidDexImage *image,
    uint32_t instruction_budget, uint32_t max_depth) {
    if (session == NULL || image == NULL || image->data == NULL ||
        image->size == 0u || instruction_budget == 0u ||
        instruction_budget > APEX_ANDROID_DEX_VM_MAX_BUDGET ||
        max_depth == 0u || max_depth > APEX_ANDROID_ART_MAX_DEPTH)
        return APEX_ANDROID_ART_ERR_ARGUMENT;
    memset(session, 0, sizeof(*session));
    if (apex_android_dex_inspect_buffer(
            image->data, image->size, &session->dex_info) !=
        APEX_ANDROID_DEX_OK)
        return APEX_ANDROID_ART_ERR_ARGUMENT;
    session->image = image;
    session->instruction_budget = instruction_budget;
    session->budget_remaining = instruction_budget;
    session->max_depth = max_depth;
    session->status = APEX_ANDROID_ART_OK;
    return APEX_ANDROID_ART_OK;
}

ApexAndroidArtStatus apex_android_art_session_bind_heap(
    ApexAndroidArtSession *session, ApexAndroidArtHeap *heap) {
    if (session == NULL || heap == NULL ||
        heap->objects == NULL || heap->classes == NULL)
        return APEX_ANDROID_ART_ERR_ARGUMENT;
    session->heap = heap;
    return APEX_ANDROID_ART_OK;
}

/* A class is usable only after its initializer starts/completes successfully.
 * The current runtime does not execute <clinit>; callers must arrange that
 * transition instead of silently treating an uninitialized class as ready. */
static int art_class_allows_active_use(
    const ApexAndroidArtSession *session, uint32_t class_idx) {
    ApexAndroidClassInitState state = APEX_ANDROID_CLASS_UNINITIALIZED;
    if (session == NULL || session->heap == NULL ||
        apex_android_art_heap_class_state(
            session->heap, class_idx, &state) != APEX_ANDROID_ART_HEAP_OK)
        return 0;
    return state == APEX_ANDROID_CLASS_INITIALIZING ||
           state == APEX_ANDROID_CLASS_INITIALIZED;
}

static int art_field_owner_class(
    const ApexAndroidArtSession *session, uint32_t field_idx,
    uint32_t *out_class_idx) {
    const uint8_t *d;
    uint32_t count, offset;
    uint64_t item_offset;
    if (out_class_idx != NULL) *out_class_idx = 0u;
    if (session == NULL || session->image == NULL ||
        session->image->data == NULL || out_class_idx == NULL ||
        field_idx >= session->dex_info.field_ids_count ||
        session->image->size < APEX_ANDROID_DEX_HEADER_SIZE)
        return 0;
    d = session->image->data;
    count = art_read_u32(d + 80u);
    offset = art_read_u32(d + 84u);
    if (count != session->dex_info.field_ids_count ||
        (count != 0u &&
         (offset < APEX_ANDROID_DEX_HEADER_SIZE ||
          (uint64_t)offset > (uint64_t)session->image->size ||
          (uint64_t)count * 8u >
              (uint64_t)session->image->size - (uint64_t)offset)))
        return 0;
    item_offset = (uint64_t)offset + (uint64_t)field_idx * 8u;
    if (item_offset + 8u > (uint64_t)session->image->size)
        return 0;
    *out_class_idx = (uint32_t)art_read_u16(
        d + (size_t)item_offset);
    return *out_class_idx < session->dex_info.type_ids_count;
}

static uint32_t art_read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int art_read_uleb128(const uint8_t *data, size_t size,
                            size_t *offset, uint32_t *out_value) {
    uint32_t value = 0u;
    unsigned shift = 0u, count;
    for (count = 0u; count < 5u; ++count) {
        uint8_t byte;
        if (*offset >= size) return 0;
        byte = data[(*offset)++];
        if (shift == 28u && (byte & 0x70u) != 0u) return 0;
        value |= (uint32_t)(byte & 0x7fu) << shift;
        if ((byte & 0x80u) == 0u) {
            *out_value = value;
            return 1;
        }
        shift += 7u;
    }
    return 0;
}

static int art_type_descriptor(
    const ApexAndroidArtSession *session, uint32_t type_idx,
    const uint8_t **out_descriptor, size_t *out_length) {
    const uint8_t *d;
    uint32_t string_count, string_ids_off, type_ids_off;
    uint32_t string_idx, string_data_off, declared_utf16_length;
    size_t cursor, start;
    if (out_descriptor != NULL) *out_descriptor = NULL;
    if (out_length != NULL) *out_length = 0u;
    if (session == NULL || session->image == NULL ||
        session->image->data == NULL || out_descriptor == NULL ||
        out_length == NULL || type_idx >= session->dex_info.type_ids_count ||
        session->image->size < APEX_ANDROID_DEX_HEADER_SIZE)
        return 0;
    d = session->image->data;
    string_count = art_read_u32(d + 56u);
    string_ids_off = art_read_u32(d + 60u);
    type_ids_off = art_read_u32(d + 68u);
    if (string_count != session->dex_info.string_ids_count ||
        (uint64_t)type_ids_off + (uint64_t)session->dex_info.type_ids_count * 4u >
            session->image->size ||
        (uint64_t)string_ids_off + (uint64_t)string_count * 4u >
            session->image->size)
        return 0;
    string_idx = art_read_u32(
        d + type_ids_off + (size_t)type_idx * 4u);
    if (string_idx >= string_count) return 0;
    string_data_off = art_read_u32(
        d + string_ids_off + (size_t)string_idx * 4u);
    if (string_data_off >= session->image->size) return 0;
    cursor = string_data_off;
    if (!art_read_uleb128(d, session->image->size,
                          &cursor, &declared_utf16_length))
        return 0;
    (void)declared_utf16_length;
    start = cursor;
    while (cursor < session->image->size && d[cursor] != 0u)
        ++cursor;
    if (cursor >= session->image->size || cursor == start)
        return 0;
    *out_descriptor = d + start;
    *out_length = cursor - start;
    return 1;
}

static int art_array_component_type(
    const ApexAndroidArtSession *session, uint32_t array_type_idx,
    uint32_t *out_component_type_idx) {
    const uint8_t *array_descriptor, *candidate;
    size_t array_length, candidate_length;
    uint32_t i;
    if (out_component_type_idx != NULL) *out_component_type_idx = 0u;
    if (out_component_type_idx == NULL ||
        !art_type_descriptor(session, array_type_idx,
                             &array_descriptor, &array_length) ||
        array_length < 2u || array_descriptor[0] != (uint8_t)'[')
        return 0;
    for (i = 0u; i < session->dex_info.type_ids_count; ++i) {
        if (art_type_descriptor(session, i, &candidate, &candidate_length) &&
            candidate_length == array_length - 1u &&
            memcmp(candidate, array_descriptor + 1u,
                   candidate_length) == 0) {
            *out_component_type_idx = i;
            return 1;
        }
    }
    return 0;
}

/* A DEX type can be instantiated only when it has a concrete class_def. */
static int art_type_is_instantiable(
    const ApexAndroidArtSession *session, uint32_t type_idx) {
    const uint8_t *d;
    uint32_t count, offset, i;
    if (session == NULL || session->image == NULL ||
        session->image->data == NULL ||
        type_idx >= session->dex_info.type_ids_count ||
        session->image->size < APEX_ANDROID_DEX_HEADER_SIZE)
        return 0;
    d = session->image->data;
    count = art_read_u32(d + 96u);
    offset = art_read_u32(d + 100u);
    if (count != session->dex_info.class_defs_count ||
        (count != 0u && (offset < APEX_ANDROID_DEX_HEADER_SIZE ||
         (uint64_t)offset > (uint64_t)session->image->size ||
         (uint64_t)count * 32u >
             (uint64_t)session->image->size - (uint64_t)offset)))
        return 0;
    for (i = 0u; i < count; ++i) {
        const uint8_t *class_def = d + offset + (size_t)i * 32u;
        uint32_t class_idx = art_read_u32(class_def);
        uint32_t access_flags = art_read_u32(class_def + 4u);
        if (class_idx == type_idx)
            return (access_flags & (UINT32_C(0x0200) |
                                    UINT32_C(0x0400))) == 0u;
    }
    return 0;
}

/* Count prototype parameter words and mark each J/D argument as wide. */
static int art_get_parameter_widths(const ApexAndroidDexImage *image,
    const ApexAndroidDexMethodInfo *method, uint8_t *widths,
    uint32_t capacity, uint32_t *out_count, uint32_t *out_words) {
    const uint8_t *d = image->data;
    uint32_t proto_count, type_count, string_count, proto_off, type_off;
    uint32_t params_off, size, i, count, words = 0u;
    size_t cursor;
    if (image->size < APEX_ANDROID_DEX_HEADER_SIZE ||
        method->proto_idx >= art_read_u32(d + 72u)) return 0;
    proto_count = art_read_u32(d + 72u);
    type_count = art_read_u32(d + 64u);
    string_count = art_read_u32(d + 56u);
    proto_off = art_read_u32(d + 76u);
    type_off = art_read_u32(d + 68u);
    if (proto_off > image->size ||
        (uint64_t)proto_count * 12u > image->size - proto_off) return 0;
    params_off = art_read_u32(d + proto_off + (size_t)method->proto_idx * 12u + 8u);
    count = 0u;
    if (params_off != 0u) {
        if (params_off > image->size || image->size - params_off < 4u) return 0;
        size = art_read_u32(d + params_off);
        if (size > capacity) return 0;
        cursor = (size_t)params_off + 4u;
        if ((uint64_t)size * 2u > image->size - cursor) return 0;
        for (i = 0u; i < size; ++i) {
            uint32_t type_idx, string_idx, string_data_off;
            size_t str_cursor;
            if (count >= capacity) return 0;
            type_idx = (uint32_t)d[cursor] | ((uint32_t)d[cursor+1u] << 8);
            cursor += 2u;
            if (type_idx >= type_count ||
                (uint64_t)type_off + (uint64_t)type_idx * 4u + 4u > image->size)
                return 0;
            string_idx = art_read_u32(d + type_off + (size_t)type_idx * 4u);
            if (string_idx >= string_count ||
                (uint64_t)art_read_u32(d + 56u + 4u) +
                    (uint64_t)string_idx * 4u + 4u > image->size) return 0;
            string_data_off = art_read_u32(d + art_read_u32(d + 60u) +
                                           (size_t)string_idx * 4u);
            if (string_data_off >= image->size) return 0;
            str_cursor = string_data_off;
            { uint32_t utf16_len;
              if (!art_read_uleb128(d, image->size, &str_cursor, &utf16_len) ||
                  str_cursor >= image->size) return 0;
            }
            widths[count] = (d[str_cursor] == 'J' || d[str_cursor] == 'D') ? 2u : 1u;
            words += widths[count];
            ++count;
        }
    }
    *out_count = count;
    *out_words = words;
    return 1;
}

static ApexAndroidArtStatus art_execute_internal(
    ApexAndroidArtSession *session, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    ApexAndroidArtResult *out_result) {
    ApexAndroidDexMethodInfo method;
    ApexAndroidDexCodeItemInfo code;
    ApexAndroidDexVmConfig config;
    ApexAndroidDexVmResult vm_result;
    ApexAndroidDexStatus dex_status;
    ApexAndroidDexVmStatus vm_status;
    uint32_t *registers = NULL;
    uint64_t *wide_registers = NULL;
    uint16_t *code_units = NULL;
    uint32_t i, parameter_count = 0u, parameter_words = 0u;
    uint8_t parameter_widths[APEX_ANDROID_DEX_VM_MAX_REGISTERS];
    uint32_t argument_cursor = 0u, register_cursor;
    ApexAndroidArtStatus result = APEX_ANDROID_ART_ERR_VM;

    if (out_result != NULL) memset(out_result, 0, sizeof(*out_result));
    if (session == NULL || session->image == NULL ||
        session->image->data == NULL || out_result == NULL ||
        (arguments == NULL && argument_count != 0u))
        return APEX_ANDROID_ART_ERR_ARGUMENT;
    if (session->current_depth >= session->max_depth) {
        out_result->status = APEX_ANDROID_ART_ERR_RECURSION;
        return out_result->status;
    }
    if (session->budget_remaining == 0u) {
        out_result->status = APEX_ANDROID_ART_ERR_BUDGET;
        return out_result->status;
    }

    dex_status = apex_android_dex_find_method_by_index(
        session->image->data, session->image->size, method_idx, &method);
    if (dex_status != APEX_ANDROID_DEX_OK) {
        out_result->status = APEX_ANDROID_ART_ERR_METHOD;
        return out_result->status;
    }
    if (method.code_offset == 0u) {
        out_result->status = APEX_ANDROID_ART_ERR_NATIVE_OR_ABSTRACT;
        return out_result->status;
    }
    vm_status = apex_android_dex_code_item_inspect(
        session->image->data, session->image->size, method.code_offset, &code);
    if (vm_status != APEX_ANDROID_DEX_VM_OK) {
        out_result->status = APEX_ANDROID_ART_ERR_VM;
        return out_result->status;
    }
    if (!art_get_parameter_widths(session->image, &method,
            parameter_widths, APEX_ANDROID_DEX_VM_MAX_REGISTERS,
            &parameter_count, &parameter_words)) {
        out_result->status = APEX_ANDROID_ART_ERR_UNSUPPORTED;
        return out_result->status;
    }
    if ((method.access_flags & 0x8u) == 0u) ++parameter_words; /* this */
    if (argument_count != code.ins_size ||
        argument_count != parameter_words) {
        out_result->status = APEX_ANDROID_ART_ERR_ARGUMENT_WORDS;
        return out_result->status;
    }
    if (code.tries_size != 0u) {
        out_result->status = APEX_ANDROID_ART_ERR_UNSUPPORTED;
        return out_result->status;
    }

    registers = (uint32_t *)calloc(code.registers_size == 0u ? 1u :
                                   code.registers_size, sizeof(uint32_t));
    wide_registers = (uint64_t *)calloc(code.registers_size == 0u ? 1u :
                                        code.registers_size, sizeof(uint64_t));
    code_units = (uint16_t *)malloc((size_t)code.insns_size * sizeof(uint16_t));
    if (registers == NULL || wide_registers == NULL || code_units == NULL) {
        result = APEX_ANDROID_ART_ERR_VM;
        goto cleanup;
    }
    register_cursor = (uint32_t)code.registers_size - argument_count;
    if ((method.access_flags & 0x8u) == 0u) {
        registers[register_cursor] = arguments[argument_cursor++];
        ++register_cursor;
    }
    for (i = 0u; i < parameter_count; ++i) {
        uint32_t reg = register_cursor;
        registers[reg] = arguments[argument_cursor++];
        if (parameter_widths[i] == 2u) {
            registers[reg + 1u] = arguments[argument_cursor];
            wide_registers[reg] = (uint64_t)arguments[argument_cursor - 1u] |
                ((uint64_t)arguments[argument_cursor] << 32);
            ++argument_cursor;
            register_cursor += 2u;
        } else {
            register_cursor += 1u;
        }
    }
    for (i = 0u; i < code.insns_size; ++i)
        code_units[i] = art_read_u16(code.insns_data + (size_t)i * 2u);

    memset(&config, 0, sizeof(config));
    config.code_units = code_units;
    config.code_unit_count = code.insns_size;
    config.registers = registers;
    config.wide_registers = wide_registers;
    config.register_count = code.registers_size;
    config.instruction_budget = session->budget_remaining;
    config.invoke_callback = art_invoke;
    config.invoke_user_data = session;
    config.shared_budget_remaining = &session->budget_remaining;
    config.object_callback = art_object_operation;
    config.object_user_data = session;

    ++session->current_depth;
    vm_status = apex_android_dex_vm_execute(&config, &vm_result);
    --session->current_depth;
    session->instructions_executed += vm_result.instructions_executed;

    if (vm_status != APEX_ANDROID_DEX_VM_OK) {
        result = vm_status == APEX_ANDROID_DEX_VM_ERR_BUDGET ?
            APEX_ANDROID_ART_ERR_BUDGET : APEX_ANDROID_ART_ERR_VM;
        goto cleanup;
    }
    out_result->return_value = vm_result.return_value;
    out_result->return_value_wide = vm_result.return_value_wide;
    out_result->returned = vm_result.returned;
    out_result->return_is_void = vm_result.return_is_void;
    out_result->return_is_wide = vm_result.return_is_wide;
    out_result->instructions_executed = session->instructions_executed;
    result = APEX_ANDROID_ART_OK;

cleanup:
    free(code_units);
    free(registers);
    free(wide_registers);
    out_result->status = result;
    session->status = result;
    return result;
}

ApexAndroidArtStatus apex_android_art_execute_method(
    ApexAndroidArtSession *session, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    ApexAndroidArtResult *out_result) {
    if (session == NULL) return APEX_ANDROID_ART_ERR_ARGUMENT;
    session->instructions_executed = 0u;
    session->budget_remaining = session->instruction_budget;
    session->current_depth = 0u;
    return art_execute_internal(session, method_idx, arguments,
                                argument_count, out_result);
}

const char *apex_android_art_status_string(ApexAndroidArtStatus status) {
    switch (status) {
        case APEX_ANDROID_ART_OK: return "ok";
        case APEX_ANDROID_ART_ERR_ARGUMENT: return "invalid ART session argument";
        case APEX_ANDROID_ART_ERR_METHOD: return "DEX method could not be resolved";
        case APEX_ANDROID_ART_ERR_NATIVE_OR_ABSTRACT: return "method has no DEX code";
        case APEX_ANDROID_ART_ERR_ARGUMENT_WORDS: return "DEX invoke argument word count mismatch";
        case APEX_ANDROID_ART_ERR_RECURSION: return "DEX call stack depth limit reached";
        case APEX_ANDROID_ART_ERR_BUDGET: return "DEX instruction budget exhausted";
        case APEX_ANDROID_ART_ERR_VM: return "DEX virtual machine execution failed";
        case APEX_ANDROID_ART_ERR_UNSUPPORTED: return "DEX exception or unsupported runtime feature";
        default: return "unknown ART execution status";
    }
}
