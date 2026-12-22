#ifndef APEX_ANDROID_ART_HEAP_H
#define APEX_ANDROID_ART_HEAP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_ART_HEAP_MAX_OBJECTS 4096u
#define APEX_ANDROID_ART_HEAP_MAX_FIELDS 256u
#define APEX_ANDROID_ART_HEAP_MAX_ARRAY_LENGTH 65536u
#define APEX_ANDROID_ART_HEAP_MAX_CLASSES 4096u

typedef enum {
    APEX_ANDROID_ART_HEAP_OK = 0,
    APEX_ANDROID_ART_HEAP_ERR_ARGUMENT = -1920,
    APEX_ANDROID_ART_HEAP_ERR_LIMIT = -1921,
    APEX_ANDROID_ART_HEAP_ERR_HANDLE = -1922,
    APEX_ANDROID_ART_HEAP_ERR_FIELD = -1923,
    APEX_ANDROID_ART_HEAP_ERR_ARRAY = -1924,
    APEX_ANDROID_ART_HEAP_ERR_CLASS_STATE = -1925,
    APEX_ANDROID_ART_HEAP_ERR_MEMORY = -1926
} ApexAndroidArtHeapStatus;

typedef enum {
    APEX_ANDROID_CLASS_UNINITIALIZED = 0,
    APEX_ANDROID_CLASS_INITIALIZING = 1,
    APEX_ANDROID_CLASS_INITIALIZED = 2,
    APEX_ANDROID_CLASS_FAILED = 3
} ApexAndroidClassInitState;

typedef struct {
    uint32_t field_idx;
    uint64_t value;
    uint8_t occupied;
    uint8_t reserved[3];
} ApexAndroidArtFieldSlot;

typedef struct {
    uint32_t class_idx;
    uint32_t field_count;
    ApexAndroidArtFieldSlot *fields;
    uint64_t *elements;
    uint32_t array_length;
    uint32_t component_type_idx;
    uint8_t is_array;
    uint8_t occupied;
    uint8_t reserved[2];
} ApexAndroidArtHeapObject;

typedef struct {
    uint32_t class_idx;
    uint32_t field_count;
    ApexAndroidArtFieldSlot *fields;
    uint8_t state;
    uint8_t occupied;
    uint8_t reserved[2];
} ApexAndroidArtClassState;

typedef struct {
    ApexAndroidArtHeapObject *objects;
    ApexAndroidArtClassState *classes;
    uint32_t object_capacity;
    uint32_t object_count;
    uint32_t class_capacity;
    uint32_t class_count;
} ApexAndroidArtHeap;

void apex_android_art_heap_init(ApexAndroidArtHeap *heap);
void apex_android_art_heap_reset(ApexAndroidArtHeap *heap);
ApexAndroidArtHeapStatus apex_android_art_heap_alloc_object(
    ApexAndroidArtHeap *heap, uint32_t class_idx, uint32_t field_capacity,
    uint32_t *out_handle);
ApexAndroidArtHeapStatus apex_android_art_heap_alloc_array(
    ApexAndroidArtHeap *heap, uint32_t array_class_idx,
    uint32_t component_type_idx, uint32_t length, uint32_t *out_handle);
ApexAndroidArtHeapStatus apex_android_art_heap_get_field(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t field_idx,
    uint32_t *out_value);
ApexAndroidArtHeapStatus apex_android_art_heap_set_field(
    ApexAndroidArtHeap *heap, uint32_t handle, uint32_t field_idx,
    uint32_t value);
ApexAndroidArtHeapStatus apex_android_art_heap_get_field_wide(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t field_idx,
    uint64_t *out_value);
ApexAndroidArtHeapStatus apex_android_art_heap_set_field_wide(
    ApexAndroidArtHeap *heap, uint32_t handle, uint32_t field_idx,
    uint64_t value);
ApexAndroidArtHeapStatus apex_android_art_heap_array_length(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t *out_length);
ApexAndroidArtHeapStatus apex_android_art_heap_array_get(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t index,
    uint32_t *out_value);
ApexAndroidArtHeapStatus apex_android_art_heap_array_set(
    ApexAndroidArtHeap *heap, uint32_t handle, uint32_t index,
    uint32_t value);
ApexAndroidArtHeapStatus apex_android_art_heap_array_get_wide(
    const ApexAndroidArtHeap *heap, uint32_t handle, uint32_t index,
    uint64_t *out_value);
ApexAndroidArtHeapStatus apex_android_art_heap_array_set_wide(
    ApexAndroidArtHeap *heap, uint32_t handle, uint32_t index,
    uint64_t value);
ApexAndroidArtHeapStatus apex_android_art_heap_get_static_field_wide(
    const ApexAndroidArtHeap *heap, uint32_t class_idx, uint32_t field_idx,
    uint64_t *out_value);
ApexAndroidArtHeapStatus apex_android_art_heap_set_static_field_wide(
    ApexAndroidArtHeap *heap, uint32_t class_idx, uint32_t field_idx,
    uint64_t value);
ApexAndroidArtHeapStatus apex_android_art_heap_class_begin_init(
    ApexAndroidArtHeap *heap, uint32_t class_idx);
ApexAndroidArtHeapStatus apex_android_art_heap_class_finish_init(
    ApexAndroidArtHeap *heap, uint32_t class_idx, int success);
ApexAndroidArtHeapStatus apex_android_art_heap_class_state(
    const ApexAndroidArtHeap *heap, uint32_t class_idx,
    ApexAndroidClassInitState *out_state);
const char *apex_android_art_heap_status_string(ApexAndroidArtHeapStatus status);

#ifdef __cplusplus
}
#endif
#endif
