#include <stdint.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/time.h>
#include <stdarg.h>

/* The bundled OpenOrbis headers use BSD aliases hidden by this SDK sysroot. */
typedef unsigned short u_short;
typedef unsigned int u_int;

#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/UserService.h>
#include <orbis/SystemService.h>
#include <orbis/Pad.h>

/* Keep launch ABI compatibility local; older OpenOrbis SDK headers omit these VideoOut enum names. */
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
#include "apex_apk_icon.h"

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
#define MAX_VISIBLE 6
#define PAGE_COUNT 7

typedef struct { uint8_t r, g, b; } Color;
/* APK icon rendering appears before the shared drawing helper definitions. */
static void fill_rect(int x, int y, int w, int h, Color c);
static void draw_text(const char *s, int x, int y, int scale, Color c);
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
    int scan_primary_errno;
    int scan_candidate_count;
    int scan_invalid_count;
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
    int browser_settings_result;
    int browser_launch_result;
    uint8_t browser_launch_attempted;
    uint8_t fps_visible;
    uint32_t fps_window_frames;
    uint64_t fps_window_start_us;
    int fps_value;
    int settings_tab;
    int settings_selected_action;
    int settings_selected_button;
    uint8_t custom_button_map[12];
    uint8_t controls_saved;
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

/* OpenOrbis SDK variants do not all expose LncAppParam in their public headers.
   Keep the documented launch ABI locally so this compiles across SDK revisions. */
typedef struct ApexLncAppParam {
    uint32_t size;
    uint32_t user_id;
    uint32_t app_opt;
    uint64_t crash_report;
    int32_t launch_flags;
} ApexLncAppParam;
/* The SDK declares this symbol with an empty legacy prototype. Use a
   separately named C-linkage alias so the real launch ABI can be called
   without conflicting with that header declaration. */
extern "C" int apex_sceSystemServiceLaunchApp(const char *title_id,
                                               const char *argv[],
                                               ApexLncAppParam *parameters)
    __asm__("sceSystemServiceLaunchApp");

static FILE *g_scan_log = NULL;

static void scan_log(const char *format, ...) {
    if (!g_scan_log || !format) return;
    va_list args;
    va_start(args, format);
    vfprintf(g_scan_log, format, args);
    va_end(args);
    fputc('\n', g_scan_log);
    fflush(g_scan_log);
}

static int g_video = -1;
static void *g_video_mem = NULL;
static off_t g_direct_offset = 0;
static size_t g_direct_size = 0;
static size_t g_frame_stride = 0;
static int g_direct_allocated = 0;
static char *g_buffers[BUFFER_COUNT] = {NULL, NULL};
static int g_active_buffer = 0;
static OrbisKernelEqueue g_flip_queue = 0;

/* Small icon cache: only APK-provided launcher PNGs are drawn as game artwork. */
static uint32_t g_package_icons[MAX_PACKAGES][APEX_APK_ICON_SIZE * APEX_APK_ICON_SIZE];
static uint8_t g_icon_loaded[MAX_PACKAGES];
static uint8_t g_icon_present[MAX_PACKAGES];
static uint64_t g_icon_sizes[MAX_PACKAGES];
static char g_icon_paths[MAX_PACKAGES][MAX_PATH_LEN];

static int ensure_package_icon(const PackageInfo *item, int index) {
    if (!item || index < 0 || index >= MAX_PACKAGES) return 0;
    if (g_icon_loaded[index] &&
        g_icon_sizes[index] == item->size &&
        strcmp(g_icon_paths[index], item->path) == 0)
        return g_icon_present[index] != 0;
    g_icon_loaded[index] = 1;
    g_icon_present[index] = 0;
    g_icon_sizes[index] = item->size;
    snprintf(g_icon_paths[index], sizeof(g_icon_paths[index]), "%s", item->path);
    g_icon_present[index] = (uint8_t)apex_apk_icon_load(item->path, g_package_icons[index]);
    return g_icon_present[index] != 0;
}

static void draw_package_icon(int index, int x, int y, int size) {
    if (index < 0 || index >= MAX_PACKAGES || !g_icon_present[index]) {
        fill_rect(x, y, size, size, C_PANEL2);
        fill_rect(x, y, size, 3, C_PURPLE);
        draw_text("APK", x + size / 4, y + size / 2 - 8, 2, C_MUTED);
        return;
    }
    const uint32_t *pixels = g_package_icons[index];
    fill_rect(x - 3, y - 3, size + 6, size + 6, C_BORDER);
    for (int dy = 0; dy < size; ++dy) {
        int sy = (dy * (int)APEX_APK_ICON_SIZE) / size;
        uint32_t *row = (uint32_t *)g_buffers[g_active_buffer] +
                        (y + dy) * SCREEN_W + x;
        for (int dx = 0; dx < size; ++dx) {
            int sx = (dx * (int)APEX_APK_ICON_SIZE) / size;
            row[dx] = pixels[sy * APEX_APK_ICON_SIZE + sx];
        }
    }
}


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

static void boot_log(const char *stage, int result) {
    struct timeval now;
    if (mkdir("/data/apex", 0777) != 0 && errno != EEXIST) return;
    FILE *log = fopen("/data/apex/boot.log", "a");
    if (!log) return;
    if (gettimeofday(&now, NULL) == 0) {
        fprintf(log, "%lld.%06ld %s result=%d\n",
                (long long)now.tv_sec, (long)now.tv_usec,
                stage ? stage : "unknown", result);
    } else {
        fprintf(log, "%s result=%d\n", stage ? stage : "unknown", result);
    }
    fclose(log);
}

static int init_graphics(void) {
    OrbisVideoOutBufferAttribute attr;
    int rc = 0;

    g_video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    boot_log("video-open", g_video);
    if (g_video < 0) return -1;

    /*
     * VideoOut buffers must each begin at a direct-memory aligned address.
     * Aligning only the combined allocation leaves buffer 1 at FRAME_BYTES
     * (8,294,400 bytes), which is not 2 MiB aligned. Keep an aligned stride
     * between framebuffers while retaining SCREEN_W as the pixel pitch.
     */
    g_frame_stride = (FRAME_BYTES + 0x1fffff) & ~(size_t)0x1fffff;
    g_direct_size = BUFFER_COUNT * g_frame_stride;
    rc = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(),
                                       g_direct_size, 0x200000, 3, &g_direct_offset);
    boot_log("direct-memory-allocate", rc);
    if (rc < 0) return -2;
    g_direct_allocated = 1;

    rc = sceKernelMapDirectMemory(&g_video_mem, g_direct_size, 0x33, 0,
                                  g_direct_offset, 0x200000);
    boot_log("direct-memory-map", rc);
    if (rc < 0) return -3;

    g_buffers[0] = (char *)g_video_mem;
    g_buffers[1] = (char *)g_video_mem + g_frame_stride;

    sceVideoOutSetBufferAttribute(&attr, ORBIS_VIDEO_OUT_PIXEL_FORMAT_A8B8G8R8_SRGB,
                                  ORBIS_VIDEO_OUT_TILING_MODE_LINEAR,
                                  ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9,
                                  SCREEN_W, SCREEN_H, SCREEN_W);
    rc = sceVideoOutRegisterBuffers(g_video, 0, (void **)g_buffers,
                                    BUFFER_COUNT, &attr);
    boot_log("video-register-buffers", rc);
    if (rc != 0) return -4;

    rc = sceKernelCreateEqueue(&g_flip_queue, "apex_translayer_flip");
    boot_log("flip-queue-create", rc);
    if (rc < 0) return -5;
    rc = sceVideoOutAddFlipEvent(g_flip_queue, g_video, NULL);
    boot_log("flip-event-add", rc);
    if (rc < 0) return -6;
    rc = sceVideoOutSetFlipRate(g_video, 0);
    boot_log("video-flip-rate", rc);
    if (rc < 0) return -7;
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
        /* Do not trust OpenOrbis' struct stat layout here: on hardware the
         * st_mode field was populated with a timestamp-like value, causing
         * genuine APK files to be rejected as non-regular. A successful
         * binary fopen plus a positive seek length is sufficient for this
         * read-only ZIP inventory pass. */
        FILE *probe = fopen(item->path, "rb");
        long file_size;
        if (!probe) {
            scan_log("PACKAGE_OPEN_FAIL path=%s errno=%d", item->path,
                     errno ? errno : EIO);
            return;
        }
        if (fseek(probe, 0, SEEK_END) != 0) {
            fclose(probe);
            scan_log("PACKAGE_SEEK_FAIL path=%s", item->path);
            return;
        }
        file_size = ftell(probe);
        fclose(probe);
        if (file_size <= 0) {
            scan_log("PACKAGE_REJECT_EMPTY path=%s size=%ld", item->path, file_size);
            return;
        }
        item->size = (uint64_t)file_size;
    }
    inspect_zip(item);
    {
        ApexPackageInfo package_info;
        ApexPackageStatus package_status =
            apex_package_inspect_path(item->path, &package_info);

        /* Never publish a filename-only entry: the archive must pass the
         * package inspector and contain a usable base APK/manifest. */
        if (package_status != APEX_PACKAGE_OK) {
            scan_log("PACKAGE_REJECT_INSPECT path=%s status=%d reason=%s",
                     item->path, (int)package_status,
                     apex_package_status_string(package_status));
            return;
        }
        if (!package_info.zip_valid) {
            scan_log("PACKAGE_REJECT_INVALID_ZIP path=%s", item->path);
            return;
        }
        if (!package_info.has_manifest) {
            scan_log("PACKAGE_REJECT_NO_MANIFEST path=%s", item->path);
            return;
        }
        if (item->is_xapk &&
            (package_info.base_apk_count == 0u ||
             package_info.inspected_apk_count == 0u)) {
            scan_log("PACKAGE_REJECT_XAPK_NO_BASE path=%s nested=%u inspected=%u",
                     item->path, (unsigned)package_info.nested_apk_count,
                     (unsigned)package_info.inspected_apk_count);
            return;
        }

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
        if (package_info.manifest_parsed) {
            item->manifest = package_info.manifest;
        } else {
            /* Keep a structurally valid APK visible, but do not claim that
             * its Android runtime can be configured from an unreadable manifest. */
            scan_log("PACKAGE_MANIFEST_UNPARSED path=%s manifest_status=%d",
                     item->path, (int)package_info.manifest_status);
        }
    }
    app->package_count++;
    scan_log("PACKAGE_ACCEPTED path=%s size=%llu manifest_parsed=%u dex=%u",
             item->path, (unsigned long long)item->size,
             (unsigned)item->manifest_parsed, (unsigned)item->has_dex);
}

static void load_control_assignments(AppState *app);

static void refresh_selected_runtime(AppState *app) {
    const PackageInfo *item;

    if (app == NULL) return;
    load_control_assignments(app);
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
    unsigned entries_seen = 0;
    int read_errno = 0;
    if (!app || !path || depth > 3u || app->package_count >= MAX_PACKAGES)
        return;
    errno = 0;
    dir = opendir(path);
    if (!dir) {
        int error_code = errno ? errno : EIO;
        scan_log("OPENDIR_FAIL path=%s errno=%d", path, error_code);
        if (strcmp(path, "/data/apks") == 0) app->scan_primary_errno = error_code;
        return;
    }
    scan_log("OPENDIR_OK path=%s depth=%u", path, depth);
    for (;;) {
        errno = 0;
        entry = readdir(dir);
        if (!entry) {
            read_errno = errno;
            break;
        }
        entries_seen++;
        if (entry->d_name[0] == '.') continue;
        char child[MAX_PATH_LEN];
        struct stat st;
        int written = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(child)) {
            scan_log("PATH_TOO_LONG parent=%s name=%s", path, entry->d_name);
            continue;
        }
        if (has_suffix_ci(entry->d_name, ".apk") || has_suffix_ci(entry->d_name, ".xapk")) {
            int before = app->package_count;
            app->scan_candidate_count++;
            scan_log("CANDIDATE path=%s", child);
            add_package(app, path, entry->d_name);
            if (app->package_count == before) {
                app->scan_invalid_count++;
                scan_log("REJECTED path=%s (not indexed; inspect add_package checks)", child);
            } else {
                const PackageInfo *item = &app->packages[app->package_count - 1];
                scan_log("INDEXED path=%s size=%llu zip_valid=%u manifest=%u dex=%u",
                         item->path, (unsigned long long)item->size,
                         (unsigned)item->zip_valid, (unsigned)item->has_manifest,
                         (unsigned)item->has_dex);
            }
        } else {
            /* Probe directories with opendir rather than struct stat. This
             * avoids the same PS4 libc stat-layout issue for traversal. */
            DIR *subdir = opendir(child);
            if (subdir) {
                closedir(subdir);
                if (depth < 3u) {
                    scan_log("SUBDIR path=%s", child);
                    scan_directory(app, child, depth + 1u);
                } else {
                    scan_log("SKIP_DEPTH path=%s depth=%u", child, depth);
                }
            }
        }
        if (app->package_count >= MAX_PACKAGES) {
            scan_log("PACKAGE_LIMIT reached=%d", MAX_PACKAGES);
            break;
        }
    }
    if (read_errno != 0)
        scan_log("READDIR_FAIL path=%s errno=%d", path, read_errno);
    scan_log("DIRECTORY_DONE path=%s entries=%u candidates_total=%d indexed_total=%d",
             path, entries_seen, app->scan_candidate_count, app->package_count);
    closedir(dir);
}

static void scan_packages(AppState *app) {
    char previous_path[MAX_PATH_LEN] = {0};
    int previous_selection = app ? app->selected_package : 0;
    if (!app) return;
    if (previous_selection >= 0 && previous_selection < app->package_count)
        snprintf(previous_path, sizeof(previous_path), "%s",
                 app->packages[previous_selection].path);

    /* /data/apks is the user-facing drop folder on the PS4. */
    (void)mkdir("/data/apex", 0777);
    (void)mkdir("/data/apks", 0777);
    (void)mkdir("/data/TransLayer", 0777);
    (void)mkdir("/data/TransLayer/APKs", 0777);
    (void)mkdir("/data/TransLayer/imports", 0777);

    if (g_scan_log) { fclose(g_scan_log); g_scan_log = NULL; }
    g_scan_log = fopen("/data/apex/scan.log", "w");
    if (g_scan_log) {
        struct timeval scan_now;
        if (gettimeofday(&scan_now, NULL) == 0)
            scan_log("SCAN_START time=%lld.%06ld root=/data/apks",
                     (long long)scan_now.tv_sec, (long)scan_now.tv_usec);
        else
            scan_log("SCAN_START root=/data/apks");
    }

    app->package_count = 0;
    app->scan_primary_errno = 0;
    app->scan_candidate_count = 0;
    app->scan_invalid_count = 0;
    app->selected_package = 0;
    app->scroll = 0;
    scan_directory(app, "/data/apks", 0u);
    /* Keep older import locations working for existing users. */
    scan_directory(app, "/data/TransLayer/APKs", 0u);
    scan_directory(app, "/data/TransLayer/imports", 0u);
    scan_directory(app, "/mnt/usb0", 0u);
    scan_directory(app, "/mnt/usb1", 0u);
    scan_log("SCAN_SUMMARY primary_errno=%d candidates=%d invalid=%d indexed=%d",
             app->scan_primary_errno, app->scan_candidate_count,
             app->scan_invalid_count, app->package_count);

    /* Keep the current selection stable while the background scan refreshes. */
    if (previous_path[0] != '\0') {
        for (int i = 0; i < app->package_count; ++i) {
            if (strcmp(app->packages[i].path, previous_path) == 0) {
                app->selected_package = i;
                break;
            }
        }
    }
    refresh_selected_runtime(app);
    app->scan_complete = 1;
    app->last_scan_ok = (app->scan_primary_errno == 0);
    if (app->scan_primary_errno != 0) {
        snprintf(app->scan_message, sizeof(app->scan_message),
                 "CANNOT READ /DATA/APKS (ERR %d)", app->scan_primary_errno);
    } else if (app->scan_candidate_count == 0) {
        snprintf(app->scan_message, sizeof(app->scan_message),
                 "NO APK / XAPK FOUND IN /DATA/APKS");
    } else {
        snprintf(app->scan_message, sizeof(app->scan_message),
                 "%d INDEXED / %d INVALID APK FILES",
                 app->package_count, app->scan_invalid_count);
    }
    scan_log("SCAN_END message=%s", app->scan_message);
    if (g_scan_log) { fclose(g_scan_log); g_scan_log = NULL; }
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
    static const char *labels[PAGE_COUNT] = {"HOME", "MY GAMES", "ANALYZER", "SETTINGS", "CPU LAB", "GPU LAB", "BROWSER"};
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

    fill_rect(58, 880, 242, 2, C_BORDER);
    draw_text("TARGET", 64, 906, 2, C_MUTED);
    draw_text("PLAYSTATION 4", 64, 932, 2, C_WHITE);
    draw_text("ORBIS / X86-64", 64, 966, 2, C_ACCENT);
}

static void draw_footer(void) {
    fill_rect(36, 1040, 1848, 2, C_BORDER);
    draw_text("D-PAD  MOVE IN TAB", 52, 1054, 2, C_MUTED);
    draw_text("X  OPEN / BOOT", 420, 1054, 2, C_ACCENT);
    draw_text("O  BACK", 610, 1054, 2, C_MUTED);
    draw_text("TRIANGLE  RESCAN", 780, 1054, 2, C_MUTED);
    draw_text("L1 / R1  CHANGE TAB", 1080, 1054, 2, C_MUTED);
    draw_text("L3  FPS COUNTER", 1450, 1054, 2, C_ACCENT);
}

static void draw_overview(const AppState *app, int controller_connected) {
    draw_text("HOME", 376, 154, 3, C_WHITE);
    draw_text("YOUR APEX GAME SPACE", 378, 200, 2, C_MUTED);

    draw_card(376, 246, 1480, 250, C_PANEL, C_PURPLE);
    draw_text("WELCOME TO APEX", 420, 294, 4, C_WHITE);
    draw_text("YOUR ANDROID GAMES, READY TO BE DISCOVERED", 420, 364, 2, C_ACCENT);
    draw_text("COPY AN APK TO /DATA/APKS OR DOWNLOAD IT IN THE BROWSER", 420, 420, 2, C_MUTED);
    draw_text("NEW APPS ARE ADDED TO YOUR LIBRARY AUTOMATICALLY", 420, 456, 2, C_MUTED);

    draw_card(376, 526, 460, 142, C_PANEL, C_ACCENT);
    draw_text("MY GAMES", 408, 558, 2, C_MUTED);
    char count_text[24];
    snprintf(count_text, sizeof(count_text), "%d", app->package_count);
    draw_text(count_text, 408, 594, 4, C_WHITE);
    draw_text("APKS FOUND", 520, 620, 2, C_ACCENT);

    draw_card(860, 526, 460, 142, C_PANEL, C_PURPLE);
    draw_text("CONTROLLER", 892, 558, 2, C_MUTED);
    draw_text(controller_connected ? "CONNECTED" : "WAITING", 892, 594, 3,
              controller_connected ? C_GREEN : C_YELLOW);
    draw_text("DUALSHOCK 4", 892, 638, 2, C_MUTED);

    draw_card(1344, 526, 512, 142, C_PANEL, C_YELLOW);
    draw_text("STORAGE", 1376, 558, 2, C_MUTED);
    draw_text("/DATA/APKS", 1376, 598, 3, C_ACCENT);
    draw_text("AUTO SCAN ON", 1376, 640, 2, C_GREEN);

    draw_text("YOUR APK LIBRARY", 378, 716, 2, C_WHITE);
    if (app->package_count == 0) {
        draw_card(376, 758, 1480, 202, C_PANEL, C_BORDER);
        draw_text("YOUR LIBRARY IS EMPTY", 420, 806, 3, C_WHITE);
        draw_text("COPY AN APK OR XAPK INTO /DATA/APKS.", 420, 866, 2, C_MUTED);
        draw_text("APEX RESCANS AUTOMATICALLY - TRIANGLE ALSO RESCANS.", 420, 912, 2, C_ACCENT);
    } else {
        /* Show up to six discovered packages directly on Home. The full,
           scrollable collection remains available in My Games. */
        int visible_count = app->package_count < 6 ? app->package_count : 6;
        for (int i = 0; i < visible_count; ++i) {
            int col = i % 3;
            int row = i / 3;
            int x = 376 + col * 496;
            int y = 752 + row * 104;
            const PackageInfo *item = &app->packages[i];
            (void)ensure_package_icon(item, i);
            draw_card(x, y, 472, 94, C_PANEL,
                      i == app->selected_package ? C_ACCENT : C_PURPLE);
            draw_package_icon(i, x + 14, y + 15, 64);
            draw_text_limited(item->name, x + 94, y + 22, 2,
                              i == app->selected_package ? C_WHITE : C_MUTED, 26);
            draw_text(item->is_xapk ? "XAPK PACKAGE" : "APK PACKAGE",
                      x + 94, y + 58, 1, item->is_xapk ? C_PURPLE : C_ACCENT);
        }
        if (app->package_count > 6)
            draw_text("OPEN MY GAMES TO VIEW ALL PACKAGES",
                      1370, 966, 2, C_MUTED);
    }
}

static void draw_library(const AppState *app) {
    draw_text("MY GAMES", 376, 154, 3, C_WHITE);
    draw_text("YOUR INSTALLED AND IMPORTED APK / XAPK FILES", 378, 200, 2, C_MUTED);

    draw_card(376, 236, 1480, 68, C_PANEL2, C_ACCENT);
    draw_text(app->scan_message, 402, 266, 2, C_ACCENT);
    draw_text("TRIANGLE  RESCAN", 1530, 266, 2, C_MUTED);

    draw_text("GAME COLLECTION", 376, 344, 2, C_WHITE);
    if (app->package_count == 0) {
        draw_card(376, 386, 930, 560, C_PANEL, C_BORDER);
        draw_text("NO GAMES YET", 420, 456, 3, C_WHITE);
        draw_text("ADD AN APK TO START YOUR LIBRARY.", 420, 520, 2, C_MUTED);
        draw_text("PHONE / FTP / BROWSER DOWNLOADS", 420, 590, 2, C_ACCENT);
        draw_text("DESTINATION: /DATA/APKS", 420, 644, 2, C_WHITE);
        draw_card(1340, 386, 516, 560, C_PANEL, C_PURPLE);
        draw_text("YOUR GAME ART", 1374, 430, 2, C_WHITE);
        draw_text("NO PLACEHOLDER GAME IMAGES.", 1374, 504, 2, C_MUTED);
        draw_text("AN APP ICON APPEARS WHEN", 1374, 556, 2, C_MUTED);
        draw_text("A SUPPORTED APK ICON IS FOUND.", 1374, 588, 2, C_MUTED);
        return;
    }

    for (int visible = 0; visible < MAX_VISIBLE; ++visible) {
        int index = app->scroll + visible;
        if (index >= app->package_count) break;
        const PackageInfo *item = &app->packages[index];
        int col = visible % 2;
        int row = visible / 2;
        int x = 376 + col * 462;
        int y = 386 + row * 184;
        (void)ensure_package_icon(item, index);
        draw_card(x, y, 438, 160, C_PANEL,
                  index == app->selected_package ? C_ACCENT : C_BORDER);
        if (index == app->selected_package)
            fill_rect(x, y, 4, 160, C_ACCENT);
        draw_package_icon(index, x + 18, y + 28, 96);
        draw_text_limited(item->name, x + 134, y + 34, 2,
                          index == app->selected_package ? C_WHITE : C_MUTED, 38);
        draw_text(item->is_xapk ? "XAPK" : "APK", x + 134, y + 82, 1,
                  item->is_xapk ? C_PURPLE : C_ACCENT);
        char size_text[32];
        snprintf(size_text, sizeof(size_text), "%llu MB",
                 (unsigned long long)format_size_mb(item->size));
        draw_text(size_text, x + 134, y + 116, 2, C_MUTED);
    }

    draw_card(1310, 386, 546, 528, C_PANEL, C_PURPLE);
    draw_text("GAME DETAILS", 1342, 424, 2, C_WHITE);
    if (app->selected_package >= 0 && app->selected_package < app->package_count) {
        const PackageInfo *item = &app->packages[app->selected_package];
        (void)ensure_package_icon(item, app->selected_package);
        draw_package_icon(app->selected_package, 1342, 472, 124);
        draw_text_limited(item->name, 1492, 490, 2, C_WHITE, 42);
        draw_text(item->is_xapk ? "ANDROID XAPK" : "ANDROID APK",
                  1492, 542, 2, C_ACCENT);
        draw_text("PACKAGE CHECK", 1342, 634, 2, C_MUTED);
        draw_text(item->zip_valid ? "VALID ZIP" : "UNKNOWN",
                  1592, 634, 1, item->zip_valid ? C_GREEN : C_YELLOW);
        draw_text("MANIFEST", 1342, 684, 2, C_MUTED);
        draw_text(item->has_manifest ? "FOUND" : "MISSING",
                  1592, 684, 1, item->has_manifest ? C_GREEN : C_YELLOW);
        draw_text("DEX CODE", 1342, 734, 2, C_MUTED);
        draw_text(item->has_dex ? "FOUND" : "MISSING",
                  1592, 734, 1, item->has_dex ? C_GREEN : C_YELLOW);
        draw_text("RUNTIME", 1342, 784, 2, C_MUTED);
        draw_text(app->runtime_configured ? "PREPARED" : "NOT READY",
                  1592, 784, 1, app->runtime_configured ? C_GREEN : C_YELLOW);
        draw_text("X  BOOT SELECTED GAME", 1342, 856, 2, C_ACCENT);
    } else {
        draw_text("SELECT A GAME", 1342, 490, 2, C_MUTED);
    }

    draw_card(1310, 932, 546, 46, C_PANEL2, C_ACCENT);
    if (app->boot_attempted) {
        draw_text_limited(apex_android_boot_status_string(app->boot_session.status),
                          1330, 950, 1,
                          app->boot_session.status < 0 ? C_RED : C_YELLOW, 65);
    } else {
        draw_text("D-PAD MOVE   X BOOT GAME", 1330, 950, 2, C_WHITE);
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
    draw_text("MANIFEST", 410, 926, 2, C_MUTED);
    draw_text(item->manifest_parsed ? "VALID" : "NOT READY", 570, 926, 1,
              item->manifest_parsed ? C_GREEN : C_YELLOW);
    draw_text("DEX", 760, 926, 2, C_MUTED);
    if (app->boot_attempted &&
        !app->boot_session.package.is_xapk &&
        app->boot_session.dex.status == APEX_ANDROID_DEX_OK) {
        snprintf(value, sizeof(value), "%u/%u",
                 (unsigned)app->boot_session.dex.validated_file_count,
                 (unsigned)app->boot_session.dex.dex_file_count);
        draw_text(value, 840, 926, 2, C_GREEN);
    } else {
        draw_text(item->has_dex ? "PRESENT" : "MISSING", 840, 926, 1,
                  item->has_dex ? C_GREEN : C_YELLOW);
    }
    draw_text("ARM64 SO", 1030, 926, 2, C_MUTED);
    snprintf(value, sizeof(value), "%u", (unsigned)item->arm64_libs);
    draw_text(value, 1180, 926, 2, C_WHITE);
    draw_text("BOOT STATE", 1320, 926, 2, C_MUTED);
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
                  410, 960, 2, C_MUTED);
    }
}

static const char *CONTROL_ACTIONS[12] = {
    "JUMP", "INTERACT", "ATTACK", "AIM", "SPRINT", "CROUCH",
    "RELOAD", "SWITCH WEAPON", "WEAPON WHEEL", "LOCK ON", "PAUSE", "MAP / DPAD"
};
static const char *CONTROL_BUTTONS[15] = {
    "X", "CIRCLE", "SQUARE", "TRIANGLE", "L1", "R1", "L2", "R2",
    "L3", "R3", "DPAD UP", "DPAD DOWN", "DPAD LEFT", "DPAD RIGHT", "OPTIONS"
};

static void control_profile_path(const AppState *app, char *path, size_t capacity) {
    if (!path || capacity == 0) return;
    if (app && app->selected_package >= 0 &&
        app->selected_package < app->package_count) {
        char safe_name[96];
        size_t n = 0;
        const char *src = app->packages[app->selected_package].name;
        while (*src && n + 1 < sizeof(safe_name)) {
            char ch = *src++;
            if (ch == '.') break;
            safe_name[n++] = (isalnum((unsigned char)ch) || ch == '_' || ch == '-') ? ch : '_';
        }
        safe_name[n] = '\0';
        snprintf(path, capacity, "/data/apex/controls_%s.cfg",
                 safe_name[0] ? safe_name : "default");
    } else {
        snprintf(path, capacity, "/data/apex/controls_default.cfg");
    }
}

static void load_control_assignments(AppState *app) {
    char path[MAX_PATH_LEN];
    char line[64];
    FILE *f;
    static const uint8_t defaults[12] = {0,3,2,6,8,1,2,3,4,9,14,10};
    if (!app) return;
    memcpy(app->custom_button_map, defaults, sizeof(defaults));
    app->controls_saved = 0;
    control_profile_path(app, path, sizeof(path));
    f = fopen(path, "r");
    if (!f) return;
    if (!fgets(line, sizeof(line), f) ||
        strcmp(line, "APEX_CONTROLS_V1\n") != 0) {
        fclose(f);
        return;
    }
    for (int i = 0; i < 12 && fgets(line, sizeof(line), f); ++i) {
        int action = -1;
        unsigned button = 0;
        if (sscanf(line, "%d=%u", &action, &button) == 2 &&
            action >= 0 && action < 12 && button < 15)
            app->custom_button_map[action] = (uint8_t)button;
    }
    fclose(f);
    app->controls_saved = 1;
}

static void save_control_assignments(AppState *app) {
    char path[MAX_PATH_LEN];
    FILE *f;
    if (!app) return;
    (void)mkdir("/data/apex", 0777);
    control_profile_path(app, path, sizeof(path));
    f = fopen(path, "w");
    if (!f) {
        app->controls_saved = 0;
        snprintf(app->scan_message, sizeof(app->scan_message),
                 "CANNOT SAVE CONTROL PROFILE");
        return;
    }
    fprintf(f, "APEX_CONTROLS_V1\n");
    for (int i = 0; i < 12; ++i)
        fprintf(f, "%d=%u\n", i, (unsigned)app->custom_button_map[i]);
    if (fclose(f) != 0) {
        app->controls_saved = 0;
        snprintf(app->scan_message, sizeof(app->scan_message),
                 "CONTROL PROFILE WRITE FAILED");
        return;
    }
    app->controls_saved = 1;
}
static void draw_settings(const AppState *app, int controller_connected) {
    draw_text("SETTINGS", 376, 132, 3, C_WHITE);
    draw_text("DUALSHOCK 4 CONFIGURATION", 378, 178, 2, C_MUTED);
    const char *tabs[3] = {"BUTTON MAPPING", "STICKS", "PROFILES"};
    for (int i = 0; i < 3; ++i) {
        int x = 376 + i * 300;
        draw_card(x, 210, 280, 54, C_PANEL2, app->settings_tab == i ? C_ACCENT : C_BORDER);
        draw_text(tabs[i], x + 20, 230, 1, app->settings_tab == i ? C_ACCENT : C_MUTED);
    }
    draw_card(376, 286, 790, 650, C_PANEL, C_PURPLE);
    draw_card(1190, 286, 666, 650, C_PANEL, C_ACCENT);
    if (app->settings_tab == 0) {
        draw_text("ACTION", 410, 318, 2, C_MUTED);
        draw_text("ASSIGNED DS4 BUTTON", 790, 318, 2, C_MUTED);
        for (int i = 0; i < 12; ++i) {
            int y = 354 + i * 43;
            Color row = i == app->settings_selected_action ? C_PANEL2 : C_PANEL;
            fill_rect(400, y - 8, 740, 36, row);
            if (i == app->settings_selected_action) fill_rect(400, y - 8, 4, 36, C_ACCENT);
            draw_text(CONTROL_ACTIONS[i], 420, y, 1, i == app->settings_selected_action ? C_WHITE : C_MUTED);
            unsigned b = app->custom_button_map[i] < 15 ? app->custom_button_map[i] : 0;
            draw_text(CONTROL_BUTTONS[b], 820, y, 1, i == app->settings_selected_action ? C_ACCENT : C_WHITE);
        }
        draw_text("UP / DOWN: CHOOSE ACTION", 1224, 330, 2, C_MUTED);
        draw_text("LEFT / RIGHT: CHOOSE BUTTON", 1224, 370, 2, C_MUTED);
        draw_text("PRESS X: ASSIGN SELECTED BUTTON", 1224, 410, 2, C_ACCENT);
        draw_text("NEW CHOICE:", 1224, 446, 2, C_MUTED);
        draw_text(CONTROL_BUTTONS[app->settings_selected_button], 1380, 446, 2, C_ACCENT);
        draw_text("DUALSHOCK 4", 1370, 478, 2, C_WHITE);
        /* Simple controller silhouette with individually labelled face buttons. */
        fill_rect(1300, 550, 440, 190, C_PANEL2);
        fill_rect(1270, 590, 150, 150, C_PANEL2);
        fill_rect(1620, 590, 150, 150, C_PANEL2);
        draw_text("L1", 1320, 526, 2, C_ACCENT);
        draw_text("R1", 1660, 526, 2, C_ACCENT);
        draw_text("SQUARE", 1450, 580, 2, C_MUTED);
        draw_text("TRIANGLE", 1450, 610, 2, C_MUTED);
        draw_text("CIRCLE", 1450, 640, 2, C_MUTED);
        draw_text("X", 1450, 670, 2, C_ACCENT);
        draw_text("DPAD", 1320, 780, 2, C_WHITE);
        draw_text("L3 / R3", 1510, 780, 2, C_WHITE);
        draw_text(controller_connected ? "CONTROLLER CONNECTED" : "CONTROLLER DISCONNECTED",
                  1224, 840, 1, controller_connected ? C_GREEN : C_YELLOW);
        draw_text(app->controls_saved ? "PROFILE SAVED FOR SELECTED GAME" : "UNSAVED CHANGES",
                  1224, 876, 1, app->controls_saved ? C_GREEN : C_YELLOW);
        draw_text("SAVE: PRESS OPTIONS", 1224, 910, 2, C_ACCENT);
    } else if (app->settings_tab == 1) {
        draw_text("STICK SETTINGS", 410, 330, 2, C_WHITE);
        draw_text("LEFT STICK: MOVEMENT", 410, 410, 2, C_ACCENT);
        draw_text("RIGHT STICK: CAMERA / LOOK", 410, 460, 2, C_ACCENT);
        draw_text("DEADZONE AND SENSITIVITY CONTROLS", 410, 540, 2, C_MUTED);
        draw_text("COMING WITH INPUT CALIBRATION", 410, 590, 2, C_YELLOW);
    } else {
        draw_text("PER-GAME CONTROL PROFILES", 410, 330, 2, C_WHITE);
        draw_text("SELECT A GAME IN THE LIBRARY FIRST.", 410, 410, 2, C_ACCENT);
        draw_text("SAVE CREATES A SEPARATE PROFILE FILE.", 410, 460, 2, C_MUTED);
        draw_text("/DATA/APEX/CONTROLS_GAME.CFG", 410, 520, 2, C_MUTED);
    }
    draw_text("L1 / R1: SETTINGS TABS", 410, 972, 2, C_MUTED);
    draw_text("X: SELECT     OPTIONS: SAVE     CIRCLE: BACK", 1040, 972, 2, C_ACCENT);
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
    draw_text("UNKNOWN IR OPS ARE REJECTED", 410, 798, 2, C_MUTED);

    draw_card(1100, 454, 756, 390, C_PANEL, C_YELLOW);
    draw_text("NATIVE X86-64 JIT: IMPLEMENTED", 1134, 488, 2, C_GREEN);
    draw_text("RW CODE BUFFER THEN RX SEAL (W^X)", 1134, 550, 2, C_WHITE);
    draw_text("ELF64 ARM64 INSPECT + PT_LOAD STAGER: BUILT", 1134, 598, 2, C_GREEN);
    draw_text("MULTI-MODULE ELF / RELOCATION: PARTIAL", 1134, 642, 2, C_YELLOW);
    draw_text("GUEST BIONIC / JNI ABI: STILL INCOMPLETE", 1134, 686, 2, C_YELLOW);
    draw_text("ANDROID VULKAN / OPENGL ES: NOT CONNECTED", 1134, 730, 2, C_YELLOW);
    
    if (!app->jit_test_done) {
        draw_text("PRESS X TO RUN NATIVE JIT SELF-TEST", 1134, 786, 2, C_ACCENT);
    } else if (app->jit_test_ok) {
        draw_text("NATIVE JIT SELF-TEST: PASSED", 1134, 786, 2, C_GREEN);
    } else {
        char status_text[48];
        snprintf(status_text, sizeof(status_text), "JIT TEST FAILED: %d", app->jit_test_result);
        draw_text(status_text, 1134, 786, 2, C_RED);
    }

    draw_card(376, 874, 1480, 108, C_PANEL, C_PURPLE);
    draw_text("ELF CORE ONLY STAGES SEGMENTS; IT DOES NOT RESOLVE BIONIC IMPORTS OR START AN ANDROID APP.",
              410, 912, 2, C_WHITE);
    draw_text("PRESS X IN CPU LAB TO TEST EXECUTABLE MEMORY ON THIS CONSOLE.",
              410, 950, 2, C_MUTED);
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
    draw_text("ANDROID VULKAN / OPENGL ES TRANSLATION IS STILL PENDING", 414, 374, 2, C_YELLOW);

    draw_card(376, 454, 700, 390, C_PANEL, C_ACCENT);
    draw_text("GPU COMMAND TEST SEQUENCE", 410, 488, 2, C_WHITE);
    draw_text("1  CREATE TWO LINEAR GNM RENDER TARGETS", 410, 550, 2, C_ACCENT);
    draw_text("2  LOAD VERTEX + PIXEL SHADER BINARIES", 410, 598, 2, C_ACCENT);
    draw_text("3  ISSUE A THREE-VERTEX TRIANGLE DRAW", 410, 646, 2, C_ACCENT);
    draw_text("4  WAIT FOR GPU EOP BEFORE VIDEOOUT FLIP", 410, 694, 2, C_ACCENT);
    draw_text("DRAW TARGET: THE LIVE APEX FRAMEBUFFER", 410, 768, 2, C_MUTED);

    draw_card(1100, 454, 756, 390, C_PANEL, C_PURPLE);
    draw_text("HARDWARE RESULT", 1134, 488, 2, C_WHITE);
    if (!app->gpu_test_done) {
        draw_text("NOT RUN", 1134, 550, 3, C_YELLOW);
        draw_text("PRESS X TO START REAL GPU TRIANGLE", 1134, 640, 2, C_ACCENT);
    } else if (app->gpu_test_ok) {
        draw_text("GNM RENDERER READY", 1134, 550, 2, C_GREEN);
        char bytes_text[48];
        snprintf(bytes_text, sizeof(bytes_text), "LAST DRAW CMD: %u BYTES", app->gpu_command_bytes);
        draw_text(bytes_text, 1134, 606, 2, C_WHITE);
        draw_text("TRIANGLE IS DRAWN BELOW", 1134, 636, 2, C_ACCENT);
    } else {
        char status_text[48];
        snprintf(status_text, sizeof(status_text), "GPU TEST ERROR: %d", app->gpu_test_result);
        draw_text(status_text, 1134, 550, 2, C_RED);
        draw_text(apex_gnm_status_string((ApexGnmStatus)app->gpu_test_result),
                  1134, 606, 2, C_MUTED);
    }

    draw_card(376, 874, 1480, 108, C_PANEL, C_YELLOW);
    draw_text("REAL GNM TRIANGLE OUTPUT IS COMPOSITED OVER THE LIVE SOFTWARE UI.",
              410, 912, 2, C_WHITE);
    draw_text("ANDROID GUEST GRAPHICS API TRANSLATION IS A SEPARATE NEXT MILESTONE.",
              410, 950, 2, C_MUTED);
}

static int configure_orbisweb_download_path(void) {
    const char *settings_path = "/data/Wisp/settings.txt";
    const char *temporary_path = "/data/Wisp/settings.txt.apex-tmp";
    const char setting[] = "download_folder=/data/apks\n";
    char original[16384];
    char updated[sizeof(original) + sizeof(setting) + 2];
    size_t original_size = 0;
    size_t updated_size = 0;

    /* OrbisWeb reads this same settings file on startup. Keep every other preference,
       but force browser downloads into the folder that APEX scans automatically. */
    if (mkdir("/data/Wisp", 0777) != 0 && errno != EEXIST) return -1;
    if (mkdir("/data/apks", 0777) != 0 && errno != EEXIST) return -2;

    FILE *source = fopen(settings_path, "rb");
    if (source) {
        original_size = fread(original, 1, sizeof(original), source);
        int read_error = ferror(source);
        int close_error = fclose(source);
        if (read_error || close_error || original_size == sizeof(original)) return -3;
    } else if (errno != ENOENT) {
        return -4;
    }

    /* Remove previous download_folder entries so there is exactly one effective value. */
    size_t pos = 0;
    while (pos < original_size) {
        size_t end = pos;
        while (end < original_size && original[end] != '\n') ++end;
        if (end < original_size) ++end;
        if (strncmp(original + pos, "download_folder=", 16) != 0) {
            size_t length = end - pos;
            if (updated_size + length >= sizeof(updated)) return -5;
            memcpy(updated + updated_size, original + pos, length);
            updated_size += length;
        }
        pos = end;
    }
    if (updated_size && updated[updated_size - 1] != '\n')
        updated[updated_size++] = '\n';
    memcpy(updated + updated_size, setting, sizeof(setting) - 1);
    updated_size += sizeof(setting) - 1;

    FILE *destination = fopen(temporary_path, "wb");
    if (!destination) return -6;
    size_t written = fwrite(updated, 1, updated_size, destination);
    int close_result = fclose(destination);
    if (written != updated_size || close_result != 0 || rename(temporary_path, settings_path) != 0) {
        remove(temporary_path);
        return -7;
    }
    return 0;
}

static void launch_orbisweb(AppState *app, int user_id) {
    app->browser_launch_attempted = 1u;
    app->browser_settings_result = configure_orbisweb_download_path();
    app->browser_launch_result = -1;
    if (app->browser_settings_result != 0 || user_id < 0) return;

    /* OrbisWeb's released PS4 package uses title ID WISP00001. */
    ApexLncAppParam parameters;
    memset(&parameters, 0, sizeof(parameters));
    parameters.size = sizeof(parameters);
    parameters.user_id = (uint32_t)user_id;
    parameters.launch_flags = 0;
    app->browser_launch_result = apex_sceSystemServiceLaunchApp("WISP00001", NULL, &parameters);
}

static void draw_browser(const AppState *app) {
    draw_text("WEB BROWSER", 376, 154, 3, C_WHITE);
    draw_text("BROWSE THE WEB AND SAVE APK DOWNLOADS TO YOUR LIBRARY", 378, 200, 2, C_MUTED);

    /* This is the APEX browser hub. The current WebKit engine runs as OrbisWeb. */
    draw_card(376, 246, 1480, 112, C_PANEL2, C_PURPLE);
    fill_rect(404, 278, 52, 48, C_PANEL);
    draw_text("WEB", 414, 294, 2, C_ACCENT);
    draw_text("ORBISWEB", 486, 278, 2, C_WHITE);
    draw_text("PS4 WEBKIT BROWSER", 486, 318, 2, C_MUTED);
    draw_text("PRESS X TO OPEN", 1580, 294, 2, C_ACCENT);

    draw_card(376, 390, 920, 420, C_PANEL, C_ACCENT);
    draw_text("QUICK START", 412, 428, 2, C_WHITE);
    draw_text("1  OPEN ORBISWEB WITH X", 412, 500, 2, C_ACCENT);
    draw_text("2  VISIT A WEBSITE OR APK DOWNLOAD PAGE", 412, 558, 2, C_WHITE);
    draw_text("3  DOWNLOAD THE APK FILE", 412, 610, 2, C_WHITE);
    draw_text("4  RETURN TO APEX - IT WILL SCAN THE FILE", 412, 662, 2, C_WHITE);
    draw_text("THE BROWSER APP IS SEPARATE IN THIS BUILD.", 412, 752, 2, C_MUTED);

    draw_card(1320, 390, 536, 420, C_PANEL, C_PURPLE);
    draw_text("DOWNLOAD LOCATION", 1356, 428, 2, C_WHITE);
    draw_text("/DATA/APKS", 1356, 504, 3, C_ACCENT);
    draw_text("APK / XAPK FILES", 1356, 562, 2, C_MUTED);
    draw_text("APPEAR IN MY GAMES", 1356, 598, 2, C_MUTED);
    draw_text("AFTER DOWNLOAD COMPLETES.", 1356, 634, 2, C_MUTED);
    draw_text("NO EXTRA COPY STEP", 1356, 716, 2, C_GREEN);

    draw_card(376, 842, 1480, 122, C_PANEL, C_YELLOW);
    if (app->browser_launch_attempted && app->browser_settings_result != 0) {
        draw_text("DOWNLOAD FOLDER SETUP FAILED", 412, 878, 2, C_RED);
        draw_text("CHECK /DATA/WISP SETTINGS AND STORAGE PERMISSIONS", 412, 924, 2, C_MUTED);
    } else if (app->browser_launch_attempted && app->browser_launch_result < 0) {
        draw_text("ORBISWEB IS NOT INSTALLED OR DID NOT START", 412, 878, 2, C_YELLOW);
        draw_text("INSTALL ORBISWEB TITLE ID WISP00001 FIRST", 412, 924, 2, C_MUTED);
    } else if (app->browser_launch_attempted) {
        draw_text("BROWSER LAUNCH REQUEST SENT", 412, 878, 2, C_GREEN);
        draw_text("DOWNLOADS ARE CONFIGURED FOR /DATA/APKS", 412, 924, 2, C_MUTED);
    } else {
        draw_text("BROWSER READY", 412, 878, 2, C_ACCENT);
        draw_text("PRESS X TO OPEN ORBISWEB", 412, 924, 2, C_MUTED);
    }
}

static void draw_boot_notice(const AppState *app) {
    const char *title;
    const char *detail;
    Color accent = C_YELLOW;
    if (!app || !app->boot_attempted) return;

    if (app->boot_session.status == APEX_ANDROID_BOOT_BLOCKED_ART) {
        title = "ANDROID GAME CANNOT START YET";
        detail = "ART / DEX EXECUTION ENGINE IS NOT IMPLEMENTED.";
    } else if (app->boot_session.status == APEX_ANDROID_BOOT_BLOCKED_SPLITS) {
        title = "XAPK GAME CANNOT START YET";
        detail = "XAPK SPLIT INSTALLER IS NOT IMPLEMENTED.";
    } else if (app->boot_session.status == APEX_ANDROID_BOOT_OK) {
        title = "BOOT CHECK COMPLETED";
        detail = "PACKAGE PREPARATION FINISHED.";
        accent = C_GREEN;
    } else {
        title = "BOOT CHECK FAILED";
        detail = apex_android_boot_status_string(app->boot_session.status);
        accent = C_RED;
    }

    /* Large, high-contrast report replaces the unreadable one-line footer error. */
    fill_rect(350, 342, 1510, 390, C_BG);
    fill_rect(350, 342, 1510, 5, accent);
    fill_rect(350, 342, 5, 390, accent);
    fill_rect(1855, 342, 5, 390, accent);
    fill_rect(350, 727, 1510, 5, accent);
    draw_text("APEX BOOT REPORT", 410, 390, 2, C_ACCENT);
    draw_text(title, 410, 448, 4, C_WHITE);
    draw_text_limited(detail, 410, 540, 2, accent, 92);
    if (app->boot_session.status == APEX_ANDROID_BOOT_BLOCKED_ART) {
        draw_text("APK PACKAGE AND DEX CHECKS PASSED.", 410, 600, 2, C_WHITE);
        draw_text("THE ANDROID EXECUTION ENGINE IS THE MISSING PART.", 410, 638, 2, C_MUTED);
    } else if (app->boot_session.status == APEX_ANDROID_BOOT_BLOCKED_SPLITS) {
        draw_text("THE XAPK CONTAINER WAS RECOGNIZED.", 410, 600, 2, C_WHITE);
        draw_text("BASE / CONFIG SPLIT INSTALLATION IS STILL MISSING.", 410, 638, 2, C_MUTED);
    } else {
        draw_text("CHECK THE BOOT REPORT FOR THE REASON ABOVE.", 410, 610, 2, C_MUTED);
    }
    draw_text("PRESS CIRCLE OR MOVE TO ANOTHER GAME TO CLOSE", 410, 680, 2, C_ACCENT);
}

static void render(const AppState *app, int controller_connected) {
    clear_screen(C_BG);
    draw_header(controller_connected);
    draw_sidebar(app);
    if (app->page == 0) draw_overview(app, controller_connected);
    else if (app->page == 1) draw_library(app);
    else if (app->page == 2) draw_analyzer(app);
    else if (app->page == 3) draw_settings(app, controller_connected);
    else if (app->page == 4) draw_cpu_lab(app);
    else if (app->page == 5) draw_gpu_lab(app);
    else draw_browser(app);
    draw_footer();
    draw_boot_notice(app);
    if (app->fps_visible) {
        char fps_text[32];
        snprintf(fps_text, sizeof(fps_text), "FPS: %d", app->fps_value);
        fill_rect(1670, 126, 186, 48, C_PANEL2);
        fill_rect(1670, 126, 4, 48, C_ACCENT);
        draw_text(fps_text, 1690, 143, 2, C_ACCENT);
    }
}

static void update_fps_counter(AppState *app) {
    struct timeval now;
    if (!app || gettimeofday(&now, NULL) != 0) return;
    uint64_t now_us = (uint64_t)now.tv_sec * 1000000ull + (uint64_t)now.tv_usec;
    if (app->fps_window_start_us == 0) {
        app->fps_window_start_us = now_us;
        app->fps_window_frames = 0;
        return;
    }
    app->fps_window_frames++;
    uint64_t elapsed_us = now_us - app->fps_window_start_us;
    if (elapsed_us >= 500000ull) {
        app->fps_value = (int)(((uint64_t)app->fps_window_frames * 1000000ull + elapsed_us / 2ull) / elapsed_us);
        app->fps_window_frames = 0;
        app->fps_window_start_us = now_us;
    }
}

static void change_page(AppState *app, int delta) {
    app->page = (app->page + delta + PAGE_COUNT) % PAGE_COUNT;
    if (app->page != 1 && app->page != 2) app->scroll = 0;
    if (app->page == 0 && app->selected_package >= 6) {
        app->selected_package = 0;
        refresh_selected_runtime(app);
    }
}

static int should_repeat_button(uint32_t pressed, uint32_t buttons,
                                  uint32_t mask, int64_t frame_id, int interval) {
    if (pressed & mask) return 1;
    return (buttons & mask) && interval > 0 && (frame_id % interval) == 0;
}

static void move_selection_grid(AppState *app, int dx, int dy,
                                 int columns, int visible_limit) {
    int count, current, row, column, max_row, next;
    if (!app || app->package_count <= 0 || columns <= 0) return;
    count = app->package_count;
    if (visible_limit > 0 && count > visible_limit) count = visible_limit;
    current = app->selected_package;
    if (current < 0 || current >= count) current = 0;
    row = current / columns;
    column = current % columns;
    max_row = (count - 1) / columns;
    if (dx != 0) {
        column += dx;
        if (column < 0) column = 0;
        if (column >= columns) column = columns - 1;
    }
    if (dy != 0) {
        row += dy;
        if (row < 0) row = 0;
        if (row > max_row) row = max_row;
    }
    next = row * columns + column;
    if (next >= count) next = count - 1;
    if (next == app->selected_package) return;
    app->selected_package = next;
    if (visible_limit <= 0) {
        /* Keep the two-column library viewport aligned to complete rows. */
        if (app->selected_package < app->scroll)
            app->scroll = app->selected_package & ~1;
        else if (app->selected_package >= app->scroll + MAX_VISIBLE)
            app->scroll = (app->selected_package & ~1) - 4;
        if (app->scroll < 0) app->scroll = 0;
        app->scroll &= ~1;
    }
    refresh_selected_runtime(app);
}

static void boot_selected_package(AppState *app) {
    if (!app || app->package_count <= 0 ||
        app->selected_package < 0 ||
        app->selected_package >= app->package_count) return;
    (void)apex_android_boot_prepare(
        &app->boot_session, app->packages[app->selected_package].path);
    app->boot_attempted = 1u;
}

int main(void) {
    AppState app;
    (void)remove("/data/apex/boot.log");
    boot_log("main-enter", 0);
    memset(&app, 0, sizeof(app));
    app.page = 0;
    load_control_assignments(&app);
    snprintf(app.scan_message, sizeof(app.scan_message), "PRESS TRIANGLE TO INDEX APK / XAPK FILES");

    int user_id = -1;
    int user_service_ready = 0;
    int pad_ready = 0;
    int pad_handle = -1;

    OrbisUserServiceInitializeParams user_params;
    memset(&user_params, 0, sizeof(user_params));
    user_params.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    user_service_ready = (sceUserServiceInitialize(&user_params) == 0);
    boot_log("user-service-init", user_service_ready ? 0 : -1);
    if (user_service_ready) {
        int user_rc = sceUserServiceGetInitialUser(&user_id);
        boot_log("initial-user", user_rc);
    }

    pad_ready = (scePadInit() == 0);
    boot_log("pad-init", pad_ready ? 0 : -1);
    if (pad_ready && user_id >= 0)
        pad_handle = scePadOpen(user_id, ORBIS_PAD_PORT_TYPE_STANDARD, 0, NULL);

    int graphics_rc = init_graphics();
    boot_log("graphics-init", graphics_rc);
    if (graphics_rc != 0) {
        boot_log("main-exit-graphics-failure", graphics_rc);
        printf("APEX TransLayer: video init failed (%d)\n", graphics_rc);
        shutdown_graphics();
        if (pad_handle >= 0) scePadClose(pad_handle);
        if (user_service_ready) sceUserServiceTerminate();
        return 1;
    }

    /* Create and index /data/apks immediately when the emulator starts. */
    scan_packages(&app);
    boot_log("initial-package-scan-count", app.package_count);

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

        int pad_read_rc = -1;
        if (pad_handle >= 0)
            pad_read_rc = scePadReadState(pad_handle, &pad);

        if (pad_handle >= 0 && pad_read_rc >= 0 && pad.connected != 0) {
            connected = 1;
        } else if (pad_handle >= 0) {
            /* A disconnected or stale handle must not block later reconnects. */
            scePadClose(pad_handle);
            pad_handle = -1;
            previous_buttons = 0;
        }

        /* Re-index periodically so phone/FTP file transfers appear automatically. */
        if (frame_id > 1 && (frame_id % 180) == 0)
            scan_packages(&app);

        uint32_t buttons = connected ? pad.buttons : 0;
        uint32_t pressed = buttons & ~previous_buttons;
        previous_buttons = buttons;

        if (app.page == 3) {
            if (pressed & ORBIS_PAD_BUTTON_L1) app.settings_tab = (app.settings_tab + 2) % 3;
            if (pressed & ORBIS_PAD_BUTTON_R1) app.settings_tab = (app.settings_tab + 1) % 3;
            if (app.settings_tab == 0) {
                if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_UP, frame_id, 8))
                    app.settings_selected_action = (app.settings_selected_action + 11) % 12;
                if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_DOWN, frame_id, 8))
                    app.settings_selected_action = (app.settings_selected_action + 1) % 12;
                if (pressed & ORBIS_PAD_BUTTON_LEFT)
                    app.settings_selected_button = (app.settings_selected_button + 14) % 15;
                if (pressed & ORBIS_PAD_BUTTON_RIGHT)
                    app.settings_selected_button = (app.settings_selected_button + 1) % 15;
                if (pressed & ORBIS_PAD_BUTTON_CROSS) {
                    app.custom_button_map[app.settings_selected_action] =
                        (uint8_t)app.settings_selected_button;
                    app.controls_saved = 0;
                }
            }
        } else {
            /* Main workspace tabs are changed only with L1 / R1. */
            if (pressed & ORBIS_PAD_BUTTON_L1) change_page(&app, -1);
            if (pressed & ORBIS_PAD_BUTTON_R1) change_page(&app, 1);
        }
        if (pressed & ORBIS_PAD_BUTTON_L3) app.fps_visible = (uint8_t)!app.fps_visible;
        if (app.page == 0) {
            if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_LEFT, frame_id, 8))
                move_selection_grid(&app, -1, 0, 3, 6);
            if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_RIGHT, frame_id, 8))
                move_selection_grid(&app, 1, 0, 3, 6);
            if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_UP, frame_id, 8))
                move_selection_grid(&app, 0, -1, 3, 6);
            if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_DOWN, frame_id, 8))
                move_selection_grid(&app, 0, 1, 3, 6);
        } else if (app.page == 1) {
            if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_LEFT, frame_id, 8))
                move_selection_grid(&app, -1, 0, 2, 0);
            if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_RIGHT, frame_id, 8))
                move_selection_grid(&app, 1, 0, 2, 0);
            if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_UP, frame_id, 8))
                move_selection_grid(&app, 0, -1, 2, 0);
            if (should_repeat_button(pressed, buttons, ORBIS_PAD_BUTTON_DOWN, frame_id, 8))
                move_selection_grid(&app, 0, 1, 2, 0);
        }
        if (pressed & ORBIS_PAD_BUTTON_OPTIONS) {
            if (app.page == 3) save_control_assignments(&app);
            else scan_packages(&app);
        }
        if ((pressed & ORBIS_PAD_BUTTON_TRIANGLE) && app.page != 3)
            scan_packages(&app);
        if (pressed & ORBIS_PAD_BUTTON_CIRCLE) { app.page = 0; app.boot_attempted = 0u; }
        if ((pressed & ORBIS_PAD_BUTTON_SQUARE) && app.page == 2)
            boot_selected_package(&app);

        if (pressed & ORBIS_PAD_BUTTON_CROSS) {
            if (app.page == 0 || app.page == 1) {
                if (app.package_count > 0)
                    boot_selected_package(&app);
                else if (app.page == 0)
                    app.page = 1;
            } else if (app.page == 4) run_jit_self_test(&app);
            else if (app.page == 5) run_gnm_gpu_smoke(&app);
            else if (app.page == 6) launch_orbisweb(&app, user_id);
        }

        update_fps_counter(&app);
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
    boot_log("main-exit", 0);
    return 0;
}
