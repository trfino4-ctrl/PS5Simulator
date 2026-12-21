#include "android_aasset_compat.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

#define APK_FIXTURE "build/apex_aasset_archive_fixture.apk"

static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void write_apk(unsigned method, int bad_crc) {
    static const char name[] = "assets/demo.txt";
    static const uint8_t payload[] = "APEX_ZIP_ASSET_DATA";
    uint8_t compressed[256];
    size_t name_len = sizeof(name) - 1u;
    size_t compressed_len = sizeof(payload) - 1u;
    size_t position = 0u, central_offset;
    uint32_t crc = (uint32_t)crc32(0L, payload, (uInt)(sizeof(payload) - 1u));
    FILE *file;

    if (method == 8u) {
        z_stream stream;
        memset(&stream, 0, sizeof(stream));
        assert(deflateInit2(&stream, Z_BEST_COMPRESSION, Z_DEFLATED,
                            -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK);
        stream.next_in = (Bytef *)payload;
        stream.avail_in = (uInt)(sizeof(payload) - 1u);
        stream.next_out = compressed;
        stream.avail_out = sizeof(compressed);
        assert(deflate(&stream, Z_FINISH) == Z_STREAM_END);
        compressed_len = (size_t)stream.total_out;
        assert(deflateEnd(&stream) == Z_OK);
    } else {
        memcpy(compressed, payload, compressed_len);
    }

    file = fopen(APK_FIXTURE, "wb");
    assert(file != NULL);
    {
        uint8_t local[30];
        memset(local, 0, sizeof(local));
        put32(local, UINT32_C(0x04034b50));
        put16(local + 4, 20u);
        put16(local + 8, (uint16_t)method);
        put32(local + 14, bad_crc ? crc ^ 1u : crc);
        put32(local + 18, (uint32_t)compressed_len);
        put32(local + 22, (uint32_t)(sizeof(payload) - 1u));
        put16(local + 26, (uint16_t)name_len);
        assert(fwrite(local, 1u, sizeof(local), file) == sizeof(local));
        assert(fwrite(name, 1u, name_len, file) == name_len);
        assert(fwrite(compressed, 1u, compressed_len, file) == compressed_len);
        position = sizeof(local) + name_len + compressed_len;
    }
    central_offset = position;
    {
        uint8_t central[46];
        memset(central, 0, sizeof(central));
        put32(central, UINT32_C(0x02014b50));
        put16(central + 4, 20u);
        put16(central + 6, 20u);
        put16(central + 10, (uint16_t)method);
        put32(central + 16, bad_crc ? crc ^ 1u : crc);
        put32(central + 20, (uint32_t)compressed_len);
        put32(central + 24, (uint32_t)(sizeof(payload) - 1u));
        put16(central + 28, (uint16_t)name_len);
        assert(fwrite(central, 1u, sizeof(central), file) == sizeof(central));
        assert(fwrite(name, 1u, name_len, file) == name_len);
        position += sizeof(central) + name_len;
    }
    {
        uint8_t eocd[22];
        memset(eocd, 0, sizeof(eocd));
        put32(eocd, UINT32_C(0x06054b50));
        put16(eocd + 8, 1u);
        put16(eocd + 10, 1u);
        put32(eocd + 12, (uint32_t)(position - central_offset));
        put32(eocd + 16, (uint32_t)central_offset);
        assert(fwrite(eocd, 1u, sizeof(eocd), file) == sizeof(eocd));
    }
    assert(fclose(file) == 0);
}

static void test_apk_backed_aasset(unsigned method) {
    static const char expected[] = "APEX_ZIP_ASSET_DATA";
    ApexAndroidAssetManager manager;
    ApexAndroidAAsset *asset;
    char buffer[sizeof(expected)] = {0};
    const void *whole;

    write_apk(method, 0);
    assert(apex_android_asset_manager_init_apk(&manager, APK_FIXTURE) == APEX_ASSET_OK);
    asset = apex_android_aasset_open(&manager, "assets/demo.txt",
                                     APEX_AASSET_MODE_STREAMING);
    assert(asset != NULL);
    assert(apex_android_aasset_get_length64(asset) == (int64_t)(sizeof(expected)-1u));
    assert(apex_android_aasset_read(asset, buffer, 5u) == 5);
    assert(memcmp(buffer, expected, 5u) == 0);
    assert(apex_android_aasset_seek64(asset, 2, SEEK_SET) == 2);
    memset(buffer, 0, sizeof(buffer));
    assert(apex_android_aasset_read(asset, buffer, 4u) == 4);
    assert(memcmp(buffer, expected + 2u, 4u) == 0);
    assert(apex_android_aasset_get_remaining_length64(asset) ==
           (int64_t)(sizeof(expected)-1u-6u));
    whole = apex_android_aasset_get_buffer(asset);
    assert(whole != NULL);
    assert(memcmp(whole, expected, sizeof(expected)-1u) == 0);
    assert(apex_android_aasset_get_remaining_length64(asset) ==
           (int64_t)(sizeof(expected)-1u-6u));

    /* An open asset owns its reader and remains usable after manager reset. */
    apex_android_asset_manager_reset(&manager);
    memset(buffer, 0, sizeof(buffer));
    assert(apex_android_aasset_read(asset, buffer, 3u) == 3);
    assert(memcmp(buffer, expected + 6u, 3u) == 0);
    apex_android_aasset_close(asset);
    (void)remove(APK_FIXTURE);
}

static void test_corrupt_crc_is_reported(void) {
    ApexAndroidAssetManager manager;
    ApexAndroidAAsset *asset;
    static const char expected[] = "APEX_ZIP_ASSET_DATA";

    write_apk(8u, 1);
    assert(apex_android_asset_manager_init_apk(&manager, APK_FIXTURE) == APEX_ASSET_OK);
    asset = apex_android_aasset_open(&manager, "assets/demo.txt",
                                     APEX_AASSET_MODE_BUFFER);
    assert(asset != NULL);
    assert(apex_android_aasset_get_buffer(asset) == NULL);
    apex_android_aasset_close(asset);
    apex_android_asset_manager_reset(&manager);
    (void)remove(APK_FIXTURE);
}

int main(void) {
    test_apk_backed_aasset(0u);
    test_apk_backed_aasset(8u);
    test_corrupt_crc_is_reported();
    puts("APEX APK-backed AAsset tests: PASS");
    return 0;
}
