#include "apex_apk_icon.h"
#include "android_zip.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#define ICON_FILE_LIMIT (2u * 1024u * 1024u)
#define PNG_DIMENSION_LIMIT 1024u

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}
static int contains_ci(const char *s, const char *needle) {
    size_t n = strlen(needle);
    if (!s || !needle || !n) return 0;
    for (; *s; ++s) {
        size_t i;
        for (i = 0; i < n; ++i) {
            if (!s[i] || tolower((unsigned char)s[i]) !=
                         tolower((unsigned char)needle[i])) break;
        }
        if (i == n) return 1;
    }
    return 0;
}
static int png_decode_64(const uint8_t *data, size_t size,
                         uint32_t out[APEX_APK_ICON_SIZE * APEX_APK_ICON_SIZE]) {
    static const uint8_t signature[8] = {137,80,78,71,13,10,26,10};
    uint32_t width = 0, height = 0;
    uint8_t bit_depth = 0, color_type = 0, interlace = 0;
    uint8_t palette[768], alpha[256];
    size_t palette_count = 0, alpha_count = 0;
    uint8_t *compressed = NULL, *raw = NULL, *pixels = NULL;
    size_t compressed_size = 0, compressed_capacity = 0;
    size_t channels, stride, raw_size, y, x;
    uLongf inflated_size;
    int seen_ihdr = 0, seen_iend = 0, ok = 0;
    if (!data || size < 8 || memcmp(data, signature, 8)) return 0;
    memset(alpha, 255, sizeof(alpha));
    for (size_t pos = 8; pos + 12 <= size;) {
        uint32_t chunk_size = be32(data + pos);
        const uint8_t *type = data + pos + 4;
        const uint8_t *chunk = data + pos + 8;
        if ((uint64_t)pos + 12u + chunk_size > size) goto done;
        if (!memcmp(type, "IHDR", 4)) {
            if (chunk_size != 13 || seen_ihdr) goto done;
            width = be32(chunk); height = be32(chunk + 4);
            bit_depth = chunk[8]; color_type = chunk[9];
            interlace = chunk[12]; seen_ihdr = 1;
            if (!width || !height || width > PNG_DIMENSION_LIMIT ||
                height > PNG_DIMENSION_LIMIT || bit_depth != 8 || interlace != 0)
                goto done;
        } else if (!memcmp(type, "PLTE", 4)) {
            if (chunk_size == 0 || chunk_size > sizeof(palette) || chunk_size % 3) goto done;
            memcpy(palette, chunk, chunk_size); palette_count = chunk_size / 3;
        } else if (!memcmp(type, "tRNS", 4) && color_type == 3) {
            if (chunk_size > sizeof(alpha)) goto done;
            memcpy(alpha, chunk, chunk_size); alpha_count = chunk_size;
        } else if (!memcmp(type, "IDAT", 4)) {
            if (chunk_size > ICON_FILE_LIMIT || compressed_size > ICON_FILE_LIMIT - chunk_size) goto done;
            size_t needed = compressed_size + chunk_size;
            if (needed > compressed_capacity) {
                size_t next = compressed_capacity ? compressed_capacity : 4096;
                while (next < needed) next *= 2;
                uint8_t *grown = (uint8_t *)realloc(compressed, next);
                if (!grown) goto done;
                compressed = grown; compressed_capacity = next;
            }
            memcpy(compressed + compressed_size, chunk, chunk_size);
            compressed_size = needed;
        } else if (!memcmp(type, "IEND", 4)) {
            seen_iend = 1; break;
        }
        pos += 12u + chunk_size;
    }
    if (!seen_ihdr || !seen_iend || !compressed_size) goto done;
    if (color_type == 6) channels = 4;
    else if (color_type == 2) channels = 3;
    else if (color_type == 0) channels = 1;
    else if (color_type == 4) channels = 2;
    else if (color_type == 3 && palette_count) channels = 1;
    else goto done;
    if ((uint64_t)width * channels > SIZE_MAX) goto done;
    stride = (size_t)width * channels;
    if ((uint64_t)(stride + 1u) * height > SIZE_MAX) goto done;
    raw_size = (stride + 1u) * height;
    raw = (uint8_t *)malloc(raw_size);
    pixels = (uint8_t *)malloc(stride * height);
    if (!raw || !pixels) goto done;
    inflated_size = (uLongf)raw_size;
    if (uncompress(raw, &inflated_size, compressed, (uLong)compressed_size) != Z_OK ||
        inflated_size != raw_size) goto done;
    for (y = 0; y < height; ++y) {
        const uint8_t *src = raw + y * (stride + 1u) + 1u;
        uint8_t filter = raw[y * (stride + 1u)];
        uint8_t *dst = pixels + y * stride;
        const uint8_t *prev = y ? pixels + (y - 1u) * stride : NULL;
        if (filter > 4) goto done;
        for (x = 0; x < stride; ++x) {
            unsigned a = x >= channels ? dst[x - channels] : 0;
            unsigned b = prev ? prev[x] : 0;
            unsigned c = (prev && x >= channels) ? prev[x - channels] : 0;
            unsigned predictor = 0;
            if (filter == 1) predictor = a;
            else if (filter == 2) predictor = b;
            else if (filter == 3) predictor = (a + b) / 2u;
            else if (filter == 4) {
                int p = (int)a + (int)b - (int)c;
                int pa = abs(p - (int)a), pb = abs(p - (int)b), pc = abs(p - (int)c);
                predictor = pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
            }
            dst[x] = (uint8_t)(src[x] + predictor);
        }
    }
    for (y = 0; y < APEX_APK_ICON_SIZE; ++y) {
        uint32_t sy = (uint32_t)((y * height) / APEX_APK_ICON_SIZE);
        if (sy >= height) sy = height - 1u;
        for (x = 0; x < APEX_APK_ICON_SIZE; ++x) {
            uint32_t sx = (uint32_t)((x * width) / APEX_APK_ICON_SIZE);
            const uint8_t *p;
            uint8_t r, g, b, a = 255;
            if (sx >= width) sx = width - 1u;
            p = pixels + (size_t)sy * stride + (size_t)sx * channels;
            if (color_type == 6) { r=p[0]; g=p[1]; b=p[2]; a=p[3]; }
            else if (color_type == 2) { r=p[0]; g=p[1]; b=p[2]; }
            else if (color_type == 0) { r=g=b=p[0]; }
            else if (color_type == 4) { r=g=b=p[0]; a=p[1]; }
            else {
                uint8_t index=p[0];
                if (index >= palette_count) goto done;
                r=palette[index*3u]; g=palette[index*3u+1u]; b=palette[index*3u+2u];
                if (index < alpha_count) a=alpha[index];
            }
            /* Composite transparent launcher artwork over the APEX dark tile. */
            r = (uint8_t)(((unsigned)r * a + 17u * (255u - a)) / 255u);
            g = (uint8_t)(((unsigned)g * a + 27u * (255u - a)) / 255u);
            b = (uint8_t)(((unsigned)b * a + 43u * (255u - a)) / 255u);
            out[y * APEX_APK_ICON_SIZE + x] =
                0xff000000u | ((uint32_t)b << 16) | ((uint32_t)g << 8) |
                (uint32_t)r;
        }
    }
    ok = 1;
done:
    free(compressed); free(raw); free(pixels);
    return ok;
}

static int icon_score(const char *name) {
    int score = 0;
    if (!name || !contains_ci(name, ".png")) return -1;
    if (contains_ci(name, "ic_launcher")) score += 100;
    if (contains_ci(name, "app_icon")) score += 90;
    if (contains_ci(name, "launcher_icon")) score += 85;
    if (contains_ci(name, "/icon")) score += 40;
    if (contains_ci(name, "mipmap")) score += 25;
    if (contains_ci(name, "drawable")) score += 10;
    if (contains_ci(name, "xxxhdpi")) score += 8;
    else if (contains_ci(name, "xxhdpi")) score += 7;
    else if (contains_ci(name, "xhdpi")) score += 6;
    else if (contains_ci(name, "hdpi")) score += 5;
    if (score == 0) return -1;
    return score;
}

int apex_apk_icon_load(const char *apk_path,
                       uint32_t out_rgba[APEX_APK_ICON_SIZE * APEX_APK_ICON_SIZE]) {
    ApexZipArchive *archive = NULL;
    uint32_t count = 0, best_index = UINT32_MAX;
    int best_score = -1, found = 0;
    if (!apk_path || !out_rgba) return 0;
    if (apex_zip_archive_open(apk_path, &archive) != APEX_ZIP_OK) return 0;
    if (apex_zip_archive_entry_count(archive, &count) != APEX_ZIP_OK) {
        apex_zip_archive_close(archive); return 0;
    }
    /* Launcher resources are normally near the start of APK ZIP directories.
       Bound the search so large game archives do not stall the UI. */
    for (uint32_t i = 0; i < count && i < 512u; ++i) {
        ApexZipEntryInfo info;
        if (apex_zip_archive_entry_info(archive, i, &info) != APEX_ZIP_OK ||
            info.is_directory || info.uncompressed_size > ICON_FILE_LIMIT) continue;
        int score = icon_score(info.name);
        if (score > best_score) { best_score = score; best_index = i; }
    }
    if (best_index != UINT32_MAX) {
        ApexZipEntryInfo info;
        if (apex_zip_archive_entry_info(archive, best_index, &info) == APEX_ZIP_OK) {
            ApexZipReader *reader = NULL;
            if (apex_zip_entry_open(archive, info.name, &reader, NULL) == APEX_ZIP_OK) {
                uint8_t *bytes = (uint8_t *)malloc((size_t)info.uncompressed_size);
                if (bytes) {
                    size_t total = 0;
                    while (total < info.uncompressed_size) {
                        size_t got = 0;
                        ApexZipStatus st = apex_zip_reader_read(
                            reader, bytes + total,
                            (size_t)info.uncompressed_size - total, &got);
                        if (st != APEX_ZIP_OK || got == 0) break;
                        total += got;
                    }
                    if (total == info.uncompressed_size)
                        found = png_decode_64(bytes, total, out_rgba);
                    free(bytes);
                }
                (void)apex_zip_reader_close(reader);
            }
        }
    }
    apex_zip_archive_close(archive);
    return found;
}
