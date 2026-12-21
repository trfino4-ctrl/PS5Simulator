#include "android_native_libs.h"
#include "android_zip.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

typedef struct {
    const char *name;
    const uint8_t *data;
    size_t size;
    uint32_t local_offset;
} TestEntry;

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

static void put64(uint8_t *p, uint64_t value) {
    put32(p, (uint32_t)value);
    put32(p + 4, (uint32_t)(value >> 32));
}

static uint32_t crc32_bytes(const uint8_t *data, size_t size) {
    return (uint32_t)crc32(crc32(0L, Z_NULL, 0), data, (uInt)size);
}

static size_t build_archive(uint8_t *out, size_t capacity,
                            TestEntry *entries, size_t count) {
    size_t cursor = 0u, central_offset, i;
    if (count > 16u) return 0u;
    for (i = 0u; i < count; ++i) {
        size_t name_length = strlen(entries[i].name);
        size_t needed = 30u + name_length + entries[i].size;
        if (name_length == 0u || name_length > UINT16_MAX ||
            entries[i].size > UINT32_MAX || cursor > capacity ||
            needed > capacity - cursor) return 0u;
        entries[i].local_offset = (uint32_t)cursor;
        memset(out + cursor, 0, 30u);
        put32(out + cursor, UINT32_C(0x04034b50));
        put16(out + cursor + 4u, 20u);
        put32(out + cursor + 14u, crc32_bytes(entries[i].data, entries[i].size));
        put32(out + cursor + 18u, (uint32_t)entries[i].size);
        put32(out + cursor + 22u, (uint32_t)entries[i].size);
        put16(out + cursor + 26u, (uint16_t)name_length);
        cursor += 30u;
        memcpy(out + cursor, entries[i].name, name_length);
        cursor += name_length;
        memcpy(out + cursor, entries[i].data, entries[i].size);
        cursor += entries[i].size;
    }

    central_offset = cursor;
    for (i = 0u; i < count; ++i) {
        size_t name_length = strlen(entries[i].name);
        if (cursor > capacity || 46u + name_length > capacity - cursor) return 0u;
        memset(out + cursor, 0, 46u);
        put32(out + cursor, UINT32_C(0x02014b50));
        put16(out + cursor + 4u, 20u);
        put16(out + cursor + 6u, 20u);
        put32(out + cursor + 16u, crc32_bytes(entries[i].data, entries[i].size));
        put32(out + cursor + 20u, (uint32_t)entries[i].size);
        put32(out + cursor + 24u, (uint32_t)entries[i].size);
        put16(out + cursor + 28u, (uint16_t)name_length);
        put32(out + cursor + 42u, entries[i].local_offset);
        cursor += 46u;
        memcpy(out + cursor, entries[i].name, name_length);
        cursor += name_length;
    }

    if (cursor > capacity || 22u > capacity - cursor) return 0u;
    memset(out + cursor, 0, 22u);
    put32(out + cursor, UINT32_C(0x06054b50));
    put16(out + cursor + 8u, (uint16_t)count);
    put16(out + cursor + 10u, (uint16_t)count);
    put32(out + cursor + 12u, (uint32_t)(cursor - central_offset));
    put32(out + cursor + 16u, (uint32_t)central_offset);
    return cursor + 22u;
}

static void make_arm64_elf(uint8_t elf[128]) {
    uint8_t *program;
    memset(elf, 0, 128u);
    elf[0] = 0x7fu;
    elf[1] = 'E';
    elf[2] = 'L';
    elf[3] = 'F';
    elf[4] = 2u; /* ELFCLASS64 */
    elf[5] = 1u; /* ELFDATA2LSB */
    elf[6] = 1u; /* EV_CURRENT */
    put16(elf + 16u, 3u); /* ET_DYN */
    put16(elf + 18u, 183u); /* EM_AARCH64 */
    put32(elf + 20u, 1u);
    put64(elf + 32u, 64u);
    put16(elf + 52u, 64u);
    put16(elf + 54u, 56u);
    put16(elf + 56u, 1u);
    program = elf + 64u;
    put32(program, 1u); /* PT_LOAD */
    put32(program + 4u, 5u); /* PF_R | PF_X */
    put64(program + 8u, 0u);
    put64(program + 16u, 0u);
    put64(program + 32u, 128u);
    put64(program + 40u, 128u);
    put64(program + 48u, 4096u);
}

static void write_file(const char *path, const uint8_t *bytes, size_t size) {
    FILE *file = fopen(path, "wb");
    assert(file != NULL);
    assert(fwrite(bytes, 1u, size, file) == size);
    assert(fclose(file) == 0);
}

static int file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

static void test_arm64_native_extraction(void) {
    uint8_t good_elf[128], other_elf[128], bad_elf[96];
    uint8_t archive_bytes[8192], extracted[128];
    static const uint8_t asset[] = "not a native library";
    static const uint8_t empty[] = {0u};
    TestEntry entries[5];
    size_t archive_size;
    FILE *file;
    ApexZipArchive *zip = NULL;
    ApexZipEntryInfo entry_info;
    uint32_t entry_count = 0u;
    ApexAndroidNativeLibrarySet set;

    (void)rmdir("build/native_extract");
    (void)rmdir("build/native_extract_link");
    (void)unlink("build/native_extract_link");
    make_arm64_elf(good_elf);
    make_arm64_elf(other_elf);
    memset(bad_elf, 0x41, sizeof(bad_elf));

    entries[0].name = "lib/arm64-v8a/libgood.so";
    entries[0].data = good_elf;
    entries[0].size = sizeof(good_elf);
    entries[1].name = "lib/arm64-v8a/libbad.so";
    entries[1].data = bad_elf;
    entries[1].size = sizeof(bad_elf);
    entries[2].name = "lib/x86_64/libother.so";
    entries[2].data = other_elf;
    entries[2].size = sizeof(other_elf);
    entries[3].name = "assets/data.txt";
    entries[3].data = asset;
    entries[3].size = sizeof(asset) - 1u;
    entries[4].name = "META-INF/";
    entries[4].data = empty;
    entries[4].size = 0u;

    archive_size = build_archive(archive_bytes, sizeof(archive_bytes), entries, 5u);
    assert(archive_size != 0u);
    write_file("build/android_native_test.apk", archive_bytes, archive_size);

    assert(apex_zip_archive_open("build/android_native_test.apk", &zip) == APEX_ZIP_OK);
    assert(apex_zip_archive_entry_count(zip, &entry_count) == APEX_ZIP_OK);
    assert(entry_count == 5u);
    assert(apex_zip_archive_entry_info(zip, 0u, &entry_info) == APEX_ZIP_OK);
    assert(strcmp(entry_info.name, "lib/arm64-v8a/libgood.so") == 0);
    assert(entry_info.uncompressed_size == sizeof(good_elf));
    assert(entry_info.is_directory == 0u);
    assert(apex_zip_archive_entry_info(zip, 4u, &entry_info) == APEX_ZIP_OK);
    assert(strcmp(entry_info.name, "META-INF/") == 0);
    assert(entry_info.is_directory == 1u);
    assert(apex_zip_archive_entry_info(zip, 5u, &entry_info) == APEX_ZIP_ERR_NOT_FOUND);
    apex_zip_archive_close(zip);

    memset(&set, 0, sizeof(set));
    assert(apex_android_native_extract_apk(
        "build/android_native_test.apk", "build/native_extract", &set) ==
        APEX_NATIVE_OK);
    assert(set.archive_entry_count == 5u);
    assert(set.native_candidate_count == 3u);
    assert(set.arm64_candidate_count == 2u);
    assert(set.other_abi_skipped_count == 1u);
    assert(set.invalid_elf_skipped_count == 1u);
    assert(set.extracted_count == 1u);
    assert(set.extracted_bytes == sizeof(good_elf));
    assert(strcmp(set.libraries[0].file_name, "libgood.so") == 0);
    assert(file_exists("build/native_extract/libgood.so"));
    assert(!file_exists("build/native_extract/libbad.so"));
    assert(!file_exists("build/native_extract/libother.so"));

    file = fopen("build/native_extract/libgood.so", "rb");
    assert(file != NULL);
    assert(fread(extracted, 1u, sizeof(extracted), file) == sizeof(extracted));
    assert(fclose(file) == 0);
    assert(memcmp(extracted, good_elf, sizeof(good_elf)) == 0);

    /* A second extraction cannot overwrite an existing staged library. */
    memset(&set, 0, sizeof(set));
    assert(apex_android_native_extract_apk(
        "build/android_native_test.apk", "build/native_extract", &set) ==
        APEX_NATIVE_ERR_EXISTS);
    assert(file_exists("build/native_extract/libgood.so"));

    assert(symlink("build/native_extract", "build/native_extract_link") == 0);
    assert(apex_android_native_extract_apk(
        "build/android_native_test.apk", "build/native_extract_link", &set) ==
        APEX_NATIVE_ERR_PATH);

    (void)unlink("build/native_extract/libgood.so");
    (void)rmdir("build/native_extract");
    (void)unlink("build/native_extract_link");
    (void)unlink("build/android_native_test.apk");
}

int main(void) {
    test_arm64_native_extraction();
    puts("Android APK ARM64 native-library staging: all tests passed");
    return 0;
}
