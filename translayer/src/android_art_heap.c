#include "android_art_heap.h"

#include <stdlib.h>
#include <string.h>

static ApexAndroidArtHeapObject *heap_object(ApexAndroidArtHeap *heap,
                                              uint32_t handle) {
    ApexAndroidArtHeapObject *object;
    if (heap == NULL || handle == 0u || handle > heap->object_capacity ||
        heap->objects == NULL) return NULL;
    object = &heap->objects[handle - 1u];
    return object->occupied ? object : NULL;
}

static const ApexAndroidArtHeapObject *heap_object_const(
    const ApexAndroidArtHeap *heap, uint32_t handle) {
    const ApexAndroidArtHeapObject *object;
    if (heap == NULL || handle == 0u || handle > heap->object_capacity ||
        heap->objects == NULL) return NULL;
    object = &heap->objects[handle - 1u];
    return object->occupied ? object : NULL;
}

static ApexAndroidArtClassState *heap_class(ApexAndroidArtHeap *heap,
                                             uint32_t class_idx,
                                             int create) {
    uint32_t i, free_slot = UINT32_MAX;
    if (heap == NULL || heap->classes == NULL) return NULL;
    for (i = 0u; i < heap->class_capacity; ++i) {
        if (heap->classes[i].occupied &&
            heap->classes[i].class_idx == class_idx) return &heap->classes[i];
        if (!heap->classes[i].occupied && free_slot == UINT32_MAX)
            free_slot = i;
    }
    if (!create || free_slot == UINT32_MAX) return NULL;
    memset(&heap->classes[free_slot], 0, sizeof(heap->classes[free_slot]));
    heap->classes[free_slot].class_idx = class_idx;
    heap->classes[free_slot].state = APEX_ANDROID_CLASS_UNINITIALIZED;
    heap->classes[free_slot].occupied = 1u;
    ++heap->class_count;
    return &heap->classes[free_slot];
}

static const ApexAndroidArtClassState *heap_class_const(
    const ApexAndroidArtHeap *heap, uint32_t class_idx) {
    uint32_t i;
    if (heap == NULL || heap->classes == NULL) return NULL;
    for (i = 0u; i < heap->class_capacity; ++i)
        if (heap->classes[i].occupied &&
            heap->classes[i].class_idx == class_idx) return &heap->classes[i];
    return NULL;
}

void apex_android_art_heap_init(ApexAndroidArtHeap *heap) {
    if (heap == NULL) return;
    memset(heap, 0, sizeof(*heap));
    heap->object_capacity = APEX_ANDROID_ART_HEAP_MAX_OBJECTS;
    heap->class_capacity = APEX_ANDROID_ART_HEAP_MAX_CLASSES;
    heap->objects = (ApexAndroidArtHeapObject *)calloc(
        heap->object_capacity, sizeof(*heap->objects));
    heap->classes = (ApexAndroidArtClassState *)calloc(
        heap->class_capacity, sizeof(*heap->classes));
    if (heap->objects == NULL || heap->classes == NULL) {
        free(heap->objects);
        free(heap->classes);
        memset(heap, 0, sizeof(*heap));
    }
}

void apex_android_art_heap_reset(ApexAndroidArtHeap *heap) {
    uint32_t i;
    if (heap == NULL) return;
    if (heap->objects != NULL) {
        for (i = 0u; i < heap->object_capacity; ++i) {
            free(heap->objects[i].fields);
            free(heap->objects[i].elements);
        }
    }
    if (heap->classes != NULL) {
        for (i = 0u; i < heap->class_capacity; ++i)
            free(heap->classes[i].fields);
    }
    free(heap->objects);
    free(heap->classes);
    memset(heap, 0, sizeof(*heap));
}

static ApexAndroidArtHeapStatus reserve_object(ApexAndroidArtHeap *heap,
                                                uint32_t *out_handle,
                                                ApexAndroidArtHeapObject **out) {
    uint32_t i;
    if (heap == NULL || out_handle == NULL || out == NULL ||
        heap->objects == NULL) return APEX_ANDROID_ART_HEAP_ERR_ARGUMENT;
    for (i = 0u; i < heap->object_capacity; ++i) {
        if (!heap->objects[i].occupied) {
            memset(&heap->objects[i], 0, sizeof(heap->objects[i]));
            heap->objects[i].occupied = 1u;
            ++heap->object_count;
            *out_handle = i + 1u;
            *out = &heap->objects[i];
            return APEX_ANDROID_ART_HEAP_OK;
        }
    }
    return APEX_ANDROID_ART_HEAP_ERR_LIMIT;
}

ApexAndroidArtHeapStatus apex_android_art_heap_alloc_object(
    ApexAndroidArtHeap *heap, uint32_t class_idx, uint32_t field_capacity,
    uint32_t *out_handle) {
    ApexAndroidArtHeapObject *object;
    ApexAndroidArtHeapStatus status;
    if (out_handle != NULL) *out_handle = 0u;
    if (heap == NULL || out_handle == NULL ||
        field_capacity > APEX_ANDROID_ART_HEAP_MAX_FIELDS)
        return APEX_ANDROID_ART_HEAP_ERR_ARGUMENT;
    status = reserve_object(heap, out_handle, &object);
    if (status != APEX_ANDROID_ART_HEAP_OK) return status;
    if (field_capacity != 0u) {
        object->fields = (ApexAndroidArtFieldSlot *)calloc(
            field_capacity, sizeof(*object->fields));
        if (object->fields == NULL) {
            object->occupied = 0u;
            --heap->object_count;
            *out_handle = 0u;
            return APEX_ANDROID_ART_HEAP_ERR_MEMORY;
        }
    }
    object->class_idx = class_idx;
    object->field_count = field_capacity;
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_alloc_array(
    ApexAndroidArtHeap *heap, uint32_t array_class_idx,
    uint32_t component_type_idx, uint32_t length, uint32_t *out_handle) {
    ApexAndroidArtHeapObject *object;
    ApexAndroidArtHeapStatus status;
    if (out_handle != NULL) *out_handle = 0u;
    if (heap == NULL || out_handle == NULL ||
        length > APEX_ANDROID_ART_HEAP_MAX_ARRAY_LENGTH)
        return APEX_ANDROID_ART_HEAP_ERR_ARGUMENT;
    status = reserve_object(heap, out_handle, &object);
    if (status != APEX_ANDROID_ART_HEAP_OK) return status;
    if (length != 0u) {
        object->elements = (uint64_t *)calloc(length, sizeof(uint64_t));
        if (object->elements == NULL) {
            object->occupied = 0u;
            --heap->object_count;
            *out_handle = 0u;
            return APEX_ANDROID_ART_HEAP_ERR_MEMORY;
        }
    }
    object->class_idx = array_class_idx;
    object->component_type_idx = component_type_idx;
    object->array_length = length;
    object->is_array = 1u;
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_get_field_wide(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t field_idx,
    uint64_t *out_value) {
    const ApexAndroidArtHeapObject *object = heap_object_const(heap, handle);
    uint32_t i;
    if (out_value != NULL) *out_value = 0u;
    if (object == NULL || out_value == NULL)
        return APEX_ANDROID_ART_HEAP_ERR_HANDLE;
    if (object->is_array) return APEX_ANDROID_ART_HEAP_ERR_FIELD;
    for (i = 0u; i < object->field_count; ++i)
        if (object->fields[i].occupied &&
            object->fields[i].field_idx == field_idx) {
            *out_value = object->fields[i].value;
            return APEX_ANDROID_ART_HEAP_OK;
        }
    return APEX_ANDROID_ART_HEAP_ERR_FIELD;
}

ApexAndroidArtHeapStatus apex_android_art_heap_get_field(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t field_idx,
    uint32_t *out_value) {
    uint64_t value = 0u;
    ApexAndroidArtHeapStatus status;
    if (out_value != NULL) *out_value = 0u;
    if (out_value == NULL) return APEX_ANDROID_ART_HEAP_ERR_ARGUMENT;
    status = apex_android_art_heap_get_field_wide(heap, handle, field_idx,
                                                  &value);
    if (status == APEX_ANDROID_ART_HEAP_OK) *out_value = (uint32_t)value;
    return status;
}

ApexAndroidArtHeapStatus apex_android_art_heap_set_field_wide(
    ApexAndroidArtHeap *heap, uint32_t handle, uint32_t field_idx,
    uint64_t value) {
    ApexAndroidArtHeapObject *object = heap_object(heap, handle);
    uint32_t i, free_slot = UINT32_MAX;
    if (object == NULL) return APEX_ANDROID_ART_HEAP_ERR_HANDLE;
    if (object->is_array) return APEX_ANDROID_ART_HEAP_ERR_FIELD;
    for (i = 0u; i < object->field_count; ++i) {
        if (object->fields[i].occupied &&
            object->fields[i].field_idx == field_idx) {
            object->fields[i].value = value;
            return APEX_ANDROID_ART_HEAP_OK;
        }
        if (!object->fields[i].occupied && free_slot == UINT32_MAX)
            free_slot = i;
    }
    if (free_slot == UINT32_MAX) return APEX_ANDROID_ART_HEAP_ERR_LIMIT;
    object->fields[free_slot].field_idx = field_idx;
    object->fields[free_slot].value = value;
    object->fields[free_slot].occupied = 1u;
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_set_field(
    ApexAndroidArtHeap *heap, uint32_t handle, uint32_t field_idx,
    uint32_t value) {
    return apex_android_art_heap_set_field_wide(heap, handle, field_idx,
                                                (uint64_t)value);
}

ApexAndroidArtHeapStatus apex_android_art_heap_array_length(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t *out_length) {
    const ApexAndroidArtHeapObject *object = heap_object_const(heap, handle);
    if (out_length != NULL) *out_length = 0u;
    if (object == NULL || out_length == NULL)
        return APEX_ANDROID_ART_HEAP_ERR_HANDLE;
    if (!object->is_array) return APEX_ANDROID_ART_HEAP_ERR_ARRAY;
    *out_length = object->array_length;
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_array_get_wide(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t index,
    uint64_t *out_value) {
    const ApexAndroidArtHeapObject *object = heap_object_const(heap, handle);
    if (out_value != NULL) *out_value = 0u;
    if (object == NULL || out_value == NULL)
        return APEX_ANDROID_ART_HEAP_ERR_HANDLE;
    if (!object->is_array || index >= object->array_length)
        return APEX_ANDROID_ART_HEAP_ERR_ARRAY;
    *out_value = object->elements[index];
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_array_get(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t index,
    uint32_t *out_value) {
    uint64_t value = 0u;
    ApexAndroidArtHeapStatus status;
    if (out_value != NULL) *out_value = 0u;
    if (out_value == NULL) return APEX_ANDROID_ART_HEAP_ERR_ARGUMENT;
    status = apex_android_art_heap_array_get_wide(heap, handle, index, &value);
    if (status == APEX_ANDROID_ART_HEAP_OK) *out_value = (uint32_t)value;
    return status;
}

ApexAndroidArtHeapStatus apex_android_art_heap_array_set_wide(
    ApexAndroidArtHeap *heap, uint32_t handle, uint32_t index,
    uint64_t value) {
    ApexAndroidArtHeapObject *object = heap_object(heap, handle);
    if (object == NULL) return APEX_ANDROID_ART_HEAP_ERR_HANDLE;
    if (!object->is_array || index >= object->array_length)
        return APEX_ANDROID_ART_HEAP_ERR_ARRAY;
    object->elements[index] = value;
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_array_set(
    ApexAndroidArtHeap *heap, uint32_t handle, uint32_t index,
    uint32_t value) {
    return apex_android_art_heap_array_set_wide(heap, handle, index, (uint64_t)value);
}

ApexAndroidArtHeapStatus apex_android_art_heap_get_static_field_wide(
    const ApexAndroidArtHeap *heap, uint32_t class_idx, uint32_t field_idx,
    uint64_t *out_value) {
    const ApexAndroidArtClassState *entry;
    uint32_t i;
    if (out_value != NULL) *out_value = 0u;
    if (heap == NULL || out_value == NULL)
        return APEX_ANDROID_ART_HEAP_ERR_ARGUMENT;
    entry = heap_class_const(heap, class_idx);
    if (entry == NULL || entry->fields == NULL)
        return APEX_ANDROID_ART_HEAP_ERR_FIELD;
    for (i = 0u; i < entry->field_count; ++i) {
        if (entry->fields[i].occupied &&
            entry->fields[i].field_idx == field_idx) {
            *out_value = entry->fields[i].value;
            return APEX_ANDROID_ART_HEAP_OK;
        }
    }
    return APEX_ANDROID_ART_HEAP_ERR_FIELD;
}

ApexAndroidArtHeapStatus apex_android_art_heap_set_static_field_wide(
    ApexAndroidArtHeap *heap, uint32_t class_idx, uint32_t field_idx,
    uint64_t value) {
    ApexAndroidArtClassState *entry = heap_class(heap, class_idx, 1);
    uint32_t i, free_slot = UINT32_MAX;
    if (entry == NULL) return APEX_ANDROID_ART_HEAP_ERR_LIMIT;
    if (entry->fields == NULL) {
        entry->fields = (ApexAndroidArtFieldSlot *)calloc(
            APEX_ANDROID_ART_HEAP_MAX_FIELDS, sizeof(*entry->fields));
        if (entry->fields == NULL) return APEX_ANDROID_ART_HEAP_ERR_MEMORY;
        entry->field_count = APEX_ANDROID_ART_HEAP_MAX_FIELDS;
    }
    for (i = 0u; i < entry->field_count; ++i) {
        if (entry->fields[i].occupied &&
            entry->fields[i].field_idx == field_idx) {
            entry->fields[i].value = value;
            return APEX_ANDROID_ART_HEAP_OK;
        }
        if (!entry->fields[i].occupied && free_slot == UINT32_MAX)
            free_slot = i;
    }
    if (free_slot == UINT32_MAX) return APEX_ANDROID_ART_HEAP_ERR_LIMIT;
    entry->fields[free_slot].field_idx = field_idx;
    entry->fields[free_slot].value = value;
    entry->fields[free_slot].occupied = 1u;
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_class_begin_init(
    ApexAndroidArtHeap *heap, uint32_t class_idx) {
    ApexAndroidArtClassState *entry = heap_class(heap, class_idx, 1);
    if (entry == NULL) return APEX_ANDROID_ART_HEAP_ERR_LIMIT;
    if (entry->state != APEX_ANDROID_CLASS_UNINITIALIZED)
        return APEX_ANDROID_ART_HEAP_ERR_CLASS_STATE;
    entry->state = APEX_ANDROID_CLASS_INITIALIZING;
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_class_finish_init(
    ApexAndroidArtHeap *heap, uint32_t class_idx, int success) {
    ApexAndroidArtClassState *entry = heap_class(heap, class_idx, 0);
    if (entry == NULL || entry->state != APEX_ANDROID_CLASS_INITIALIZING)
        return APEX_ANDROID_ART_HEAP_ERR_CLASS_STATE;
    entry->state = success ? APEX_ANDROID_CLASS_INITIALIZED :
                             APEX_ANDROID_CLASS_FAILED;
    return APEX_ANDROID_ART_HEAP_OK;
}

ApexAndroidArtHeapStatus apex_android_art_heap_class_state(
    const ApexAndroidArtHeap *heap, uint32_t class_idx,
    ApexAndroidClassInitState *out_state) {
    const ApexAndroidArtClassState *entry;
    if (heap == NULL || out_state == NULL)
        return APEX_ANDROID_ART_HEAP_ERR_ARGUMENT;
    entry = heap_class_const(heap, class_idx);
    *out_state = entry == NULL ? APEX_ANDROID_CLASS_UNINITIALIZED :
                 (ApexAndroidClassInitState)entry->state;
    return APEX_ANDROID_ART_HEAP_OK;
}

const char *apex_android_art_heap_status_string(ApexAndroidArtHeapStatus status) {
    switch (status) {
        case APEX_ANDROID_ART_HEAP_OK: return "ok";
        case APEX_ANDROID_ART_HEAP_ERR_ARGUMENT: return "invalid heap argument";
        case APEX_ANDROID_ART_HEAP_ERR_LIMIT: return "heap capacity limit reached";
        case APEX_ANDROID_ART_HEAP_ERR_HANDLE: return "invalid object handle";
        case APEX_ANDROID_ART_HEAP_ERR_FIELD: return "invalid object field";
        case APEX_ANDROID_ART_HEAP_ERR_ARRAY: return "invalid array or index";
        case APEX_ANDROID_ART_HEAP_ERR_CLASS_STATE: return "invalid class initialization transition";
        case APEX_ANDROID_ART_HEAP_ERR_MEMORY: return "heap allocation failed";
        default: return "unknown heap status";
    }
}
