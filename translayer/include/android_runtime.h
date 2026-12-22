#ifndef APEX_ANDROID_RUNTIME_H
#define APEX_ANDROID_RUNTIME_H

#include "android_jni.h"
#include "android_manifest.h"
#include "android_properties.h"
#include "android_log.h"
#include "android_assets.h"
#include "apex_controls.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_PACKAGE_NAME_CAPACITY 128u

typedef enum {
    APEX_ANDROID_OK = 0,
    APEX_ANDROID_ERR_ARGUMENT = -500,
    APEX_ANDROID_ERR_METADATA = -501,
    APEX_ANDROID_ERR_STATE = -502,
    APEX_ANDROID_ERR_NATIVE_LOAD = -503
} ApexAndroidStatus;

typedef enum {
    APEX_ANDROID_STATE_UNINITIALIZED = 0,
    APEX_ANDROID_STATE_CONFIGURED,
    APEX_ANDROID_STATE_NATIVE_LOADING,
    APEX_ANDROID_STATE_NATIVE_READY,
    APEX_ANDROID_STATE_CREATED,
    APEX_ANDROID_STATE_STARTED,
    APEX_ANDROID_STATE_RESUMED,
    APEX_ANDROID_STATE_PAUSED,
    APEX_ANDROID_STATE_STOPPED,
    APEX_ANDROID_STATE_DESTROYED,
    APEX_ANDROID_STATE_FAILED
} ApexAndroidRuntimeState;

typedef enum {
    APEX_ANDROID_EVENT_CREATE = 0,
    APEX_ANDROID_EVENT_START,
    APEX_ANDROID_EVENT_RESUME,
    APEX_ANDROID_EVENT_PAUSE,
    APEX_ANDROID_EVENT_STOP,
    APEX_ANDROID_EVENT_DESTROY
} ApexAndroidLifecycleEvent;

typedef struct {
    const char *package_name;
    uint32_t min_sdk;
    uint32_t target_sdk;
} ApexAndroidRuntimeConfig;

/*
 * Long-lived per-game session state. The embedded JNI registry should remain
 * alive while the guest library is loaded. Caller serializes access until
 * the runtime threading layer is available.
 */
typedef struct {
    ApexAndroidRuntimeState state;
    uint32_t min_sdk;
    uint32_t target_sdk;
    int32_t failure_code;
    char package_name[APEX_ANDROID_PACKAGE_NAME_CAPACITY];
    ApexJniRegistry jni_registry;
    ApexManifestInfo manifest;
    ApexAndroidPropertyStore properties;
    ApexAndroidLogger logger;
    ApexAndroidAssetManager assets;
    /* Per-package DualShock 4 input mapped through the shared GTA-style profile. */
    ApexGameInput gamepad_input;
    ApexControlContext gamepad_context;
    uint8_t gamepad_connected;
} ApexAndroidRuntime;

ApexAndroidStatus apex_android_runtime_init(ApexAndroidRuntime *runtime,
    const ApexAndroidRuntimeConfig *config);
/* Initialize directly from the validated metadata produced by package scan. */
ApexAndroidStatus apex_android_runtime_init_from_manifest_info(
    ApexAndroidRuntime *runtime, const ApexManifestInfo *manifest_info);
ApexAndroidStatus apex_android_runtime_init_from_manifest(
    ApexAndroidRuntime *runtime, const uint8_t *manifest_data,
    size_t manifest_size);
ApexAndroidStatus apex_android_runtime_begin_native_load(
    ApexAndroidRuntime *runtime);
ApexAndroidStatus apex_android_runtime_finish_native_load(
    ApexAndroidRuntime *runtime, int success, int32_t failure_code);
ApexAndroidStatus apex_android_runtime_register_natives(
    ApexAndroidRuntime *runtime, const char *class_name,
    const ApexJniNativeMethod *methods, uint32_t method_count);
ApexAndroidStatus apex_android_runtime_unregister_natives(
    ApexAndroidRuntime *runtime, const char *class_name);
ApexAndroidStatus apex_android_runtime_lookup_native(
    const ApexAndroidRuntime *runtime, const char *class_name,
    const char *method_name, const char *signature,
    uint64_t *out_guest_address);
ApexAndroidStatus apex_android_runtime_dispatch(
    ApexAndroidRuntime *runtime, ApexAndroidLifecycleEvent event);
/* Store the mapped DS4 state in the selected package runtime. */
ApexAndroidStatus apex_android_runtime_set_gamepad(
    ApexAndroidRuntime *runtime, ApexControlContext context,
    const ApexPadState *pad, int connected);
ApexAndroidStatus apex_android_runtime_fail(ApexAndroidRuntime *runtime,
    int32_t failure_code);
void apex_android_runtime_reset(ApexAndroidRuntime *runtime);

const char *apex_android_runtime_state_string(ApexAndroidRuntimeState state);
const char *apex_android_status_string(ApexAndroidStatus status);

#ifdef __cplusplus
}
#endif

#endif
