#include "android_boot.h"

#include <string.h>

static ApexAndroidBootStatus fail_boot(ApexAndroidBootSession *session,
                                       ApexAndroidBootStatus status) {
    if (session != NULL) {
        apex_android_runtime_reset(&session->runtime);
        session->state = APEX_ANDROID_BOOT_STATE_FAILED;
        session->status = status;
    }
    return status;
}

void apex_android_boot_reset(ApexAndroidBootSession *session) {
    if (session == NULL) return;
    apex_android_runtime_reset(&session->runtime);
    memset(session, 0, sizeof(*session));
    session->state = APEX_ANDROID_BOOT_STATE_IDLE;
    session->status = APEX_ANDROID_BOOT_OK;
}

void apex_android_boot_shutdown(ApexAndroidBootSession *session) {
    if (session == NULL) return;
    apex_android_art_backend_stop(&session->art_backend);
    apex_android_boot_reset(session);
}

ApexAndroidBootStatus apex_android_boot_prepare(
    ApexAndroidBootSession *session, const char *package_path) {
    size_t path_length;

    if (session == NULL) return APEX_ANDROID_BOOT_ERR_ARGUMENT;
    apex_android_boot_reset(session);
    if (package_path == NULL) {
        return fail_boot(session, APEX_ANDROID_BOOT_ERR_ARGUMENT);
    }
    path_length = strlen(package_path);
    if (path_length == 0u ||
        path_length >= sizeof(session->package_path)) {
        return fail_boot(session, APEX_ANDROID_BOOT_ERR_ARGUMENT);
    }

    memcpy(session->package_path, package_path, path_length + 1u);
    session->state = APEX_ANDROID_BOOT_STATE_VALIDATING;
    session->package_status = apex_package_inspect_path(
        session->package_path, &session->package);
    if (session->package_status != APEX_PACKAGE_OK ||
        !session->package.zip_valid) {
        return fail_boot(session, APEX_ANDROID_BOOT_ERR_PACKAGE);
    }

    if (!session->package.has_manifest ||
        !session->package.manifest_parsed ||
        !session->package.manifest.has_application ||
        !session->package.manifest.has_activity ||
        session->package.manifest.package_name[0] == '\0' ||
        session->package.manifest.main_activity[0] == '\0') {
        return fail_boot(session, APEX_ANDROID_BOOT_ERR_METADATA);
    }

    session->runtime_status = apex_android_runtime_init_from_manifest_info(
        &session->runtime, &session->package.manifest);
    if (session->runtime_status != APEX_ANDROID_OK) {
        return fail_boot(session, APEX_ANDROID_BOOT_ERR_RUNTIME);
    }
    session->state = APEX_ANDROID_BOOT_STATE_RUNTIME_CONFIGURED;

    /*
     * XAPK needs base/config split installation and one unified resource view.
     * Inventory alone is not equivalent to installing a split package.
     */
    if (session->package.is_xapk) {
        session->state = APEX_ANDROID_BOOT_STATE_BLOCKED_SPLITS;
        session->status = APEX_ANDROID_BOOT_BLOCKED_SPLITS;
        return APEX_ANDROID_BOOT_BLOCKED_SPLITS;
    }

    {
        ApexAndroidDexStatus dex_status = apex_android_dex_inspect_apk(
            session->package_path, &session->dex);
        if (dex_status != APEX_ANDROID_DEX_OK) {
            return fail_boot(session,
                dex_status == APEX_ANDROID_DEX_ERR_ARCHIVE ?
                APEX_ANDROID_BOOT_ERR_DEX_ARCHIVE :
                APEX_ANDROID_BOOT_ERR_DEX);
        }
        if (session->dex.dex_file_count != session->package.dex_file_count ||
            session->dex.validated_file_count !=
                session->dex.dex_file_count) {
            return fail_boot(session, APEX_ANDROID_BOOT_ERR_DEX);
        }
    }

    {
        ApexAndroidArtLaunchRequest request;
        memset(&request, 0, sizeof(request));
        request.struct_size = (uint32_t)sizeof(request);
        request.abi_version = APEX_ANDROID_ART_BACKEND_ABI_VERSION;
        request.package_path = session->package_path;
        request.package_name = session->package.manifest.package_name;
        request.main_activity = session->package.manifest.main_activity;
        request.min_sdk = session->package.manifest.has_min_sdk ?
                          session->package.manifest.min_sdk : 1u;
        request.target_sdk = session->package.manifest.has_target_sdk ?
                             session->package.manifest.target_sdk :
                             request.min_sdk;

        session->art_status = apex_android_art_backend_start(
            &session->art_backend, &request);
        if (session->art_status != APEX_ANDROID_ART_OK) {
            session->state = APEX_ANDROID_BOOT_STATE_BLOCKED_ART;
            session->status = APEX_ANDROID_BOOT_BLOCKED_ART;
            return APEX_ANDROID_BOOT_BLOCKED_ART;
        }
    }

    session->state = APEX_ANDROID_BOOT_STATE_APP_LAUNCHED;
    session->status = APEX_ANDROID_BOOT_OK;
    return APEX_ANDROID_BOOT_OK;
}

const char *apex_android_boot_state_string(ApexAndroidBootState state) {
    switch (state) {
        case APEX_ANDROID_BOOT_STATE_IDLE: return "idle";
        case APEX_ANDROID_BOOT_STATE_VALIDATING: return "validating package";
        case APEX_ANDROID_BOOT_STATE_RUNTIME_CONFIGURED:
            return "manifest runtime configured";
        case APEX_ANDROID_BOOT_STATE_BLOCKED_SPLITS:
            return "blocked: XAPK split installer";
        case APEX_ANDROID_BOOT_STATE_BLOCKED_ART:
            return "blocked: Orbis ART provider unavailable";
        case APEX_ANDROID_BOOT_STATE_APP_LAUNCHED:
            return "app launched by ART provider";
        case APEX_ANDROID_BOOT_STATE_FAILED: return "boot preflight failed";
        default: return "unknown boot state";
    }
}

const char *apex_android_boot_status_string(ApexAndroidBootStatus status) {
    switch (status) {
        case APEX_ANDROID_BOOT_OK: return "Android app launch completed";
        case APEX_ANDROID_BOOT_BLOCKED_ART:
            return "blocked: a compatible Orbis ART provider could not launch the APK";
        case APEX_ANDROID_BOOT_BLOCKED_SPLITS:
            return "blocked: XAPK split installation is not implemented";
        case APEX_ANDROID_BOOT_ERR_ARGUMENT:
            return "invalid APK boot request";
        case APEX_ANDROID_BOOT_ERR_PACKAGE:
            return "APK/XAPK archive validation failed";
        case APEX_ANDROID_BOOT_ERR_METADATA:
            return "required AndroidManifest application/activity metadata is missing";
        case APEX_ANDROID_BOOT_ERR_RUNTIME:
            return "Android metadata runtime configuration failed";
        case APEX_ANDROID_BOOT_ERR_DEX:
            return "one or more classes*.dex files failed structural validation";
        case APEX_ANDROID_BOOT_ERR_DEX_ARCHIVE:
            return "DEX entry failed decompression or ZIP CRC verification";
        default: return "unknown APK boot status";
    }
}
