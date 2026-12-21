#include "android_assets.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FIXTURE_ROOT "build/apex_asset_fixture"
#define FIXTURE_SUBDIR FIXTURE_ROOT "/textures"
#define FIXTURE_FILE FIXTURE_SUBDIR "/demo.bin"
#define FIXTURE_LINK FIXTURE_ROOT "/escape.bin"
#define FIXTURE_DIR_LINK FIXTURE_ROOT "/outside"

static void create_fixture(void) {
    FILE *file;
    (void)remove(FIXTURE_LINK);
    (void)remove(FIXTURE_DIR_LINK);
    (void)remove(FIXTURE_FILE);
    (void)rmdir(FIXTURE_SUBDIR);
    (void)rmdir(FIXTURE_ROOT);
    assert(mkdir(FIXTURE_ROOT, 0700) == 0);
    assert(mkdir(FIXTURE_SUBDIR, 0700) == 0);
    file = fopen(FIXTURE_FILE, "wb");
    assert(file != NULL);
    assert(fwrite("APEXDATA", 1u, 8u, file) == 8u);
    assert(fclose(file) == 0);
}

static void remove_fixture(void) {
    (void)remove(FIXTURE_LINK);
    (void)remove(FIXTURE_DIR_LINK);
    (void)remove(FIXTURE_FILE);
    (void)rmdir(FIXTURE_SUBDIR);
    (void)rmdir(FIXTURE_ROOT);
}

static void test_open_read_seek_and_close(void) {
    ApexAndroidAssetManager manager;
    ApexAndroidAsset asset;
    char buffer[8];
    size_t bytes_read = 0u;
    uint64_t position = 0u;
    uint64_t length = 0u;

    create_fixture();
    assert(apex_android_asset_manager_init(&manager, FIXTURE_ROOT) ==
           APEX_ASSET_OK);
    assert(manager.initialized == 1u);
    assert(apex_android_asset_open(&manager, "textures/demo.bin", &asset) ==
           APEX_ASSET_OK);

    assert(apex_android_asset_length(&asset, &length) == APEX_ASSET_OK);
    assert(length == 8u);
    assert(apex_android_asset_read(&asset, buffer, 3u, &bytes_read) ==
           APEX_ASSET_OK);
    assert(bytes_read == 3u);
    assert(memcmp(buffer, "APE", 3u) == 0);
    assert(apex_android_asset_tell(&asset, &position) == APEX_ASSET_OK);
    assert(position == 3u);

    assert(apex_android_asset_seek(&asset, -1, APEX_ASSET_SEEK_CUR,
                                   &position) == APEX_ASSET_OK);
    assert(position == 2u);
    memset(buffer, 0, sizeof(buffer));
    assert(apex_android_asset_read(&asset, buffer, 4u, &bytes_read) ==
           APEX_ASSET_OK);
    assert(bytes_read == 4u);
    assert(memcmp(buffer, "EXDA", 4u) == 0);

    assert(apex_android_asset_seek(&asset, 0, APEX_ASSET_SEEK_END,
                                   &position) == APEX_ASSET_OK);
    assert(position == 8u);
    assert(apex_android_asset_read(&asset, buffer, 1u, &bytes_read) ==
           APEX_ASSET_OK);
    assert(bytes_read == 0u);
    assert(apex_android_asset_seek(&asset, 1, APEX_ASSET_SEEK_CUR,
                                   &position) == APEX_ASSET_ERR_RANGE);
    assert(apex_android_asset_tell(&asset, &position) == APEX_ASSET_OK);
    assert(position == 8u);
    assert(apex_android_asset_seek(&asset, -9, APEX_ASSET_SEEK_END,
                                   &position) == APEX_ASSET_ERR_RANGE);
    assert(apex_android_asset_tell(&asset, &position) == APEX_ASSET_OK);
    assert(position == 8u);
    assert(apex_android_asset_close(&asset) == APEX_ASSET_OK);
    assert(apex_android_asset_close(&asset) == APEX_ASSET_ERR_NOT_OPEN);

    apex_android_asset_manager_reset(&manager);
    assert(manager.initialized == 0u);
    remove_fixture();
}

static void test_reject_paths_and_invalid_handles(void) {
    ApexAndroidAssetManager manager;
    ApexAndroidAsset asset;
    uint64_t position = 0u;
    size_t bytes_read = 0u;

    create_fixture();
    assert(apex_android_asset_manager_init(&manager, FIXTURE_ROOT) ==
           APEX_ASSET_OK);

    assert(apex_android_asset_open(&manager, "../etc/passwd", &asset) ==
           APEX_ASSET_ERR_PATH);
    assert(apex_android_asset_open(&manager, "/etc/passwd", &asset) ==
           APEX_ASSET_ERR_PATH);
    assert(apex_android_asset_open(&manager, "textures/../demo.bin", &asset) ==
           APEX_ASSET_ERR_PATH);
    assert(apex_android_asset_open(&manager, "textures//demo.bin", &asset) ==
           APEX_ASSET_ERR_PATH);
    assert(apex_android_asset_open(&manager, "textures/./demo.bin", &asset) ==
           APEX_ASSET_ERR_PATH);
    assert(apex_android_asset_open(&manager, "textures\\demo.bin", &asset) ==
           APEX_ASSET_ERR_PATH);
    {
        const char control_path[] = "textures/\nfile.bin";
        assert(apex_android_asset_open(&manager, control_path, &asset) ==
               APEX_ASSET_ERR_PATH);
    }
    assert(apex_android_asset_open(&manager, "", &asset) ==
           APEX_ASSET_ERR_PATH);
    assert(apex_android_asset_open(&manager, "missing.bin", &asset) ==
           APEX_ASSET_ERR_IO);
    assert(apex_android_asset_read(&asset, NULL, 0u, &bytes_read) ==
           APEX_ASSET_ERR_NOT_OPEN);
    assert(apex_android_asset_read(&asset, NULL, 2u, &bytes_read) ==
           APEX_ASSET_ERR_ARGUMENT);
    assert(apex_android_asset_tell(&asset, &position) ==
           APEX_ASSET_ERR_NOT_OPEN);
    assert(apex_android_asset_length(&asset, &position) ==
           APEX_ASSET_ERR_NOT_OPEN);
    assert(apex_android_asset_close(&asset) == APEX_ASSET_ERR_NOT_OPEN);
    assert(apex_android_asset_seek(&asset, 0, APEX_ASSET_SEEK_SET,
                                   &position) == APEX_ASSET_ERR_NOT_OPEN);

    apex_android_asset_manager_reset(&manager);
    assert(apex_android_asset_open(&manager, "textures/demo.bin", &asset) ==
           APEX_ASSET_ERR_ROOT);
    remove_fixture();
}

static void test_reject_symlink_escape(void) {
    ApexAndroidAssetManager manager;
    ApexAndroidAsset asset;

    create_fixture();
    assert(symlink("/etc/passwd", FIXTURE_LINK) == 0);
    assert(symlink("/etc", FIXTURE_DIR_LINK) == 0);
    assert(apex_android_asset_manager_init(&manager, FIXTURE_ROOT) ==
           APEX_ASSET_OK);

    assert(apex_android_asset_open(&manager, "escape.bin", &asset) ==
           APEX_ASSET_ERR_IO);
    assert(apex_android_asset_open(&manager, "outside/passwd", &asset) ==
           APEX_ASSET_ERR_IO);

    apex_android_asset_manager_reset(&manager);
    remove_fixture();
}

static void test_manager_validation(void) {
    ApexAndroidAssetManager manager;

    assert(apex_android_asset_manager_init(NULL, FIXTURE_ROOT) ==
           APEX_ASSET_ERR_ARGUMENT);
    assert(apex_android_asset_manager_init(&manager, NULL) ==
           APEX_ASSET_ERR_ARGUMENT);
    assert(apex_android_asset_manager_init(&manager, "") ==
           APEX_ASSET_ERR_ROOT);
    assert(apex_android_asset_manager_init(&manager, "build/no-such-directory") ==
           APEX_ASSET_ERR_ROOT);
    assert(apex_android_asset_open(NULL, "a", NULL) ==
           APEX_ASSET_ERR_ARGUMENT);
    assert(apex_android_asset_status_string(APEX_ASSET_OK) != NULL);
}

int main(void) {
    test_open_read_seek_and_close();
    test_reject_paths_and_invalid_handles();
    test_reject_symlink_escape();
    test_manager_validation();
    puts("APEX Android asset access tests: PASS");
    return 0;
}
