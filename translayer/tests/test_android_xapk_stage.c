#include "android_xapk_stage.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

typedef struct {
    const char *name;
    const uint8_t *data;
    size_t size;
    int corrupt_crc;
    uint32_t local_offset;
    uint32_t crc;
} ZipFixtureEntry;

static void put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}
static void put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}
static void write_all(FILE *file, const void *data, size_t size) {
    assert(fwrite(data, 1u, size, file) == size);
}
static uint32_t crc_for(const uint8_t *data, size_t size) {
    return (uint32_t)crc32(0L, data, (uInt)size);
}
static void make_xapk(const char *path, ZipFixtureEntry *entries,
                      uint16_t count) {
    FILE *file = fopen(path, "wb");
    uint8_t header[46], eocd[22];
    long central_offset;
    uint32_t i;
    assert(file != NULL);
    for (i = 0u; i < count; ++i) {
        uint8_t local[30];
        size_t name_length = strlen(entries[i].name);
        entries[i].local_offset = (uint32_t)ftell(file);
        entries[i].crc = crc_for(entries[i].data, entries[i].size);
        if (entries[i].corrupt_crc) entries[i].crc ^= UINT32_C(1);
        memset(local, 0, sizeof(local));
        put32(local, UINT32_C(0x04034b50));
        put16(local + 4, 20u);
        put16(local + 8, 0u);
        put32(local + 14, entries[i].crc);
        put32(local + 18, (uint32_t)entries[i].size);
        put32(local + 22, (uint32_t)entries[i].size);
        put16(local + 26, (uint16_t)name_length);
        write_all(file, local, sizeof(local));
        write_all(file, entries[i].name, name_length);
        write_all(file, entries[i].data, entries[i].size);
    }
    central_offset = ftell(file);
    for (i = 0u; i < count; ++i) {
        size_t name_length = strlen(entries[i].name);
        memset(header, 0, sizeof(header));
        put32(header, UINT32_C(0x02014b50));
        put16(header + 4, 20u);
        put16(header + 6, 20u);
        put32(header + 16, entries[i].crc);
        put32(header + 20, (uint32_t)entries[i].size);
        put32(header + 24, (uint32_t)entries[i].size);
        put16(header + 28, (uint16_t)name_length);
        put32(header + 42, entries[i].local_offset);
        write_all(file, header, sizeof(header));
        write_all(file, entries[i].name, name_length);
    }
    {
        long central_end = ftell(file);
        memset(eocd, 0, sizeof(eocd));
        put32(eocd, UINT32_C(0x06054b50));
        put16(eocd + 8, count);
        put16(eocd + 10, count);
        put32(eocd + 12, (uint32_t)(central_end - central_offset));
        put32(eocd + 16, (uint32_t)central_offset);
        write_all(file, eocd, sizeof(eocd));
    }
    assert(fclose(file) == 0);
}
static void join_path(char *out, size_t capacity,
                      const char *directory, const char *name) {
    int n = snprintf(out, capacity, "%s/%s", directory, name);
    assert(n > 0 && (size_t)n < capacity);
}
static void read_equals(const char *path, const uint8_t *expected,
                        size_t expected_size) {
    uint8_t buffer[256];
    FILE *file = fopen(path, "rb");
    size_t got;
    assert(file != NULL && expected_size <= sizeof(buffer));
    got = fread(buffer, 1u, sizeof(buffer), file);
    assert(got == expected_size);
    assert(memcmp(buffer, expected, expected_size) == 0);
    assert(fclose(file) == 0);
}
static void assert_missing(const char *path) {
    struct stat st;
    assert(lstat(path, &st) != 0);
}
static void remove_directory(const char *directory,
                             const char *const *names, size_t count) {
    size_t i;
    char path[1024];
    for (i = 0u; i < count; ++i) {
        join_path(path, sizeof(path), directory, names[i]);
        (void)unlink(path);
    }
    (void)rmdir(directory);
}

static void test_success_and_crc_verified_files(void) {
    static const uint8_t base_data[] = { 'b', 'a', 's', 'e' };
    static const uint8_t arm_data[] = { 'a', 'r', 'm', '6', '4' };
    ZipFixtureEntry entries[] = {
        { "base.apk", base_data, sizeof(base_data), 0, 0u, 0u },
        { "splits/arm64.apk", arm_data, sizeof(arm_data), 0, 0u, 0u }
    };
    char root[] = "/tmp/apex-xapk-ok-XXXXXX";
    char archive[1024], base[1024], arm[1024];
    const char *names[] = { "base.apk", "arm64.apk" };
    ApexXapkStageReport report;
    assert(mkdtemp(root) != NULL);
    join_path(archive, sizeof(archive), root, "input.xapk");
    join_path(base, sizeof(base), root, "base.apk");
    join_path(arm, sizeof(arm), root, "arm64.apk");
    make_xapk(archive, entries, 2u);
    /* Stage into a separate empty directory. */
    {
        char destination[1024];
        join_path(destination, sizeof(destination), root, "staged");
        assert(mkdir(destination, 0700) == 0);
        assert(apex_xapk_stage_splits(archive, destination, &report) ==
               APEX_XAPK_STAGE_OK);
        assert(report.archive_entry_count == 2u);
        assert(report.apk_entry_count == 2u);
        assert(report.staged_split_count == 2u);
        assert(report.total_staged_bytes == sizeof(base_data) + sizeof(arm_data));
        join_path(base, sizeof(base), destination, "base.apk");
        join_path(arm, sizeof(arm), destination, "arm64.apk");
        read_equals(base, base_data, sizeof(base_data));
        read_equals(arm, arm_data, sizeof(arm_data));
        assert(unlink(base) == 0 && unlink(arm) == 0);
        assert(rmdir(destination) == 0);
    }
    assert(unlink(archive) == 0);
    remove_directory(root, NULL, 0u);
    (void)names;
}

static void test_duplicate_basename_rejected_before_writes(void) {
    static const uint8_t payload[] = { 1u, 2u, 3u };
    ZipFixtureEntry entries[] = {
        { "base.apk", payload, sizeof(payload), 0, 0u, 0u },
        { "nested/BASE.APK", payload, sizeof(payload), 0, 0u, 0u }
    };
    char root[] = "/tmp/apex-xapk-dup-XXXXXX";
    char archive[1024], destination[1024], output[1024];
    ApexXapkStageReport report;
    assert(mkdtemp(root) != NULL);
    join_path(archive, sizeof(archive), root, "input.xapk");
    join_path(destination, sizeof(destination), root, "staged");
    join_path(output, sizeof(output), destination, "base.apk");
    assert(mkdir(destination, 0700) == 0);
    make_xapk(archive, entries, 2u);
    assert(apex_xapk_stage_splits(archive, destination, &report) ==
           APEX_XAPK_STAGE_ERR_DUPLICATE);
    assert_missing(output);
    assert(unlink(archive) == 0);
    assert(rmdir(destination) == 0);
    assert(rmdir(root) == 0);
}

static void test_crc_failure_rolls_back_prior_split(void) {
    static const uint8_t base_data[] = { 'b', 'a', 's', 'e' };
    static const uint8_t bad_data[] = { 'b', 'a', 'd' };
    ZipFixtureEntry entries[] = {
        { "base.apk", base_data, sizeof(base_data), 0, 0u, 0u },
        { "split_bad.apk", bad_data, sizeof(bad_data), 1, 0u, 0u }
    };
    char root[] = "/tmp/apex-xapk-crc-XXXXXX";
    char archive[1024], destination[1024], base[1024], bad[1024];
    ApexXapkStageReport report;
    assert(mkdtemp(root) != NULL);
    join_path(archive, sizeof(archive), root, "input.xapk");
    join_path(destination, sizeof(destination), root, "staged");
    join_path(base, sizeof(base), destination, "base.apk");
    join_path(bad, sizeof(bad), destination, "split_bad.apk");
    assert(mkdir(destination, 0700) == 0);
    make_xapk(archive, entries, 2u);
    assert(apex_xapk_stage_splits(archive, destination, &report) ==
           APEX_XAPK_STAGE_ERR_ZIP);
    assert_missing(base);
    assert_missing(bad);
    assert(unlink(archive) == 0);
    assert(rmdir(destination) == 0);
    assert(rmdir(root) == 0);
}

static void test_nonempty_destination_is_not_modified(void) {
    static const uint8_t payload[] = { 9u, 8u, 7u };
    ZipFixtureEntry entry = { "base.apk", payload, sizeof(payload), 0, 0u, 0u };
    char root[] = "/tmp/apex-xapk-existing-XXXXXX";
    char archive[1024], destination[1024], marker[1024];
    ApexXapkStageReport report;
    static const uint8_t marker_data[] = { 'k', 'e', 'e', 'p' };
    FILE *file;
    assert(mkdtemp(root) != NULL);
    join_path(archive, sizeof(archive), root, "input.xapk");
    join_path(destination, sizeof(destination), root, "staged");
    join_path(marker, sizeof(marker), destination, "keep.txt");
    assert(mkdir(destination, 0700) == 0);
    file = fopen(marker, "wb");
    assert(file != NULL);
    write_all(file, marker_data, sizeof(marker_data));
    assert(fclose(file) == 0);
    make_xapk(archive, &entry, 1u);
    assert(apex_xapk_stage_splits(archive, destination, &report) ==
           APEX_XAPK_STAGE_ERR_DESTINATION);
    read_equals(marker, marker_data, sizeof(marker_data));
    assert(unlink(marker) == 0);
    assert(unlink(archive) == 0);
    assert(rmdir(destination) == 0);
    assert(rmdir(root) == 0);
}

int main(void) {
    test_success_and_crc_verified_files();
    test_duplicate_basename_rejected_before_writes();
    test_crc_failure_rolls_back_prior_split();
    test_nonempty_destination_is_not_modified();
    puts("Android XAPK split staging tests passed.");
    return 0;
}
