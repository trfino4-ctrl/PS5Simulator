#include "android_dex.h"
#include "android_zip.h"

#include <stdlib.h>
#include <string.h>

static int is_classes_dex_entry(const char *name) {
    size_t i, length;
    if (name == NULL || strncmp(name, "classes", 7u) != 0)
        return 0;
    length = strlen(name);
    if (length < 11u || name[length - 4u] != '.' ||
        (name[length - 3u] != 'd' && name[length - 3u] != 'D') ||
        (name[length - 2u] != 'e' && name[length - 2u] != 'E') ||
        (name[length - 1u] != 'x' && name[length - 1u] != 'X'))
        return 0;
    if (length == 11u) return 1; /* classes.dex */
    for (i = 7u; i < length - 4u; ++i) {
        if (name[i] < '0' || name[i] > '9') return 0;
    }
    return i > 7u;
}

static ApexAndroidDexStatus map_zip_error(ApexZipStatus status) {
    if (status == APEX_ZIP_ERR_LIMIT || status == APEX_ZIP_ERR_MEMORY)
        return APEX_ANDROID_DEX_ERR_LIMIT;
    return APEX_ANDROID_DEX_ERR_ARCHIVE;
}

ApexAndroidDexStatus apex_android_dex_image_open_apk_entry(
    const char *apk_path, const char *entry_name, uint64_t max_bytes,
    ApexAndroidDexImage *out_image) {
    ApexZipArchive *archive = NULL;
    ApexZipReader *reader = NULL;
    ApexZipEntryInfo entry;
    ApexAndroidDexImage image;
    ApexZipStatus zip_status;
    ApexAndroidDexStatus status;
    uint64_t written = 0u;

    if (out_image != NULL) memset(out_image, 0, sizeof(*out_image));
    if (apk_path == NULL || apk_path[0] == '\0' ||
        entry_name == NULL || out_image == NULL || max_bytes == 0u)
        return APEX_ANDROID_DEX_ERR_ARGUMENT;
    if (!is_classes_dex_entry(entry_name))
        return APEX_ANDROID_DEX_ERR_ARGUMENT;

    memset(&image, 0, sizeof(image));
    if (max_bytes > APEX_ANDROID_DEX_MAX_TOTAL_BYTES)
        max_bytes = APEX_ANDROID_DEX_MAX_TOTAL_BYTES;

    zip_status = apex_zip_archive_open(apk_path, &archive);
    if (zip_status != APEX_ZIP_OK)
        return map_zip_error(zip_status);

    zip_status = apex_zip_entry_open(archive, entry_name, &reader, &entry);
    if (zip_status != APEX_ZIP_OK) {
        apex_zip_archive_close(archive);
        return map_zip_error(zip_status);
    }
    if (entry.is_directory || entry.uncompressed_size <
            APEX_ANDROID_DEX_HEADER_SIZE ||
        entry.uncompressed_size > max_bytes ||
        entry.uncompressed_size > (uint64_t)SIZE_MAX) {
        status = entry.uncompressed_size > max_bytes ||
                 entry.uncompressed_size > (uint64_t)SIZE_MAX ?
                 APEX_ANDROID_DEX_ERR_LIMIT :
                 APEX_ANDROID_DEX_ERR_TRUNCATED;
        (void)apex_zip_reader_close(reader);
        apex_zip_archive_close(archive);
        return status;
    }

    image.size = (size_t)entry.uncompressed_size;
    image.data = (uint8_t *)malloc(image.size);
    if (image.data == NULL) {
        (void)apex_zip_reader_close(reader);
        apex_zip_archive_close(archive);
        return APEX_ANDROID_DEX_ERR_LIMIT;
    }

    while (written < entry.uncompressed_size) {
        size_t request = entry.uncompressed_size - written > 32768u ?
                         32768u : (size_t)(entry.uncompressed_size - written);
        size_t count = 0u;
        zip_status = apex_zip_reader_read(
            reader, image.data + (size_t)written, request, &count);
        if (zip_status != APEX_ZIP_OK || count == 0u ||
            (uint64_t)count > entry.uncompressed_size - written) {
            status = zip_status == APEX_ZIP_OK ?
                     APEX_ANDROID_DEX_ERR_ARCHIVE : map_zip_error(zip_status);
            goto cleanup;
        }
        written += (uint64_t)count;
    }

    if (apex_zip_reader_close(reader) != APEX_ZIP_OK) {
        reader = NULL;
        status = APEX_ANDROID_DEX_ERR_ARCHIVE;
        goto cleanup;
    }
    reader = NULL;

    status = apex_android_dex_inspect_buffer(
        image.data, image.size, &image.info);
    if (status != APEX_ANDROID_DEX_OK)
        goto cleanup;

    apex_zip_archive_close(archive);
    *out_image = image;
    return APEX_ANDROID_DEX_OK;

cleanup:
    if (reader != NULL)
        (void)apex_zip_reader_close(reader);
    apex_zip_archive_close(archive);
    free(image.data);
    return status;
}


ApexAndroidDexStatus apex_android_dex_image_open_class_apk(
    const char *apk_path, const char *class_descriptor, uint64_t max_bytes,
    ApexAndroidDexImage *out_image, char *out_entry_name,
    size_t entry_name_capacity) {
    ApexZipArchive *archive = NULL;
    ApexAndroidDexImage selected;
    ApexZipStatus zip_status;
    uint32_t entry_count = 0u, i;
    ApexAndroidDexStatus status = APEX_ANDROID_DEX_ERR_CLASS_NOT_FOUND;

    if (out_image != NULL) memset(out_image, 0, sizeof(*out_image));
    if (out_entry_name != NULL && entry_name_capacity != 0u)
        out_entry_name[0] = '\0';
    if (apk_path == NULL || apk_path[0] == '\0' ||
        class_descriptor == NULL || class_descriptor[0] == '\0' ||
        max_bytes == 0u || out_image == NULL ||
        (out_entry_name != NULL && entry_name_capacity == 0u))
        return APEX_ANDROID_DEX_ERR_ARGUMENT;

    zip_status = apex_zip_archive_open(apk_path, &archive);
    if (zip_status != APEX_ZIP_OK)
        return map_zip_error(zip_status);
    zip_status = apex_zip_archive_entry_count(archive, &entry_count);
    if (zip_status != APEX_ZIP_OK) {
        apex_zip_archive_close(archive);
        return map_zip_error(zip_status);
    }

    memset(&selected, 0, sizeof(selected));
    for (i = 0u; i < entry_count; ++i) {
        ApexZipEntryInfo entry;
        uint32_t class_idx = UINT32_MAX;
        zip_status = apex_zip_archive_entry_info(archive, i, &entry);
        if (zip_status != APEX_ZIP_OK) {
            /* Unrelated APK entries may use ZIP features outside this reader. */
            continue;
        }
        if (entry.is_directory || !is_classes_dex_entry(entry.name))
            continue;

        status = apex_android_dex_image_open_apk_entry(
            apk_path, entry.name, max_bytes, &selected);
        if (status != APEX_ANDROID_DEX_OK) {
            apex_zip_archive_close(archive);
            return status;
        }
        status = apex_android_dex_find_class_by_descriptor(
            selected.data, selected.size, class_descriptor, &class_idx);
        if (status == APEX_ANDROID_DEX_OK) {
            size_t name_length = strlen(entry.name);
            if (out_entry_name != NULL) {
                if (name_length >= entry_name_capacity) {
                    apex_android_dex_image_close(&selected);
                    apex_zip_archive_close(archive);
                    return APEX_ANDROID_DEX_ERR_LIMIT;
                }
                memcpy(out_entry_name, entry.name, name_length + 1u);
            }
            apex_zip_archive_close(archive);
            *out_image = selected;
            return APEX_ANDROID_DEX_OK;
        }
        apex_android_dex_image_close(&selected);
        if (status != APEX_ANDROID_DEX_ERR_CLASS_NOT_FOUND) {
            apex_zip_archive_close(archive);
            return status;
        }
    }

    apex_zip_archive_close(archive);
    return status;
}

void apex_android_dex_image_close(ApexAndroidDexImage *image) {
    if (image == NULL) return;
    free(image->data);
    memset(image, 0, sizeof(*image));
}

ApexAndroidDexStatus apex_android_dex_image_find_method(
    const ApexAndroidDexImage *image, const char *class_descriptor,
    const char *method_name, uint32_t prototype_idx,
    ApexAndroidDexMethodInfo *out_info) {
    uint32_t class_idx = UINT32_MAX;
    ApexAndroidDexStatus status;
    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (image == NULL || image->data == NULL || image->size == 0u ||
        class_descriptor == NULL || method_name == NULL || out_info == NULL)
        return APEX_ANDROID_DEX_ERR_ARGUMENT;

    status = apex_android_dex_find_class_by_descriptor(
        image->data, image->size, class_descriptor, &class_idx);
    if (status != APEX_ANDROID_DEX_OK) return status;
    return apex_android_dex_find_method_by_name(
        image->data, image->size, class_idx, method_name,
        prototype_idx, out_info);
}
