#include "android_assets.h"

#include <string.h>
#include <sys/stat.h>
#include <limits.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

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
    return APEX_ASSET_OK;
}

void apex_android_asset_manager_reset(ApexAndroidAssetManager *manager) {
    if (manager != NULL) memset(manager, 0, sizeof(*manager));
}

/* Walk relative to an open directory; no-follow applies to every component. */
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
    if (asset != NULL) { memset(asset, 0, sizeof(*asset)); asset->descriptor = -1; }
    if (manager == NULL || relative_path == NULL || asset == NULL)
        return APEX_ASSET_ERR_ARGUMENT;
    if (!manager->initialized) return APEX_ASSET_ERR_ROOT;
    if (!is_valid_relative_path(relative_path)) return APEX_ASSET_ERR_PATH;
    descriptor = open_asset_beneath_root(manager->root_directory, relative_path);
    if (descriptor < 0) return APEX_ASSET_ERR_IO;
    if (fstat(descriptor, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0) {
        close(descriptor); return APEX_ASSET_ERR_IO;
    }
    asset->descriptor = descriptor;
    asset->length = (uint64_t)info.st_size;
    asset->open = 1u;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_read(ApexAndroidAsset *asset,
    void *buffer, size_t capacity, size_t *out_read) {
    ssize_t count;
    if (out_read != NULL) *out_read = 0u;
    if (asset == NULL || out_read == NULL || (capacity > 0u && buffer == NULL))
        return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open || asset->descriptor < 0) return APEX_ASSET_ERR_NOT_OPEN;
    if (capacity == 0u) return APEX_ASSET_OK;
    /* size_t and ssize_t have matching widths on the PS4 and POSIX hosts. */
    if (capacity > (size_t)(SIZE_MAX >> 1u))
        capacity = (size_t)(SIZE_MAX >> 1u);
    do { count = read(asset->descriptor, buffer, capacity); }
    while (count < 0 && errno == EINTR);
    if (count < 0) return APEX_ASSET_ERR_IO;
    *out_read = (size_t)count;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_seek(ApexAndroidAsset *asset,
    int64_t offset, ApexAndroidAssetSeekWhence whence, uint64_t *out_position) {
    off_t current;
    off_t native_target;
    off_t result;
    int64_t base;
    int64_t target;

    if (out_position != NULL) *out_position = 0u;
    if (asset == NULL || out_position == NULL) return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open || asset->descriptor < 0) return APEX_ASSET_ERR_NOT_OPEN;

    current = lseek(asset->descriptor, 0, SEEK_CUR);
    if (current < 0) return APEX_ASSET_ERR_IO;
    if ((uint64_t)current > (uint64_t)INT64_MAX)
        return APEX_ASSET_ERR_RANGE;

    switch (whence) {
        case APEX_ASSET_SEEK_SET:
            base = 0;
            break;
        case APEX_ASSET_SEEK_CUR:
            base = (int64_t)current;
            break;
        case APEX_ASSET_SEEK_END:
            if (asset->length > (uint64_t)INT64_MAX)
                return APEX_ASSET_ERR_RANGE;
            base = (int64_t)asset->length;
            break;
        default:
            return APEX_ASSET_ERR_ARGUMENT;
    }

    if ((offset > 0 && base > INT64_MAX - offset) ||
        (offset < 0 && base < INT64_MIN - offset))
        return APEX_ASSET_ERR_RANGE;
    target = base + offset;
    if (target < 0 || (uint64_t)target > asset->length)
        return APEX_ASSET_ERR_RANGE;

    native_target = (off_t)target;
    if (native_target < 0 || (int64_t)native_target != target)
        return APEX_ASSET_ERR_RANGE;
    result = lseek(asset->descriptor, native_target, SEEK_SET);
    if (result < 0 || result != native_target)
        return APEX_ASSET_ERR_IO;

    *out_position = (uint64_t)result;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_tell(
    const ApexAndroidAsset *asset, uint64_t *out_position) {
    off_t position;
    if (out_position != NULL) *out_position = 0u;
    if (asset == NULL || out_position == NULL) return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open || asset->descriptor < 0) return APEX_ASSET_ERR_NOT_OPEN;
    position = lseek(asset->descriptor, 0, SEEK_CUR);
    if (position < 0) return APEX_ASSET_ERR_IO;
    *out_position = (uint64_t)position;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_length(
    const ApexAndroidAsset *asset, uint64_t *out_length) {
    if (out_length != NULL) *out_length = 0u;
    if (asset == NULL || out_length == NULL) return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open || asset->descriptor < 0) return APEX_ASSET_ERR_NOT_OPEN;
    *out_length = asset->length;
    return APEX_ASSET_OK;
}

ApexAndroidAssetStatus apex_android_asset_close(ApexAndroidAsset *asset) {
    int result;
    if (asset == NULL) return APEX_ASSET_ERR_ARGUMENT;
    if (!asset->open || asset->descriptor < 0) return APEX_ASSET_ERR_NOT_OPEN;
    result = close(asset->descriptor);
    memset(asset, 0, sizeof(*asset));
    asset->descriptor = -1;
    return result == 0 ? APEX_ASSET_OK : APEX_ASSET_ERR_IO;
}

const char *apex_android_asset_status_string(
    ApexAndroidAssetStatus status) {
    switch (status) {
        case APEX_ASSET_OK: return "ok";
        case APEX_ASSET_ERR_ARGUMENT: return "invalid argument";
        case APEX_ASSET_ERR_ROOT: return "asset root is not configured or is not a directory";
        case APEX_ASSET_ERR_PATH: return "asset path is invalid or escapes the asset root";
        case APEX_ASSET_ERR_IO: return "asset file I/O failed";
        case APEX_ASSET_ERR_RANGE: return "asset seek is outside the file";
        case APEX_ASSET_ERR_NOT_OPEN: return "asset handle is not open";
        default: return "unknown asset status";
    }
}
