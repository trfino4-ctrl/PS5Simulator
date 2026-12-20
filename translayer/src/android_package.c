#include "android_package.h"

#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ZIP_EOCD_SIGNATURE UINT32_C(0x06054b50)
#define ZIP_CENTRAL_SIGNATURE UINT32_C(0x02014b50)
#define ZIP_LOCAL_SIGNATURE UINT32_C(0x04034b50)
#define ZIP_EOCD_MIN_SIZE 22u
#define ZIP_EOCD_MAX_TAIL 65557u
#define ZIP_CENTRAL_HEADER_SIZE 46u
#define ZIP_LOCAL_HEADER_SIZE 30u
#define ZIP_NAME_CAPACITY 512u

typedef struct {
    uint64_t central_offset;
    uint64_t central_size;
    uint16_t entry_count;
} ZipIndex;

static uint16_t read_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int range_valid(uint64_t total, uint64_t offset, uint64_t length) {
    return offset <= total && length <= total - offset;
}

static int read_at(FILE *file, uint64_t base, uint64_t region_size,
                   uint64_t offset, void *buffer, size_t length) {
    uint64_t absolute;
    if (!file || !buffer || !range_valid(region_size, offset, (uint64_t)length))
        return 0;
    if (base > UINT64_MAX - offset) return 0;
    absolute = base + offset;
    if (absolute > (uint64_t)LONG_MAX) return 0;
    if (fseek(file, (long)absolute, SEEK_SET) != 0) return 0;
    return fread(buffer, 1, length, file) == length;
}

static int add_u32(uint32_t *value, uint32_t amount) {
    if (*value > UINT32_MAX - amount) return 0;
    *value += amount;
    return 1;
}

static int add_u64(uint64_t *value, uint64_t amount) {
    if (*value > UINT64_MAX - amount) return 0;
    *value += amount;
    return 1;
}

static int has_suffix_ci(const char *value, const char *suffix) {
    size_t value_length, suffix_length, i;
    if (!value || !suffix) return 0;
    value_length = strlen(value);
    suffix_length = strlen(suffix);
    if (value_length < suffix_length) return 0;
    value += value_length - suffix_length;
    for (i = 0; i < suffix_length; ++i) {
        if (tolower((unsigned char)value[i]) !=
            tolower((unsigned char)suffix[i])) return 0;
    }
    return 1;
}

static int starts_with(const char *value, const char *prefix) {
    size_t length = strlen(prefix);
    return strncmp(value, prefix, length) == 0;
}

static ApexPackageStatus find_zip_index(FILE *file, uint64_t base,
                                        uint64_t region_size, ZipIndex *out) {
    uint64_t tail_size;
    uint64_t tail_offset;
    uint8_t *tail;
    long cursor;
    long eocd = -1;
    uint16_t disk_number, central_disk, disk_entries, total_entries;
    uint32_t central_size, central_offset;

    if (!file || !out) return APEX_PACKAGE_ERR_ARGUMENT;
    if (region_size < ZIP_EOCD_MIN_SIZE) return APEX_PACKAGE_ERR_CORRUPT;

    tail_size = region_size < ZIP_EOCD_MAX_TAIL ?
                region_size : ZIP_EOCD_MAX_TAIL;
    tail_offset = region_size - tail_size;
    if (tail_size > (uint64_t)SIZE_MAX) return APEX_PACKAGE_ERR_LIMIT;
    tail = (uint8_t *)malloc((size_t)tail_size);
    if (!tail) return APEX_PACKAGE_ERR_IO;
    if (!read_at(file, base, region_size, tail_offset, tail, (size_t)tail_size)) {
        free(tail);
        return APEX_PACKAGE_ERR_IO;
    }

    for (cursor = (long)tail_size - (long)ZIP_EOCD_MIN_SIZE;
         cursor >= 0; --cursor) {
        if (read_u32(tail + cursor) == ZIP_EOCD_SIGNATURE &&
            (uint64_t)cursor + ZIP_EOCD_MIN_SIZE +
                read_u16(tail + cursor + 20) == tail_size) {
            eocd = cursor;
            break;
        }
    }
    if (eocd < 0) {
        free(tail);
        return APEX_PACKAGE_ERR_CORRUPT;
    }

    disk_number = read_u16(tail + eocd + 4);
    central_disk = read_u16(tail + eocd + 6);
    disk_entries = read_u16(tail + eocd + 8);
    total_entries = read_u16(tail + eocd + 10);
    central_size = read_u32(tail + eocd + 12);
    central_offset = read_u32(tail + eocd + 16);

    if (disk_number != 0 || central_disk != 0 || disk_entries != total_entries) {
        free(tail);
        return APEX_PACKAGE_ERR_UNSUPPORTED;
    }
    if (total_entries == UINT16_MAX || central_size == UINT32_MAX ||
        central_offset == UINT32_MAX) {
        free(tail);
        return APEX_PACKAGE_ERR_UNSUPPORTED;
    }
    if (!range_valid(region_size, central_offset, central_size) ||
        (uint64_t)central_offset + central_size >
            tail_offset + (uint64_t)eocd) {
        free(tail);
        return APEX_PACKAGE_ERR_CORRUPT;
    }

    out->central_offset = central_offset;
    out->central_size = central_size;
    out->entry_count = total_entries;
    free(tail);
    return APEX_PACKAGE_OK;
}

static ApexPackageStatus scan_apk_archive(FILE *file, uint64_t base,
                                         uint64_t region_size,
                                         ApexPackageInfo *info) {
    ZipIndex index;
    ApexPackageStatus status;
    uint64_t cursor = 0;
    uint32_t n;

    status = find_zip_index(file, base, region_size, &index);
    if (status != APEX_PACKAGE_OK) return status;
    if (!add_u32(&info->apk_entries, index.entry_count))
        return APEX_PACKAGE_ERR_LIMIT;

    for (n = 0; n < index.entry_count; ++n) {
        uint8_t header[ZIP_CENTRAL_HEADER_SIZE];
        uint8_t name_buffer[ZIP_NAME_CAPACITY];
        uint16_t name_length, extra_length, comment_length;
        uint32_t uncompressed_size;
        char name[ZIP_NAME_CAPACITY];

        if (!range_valid(index.central_size, cursor, sizeof(header)) ||
            !read_at(file, base, region_size,
                     index.central_offset + cursor, header, sizeof(header)))
            return APEX_PACKAGE_ERR_CORRUPT;
        if (read_u32(header) != ZIP_CENTRAL_SIGNATURE)
            return APEX_PACKAGE_ERR_CORRUPT;

        name_length = read_u16(header + 28);
        extra_length = read_u16(header + 30);
        comment_length = read_u16(header + 32);
        if (!range_valid(index.central_size, cursor,
                         ZIP_CENTRAL_HEADER_SIZE +
                         (uint64_t)name_length + extra_length + comment_length))
            return APEX_PACKAGE_ERR_CORRUPT;

        if (name_length == 0 || name_length >= ZIP_NAME_CAPACITY) {
            cursor += ZIP_CENTRAL_HEADER_SIZE + (uint64_t)name_length +
                      extra_length + comment_length;
            continue;
        }
        if (!read_at(file, base, region_size,
                     index.central_offset + cursor + ZIP_CENTRAL_HEADER_SIZE,
                     name_buffer, name_length))
            return APEX_PACKAGE_ERR_IO;
        memcpy(name, name_buffer, name_length);
        name[name_length] = '\0';
        uncompressed_size = read_u32(header + 24);

        if (strcmp(name, "AndroidManifest.xml") == 0) {
            if (!add_u32(&info->manifest_count, 1)) return APEX_PACKAGE_ERR_LIMIT;
            info->has_manifest = 1;
        }
        if ((strcmp(name, "classes.dex") == 0 ||
             (starts_with(name, "classes") && has_suffix_ci(name, ".dex")))) {
            if (!add_u32(&info->dex_file_count, 1)) return APEX_PACKAGE_ERR_LIMIT;
            info->has_dex = 1;
        }

        if (starts_with(name, "lib/arm64-v8a/") && has_suffix_ci(name, ".so")) {
            if (!add_u32(&info->arm64_library_count, 1) ||
                !add_u64(&info->native_library_bytes, uncompressed_size))
                return APEX_PACKAGE_ERR_LIMIT;
        } else if (starts_with(name, "lib/x86_64/") && has_suffix_ci(name, ".so")) {
            if (!add_u32(&info->x86_64_library_count, 1) ||
                !add_u64(&info->native_library_bytes, uncompressed_size))
                return APEX_PACKAGE_ERR_LIMIT;
        } else if (starts_with(name, "lib/armeabi-v7a/") && has_suffix_ci(name, ".so")) {
            if (!add_u32(&info->armv7_library_count, 1) ||
                !add_u64(&info->native_library_bytes, uncompressed_size))
                return APEX_PACKAGE_ERR_LIMIT;
        }

        if (starts_with(name, "assets/")) {
            if (!add_u32(&info->asset_file_count, 1) ||
                !add_u64(&info->asset_bytes, uncompressed_size))
                return APEX_PACKAGE_ERR_LIMIT;
            if (has_suffix_ci(name, ".pack") || has_suffix_ci(name, ".dat") ||
                has_suffix_ci(name, ".amct")) {
                if (!add_u32(&info->packed_asset_count, 1))
                    return APEX_PACKAGE_ERR_LIMIT;
            }
        }

        cursor += ZIP_CENTRAL_HEADER_SIZE + (uint64_t)name_length +
                  extra_length + comment_length;
    }
    return APEX_PACKAGE_OK;
}

static ApexPackageStatus inspect_nested_apk(FILE *file, uint64_t outer_base,
                                            uint64_t outer_size,
                                            const uint8_t *central_header,
                                            const char *central_name,
                                            ApexPackageInfo *info) {
    uint8_t local[ZIP_LOCAL_HEADER_SIZE];
    uint8_t local_name[ZIP_NAME_CAPACITY];
    uint16_t flags, method, local_name_length, local_extra_length;
    uint32_t compressed_size, uncompressed_size, local_compressed, local_uncompressed;
    uint32_t local_offset;
    uint64_t data_offset;
    ApexPackageInfo before = *info;

    flags = read_u16(central_header + 8);
    method = read_u16(central_header + 10);
    compressed_size = read_u32(central_header + 20);
    uncompressed_size = read_u32(central_header + 24);
    local_offset = read_u32(central_header + 42);

    if ((flags & 1u) != 0 || method != 0 || compressed_size != uncompressed_size)
        return APEX_PACKAGE_ERR_UNSUPPORTED;
    if (!read_at(file, outer_base, outer_size, local_offset, local, sizeof(local)) ||
        read_u32(local) != ZIP_LOCAL_SIGNATURE)
        return APEX_PACKAGE_ERR_CORRUPT;

    if (read_u16(local + 6) & 1u) return APEX_PACKAGE_ERR_UNSUPPORTED;
    if (read_u16(local + 8) != method) return APEX_PACKAGE_ERR_CORRUPT;
    local_compressed = read_u32(local + 18);
    local_uncompressed = read_u32(local + 22);
    local_name_length = read_u16(local + 26);
    local_extra_length = read_u16(local + 28);

    if (local_name_length == 0 || local_name_length >= ZIP_NAME_CAPACITY ||
        local_name_length != strlen(central_name))
        return APEX_PACKAGE_ERR_CORRUPT;
    if (!read_at(file, outer_base, outer_size,
                 (uint64_t)local_offset + ZIP_LOCAL_HEADER_SIZE,
                 local_name, local_name_length))
        return APEX_PACKAGE_ERR_IO;
    if (memcmp(local_name, central_name, local_name_length) != 0)
        return APEX_PACKAGE_ERR_CORRUPT;

    if ((read_u16(local + 6) & 8u) == 0 &&
        (local_compressed != compressed_size ||
         local_uncompressed != uncompressed_size))
        return APEX_PACKAGE_ERR_CORRUPT;

    data_offset = (uint64_t)local_offset + ZIP_LOCAL_HEADER_SIZE +
                  local_name_length + local_extra_length;
    if (!range_valid(outer_size, data_offset, uncompressed_size))
        return APEX_PACKAGE_ERR_CORRUPT;

    if (scan_apk_archive(file, outer_base + data_offset,
                         uncompressed_size, info) != APEX_PACKAGE_OK) {
        *info = before;
        return APEX_PACKAGE_ERR_CORRUPT;
    }
    return APEX_PACKAGE_OK;
}

static ApexPackageStatus scan_xapk_archive(FILE *file, uint64_t base,
                                           uint64_t region_size,
                                           ApexPackageInfo *info) {
    ZipIndex index;
    ApexPackageStatus status;
    uint64_t cursor = 0;
    uint32_t n;

    status = find_zip_index(file, base, region_size, &index);
    if (status != APEX_PACKAGE_OK) return status;
    info->container_entries = index.entry_count;
    info->zip_valid = 1;

    for (n = 0; n < index.entry_count; ++n) {
        uint8_t header[ZIP_CENTRAL_HEADER_SIZE];
        uint8_t name_buffer[ZIP_NAME_CAPACITY];
        uint16_t name_length, extra_length, comment_length;
        char name[ZIP_NAME_CAPACITY];

        if (!range_valid(index.central_size, cursor, sizeof(header)) ||
            !read_at(file, base, region_size,
                     index.central_offset + cursor, header, sizeof(header)) ||
            read_u32(header) != ZIP_CENTRAL_SIGNATURE)
            return APEX_PACKAGE_ERR_CORRUPT;

        name_length = read_u16(header + 28);
        extra_length = read_u16(header + 30);
        comment_length = read_u16(header + 32);
        if (!range_valid(index.central_size, cursor,
                         ZIP_CENTRAL_HEADER_SIZE +
                         (uint64_t)name_length + extra_length + comment_length))
            return APEX_PACKAGE_ERR_CORRUPT;

        if (name_length != 0 && name_length < ZIP_NAME_CAPACITY) {
            if (!read_at(file, base, region_size,
                         index.central_offset + cursor + ZIP_CENTRAL_HEADER_SIZE,
                         name_buffer, name_length))
                return APEX_PACKAGE_ERR_IO;
            memcpy(name, name_buffer, name_length);
            name[name_length] = '\0';

            if (has_suffix_ci(name, ".apk")) {
                if (!add_u32(&info->nested_apk_count, 1))
                    return APEX_PACKAGE_ERR_LIMIT;
                status = inspect_nested_apk(file, base, region_size,
                                            header, name, info);
                if (status == APEX_PACKAGE_OK) {
                    if (!add_u32(&info->inspected_apk_count, 1))
                        return APEX_PACKAGE_ERR_LIMIT;
                } else {
                    if (!add_u32(&info->skipped_apk_count, 1))
                        return APEX_PACKAGE_ERR_LIMIT;
                }
            }
        }
        cursor += ZIP_CENTRAL_HEADER_SIZE + (uint64_t)name_length +
                  extra_length + comment_length;
    }
    return APEX_PACKAGE_OK;
}

ApexPackageStatus apex_package_inspect_path(const char *path,
                                             ApexPackageInfo *out) {
    FILE *file;
    long file_size;
    ApexPackageStatus status;
    size_t length;

    if (!path || !out) return APEX_PACKAGE_ERR_ARGUMENT;
    memset(out, 0, sizeof(*out));
    length = strlen(path);
    out->is_xapk = (uint8_t)(length >= 5 &&
        tolower((unsigned char)path[length - 5]) == '.' &&
        tolower((unsigned char)path[length - 4]) == 'x' &&
        tolower((unsigned char)path[length - 3]) == 'a' &&
        tolower((unsigned char)path[length - 2]) == 'p' &&
        tolower((unsigned char)path[length - 1]) == 'k');

    file = fopen(path, "rb");
    if (!file) return APEX_PACKAGE_ERR_IO;
    if (fseek(file, 0, SEEK_END) != 0 ||
        (file_size = ftell(file)) < (long)ZIP_EOCD_MIN_SIZE) {
        fclose(file);
        return APEX_PACKAGE_ERR_IO;
    }

    if (out->is_xapk) {
        status = scan_xapk_archive(file, 0, (uint64_t)file_size, out);
    } else {
        status = scan_apk_archive(file, 0, (uint64_t)file_size, out);
        if (status == APEX_PACKAGE_OK) {
            ZipIndex index;
            if (find_zip_index(file, 0, (uint64_t)file_size, &index) != APEX_PACKAGE_OK) {
                status = APEX_PACKAGE_ERR_CORRUPT;
            } else {
                out->container_entries = index.entry_count;
                out->inspected_apk_count = 1;
                out->zip_valid = 1;
            }
        }
    }

    fclose(file);
    return status;
}

const char *apex_package_status_string(ApexPackageStatus status) {
    switch (status) {
        case APEX_PACKAGE_OK: return "ok";
        case APEX_PACKAGE_ERR_ARGUMENT: return "invalid argument";
        case APEX_PACKAGE_ERR_IO: return "file I/O error";
        case APEX_PACKAGE_ERR_CORRUPT: return "corrupt or truncated ZIP archive";
        case APEX_PACKAGE_ERR_UNSUPPORTED: return "compressed, encrypted, Zip64 or multi-disk archive member is not supported";
        case APEX_PACKAGE_ERR_LIMIT: return "archive exceeds parser limits";
        default: return "unknown package error";
    }
}
