#include "android_runtime.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_runtime_lifecycle_and_jni(void) {
    ApexAndroidRuntime runtime;
    ApexAndroidRuntimeConfig config;
    ApexJniNativeMethod methods[2];
    uint64_t address = 0;

    config.package_name = "com.apex.payback";
    config.min_sdk = 23u;
    config.target_sdk = 35u;

    assert(apex_android_runtime_init(&runtime, &config) == APEX_ANDROID_OK);
    assert(runtime.state == APEX_ANDROID_STATE_CONFIGURED);
    assert(strcmp(runtime.package_name, "com.apex.payback") == 0);
    assert(runtime.min_sdk == 23u && runtime.target_sdk == 35u);
    assert(apex_android_runtime_begin_native_load(&runtime) == APEX_ANDROID_OK);
    assert(runtime.state == APEX_ANDROID_STATE_NATIVE_LOADING);

    methods[0].name = "nativeOnCreate";
    methods[0].signature = "()V";
    methods[0].function_address = UINT64_C(0x1000);
    methods[1].name = "nativeOnFrame";
    methods[1].signature = "(J)Z";
    methods[1].function_address = UINT64_C(0x2000);

    assert(apex_android_runtime_register_natives(&runtime,
        "com/apex/payback/GameActivity", methods, 2u) == APEX_ANDROID_OK);
    assert(apex_android_runtime_lookup_native(&runtime,
        "com/apex/payback/GameActivity", "nativeOnFrame", "(J)Z",
        &address) == APEX_ANDROID_OK);
    assert(address == UINT64_C(0x2000));
    assert(apex_android_runtime_finish_native_load(&runtime, 1, 0) ==
           APEX_ANDROID_OK);
    assert(runtime.state == APEX_ANDROID_STATE_NATIVE_READY);
    assert(apex_android_runtime_unregister_natives(&runtime,
        "com/apex/payback/GameActivity") == APEX_ANDROID_OK);
    address = UINT64_C(0xFFFF);
    assert(apex_android_runtime_lookup_native(&runtime,
        "com/apex/payback/GameActivity", "nativeOnFrame", "(J)Z",
        &address) == APEX_ANDROID_ERR_ARGUMENT);
    assert(address == 0u);
    /* Unregistering one class leaves the runtime lifecycle intact. */
    assert(runtime.state == APEX_ANDROID_STATE_NATIVE_READY);

    /* JNI registration is closed after the native load phase. */
    assert(apex_android_runtime_register_natives(&runtime,
        "com/apex/payback/GameActivity", methods, 1u) ==
        APEX_ANDROID_ERR_STATE);

    /* Invalid lifecycle order is rejected without changing the state. */
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_RESUME) ==
           APEX_ANDROID_ERR_STATE);
    assert(runtime.state == APEX_ANDROID_STATE_NATIVE_READY);

    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_CREATE) ==
           APEX_ANDROID_OK);
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_START) ==
           APEX_ANDROID_OK);
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_RESUME) ==
           APEX_ANDROID_OK);
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_PAUSE) ==
           APEX_ANDROID_OK);
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_STOP) ==
           APEX_ANDROID_OK);

    /* Activity can be started/resumed again after a stop. */
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_START) ==
           APEX_ANDROID_OK);
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_RESUME) ==
           APEX_ANDROID_OK);
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_PAUSE) ==
           APEX_ANDROID_OK);
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_DESTROY) ==
           APEX_ANDROID_OK);
    assert(runtime.state == APEX_ANDROID_STATE_DESTROYED);

    address = UINT64_C(0xFFFF);
    assert(apex_android_runtime_lookup_native(&runtime,
        "com/apex/payback/GameActivity", "nativeOnFrame", "(J)Z",
        &address) == APEX_ANDROID_ERR_STATE);
    assert(address == 0u);
}

static void test_invalid_metadata_and_native_failure(void) {
    ApexAndroidRuntime runtime;
    ApexAndroidRuntimeConfig config;

    config.package_name = "com..apex";
    config.min_sdk = 23u;
    config.target_sdk = 35u;
    assert(apex_android_runtime_init(&runtime, &config) ==
           APEX_ANDROID_ERR_METADATA);
    assert(runtime.state == APEX_ANDROID_STATE_UNINITIALIZED);

    config.package_name = "com.apex.game";
    config.min_sdk = 29u;
    config.target_sdk = 28u;
    assert(apex_android_runtime_init(&runtime, &config) ==
           APEX_ANDROID_ERR_METADATA);
    assert(runtime.state == APEX_ANDROID_STATE_UNINITIALIZED);

    config.target_sdk = 35u;
    assert(apex_android_runtime_init(&runtime, &config) == APEX_ANDROID_OK);
    assert(apex_android_runtime_begin_native_load(&runtime) == APEX_ANDROID_OK);
    assert(apex_android_runtime_finish_native_load(&runtime, 0, -77) ==
           APEX_ANDROID_ERR_NATIVE_LOAD);
    assert(runtime.state == APEX_ANDROID_STATE_FAILED);
    assert(runtime.failure_code == -77);
    assert(apex_android_runtime_dispatch(&runtime, APEX_ANDROID_EVENT_CREATE) ==
           APEX_ANDROID_ERR_STATE);
}

static void test_failure_and_reset(void) {
    ApexAndroidRuntime runtime;
    ApexAndroidRuntimeConfig config;

    config.package_name = "com.apex.demo";
    config.min_sdk = 21u;
    config.target_sdk = 33u;
    assert(apex_android_runtime_init(&runtime, &config) == APEX_ANDROID_OK);
    assert(apex_android_runtime_fail(&runtime, 99) == APEX_ANDROID_OK);
    assert(runtime.state == APEX_ANDROID_STATE_FAILED);
    assert(runtime.failure_code == 99);
    assert(apex_android_runtime_fail(&runtime, 100) == APEX_ANDROID_ERR_STATE);
    assert(apex_android_runtime_state_string(runtime.state) != NULL);
    assert(apex_android_status_string(APEX_ANDROID_OK) != NULL);

    apex_android_runtime_reset(&runtime);
    assert(runtime.state == APEX_ANDROID_STATE_UNINITIALIZED);
    assert(runtime.package_name[0] == '\0');
    assert(runtime.jni_registry.count == 0u);
    assert(apex_android_runtime_begin_native_load(&runtime) ==
           APEX_ANDROID_ERR_STATE);
}

static void test_runtime_init_from_manifest_info(void) {
    ApexAndroidRuntime runtime;
    ApexManifestInfo manifest;

    memset(&manifest, 0, sizeof(manifest));
    strcpy(manifest.package_name, "com.apex.payback");
    manifest.version_code = 304u;
    manifest.has_version_code = 1u;
    manifest.min_sdk = 23u;
    manifest.has_min_sdk = 1u;
    manifest.target_sdk = 35u;
    manifest.has_target_sdk = 1u;
    manifest.has_application = 1u;
    manifest.has_activity = 1u;
    manifest.has_native_activity = 1u;
    strcpy(manifest.main_activity, "android.app.NativeActivity");

    assert(apex_android_runtime_init_from_manifest_info(&runtime, &manifest) ==
           APEX_ANDROID_OK);
    assert(runtime.state == APEX_ANDROID_STATE_CONFIGURED);
    assert(strcmp(runtime.package_name, "com.apex.payback") == 0);
    assert(runtime.min_sdk == 23u && runtime.target_sdk == 35u);
    assert(runtime.manifest.version_code == 304u);
    assert(runtime.manifest.has_version_code);
    assert(runtime.manifest.has_native_activity);
    assert(strcmp(runtime.manifest.main_activity,
                  "android.app.NativeActivity") == 0);

    /* Reinitializing from the runtime-owned manifest must survive the reset. */
    assert(apex_android_runtime_init_from_manifest_info(&runtime,
           &runtime.manifest) == APEX_ANDROID_OK);
    assert(strcmp(runtime.package_name, "com.apex.payback") == 0);
    assert(runtime.min_sdk == 23u && runtime.target_sdk == 35u);

    /* Absent SDK declarations use Android's defaults. */
    memset(&manifest, 0, sizeof(manifest));
    strcpy(manifest.package_name, "com.apex.defaultsdk");
    assert(apex_android_runtime_init_from_manifest_info(&runtime, &manifest) ==
           APEX_ANDROID_OK);
    assert(runtime.min_sdk == 1u && runtime.target_sdk == 1u);
    assert(!runtime.manifest.has_min_sdk && !runtime.manifest.has_target_sdk);

    /* Invalid metadata clears the old session and does not partially configure it. */
    strcpy(manifest.package_name, "com..invalid");
    assert(apex_android_runtime_init_from_manifest_info(&runtime, &manifest) ==
           APEX_ANDROID_ERR_METADATA);
    assert(runtime.state == APEX_ANDROID_STATE_UNINITIALIZED);
    assert(runtime.package_name[0] == '\0');

    assert(apex_android_runtime_init_from_manifest_info(NULL, &manifest) ==
           APEX_ANDROID_ERR_ARGUMENT);
    assert(apex_android_runtime_init_from_manifest_info(&runtime, NULL) ==
           APEX_ANDROID_ERR_ARGUMENT);
}

int main(void) {
    test_runtime_lifecycle_and_jni();
    test_runtime_init_from_manifest_info();
    test_invalid_metadata_and_native_failure();
    test_failure_and_reset();
    puts("APEX Android runtime lifecycle tests: PASS");
    return 0;
}
