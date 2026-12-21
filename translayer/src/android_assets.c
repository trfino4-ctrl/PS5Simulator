#include "android_assets.h"

#include <string.h>
#include <sys/stat.h>
#include <limits.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

#define ASSET_SOURCE_DIRECTORY 1u
#define ASSET_SOURCE_APK 2u

static size_t bounded_length(const char *text, size_t capacity) {
    size_t length = 0u;
    if (text == NULL) return capacity;
    while (length < capacity && text[length] != '\0') ++length;
    return length;
}

static int is_valid_relative_path(const char *path) {
    size_t length, segment_start = 0u, i;
    if (path == NULL) return 0;
    length = bounded_length(path, APEX_ASSET_PATH_CAPACITY);
    if (length == 0u || length >= APEX_ASSET_PATH_CAPACITY ||
        path[0] == '/' || path[0] == '\\') return 0;
    for (i = 0u; i <= length; ++i) {
        char c = path[i];
        if (c == '\\' || c == ':' ||
            (c != '\0' && (unsigned char)c < 0x20u)) return 0;
        if (c == '/' || c == '\0') {
            size_t n = i - segment_start;
            if (n == 0u || (n == 1u && path[segment_start] == '.') ||
                (n == 2u && path[segment_start] == '.' &&
                 path[segment_start + 1u] == '.')) return 0;
            segment_start = i + 1u;
        }
    }
    return 1;
}

static ApexAndroidAssetStatus map_zip_status(ApexZipStatus status) {
    switch (status) {
        case APEX_ZIP_OK: return APEX_ASSET_OK;
        case APEX_ZIP_ERR_PATH: return APEX_ASSET_ERR_PATH;
        case APEX_ZIP_ERR_NOT_FOUND: return APEX_ASSET_ERR_NOT_FOUND;
        case APEX_ZIP_ERR_UNSUPPORTED: return APEX_ASSET_ERR_UNSUPPORTED;
        case APEX_ZIP_ERR_CORRUPT:
        case APEX_ZIP_ERR_CHECKSUM: return APEX_ASSET_ERR_CORRUPT;
        case APEX_ZIP_ERR_RANGE: return APEX_ASSET_ERR_RANGE;
        case APEX_ZIP_ERR_ARGUMENT: return APEX_ASSET_ERR_ARGUMENT;
        default: return APEX_ASSET_ERR_IO;
    }
}

ApexAndroidAssetStatus apex_android_asset_manager_init(
    ApexAndroidAssetManager *manager, const char *root_directory) {
    struct stat info;
    size_t length;
    if (manager == NULL || root_directory == NULL) return APEX_ASSET_ERR_ARGUMENT;
    memset(manager, 0, sizeof(*manager));
    length = bounded_length(root_directory, APEX_ASSET_ROOT_CAPACITY);
    if (length == 0u || length >= APEX_ASSET_ROOT_CAPACITY)
        return APEX_ASSET_ERR_ROOT;
    if (stat(root_directory, &info) != 0 || !S_ISDIR(info.st_mode))
        return APEX_ASSET_ERR_ROOT;
    memcpy(manager->root_directory, root_directory, length + 1u);
    while (length > 1u && manager->root_directory[length - 1u] == '/') {
        manager->root_directory[--length] = '\0';
    }
    manager->initialized = 1u;
    manager->source = ASSET_SOURCE_DIRECTORY;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_manager_init_apk(
    ApexAndroidAssetManager *manager, const char *apk_path) {
    ApexZipArchive *archive = NULL;
    ApexZipStatus status;
    if (manager == NULL || apk_path == NULL) return APEX_ASSET_ERR_ARGUMENT;
    memset(manager, 0, sizeof(*manager));
    if (bounded_length(apk_path, APEX_ZIP_ARCHIVE_PATH_CAPACITY) >=
        APEX_ZIP_ARCHIVE_PATH_CAPACITY) return APEX_ASSET_ERR_ROOT;
    status = apex_zip_archive_open(apk_path, &archive);
    if (status != APEX_ZIP_OK) return map_zip_status(status);
    manager->archive = archive;
    manager->initialized = 1u;
    manager->source = ASSET_SOURCE_APK;
    return APEX_ASSET_OK;
}

void apex_android_asset_manager_reset(ApexAndroidAssetManager *manager) {
    if (manager == NULL) return;
    if (manager->archive != NULL) apex_zip_archive_close(manager->archive);
    memset(manager, 0, sizeof(*manager));
}

static int open_asset_beneath_root(const char *root, const char *relative_path) {
    char copy[APEX_ASSET_PATH_CAPACITY];
    char *cursor;
    int directory_fd;
    size_t length = strlen(relative_path);
    if (length >= sizeof(copy)) return -1;
    memcpy(copy, relative_path, length + 1u);
    directory_fd = open(root, O_RDONLY | O_DIRECTORY);
    if (directory_fd < 0) return -1;
    cursor = copy;
    for (;;) {
        char *slash = strchr(cursor, '/');
        int next_fd;
        if (slash != NULL) *slash = '\0';
        if (slash != NULL) {
            next_fd = openat(directory_fd, cursor,
                             O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
            if (next_fd < 0) { close(directory_fd); return -1; }
            close(directory_fd);
            directory_fd = next_fd;
            cursor = slash + 1;
        } else {
            next_fd = openat(directory_fd, cursor,
                             O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
            close(directory_fd);
            return next_fd;
        }
    }
}

ApexAndroidAssetStatus apex_android_asset_open(
    const ApexAndroidAssetManager *manager, const char *relative_path,
    ApexAndroidAsset *asset) {
    int descriptor;
    struct stat info;
    if (asset != NULL) {
        memset(asset, 0, sizeof(*asset));
        asset->descriptor = -1;
    }
    if (manager == NULL || relative_path == NULL || asset == NULL)
        return APEX_ASSET_ERR_ARGUMENT;
    if (!manager->initialized) return APEX_ASSET_ERR_ROOT;
    if (!is_valid_relative_path(relative_path)) return APEX_ASSET_ERR_PATH;

    if (manager->source == ASSET_SOURCE_APK) {
        ApexZipReader *reader = NULL;
        ApexZipEntryInfo entry_info;
        ApexZipStatus zip_status;
        if (manager->archive == NULL) return APEX_ASSET_ERR_ROOT;
        zip_status = apex_zip_entry_open(manager->archive, relative_path,
                                         &reader, &entry_info);
        if (zip_status != APEX_ZIP_OK) return map_zip_status(zip_status);
        asset->zip_reader = reader;
        asset->length = entry_info.uncompressed_size;
        asset->source = ASSET_SOURCE_APK;
        asset->open = 1u;
        return APEX_ASSET_OK;
    }

    if (manager->source != ASSET_SOURCE_DIRECTORY)
        return APEX_ASSET_ERR_ROOT;
    descriptor = open_asset_beneath_root(manager->root_directory, relative_path);
    if (descriptor < 0) return APEX_ASSET_ERR_IO;
    if (fstat(descriptor, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0) {
        close(descriptor); return APEX_ASSET_ERR_IO;
    }
    asset->descriptor = descriptor;
    asset->length = (uint64_t)info.st_size;
    asset->source = ASSET_SOURCE_DIRECTORY;
    asset->open = 1u;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_read(ApexAndroidAsset *asset,
    void *buffer, size_t capacity, size_t *out_read) {
    if (out_read != NULL) *out_read = 0u;
    if (asset == NULL || out_read == NULL || (capacity > 0u && buffer == NULL))
        return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open) return APEX_ASSET_ERR_NOT_OPEN;
    if (asset->position > asset->length) return APEX_ASSET_ERR_CORRUPT;
    if (asset->source == ASSET_SOURCE_APK) {
        size_t count = 0u;
        ApexZipStatus zip_status;
        uint64_t remaining = asset->length - asset->position;
        if (asset->zip_reader == NULL) return APEX_ASSET_ERR_NOT_OPEN;
        if (remaining == 0u) {
            uint8_t probe = 0u;
            zip_status = apex_zip_reader_read(asset->zip_reader, &probe, 1u, &count);
            if (count != 0u) return APEX_ASSET_ERR_CORRUPT;
            return map_zip_status(zip_status);
        }
        if ((uint64_t)capacity > remaining) capacity = (size_t)remaining;
        if (capacity == 0u) return APEX_ASSET_OK;
        zip_status = apex_zip_reader_read(asset->zip_reader, buffer, capacity, &count);
        if ((uint64_t)count > remaining) return APEX_ASSET_ERR_CORRUPT;
        asset->position += count;
        *out_read = count;
        return map_zip_status(zip_status);
    }
    if (asset->source == ASSET_SOURCE_DIRECTORY) {
        ssize_t count;
        uint64_t remaining = asset->length - asset->position;
        if (asset->descriptor < 0) return APEX_ASSET_ERR_NOT_OPEN;
        if (capacity == 0u || remaining == 0u) return APEX_ASSET_OK;
        if ((uint64_t)capacity > remaining) capacity = (size_t)remaining;
        if (capacity > (size_t)(SIZE_MAX >> 1u))
            capacity = (size_t)(SIZE_MAX >> 1u);
        do { count = read(asset->descriptor, buffer, capacity); }
        while (count < 0 && errno == EINTR);
        if (count < 0) return APEX_ASSET_ERR_IO;
        asset->position += (uint64_t)count;
        *out_read = (size_t)count;
        return APEX_ASSET_OK;
    }
    return APEX_ASSET_ERR_NOT_OPEN;
}

ApexAndroidAssetStatus apex_android_asset_seek(ApexAndroidAsset *asset,
    int64_t offset, ApexAndroidAssetSeekWhence whence, uint64_t *out_position) {
    int64_t base, target;
    if (out_position != NULL) *out_position = 0u;
    if (asset == NULL || out_position == NULL) return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open) return APEX_ASSET_ERR_NOT_OPEN;
    if (asset->position > asset->length) return APEX_ASSET_ERR_CORRUPT;
    switch (whence) {
        case APEX_ASSET_SEEK_SET: base = 0; break;
        case APEX_ASSET_SEEK_CUR:
            if (asset->position > (uint64_t)INT64_MAX) return APEX_ASSET_ERR_RANGE;
            base = (int64_t)asset->position; break;
        case APEX_ASSET_SEEK_END:
            if (asset->length > (uint64_t)INT64_MAX) return APEX_ASSET_ERR_RANGE;
            base = (int64_t)asset->length; break;
        default: return APEX_ASSET_ERR_ARGUMENT;
    }
    if ((offset > 0 && base > INT64_MAX - offset) ||
        (offset < 0 && base < INT64_MIN - offset))
        return APEX_ASSET_ERR_RANGE;
    target = base + offset;
    if (target < 0 || (uint64_t)target > asset->length)
        return APEX_ASSET_ERR_RANGE;

    if (asset->source == ASSET_SOURCE_APK) {
        ApexZipStatus status;
        if (asset->zip_reader == NULL) return APEX_ASSET_ERR_NOT_OPEN;
        status = apex_zip_reader_seek(&asset->zip_reader, (uint64_t)target);
        if (status != APEX_ZIP_OK) return map_zip_status(status);
        asset->position = (uint64_t)target;
        *out_position = asset->position;
        return APEX_ASSET_OK;
    }
    if (asset->source == ASSET_SOURCE_DIRECTORY) {
        off_t native_target = (off_t)target;
        off_t result;
        if (asset->descriptor < 0 || native_target < 0 ||
            (int64_t)native_target != target) return APEX_ASSET_ERR_RANGE;
        result = lseek(asset->descriptor, native_target, SEEK_SET);
        if (result < 0 || result != native_target) return APEX_ASSET_ERR_IO;
        asset->position = (uint64_t)result;
        *out_position = asset->position;
        return APEX_ASSET_OK;
    }
    return APEX_ASSET_ERR_NOT_OPEN;
}

ApexAndroidAssetStatus apex_android_asset_tell(
    const ApexAndroidAsset *asset, uint64_t *out_position) {
    off_t position;
    if (out_position != NULL) *out_position = 0u;
    if (asset == NULL || out_position == NULL) return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open) return APEX_ASSET_ERR_NOT_OPEN;
    if (asset->source == ASSET_SOURCE_APK) {
        *out_position = asset->position;
        return APEX_ASSET_OK;
    }
    if (asset->source != ASSET_SOURCE_DIRECTORY || asset->descriptor < 0)
        return APEX_ASSET_ERR_NOT_OPEN;
    position = lseek(asset->descriptor, 0, SEEK_CUR);
    if (position < 0) return APEX_ASSET_ERR_IO;
    *out_position = (uint64_t)position;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_length(
    const ApexAndroidAsset *asset, uint64_t *out_length) {
    if (out_length != NULL) *out_length = 0u;
    if (asset == NULL || out_length == NULL) return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open) return APEX_ASSET_ERR_NOT_OPEN;
    *out_length = asset->length;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_close(ApexAndroidAsset *asset) {
    int result = 0;
    ApexZipStatus zip_status = APEX_ZIP_OK;
    if (asset == NULL) return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open) return APEX_ASSET_ERR_NOT_OPEN;
    if (asset->source == ASSET_SOURCE_APK && asset->zip_reader != NULL) {
        zip_status = apex_zip_reader_close(asset->zip_reader);
        asset->zip_reader = NULL;
    } else if (asset->source == ASSET_SOURCE_DIRECTORY && asset->descriptor >= 0) {
        result = close(asset->descriptor);
    }
    memset(asset, 0, sizeof(*asset));
    asset->descriptor = -1;
    if (zip_status != APEX_ZIP_OK) return map_zip_status(zip_status);
    return result == 0 ? APEX_ASSET_OK : APEX_ASSET_ERR_IO;
}

const char *apex_android_asset_status_string(ApexAndroidAssetStatus status) {
    switch (status) {
        case APEX_ASSET_OK: return "ok";
        case APEX_ASSET_ERR_ARGUMENT: return "invalid argument";
        case APEX_ASSET_ERR_ROOT: return "asset root is not configured or is not a directory";
        case APEX_ASSET_ERR_PATH: return "asset path is invalid or escapes the asset root";
        case APEX_ASSET_ERR_IO: return "asset file I/O failed";
        case APEX_ASSET_ERR_RANGE: return "asset seek is outside the file";
        case APEX_ASSET_ERR_NOT_OPEN: return "asset handle is not open";
        case APEX_ASSET_ERR_NOT_FOUND: return "asset is not present in the APK";
        case APEX_ASSET_ERR_UNSUPPORTED: return "APK entry uses unsupported ZIP features";
        case APEX_ASSET_ERR_CORRUPT: return "APK asset data is corrupt or failed its CRC check";
        default: return "unknown asset status";
    }
}
