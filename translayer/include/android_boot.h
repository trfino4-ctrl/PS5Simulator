#ifndef APEX_ANDROID_BOOT_H
#define APEX_ANDROID_BOOT_H

#include "android_package.h"
#include "android_dex.h"
#include "android_runtime.h"
#include "android_xapk_stage.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_BOOT_PATH_CAPACITY 768u

typedef enum {
    APEX_ANDROID_BOOT_OK = 0,
    APEX_ANDROID_BOOT_BLOCKED_ART = 1,
    APEX_ANDROID_BOOT_BLOCKED_SPLITS = 2,
    APEX_ANDROID_BOOT_ERR_ARGUMENT = -1600,
    APEX_ANDROID_BOOT_ERR_PACKAGE = -1601,
    APEX_ANDROID_BOOT_ERR_METADATA = -1602,
    APEX_ANDROID_BOOT_ERR_RUNTIME = -1603,
    APEX_ANDROID_BOOT_ERR_DEX = -1604,
    APEX_ANDROID_BOOT_ERR_DEX_ARCHIVE = -1605,
    APEX_ANDROID_BOOT_ERR_XAPK_STAGE = -1606
} ApexAndroidBootStatus;

typedef enum {
    APEX_ANDROID_BOOT_STATE_IDLE = 0,
    APEX_ANDROID_BOOT_STATE_VALIDATING,
    APEX_ANDROID_BOOT_STATE_RUNTIME_CONFIGURED,
    APEX_ANDROID_BOOT_STATE_BLOCKED_SPLITS,
    APEX_ANDROID_BOOT_STATE_BLOCKED_ART,
    APEX_ANDROID_BOOT_STATE_FAILED
} ApexAndroidBootState;

/*
 * One package boot attempt. The session owns the validated package summary and
 * its metadata-configured Android runtime. It does not own the source archive.
 * The current implementation deliberately stops before ART/DEX execution:
 * it never reports a package as launched unless a future execution backend
 * completes that stage.
 */
typedef struct {
    ApexAndroidBootState state;
    ApexAndroidBootStatus status;
    ApexPackageStatus package_status;
    ApexAndroidStatus runtime_status;
    char package_path[APEX_ANDROID_BOOT_PATH_CAPACITY];
    ApexPackageInfo package;
    ApexAndroidDexArchiveInfo dex;
    char xapk_stage_directory[APEX_ANDROID_BOOT_PATH_CAPACITY];
    ApexXapkStageReport xapk_stage;
    ApexAndroidRuntime runtime;
} ApexAndroidBootSession;

/*
 * Validate an APK/XAPK, require a parsed application manifest, and configure
 * the Android metadata runtime. XAPK split installation and Android ART/DEX
 * execution are reported as explicit blockers rather than simulated success.
 */
ApexAndroidBootStatus apex_android_boot_prepare(
    ApexAndroidBootSession *session, const char *package_path);
/* Call once before first use; alternatively zero-initialize the session. */
void apex_android_boot_init(ApexAndroidBootSession *session);
void apex_android_boot_reset(ApexAndroidBootSession *session);
const char *apex_android_boot_state_string(ApexAndroidBootState state);
const char *apex_android_boot_status_string(ApexAndroidBootStatus status);

#ifdef __cplusplus
}
#endif

#endif
