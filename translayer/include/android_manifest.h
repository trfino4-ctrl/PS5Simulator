#ifndef APEX_ANDROID_MANIFEST_H
#define APEX_ANDROID_MANIFEST_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_MANIFEST_PACKAGE_CAPACITY 128u
#define APEX_MANIFEST_COMPONENT_CAPACITY 192u
#define APEX_MANIFEST_SPLIT_CAPACITY 128u
#define APEX_MANIFEST_MAX_USES_SPLITS 8u

typedef enum {
    APEX_MANIFEST_OK = 0,
    APEX_MANIFEST_ERR_ARGUMENT = -600,
    APEX_MANIFEST_ERR_FORMAT = -601,
    APEX_MANIFEST_ERR_RANGE = -602,
    APEX_MANIFEST_ERR_LIMIT = -603,
    APEX_MANIFEST_ERR_STRING = -604,
    APEX_MANIFEST_ERR_REQUIRED = -605,
    APEX_MANIFEST_ERR_DUPLICATE = -606
} ApexManifestStatus;

typedef struct {
    char package_name[APEX_MANIFEST_PACKAGE_CAPACITY];
    char main_activity[APEX_MANIFEST_COMPONENT_CAPACITY];
    char split_name[APEX_MANIFEST_SPLIT_CAPACITY];
    char config_for_split[APEX_MANIFEST_SPLIT_CAPACITY];
    char uses_splits[APEX_MANIFEST_MAX_USES_SPLITS][APEX_MANIFEST_SPLIT_CAPACITY];
    uint32_t version_code;
    uint32_t min_sdk;
    uint32_t target_sdk;
    uint8_t has_version_code;
    uint8_t has_min_sdk;
    uint8_t has_target_sdk;
    uint8_t has_application;
    uint8_t has_activity;
    uint8_t has_native_activity;
    uint8_t has_split;
    uint8_t has_config_for_split;
    uint8_t has_is_feature_split;
    uint8_t is_feature_split;
    uint8_t has_application_has_code;
    uint8_t application_has_code;
    uint8_t uses_split_count;
} ApexManifestInfo;

/*
 * Parse an Android compiled binary XML (AXML) AndroidManifest.xml buffer.
 * This is a bounded metadata parser, not a resource-table resolver. It reads
 * package, versionCode, minSdkVersion, targetSdkVersion and activity names.
 * Resource references that require resources.arsc are not resolved.
 */
ApexManifestStatus apex_manifest_parse(const uint8_t *data, size_t size,
                                        ApexManifestInfo *out);
const char *apex_manifest_status_string(ApexManifestStatus status);

#ifdef __cplusplus
}
#endif

#endif
