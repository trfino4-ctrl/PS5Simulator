#include "android_xapk_stage.h"
#include "android_zip.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define XAPK_COPY_BUFFER_SIZE 16384u
#define XAPK_TEMP_ATTEMPTS 16u

typedef struct {
    char archive_name[APEX_ZIP_ENTRY_NAME_CAPACITY];
    char file_name[APEX_XAPK_SPLIT_NAME_CAPACITY];
    uint64_t file_size;
} PlannedSplit;

static int ascii_lower(int ch) {
    if (ch >= 'A' && ch <= 'Z') return ch - 'A' + 'a';
    return ch;
}

static int ends_with_apk(const char *name) {
    size_t length;
    if (name == NULL) return 0;
    length = strlen(name);
    return length >= 4u &&
        ascii_lower((unsigned char)name[length - 4u]) == '.' &&
        ascii_lower((unsigned char)name[length - 3u]) == 'a' &&
        ascii_lower((unsigned char)name[length - 2u]) == 'p' &&
        ascii_lower((unsigned char)name[length - 1u]) == 'k';
}

static int safe_split_basename(const char *archive_name,
                               char out_name[APEX_XAPK_SPLIT_NAME_CAPACITY]) {
    const char *leaf;
    size_t length, i;
    if (archive_name == NULL || out_name == NULL) return 0;
    leaf = strrchr(archive_name, '/');
    leaf = leaf != NULL ? leaf + 1 : archive_name;
    length = strlen(leaf);
    if (length < 5u || length >= APEX_XAPK_SPLIT_NAME_CAPACITY ||
        !ends_with_apk(leaf) || leaf[0] == '.' || strstr(leaf, "..") != NULL)
        return 0;
    for (i = 0u; i < length; ++i) {
        unsigned char ch = (unsigned char)leaf[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
              ch == '.' || ch == '+')) return 0;
    }
    memcpy(out_name, leaf, length + 1u);
    return 1;
}

static int same_name_case_insensitive(const char *left, const char *right) {
    size_t i;
    if (left == NULL || right == NULL) return 0;
    for (i = 0u; left[i] != '\0' && right[i] != '\0'; ++i) {
        if (ascii_lower((unsigned char)left[i]) !=
            ascii_lower((unsigned char)right[i])) return 0;
    }
    return left[i] == '\0' && right[i] == '\0';
}

static int directory_is_empty(int directory_fd) {
    int duplicate_fd;
    DIR *directory;
    struct dirent *entry;
    int empty = 1;
    duplicate_fd = dup(directory_fd);
    if (duplicate_fd < 0) return -1;
    directory = fdopendir(duplicate_fd);
    if (directory == NULL) {
        (void)close(duplicate_fd);
        return -1;
    }
    errno = 0;
    while ((entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") != 0 &&
            strcmp(entry->d_name, "..") != 0) {
            empty = 0;
            break;
        }
    }
    if (entry == NULL && errno != 0) empty = -1;
    if (closedir(directory) != 0) return -1;
    return empty;
}

static int write_all(int fd, const uint8_t *bytes, size_t length) {
    size_t offset = 0u;
    while (offset < length) {
        ssize_t written = write(fd, bytes + offset, length - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return 0;
        offset += (size_t)written;
    }
    return 1;
}

static ApexXapkStageStatus extract_split(
    ApexZipArchive *archive, int directory_fd, const PlannedSplit *split,
    uint32_t split_index, char temp_name[APEX_XAPK_SPLIT_NAME_CAPACITY]) {
    ApexZipReader *reader = NULL;
    ApexZipEntryInfo entry_info;
    ApexZipStatus zip_status;
    uint8_t buffer[XAPK_COPY_BUFFER_SIZE];
    uint64_t written_total = 0u;
    int output_fd = -1;
    int temp_created = 0;
    uint32_t attempt;
    ApexXapkStageStatus result = APEX_XAPK_STAGE_ERR_ZIP;

    zip_status = apex_zip_entry_open(archive, split->archive_name,
                                     &reader, &entry_info);
    if (zip_status != APEX_ZIP_OK ||
        entry_info.uncompressed_size != split->file_size) {
        if (reader != NULL) (void)apex_zip_reader_close(reader);
        return APEX_XAPK_STAGE_ERR_ZIP;
    }

    for (attempt = 0u; attempt < XAPK_TEMP_ATTEMPTS; ++attempt) {
        int length = snprintf(temp_name, APEX_XAPK_SPLIT_NAME_CAPACITY,
                              ".apex-xapk-%ld-%u-%u.tmp",
                              (long)getpid(), split_index, attempt);
        if (length < 0 ||
            (size_t)length >= APEX_XAPK_SPLIT_NAME_CAPACITY) {
            result = APEX_XAPK_STAGE_ERR_LIMIT;
            goto cleanup;
        }
        output_fd = openat(directory_fd, temp_name,
                           O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW,
                           S_IRUSR | S_IWUSR);
        if (output_fd >= 0) {
            temp_created = 1;
            break;
        }
        if (errno != EEXIST) {
            result = APEX_XAPK_STAGE_ERR_IO;
            goto cleanup;
        }
    }
    if (output_fd < 0) {
        result = APEX_XAPK_STAGE_ERR_IO;
        goto cleanup;
    }

    for (;;) {
        size_t count = 0u;
        zip_status = apex_zip_reader_read(reader, buffer, sizeof(buffer), &count);
        if (zip_status != APEX_ZIP_OK) {
            result = APEX_XAPK_STAGE_ERR_ZIP;
            goto cleanup;
        }
        if (count == 0u) break;
        if ((uint64_t)count > split->file_size - written_total ||
            !write_all(output_fd, buffer, count)) {
            result = APEX_XAPK_STAGE_ERR_IO;
            goto cleanup;
        }
        written_total += (uint64_t)count;
    }
    if (written_total != split->file_size) {
        result = APEX_XAPK_STAGE_ERR_ZIP;
        goto cleanup;
    }
    if (fsync(output_fd) != 0) {
        result = APEX_XAPK_STAGE_ERR_IO;
        goto cleanup;
    }
    if (close(output_fd) != 0) {
        output_fd = -1;
        result = APEX_XAPK_STAGE_ERR_IO;
        goto cleanup;
    }
    output_fd = -1;
    if (apex_zip_reader_close(reader) != APEX_ZIP_OK) {
        reader = NULL;
        result = APEX_XAPK_STAGE_ERR_ZIP;
        goto cleanup;
    }
    reader = NULL;
    if (linkat(directory_fd, temp_name, directory_fd,
                split->file_name, 0) != 0) {
        result = errno == EEXIST ? APEX_XAPK_STAGE_ERR_DESTINATION :
                                  APEX_XAPK_STAGE_ERR_IO;
        goto cleanup;
    }
    if (unlinkat(directory_fd, temp_name, 0) != 0) {
        (void)unlinkat(directory_fd, split->file_name, 0);
        result = APEX_XAPK_STAGE_ERR_IO;
        goto cleanup;
    }
    temp_created = 0;
    return APEX_XAPK_STAGE_OK;

cleanup:
    if (reader != NULL) (void)apex_zip_reader_close(reader);
    if (output_fd >= 0) (void)close(output_fd);
    if (temp_created) (void)unlinkat(directory_fd, temp_name, 0);
    return result;
}

ApexXapkStageStatus apex_xapk_stage_splits(
    const char *xapk_path, const char *destination_directory,
    ApexXapkStageReport *out_report) {
    ApexZipArchive *archive = NULL;
    ApexXapkStageReport report;
    PlannedSplit planned[APEX_XAPK_MAX_SPLITS];
    char published[APEX_XAPK_MAX_SPLITS][APEX_XAPK_SPLIT_NAME_CAPACITY];
    uint32_t entry_count = 0u, i, published_count = 0u;
    uint64_t total_bytes = 0u;
    int directory_fd = -1, directory_state;
    struct stat destination_stat;
    ApexZipStatus zip_status;
    ApexXapkStageStatus result = APEX_XAPK_STAGE_ERR_ARCHIVE;

    if (out_report != NULL) memset(out_report, 0, sizeof(*out_report));
    memset(&report, 0, sizeof(report));
    memset(planned, 0, sizeof(planned));
    memset(published, 0, sizeof(published));
    if (xapk_path == NULL || destination_directory == NULL ||
        out_report == NULL || xapk_path[0] == '\0' ||
        destination_directory[0] == '\0') return APEX_XAPK_STAGE_ERR_ARGUMENT;

    zip_status = apex_zip_archive_open(xapk_path, &archive);
    if (zip_status != APEX_ZIP_OK) return APEX_XAPK_STAGE_ERR_ARCHIVE;
    zip_status = apex_zip_archive_entry_count(archive, &entry_count);
    if (zip_status != APEX_ZIP_OK) goto done;
    report.archive_entry_count = entry_count;

    for (i = 0u; i < entry_count; ++i) {
        ApexZipEntryInfo info;
        uint32_t j;
        zip_status = apex_zip_archive_entry_info(archive, i, &info);
        if (zip_status != APEX_ZIP_OK) {
            result = APEX_XAPK_STAGE_ERR_ARCHIVE;
            goto done;
        }
        if (info.is_directory || !ends_with_apk(info.name)) continue;
        ++report.apk_entry_count;
        if (report.apk_entry_count > APEX_XAPK_MAX_SPLITS) {
            result = APEX_XAPK_STAGE_ERR_LIMIT;
            goto done;
        }
        if (!safe_split_basename(info.name,
                planned[report.apk_entry_count - 1u].file_name)) {
            result = APEX_XAPK_STAGE_ERR_PATH;
            goto done;
        }
        if (info.uncompressed_size > APEX_XAPK_MAX_SPLIT_BYTES ||
            info.uncompressed_size > APEX_XAPK_MAX_TOTAL_BYTES - total_bytes) {
            result = APEX_XAPK_STAGE_ERR_LIMIT;
            goto done;
        }
        for (j = 0u; j + 1u < report.apk_entry_count; ++j) {
            if (same_name_case_insensitive(
                    planned[j].file_name,
                    planned[report.apk_entry_count - 1u].file_name)) {
                result = APEX_XAPK_STAGE_ERR_DUPLICATE;
                goto done;
            }
        }
        memcpy(planned[report.apk_entry_count - 1u].archive_name,
               info.name, strlen(info.name) + 1u);
        planned[report.apk_entry_count - 1u].file_size =
            info.uncompressed_size;
        total_bytes += info.uncompressed_size;
    }
    if (report.apk_entry_count == 0u) {
        result = APEX_XAPK_STAGE_ERR_NO_SPLITS;
        goto done;
    }

    directory_fd = open(destination_directory,
                        O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (directory_fd < 0 || fstat(directory_fd, &destination_stat) != 0 ||
        !S_ISDIR(destination_stat.st_mode)) {
        result = APEX_XAPK_STAGE_ERR_DESTINATION;
        goto done;
    }
    directory_state = directory_is_empty(directory_fd);
    if (directory_state != 1) {
        result = APEX_XAPK_STAGE_ERR_DESTINATION;
        goto done;
    }

    for (i = 0u; i < report.apk_entry_count; ++i) {
        char temp_name[APEX_XAPK_SPLIT_NAME_CAPACITY];
        result = extract_split(archive, directory_fd, &planned[i], i,
                               temp_name);
        if (result != APEX_XAPK_STAGE_OK) goto rollback;
        memcpy(published[published_count], planned[i].file_name,
               strlen(planned[i].file_name) + 1u);
        ++published_count;
        memcpy(report.splits[i].file_name, planned[i].file_name,
               strlen(planned[i].file_name) + 1u);
        report.splits[i].file_size = planned[i].file_size;
        report.total_staged_bytes += planned[i].file_size;
        ++report.staged_split_count;
    }
    *out_report = report;
    result = APEX_XAPK_STAGE_OK;
    goto done;

rollback:
    while (published_count > 0u) {
        --published_count;
        (void)unlinkat(directory_fd, published[published_count], 0);
    }

done:
    if (directory_fd >= 0) (void)close(directory_fd);
    if (archive != NULL) apex_zip_archive_close(archive);
    return result;
}

const char *apex_xapk_stage_status_string(ApexXapkStageStatus status) {
    switch (status) {
        case APEX_XAPK_STAGE_OK: return "XAPK splits staged and CRC-verified";
        case APEX_XAPK_STAGE_ERR_ARGUMENT: return "invalid XAPK staging arguments";
        case APEX_XAPK_STAGE_ERR_ARCHIVE: return "XAPK archive is invalid or unsupported";
        case APEX_XAPK_STAGE_ERR_DESTINATION: return "destination must be an existing empty directory";
        case APEX_XAPK_STAGE_ERR_NO_SPLITS: return "XAPK contains no APK split entries";
        case APEX_XAPK_STAGE_ERR_LIMIT: return "XAPK split count or size limit exceeded";
        case APEX_XAPK_STAGE_ERR_DUPLICATE: return "duplicate split basename";
        case APEX_XAPK_STAGE_ERR_PATH: return "unsafe or unsupported split filename";
        case APEX_XAPK_STAGE_ERR_IO: return "split staging I/O failed";
        case APEX_XAPK_STAGE_ERR_ZIP: return "split decompression or CRC verification failed";
        default: return "unknown XAPK staging status";
    }
}
