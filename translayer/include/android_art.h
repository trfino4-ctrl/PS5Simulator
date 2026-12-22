#ifndef APEX_ANDROID_ART_H
#define APEX_ANDROID_ART_H

#include "android_dex.h"
#include "android_dex_vm.h"
#include "android_art_heap.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_ART_DEFAULT_BUDGET 1000000u
#define APEX_ANDROID_ART_MAX_DEPTH 64u

typedef enum {
    APEX_ANDROID_ART_OK = 0,
    APEX_ANDROID_ART_ERR_ARGUMENT = -1900,
    APEX_ANDROID_ART_ERR_METHOD = -1901,
    APEX_ANDROID_ART_ERR_NATIVE_OR_ABSTRACT = -1902,
    APEX_ANDROID_ART_ERR_ARGUMENT_WORDS = -1903,
    APEX_ANDROID_ART_ERR_RECURSION = -1904,
    APEX_ANDROID_ART_ERR_BUDGET = -1905,
    APEX_ANDROID_ART_ERR_VM = -1906,
    APEX_ANDROID_ART_ERR_UNSUPPORTED = -1907
} ApexAndroidArtStatus;

/*
 * Bounded, same-DEX Dalvik method engine. The DEX image is borrowed and must
 * remain alive for the entire session. This is an interpreter milestone, not
 * a complete Android ART replacement: framework/JNI/native dispatch, object
 * allocation, exceptions, class initialization, floating values and
 * cross-DEX resolution are intentionally not emulated.
 */
typedef struct {
    const ApexAndroidDexImage *image;
    ApexAndroidDexInfo dex_info;
    /* Borrowed bounded object heap; must outlive the ART session. */
    ApexAndroidArtHeap *heap;
    uint32_t instruction_budget;
    uint32_t budget_remaining;
    uint32_t instructions_executed;
    uint32_t max_depth;
    uint32_t current_depth;
    ApexAndroidArtStatus status;
} ApexAndroidArtSession;

typedef struct {
    ApexAndroidArtStatus status;
    uint32_t return_value;
    uint64_t return_value_wide;
    uint32_t instructions_executed;
    uint8_t returned;
    uint8_t return_is_void;
    uint8_t return_is_wide;
    uint8_t reserved[2];
} ApexAndroidArtResult;

ApexAndroidArtStatus apex_android_art_session_init(
    ApexAndroidArtSession *session, const ApexAndroidDexImage *image,
    uint32_t instruction_budget, uint32_t max_depth);

/* Bind a caller-owned ART heap for object, array and instance-field opcodes. */
ApexAndroidArtStatus apex_android_art_session_bind_heap(
    ApexAndroidArtSession *session, ApexAndroidArtHeap *heap);

/* Execute a DEX method by method_id index, supplying 32-bit argument words. */
ApexAndroidArtStatus apex_android_art_execute_method(
    ApexAndroidArtSession *session, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    ApexAndroidArtResult *out_result);

const char *apex_android_art_status_string(ApexAndroidArtStatus status);

#ifdef __cplusplus
}
#endif
#endif
