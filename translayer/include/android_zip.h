#ifndef APEX_ANDROID_ZIP_H
#define APEX_ANDROID_ZIP_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define APEX_ZIP_ARCHIVE_PATH_CAPACITY 1024u
#define APEX_ZIP_ENTRY_NAME_CAPACITY 512u
typedef enum {
    APEX_ZIP_OK = 0, APEX_ZIP_ERR_ARGUMENT = -1000, APEX_ZIP_ERR_IO = -1001,
    APEX_ZIP_ERR_CORRUPT = -1002, APEX_ZIP_ERR_NOT_FOUND = -1003,
    APEX_ZIP_ERR_UNSUPPORTED = -1004, APEX_ZIP_ERR_LIMIT = -1005,
    APEX_ZIP_ERR_MEMORY = -1006, APEX_ZIP_ERR_PATH = -1007,
    APEX_ZIP_ERR_CHECKSUM = -1008, APEX_ZIP_ERR_RANGE = -1009
} ApexZipStatus;
typedef struct ApexZipArchive ApexZipArchive;
typedef struct ApexZipReader ApexZipReader;
typedef struct {
    char name[APEX_ZIP_ENTRY_NAME_CAPACITY];
    uint16_t compression_method, general_purpose_flags;
    uint32_t crc32;
    uint64_t compressed_size, uncompressed_size;
    uint8_t is_directory;
} ApexZipEntryInfo;
ApexZipStatus apex_zip_archive_open(const char *path, ApexZipArchive **out_archive);
void apex_zip_archive_close(ApexZipArchive *archive);
ApexZipStatus apex_zip_archive_entry_count(ApexZipArchive *archive,
    uint32_t *out_count);
ApexZipStatus apex_zip_archive_entry_info(ApexZipArchive *archive,
    uint32_t index, ApexZipEntryInfo *out_info);
ApexZipStatus apex_zip_entry_open(ApexZipArchive *archive, const char *entry_name,
    ApexZipReader **out_reader, ApexZipEntryInfo *out_info);
ApexZipStatus apex_zip_reader_read(ApexZipReader *reader, void *buffer,
    size_t capacity, size_t *out_read);
/* Reopens and replays the entry to implement bounded random access. */
ApexZipStatus apex_zip_reader_seek(ApexZipReader **reader, uint64_t position);
ApexZipStatus apex_zip_reader_close(ApexZipReader *reader);
const char *apex_zip_status_string(ApexZipStatus status);
#ifdef __cplusplus
}
#endif
#endif
