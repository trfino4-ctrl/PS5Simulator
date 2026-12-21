#ifndef APEX_XAPK_STAGE_H
#define APEX_XAPK_STAGE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_XAPK_MAX_SPLITS 64u
#define APEX_XAPK_SPLIT_NAME_CAPACITY 256u
#define APEX_XAPK_MAX_SPLIT_BYTES (UINT64_C(512) * 1024u * 1024u)
#define APEX_XAPK_MAX_TOTAL_BYTES (UINT64_C(1024) * 1024u * 1024u)

typedef enum {
    APEX_XAPK_STAGE_OK = 0,
    APEX_XAPK_STAGE_ERR_ARGUMENT = -1800,
    APEX_XAPK_STAGE_ERR_ARCHIVE = -1801,
    APEX_XAPK_STAGE_ERR_DESTINATION = -1802,
    APEX_XAPK_STAGE_ERR_NO_SPLITS = -1803,
    APEX_XAPK_STAGE_ERR_LIMIT = -1804,
    APEX_XAPK_STAGE_ERR_DUPLICATE = -1805,
    APEX_XAPK_STAGE_ERR_PATH = -1806,
    APEX_XAPK_STAGE_ERR_IO = -1807,
    APEX_XAPK_STAGE_ERR_ZIP = -1808
} ApexXapkStageStatus;

typedef struct {
    char file_name[APEX_XAPK_SPLIT_NAME_CAPACITY];
    uint64_t file_size;
} ApexXapkStagedSplit;

typedef struct {
    uint32_t archive_entry_count;
    uint32_t apk_entry_count;
    uint32_t staged_split_count;
    uint64_t total_staged_bytes;
    ApexXapkStagedSplit splits[APEX_XAPK_MAX_SPLITS];
} ApexXapkStageReport;

/*
 * Extract nested APK members from an XAPK into an existing, empty directory.
 * The output is a safe, flat split set named by each archive member's basename.
 * Existing files are never overwritten. The operation rolls back files it has
 * published if any split fails extraction or CRC verification.
 *
 * This is a staging operation only: it does not merge manifests/resources,
 * install Android split semantics, merge split assets, or launch the package.
 */
ApexXapkStageStatus apex_xapk_stage_splits(
    const char *xapk_path, const char *empty_destination_directory,
    ApexXapkStageReport *out_report);
const char *apex_xapk_stage_status_string(ApexXapkStageStatus status);

#ifdef __cplusplus
}
#endif

#endif
