#include "android_package.h"
#include "android_zip.h"
#include "android_manifest.h"
#include <zlib.h>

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

static int equals_ci(const char *left, const char *right) {
    size_t i;
    if (left == NULL || right == NULL) return 0;
    for (i = 0; left[i] != '\0' && right[i] != '\0'; ++i) {
        if (tolower((unsigned char)left[i]) !=
            tolower((unsigned char)right[i])) return 0;
    }
    return left[i] == right[i];
}

static int starts_with_ci(const char *value, const char *prefix) {
    size_t i;
    if (value == NULL || prefix == NULL) return 0;
    for (i = 0; prefix[i] != '\0'; ++i) {
        if (value[i] == '\0' ||
            tolower((unsigned char)value[i]) !=
            tolower((unsigned char)prefix[i])) return 0;
    }
    return 1;
}

static int classify_xapk_member(const char *name) {
    const char *base;
    if (name == NULL) return 0;
    base = strrchr(name, '/');
    base = base != NULL ? base + 1 : name;
    if (equals_ci(base, "base.apk")) return 1;
    if (starts_with_ci(base, "config.") && has_suffix_ci(base, ".apk"))
        return 2;
    return 3;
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


#define APK_MANIFEST_MAX_SIZE (4u * 1024u * 1024u)
#define APK_MANIFEST_MAX_COMPRESSED_SIZE (8u * 1024u * 1024u)

static ApexManifestStatus parse_manifest_entry(FILE *file, uint64_t base,
    uint64_t region_size, uint64_t central_offset, const uint8_t *central,
    const char *entry_name, ApexManifestInfo *out_manifest) {
    uint16_t flags = read_u16(central + 8);
    uint16_t method = read_u16(central + 10);
    uint16_t disk = read_u16(central + 34);
    uint32_t crc = read_u32(central + 16);
    uint32_t compressed_size = read_u32(central + 20);
    uint32_t uncompressed_size = read_u32(central + 24);
    uint32_t local_offset = read_u32(central + 42);
    uint8_t local[ZIP_LOCAL_HEADER_SIZE];
    uint8_t local_name[ZIP_NAME_CAPACITY];
    uint16_t local_name_length, local_extra_length;
    size_t entry_name_length = strlen(entry_name);
    uint64_t data_offset, data_end;
    uint8_t *compressed = NULL, *decoded = NULL;
    ApexManifestStatus result = APEX_MANIFEST_ERR_FORMAT;

    if ((flags & (UINT16_C(0x0001) | UINT16_C(0x0040) | UINT16_C(0x2000))) != 0u ||
        disk != 0u || (method != 0u && method != 8u) ||
        compressed_size == UINT32_MAX || uncompressed_size == UINT32_MAX)
        return APEX_MANIFEST_ERR_FORMAT;
    if (uncompressed_size > APK_MANIFEST_MAX_SIZE ||
        compressed_size > APK_MANIFEST_MAX_COMPRESSED_SIZE)
        return APEX_MANIFEST_ERR_LIMIT;
    if (method == 0u && compressed_size != uncompressed_size)
        return APEX_MANIFEST_ERR_FORMAT;
    if (!read_at(file, base, region_size, local_offset, local, sizeof(local)) ||
        read_u32(local) != ZIP_LOCAL_SIGNATURE ||
        read_u16(local + 6u) != flags || read_u16(local + 8u) != method)
        return APEX_MANIFEST_ERR_RANGE;

    local_name_length = read_u16(local + 26u);
    local_extra_length = read_u16(local + 28u);
    if (local_name_length != entry_name_length ||
        local_name_length == 0u || local_name_length >= sizeof(local_name) ||
        !read_at(file, base, region_size,
                 (uint64_t)local_offset + ZIP_LOCAL_HEADER_SIZE,
                 local_name, local_name_length) ||
        memcmp(local_name, entry_name, local_name_length) != 0)
        return APEX_MANIFEST_ERR_FORMAT;

    if ((flags & 8u) == 0u) {
        if (read_u32(local + 14u) != crc ||
            read_u32(local + 18u) != compressed_size ||
            read_u32(local + 22u) != uncompressed_size)
            return APEX_MANIFEST_ERR_FORMAT;
    } else if ((read_u32(local + 14u) != 0u && read_u32(local + 14u) != crc) ||
               (read_u32(local + 18u) != 0u &&
                read_u32(local + 18u) != compressed_size) ||
               (read_u32(local + 22u) != 0u &&
                read_u32(local + 22u) != uncompressed_size)) {
        return APEX_MANIFEST_ERR_FORMAT;
    }

    data_offset = (uint64_t)local_offset + ZIP_LOCAL_HEADER_SIZE +
                  local_name_length + local_extra_length;
    if (!range_valid(region_size, data_offset, compressed_size))
        return APEX_MANIFEST_ERR_RANGE;
    data_end = data_offset + compressed_size;
    if (data_end > central_offset) return APEX_MANIFEST_ERR_RANGE;
    if (flags & 8u) {
        uint8_t descriptor[16];
        uint32_t descriptor_crc, descriptor_compressed, descriptor_uncompressed;
        if (!range_valid(region_size, data_end, 12u) ||
            data_end + 12u > central_offset ||
            !read_at(file, base, region_size, data_end, descriptor, 12u))
            return APEX_MANIFEST_ERR_RANGE;
        if (read_u32(descriptor) == UINT32_C(0x08074b50)) {
            if (!range_valid(region_size, data_end, 16u) ||
                data_end + 16u > central_offset ||
                !read_at(file, base, region_size, data_end, descriptor, 16u))
                return APEX_MANIFEST_ERR_RANGE;
            descriptor_crc = read_u32(descriptor + 4u);
            descriptor_compressed = read_u32(descriptor + 8u);
            descriptor_uncompressed = read_u32(descriptor + 12u);
        } else {
            descriptor_crc = read_u32(descriptor);
            descriptor_compressed = read_u32(descriptor + 4u);
            descriptor_uncompressed = read_u32(descriptor + 8u);
        }
        if (descriptor_crc != crc || descriptor_compressed != compressed_size ||
            descriptor_uncompressed != uncompressed_size)
            return APEX_MANIFEST_ERR_FORMAT;
    }

    compressed = (uint8_t *)malloc(compressed_size ? compressed_size : 1u);
    decoded = (uint8_t *)malloc((size_t)uncompressed_size + 1u);
    if (compressed == NULL || decoded == NULL) {
        result = APEX_MANIFEST_ERR_LIMIT;
        goto cleanup;
    }
    if (compressed_size != 0u &&
        !read_at(file, base, region_size, data_offset, compressed, compressed_size)) {
        result = APEX_MANIFEST_ERR_RANGE;
        goto cleanup;
    }

    if (method == 0u) {
        if (uncompressed_size != 0u)
            memcpy(decoded, compressed, uncompressed_size);
    } else {
        z_stream stream;
        int inflate_status;
        memset(&stream, 0, sizeof(stream));
        stream.next_in = compressed;
        stream.avail_in = compressed_size;
        stream.next_out = decoded;
        stream.avail_out = uncompressed_size + 1u;
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) {
            result = APEX_MANIFEST_ERR_FORMAT;
            goto cleanup;
        }
        inflate_status = inflate(&stream, Z_FINISH);
        if (inflate_status != Z_STREAM_END ||
            stream.total_in != compressed_size ||
            stream.total_out != uncompressed_size) {
            (void)inflateEnd(&stream);
            result = APEX_MANIFEST_ERR_FORMAT;
            goto cleanup;
        }
        (void)inflateEnd(&stream);
    }

    if ((uint32_t)crc32(0L, decoded, (uInt)uncompressed_size) != crc) {
        result = APEX_MANIFEST_ERR_FORMAT;
        goto cleanup;
    }
    result = apex_manifest_parse(decoded, uncompressed_size, out_manifest);

cleanup:
    free(compressed);
    free(decoded);
    return result;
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
            if (!info->manifest_parsed) {
                ApexManifestInfo manifest;
                ApexManifestStatus manifest_status = parse_manifest_entry(
                    file, base, region_size, index.central_offset, header,
                    name, &manifest);
                info->manifest_status = manifest_status;
                if (manifest_status == APEX_MANIFEST_OK) {
                    info->manifest = manifest;
                    info->manifest_parsed = 1u;
                }
            }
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

static ApexPackageStatus map_zip_status(ApexZipStatus status) {
    switch (status) {
        case APEX_ZIP_OK: return APEX_PACKAGE_OK;
        case APEX_ZIP_ERR_UNSUPPORTED:
        case APEX_ZIP_ERR_PATH: return APEX_PACKAGE_ERR_UNSUPPORTED;
        case APEX_ZIP_ERR_CORRUPT:
        case APEX_ZIP_ERR_CHECKSUM: return APEX_PACKAGE_ERR_CORRUPT;
        case APEX_ZIP_ERR_LIMIT: return APEX_PACKAGE_ERR_LIMIT;
        case APEX_ZIP_ERR_ARGUMENT: return APEX_PACKAGE_ERR_ARGUMENT;
        default: return APEX_PACKAGE_ERR_IO;
    }
}

/* A nested APK is staged on a temporary file so the existing random-access
 * central-directory scanner can inspect it without allocating the whole
 * uncompressed split in RAM. The cap bounds temporary-storage consumption. */
#define ZIP_NESTED_APK_MAX_BYTES (UINT64_C(512) * 1024u * 1024u)
#define ZIP_NESTED_APK_CHUNK_SIZE (32u * 1024u)

static ApexPackageStatus inspect_nested_apk(ApexZipArchive *archive,
                                            const uint8_t *central_header,
                                            const char *central_name,
                                            ApexPackageInfo *info) {
    ApexZipReader *reader = NULL;
    ApexZipEntryInfo entry_info;
    ApexZipStatus zip_status;
    ApexPackageStatus status;
    FILE *temporary = NULL;
    uint8_t buffer[ZIP_NESTED_APK_CHUNK_SIZE];
    uint16_t flags;
    uint16_t method;
    uint32_t compressed_size;
    uint32_t uncompressed_size;
    ApexPackageInfo before;
    ApexPackageInfo nested_info;
    uint64_t written = 0u;

    /* Validate pointers before dereferencing ZIP headers or the accumulator. */
    if (archive == NULL || central_header == NULL ||
        central_name == NULL || info == NULL)
        return APEX_PACKAGE_ERR_ARGUMENT;

    flags = read_u16(central_header + 8);
    method = read_u16(central_header + 10);
    compressed_size = read_u32(central_header + 20);
    uncompressed_size = read_u32(central_header + 24);
    before = *info;

    if ((flags & (UINT16_C(0x0001) | UINT16_C(0x0040) | UINT16_C(0x2000))) != 0u ||
        (method != 0u && method != 8u) ||
        compressed_size == UINT32_MAX || uncompressed_size == UINT32_MAX)
        return APEX_PACKAGE_ERR_UNSUPPORTED;
    if ((uint64_t)uncompressed_size > ZIP_NESTED_APK_MAX_BYTES)
        return APEX_PACKAGE_ERR_LIMIT;

    zip_status = apex_zip_entry_open(archive, central_name, &reader, &entry_info);
    if (zip_status != APEX_ZIP_OK) return map_zip_status(zip_status);
    if (entry_info.compression_method != method ||
        entry_info.general_purpose_flags != flags ||
        entry_info.compressed_size != compressed_size ||
        entry_info.uncompressed_size != uncompressed_size) {
        (void)apex_zip_reader_close(reader);
        return APEX_PACKAGE_ERR_CORRUPT;
    }

    temporary = tmpfile();
    if (temporary == NULL) {
        (void)apex_zip_reader_close(reader);
        return APEX_PACKAGE_ERR_IO;
    }

    for (;;) {
        size_t count = 0u;
        zip_status = apex_zip_reader_read(reader, buffer, sizeof(buffer), &count);
        if (zip_status != APEX_ZIP_OK) {
            status = map_zip_status(zip_status);
            goto cleanup;
        }
        if (count == 0u) break;
        if ((uint64_t)count > ZIP_NESTED_APK_MAX_BYTES - written ||
            (uint64_t)count > entry_info.uncompressed_size - written) {
            status = APEX_PACKAGE_ERR_LIMIT;
            goto cleanup;
        }
        if (fwrite(buffer, 1u, count, temporary) != count) {
            status = APEX_PACKAGE_ERR_IO;
            goto cleanup;
        }
        written += (uint64_t)count;
    }

    if (written != entry_info.uncompressed_size ||
        fflush(temporary) != 0 || fseek(temporary, 0, SEEK_SET) != 0) {
        status = APEX_PACKAGE_ERR_IO;
        goto cleanup;
    }

    memset(&nested_info, 0, sizeof(nested_info));
    nested_info.manifest_status = APEX_MANIFEST_ERR_REQUIRED;
    status = scan_apk_archive(temporary, 0u, written, &nested_info);
    if (status != APEX_PACKAGE_OK) goto cleanup;

    /* Every split is an APK in its own right. Never silently accept a broken
     * split or combine metadata from unrelated package identities. */
    if (info->manifest_parsed && nested_info.manifest_parsed &&
        (strcmp(info->manifest.package_name,
                nested_info.manifest.package_name) != 0 ||
         (info->manifest.has_version_code &&
          nested_info.manifest.has_version_code &&
          info->manifest.version_code != nested_info.manifest.version_code))) {
        status = APEX_PACKAGE_ERR_CORRUPT;
        goto cleanup;
    }

#define MERGE_U32(field) do { if (!add_u32(&info->field, nested_info.field)) { status = APEX_PACKAGE_ERR_LIMIT; goto cleanup; } } while (0)
#define MERGE_U64(field) do { if (!add_u64(&info->field, nested_info.field)) { status = APEX_PACKAGE_ERR_LIMIT; goto cleanup; } } while (0)
    MERGE_U32(apk_entries);
    MERGE_U32(manifest_count);
    MERGE_U32(dex_file_count);
    MERGE_U32(arm64_library_count);
    MERGE_U32(x86_64_library_count);
    MERGE_U32(armv7_library_count);
    MERGE_U32(asset_file_count);
    MERGE_U32(packed_asset_count);
    MERGE_U64(native_library_bytes);
    MERGE_U64(asset_bytes);
#undef MERGE_U32
#undef MERGE_U64
    info->has_manifest = (uint8_t)(info->has_manifest || nested_info.has_manifest);
    info->has_dex = (uint8_t)(info->has_dex || nested_info.has_dex);
    if (nested_info.manifest_parsed &&
        (!info->manifest_parsed ||
         (!info->manifest.has_activity && nested_info.manifest.has_activity))) {
        info->manifest = nested_info.manifest;
        info->manifest_parsed = 1u;
        info->manifest_status = APEX_MANIFEST_OK;
    }

cleanup:
    if (reader != NULL) {
        ApexZipStatus close_status = apex_zip_reader_close(reader);
        if (status == APEX_PACKAGE_OK && close_status != APEX_ZIP_OK)
            status = map_zip_status(close_status);
    }
    if (temporary != NULL && fclose(temporary) != 0 && status == APEX_PACKAGE_OK)
        status = APEX_PACKAGE_ERR_IO;
    if (status != APEX_PACKAGE_OK) *info = before;
    return status;
}

static ApexPackageStatus scan_xapk_archive(FILE *file, uint64_t base,
                                           uint64_t region_size,
                                           ApexZipArchive *archive,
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
                uint32_t *class_count;
                int split_class = classify_xapk_member(name);
                if (!add_u32(&info->nested_apk_count, 1))
                    return APEX_PACKAGE_ERR_LIMIT;
                class_count = split_class == 1 ? &info->base_apk_count :
                              split_class == 2 ? &info->config_split_apk_count :
                              &info->feature_split_apk_count;
                if (!add_u32(class_count, 1))
                    return APEX_PACKAGE_ERR_LIMIT;
                status = inspect_nested_apk(archive, header, name, info);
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
    out->manifest_status = APEX_MANIFEST_ERR_REQUIRED;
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
        ApexZipArchive *archive = NULL;
        ApexZipStatus zip_status = apex_zip_archive_open(path, &archive);
        if (zip_status != APEX_ZIP_OK) {
            status = map_zip_status(zip_status);
        } else {
            status = scan_xapk_archive(file, 0, (uint64_t)file_size,
                                       archive, out);
            apex_zip_archive_close(archive);
        }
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
