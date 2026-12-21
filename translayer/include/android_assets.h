#ifndef APEX_ANDROID_ASSETS_H
#define APEX_ANDROID_ASSETS_H

#include <stddef.h>
#include <stdint.h>
#include "android_zip.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ASSET_ROOT_CAPACITY 512u
#define APEX_ASSET_PATH_CAPACITY 512u

typedef enum {
    APEX_ASSET_OK = 0,
    APEX_ASSET_ERR_ARGUMENT = -900,
    APEX_ASSET_ERR_ROOT = -901,
    APEX_ASSET_ERR_PATH = -902,
    APEX_ASSET_ERR_IO = -903,
    APEX_ASSET_ERR_RANGE = -904,
    APEX_ASSET_ERR_NOT_OPEN = -905,
    APEX_ASSET_ERR_NOT_FOUND = -906,
    APEX_ASSET_ERR_UNSUPPORTED = -907,
    APEX_ASSET_ERR_CORRUPT = -908
} ApexAndroidAssetStatus;

typedef enum {
    APEX_ASSET_SEEK_SET = 0,
    APEX_ASSET_SEEK_CUR = 1,
    APEX_ASSET_SEEK_END = 2
} ApexAndroidAssetSeekWhence;

typedef struct {
    char root_directory[APEX_ASSET_ROOT_CAPACITY];
    ApexZipArchive *archive;
    uint8_t initialized;
    uint8_t source;
} ApexAndroidAssetManager;

/* Caller-owned handle; do not copy it while open. */
typedef struct {
    int descriptor;
    uint64_t length;
    uint64_t position;
    ApexZipReader *zip_reader;
    uint8_t open;
    uint8_t source;
} ApexAndroidAsset;

ApexAndroidAssetStatus apex_android_asset_manager_init(
    ApexAndroidAssetManager *manager, const char *root_directory);
/* Opens an APK as the backing asset archive; XAPK containers are not accepted here. */
ApexAndroidAssetStatus apex_android_asset_manager_init_apk(
    ApexAndroidAssetManager *manager, const char *apk_path);
void apex_android_asset_manager_reset(ApexAndroidAssetManager *manager);
ApexAndroidAssetStatus apex_android_asset_open(
    const ApexAndroidAssetManager *manager, const char *relative_path,
    ApexAndroidAsset *asset);
ApexAndroidAssetStatus apex_android_asset_read(ApexAndroidAsset *asset,
    void *buffer, size_t capacity, size_t *out_read);
ApexAndroidAssetStatus apex_android_asset_seek(ApexAndroidAsset *asset,
    int64_t offset, ApexAndroidAssetSeekWhence whence,
    uint64_t *out_position);
ApexAndroidAssetStatus apex_android_asset_tell(
    const ApexAndroidAsset *asset, uint64_t *out_position);
ApexAndroidAssetStatus apex_android_asset_length(
    const ApexAndroidAsset *asset, uint64_t *out_length);
ApexAndroidAssetStatus apex_android_asset_close(ApexAndroidAsset *asset);

const char *apex_android_asset_status_string(
    ApexAndroidAssetStatus status);

#ifdef __cplusplus
}
#endif
#endif
