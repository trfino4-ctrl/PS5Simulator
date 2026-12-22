#include "android_art_backend.h"

#include <stddef.h>
#include <string.h>

#if defined(APEX_TARGET_ORBIS)
#include <orbis/libkernel.h>
#endif

typedef uint32_t (*ApexArtAbiVersionFn)(void);
typedef int32_t (*ApexArtStartFn)(const ApexAndroidArtLaunchRequest *);
typedef void (*ApexArtStopFn)(void);

static void clear_backend(ApexAndroidArtBackend *backend) {
    if (backend == NULL) return;
    memset(backend, 0, sizeof(*backend));
    backend->module_handle = -1;
}

#if defined(APEX_TARGET_ORBIS)
static void unload_module(int32_t module_handle) {
    if (module_handle < 0) return;
    (void)sceKernelStopUnloadModule(
        module_handle, 0u, NULL, 0u, NULL, NULL);
}

static void unload_backend_module(ApexAndroidArtBackend *backend) {
    int32_t module_handle;
    if (backend == NULL) return;
    module_handle = backend->module_handle;
    clear_backend(backend);
    unload_module(module_handle);
}
#endif

ApexAndroidArtStatus apex_android_art_backend_start(
    ApexAndroidArtBackend *backend,
    const ApexAndroidArtLaunchRequest *request) {
    if (backend == NULL || request == NULL ||
        request->struct_size != sizeof(*request) ||
        request->abi_version != APEX_ANDROID_ART_BACKEND_ABI_VERSION ||
        request->package_path == NULL || request->package_name == NULL ||
        request->main_activity == NULL || request->package_path[0] == '\0' ||
        request->package_name[0] == '\0' || request->main_activity[0] == '\0' ||
        request->min_sdk == 0u || request->target_sdk < request->min_sdk) {
        return APEX_ANDROID_ART_ERR_ARGUMENT;
    }

    clear_backend(backend);

#if defined(APEX_TARGET_ORBIS)
    {
        int32_t module_handle;
        void *symbol = NULL;
        ApexArtAbiVersionFn get_abi = NULL;
        ApexArtStartFn start = NULL;
        ApexArtStopFn stop = NULL;
        int32_t result;

        module_handle = (int32_t)sceKernelLoadStartModule(
            APEX_ANDROID_ART_BACKEND_MODULE_PATH, 0u, NULL, 0u, NULL, NULL);
        if (module_handle < 0) {
            return APEX_ANDROID_ART_ERR_MODULE_LOAD;
        }
        backend->module_handle = module_handle;

        result = sceKernelDlsym(module_handle, "apex_art_backend_abi_version",
                                &symbol);
        if (result != 0 || symbol == NULL) {
            unload_backend_module(backend);
            return APEX_ANDROID_ART_ERR_SYMBOL;
        }
        memcpy(&get_abi, &symbol, sizeof(get_abi));

        symbol = NULL;
        result = sceKernelDlsym(module_handle, "apex_art_backend_start",
                                &symbol);
        if (result != 0 || symbol == NULL) {
            unload_backend_module(backend);
            return APEX_ANDROID_ART_ERR_SYMBOL;
        }
        memcpy(&start, &symbol, sizeof(start));

        symbol = NULL;
        result = sceKernelDlsym(module_handle, "apex_art_backend_stop",
                                &symbol);
        if (result != 0 || symbol == NULL) {
            unload_backend_module(backend);
            return APEX_ANDROID_ART_ERR_SYMBOL;
        }
        memcpy(&stop, &symbol, sizeof(stop));

        if (get_abi() != APEX_ANDROID_ART_BACKEND_ABI_VERSION) {
            unload_backend_module(backend);
            return APEX_ANDROID_ART_ERR_ABI;
        }

        result = start(request);
        if (result != 0) {
            unload_backend_module(backend);
            return APEX_ANDROID_ART_ERR_START;
        }

        backend->stop = stop;
        backend->active = 1;
        return APEX_ANDROID_ART_OK;
    }
#else
    (void)request;
    return APEX_ANDROID_ART_ERR_UNSUPPORTED_PLATFORM;
#endif
}

void apex_android_art_backend_stop(ApexAndroidArtBackend *backend) {
    if (backend == NULL) return;
#if defined(APEX_TARGET_ORBIS)
    if (backend->active && backend->stop != NULL) {
        backend->stop();
    }
    unload_module(backend->module_handle);
#endif
    clear_backend(backend);
}

const char *apex_android_art_status_string(ApexAndroidArtStatus status) {
    switch (status) {
        case APEX_ANDROID_ART_OK: return "ART provider started";
        case APEX_ANDROID_ART_ERR_ARGUMENT: return "invalid ART launch request";
        case APEX_ANDROID_ART_ERR_UNSUPPORTED_PLATFORM:
            return "ART provider is available only in the Orbis build";
        case APEX_ANDROID_ART_ERR_MODULE_LOAD:
            return "Orbis ART provider PRX could not be loaded";
        case APEX_ANDROID_ART_ERR_SYMBOL:
            return "Orbis ART provider ABI symbols are missing";
        case APEX_ANDROID_ART_ERR_ABI:
            return "Orbis ART provider ABI version is incompatible";
        case APEX_ANDROID_ART_ERR_START:
            return "Orbis ART provider failed to start the package";
        default: return "unknown ART provider status";
    }
}
