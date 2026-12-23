#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

/* The bundled OpenOrbis headers use BSD aliases hidden by this SDK sysroot. */
typedef unsigned short u_short;
typedef unsigned int u_int;

#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/UserService.h>
#include <orbis/Pad.h>
#include <orbis/Net.h>
#include <orbis/Sysmodule.h>

/* Older OpenOrbis SDK headers omit these VideoOut enum names. */
#ifndef ORBIS_VIDEO_OUT_TILING_MODE_LINEAR
#define ORBIS_VIDEO_OUT_TILING_MODE_LINEAR 1
#endif
#ifndef ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9
#define ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9 0
#endif

#include "a64_translate.h"
#include "a64_jit.h"
#include "android_elf.h"
#include "android_package.h"
#include "android_boot.h"
#include "android_runtime.h"
#include "graphics_gnm.h"

/*
 * APEX TransLayer - PS4 native front-end and APK/XAPK inventory milestone.
 * This program does NOT execute Android apps yet. It provides a native,
 * controller-driven shell and a ZIP/APK structure inspector.
 */

#define SCREEN_W 1920
#define SCREEN_H 1080
#define PIXEL_BYTES 4
#define FRAME_BYTES (SCREEN_W * SCREEN_H * PIXEL_BYTES)
#define BUFFER_COUNT 2
#define MAX_PACKAGES 64
#define MAX_PATH_LEN 384
#define MAX_NAME_LEN 112
#define MAX_VISIBLE 8
#define PAGE_COUNT 7

typedef struct { uint8_t r, g, b; } Color;
typedef struct {
    char path[MAX_PATH_LEN];
    char name[MAX_NAME_LEN];
    uint64_t size;
    uint16_t zip_entries;
    uint16_t nested_apks;
    uint16_t arm64_libs;
    uint16_t x86_64_libs;
    uint16_t armv7_libs;
    uint16_t inspected_apks;
    uint16_t skipped_apks;
    uint16_t asset_files;
    uint16_t packed_asset_files;
    uint64_t native_library_bytes;
    uint64_t asset_bytes;
    uint8_t is_xapk;
    uint8_t zip_valid;
    uint8_t has_manifest;
    uint8_t has_dex;
    uint8_t manifest_parsed;
    ApexManifestInfo manifest;
} PackageInfo;

typedef struct {
    int page;
    int selected_package;
    int scroll;
    int package_count;
    int last_scan_ok;
    int scan_complete;
    int jit_test_done;
    int jit_test_ok;
    int jit_test_result;
    int gpu_test_done;
    int gpu_test_ok;
    int gpu_test_result;
    uint32_t gpu_command_bytes;
    char scan_message[72];
    PackageInfo packages[MAX_PACKAGES];
    ApexAndroidRuntime selected_runtime;
    ApexAndroidStatus runtime_status;
    ApexAndroidBootSession boot_session;
    uint8_t boot_attempted;
    int runtime_configured;
    int linux_kit_ready;
    int linux_copy_failed;
    int linux_launch_attempted;
    int linux_launch_result;
    uint64_t linux_copy_done;
    uint64_t linux_copy_total;
    char linux_status[96];
} AppState;

static const Color C_BG       = {  8,  12,  20};
static const Color C_HEADER   = { 13,  20,  33};
static const Color C_PANEL    = { 17,  27,  43};
static const Color C_PANEL2   = { 22,  36,  56};
static const Color C_BORDER   = { 39,  58,  81};
static const Color C_WHITE    = {240, 246, 255};
static const Color C_MUTED    = {137, 155, 179};
static const Color C_ACCENT   = { 63, 224, 194};
static const Color C_PURPLE   = {145, 128, 255};
static const Color C_GREEN    = { 75, 218, 151};
static const Color C_YELLOW   = {235, 190,  92};
static const Color C_RED      = {240, 113, 121};

static int g_video = -1;
static void *g_video_mem = NULL;
static off_t g_direct_offset = 0;
static size_t g_direct_size = 0;
static int g_direct_allocated = 0;
static char *g_buffers[BUFFER_COUNT] = {NULL, NULL};
static int g_active_buffer = 0;
static OrbisKernelEqueue g_flip_queue = 0;

/* 5x7 bitmap font: A-Z, 0-9. All UI copy is rendered uppercase. */
static const uint8_t FONT[36][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
    {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17},
    {31,4,4,4,4,4,31}, {7,2,2,2,18,18,12},
    {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17},
    {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},
    {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},
    {14,17,1,2,4,8,31}, {30,1,1,14,1,1,30},
    {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},
    {14,17,17,14,17,17,14}, {14,17,17,15,1,1,14}
};

static uint32_t rgba(Color c) {
    /* VideoOut A8B8G8R8 expects little-endian RGBA bytes. */
    return 0xff000000u | ((uint32_t)c.b << 16) | ((uint32_t)c.g << 8) | c.r;
}

static void fill_rect(int x, int y, int w, int h, Color c) {
    if (!g_buffers[g_active_buffer] || w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    if (w <= 0 || h <= 0) return;

    uint32_t value = rgba(c);
    uint32_t *pixels = (uint32_t *)g_buffers[g_active_buffer];
    for (int row = 0; row < h; ++row) {
        uint32_t *line = pixels + (y + row) * SCREEN_W + x;
        for (int col = 0; col < w; ++col) line[col] = value;
    }
}

static void clear_screen(Color c) { fill_rect(0, 0, SCREEN_W, SCREEN_H, c); }

static void draw_glyph(char ch, int x, int y, int scale, Color c) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    int index = -1;
    if (ch >= 'A' && ch <= 'Z') index = ch - 'A';
    else if (ch >= '0' && ch <= '9') index = 26 + ch - '0';

    if (index >= 0) {
        for (int row = 0; row < 7; ++row) {
            uint8_t bits = FONT[index][row];
            for (int col = 0; col < 5; ++col) {
                if (bits & (1u << (4 - col)))
                    fill_rect(x + col * scale, y + row * scale, scale, scale, c);
            }
        }
        return;
    }

    /* Minimal punctuation set used by paths, sizes and help text. */
    if (ch == '.') fill_rect(x + 2 * scale, y + 6 * scale, scale, scale, c);
    else if (ch == ':') {
        fill_rect(x + 2 * scale, y + 2 * scale, scale, scale, c);
        fill_rect(x + 2 * scale, y + 6 * scale, scale, scale, c);
    } else if (ch == '-') fill_rect(x + scale, y + 3 * scale, 3 * scale, scale, c);
    else if (ch == '/') {
        for (int i = 0; i < 6; ++i) fill_rect(x + (4 - i / 2) * scale, y + i * scale, scale, scale, c);
    } else if (ch == '_') fill_rect(x, y + 7 * scale, 5 * scale, scale, c);
    else if (ch == '+') {
        fill_rect(x + 2 * scale, y + scale, scale, 5 * scale, c);
        fill_rect(x, y + 3 * scale, 5 * scale, scale, c);
    } else if (ch == '?') {
        fill_rect(x + scale, y, 3 * scale, scale, c);
        fill_rect(x + 3 * scale, y + scale, 2 * scale, scale, c);
        fill_rect(x + 2 * scale, y + 2 * scale, 2 * scale, scale, c);
        fill_rect(x + 2 * scale, y + 4 * scale, scale, scale, c);
        fill_rect(x + 2 * scale, y + 6 * scale, scale, scale, c);
    }
}

static void draw_text(const char *s, int x, int y, int scale, Color c) {
    if (!s) return;
    int origin_x = x;
    for (const char *p = s; *p; ++p) {
        if (*p == '\n') { y += 11 * scale; x = origin_x; continue; }
        draw_glyph(*p, x, y, scale, c);
        x += 7 * scale;
    }
}

static void draw_text_limited(const char *s, int x, int y, int scale,
                              Color c, size_t max_chars) {
    char text[128];
    if (!s || max_chars == 0) return;
    if (max_chars >= sizeof(text)) max_chars = sizeof(text) - 1;
    size_t length = strlen(s);
    if (length <= max_chars) {
        memcpy(text, s, length + 1);
    } else if (max_chars > 3) {
        size_t keep = max_chars - 3;
        memcpy(text, s, keep);
        memcpy(text + keep, "...", 4);
    } else {
        memcpy(text, s, max_chars);
        text[max_chars] = '\0';
    }
    draw_text(text, x, y, scale, c);
}

static void draw_card(int x, int y, int w, int h, Color fill, Color accent) {
    fill_rect(x, y, w, h, fill);
    fill_rect(x, y, w, 3, accent);
    fill_rect(x, y + h - 2, w, 2, C_BORDER);
}

static int init_graphics(void) {
    OrbisVideoOutBufferAttribute attr;
    int rc = 0;

    g_video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    if (g_video < 0) return -1;

    size_t requested = BUFFER_COUNT * FRAME_BYTES;
    g_direct_size = (requested + 0x1fffff) & ~(size_t)0x1fffff;
    rc = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(),
                                       g_direct_size, 0x200000, 3, &g_direct_offset);
    if (rc < 0) return -2;
    g_direct_allocated = 1;

    rc = sceKernelMapDirectMemory(&g_video_mem, g_direct_size, 0x33, 0,
                                  g_direct_offset, 0x200000);
    if (rc < 0) return -3;

    g_buffers[0] = (char *)g_video_mem;
    g_buffers[1] = (char *)g_video_mem + FRAME_BYTES;

    sceVideoOutSetBufferAttribute(&attr, ORBIS_VIDEO_OUT_PIXEL_FORMAT_A8B8G8R8_SRGB,
                                  ORBIS_VIDEO_OUT_TILING_MODE_LINEAR,
                                  ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9,
                                  SCREEN_W, SCREEN_H, SCREEN_W);
    rc = sceVideoOutRegisterBuffers(g_video, 0, (void **)g_buffers,
                                    BUFFER_COUNT, &attr);
    if (rc != 0) return -4;

    rc = sceKernelCreateEqueue(&g_flip_queue, "apex_translayer_flip");
    if (rc < 0) return -5;
    if (sceVideoOutAddFlipEvent(g_flip_queue, g_video, NULL) < 0) return -6;
    if (sceVideoOutSetFlipRate(g_video, 0) < 0) return -7;
    return 0;
}

static void shutdown_graphics(void) {
    if (g_video >= 0) { sceVideoOutClose(g_video); g_video = -1; }
    if (g_flip_queue) { sceKernelDeleteEqueue(g_flip_queue); g_flip_queue = 0; }
    if (g_video_mem) {
        sceKernelMunmap(g_video_mem, g_direct_size);
        g_video_mem = NULL;
    }
    if (g_direct_allocated) {
        sceKernelReleaseDirectMemory(g_direct_offset, g_direct_size);
        g_direct_allocated = 0;
    }
}

static int flip_screen(int64_t frame_id) {
    if (sceVideoOutSubmitFlip(g_video, g_active_buffer, 1, frame_id) < 0) return -1;
    for (;;) {
        OrbisVideoOutFlipStatus status = {0};
        if (sceVideoOutGetFlipStatus(g_video, &status) < 0) return -1;
        if (status.flipArg == frame_id) break;

        OrbisKernelEvent event;
        int count = 0;
        OrbisKernelUseconds timeout = 1000000;
        if (sceKernelWaitEqueue(g_flip_queue, &event, 1, &count, &timeout) != 0) return -1;
    }
    g_active_buffer = (g_active_buffer + 1) % BUFFER_COUNT;
    return 0;
}

static uint16_t read_u16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int has_suffix_ci(const char *value, const char *suffix) {
    size_t a = strlen(value), b = strlen(suffix);
    if (a < b) return 0;
    value += a - b;
    for (size_t i = 0; i < b; ++i)
        if (tolower((unsigned char)value[i]) != tolower((unsigned char)suffix[i])) return 0;
    return 1;
}

static void inspect_zip(PackageInfo *item) {
    FILE *f = fopen(item->path, "rb");
    if (!f) return;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return; }
    long file_size = ftell(f);
    if (file_size < 22) { fclose(f); return; }

    long tail_len = file_size < 65557 ? file_size : 65557;
    uint8_t *tail = (uint8_t *)malloc((size_t)tail_len);
    if (!tail) { fclose(f); return; }
    if (fseek(f, file_size - tail_len, SEEK_SET) != 0 ||
        fread(tail, 1, (size_t)tail_len, f) != (size_t)tail_len) {
        free(tail); fclose(f); return;
    }

    long eocd = -1;
    for (long i = tail_len - 22; i >= 0; --i) {
        if (read_u32(tail + i) == 0x06054b50u) { eocd = i; break; }
    }
    if (eocd < 0) { free(tail); fclose(f); return; }

    uint16_t entries = read_u16(tail + eocd + 10);
    uint32_t central_offset = read_u32(tail + eocd + 16);
    free(tail);

    if (central_offset >= (uint32_t)file_size ||
        fseek(f, (long)central_offset, SEEK_SET) != 0) {
        fclose(f); return;
    }

    item->zip_valid = 1;
    item->zip_entries = entries;
    for (uint32_t n = 0; n < entries; ++n) {
        uint8_t header[46];
        if (fread(header, 1, sizeof(header), f) != sizeof(header)) break;
        if (read_u32(header) != 0x02014b50u) break;

        uint16_t name_len = read_u16(header + 28);
        uint16_t extra_len = read_u16(header + 30);
        uint16_t comment_len = read_u16(header + 32);
        if (name_len == 0 || name_len >= 255) {
            if (fseek(f, (long)name_len + extra_len + comment_len, SEEK_CUR) != 0) break;
            continue;
        }

        char name[256];
        memset(name, 0, sizeof(name));
        if (fread(name, 1, name_len, f) != name_len) break;
        name[name_len] = 0;

        if (strcmp(name, "AndroidManifest.xml") == 0) item->has_manifest = 1;
        if (strcmp(name, "classes.dex") == 0) item->has_dex = 1;
        if (strncmp(name, "lib/arm64-v8a/", 14) == 0 && has_suffix_ci(name, ".so")) item->arm64_libs++;
        if (strncmp(name, "lib/x86_64/", 11) == 0 && has_suffix_ci(name, ".so")) item->x86_64_libs++;
        if (strncmp(name, "lib/armeabi-v7a/", 15) == 0 && has_suffix_ci(name, ".so")) item->armv7_libs++;
        if (has_suffix_ci(name, ".apk")) item->nested_apks++;
        if (fseek(f, (long)extra_len + comment_len, SEEK_CUR) != 0) break;
    }
    fclose(f);
}

static void add_package(AppState *app, const char *directory, const char *name) {
    if (app->package_count >= MAX_PACKAGES) return;
    if (!has_suffix_ci(name, ".apk") && !has_suffix_ci(name, ".xapk")) return;

    PackageInfo *item = &app->packages[app->package_count];
    memset(item, 0, sizeof(*item));
    snprintf(item->name, sizeof(item->name), "%s", name);
    snprintf(item->path, sizeof(item->path), "%s/%s", directory, name);
    item->is_xapk = has_suffix_ci(name, ".xapk") ? 1 : 0;

    {
        FILE *probe = fopen(item->path, "rb");
        long file_size;
        if (!probe) return;
        if (fseek(probe, 0, SEEK_END) != 0) {
            fclose(probe);
            return;
        }
        file_size = ftell(probe);
        fclose(probe);
        if (file_size <= 0) return;
        item->size = (uint64_t)file_size;
    }
    inspect_zip(item);
    {
        ApexPackageInfo package_info;
        if (apex_package_inspect_path(item->path, &package_info) == APEX_PACKAGE_OK) {
            item->zip_valid = package_info.zip_valid;
            item->zip_entries = (uint16_t)(package_info.container_entries > UINT16_MAX ?
                                            UINT16_MAX : package_info.container_entries);
            item->nested_apks = (uint16_t)(package_info.nested_apk_count > UINT16_MAX ?
                                            UINT16_MAX : package_info.nested_apk_count);
            item->arm64_libs = (uint16_t)(package_info.arm64_library_count > UINT16_MAX ?
                                           UINT16_MAX : package_info.arm64_library_count);
            item->x86_64_libs = (uint16_t)(package_info.x86_64_library_count > UINT16_MAX ?
                                            UINT16_MAX : package_info.x86_64_library_count);
            item->armv7_libs = (uint16_t)(package_info.armv7_library_count > UINT16_MAX ?
                                           UINT16_MAX : package_info.armv7_library_count);
            item->inspected_apks = (uint16_t)(package_info.inspected_apk_count > UINT16_MAX ?
                                               UINT16_MAX : package_info.inspected_apk_count);
            item->skipped_apks = (uint16_t)(package_info.skipped_apk_count > UINT16_MAX ?
                                             UINT16_MAX : package_info.skipped_apk_count);
            item->asset_files = (uint16_t)(package_info.asset_file_count > UINT16_MAX ?
                                            UINT16_MAX : package_info.asset_file_count);
            item->packed_asset_files = (uint16_t)(package_info.packed_asset_count > UINT16_MAX ?
                                                   UINT16_MAX : package_info.packed_asset_count);
            item->native_library_bytes = package_info.native_library_bytes;
            item->asset_bytes = package_info.asset_bytes;
            item->has_manifest = package_info.has_manifest;
            item->has_dex = package_info.has_dex;
            item->manifest_parsed = package_info.manifest_parsed;
            if (package_info.manifest_parsed)
                item->manifest = package_info.manifest;
        }
    }
    app->package_count++;
}

static void refresh_selected_runtime(AppState *app) {
    const PackageInfo *item;

    if (app == NULL) return;
    apex_android_runtime_reset(&app->selected_runtime);
    apex_android_boot_reset(&app->boot_session);
    app->boot_attempted = 0u;
    app->runtime_configured = 0;
    app->runtime_status = APEX_ANDROID_ERR_METADATA;

    if (app->selected_package < 0 ||
        app->selected_package >= app->package_count)
        return;

    item = &app->packages[app->selected_package];
    if (!item->manifest_parsed) return;

    app->runtime_status = apex_android_runtime_init_from_manifest_info(
        &app->selected_runtime, &item->manifest);
    app->runtime_configured =
        (app->runtime_status == APEX_ANDROID_OK) ? 1 : 0;
}

static void scan_directory(AppState *app, const char *path, unsigned depth) {
    DIR *dir;
    struct dirent *entry;
    if (!app || !path || depth > 3u || app->package_count >= MAX_PACKAGES)
        return;
    dir = opendir(path);
    if (!dir) return;
    while ((entry = readdir(dir)) != NULL) {
        char child[MAX_PATH_LEN];
        int written;
        if (entry->d_name[0] == '.') continue;
        written = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(child)) continue;

        /* Check APK/XAPK names directly; do not depend on dirent type or lstat. */
        if (has_suffix_ci(entry->d_name, ".apk") ||
            has_suffix_ci(entry->d_name, ".xapk")) {
            add_package(app, path, entry->d_name);
        } else if (depth < 3u) {
            DIR *child_dir = opendir(child);
            if (child_dir) {
                closedir(child_dir);
                scan_directory(app, child, depth + 1u);
            }
        }
        if (app->package_count >= MAX_PACKAGES) break;
    }
    closedir(dir);
}

static void scan_packages(AppState *app) {
    mkdir("/data/TransLayer", 0777);
    mkdir("/data/TransLayer/APKs", 0777);
    mkdir("/data/TransLayer/imports", 0777);
    app->package_count = 0;
    app->selected_package = 0;
    app->scroll = 0;
    /* APKs is the canonical user-facing folder; imports remains backward-compatible. */
    scan_directory(app, "/data/TransLayer/APKs", 0u);
    scan_directory(app, "/data/TransLayer/imports", 0u);
    scan_directory(app, "/mnt/usb0", 0u);
    scan_directory(app, "/mnt/usb1", 0u);
    refresh_selected_runtime(app);
    app->scan_complete = 1;
    app->last_scan_ok = 1;
    snprintf(app->scan_message, sizeof(app->scan_message),
             "%d APK / XAPK FILES INDEXED", app->package_count);
}

static uint64_t format_size_mb(uint64_t bytes) { return bytes / (1024u * 1024u); }

static void draw_header(int controller_connected) {
    fill_rect(0, 0, SCREEN_W, 112, C_HEADER);
    fill_rect(0, 110, SCREEN_W, 2, C_BORDER);
    fill_rect(38, 28, 54, 54, C_ACCENT);
    fill_rect(48, 38, 34, 34, C_HEADER);
    fill_rect(55, 45, 20, 20, C_ACCENT);
    draw_text("APEX", 112, 25, 4, C_WHITE);
    draw_text("TRANSLAYER", 112, 65, 2, C_ACCENT);
    draw_text("ANDROID COMPATIBILITY WORKBENCH", 440, 42, 2, C_MUTED);

    Color status = controller_connected ? C_GREEN : C_YELLOW;
    fill_rect(1450, 42, 12, 12, status);
    draw_text(controller_connected ? "DS4 CONNECTED" : "WAITING FOR DS4",
              1480, 38, 2, status);
}

static void draw_sidebar(const AppState *app) {
    static const char *labels[PAGE_COUNT] = {"OVERVIEW", "LIBRARY", "ANALYZER", "SETTINGS", "CPU LAB", "GPU LAB", "LINUX BOOT"};
    fill_rect(36, 142, 286, 884, C_PANEL);
    fill_rect(36, 142, 3, 884, C_ACCENT);
    draw_text("WORKSPACE", 64, 174, 2, C_MUTED);

    for (int i = 0; i < PAGE_COUNT; ++i) {
        int y = 220 + i * 92;
        if (app->page == i) {
            fill_rect(54, y - 14, 248, 66, C_PANEL2);
            fill_rect(54, y - 14, 4, 66, C_ACCENT);
        }
        draw_text(labels[i], 82, y + 4, 2, app->page == i ? C_WHITE : C_MUTED);
        if (app->page == i) fill_rect(270, y + 3, 8, 8, C_ACCENT);
    }

    fill_rect(58, 880, 242, 1, C_BORDER);
    draw_text("TARGET", 64, 906, 2, C_MUTED);
    draw_text("PLAYSTATION 4", 64, 932, 2, C_WHITE);
    draw_text("ORBIS / X86-64", 64, 966, 2, C_ACCENT);
}

static void draw_footer(void) {
    fill_rect(36, 1040, 1848, 2, C_BORDER);
    draw_text("D-PAD LEFT / RIGHT  PAGE", 52, 1054, 2, C_MUTED);
    draw_text("X  SELECT", 420, 1054, 2, C_ACCENT);
    draw_text("O  BACK", 610, 1054, 2, C_MUTED);
    draw_text("TRIANGLE  RESCAN", 780, 1054, 2, C_MUTED);
    draw_text("L1 / R1  SWITCH PAGE", 1080, 1054, 2, C_MUTED);
}

static void draw_overview(const AppState *app, int controller_connected) {
    draw_text("OVERVIEW", 376, 154, 3, C_WHITE);
    draw_text("A CLEAN START FOR ANDROID GAME COMPATIBILITY ON PS4", 378, 200, 2, C_MUTED);

    draw_card(376, 248, 1480, 212, C_PANEL, C_ACCENT);
    draw_text("TRANSLATION LAYERS, NOT A SIMPLE APK CONVERTER", 414, 282, 2, C_ACCENT);
    draw_text("Android apps target ARM64 + Android APIs. PS4 runs x86-64 + Orbis.", 414, 334, 2, C_WHITE);
    draw_text("TransLayer will bridge those differences in separate, testable modules.", 414, 374, 2, C_MUTED);
    draw_text("MILESTONE 02  AARCH64 IR TRANSLATOR CORE", 414, 420, 2, C_GREEN);

    draw_card(376, 490, 460, 162, C_PANEL, C_PURPLE);
    draw_text("PACKAGES FOUND", 408, 520, 2, C_MUTED);
    char count_text[24];
    snprintf(count_text, sizeof(count_text), "%d", app->package_count);
    draw_text(count_text, 408, 552, 4, C_WHITE);
    draw_text("APK / XAPK", 520, 574, 2, C_MUTED);

    draw_card(860, 490, 460, 162, C_PANEL, C_ACCENT);
    draw_text("CONTROLLER", 892, 520, 2, C_MUTED);
    draw_text(controller_connected ? "CONNECTED" : "NOT READY", 892, 560, 3,
              controller_connected ? C_GREEN : C_YELLOW);
    draw_text("DUALSHOCK 4 INPUT", 892, 612, 2, C_MUTED);

    draw_card(1344, 490, 512, 162, C_PANEL, C_YELLOW);
    draw_text("GUEST ARCHITECTURE", 1376, 520, 2, C_MUTED);
    draw_text("ARM64", 1376, 558, 3, C_WHITE);
    draw_text("HOST: X86-64", 1376, 612, 2, C_ACCENT);

    draw_text("COMPATIBILITY PIPELINE", 376, 700, 2, C_WHITE);
    const char *steps[4] = {"APK INDEXER", "A64 IR CORE", "ANDROID API", "GRAPHICS BRIDGE"};
    const char *states[4] = {"READY", "READY", "PLANNED", "PLANNED"};
    for (int i = 0; i < 4; ++i) {
        int x = 376 + i * 374;
        draw_card(x, 744, 350, 122, C_PANEL, i < 2 ? C_GREEN : C_BORDER);
        draw_text(steps[i], x + 24, 774, 2, C_WHITE);
        draw_text(states[i], x + 24, 820, 2, i < 2 ? C_GREEN : C_YELLOW);
        if (i < 3) fill_rect(x + 354, 798, 18, 3, C_BORDER);
    }

    draw_text("A64 IR CORE IS READY. ANDROID APP EXECUTION IS NOT READY YET.",
              378, 922, 2, C_YELLOW);
    draw_text("PRESS X ON LIBRARY TO BROWSE. TRIANGLE RESCANS USB AND IMPORT FOLDERS.",
              378, 958, 2, C_MUTED);
}

static void draw_library(const AppState *app) {
    draw_text("GAME LIBRARY", 376, 154, 3, C_WHITE);
    draw_text("APK / XAPK FILES FROM IMPORT STORAGE AND USB", 378, 200, 2, C_MUTED);

    draw_card(376, 236, 1480, 68, C_PANEL2, C_ACCENT);
    draw_text(app->scan_message, 402, 266, 2, C_ACCENT);
    draw_text("TRIANGLE TO RESCAN", 1530, 266, 2, C_MUTED);

    draw_card(376, 330, 900, 650, C_PANEL, C_BORDER);
    draw_text("DISCOVERED PACKAGES", 408, 360, 2, C_WHITE);

    if (app->package_count == 0) {
        draw_text("NO APK OR XAPK FILES FOUND", 430, 470, 2, C_YELLOW);
        draw_text("COPY FILES TO /DATA/TRANSLAYER/IMPORTS", 430, 526, 2, C_MUTED);
        draw_text("OR PLACE THEM IN THE ROOT OF A USB DRIVE.", 430, 560, 2, C_MUTED);
    } else {
        for (int visible = 0; visible < MAX_VISIBLE; ++visible) {
            int index = app->scroll + visible;
            if (index >= app->package_count) break;
            const PackageInfo *item = &app->packages[index];
            int y = 410 + visible * 66;
            if (index == app->selected_package) {
                fill_rect(398, y - 14, 852, 56, C_PANEL2);
                fill_rect(398, y - 14, 3, 56, C_ACCENT);
            }
            draw_text(item->is_xapk ? "XAPK" : "APK", 418, y, 2,
                      item->is_xapk ? C_PURPLE : C_ACCENT);
            draw_text_limited(item->name, 510, y, 1,
                              index == app->selected_package ? C_WHITE : C_MUTED, 100);
            char size_text[32];
            snprintf(size_text, sizeof(size_text), "%llu MB",
                     (unsigned long long)format_size_mb(item->size));
            draw_text(size_text, 1120, y, 2, C_MUTED);
        }
    }

    draw_card(1310, 330, 546, 650, C_PANEL, C_PURPLE);
    draw_text("SELECTED FILE", 1342, 360, 2, C_WHITE);
    if (app->package_count > 0 && app->selected_package < app->package_count) {
        const PackageInfo *item = &app->packages[app->selected_package];
        draw_text_limited(item->name, 1342, 422, 2, C_ACCENT, 35);
        draw_text(item->zip_valid ? "ZIP STRUCTURE: VALID" : "ZIP STRUCTURE: UNKNOWN",
                  1342, 478, 2, item->zip_valid ? C_GREEN : C_YELLOW);
        draw_text("PRESS X FOR ANALYSIS", 1342, 554, 2, C_WHITE);
        draw_text("APP ID", 1342, 594, 2, C_MUTED);
        draw_text_limited(item->manifest_parsed ? item->manifest.package_name :
                          "NOT DECODED", 1460, 594, 1,
                          item->manifest_parsed ? C_WHITE : C_YELLOW, 36);
        draw_text("MANIFEST", 1342, 634, 2, C_MUTED);
        draw_text(item->has_manifest ? "FOUND" : "NOT FOUND",
                  1580, 634, 2, item->has_manifest ? C_GREEN : C_YELLOW);
        draw_text("ARM64 LIBS", 1342, 684, 2, C_MUTED);
        char value[24]; snprintf(value, sizeof(value), "%u", (unsigned)item->arm64_libs);
        draw_text(value, 1580, 684, 2, C_WHITE);
        draw_text("X86_64 LIBS", 1342, 734, 2, C_MUTED);
        snprintf(value, sizeof(value), "%u", (unsigned)item->x86_64_libs);
        draw_text(value, 1580, 734, 2, C_WHITE);
        draw_text("DEX BYTECODE", 1342, 784, 2, C_MUTED);
        draw_text(item->has_dex ? "FOUND" : "NOT FOUND", 1580, 784, 2,
                  item->has_dex ? C_GREEN : C_YELLOW);
        draw_text("APK SPLITS SCANNED", 1342, 834, 2, C_MUTED);
        snprintf(value, sizeof(value), "%u/%u",
                 (unsigned)item->inspected_apks,
                 (unsigned)(item->is_xapk ? item->nested_apks : 1));
        draw_text(value, 1580, 834, 2,
                  item->skipped_apks == 0 ? C_GREEN : C_YELLOW);
        draw_text("ASSET FILES", 1342, 884, 2, C_MUTED);
        snprintf(value, sizeof(value), "%u", (unsigned)item->asset_files);
        draw_text(value, 1580, 884, 2, C_WHITE);
        draw_text("RUNTIME SESSION", 1342, 932, 1, C_MUTED);
        draw_text(app->runtime_configured ? "CONFIGURED" : "NOT READY",
                  1580, 932, 1,
                  app->runtime_configured ? C_GREEN : C_YELLOW);
    } else {
        draw_text("NO FILE SELECTED", 1342, 440, 2, C_MUTED);
        draw_text("USE TRIANGLE TO RESCAN", 1342, 492, 2, C_MUTED);
    }
}

static void draw_analyzer(const AppState *app) {
    draw_text("PACKAGE ANALYZER", 376, 154, 3, C_WHITE);
    draw_text("NESTED APK SPLITS, ASSETS AND NATIVE ABI INVENTORY", 378, 200, 2, C_MUTED);

    if (app->package_count == 0 || app->selected_package >= app->package_count) {
        draw_card(376, 250, 1480, 330, C_PANEL, C_YELLOW);
        draw_text("NO PACKAGE SELECTED", 420, 300, 3, C_YELLOW);
        draw_text("OPEN LIBRARY AND SELECT AN APK OR XAPK FILE FIRST.", 420, 382, 2, C_WHITE);
        return;
    }

    const PackageInfo *item = &app->packages[app->selected_package];
    draw_card(376, 248, 1480, 140, C_PANEL, C_ACCENT);
    draw_text_limited(item->name, 414, 282, 2, C_WHITE, 100);
    draw_text(item->is_xapk ? "ANDROID XAPK CONTAINER" : "ANDROID APK ARCHIVE",
              414, 332, 2, C_ACCENT);
    draw_text(item->zip_valid ? "ZIP VALID" : "ZIP NOT VERIFIED", 1500, 310, 2,
              item->zip_valid ? C_GREEN : C_RED);

    draw_card(376, 420, 700, 390, C_PANEL, C_PURPLE);
    draw_text("ARCHIVE STRUCTURE", 410, 454, 2, C_WHITE);
    char value[48];
    snprintf(value, sizeof(value), "%u", (unsigned)item->zip_entries);
    draw_text("CENTRAL DIRECTORY ENTRIES", 410, 518, 2, C_MUTED);
    draw_text(value, 410, 550, 3, C_ACCENT);
    snprintf(value, sizeof(value), "%llu MB", (unsigned long long)format_size_mb(item->size));
    draw_text("FILE SIZE", 410, 620, 2, C_MUTED);
    draw_text(value, 410, 652, 3, C_WHITE);
    snprintf(value, sizeof(value), "%u", (unsigned)item->nested_apks);
    draw_text("NESTED APK FILES", 410, 724, 2, C_MUTED);
    draw_text(value, 710, 724, 2, C_WHITE);

    draw_card(1100, 420, 756, 390, C_PANEL, C_ACCENT);
    draw_text("NATIVE ABI INVENTORY", 1134, 454, 2, C_WHITE);
    snprintf(value, sizeof(value), "%u", item->arm64_libs);
    draw_text("ARM64-V8A SHARED LIBRARIES", 1134, 528, 2, C_MUTED);
    draw_text(value, 1680, 528, 2, C_WHITE);
    snprintf(value, sizeof(value), "%u", (unsigned)item->armv7_libs);
    draw_text("ARMEABI-V7A SHARED LIBRARIES", 1134, 592, 2, C_MUTED);
    draw_text(value, 1680, 592, 2, C_WHITE);
    snprintf(value, sizeof(value), "%u", item->x86_64_libs);
    draw_text("X86_64 SHARED LIBRARIES", 1134, 656, 2, C_MUTED);
    draw_text(value, 1680, 656, 2, C_WHITE);

    draw_card(376, 842, 1480, 138, C_PANEL, C_YELLOW);
    draw_text("APK BOOT PREFLIGHT", 410, 878, 2, C_WHITE);
    draw_text("SQUARE: CHECK / PREPARE", 920, 878, 2, C_ACCENT);
    draw_text("MANIFEST", 410, 926, 1, C_MUTED);
    draw_text(item->manifest_parsed ? "VALID" : "NOT READY", 570, 926, 1,
              item->manifest_parsed ? C_GREEN : C_YELLOW);
    draw_text("DEX", 760, 926, 1, C_MUTED);
    if (app->boot_attempted &&
        !app->boot_session.package.is_xapk &&
        app->boot_session.dex.status == APEX_ANDROID_DEX_OK) {
        snprintf(value, sizeof(value), "%u/%u",
                 (unsigned)app->boot_session.dex.validated_file_count,
                 (unsigned)app->boot_session.dex.dex_file_count);
        draw_text(value, 840, 926, 1, C_GREEN);
    } else {
        draw_text(item->has_dex ? "PRESENT" : "MISSING", 840, 926, 1,
                  item->has_dex ? C_GREEN : C_YELLOW);
    }
    draw_text("ARM64 SO", 1030, 926, 1, C_MUTED);
    snprintf(value, sizeof(value), "%u", (unsigned)item->arm64_libs);
    draw_text(value, 1180, 926, 1, C_WHITE);
    draw_text("BOOT STATE", 1320, 926, 1, C_MUTED);
    draw_text(app->boot_attempted ?
              apex_android_boot_state_string(app->boot_session.state) :
              "NOT RUN", 1510, 926, 1,
              app->boot_attempted ? C_YELLOW : C_MUTED);
    if (app->boot_attempted) {
        draw_text_limited(apex_android_boot_status_string(app->boot_session.status),
                          410, 960, 1,
                          app->boot_session.status < 0 ? C_RED : C_YELLOW, 150);
    } else {
        draw_text("BOOT WILL STOP SAFELY WHEN AN EXECUTION COMPONENT IS MISSING.",
                  410, 960, 1, C_MUTED);
    }
}

static void draw_settings(int controller_connected) {
    draw_text("SETTINGS", 376, 154, 3, C_WHITE);
    draw_text("INPUT, STORAGE AND COMPATIBILITY STATUS", 378, 200, 2, C_MUTED);

    draw_card(376, 248, 720, 600, C_PANEL, C_ACCENT);
    draw_text("CONTROLLER MAP", 414, 286, 2, C_WHITE);
    draw_text("D-PAD LEFT / RIGHT   CHANGE PAGE", 414, 356, 2, C_MUTED);
    draw_text("D-PAD UP / DOWN      SELECT FILE", 414, 406, 2, C_MUTED);
    draw_text("CROSS                OPEN / CONFIRM", 414, 456, 2, C_MUTED);
    draw_text("CIRCLE               BACK TO OVERVIEW", 414, 506, 2, C_MUTED);
    draw_text("TRIANGLE             RESCAN STORAGE", 414, 556, 2, C_MUTED);
    draw_text("SQUARE               APK BOOT PREFLIGHT", 414, 606, 2, C_MUTED);
    draw_text("L1 / R1              SWITCH PAGE", 414, 654, 2, C_MUTED);
    draw_text(controller_connected ? "DUALSHOCK 4: CONNECTED" : "DUALSHOCK 4: WAITING",
              414, 716, 2, controller_connected ? C_GREEN : C_YELLOW);

    draw_card(1120, 248, 736, 600, C_PANEL, C_PURPLE);
    draw_text("STORAGE LOCATIONS", 1158, 286, 2, C_WHITE);
    draw_text("/DATA/TRANSLAYER/IMPORTS", 1158, 366, 2, C_ACCENT);
    draw_text("/MNT/USB0", 1158, 424, 2, C_ACCENT);
    draw_text("/MNT/USB1", 1158, 482, 2, C_ACCENT);
    draw_text("COPY APK / XAPK FILES TO ONE OF THESE", 1158, 566, 2, C_MUTED);
    draw_text("FOLDERS, THEN PRESS TRIANGLE TO RESCAN.", 1158, 602, 2, C_MUTED);
    draw_text("AARCH64 IR CORE: AVAILABLE", 1158, 710, 2, C_GREEN);
    draw_text("GNM GPU SUBMIT TEST: AVAILABLE", 1158, 756, 2, C_GREEN);
}


static void run_jit_self_test(AppState *app) {
    A64Block block;
    A64CpuState cpu;
    A64JitAllocator allocator;
    A64JitCode code;
    A64JitStatus compile_status;
    int execute_status;

    if (!app || app->jit_test_done) return;
    app->jit_test_done = 1;
    app->jit_test_ok = 0;
    app->jit_test_result = A64_JIT_ERR_ARGUMENT;

    memset(&block, 0, sizeof(block));
    memset(&cpu, 0, sizeof(cpu));
    memset(&code, 0, sizeof(code));

    block.count = 2;
    block.ops[0].opcode = A64_OP_MOVZ;
    block.ops[0].rd = 0;
    block.ops[0].width = 64;
    block.ops[0].immediate = 34;
    block.ops[0].pc = 0x1000;

    block.ops[1].opcode = A64_OP_ADD_IMM;
    block.ops[1].rd = 1;
    block.ops[1].rn = 0;
    block.ops[1].width = 64;
    block.ops[1].immediate = 8;
    block.ops[1].pc = 0x1004;

    a64_jit_native_allocator(&allocator);
    compile_status = a64_jit_compile(&block, &allocator, &code);
    app->jit_test_result = (int)compile_status;
    if (compile_status != A64_JIT_OK) return;

    execute_status = a64_jit_execute(&code, &cpu, NULL);
    app->jit_test_result = execute_status;
    app->jit_test_ok = (execute_status == A64_OK &&
                        cpu.x[0] == 34 && cpu.x[1] == 42 &&
                        cpu.pc == 0x1008);
    a64_jit_destroy(&code);
}

static void draw_cpu_lab(const AppState *app) {
    draw_text("CPU LAB", 376, 154, 3, C_WHITE);
    draw_text("AARCH64 TO INTERMEDIATE REPRESENTATION ENGINE", 378, 200, 2, C_MUTED);

    draw_card(376, 248, 1480, 174, C_PANEL, C_GREEN);
    draw_text("DECODER + IR + NATIVE JIT: BUILT INTO THIS VERSION", 414, 286, 2, C_GREEN);
    draw_text("SUPPORTED IR OPERATIONS", 414, 338, 2, C_MUTED);
    draw_text("13", 704, 324, 4, C_WHITE);
    draw_text("BOUNDED BLOCK SIZE", 1000, 338, 2, C_MUTED);
    draw_text("64", 1310, 324, 4, C_WHITE);

    draw_card(376, 454, 700, 390, C_PANEL, C_ACCENT);
    draw_text("AARCH64 INSTRUCTIONS JIT-COMPILED", 410, 488, 2, C_WHITE);
    draw_text("NOP  MOVZ  MOVK", 410, 550, 2, C_ACCENT);
    draw_text("ADD / SUB IMMEDIATE", 410, 598, 2, C_ACCENT);
    draw_text("AND / ORR / EOR  LSL / LSR", 410, 646, 2, C_ACCENT);
    draw_text("LDR / STR  BOUNDS CHECKED", 410, 694, 2, C_ACCENT);
    draw_text("B  BL  RET", 410, 742, 2, C_ACCENT);
    draw_text("UNKNOWN IR OPS ARE REJECTED", 410, 798, 1, C_MUTED);

    draw_card(1100, 454, 756, 390, C_PANEL, C_YELLOW);
    draw_text("NATIVE X86-64 JIT: IMPLEMENTED", 1134, 488, 2, C_GREEN);
    draw_text("RW CODE BUFFER THEN RX SEAL (W^X)", 1134, 550, 1, C_WHITE);
    draw_text("ELF64 ARM64 INSPECT + PT_LOAD STAGER: BUILT", 1134, 598, 1, C_GREEN);
    draw_text("MULTI-MODULE ELF / RELOCATION: PARTIAL", 1134, 642, 1, C_YELLOW);
    draw_text("GUEST BIONIC / JNI ABI: STILL INCOMPLETE", 1134, 686, 1, C_YELLOW);
    draw_text("ANDROID VULKAN / OPENGL ES: NOT CONNECTED", 1134, 730, 1, C_YELLOW);
    
    if (!app->jit_test_done) {
        draw_text("PRESS X TO RUN NATIVE JIT SELF-TEST", 1134, 786, 1, C_ACCENT);
    } else if (app->jit_test_ok) {
        draw_text("NATIVE JIT SELF-TEST: PASSED", 1134, 786, 2, C_GREEN);
    } else {
        char status_text[48];
        snprintf(status_text, sizeof(status_text), "JIT TEST FAILED: %d", app->jit_test_result);
        draw_text(status_text, 1134, 786, 2, C_RED);
    }

    draw_card(376, 874, 1480, 108, C_PANEL, C_PURPLE);
    draw_text("ELF CORE ONLY STAGES SEGMENTS; IT DOES NOT RESOLVE BIONIC IMPORTS OR START AN ANDROID APP.",
              410, 912, 1, C_WHITE);
    draw_text("PRESS X IN CPU LAB TO TEST EXECUTABLE MEMORY ON THIS CONSOLE.",
              410, 950, 1, C_MUTED);
}


static void run_gnm_gpu_smoke(AppState *app) {
    ApexGnmStatus status;

    if (!app || app->gpu_test_done) return;
    app->gpu_test_done = 1;
    app->gpu_test_ok = 0;
    app->gpu_test_result = APEX_GNM_ERR_ARGUMENT;
    app->gpu_command_bytes = 0;

    status = apex_gnm_renderer_init(
        SCREEN_W, SCREEN_H, g_buffers[0], g_buffers[1]
    );
    app->gpu_test_result = (int)status;
    app->gpu_test_ok = (status == APEX_GNM_OK);
}

static void draw_gpu_lab(const AppState *app) {
    draw_text("GPU LAB", 376, 154, 3, C_WHITE);
    draw_text("REAL PS4 GNM RENDER TARGET + SHADERS + VIDEOOUT", 378, 200, 2, C_MUTED);

    draw_card(376, 248, 1480, 174, C_PANEL, C_GREEN);
    draw_text("OPEN GNM ORBIS BACKEND: PINNED AND LINKED", 414, 286, 2, C_GREEN);
    draw_text("PS4 GFX7 VERTEX + PIXEL SHADERS ARE LOADED", 414, 338, 2, C_WHITE);
    draw_text("ANDROID VULKAN / OPENGL ES TRANSLATION IS STILL PENDING", 414, 374, 1, C_YELLOW);

    draw_card(376, 454, 700, 390, C_PANEL, C_ACCENT);
    draw_text("GPU COMMAND TEST SEQUENCE", 410, 488, 2, C_WHITE);
    draw_text("1  CREATE TWO LINEAR GNM RENDER TARGETS", 410, 550, 1, C_ACCENT);
    draw_text("2  LOAD VERTEX + PIXEL SHADER BINARIES", 410, 598, 1, C_ACCENT);
    draw_text("3  ISSUE A THREE-VERTEX TRIANGLE DRAW", 410, 646, 1, C_ACCENT);
    draw_text("4  WAIT FOR GPU EOP BEFORE VIDEOOUT FLIP", 410, 694, 1, C_ACCENT);
    draw_text("DRAW TARGET: THE LIVE APEX FRAMEBUFFER", 410, 768, 1, C_MUTED);

    draw_card(1100, 454, 756, 390, C_PANEL, C_PURPLE);
    draw_text("HARDWARE RESULT", 1134, 488, 2, C_WHITE);
    if (!app->gpu_test_done) {
        draw_text("NOT RUN", 1134, 550, 3, C_YELLOW);
        draw_text("PRESS X TO START REAL GPU TRIANGLE", 1134, 640, 1, C_ACCENT);
    } else if (app->gpu_test_ok) {
        draw_text("GNM RENDERER READY", 1134, 550, 2, C_GREEN);
        char bytes_text[48];
        snprintf(bytes_text, sizeof(bytes_text), "LAST DRAW CMD: %u BYTES", app->gpu_command_bytes);
        draw_text(bytes_text, 1134, 606, 1, C_WHITE);
        draw_text("TRIANGLE IS DRAWN BELOW", 1134, 636, 1, C_ACCENT);
    } else {
        char status_text[48];
        snprintf(status_text, sizeof(status_text), "GPU TEST ERROR: %d", app->gpu_test_result);
        draw_text(status_text, 1134, 550, 2, C_RED);
        draw_text(apex_gnm_status_string((ApexGnmStatus)app->gpu_test_result),
                  1134, 606, 1, C_MUTED);
    }

    draw_card(376, 874, 1480, 108, C_PANEL, C_YELLOW);
    draw_text("REAL GNM TRIANGLE OUTPUT IS COMPOSITED OVER THE LIVE SOFTWARE UI.",
              410, 912, 1, C_WHITE);
    draw_text("ANDROID GUEST GRAPHICS API TRANSLATION IS A SEPARATE NEXT MILESTONE.",
              410, 950, 1, C_MUTED);
}


static void render(const AppState *app, int controller_connected);

typedef struct {
    const char *source;
    const char *destination;
} ApexLinuxAsset;

typedef struct {
    uint8_t sin_len;
    uint8_t sin_family;
    uint16_t sin_port;
    uint32_t sin_addr;
    uint8_t sin_zero[8];
} ApexSockaddrIn;

static const ApexLinuxAsset APEX_LINUX_ASSETS[] = {
    {"app0:/assets/linux/bzImage", "/data/linux/boot/bzImage"},
    {"app0:/assets/linux/initramfs.cpio.gz", "/data/linux/boot/initramfs.cpio.gz"},
    {"app0:/assets/linux/bootargs.txt", "/data/linux/boot/bootargs.txt"},
    {"app0:/assets/linux/linux-2048mb.bin", "/data/payloads/linux-2048mb.bin"},
    {"app0:/assets/linux/apex-ps4-rootfs.tar.xz", "/user/home/apex-ps4-rootfs.tar.xz"},
    {"app0:/assets/linux/ps4-mesa.tar.xz", "/user/home/ps4-mesa.tar.xz"},
    {"app0:/assets/linux/BUILD-INFO.txt", "/user/home/APEX-Linux-BUILD-INFO.txt"},
    {"app0:/assets/linux/SHA256SUMS", "/user/home/APEX-Linux-SHA256SUMS"},
    {"app0:/assets/linux/THIRD_PARTY_NOTICES.txt", "/user/home/APEX-Linux-THIRD_PARTY-NOTICES.txt"}
};

static int apex_file_size(const char *path, uint64_t *size_out) {
    FILE *file;
    long size;
    if (!path || !size_out) return -1;
    file = fopen(path, "rb");
    if (!file) return -1;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return -1;
    }
    size = ftell(file);
    fclose(file);
    if (size < 0) return -1;
    *size_out = (uint64_t)size;
    return 0;
}

static int apex_copy_linux_asset(const ApexLinuxAsset *asset, AppState *app,
                                 int controller_connected, int64_t *frame_id) {
    FILE *source = NULL, *destination = NULL;
    char temporary[MAX_PATH_LEN];
    uint8_t buffer[256 * 1024];
    size_t count;
    int result = -1;
    int64_t last_redraw = 0;

    if (!asset || !app || !frame_id) return -1;
    if (snprintf(temporary, sizeof(temporary), "%s.apex-tmp", asset->destination) >=
        (int)sizeof(temporary)) return -1;

    source = fopen(asset->source, "rb");
    if (!source) {
        snprintf(app->linux_status, sizeof(app->linux_status),
                 "MISSING PACKAGE FILE: %s", asset->source);
        return -1;
    }
    destination = fopen(temporary, "wb");
    if (!destination) {
        snprintf(app->linux_status, sizeof(app->linux_status),
                 "CANNOT WRITE: %s", asset->destination);
        fclose(source);
        return -1;
    }

    while ((count = fread(buffer, 1, sizeof(buffer), source)) > 0) {
        size_t written = fwrite(buffer, 1, count, destination);
        if (written != count) goto cleanup;
        app->linux_copy_done += (uint64_t)written;
        if ((int64_t)(app->linux_copy_done / (16u * 1024u * 1024u)) > last_redraw) {
            last_redraw = (int64_t)(app->linux_copy_done / (16u * 1024u * 1024u));
            render(app, controller_connected);
            (void)flip_screen((*frame_id)++);
        }
    }
    if (ferror(source)) goto cleanup;
    if (fflush(destination) != 0) goto cleanup;
    if (fclose(destination) != 0) {
        destination = NULL;
        goto cleanup;
    }
    destination = NULL;
    if (fclose(source) != 0) {
        source = NULL;
        goto cleanup;
    }
    source = NULL;
    if (rename(temporary, asset->destination) != 0) goto cleanup;
    result = 0;

cleanup:
    if (source) fclose(source);
    if (destination) fclose(destination);
    if (result != 0) remove(temporary);
    return result;
}

static int apex_stage_linux_kit(AppState *app, int controller_connected,
                                 int64_t *frame_id) {
    size_t i;
    uint64_t size = 0;
    const size_t count = sizeof(APEX_LINUX_ASSETS) / sizeof(APEX_LINUX_ASSETS[0]);

    if (!app || !frame_id) return -1;
    app->linux_kit_ready = 0;
    app->linux_copy_failed = 0;
    app->linux_copy_done = 0;
    app->linux_copy_total = 0;
    app->linux_launch_attempted = 0;
    app->linux_launch_result = 0;
    snprintf(app->linux_status, sizeof(app->linux_status), "CHECKING PACKAGE CONTENTS");

    (void)mkdir("/data/linux", 0777);
    (void)mkdir("/data/linux/boot", 0777);
    (void)mkdir("/data/payloads", 0777);
    (void)mkdir("/user/home", 0777);

    for (i = 0; i < count; ++i) {
        if (apex_file_size(APEX_LINUX_ASSETS[i].source, &size) != 0) {
            snprintf(app->linux_status, sizeof(app->linux_status),
                     "PACKAGE ASSET NOT FOUND");
            app->linux_copy_failed = 1;
            return -1;
        }
        app->linux_copy_total += size;
    }

    render(app, controller_connected);
    (void)flip_screen((*frame_id)++);

    for (i = 0; i < count; ++i) {
        snprintf(app->linux_status, sizeof(app->linux_status),
                 "COPYING LINUX ASSETS %u/%u",
                 (unsigned)(i + 1), (unsigned)count);
        if (apex_copy_linux_asset(&APEX_LINUX_ASSETS[i], app,
                                  controller_connected, frame_id) != 0) {
            app->linux_copy_failed = 1;
            snprintf(app->linux_status, sizeof(app->linux_status),
                     "COPY FAILED - CHECK FREE STORAGE");
            render(app, controller_connected);
            (void)flip_screen((*frame_id)++);
            return -1;
        }
    }

    app->linux_kit_ready = 1;
    snprintf(app->linux_status, sizeof(app->linux_status),
             "LINUX KIT COPIED - READY TO START");
    render(app, controller_connected);
    (void)flip_screen((*frame_id)++);
    return 0;
}

static int apex_send_linux_payload_port(uint16_t port) {
    FILE *payload = NULL;
    OrbisNetId pool = -1;
    OrbisNetId socket_id = -1;
    ApexSockaddrIn address;
    uint8_t buffer[64 * 1024];
    size_t count;
    int result = -1;

    (void)sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET);
    if (sceNetInit() < 0) return -1;
    pool = sceNetPoolCreate("apex-linux", 64 * 1024, 0);
    if (pool < 0) {
        sceNetTerm();
        return -1;
    }
    socket_id = sceNetSocket("apex-linux", ORBIS_NET_AF_INET,
                             ORBIS_NET_SOCK_STREAM, 0);
    if (socket_id < 0) goto cleanup;

    memset(&address, 0, sizeof(address));
    address.sin_len = sizeof(address);
    address.sin_family = ORBIS_NET_AF_INET;
    address.sin_port = sceNetHtons(port);
    address.sin_addr = sceNetHtonl(0x7f000001u);

    if (sceNetConnect(socket_id, (const OrbisNetSockaddr *)&address,
                      sizeof(address)) < 0) goto cleanup;

    payload = fopen("/data/payloads/linux-2048mb.bin", "rb");
    if (!payload) goto cleanup;
    while ((count = fread(buffer, 1, sizeof(buffer), payload)) > 0) {
        size_t offset = 0;
        while (offset < count) {
            int sent = sceNetSend(socket_id, buffer + offset,
                                  count - offset, 0);
            if (sent <= 0) goto cleanup;
            offset += (size_t)sent;
        }
    }
    if (ferror(payload)) goto cleanup;
    result = 0;

cleanup:
    if (payload) fclose(payload);
    if (socket_id >= 0) {
        (void)sceNetShutdown(socket_id, 1);
        (void)sceNetSocketClose(socket_id);
    }
    if (pool >= 0) (void)sceNetPoolDestroy(pool);
    (void)sceNetTerm();
    return result;
}

static int apex_start_linux_payload(void) {
    if (apex_send_linux_payload_port(9090) == 0) return 0;
    return apex_send_linux_payload_port(9020);
}

static void draw_linux_setup(const AppState *app) {
    uint64_t percent = 0;
    draw_text("LINUX BOOT", 376, 154, 3, C_WHITE);
    draw_text("INTEGRATED LINUX ROOTFS + APKLAYER RUNTIME", 378, 200, 2, C_MUTED);

    draw_card(376, 248, 1480, 190, C_PANEL, C_ACCENT);
    draw_text("ONE APEX PKG CONTAINS THE LINUX BOOT KIT AND APKLAYER", 414, 286, 2, C_ACCENT);
    draw_text("ANDROID TV IS NOT CHANGED. LINUX RUNS AS A SEPARATE BOOT.", 414, 338, 2, C_WHITE);
    draw_text("FILES ARE STAGED TO /DATA AND /USER/HOME VIA THE PKG.", 414, 388, 1, C_MUTED);

    draw_card(376, 474, 700, 330, C_PANEL, C_PURPLE);
    draw_text("STEP 1", 414, 512, 2, C_MUTED);
    draw_text("COPY LINUX KIT", 414, 556, 3, C_WHITE);
    draw_text(app->linux_kit_ready ? "FILES STAGED" : "PRESS X TO COPY PACKAGE FILES",
              414, 616, 1, app->linux_kit_ready ? C_GREEN : C_ACCENT);
    if (app->linux_copy_total > 0) {
        percent = (app->linux_copy_done * 100u) / app->linux_copy_total;
        if (percent > 100u) percent = 100u;
    }
    fill_rect(414, 670, 610, 18, C_BORDER);
    if (app->linux_copy_total > 0)
        fill_rect(414, 670, (int)(610u * percent / 100u), 18, C_ACCENT);
    draw_text_limited(app->linux_status, 414, 720, 1, C_WHITE, 82);
    draw_text("SOURCE: APP0:/ASSETS/LINUX", 414, 766, 1, C_MUTED);

    draw_card(1120, 474, 736, 330, C_PANEL, C_GREEN);
    draw_text("STEP 2", 1158, 512, 2, C_MUTED);
    draw_text("START LINUX", 1158, 556, 3, C_WHITE);
    draw_text(app->linux_kit_ready ? "PRESS X TO SEND BOOT PAYLOAD" : "COPY THE KIT FIRST",
              1158, 616, 1, app->linux_kit_ready ? C_ACCENT : C_MUTED);
    if (app->linux_launch_attempted) {
        draw_text(app->linux_launch_result == 0 ? "PAYLOAD SENT" : "BINLOADER NOT REACHED",
                  1158, 676, 2,
                  app->linux_launch_result == 0 ? C_GREEN : C_RED);
        draw_text(app->linux_launch_result == 0 ?
                  "WAIT FOR LINUX - BOOT IS NOT VERIFIED" :
                  "CHECK GOLDHEN BINLOADER AND NETWORK",
                  1158, 726, 1, C_MUTED);
    } else {
        draw_text("REQUIRES GOLDHEN BINLOADER", 1158, 690, 1, C_MUTED);
        draw_text("PORT 9090 / 9020", 1158, 734, 1, C_MUTED);
    }

    draw_card(376, 846, 1480, 112, C_PANEL, C_YELLOW);
    draw_text("FIRST BOOT: SELECT APEX ROOTFS AND CONFIRM INSTALL TO PS4 ON SCREEN.", 414, 884, 1, C_WHITE);
    draw_text("UPSTREAM BAiKAL SLIM SUPPORT IS EXPERIMENTAL; THIS CUH-2016B IS NOT YET TESTED.",
              414, 926, 1, C_MUTED);
}

static void render(const AppState *app, int controller_connected) {
    clear_screen(C_BG);
    draw_header(controller_connected);
    draw_sidebar(app);
    if (app->page == 0) draw_overview(app, controller_connected);
    else if (app->page == 1) draw_library(app);
    else if (app->page == 2) draw_analyzer(app);
    else if (app->page == 3) draw_settings(controller_connected);
    else if (app->page == 4) draw_cpu_lab(app);
    else if (app->page == 5) draw_gpu_lab(app);
    else draw_linux_setup(app);
    draw_footer();
}

static void change_page(AppState *app, int delta) {
    app->page = (app->page + delta + PAGE_COUNT) % PAGE_COUNT;
    if (app->page != 1 && app->page != 2) app->scroll = 0;
}

static int should_repeat_button(uint32_t pressed, uint32_t buttons,
                                  uint32_t mask, int64_t frame_id, int interval) {
    if (pressed & mask) return 1;
    return (buttons & mask) && interval > 0 && (frame_id % interval) == 0;
}

static void move_selection(AppState *app, int delta) {
    if (app->package_count <= 0) return;
    app->selected_package += delta;
    if (app->selected_package < 0) app->selected_package = 0;
    if (app->selected_package >= app->package_count)
        app->selected_package = app->package_count - 1;
    if (app->selected_package < app->scroll) app->scroll = app->selected_package;
    if (app->selected_package >= app->scroll + MAX_VISIBLE)
        app->scroll = app->selected_package - MAX_VISIBLE + 1;
    refresh_selected_runtime(app);
}

int main(void) {
    AppState app;
    memset(&app, 0, sizeof(app));
    app.page = 0;
    snprintf(app.scan_message, sizeof(app.scan_message), "PRESS TRIANGLE TO INDEX APK / XAPK FILES");

    int user_id = -1;
    int user_service_ready = 0;
    int pad_ready = 0;
    int pad_handle = -1;

    OrbisUserServiceInitializeParams user_params;
    memset(&user_params, 0, sizeof(user_params));
    user_params.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    user_service_ready = (sceUserServiceInitialize(&user_params) == 0);
    if (user_service_ready) sceUserServiceGetInitialUser(&user_id);

    pad_ready = (scePadInit() == 0);
    if (pad_ready && user_id >= 0)
        pad_handle = scePadOpen(user_id, ORBIS_PAD_PORT_TYPE_STANDARD, 0, NULL);

    int graphics_rc = init_graphics();
    if (graphics_rc != 0) {
        printf("APEX TransLayer: video init failed (%d)\n", graphics_rc);
        shutdown_graphics();
        if (pad_handle >= 0) scePadClose(pad_handle);
        if (user_service_ready) sceUserServiceTerminate();
        return 1;
    }

    uint32_t previous_buttons = 0;
    int64_t frame_id = 1;
    int running = 1;

    while (running) {
        OrbisPadData pad = {0};
        int connected = 0;

        if (pad_handle < 0 && pad_ready && frame_id % 60 == 1) {
            if (user_service_ready && sceUserServiceGetInitialUser(&user_id) == 0)
                pad_handle = scePadOpen(user_id, ORBIS_PAD_PORT_TYPE_STANDARD, 0, NULL);
        }

        if (pad_handle >= 0 && scePadReadState(pad_handle, &pad) >= 0)
            connected = (pad.connected != 0);

        uint32_t buttons = connected ? pad.buttons : 0;
        uint32_t pressed = buttons & ~previous_buttons;
        previous_buttons = buttons;

        if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_LEFT, frame_id, 16))
            change_page(&app, -1);
        if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_RIGHT, frame_id, 16))
            change_page(&app, 1);
        if (pressed & ORBIS_PAD_BUTTON_L1) change_page(&app, -1);
        if (pressed & ORBIS_PAD_BUTTON_R1) change_page(&app, 1);
        if (app.page == 1 &&
            should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_UP, frame_id, 8))
            move_selection(&app, -1);
        if (app.page == 1 &&
            should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_DOWN, frame_id, 8))
            move_selection(&app, 1);
        if ((pressed & ORBIS_PAD_BUTTON_TRIANGLE) || (pressed & ORBIS_PAD_BUTTON_OPTIONS))
            scan_packages(&app);
        if (pressed & ORBIS_PAD_BUTTON_CIRCLE) app.page = 0;
        if ((pressed & ORBIS_PAD_BUTTON_SQUARE) && app.page == 2 &&
            app.package_count > 0 &&
            app.selected_package >= 0 &&
            app.selected_package < app.package_count) {
            const PackageInfo *selected = &app.packages[app.selected_package];
            (void)apex_android_boot_prepare(&app.boot_session, selected->path);
            app.boot_attempted = 1u;
        }

        if (pressed & ORBIS_PAD_BUTTON_CROSS) {
            if (app.page == 0) app.page = 1;
            else if (app.page == 1 && app.package_count > 0) app.page = 2;
            else if (app.page == 2) app.page = 1;
            else if (app.page == 4) run_jit_self_test(&app);
            else if (app.page == 5) run_gnm_gpu_smoke(&app);
            else if (app.page == 6) {
                if (!app.linux_kit_ready) {
                    (void)apex_stage_linux_kit(&app, connected, &frame_id);
                } else {
                    app.linux_launch_attempted = 1;
                    app.linux_launch_result = apex_start_linux_payload();
                    snprintf(app.linux_status, sizeof(app.linux_status),
                             app.linux_launch_result == 0 ?
                             "PAYLOAD SENT - LINUX BOOT NOT VERIFIED" :
                             "BINLOADER CONNECTION FAILED");
                }
            }
        }

        render(&app, connected);
        if (app.page == 5 && app.gpu_test_done && app.gpu_test_ok) {
            uint32_t command_bytes = 0;
            ApexGnmStatus draw_status = apex_gnm_renderer_draw_triangle(
                (uint32_t)g_active_buffer, 1132, 650, 680, 178,
                &command_bytes
            );
            app.gpu_test_result = (int)draw_status;
            app.gpu_test_ok = (draw_status == APEX_GNM_OK);
            if (app.gpu_test_ok) app.gpu_command_bytes = command_bytes;
        }
        if (flip_screen(frame_id) != 0) {
            printf("APEX TransLayer: flip failed\n");
            running = 0;
        }
        frame_id++;
    }

    apex_gnm_renderer_shutdown();
    apex_android_runtime_reset(&app.selected_runtime);
    apex_android_boot_reset(&app.boot_session);
    shutdown_graphics();
    if (pad_handle >= 0) scePadClose(pad_handle);
    if (user_service_ready) sceUserServiceTerminate();
    return 0;
}
