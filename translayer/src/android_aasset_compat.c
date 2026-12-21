#include "android_aasset_compat.h"

#include <stdio.h>

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>

struct ApexAndroidAAsset {
    ApexAndroidAsset file;
    ApexAndroidAAssetMode mode;
    void *buffer;
};

ApexAndroidAAsset *apex_android_aasset_open(
    const ApexAndroidAssetManager *manager, const char *filename, int mode) {
    ApexAndroidAAsset *asset;

    if (manager == NULL || filename == NULL ||
        mode < APEX_AASSET_MODE_UNKNOWN ||
        mode > APEX_AASSET_MODE_BUFFER) return NULL;

    asset = (ApexAndroidAAsset *)calloc(1u, sizeof(*asset));
    if (asset == NULL) return NULL;

    if (apex_android_asset_open(manager, filename, &asset->file) !=
        APEX_ASSET_OK) {
        free(asset);
        return NULL;
    }
    asset->mode = (ApexAndroidAAssetMode)mode;
    return asset;
}

void apex_android_aasset_close(ApexAndroidAAsset *asset) {
    if (asset == NULL) return;
    if (asset->file.open) (void)apex_android_asset_close(&asset->file);
    free(asset->buffer);
    free(asset);
}

int apex_android_aasset_read(ApexAndroidAAsset *asset, void *buffer,
                             size_t count) {
    size_t bytes_read = 0u;
    ApexAndroidAssetStatus status;

    if (asset == NULL || (count > 0u && buffer == NULL) ||
        count > (size_t)INT_MAX) return -1;

    status = apex_android_asset_read(&asset->file, buffer, count, &bytes_read);
    if (status != APEX_ASSET_OK || bytes_read > (size_t)INT_MAX) return -1;
    return (int)bytes_read;
}

int64_t apex_android_aasset_seek64(ApexAndroidAAsset *asset,
    int64_t offset, int whence) {
    ApexAndroidAssetSeekWhence translated;
    uint64_t position = 0u;

    if (asset == NULL) return -1;
    switch (whence) {
        case SEEK_SET:
            translated = APEX_ASSET_SEEK_SET;
            break;
        case SEEK_CUR:
            translated = APEX_ASSET_SEEK_CUR;
            break;
        case SEEK_END:
            translated = APEX_ASSET_SEEK_END;
            break;
        default:
            return -1;
    }

    if (apex_android_asset_seek(&asset->file, offset, translated, &position) !=
        APEX_ASSET_OK || position > (uint64_t)INT64_MAX) return -1;
    return (int64_t)position;
}

int64_t apex_android_aasset_get_length64(ApexAndroidAAsset *asset) {
    uint64_t length = 0u;

    if (asset == NULL ||
        apex_android_asset_length(&asset->file, &length) != APEX_ASSET_OK ||
        length > (uint64_t)INT64_MAX) return -1;
    return (int64_t)length;
}

int64_t apex_android_aasset_get_remaining_length64(
    ApexAndroidAAsset *asset) {
    uint64_t length = 0u;
    uint64_t position = 0u;

    if (asset == NULL ||
        apex_android_asset_length(&asset->file, &length) != APEX_ASSET_OK ||
        apex_android_asset_tell(&asset->file, &position) != APEX_ASSET_OK ||
        position > length || length - position > (uint64_t)INT64_MAX)
        return -1;
    return (int64_t)(length - position);
}

const void *apex_android_aasset_get_buffer(ApexAndroidAAsset *asset) {
    uint64_t length = 0u;
    uint64_t original_position = 0u;
    uint64_t seek_position = 0u;
    size_t filled = 0u;
    void *buffer;

    if (asset == NULL) return NULL;
    if (asset->buffer != NULL) return asset->buffer;

    if (apex_android_asset_length(&asset->file, &length) != APEX_ASSET_OK ||
        length > (uint64_t)SIZE_MAX ||
        apex_android_asset_tell(&asset->file, &original_position) != APEX_ASSET_OK ||
        original_position > (uint64_t)INT64_MAX)
        return NULL;

    buffer = malloc(length == 0u ? 1u : (size_t)length);
    if (buffer == NULL) return NULL;

    if (apex_android_asset_seek(&asset->file, 0, APEX_ASSET_SEEK_SET,
                                &seek_position) != APEX_ASSET_OK) {
        free(buffer);
        return NULL;
    }

    while (filled < (size_t)length) {
        size_t bytes_read = 0u;
        size_t remaining = (size_t)length - filled;
        size_t request = remaining > (size_t)INT_MAX ?
                         (size_t)INT_MAX : remaining;
        ApexAndroidAssetStatus status = apex_android_asset_read(
            &asset->file, (uint8_t *)buffer + filled, request, &bytes_read);

        if (status != APEX_ASSET_OK || bytes_read == 0u) {
            (void)apex_android_asset_seek(&asset->file,
                (int64_t)original_position, APEX_ASSET_SEEK_SET,
                &seek_position);
            free(buffer);
            return NULL;
        }
        filled += bytes_read;
    }

    if (apex_android_asset_seek(&asset->file, (int64_t)original_position,
                                APEX_ASSET_SEEK_SET,
                                &seek_position) != APEX_ASSET_OK) {
        free(buffer);
        return NULL;
    }

    asset->buffer = buffer;
    return asset->buffer;
}

int apex_android_aasset_is_allocated(ApexAndroidAAsset *asset) {
    return asset != NULL && asset->buffer != NULL ? 1 : 0;
}
