#include "android_art_backend.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    ApexAndroidArtBackend backend;
    ApexAndroidArtLaunchRequest request;
    memset(&backend, 0xA5, sizeof(backend));
    memset(&request, 0, sizeof(request));

    request.struct_size = (uint32_t)sizeof(request);
    request.abi_version = APEX_ANDROID_ART_BACKEND_ABI_VERSION;
    request.package_path = "build/test.apk";
    request.package_name = "com.example.test";
    request.main_activity = "com.example.test.MainActivity";
    request.min_sdk = 23u;
    request.target_sdk = 35u;

    assert(apex_android_art_backend_start(NULL, &request) ==
           APEX_ANDROID_ART_ERR_ARGUMENT);
    assert(apex_android_art_backend_start(&backend, NULL) ==
           APEX_ANDROID_ART_ERR_ARGUMENT);

#if !defined(APEX_TARGET_ORBIS)
    assert(apex_android_art_backend_start(&backend, &request) ==
           APEX_ANDROID_ART_ERR_UNSUPPORTED_PLATFORM);
    assert(backend.active == 0);
    assert(backend.module_handle == -1);
#endif

    request.target_sdk = 21u;
    assert(apex_android_art_backend_start(&backend, &request) ==
           APEX_ANDROID_ART_ERR_ARGUMENT);

    assert(strcmp(apex_android_art_status_string(
               APEX_ANDROID_ART_ERR_MODULE_LOAD),
               "Orbis ART provider PRX could not be loaded") == 0);

    apex_android_art_backend_stop(&backend);
    puts("ART provider ABI validation and honest host fallback: PASS");
    return 0;
}
