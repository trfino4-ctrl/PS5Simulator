#include "android_package.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

typedef struct {
    const char *name;
    const uint8_t *data;
    uint32_t size;
    uint16_t method;
    uint32_t local_offset;
} TestEntry;

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static size_t build_zip(uint8_t *out, size_t capacity,
                        TestEntry *entries, size_t count) {
    size_t cursor = 0, central_offset, i;
    if (count > 16) return 0;
    for (i = 0; i < count; ++i) {
        size_t name_length = strlen(entries[i].name);
        size_t needed = 30 + name_length + entries[i].size;
        if (name_length > UINT16_MAX || cursor > capacity ||
            needed > capacity - cursor) return 0;
        entries[i].local_offset = (uint32_t)cursor;
        memset(out + cursor, 0, 30);
        put32(out + cursor, UINT32_C(0x04034b50));
        put16(out + cursor + 4, 20);
        put16(out + cursor + 8, entries[i].method);
        put32(out + cursor + 14,
              (uint32_t)crc32(crc32(0L, Z_NULL, 0), entries[i].data,
                              (uInt)entries[i].size));
        put32(out + cursor + 18, entries[i].size);
        put32(out + cursor + 22, entries[i].size);
        put16(out + cursor + 26, (uint16_t)name_length);
        cursor += 30;
        memcpy(out + cursor, entries[i].name, name_length);
        cursor += name_length;
        if (entries[i].size) {
            memcpy(out + cursor, entries[i].data, entries[i].size);
            cursor += entries[i].size;
        }
    }

    central_offset = cursor;
    for (i = 0; i < count; ++i) {
        size_t name_length = strlen(entries[i].name);
        if (cursor > capacity || 46 + name_length > capacity - cursor) return 0;
        memset(out + cursor, 0, 46);
        put32(out + cursor, UINT32_C(0x02014b50));
        put16(out + cursor + 4, 20);
        put16(out + cursor + 6, 20);
        put16(out + cursor + 10, entries[i].method);
        put32(out + cursor + 16,
              (uint32_t)crc32(crc32(0L, Z_NULL, 0), entries[i].data,
                              (uInt)entries[i].size));
        put32(out + cursor + 20, entries[i].size);
        put32(out + cursor + 24, entries[i].size);
        put16(out + cursor + 28, (uint16_t)name_length);
        put32(out + cursor + 42, entries[i].local_offset);
        cursor += 46;
        memcpy(out + cursor, entries[i].name, name_length);
        cursor += name_length;
    }

    if (cursor > capacity || 22 > capacity - cursor) return 0;
    memset(out + cursor, 0, 22);
    put32(out + cursor, UINT32_C(0x06054b50));
    put16(out + cursor + 8, (uint16_t)count);
    put16(out + cursor + 10, (uint16_t)count);
    put32(out + cursor + 12, (uint32_t)(cursor - central_offset));
    put32(out + cursor + 16, (uint32_t)central_offset);
    cursor += 22;
    return cursor;
}

static void write_fixture(const char *path, const uint8_t *data, size_t size) {
    FILE *f = fopen(path, "wb");
    assert(f != NULL);
    assert(fwrite(data, 1, size, f) == size);
    assert(fclose(f) == 0);
}

static size_t build_deflated_xapk(uint8_t *out, size_t capacity,
                                    const char *entry_name,
                                    const uint8_t *payload, size_t payload_size,
                                    int corrupt_crc) {
    uint8_t compressed[8192];
    z_stream stream;
    size_t name_length = strlen(entry_name);
    size_t compressed_size, cursor = 0u, central_offset;
    uint32_t crc;
    FILE *unused = NULL;
    int zstatus;

    (void)unused;
    if (payload_size > UINT_MAX || name_length > UINT16_MAX ||
        payload_size > UINT32_MAX) return 0u;
    memset(&stream, 0, sizeof(stream));
    if (deflateInit2(&stream, Z_BEST_COMPRESSION, Z_DEFLATED,
                     -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) return 0u;
    stream.next_in = (Bytef *)payload;
    stream.avail_in = (uInt)payload_size;
    stream.next_out = compressed;
    stream.avail_out = sizeof(compressed);
    zstatus = deflate(&stream, Z_FINISH);
    compressed_size = (size_t)stream.total_out;
    if (deflateEnd(&stream) != Z_OK || zstatus != Z_STREAM_END) return 0u;
    crc = (uint32_t)crc32(crc32(0L, Z_NULL, 0), payload, (uInt)payload_size);
    if (corrupt_crc) crc ^= UINT32_C(1);

    if (30u + name_length + compressed_size + 46u + name_length + 22u > capacity)
        return 0u;
    memset(out + cursor, 0, 30u);
    put32(out + cursor, UINT32_C(0x04034b50));
    put16(out + cursor + 4u, 20u);
    put16(out + cursor + 8u, 8u);
    put32(out + cursor + 14u, crc);
    put32(out + cursor + 18u, (uint32_t)compressed_size);
    put32(out + cursor + 22u, (uint32_t)payload_size);
    put16(out + cursor + 26u, (uint16_t)name_length);
    cursor += 30u;
    memcpy(out + cursor, entry_name, name_length);
    cursor += name_length;
    memcpy(out + cursor, compressed, compressed_size);
    cursor += compressed_size;

    central_offset = cursor;
    memset(out + cursor, 0, 46u);
    put32(out + cursor, UINT32_C(0x02014b50));
    put16(out + cursor + 4u, 20u);
    put16(out + cursor + 6u, 20u);
    put16(out + cursor + 10u, 8u);
    put32(out + cursor + 16u, crc);
    put32(out + cursor + 20u, (uint32_t)compressed_size);
    put32(out + cursor + 24u, (uint32_t)payload_size);
    put16(out + cursor + 28u, (uint16_t)name_length);
    put32(out + cursor + 42u, 0u);
    cursor += 46u;
    memcpy(out + cursor, entry_name, name_length);
    cursor += name_length;

    memset(out + cursor, 0, 22u);
    put32(out + cursor, UINT32_C(0x06054b50));
    put16(out + cursor + 8u, 1u);
    put16(out + cursor + 10u, 1u);
    put32(out + cursor + 12u, (uint32_t)(cursor - central_offset));
    put32(out + cursor + 16u, (uint32_t)central_offset);
    cursor += 22u;
    return cursor;
}

static void test_stored_xapk_split_scan(void) {
    static const uint8_t manifest[] = {1, 2, 3};
    static const uint8_t dex[] = {4, 5, 6, 7};
    static const uint8_t so[] = {8, 9, 10, 11, 12};
    static const uint8_t dat[] = {13, 14, 15, 16, 17, 18};
    static const uint8_t pack[] = {19, 20, 21};
    static const uint8_t metadata[] = "{}";
    uint8_t apk[4096], xapk[12288];
    TestEntry apk_entries[] = {
        {"AndroidManifest.xml", manifest, sizeof(manifest), 0, 0},
        {"classes.dex", dex, sizeof(dex), 0, 0},
        {"lib/arm64-v8a/libpayback3.so", so, sizeof(so), 0, 0},
        {"assets/Data/sample.dat", dat, sizeof(dat), 0, 0},
        {"assets/Shaders/sample.pack", pack, sizeof(pack), 0, 0}
    };
    TestEntry xapk_entries[3];
    size_t apk_size, xapk_size;
    ApexPackageInfo info;

    apk_size = build_zip(apk, sizeof(apk), apk_entries,
                         sizeof(apk_entries) / sizeof(apk_entries[0]));
    assert(apk_size != 0);
    xapk_entries[0].name = "net.example.game.apk";
    xapk_entries[0].data = apk;
    xapk_entries[0].size = (uint32_t)apk_size;
    xapk_entries[0].method = 0;
    xapk_entries[1].name = "config.arm64_v8a.apk";
    xapk_entries[1].data = apk;
    xapk_entries[1].size = (uint32_t)apk_size;
    xapk_entries[1].method = 0;
    xapk_entries[2].name = "manifest.json";
    xapk_entries[2].data = metadata;
    xapk_entries[2].size = sizeof(metadata) - 1;
    xapk_entries[2].method = 0;

    xapk_size = build_zip(xapk, sizeof(xapk), xapk_entries, 3);
    assert(xapk_size != 0);
    write_fixture("build/test_split_scan.xapk", xapk, xapk_size);

    assert(apex_package_inspect_path("build/test_split_scan.xapk", &info) ==
           APEX_PACKAGE_OK);
    assert(info.zip_valid && info.is_xapk);
    assert(info.container_entries == 3);
    assert(info.nested_apk_count == 2);
    assert(info.inspected_apk_count == 2 && info.skipped_apk_count == 0);
    assert(info.apk_entries == 10);
    assert(info.manifest_count == 2 && info.has_manifest);
    assert(info.dex_file_count == 2 && info.has_dex);
    assert(info.arm64_library_count == 2);
    assert(info.asset_file_count == 4 && info.packed_asset_count == 4);
    assert(info.native_library_bytes == 10);
    assert(info.asset_bytes == 18);
    remove("build/test_split_scan.xapk");
}

static void test_compressed_split_is_scanned(void) {
    static const uint8_t manifest[] = {1, 2, 3};
    static const uint8_t dex[] = {4, 5, 6, 7};
    static const uint8_t so[] = {8, 9, 10, 11, 12};
    static const uint8_t asset[] = {13, 14, 15, 16};
    uint8_t apk[4096], xapk[8192];
    TestEntry apk_entries[] = {
        {"AndroidManifest.xml", manifest, sizeof(manifest), 0, 0},
        {"classes.dex", dex, sizeof(dex), 0, 0},
        {"lib/arm64-v8a/libgame.so", so, sizeof(so), 0, 0},
        {"assets/data/sample.dat", asset, sizeof(asset), 0, 0}
    };
    size_t apk_size, xapk_size;
    ApexPackageInfo info;

    apk_size = build_zip(apk, sizeof(apk), apk_entries,
                         sizeof(apk_entries) / sizeof(apk_entries[0]));
    assert(apk_size != 0u);
    xapk_size = build_deflated_xapk(xapk, sizeof(xapk),
                                    "config.arm64_v8a.apk",
                                    apk, apk_size, 0);
    assert(xapk_size != 0u);
    write_fixture("build/test_compressed_split.xapk", xapk, xapk_size);
    assert(apex_package_inspect_path("build/test_compressed_split.xapk", &info) ==
           APEX_PACKAGE_OK);
    assert(info.zip_valid && info.nested_apk_count == 1u);
    assert(info.inspected_apk_count == 1u && info.skipped_apk_count == 0u);
    assert(info.apk_entries == 4u);
    assert(info.manifest_count == 1u && info.has_manifest);
    assert(info.dex_file_count == 1u && info.has_dex);
    assert(info.arm64_library_count == 1u);
    assert(info.asset_file_count == 1u && info.asset_bytes == sizeof(asset));
    remove("build/test_compressed_split.xapk");

    xapk_size = build_deflated_xapk(xapk, sizeof(xapk),
                                    "config.arm64_v8a.apk",
                                    apk, apk_size, 1);
    assert(xapk_size != 0u);
    write_fixture("build/test_compressed_split_bad_crc.xapk", xapk, xapk_size);
    assert(apex_package_inspect_path("build/test_compressed_split_bad_crc.xapk",
                                    &info) == APEX_PACKAGE_OK);
    assert(info.zip_valid && info.nested_apk_count == 1u);
    assert(info.inspected_apk_count == 0u && info.skipped_apk_count == 1u);
    assert(info.apk_entries == 0u && info.manifest_count == 0u);
    remove("build/test_compressed_split_bad_crc.xapk");
}

static void test_standalone_apk_and_bad_file(void) {
    static const uint8_t manifest[] = {1};
    uint8_t apk[1024];
    TestEntry entries[] = {{"AndroidManifest.xml", manifest, 1, 0, 0}};
    size_t size = build_zip(apk, sizeof(apk), entries, 1);
    ApexPackageInfo info;
    assert(size != 0);
    write_fixture("build/test_single.apk", apk, size);
    assert(apex_package_inspect_path("build/test_single.apk", &info) ==
           APEX_PACKAGE_OK);
    assert(info.zip_valid && !info.is_xapk);
    assert(info.container_entries == 1 && info.inspected_apk_count == 1);
    assert(info.manifest_count == 1 && info.has_manifest);
    remove("build/test_single.apk");

    memset(apk, 0, sizeof(apk));
    write_fixture("build/test_invalid.apk", apk, sizeof(apk));
    assert(apex_package_inspect_path("build/test_invalid.apk", &info) ==
           APEX_PACKAGE_ERR_CORRUPT);
    remove("build/test_invalid.apk");
}

int main(void) {
    test_stored_xapk_split_scan();
    test_compressed_split_is_scanned();
    test_standalone_apk_and_bad_file();
    puts("Android APK/XAPK split inventory: all tests passed");
    return 0;
}
