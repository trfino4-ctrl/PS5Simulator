#include "android_native_libs.h"

#include "android_zip.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NATIVE_PREFIX "lib/"
#define ARM64_PREFIX "lib/arm64-v8a/"
#define SHARED_SUFFIX ".so"
#define COPY_BUFFER_SIZE 16384u
#define ELF_HEADER_SIZE 64u
#define ELF_PROGRAM_HEADER_SIZE 56u
#define ELF_MAX_PROGRAM_HEADERS 128u

static uint16_t read_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t read_u64(const uint8_t *p) {
    return (uint64_t)read_u32(p) | ((uint64_t)read_u32(p + 4) << 32);
}

static int has_suffix(const char *text, const char *suffix) {
    size_t text_length, suffix_length;
    if (text == NULL || suffix == NULL) return 0;
    text_length = strlen(text);
    suffix_length = strlen(suffix);
    return text_length >= suffix_length &&
        memcmp(text + text_length - suffix_length, suffix, suffix_length) == 0;
}

static int is_native_shared_entry(const char *name) {
    const char *abi, *slash;
    if (name == NULL || strncmp(name, NATIVE_PREFIX, sizeof(NATIVE_PREFIX) - 1u) != 0 ||
        !has_suffix(name, SHARED_SUFFIX)) return 0;
    abi = name + sizeof(NATIVE_PREFIX) - 1u;
    slash = strchr(abi, '/');
    return slash != NULL && slash != abi && slash[1] != '\0';
}

static int valid_library_basename(const char *name) {
    size_t i, length;
    if (name == NULL) return 0;
    length = strlen(name);
    if (length < sizeof(SHARED_SUFFIX) ||
        length >= APEX_ANDROID_NATIVE_NAME_CAPACITY ||
        !has_suffix(name, SHARED_SUFFIX) || name[0] == '.') return 0;
    for (i = 0u; i < length; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (!(isalnum(ch) || ch == '_' || ch == '-' || ch == '.' || ch == '+'))
            return 0;
    }
    return strstr(name, "..") == NULL;
}

static int valid_arm64_elf_header(const uint8_t *header, uint64_t file_size) {
    uint16_t type, machine, header_size, program_header_size, program_header_count;
    uint64_t program_header_offset, table_size;
    if (header == NULL || file_size < ELF_HEADER_SIZE ||
        header[0] != 0x7fu || header[1] != 'E' ||
        header[2] != 'L' || header[3] != 'F' ||
        header[4] != 2u || header[5] != 1u || header[6] != 1u)
        return 0;
    type = read_u16(header + 16u);
    machine = read_u16(header + 18u);
    if ((type != 2u && type != 3u) || machine != 183u ||
        read_u32(header + 20u) != 1u) return 0;
    program_header_offset = read_u64(header + 32u);
    header_size = read_u16(header + 52u);
    program_header_size = read_u16(header + 54u);
    program_header_count = read_u16(header + 56u);
    if (header_size != ELF_HEADER_SIZE ||
        program_header_size != ELF_PROGRAM_HEADER_SIZE ||
        program_header_count == 0u ||
        program_header_count > ELF_MAX_PROGRAM_HEADERS ||
        program_header_offset < ELF_HEADER_SIZE) return 0;
    table_size = (uint64_t)program_header_size * program_header_count;
    return program_header_offset <= file_size &&
           table_size <= file_size - program_header_offset;
}

static int write_all(int fd, const uint8_t *data, size_t size) {
    size_t offset = 0u;
    while (offset < size) {
        ssize_t written = write(fd, data + offset, size - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return 0;
        offset += (size_t)written;
    }
    return 1;
}

static void rollback_files(ApexAndroidNativeLibrarySet *set) {
    uint32_t i;
    if (set == NULL) return;
    for (i = 0u; i < set->extracted_count; ++i) {
        if (set->libraries[i].file_path[0] != '\0')
            (void)unlink(set->libraries[i].file_path);
    }
    set->extracted_count = 0u;
    set->extracted_bytes = 0u;
}

static ApexAndroidNativeStatus ensure_destination_directory(const char *path) {
    struct stat st;
    if (lstat(path, &st) == 0)
        return S_ISDIR(st.st_mode) ? APEX_NATIVE_OK : APEX_NATIVE_ERR_PATH;
    if (errno != ENOENT) return APEX_NATIVE_ERR_IO;
    if (mkdir(path, 0700) != 0 && errno != EEXIST)
        return APEX_NATIVE_ERR_IO;
    if (lstat(path, &st) != 0 || !S_ISDIR(st.st_mode))
        return APEX_NATIVE_ERR_PATH;
    return APEX_NATIVE_OK;
}

static ApexAndroidNativeStatus extract_one(
    ApexZipArchive *archive, const ApexZipEntryInfo *entry,
    const char *destination_dir, ApexAndroidNativeLibrarySet *set) {
    ApexZipReader *reader = NULL;
    ApexZipEntryInfo opened_info;
    ApexZipStatus zip_status;
    ApexAndroidNativeStatus result = APEX_NATIVE_ERR_IO;
    const char *basename = strrchr(entry->name, '/');
    char output_path[APEX_ANDROID_NATIVE_PATH_CAPACITY];
    uint8_t buffer[COPY_BUFFER_SIZE];
    uint8_t elf_header[ELF_HEADER_SIZE];
    size_t header_bytes = 0u;
    uint64_t written_total = 0u;
    int fd = -1;
    int path_length;

    if (basename == NULL || !valid_library_basename(basename + 1u))
        return APEX_NATIVE_ERR_PATH;
    ++basename;
    path_length = snprintf(output_path, sizeof(output_path), "%s/%s",
                           destination_dir, basename);
    if (path_length < 0 || (size_t)path_length >= sizeof(output_path))
        return APEX_NATIVE_ERR_PATH;

    if (entry->uncompressed_size < ELF_HEADER_SIZE ||
        entry->uncompressed_size > APEX_ANDROID_NATIVE_MAX_LIBRARY_SIZE ||
        set->extracted_bytes > APEX_ANDROID_NATIVE_MAX_TOTAL_SIZE -
                                   entry->uncompressed_size)
        return APEX_NATIVE_ERR_LIMIT;

    zip_status = apex_zip_entry_open(archive, entry->name, &reader, &opened_info);
    if (zip_status != APEX_ZIP_OK) return APEX_NATIVE_ERR_ZIP;
    if (opened_info.uncompressed_size != entry->uncompressed_size ||
        opened_info.compression_method != entry->compression_method) {
        (void)apex_zip_reader_close(reader);
        return APEX_NATIVE_ERR_ZIP;
    }

    fd = open(output_path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        (void)apex_zip_reader_close(reader);
        return errno == EEXIST ? APEX_NATIVE_ERR_EXISTS : APEX_NATIVE_ERR_IO;
    }

    for (;;) {
        size_t got = 0u;
        zip_status = apex_zip_reader_read(reader, buffer, sizeof(buffer), &got);
        if (zip_status != APEX_ZIP_OK) {
            result = APEX_NATIVE_ERR_ZIP;
            goto cleanup;
        }
        if (got == 0u) break;
        if (header_bytes < sizeof(elf_header)) {
            size_t copy = sizeof(elf_header) - header_bytes;
            if (copy > got) copy = got;
            memcpy(elf_header + header_bytes, buffer, copy);
            header_bytes += copy;
        }
        if (!write_all(fd, buffer, got)) {
            result = APEX_NATIVE_ERR_IO;
            goto cleanup;
        }
        written_total += got;
    }

    if (written_total != entry->uncompressed_size || header_bytes != sizeof(elf_header)) {
        result = APEX_NATIVE_ERR_ZIP;
        goto cleanup;
    }
    if (!valid_arm64_elf_header(elf_header, written_total)) {
        result = APEX_NATIVE_ERR_PATH;
        goto cleanup;
    }

    if (close(fd) != 0) {
        fd = -1;
        result = APEX_NATIVE_ERR_IO;
        goto cleanup;
    }
    fd = -1;
    if (apex_zip_reader_close(reader) != APEX_ZIP_OK) {
        reader = NULL;
        result = APEX_NATIVE_ERR_ZIP;
        goto cleanup;
    }
    reader = NULL;

    if (set->extracted_count >= APEX_ANDROID_NATIVE_MAX_LIBRARIES) {
        result = APEX_NATIVE_ERR_LIMIT;
        goto cleanup;
    }
    {
        ApexAndroidNativeLibrary *library =
            &set->libraries[set->extracted_count];
        size_t name_length = strlen(basename);
        size_t output_length = strlen(output_path);
        memcpy(library->file_name, basename, name_length + 1u);
        memcpy(library->file_path, output_path, output_length + 1u);
        library->file_size = written_total;
        ++set->extracted_count;
        set->extracted_bytes += written_total;
    }
    return APEX_NATIVE_OK;

cleanup:
    if (fd >= 0) (void)close(fd);
    if (reader != NULL) (void)apex_zip_reader_close(reader);
    (void)unlink(output_path);
    return result;
}

ApexAndroidNativeStatus apex_android_native_extract_apk(
    const char *apk_path, const char *destination_dir,
    ApexAndroidNativeLibrarySet *out_set) {
    ApexZipArchive *archive = NULL;
    ApexAndroidNativeStatus result;
    ApexZipStatus zip_status;
    uint32_t entry_count = 0u, i;
    size_t apk_length, destination_length;

    if (out_set != NULL) memset(out_set, 0, sizeof(*out_set));
    if (apk_path == NULL || destination_dir == NULL || out_set == NULL)
        return APEX_NATIVE_ERR_ARGUMENT;
    apk_length = strlen(apk_path);
    destination_length = strlen(destination_dir);
    if (apk_length == 0u || apk_length >= APEX_ZIP_ARCHIVE_PATH_CAPACITY ||
        destination_length == 0u ||
        destination_length >= APEX_ANDROID_NATIVE_PATH_CAPACITY)
        return APEX_NATIVE_ERR_PATH;

    result = ensure_destination_directory(destination_dir);
    if (result != APEX_NATIVE_OK) return result;
    zip_status = apex_zip_archive_open(apk_path, &archive);
    if (zip_status != APEX_ZIP_OK) return APEX_NATIVE_ERR_ZIP;
    zip_status = apex_zip_archive_entry_count(archive, &entry_count);
    if (zip_status != APEX_ZIP_OK) {
        apex_zip_archive_close(archive);
        return APEX_NATIVE_ERR_ZIP;
    }
    out_set->archive_entry_count = entry_count;

    for (i = 0u; i < entry_count; ++i) {
        ApexZipEntryInfo entry;
        zip_status = apex_zip_archive_entry_info(archive, i, &entry);
        if (zip_status == APEX_ZIP_ERR_UNSUPPORTED) continue;
        if (zip_status != APEX_ZIP_OK) {
            result = APEX_NATIVE_ERR_ZIP;
            goto failed;
        }
        if (entry.is_directory || !is_native_shared_entry(entry.name)) continue;
        ++out_set->native_candidate_count;
        if (strncmp(entry.name, ARM64_PREFIX, sizeof(ARM64_PREFIX) - 1u) != 0) {
            ++out_set->other_abi_skipped_count;
            continue;
        }
        ++out_set->arm64_candidate_count;
        if (strchr(entry.name + sizeof(ARM64_PREFIX) - 1u, '/') != NULL) {
            ++out_set->invalid_elf_skipped_count;
            continue;
        }
        result = extract_one(archive, &entry, destination_dir, out_set);
        if (result == APEX_NATIVE_ERR_PATH) {
            ++out_set->invalid_elf_skipped_count;
            continue;
        }
        if (result != APEX_NATIVE_OK) goto failed;
    }

    apex_zip_archive_close(archive);
    return APEX_NATIVE_OK;

failed:
    apex_zip_archive_close(archive);
    rollback_files(out_set);
    return result;
}

const char *apex_android_native_status_string(ApexAndroidNativeStatus status) {
    switch (status) {
        case APEX_NATIVE_OK: return "ok";
        case APEX_NATIVE_ERR_ARGUMENT: return "invalid argument";
        case APEX_NATIVE_ERR_IO: return "native library staging I/O failed";
        case APEX_NATIVE_ERR_ZIP: return "APK ZIP entry is invalid or failed CRC verification";
        case APEX_NATIVE_ERR_PATH: return "unsafe APK library path or destination";
        case APEX_NATIVE_ERR_LIMIT: return "native library staging limit exceeded";
        case APEX_NATIVE_ERR_EXISTS: return "staged library already exists; refusing to overwrite";
        default: return "unknown native library staging error";
    }
}
