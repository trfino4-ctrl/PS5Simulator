#ifndef APEX_ANDROID_AASSET_COMPAT_H
#define APEX_ANDROID_AASSET_COMPAT_H

#include "android_assets.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Numeric access-mode hints match the public Android NDK AAsset API. */
typedef enum {
    APEX_AASSET_MODE_UNKNOWN = 0,
    APEX_AASSET_MODE_RANDOM = 1,
    APEX_AASSET_MODE_STREAMING = 2,
    APEX_AASSET_MODE_BUFFER = 3
} ApexAndroidAAssetMode;

typedef struct ApexAndroidAAsset ApexAndroidAAsset;

/*
 * Namespaced host-side facade. This deliberately does not claim to export
 * Android's libandroid.so ABI or install guest AArch64 symbol trampolines.
 */
ApexAndroidAAsset *apex_android_aasset_open(
    const ApexAndroidAssetManager *manager, const char *filename, int mode);
void apex_android_aasset_close(ApexAndroidAAsset *asset);
int apex_android_aasset_read(ApexAndroidAAsset *asset, void *buffer,
                             size_t count);
int64_t apex_android_aasset_seek64(ApexAndroidAAsset *asset,
    int64_t offset, int whence);
int64_t apex_android_aasset_get_length64(ApexAndroidAAsset *asset);
int64_t apex_android_aasset_get_remaining_length64(
    ApexAndroidAAsset *asset);
const void *apex_android_aasset_get_buffer(ApexAndroidAAsset *asset);
int apex_android_aasset_is_allocated(ApexAndroidAAsset *asset);

#ifdef __cplusplus
}
#endif

#endif
