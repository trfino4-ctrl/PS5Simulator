#include "android_aasset_compat.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FIXTURE_ROOT "build/apex_aasset_fixture"
#define FIXTURE_FILE FIXTURE_ROOT "/asset.bin"

static void create_fixture(void) {
    FILE *file;
    (void)remove(FIXTURE_FILE);
    (void)rmdir(FIXTURE_ROOT);
    assert(mkdir(FIXTURE_ROOT, 0700) == 0);
    file = fopen(FIXTURE_FILE, "wb");
    assert(file != NULL);
    assert(fwrite("APEX_ASSET", 1u, 10u, file) == 10u);
    assert(fclose(file) == 0);
}

static void remove_fixture(void) {
    (void)remove(FIXTURE_FILE);
    (void)rmdir(FIXTURE_ROOT);
}

static void test_stream_read_seek_and_buffer(void) {
    ApexAndroidAssetManager manager;
    ApexAndroidAAsset *asset;
    char buffer[10];
    const void *whole;

    create_fixture();
    assert(apex_android_asset_manager_init(&manager, FIXTURE_ROOT) ==
           APEX_ASSET_OK);

    asset = apex_android_aasset_open(&manager, "asset.bin",
                                     APEX_AASSET_MODE_STREAMING);
    assert(asset != NULL);
    assert(apex_android_aasset_is_allocated(asset) == 0);
    assert(apex_android_aasset_get_length64(asset) == 10);
    assert(apex_android_aasset_get_remaining_length64(asset) == 10);

    assert(apex_android_aasset_read(asset, buffer, 4u) == 4);
    assert(memcmp(buffer, "APEX", 4u) == 0);
    assert(apex_android_aasset_get_remaining_length64(asset) == 6);

    whole = apex_android_aasset_get_buffer(asset);
    assert(whole != NULL);
    assert(memcmp(whole, "APEX_ASSET", 10u) == 0);
    assert(apex_android_aasset_is_allocated(asset) == 1);
    /* getBuffer must preserve the caller's current streaming cursor. */
    assert(apex_android_aasset_get_remaining_length64(asset) == 6);

    assert(apex_android_aasset_read(asset, buffer, 2u) == 2);
    assert(memcmp(buffer, "_A", 2u) == 0);
    assert(apex_android_aasset_seek64(asset, -2, SEEK_CUR) == 4);
    assert(apex_android_aasset_read(asset, buffer, 6u) == 6);
    assert(memcmp(buffer, "_ASSET", 6u) == 0);

    assert(apex_android_aasset_seek64(asset, 0, SEEK_END) == 10);
    assert(apex_android_aasset_read(asset, buffer, 1u) == 0);
    assert(apex_android_aasset_seek64(asset, 1, SEEK_CUR) == -1);

    apex_android_aasset_close(asset);
    apex_android_asset_manager_reset(&manager);
    remove_fixture();
}

static void test_modes_and_invalid_inputs(void) {
    ApexAndroidAssetManager manager;
    ApexAndroidAAsset *asset;

    create_fixture();
    assert(apex_android_asset_manager_init(&manager, FIXTURE_ROOT) ==
           APEX_ASSET_OK);

    asset = apex_android_aasset_open(&manager, "asset.bin",
                                     APEX_AASSET_MODE_UNKNOWN);
    assert(asset != NULL);
    apex_android_aasset_close(asset);

    asset = apex_android_aasset_open(&manager, "asset.bin",
                                     APEX_AASSET_MODE_RANDOM);
    assert(asset != NULL);
    apex_android_aasset_close(asset);

    asset = apex_android_aasset_open(&manager, "asset.bin",
                                     APEX_AASSET_MODE_BUFFER);
    assert(asset != NULL);
    assert(apex_android_aasset_get_buffer(asset) != NULL);
    apex_android_aasset_close(asset);

    assert(apex_android_aasset_open(&manager, "asset.bin", -1) == NULL);
    assert(apex_android_aasset_open(&manager, "asset.bin", 4) == NULL);
    assert(apex_android_aasset_open(&manager, "../asset.bin",
                                    APEX_AASSET_MODE_STREAMING) == NULL);
    assert(apex_android_aasset_open(NULL, "asset.bin",
                                    APEX_AASSET_MODE_STREAMING) == NULL);
    assert(apex_android_aasset_open(&manager, NULL,
                                    APEX_AASSET_MODE_STREAMING) == NULL);
    assert(apex_android_aasset_read(NULL, NULL, 0u) == -1);
    assert(apex_android_aasset_read(NULL, NULL, 1u) == -1);
    assert(apex_android_aasset_get_length64(NULL) == -1);
    assert(apex_android_aasset_get_remaining_length64(NULL) == -1);
    assert(apex_android_aasset_get_buffer(NULL) == NULL);
    assert(apex_android_aasset_is_allocated(NULL) == 0);
    assert(apex_android_aasset_seek64(NULL, 0, SEEK_SET) == -1);
    apex_android_aasset_close(NULL);

    apex_android_asset_manager_reset(&manager);
    remove_fixture();
}

int main(void) {
    test_stream_read_seek_and_buffer();
    test_modes_and_invalid_inputs();
    puts("APEX NDK AAsset compatibility tests: PASS");
    return 0;
}
