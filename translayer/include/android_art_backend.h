#ifndef APEX_ANDROID_ART_BACKEND_H
#define APEX_ANDROID_ART_BACKEND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_ART_BACKEND_ABI_VERSION 1u
#define APEX_ANDROID_ART_BACKEND_MODULE_PATH "/app0/sce_module/libapex_art.prx"

typedef enum {
    APEX_ANDROID_ART_OK = 0,
    APEX_ANDROID_ART_ERR_ARGUMENT = -1900,
    APEX_ANDROID_ART_ERR_UNSUPPORTED_PLATFORM = -1901,
    APEX_ANDROID_ART_ERR_MODULE_LOAD = -1902,
    APEX_ANDROID_ART_ERR_SYMBOL = -1903,
    APEX_ANDROID_ART_ERR_ABI = -1904,
    APEX_ANDROID_ART_ERR_START = -1905
} ApexAndroidArtStatus;

/*
 * Stable C ABI between the Orbis application and the separately built ART
 * runtime PRX. Strings are valid for the duration of apex_art_backend_start;
 * the provider must copy anything it needs to retain.
 */
typedef struct {
    uint32_t struct_size;
    uint32_t abi_version;
    const char *package_path;
    const char *package_name;
    const char *main_activity;
    uint32_t min_sdk;
    uint32_t target_sdk;
} ApexAndroidArtLaunchRequest;

typedef uint32_t (*ApexAndroidArtAbiVersionFn)(void);
typedef int32_t (*ApexAndroidArtStartFn)(
    const ApexAndroidArtLaunchRequest *request);
typedef void (*ApexAndroidArtStopFn)(void);

typedef struct {
    int32_t module_handle;
    int active;
    ApexAndroidArtStopFn stop;
} ApexAndroidArtBackend;

/*
 * On PS4 this loads /app0/sce_module/libapex_art.prx and resolves the versioned
 * provider ABI. Host builds deliberately report unsupported rather than
 * pretending that a Linux ART binary can run on Orbis.
 */
ApexAndroidArtStatus apex_android_art_backend_start(
    ApexAndroidArtBackend *backend,
    const ApexAndroidArtLaunchRequest *request);
void apex_android_art_backend_stop(ApexAndroidArtBackend *backend);
const char *apex_android_art_status_string(ApexAndroidArtStatus status);

#ifdef __cplusplus
}
#endif

#endif
