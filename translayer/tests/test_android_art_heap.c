#include "android_art_heap.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static void test_object_fields(void) {
    ApexAndroidArtHeap heap;
    uint32_t handle = 0u, value = 0u;
    apex_android_art_heap_init(&heap);
    assert(heap.objects != NULL && heap.classes != NULL);
    assert(apex_android_art_heap_alloc_object(&heap, 17u, 3u, &handle) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(handle != 0u);
    assert(apex_android_art_heap_set_field(&heap, handle, 9u, 0x1234u) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_get_field(&heap, handle, 9u, &value) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(value == 0x1234u);
    assert(apex_android_art_heap_set_field(&heap, handle, 9u, 0x5678u) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_get_field(&heap, handle, 9u, &value) ==
           APEX_ANDROID_ART_HEAP_OK && value == 0x5678u);
    assert(apex_android_art_heap_get_field(&heap, handle, 10u, &value) ==
           APEX_ANDROID_ART_HEAP_ERR_FIELD);
    assert(apex_android_art_heap_set_field(&heap, handle, 11u, 1u) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_set_field(&heap, handle, 12u, 2u) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_set_field(&heap, handle, 13u, 3u) ==
           APEX_ANDROID_ART_HEAP_ERR_LIMIT);
    assert(apex_android_art_heap_set_field_wide(
        &heap, handle, 9u, UINT64_C(0x123456789abcdef0)) ==
        APEX_ANDROID_ART_HEAP_OK);
    {
        uint64_t wide_value = 0u;
        assert(apex_android_art_heap_get_field_wide(
            &heap, handle, 9u, &wide_value) == APEX_ANDROID_ART_HEAP_OK);
        assert(wide_value == UINT64_C(0x123456789abcdef0));
    }
    apex_android_art_heap_reset(&heap);
    assert(heap.objects == NULL && heap.classes == NULL);
}

static void test_arrays_and_bounds(void) {
    ApexAndroidArtHeap heap;
    uint32_t handle = 0u, value = 0u;
    apex_android_art_heap_init(&heap);
    {
        uint32_t length = 0u;
        assert(apex_android_art_heap_alloc_array(&heap, 21u, 4u, 4u, &handle) ==
               APEX_ANDROID_ART_HEAP_OK);
        assert(apex_android_art_heap_array_length(&heap, handle, &length) ==
               APEX_ANDROID_ART_HEAP_OK && length == 4u);
        assert(apex_android_art_heap_array_length(&heap, 99u, &length) ==
               APEX_ANDROID_ART_HEAP_ERR_HANDLE && length == 0u);
    }
    assert(apex_android_art_heap_array_set(&heap, handle, 2u, 77u) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_array_get(&heap, handle, 2u, &value) ==
           APEX_ANDROID_ART_HEAP_OK && value == 77u);
    assert(apex_android_art_heap_array_get(&heap, handle, 4u, &value) ==
           APEX_ANDROID_ART_HEAP_ERR_ARRAY);
    assert(apex_android_art_heap_array_set_wide(&heap, handle, 3u,
           UINT64_C(0xfedcba9876543210)) == APEX_ANDROID_ART_HEAP_OK);
    {
        uint64_t wide_value = 0u;
        assert(apex_android_art_heap_array_get_wide(&heap, handle, 3u,
               &wide_value) == APEX_ANDROID_ART_HEAP_OK);
        assert(wide_value == UINT64_C(0xfedcba9876543210));
    }
    assert(apex_android_art_heap_get_field(&heap, handle, 1u, &value) ==
           APEX_ANDROID_ART_HEAP_ERR_FIELD);
    assert(apex_android_art_heap_alloc_array(&heap, 21u, 4u,
           APEX_ANDROID_ART_HEAP_MAX_ARRAY_LENGTH + 1u, &value) ==
           APEX_ANDROID_ART_HEAP_ERR_ARGUMENT);
    apex_android_art_heap_reset(&heap);
}

static void test_static_fields_are_class_scoped_and_wide(void) {
    ApexAndroidArtHeap heap;
    uint64_t value = 0u;
    apex_android_art_heap_init(&heap);
    assert(heap.objects != NULL && heap.classes != NULL);
    assert(apex_android_art_heap_get_static_field_wide(
        &heap, 7u, 3u, &value) == APEX_ANDROID_ART_HEAP_ERR_FIELD);
    assert(value == 0u);
    assert(apex_android_art_heap_set_static_field_wide(
        &heap, 7u, 3u, UINT64_C(0x123456789abcdef0)) ==
        APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_get_static_field_wide(
        &heap, 7u, 3u, &value) == APEX_ANDROID_ART_HEAP_OK);
    assert(value == UINT64_C(0x123456789abcdef0));
    assert(apex_android_art_heap_get_static_field_wide(
        &heap, 8u, 3u, &value) == APEX_ANDROID_ART_HEAP_ERR_FIELD);
    assert(apex_android_art_heap_set_static_field_wide(
        &heap, 7u, 3u, UINT64_C(0xfedcba9876543210)) ==
        APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_get_static_field_wide(
        &heap, 7u, 3u, &value) == APEX_ANDROID_ART_HEAP_OK);
    assert(value == UINT64_C(0xfedcba9876543210));
    apex_android_art_heap_reset(&heap);
}

static void test_class_initialization_transitions(void) {
    ApexAndroidArtHeap heap;
    ApexAndroidClassInitState state;
    apex_android_art_heap_init(&heap);
    assert(apex_android_art_heap_class_state(&heap, 33u, &state) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(state == APEX_ANDROID_CLASS_UNINITIALIZED);
    assert(apex_android_art_heap_class_begin_init(&heap, 33u) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_class_begin_init(&heap, 33u) ==
           APEX_ANDROID_ART_HEAP_ERR_CLASS_STATE);
    assert(apex_android_art_heap_class_finish_init(&heap, 33u, 1) ==
           APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_class_state(&heap, 33u, &state) ==
           APEX_ANDROID_ART_HEAP_OK &&
           state == APEX_ANDROID_CLASS_INITIALIZED);
    assert(apex_android_art_heap_class_finish_init(&heap, 33u, 1) ==
           APEX_ANDROID_ART_HEAP_ERR_CLASS_STATE);
    apex_android_art_heap_reset(&heap);
}

int main(void) {
    test_object_fields();
    test_arrays_and_bounds();
    test_class_initialization_transitions();
    test_static_fields_are_class_scoped_and_wide();
    puts("Android ART heap tests passed");
    return 0;
}
