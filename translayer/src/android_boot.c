#include "android_boot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

#ifndef APEX_ANDROID_BOOT_STAGE_ROOT
#define APEX_ANDROID_BOOT_STAGE_ROOT "/data/TransLayer"
#endif

#define APEX_ANDROID_BOOT_STAGE_PREFIX APEX_ANDROID_BOOT_STAGE_ROOT "/.apex-xapk-"

static int safe_staged_split_name(const char *name) {
    size_t i, length;
    if (name == NULL) return 0;
    length = strlen(name);
    if (length < 5u || length >= APEX_XAPK_SPLIT_NAME_CAPACITY ||
        name[0] == '.' || strchr(name, '/') != NULL ||
        strchr(name, '\\') != NULL || strstr(name, "..") != NULL)
        return 0;
    if (name[length - 4u] != '.' ||
        (name[length - 3u] != 'a' && name[length - 3u] != 'A') ||
        (name[length - 2u] != 'p' && name[length - 2u] != 'P') ||
        (name[length - 1u] != 'k' && name[length - 1u] != 'K'))
        return 0;
    for (i = 0u; i < length; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
              ch == '.' || ch == '+')) return 0;
    }
    return 1;
}

static void cleanup_xapk_stage(ApexAndroidBootSession *session) {
    size_t prefix_length = sizeof(APEX_ANDROID_BOOT_STAGE_PREFIX) - 1u;
    int directory_fd;
    uint32_t i, count;

    if (session == NULL || session->xapk_stage_directory[0] == '\0')
        return;
    if (strncmp(session->xapk_stage_directory,
                APEX_ANDROID_BOOT_STAGE_PREFIX, prefix_length) != 0) {
        session->xapk_stage_directory[0] = '\0';
        return;
    }

    directory_fd = open(session->xapk_stage_directory,
                        O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (directory_fd >= 0) {
        count = session->xapk_stage.staged_split_count;
        if (count > APEX_XAPK_MAX_SPLITS) count = APEX_XAPK_MAX_SPLITS;
        for (i = 0u; i < count; ++i) {
            const char *name = session->xapk_stage.splits[i].file_name;
            if (safe_staged_split_name(name))
                (void)unlinkat(directory_fd, name, 0);
        }
        (void)close(directory_fd);
    }
    (void)rmdir(session->xapk_stage_directory);
    session->xapk_stage_directory[0] = '\0';
}

static ApexAndroidBootStatus fail_boot(ApexAndroidBootSession *session,
                                       ApexAndroidBootStatus status) {
    if (session != NULL) {
        cleanup_xapk_stage(session);
        apex_android_runtime_reset(&session->runtime);
        session->state = APEX_ANDROID_BOOT_STATE_FAILED;
        session->status = status;
    }
    return status;
}

void apex_android_boot_init(ApexAndroidBootSession *session) {
    if (session == NULL) return;
    memset(session, 0, sizeof(*session));
    session->state = APEX_ANDROID_BOOT_STATE_IDLE;
    session->status = APEX_ANDROID_BOOT_OK;
}

void apex_android_boot_reset(ApexAndroidBootSession *session) {
    if (session == NULL) return;
    cleanup_xapk_stage(session);
    apex_android_runtime_reset(&session->runtime);
    apex_android_boot_init(session);
}

static ApexAndroidBootStatus stage_xapk_splits(
    ApexAndroidBootSession *session) {
    int written;
    ApexXapkStageStatus stage_status;

    written = snprintf(session->xapk_stage_directory,
        sizeof(session->xapk_stage_directory),
        APEX_ANDROID_BOOT_STAGE_PREFIX "XXXXXX");
    if (written < 0 ||
        (size_t)written >= sizeof(session->xapk_stage_directory))
        return APEX_ANDROID_BOOT_ERR_XAPK_STAGE;
    if (mkdtemp(session->xapk_stage_directory) == NULL) {
        session->xapk_stage_directory[0] = '\0';
        return APEX_ANDROID_BOOT_ERR_XAPK_STAGE;
    }

    stage_status = apex_xapk_stage_splits(session->package_path,
        session->xapk_stage_directory, &session->xapk_stage);
    if (stage_status != APEX_XAPK_STAGE_OK)
        return APEX_ANDROID_BOOT_ERR_XAPK_STAGE;
    return APEX_ANDROID_BOOT_OK;
}

static int xapk_manifest_split_name_exists(
    const ApexManifestInfo *manifests, uint32_t count, const char *name,
    uint32_t *out_index) {
    uint32_t i;
    if (out_index != NULL) *out_index = UINT32_MAX;
    if (manifests == NULL || name == NULL || name[0] == '\0') return 0;
    for (i = 0u; i < count; ++i) {
        if (manifests[i].has_split &&
            strcmp(manifests[i].split_name, name) == 0) {
            if (out_index != NULL) *out_index = i;
            return 1;
        }
    }
    return 0;
}

static int xapk_validate_split_manifest_graph(
    const ApexManifestInfo *manifests, uint32_t count, uint32_t base_index) {
    uint32_t i, j;
    if (manifests == NULL || count == 0u || count > APEX_XAPK_MAX_SPLITS ||
        base_index >= count) return 0;

    /* Split IDs are unique. The base package is represented by base.apk and
     * is permitted to omit the manifest split attribute (or spell it "base"). */
    for (i = 0u; i < count; ++i) {
        const ApexManifestInfo *manifest = &manifests[i];
        if (i == base_index) {
            if (manifest->has_split &&
                strcmp(manifest->split_name, "base") != 0) return 0;
            if (manifest->is_feature_split) return 0;
            if (manifest->has_config_for_split &&
                manifest->config_for_split[0] != '\0') return 0;
        } else {
            if ((manifest->has_config_for_split ||
                 manifest->is_feature_split) && !manifest->has_split)
                return 0;
            if (manifest->has_split) {
                if (strcmp(manifest->split_name, "base") == 0) return 0;
                for (j = 0u; j < i; ++j) {
                    if (manifests[j].has_split &&
                        strcmp(manifests[j].split_name,
                               manifest->split_name) == 0)
                        return 0;
                }
            }
        }
        if (manifest->has_is_feature_split && manifest->is_feature_split &&
            !manifest->has_split) return 0;
    }

    /* Every declared feature dependency and configForSplit target must be
     * present in this XAPK; configForSplit="" explicitly targets base.apk. */
    for (i = 0u; i < count; ++i) {
        const ApexManifestInfo *manifest = &manifests[i];
        uint32_t target_index;
        if (manifest->has_config_for_split &&
            manifest->config_for_split[0] != '\0') {
            if (!xapk_manifest_split_name_exists(manifests, count,
                    manifest->config_for_split, &target_index) ||
                target_index == i || !manifests[target_index].is_feature_split)
                return 0;
        }
        for (j = 0u; j < manifest->uses_split_count; ++j) {
            const char *dependency = manifest->uses_splits[j];
            if (strcmp(dependency, "base") == 0) continue;
            if (!xapk_manifest_split_name_exists(manifests, count,
                                                  dependency, NULL))
                return 0;
        }
    }
    return 1;
}

static int is_base_split_name(const char *name) {
    static const char expected[] = "base.apk";
    size_t i;
    if (name == NULL || strlen(name) != sizeof(expected) - 1u) return 0;
    for (i = 0u; i < sizeof(expected) - 1u; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (ch >= 'A' && ch <= 'Z') ch = (unsigned char)(ch - 'A' + 'a');
        if (ch != (unsigned char)expected[i]) return 0;
    }
    return 1;
}

static ApexAndroidBootStatus inspect_xapk_splits(
    ApexAndroidBootSession *session) {
    ApexAndroidDexArchiveInfo aggregate;
    ApexManifestInfo base_manifest;
    uint32_t i, base_index = UINT32_MAX;
    ApexManifestInfo split_manifests[APEX_XAPK_MAX_SPLITS];
    int base_found = 0;
    memset(&aggregate, 0, sizeof(aggregate));
    memset(&base_manifest, 0, sizeof(base_manifest));
    memset(split_manifests, 0, sizeof(split_manifests));
    aggregate.status = APEX_ANDROID_DEX_OK;

    /*
     * Do not assume ZIP central-directory order. Android's base APK owns the
     * launch activity metadata; config/feature splits may be listed first.
     */
    for (i = 0u; i < session->xapk_stage.staged_split_count; ++i) {
        const ApexXapkStagedSplit *staged = &session->xapk_stage.splits[i];
        char split_path[APEX_ANDROID_BOOT_PATH_CAPACITY];
        ApexPackageInfo split_package;
        int written;
        if (!is_base_split_name(staged->file_name)) continue;
        written = snprintf(split_path, sizeof(split_path), "%s/%s",
            session->xapk_stage_directory, staged->file_name);
        if (written < 0 || (size_t)written >= sizeof(split_path))
            return APEX_ANDROID_BOOT_ERR_XAPK_STAGE;
        if (apex_package_inspect_path(split_path, &split_package) !=
                APEX_PACKAGE_OK ||
            !split_package.zip_valid || !split_package.manifest_parsed)
            return APEX_ANDROID_BOOT_ERR_METADATA;
        base_manifest = split_package.manifest;
        base_index = i;
        base_found = 1;
        break;
    }

    if (!base_found || base_manifest.package_name[0] == '\0' ||
        !base_manifest.has_application || !base_manifest.has_activity ||
        base_manifest.main_activity[0] == '\0')
        return APEX_ANDROID_BOOT_ERR_METADATA;

    for (i = 0u; i < session->xapk_stage.staged_split_count; ++i) {
        const ApexXapkStagedSplit *staged = &session->xapk_stage.splits[i];
        ApexPackageInfo split_package;
        ApexAndroidDexArchiveInfo split_dex;
        char split_path[APEX_ANDROID_BOOT_PATH_CAPACITY];
        int written;

        written = snprintf(split_path, sizeof(split_path), "%s/%s",
            session->xapk_stage_directory, staged->file_name);
        if (written < 0 || (size_t)written >= sizeof(split_path))
            return APEX_ANDROID_BOOT_ERR_XAPK_STAGE;

        if (apex_package_inspect_path(split_path, &split_package) !=
                APEX_PACKAGE_OK ||
            !split_package.zip_valid || !split_package.manifest_parsed ||
            strcmp(split_package.manifest.package_name,
                   base_manifest.package_name) != 0)
            return APEX_ANDROID_BOOT_ERR_METADATA;

        if (base_manifest.has_version_code &&
            split_package.manifest.has_version_code &&
            split_package.manifest.version_code != base_manifest.version_code)
            return APEX_ANDROID_BOOT_ERR_METADATA;

        split_manifests[i] = split_package.manifest;

        if (apex_android_dex_inspect_apk(split_path, &split_dex) !=
            APEX_ANDROID_DEX_OK)
            return split_dex.status == APEX_ANDROID_DEX_ERR_ARCHIVE ?
                APEX_ANDROID_BOOT_ERR_DEX_ARCHIVE :
                APEX_ANDROID_BOOT_ERR_DEX;

        if (split_dex.dex_file_count != split_dex.validated_file_count ||
            split_dex.dex_file_count >
                UINT32_MAX - aggregate.dex_file_count ||
            split_dex.validated_file_count >
                UINT32_MAX - aggregate.validated_file_count ||
            split_dex.total_uncompressed_bytes >
                UINT64_MAX - aggregate.total_uncompressed_bytes)
            return APEX_ANDROID_BOOT_ERR_DEX;

        if (aggregate.validated_file_count == 0u &&
            split_dex.validated_file_count != 0u)
            aggregate.first_version = split_dex.first_version;
        aggregate.dex_file_count += split_dex.dex_file_count;
        aggregate.validated_file_count += split_dex.validated_file_count;
        aggregate.total_uncompressed_bytes +=
            split_dex.total_uncompressed_bytes;
    }

    if (aggregate.dex_file_count != session->package.dex_file_count ||
        aggregate.validated_file_count != aggregate.dex_file_count)
        return APEX_ANDROID_BOOT_ERR_DEX;
    if (!xapk_validate_split_manifest_graph(
            split_manifests, session->xapk_stage.staged_split_count,
            base_index))
        return APEX_ANDROID_BOOT_ERR_METADATA;

    aggregate.status = APEX_ANDROID_DEX_OK;
    session->dex = aggregate;
    session->package.manifest = base_manifest;
    session->package.manifest_parsed = 1u;
    session->package.has_manifest = 1u;
    session->package.manifest_status = APEX_MANIFEST_OK;
    return APEX_ANDROID_BOOT_OK;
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

    if (session->package.is_xapk) {
        ApexAndroidBootStatus status = stage_xapk_splits(session);
        if (status != APEX_ANDROID_BOOT_OK)
            return fail_boot(session, status);
        status = inspect_xapk_splits(session);
        if (status != APEX_ANDROID_BOOT_OK)
            return fail_boot(session, status);
    } else {
        if (!session->package.has_manifest ||
            !session->package.manifest_parsed ||
            !session->package.manifest.has_application ||
            !session->package.manifest.has_activity ||
            session->package.manifest.package_name[0] == '\0' ||
            session->package.manifest.main_activity[0] == '\0')
            return fail_boot(session, APEX_ANDROID_BOOT_ERR_METADATA);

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
                session->dex.dex_file_count)
            return fail_boot(session, APEX_ANDROID_BOOT_ERR_DEX);
    }

    if (!session->package.manifest_parsed ||
        !session->package.manifest.has_application ||
        !session->package.manifest.has_activity ||
        session->package.manifest.package_name[0] == '\0' ||
        session->package.manifest.main_activity[0] == '\0')
        return fail_boot(session, APEX_ANDROID_BOOT_ERR_METADATA);

    session->runtime_status = apex_android_runtime_init_from_manifest_info(
        &session->runtime, &session->package.manifest);
    if (session->runtime_status != APEX_ANDROID_OK)
        return fail_boot(session, APEX_ANDROID_BOOT_ERR_RUNTIME);
    session->state = APEX_ANDROID_BOOT_STATE_RUNTIME_CONFIGURED;

    /*
     * Split APKs are staged and inspected independently, but Android resource
     * tables, split dependencies and one unified asset namespace are not yet
     * merged. NativeActivity still depends on ART, JNI and Android framework.
     * Never label this preflight as an application launch.
     */
    session->state = APEX_ANDROID_BOOT_STATE_BLOCKED_ART;
    session->status = APEX_ANDROID_BOOT_BLOCKED_ART;
    return APEX_ANDROID_BOOT_BLOCKED_ART;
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
            return "blocked: Android ART/DEX";
        case APEX_ANDROID_BOOT_STATE_FAILED: return "boot preflight failed";
        default: return "unknown boot state";
    }
}

const char *apex_android_boot_status_string(ApexAndroidBootStatus status) {
    switch (status) {
        case APEX_ANDROID_BOOT_OK: return "boot preparation completed";
        case APEX_ANDROID_BOOT_BLOCKED_ART:
            return "blocked: Android ART/DEX execution is not implemented";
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
        case APEX_ANDROID_BOOT_ERR_XAPK_STAGE:
            return "XAPK split extraction, identity or staging validation failed";
        default: return "unknown APK boot status";
    }
}
