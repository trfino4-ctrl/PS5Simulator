#include "android_runtime.h"

#include <stddef.h>
#include <string.h>

static size_t bounded_length(const char *text, size_t capacity) {
    size_t length = 0;
    if (text == NULL) return capacity;
    while (length < capacity && text[length] != '\0') ++length;
    return length;
}

static int is_ascii_letter(char value) {
    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z');
}

static int is_ascii_digit(char value) {
    return value >= '0' && value <= '9';
}

static int package_name_valid(const char *name) {
    size_t length = bounded_length(name, APEX_ANDROID_PACKAGE_NAME_CAPACITY);
    size_t i;
    uint32_t dots = 0;
    int segment_start = 1;

    if (length == 0 || length >= APEX_ANDROID_PACKAGE_NAME_CAPACITY)
        return 0;

    for (i = 0; i < length; ++i) {
        char c = name[i];
        if (c == '.') {
            if (segment_start) return 0;
            segment_start = 1;
            ++dots;
        } else {
            if (segment_start) {
                if (!is_ascii_letter(c)) return 0;
                segment_start = 0;
            } else if (!(is_ascii_letter(c) || is_ascii_digit(c) || c == '_')) {
                return 0;
            }
        }
    }
    return dots >= 1u && !segment_start;
}

static int state_allows_native_lookup(ApexAndroidRuntimeState state) {
    return state == APEX_ANDROID_STATE_NATIVE_LOADING ||
           state == APEX_ANDROID_STATE_NATIVE_READY ||
           state == APEX_ANDROID_STATE_CREATED ||
           state == APEX_ANDROID_STATE_STARTED ||
           state == APEX_ANDROID_STATE_RESUMED ||
           state == APEX_ANDROID_STATE_PAUSED ||
           state == APEX_ANDROID_STATE_STOPPED;
}

ApexAndroidStatus apex_android_runtime_init(ApexAndroidRuntime *runtime,
    const ApexAndroidRuntimeConfig *config) {
    size_t package_length;

    if (runtime == NULL) return APEX_ANDROID_ERR_ARGUMENT;
    memset(runtime, 0, sizeof(*runtime));
    if (config == NULL || config->package_name == NULL ||
        config->min_sdk == 0u || config->target_sdk < config->min_sdk ||
        !package_name_valid(config->package_name))
        return APEX_ANDROID_ERR_METADATA;

    package_length = strlen(config->package_name);
    memcpy(runtime->package_name, config->package_name, package_length + 1u);
    runtime->min_sdk = config->min_sdk;
    runtime->target_sdk = config->target_sdk;
    runtime->state = APEX_ANDROID_STATE_CONFIGURED;
    apex_jni_registry_reset(&runtime->jni_registry);
    return APEX_ANDROID_OK;
}


ApexAndroidStatus apex_android_runtime_init_from_manifest_info(
    ApexAndroidRuntime *runtime, const ApexManifestInfo *manifest_info) {
    ApexManifestInfo manifest;
    ApexAndroidRuntimeConfig config;
    ApexAndroidStatus status;

    if (runtime == NULL || manifest_info == NULL)
        return APEX_ANDROID_ERR_ARGUMENT;

    /* Copy first so the caller may safely pass &runtime->manifest. */
    manifest = *manifest_info;
    apex_android_runtime_reset(runtime);

    config.package_name = manifest.package_name;
    config.min_sdk = manifest.has_min_sdk ? manifest.min_sdk : 1u;
    config.target_sdk = manifest.has_target_sdk ?
                        manifest.target_sdk : config.min_sdk;

    status = apex_android_runtime_init(runtime, &config);
    if (status != APEX_ANDROID_OK) return status;
    runtime->manifest = manifest;
    return APEX_ANDROID_OK;
}

ApexAndroidStatus apex_android_runtime_init_from_manifest(
    ApexAndroidRuntime *runtime, const uint8_t *manifest_data,
    size_t manifest_size) {
    ApexManifestInfo manifest;
    ApexManifestStatus manifest_status;

    if (runtime == NULL || manifest_data == NULL)
        return APEX_ANDROID_ERR_ARGUMENT;

    apex_android_runtime_reset(runtime);
    manifest_status = apex_manifest_parse(manifest_data, manifest_size,
                                          &manifest);
    if (manifest_status != APEX_MANIFEST_OK)
        return APEX_ANDROID_ERR_METADATA;

    return apex_android_runtime_init_from_manifest_info(runtime, &manifest);
}

ApexAndroidStatus apex_android_runtime_begin_native_load(
    ApexAndroidRuntime *runtime) {
    if (runtime == NULL) return APEX_ANDROID_ERR_ARGUMENT;
    if (runtime->state != APEX_ANDROID_STATE_CONFIGURED)
        return APEX_ANDROID_ERR_STATE;
    runtime->state = APEX_ANDROID_STATE_NATIVE_LOADING;
    return APEX_ANDROID_OK;
}

ApexAndroidStatus apex_android_runtime_finish_native_load(
    ApexAndroidRuntime *runtime, int success, int32_t failure_code) {
    if (runtime == NULL) return APEX_ANDROID_ERR_ARGUMENT;
    if (runtime->state != APEX_ANDROID_STATE_NATIVE_LOADING)
        return APEX_ANDROID_ERR_STATE;
    if (!success) {
        runtime->state = APEX_ANDROID_STATE_FAILED;
        runtime->failure_code = failure_code != 0 ? failure_code :
                                (int32_t)APEX_ANDROID_ERR_NATIVE_LOAD;
        return APEX_ANDROID_ERR_NATIVE_LOAD;
    }
    runtime->state = APEX_ANDROID_STATE_NATIVE_READY;
    runtime->failure_code = 0;
    return APEX_ANDROID_OK;
}

ApexAndroidStatus apex_android_runtime_register_natives(
    ApexAndroidRuntime *runtime, const char *class_name,
    const ApexJniNativeMethod *methods, uint32_t method_count) {
    ApexJniStatus status;

    if (runtime == NULL) return APEX_ANDROID_ERR_ARGUMENT;
    if (runtime->state != APEX_ANDROID_STATE_NATIVE_LOADING)
        return APEX_ANDROID_ERR_STATE;
    status = apex_jni_register_natives(&runtime->jni_registry, class_name,
                                       methods, method_count);
    return status == APEX_JNI_OK ? APEX_ANDROID_OK : APEX_ANDROID_ERR_ARGUMENT;
}

ApexAndroidStatus apex_android_runtime_unregister_natives(
    ApexAndroidRuntime *runtime, const char *class_name) {
    ApexJniStatus status;
    if (runtime == NULL || class_name == NULL)
        return APEX_ANDROID_ERR_ARGUMENT;
    if (!state_allows_native_lookup(runtime->state))
        return APEX_ANDROID_ERR_STATE;
    status = apex_jni_unregister_natives(&runtime->jni_registry, class_name);
    return status == APEX_JNI_OK ? APEX_ANDROID_OK : APEX_ANDROID_ERR_ARGUMENT;
}

ApexAndroidStatus apex_android_runtime_lookup_native(
    const ApexAndroidRuntime *runtime, const char *class_name,
    const char *method_name, const char *signature,
    uint64_t *out_guest_address) {
    ApexJniStatus status;

    if (out_guest_address != NULL) *out_guest_address = 0;
    if (runtime == NULL || out_guest_address == NULL)
        return APEX_ANDROID_ERR_ARGUMENT;
    if (!state_allows_native_lookup(runtime->state))
        return APEX_ANDROID_ERR_STATE;
    status = apex_jni_lookup_native(&runtime->jni_registry, class_name,
                                    method_name, signature,
                                    out_guest_address);
    return status == APEX_JNI_OK ? APEX_ANDROID_OK : APEX_ANDROID_ERR_ARGUMENT;
}

ApexAndroidStatus apex_android_runtime_dispatch(
    ApexAndroidRuntime *runtime, ApexAndroidLifecycleEvent event) {
    ApexAndroidRuntimeState next_state;

    if (runtime == NULL) return APEX_ANDROID_ERR_ARGUMENT;
    switch (event) {
        case APEX_ANDROID_EVENT_CREATE:
            if (runtime->state != APEX_ANDROID_STATE_NATIVE_READY)
                return APEX_ANDROID_ERR_STATE;
            next_state = APEX_ANDROID_STATE_CREATED;
            break;
        case APEX_ANDROID_EVENT_START:
            if (runtime->state != APEX_ANDROID_STATE_CREATED &&
                runtime->state != APEX_ANDROID_STATE_STOPPED)
                return APEX_ANDROID_ERR_STATE;
            next_state = APEX_ANDROID_STATE_STARTED;
            break;
        case APEX_ANDROID_EVENT_RESUME:
            if (runtime->state != APEX_ANDROID_STATE_STARTED &&
                runtime->state != APEX_ANDROID_STATE_PAUSED)
                return APEX_ANDROID_ERR_STATE;
            next_state = APEX_ANDROID_STATE_RESUMED;
            break;
        case APEX_ANDROID_EVENT_PAUSE:
            if (runtime->state != APEX_ANDROID_STATE_RESUMED)
                return APEX_ANDROID_ERR_STATE;
            next_state = APEX_ANDROID_STATE_PAUSED;
            break;
        case APEX_ANDROID_EVENT_STOP:
            if (runtime->state != APEX_ANDROID_STATE_PAUSED)
                return APEX_ANDROID_ERR_STATE;
            next_state = APEX_ANDROID_STATE_STOPPED;
            break;
        case APEX_ANDROID_EVENT_DESTROY:
            if (runtime->state != APEX_ANDROID_STATE_CREATED &&
                runtime->state != APEX_ANDROID_STATE_PAUSED &&
                runtime->state != APEX_ANDROID_STATE_STOPPED)
                return APEX_ANDROID_ERR_STATE;
            next_state = APEX_ANDROID_STATE_DESTROYED;
            break;
        default:
            return APEX_ANDROID_ERR_ARGUMENT;
    }
    runtime->state = next_state;
    return APEX_ANDROID_OK;
}

ApexAndroidStatus apex_android_runtime_set_gamepad(
    ApexAndroidRuntime *runtime, ApexControlContext context,
    const ApexPadState *pad, int connected) {
    ApexPadState neutral;
    if (runtime == NULL) return APEX_ANDROID_ERR_ARGUMENT;
    if (runtime->state == APEX_ANDROID_STATE_UNINITIALIZED ||
        runtime->state == APEX_ANDROID_STATE_DESTROYED ||
        runtime->state == APEX_ANDROID_STATE_FAILED)
        return APEX_ANDROID_ERR_STATE;
    if (context < 0 || context >= APEX_CONTEXT_COUNT)
        return APEX_ANDROID_ERR_ARGUMENT;
    memset(&neutral, 0, sizeof(neutral));
    runtime->gamepad_context = context;
    runtime->gamepad_connected = connected ? 1u : 0u;
    if (!connected) pad = &neutral;
    if (pad == NULL || apex_control_map(apex_gta5_control_profile(), context,
                                        pad, &runtime->gamepad_input) != 0)
        return APEX_ANDROID_ERR_ARGUMENT;
    return APEX_ANDROID_OK;
}

ApexAndroidStatus apex_android_runtime_fail(ApexAndroidRuntime *runtime,
    int32_t failure_code) {
    if (runtime == NULL) return APEX_ANDROID_ERR_ARGUMENT;
    if (runtime->state == APEX_ANDROID_STATE_UNINITIALIZED ||
        runtime->state == APEX_ANDROID_STATE_DESTROYED ||
        runtime->state == APEX_ANDROID_STATE_FAILED)
        return APEX_ANDROID_ERR_STATE;
    runtime->failure_code = failure_code != 0 ? failure_code :
                            (int32_t)APEX_ANDROID_ERR_STATE;
    runtime->state = APEX_ANDROID_STATE_FAILED;
    return APEX_ANDROID_OK;
}

void apex_android_runtime_reset(ApexAndroidRuntime *runtime) {
    if (runtime != NULL) memset(runtime, 0, sizeof(*runtime));
}

const char *apex_android_runtime_state_string(ApexAndroidRuntimeState state) {
    switch (state) {
        case APEX_ANDROID_STATE_UNINITIALIZED: return "uninitialized";
        case APEX_ANDROID_STATE_CONFIGURED: return "configured";
        case APEX_ANDROID_STATE_NATIVE_LOADING: return "native-loading";
        case APEX_ANDROID_STATE_NATIVE_READY: return "native-ready";
        case APEX_ANDROID_STATE_CREATED: return "created";
        case APEX_ANDROID_STATE_STARTED: return "started";
        case APEX_ANDROID_STATE_RESUMED: return "resumed";
        case APEX_ANDROID_STATE_PAUSED: return "paused";
        case APEX_ANDROID_STATE_STOPPED: return "stopped";
        case APEX_ANDROID_STATE_DESTROYED: return "destroyed";
        case APEX_ANDROID_STATE_FAILED: return "failed";
        default: return "unknown";
    }
}

const char *apex_android_status_string(ApexAndroidStatus status) {
    switch (status) {
        case APEX_ANDROID_OK: return "ok";
        case APEX_ANDROID_ERR_ARGUMENT: return "invalid argument";
        case APEX_ANDROID_ERR_METADATA: return "invalid Android application metadata";
        case APEX_ANDROID_ERR_STATE: return "invalid Android runtime state transition";
        case APEX_ANDROID_ERR_NATIVE_LOAD: return "Android native library load failed";
        default: return "unknown Android runtime status";
    }
}
