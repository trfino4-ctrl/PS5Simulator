#include "android_zip.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#define EOCD_SIG UINT32_C(0x06054b50)
#define CENTRAL_SIG UINT32_C(0x02014b50)
#define LOCAL_SIG UINT32_C(0x04034b50)
#define DESCRIPTOR_SIG UINT32_C(0x08074b50)
#define EOCD_MIN 22u
#define EOCD_TAIL_MAX 65557u
#define CENTRAL_FIXED 46u
#define LOCAL_FIXED 30u
#define INPUT_CAP 4096u
#define FLAG_ENCRYPTED UINT16_C(0x0001)
#define FLAG_STRONG_ENCRYPTION UINT16_C(0x0040)
#define FLAG_MASKED_HEADER UINT16_C(0x2000)
struct ApexZipArchive {
    char path[APEX_ZIP_ARCHIVE_PATH_CAPACITY];
    uint64_t size, central_offset, central_size;
    uint16_t entries;
};
struct ApexZipReader {
    FILE *file;
    char archive_path[APEX_ZIP_ARCHIVE_PATH_CAPACITY];
    char entry_name[APEX_ZIP_ENTRY_NAME_CAPACITY];
    uint16_t method;
    uint32_t expected_crc;
    uint64_t compressed_left, expected_size, produced;
    uLong crc;
    uint8_t input[INPUT_CAP];
    z_stream stream;
    int inflate_ready, verified, failed;
};
static uint16_t u16(const uint8_t *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int span_ok(uint64_t total, uint64_t off, uint64_t len) {
    return off <= total && len <= total - off;
}
static int read_at(FILE *f, uint64_t size, uint64_t off, void *dst, size_t n) {
    if (!f || !dst || !span_ok(size, off, n) || off > LONG_MAX) return 0;
    if (fseek(f, (long)off, SEEK_SET) != 0) return 0;
    return fread(dst, 1, n, f) == n;
}
static int safe_name(const char *s, size_t *len) {
    size_t n, start = 0, i;
    if (!s || !len) return 0;
    n = strlen(s);
    if (!n || n >= APEX_ZIP_ENTRY_NAME_CAPACITY || s[0] == '/' || s[n-1] == '/') return 0;
    for (i = 0; i <= n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\\' || c == ':' || (c && c < 0x20)) return 0;
        if (c == '/' || c == 0) {
            size_t k = i - start;
            if (!k || (k == 1 && s[start] == '.') ||
                (k == 2 && s[start] == '.' && s[start+1] == '.')) return 0;
            start = i + 1;
        }
    }
    *len = n;
    return 1;
}
static ApexZipStatus locate_eocd(FILE *f, uint64_t size, ApexZipArchive *a) {
    uint64_t tail_len, tail_off, absolute;
    uint8_t *tail;
    long i, found = -1;
    uint16_t disk, cd_disk, disk_entries, entries, comment_len;
    uint32_t cd_size, cd_off;
    if (size < EOCD_MIN) return APEX_ZIP_ERR_CORRUPT;
    tail_len = size < EOCD_TAIL_MAX ? size : EOCD_TAIL_MAX;
    tail_off = size - tail_len;
    tail = (uint8_t *)malloc((size_t)tail_len);
    if (!tail) return APEX_ZIP_ERR_MEMORY;
    if (!read_at(f, size, tail_off, tail, (size_t)tail_len)) {
        free(tail); return APEX_ZIP_ERR_IO;
    }
    for (i = (long)tail_len - EOCD_MIN; i >= 0; --i) {
        if (u32(tail + i) == EOCD_SIG) {
            comment_len = u16(tail + i + 20);
            if ((uint64_t)i + EOCD_MIN + comment_len == tail_len) { found = i; break; }
        }
    }
    if (found < 0) { free(tail); return APEX_ZIP_ERR_CORRUPT; }
    disk = u16(tail + found + 4); cd_disk = u16(tail + found + 6);
    disk_entries = u16(tail + found + 8); entries = u16(tail + found + 10);
    cd_size = u32(tail + found + 12); cd_off = u32(tail + found + 16);
    absolute = tail_off + (uint64_t)found;
    free(tail);
    if (disk || cd_disk || disk_entries != entries) return APEX_ZIP_ERR_UNSUPPORTED;
    if (entries == UINT16_MAX || cd_size == UINT32_MAX || cd_off == UINT32_MAX)
        return APEX_ZIP_ERR_UNSUPPORTED;
    if (!span_ok(size, cd_off, cd_size) || (uint64_t)cd_off + cd_size > absolute)
        return APEX_ZIP_ERR_CORRUPT;
    a->central_offset = cd_off; a->central_size = cd_size; a->entries = entries;
    return APEX_ZIP_OK;
}
ApexZipStatus apex_zip_archive_open(const char *path, ApexZipArchive **out) {
    FILE *f;
    long end;
    size_t n;
    ApexZipArchive *a;
    ApexZipStatus st;
    if (out) *out = NULL;
    if (!path || !out) return APEX_ZIP_ERR_ARGUMENT;
    n = strlen(path);
    if (!n || n >= APEX_ZIP_ARCHIVE_PATH_CAPACITY) return APEX_ZIP_ERR_LIMIT;
    f = fopen(path, "rb");
    if (!f) return APEX_ZIP_ERR_IO;
    if (fseek(f, 0, SEEK_END) || (end = ftell(f)) < 0) { fclose(f); return APEX_ZIP_ERR_IO; }
    if ((uint64_t)end > UINT32_MAX) { fclose(f); return APEX_ZIP_ERR_UNSUPPORTED; }
    a = (ApexZipArchive *)calloc(1, sizeof(*a));
    if (!a) { fclose(f); return APEX_ZIP_ERR_MEMORY; }
    st = locate_eocd(f, (uint64_t)end, a);
    fclose(f);
    if (st != APEX_ZIP_OK) { free(a); return st; }
    memcpy(a->path, path, n + 1); a->size = (uint64_t)end; *out = a;
    return APEX_ZIP_OK;
}
void apex_zip_archive_close(ApexZipArchive *a) { free(a); }

static int safe_listing_name(const uint8_t *raw, size_t length,
                             int *is_directory) {
    size_t i, component = 0u, checked = length;
    int directory;
    if (raw == NULL || is_directory == NULL || length == 0u ||
        length >= APEX_ZIP_ENTRY_NAME_CAPACITY || raw[0] == '/') return 0;
    directory = raw[length - 1u] == '/';
    if (directory) {
        if (length == 1u) return 0;
        checked = length - 1u;
    }
    for (i = 0u; i < checked; ++i) {
        unsigned char ch = raw[i];
        if (ch == '\\\\' || ch == ':' || ch == 0u || ch < 0x20u)
            return 0;
        if (ch == '/') {
            size_t part = i - component;
            if (part == 0u ||
                (part == 1u && raw[component] == '.') ||
                (part == 2u && raw[component] == '.' &&
                 raw[component + 1u] == '.')) return 0;
            component = i + 1u;
        }
    }
    if (component > checked) return 0;
    if (component == checked) {
        if (!directory) return 0;
    } else {
        size_t part = checked - component;
        if ((part == 1u && raw[component] == '.') ||
            (part == 2u && raw[component] == '.' &&
             raw[component + 1u] == '.')) return 0;
    }
    *is_directory = directory;
    return 1;
}

ApexZipStatus apex_zip_archive_entry_count(ApexZipArchive *a,
    uint32_t *out_count) {
    if (out_count != NULL) *out_count = 0u;
    if (a == NULL || out_count == NULL) return APEX_ZIP_ERR_ARGUMENT;
    *out_count = a->entries;
    return APEX_ZIP_OK;
}

ApexZipStatus apex_zip_archive_entry_info(ApexZipArchive *a,
    uint32_t index, ApexZipEntryInfo *out_info) {
    FILE *f;
    uint64_t cursor = 0u;
    uint32_t i;
    ApexZipStatus result = APEX_ZIP_ERR_NOT_FOUND;
    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (a == NULL || out_info == NULL) return APEX_ZIP_ERR_ARGUMENT;
    if (index >= a->entries) return APEX_ZIP_ERR_NOT_FOUND;
    f = fopen(a->path, "rb");
    if (f == NULL) return APEX_ZIP_ERR_IO;
    for (i = 0u; i <= index; ++i) {
        uint8_t h[CENTRAL_FIXED];
        uint8_t name[APEX_ZIP_ENTRY_NAME_CAPACITY];
        uint16_t name_length, extra_length, comment_length;
        uint64_t record_size;
        if (!span_ok(a->central_size, cursor, sizeof(h)) ||
            !read_at(f, a->size, a->central_offset + cursor, h, sizeof(h)) ||
            u32(h) != CENTRAL_SIG) {
            result = APEX_ZIP_ERR_CORRUPT;
            break;
        }
        name_length = u16(h + 28);
        extra_length = u16(h + 30);
        comment_length = u16(h + 32);
        record_size = CENTRAL_FIXED + (uint64_t)name_length +
                      extra_length + comment_length;
        if (!span_ok(a->central_size, cursor, record_size)) {
            result = APEX_ZIP_ERR_CORRUPT;
            break;
        }
        if (i == index) {
            uint16_t flags = u16(h + 8);
            uint16_t method = u16(h + 10);
            uint16_t disk = u16(h + 34);
            uint32_t compressed = u32(h + 20);
            uint32_t uncompressed = u32(h + 24);
            uint32_t local_offset = u32(h + 42);
            int is_directory = 0;
            if (name_length == 0u ||
                name_length >= APEX_ZIP_ENTRY_NAME_CAPACITY ||
                !read_at(f, a->size, a->central_offset + cursor +
                         CENTRAL_FIXED, name, name_length) ||
                !safe_listing_name(name, name_length, &is_directory)) {
                result = APEX_ZIP_ERR_PATH;
                break;
            }
            if ((flags & (FLAG_ENCRYPTED | FLAG_STRONG_ENCRYPTION |
                          FLAG_MASKED_HEADER)) != 0u || disk != 0u ||
                compressed == UINT32_MAX || uncompressed == UINT32_MAX ||
                local_offset == UINT32_MAX) {
                result = APEX_ZIP_ERR_UNSUPPORTED;
                break;
            }
            if (method != 0u && method != 8u) {
                result = APEX_ZIP_ERR_UNSUPPORTED;
                break;
            }
            if (is_directory && (compressed != 0u || uncompressed != 0u)) {
                result = APEX_ZIP_ERR_CORRUPT;
                break;
            }
            memcpy(out_info->name, name, name_length);
            out_info->name[name_length] = '\\0';
            out_info->compression_method = method;
            out_info->general_purpose_flags = flags;
            out_info->crc32 = u32(h + 16);
            out_info->compressed_size = compressed;
            out_info->uncompressed_size = uncompressed;
            out_info->is_directory = (uint8_t)is_directory;
            result = APEX_ZIP_OK;
            break;
        }
        cursor += record_size;
    }
    fclose(f);
    return result;
}
static ApexZipStatus inspect(ApexZipArchive *a, FILE *f, const char *wanted,
    size_t wanted_len, uint64_t *data_off, ApexZipEntryInfo *info) {
    uint64_t cursor = 0;
    uint32_t i;
    int found = 0;
    for (i = 0; i < a->entries; ++i) {
        uint8_t h[CENTRAL_FIXED], name[APEX_ZIP_ENTRY_NAME_CAPACITY];
        uint16_t nl, el, cl;
        uint64_t rec;
        int match = 0;
        if (!span_ok(a->central_size, cursor, sizeof(h)) ||
            !read_at(f, a->size, a->central_offset + cursor, h, sizeof(h)) ||
            u32(h) != CENTRAL_SIG) return APEX_ZIP_ERR_CORRUPT;
        nl = u16(h + 28); el = u16(h + 30); cl = u16(h + 32);
        rec = CENTRAL_FIXED + (uint64_t)nl + el + cl;
        if (!span_ok(a->central_size, cursor, rec)) return APEX_ZIP_ERR_CORRUPT;
        if (nl == wanted_len && nl < sizeof(name)) {
            if (!read_at(f, a->size, a->central_offset + cursor + CENTRAL_FIXED, name, nl))
                return APEX_ZIP_ERR_IO;
            match = memcmp(name, wanted, wanted_len) == 0;
        }
        if (match) {
            uint16_t flags = u16(h + 8), method = u16(h + 10), disk = u16(h + 34);
            uint32_t crc = u32(h + 16), cs = u32(h + 20), us = u32(h + 24), lo = u32(h + 42);
            uint8_t lh[LOCAL_FIXED], lname[APEX_ZIP_ENTRY_NAME_CAPACITY];
            uint16_t lnl, lel;
            uint64_t off, end;
            if (found) return APEX_ZIP_ERR_CORRUPT;
            if ((flags & (FLAG_ENCRYPTED | FLAG_STRONG_ENCRYPTION | FLAG_MASKED_HEADER)) || disk)
                return APEX_ZIP_ERR_UNSUPPORTED;
            if (method != 0 && method != 8) return APEX_ZIP_ERR_UNSUPPORTED;
            if (cs == UINT32_MAX || us == UINT32_MAX || lo == UINT32_MAX)
                return APEX_ZIP_ERR_UNSUPPORTED;
            if (method == 0 && cs != us) return APEX_ZIP_ERR_CORRUPT;
            if (!read_at(f, a->size, lo, lh, sizeof(lh)) || u32(lh) != LOCAL_SIG ||
                u16(lh + 6) != flags || u16(lh + 8) != method) return APEX_ZIP_ERR_CORRUPT;
            lnl = u16(lh + 26); lel = u16(lh + 28);
            if (lnl != nl || !lnl || lnl >= sizeof(lname) ||
                !read_at(f, a->size, (uint64_t)lo + LOCAL_FIXED, lname, lnl) ||
                memcmp(lname, wanted, wanted_len)) return APEX_ZIP_ERR_CORRUPT;
            if (!(flags & 8u)) {
                if (u32(lh+14) != crc || u32(lh+18) != cs || u32(lh+22) != us)
                    return APEX_ZIP_ERR_CORRUPT;
            } else if ((u32(lh+14) && u32(lh+14) != crc) ||
                (u32(lh+18) && u32(lh+18) != cs) || (u32(lh+22) && u32(lh+22) != us))
                return APEX_ZIP_ERR_CORRUPT;
            off = (uint64_t)lo + LOCAL_FIXED + lnl + lel;
            if (!span_ok(a->size, off, cs)) return APEX_ZIP_ERR_CORRUPT;
            end = off + cs;
            if (end > a->central_offset) return APEX_ZIP_ERR_CORRUPT;
            if (flags & 8u) {
                uint8_t descriptor[16];
                uint32_t descriptor_crc, descriptor_cs, descriptor_us;
                if (!span_ok(a->size, end, 12u) || end + 12u > a->central_offset ||
                    !read_at(f, a->size, end, descriptor, 12u))
                    return APEX_ZIP_ERR_CORRUPT;
                if (u32(descriptor) == DESCRIPTOR_SIG) {
                    if (!span_ok(a->size, end, 16u) || end + 16u > a->central_offset ||
                        !read_at(f, a->size, end, descriptor, 16u))
                        return APEX_ZIP_ERR_CORRUPT;
                    descriptor_crc = u32(descriptor + 4);
                    descriptor_cs = u32(descriptor + 8);
                    descriptor_us = u32(descriptor + 12);
                } else {
                    descriptor_crc = u32(descriptor);
                    descriptor_cs = u32(descriptor + 4);
                    descriptor_us = u32(descriptor + 8);
                }
                if (descriptor_crc != crc || descriptor_cs != cs || descriptor_us != us)
                    return APEX_ZIP_ERR_CORRUPT;
            }
            memset(info, 0, sizeof(*info));
            memcpy(info->name, wanted, wanted_len); info->name[wanted_len] = 0;
            info->compression_method = method; info->general_purpose_flags = flags;
            info->crc32 = crc; info->compressed_size = cs; info->uncompressed_size = us;
            *data_off = off; found = 1;
        }
        cursor += rec;
    }
    if (cursor != a->central_size) return APEX_ZIP_ERR_CORRUPT;
    return found ? APEX_ZIP_OK : APEX_ZIP_ERR_NOT_FOUND;
}
ApexZipStatus apex_zip_entry_open(ApexZipArchive *a, const char *name,
    ApexZipReader **out, ApexZipEntryInfo *out_info) {
    FILE *idx, *f;
    size_t nl;
    uint64_t off = 0;
    ApexZipEntryInfo info;
    ApexZipReader *r;
    ApexZipStatus st;
    if (out) *out = NULL;
    if (!a || !name || !out) return APEX_ZIP_ERR_ARGUMENT;
    if (!safe_name(name, &nl)) return APEX_ZIP_ERR_PATH;
    idx = fopen(a->path, "rb"); if (!idx) return APEX_ZIP_ERR_IO;
    st = inspect(a, idx, name, nl, &off, &info); fclose(idx);
    if (st != APEX_ZIP_OK) return st;
    f = fopen(a->path, "rb"); if (!f) return APEX_ZIP_ERR_IO;
    if (off > LONG_MAX || fseek(f, (long)off, SEEK_SET)) { fclose(f); return APEX_ZIP_ERR_IO; }
    r = (ApexZipReader *)calloc(1, sizeof(*r));
    if (!r) { fclose(f); return APEX_ZIP_ERR_MEMORY; }
    r->file = f;
    memcpy(r->archive_path, a->path, strlen(a->path) + 1u);
    memcpy(r->entry_name, name, nl + 1u);
    r->method = info.compression_method; r->expected_crc = info.crc32;
    r->compressed_left = info.compressed_size; r->expected_size = info.uncompressed_size;
    r->crc = crc32(0L, Z_NULL, 0);
    if (r->method == 8) {
        memset(&r->stream, 0, sizeof(r->stream));
        if (inflateInit2(&r->stream, -MAX_WBITS) != Z_OK) {
            fclose(f); free(r); return APEX_ZIP_ERR_MEMORY;
        }
        r->inflate_ready = 1;
    }
    if (out_info) *out_info = info;
    *out = r;
    return APEX_ZIP_OK;
}
static ApexZipStatus verify_end(ApexZipReader *r) {
    if (r->produced != r->expected_size) { r->failed = 1; return APEX_ZIP_ERR_CORRUPT; }
    if ((uint32_t)r->crc != r->expected_crc) { r->failed = 1; return APEX_ZIP_ERR_CHECKSUM; }
    r->verified = 1; return APEX_ZIP_OK;
}
ApexZipStatus apex_zip_reader_read(ApexZipReader *r, void *buffer,
    size_t capacity, size_t *out_read) {
    size_t total = 0;
    if (out_read) *out_read = 0;
    if (!r || !out_read || (capacity && !buffer)) return APEX_ZIP_ERR_ARGUMENT;
    if (r->failed) return APEX_ZIP_ERR_CORRUPT;
    if (r->verified || !capacity) return APEX_ZIP_OK;
    if (!r->method) {
        uint64_t remain = r->expected_size - r->produced;
        size_t n = capacity < remain ? capacity : (size_t)remain;
        size_t got;
        if (!n) return verify_end(r);
        got = fread(buffer, 1, n, r->file);
        if (got != n) { r->failed = 1; return APEX_ZIP_ERR_IO; }
        r->crc = crc32(r->crc, (const Bytef *)buffer, (uInt)got);
        r->produced += got; *out_read = got;
        return r->produced == r->expected_size ? verify_end(r) : APEX_ZIP_OK;
    }
    if (capacity > UINT_MAX) capacity = UINT_MAX;
    while (total < capacity || r->produced == r->expected_size) {
        int probe = r->produced == r->expected_size;
        uint8_t extra = 0;
        uInt before_in, before_out;
        int z;
        size_t made;
        if (!r->stream.avail_in && r->compressed_left) {
            size_t n = r->compressed_left > INPUT_CAP ? INPUT_CAP : (size_t)r->compressed_left;
            size_t got = fread(r->input, 1, n, r->file);
            if (got != n) { r->failed = 1; *out_read = total; return APEX_ZIP_ERR_IO; }
            r->compressed_left -= got; r->stream.next_in = r->input; r->stream.avail_in = (uInt)got;
        }
        if (probe) { r->stream.next_out = &extra; r->stream.avail_out = 1; }
        else { r->stream.next_out = (Bytef *)buffer + total; r->stream.avail_out = (uInt)(capacity-total); }
        before_in = r->stream.avail_in; before_out = r->stream.avail_out;
        z = inflate(&r->stream, Z_NO_FLUSH); made = before_out - r->stream.avail_out;
        if (probe && made) { r->failed = 1; *out_read = total; return APEX_ZIP_ERR_CORRUPT; }
        if (made) {
            if ((uint64_t)made > r->expected_size-r->produced) {
                r->failed = 1; *out_read = total; return APEX_ZIP_ERR_CORRUPT;
            }
            r->crc = crc32(r->crc, (const Bytef *)((uint8_t *)buffer+total), (uInt)made);
            r->produced += made; total += made;
        }
        if (z == Z_STREAM_END) {
            *out_read = total;
            if (r->compressed_left || r->stream.avail_in) { r->failed = 1; return APEX_ZIP_ERR_CORRUPT; }
            return verify_end(r);
        }
        if (z != Z_OK && z != Z_BUF_ERROR) { r->failed = 1; *out_read = total; return APEX_ZIP_ERR_CORRUPT; }
        if (before_in == r->stream.avail_in && !made) {
            if (!r->stream.avail_in && r->compressed_left) continue;
            r->failed = 1; *out_read = total; return APEX_ZIP_ERR_CORRUPT;
        }
        if (!probe && total >= capacity) break;
    }
    *out_read = total; return APEX_ZIP_OK;
}
ApexZipStatus apex_zip_reader_seek(ApexZipReader **reader_ptr, uint64_t position) {
    ApexZipReader *old_reader, *replacement = NULL;
    ApexZipArchive *archive = NULL;
    ApexZipStatus status;
    uint8_t scratch[4096];
    uint64_t skipped = 0u;
    if (reader_ptr == NULL || *reader_ptr == NULL) return APEX_ZIP_ERR_ARGUMENT;
    old_reader = *reader_ptr;
    if (position > old_reader->expected_size) return APEX_ZIP_ERR_RANGE;
    if (old_reader->failed) return APEX_ZIP_ERR_CORRUPT;
    status = apex_zip_archive_open(old_reader->archive_path, &archive);
    if (status != APEX_ZIP_OK) return status;
    status = apex_zip_entry_open(archive, old_reader->entry_name, &replacement, NULL);
    apex_zip_archive_close(archive);
    if (status != APEX_ZIP_OK) return status;
    while (skipped < position) {
        size_t request = (position - skipped) > sizeof(scratch) ?
                         sizeof(scratch) : (size_t)(position - skipped);
        size_t got = 0u;
        status = apex_zip_reader_read(replacement, scratch, request, &got);
        skipped += got;
        if (status != APEX_ZIP_OK || got == 0u) {
            (void)apex_zip_reader_close(replacement);
            return status == APEX_ZIP_OK ? APEX_ZIP_ERR_CORRUPT : status;
        }
    }
    /* Seeking exactly to EOF also forces the final DEFLATE and CRC checks. */
    if (position == replacement->expected_size && !replacement->verified) {
        size_t got = 0u;
        status = apex_zip_reader_read(replacement, scratch, 1u, &got);
        if (status != APEX_ZIP_OK || got != 0u) {
            (void)apex_zip_reader_close(replacement);
            return status == APEX_ZIP_OK ? APEX_ZIP_ERR_CORRUPT : status;
        }
    }
    (void)apex_zip_reader_close(old_reader);
    *reader_ptr = replacement;
    return APEX_ZIP_OK;
}

ApexZipStatus apex_zip_reader_close(ApexZipReader *r) {
    int rc = 0;
    if (!r) return APEX_ZIP_ERR_ARGUMENT;
    if (r->inflate_ready) (void)inflateEnd(&r->stream);
    if (r->file) rc = fclose(r->file);
    free(r); return rc ? APEX_ZIP_ERR_IO : APEX_ZIP_OK;
}
const char *apex_zip_status_string(ApexZipStatus s) {
    switch (s) {
    case APEX_ZIP_OK: return "ok";
    case APEX_ZIP_ERR_ARGUMENT: return "invalid argument";
    case APEX_ZIP_ERR_IO: return "archive I/O failed";
    case APEX_ZIP_ERR_CORRUPT: return "corrupt or truncated ZIP entry";
    case APEX_ZIP_ERR_NOT_FOUND: return "ZIP entry not found";
    case APEX_ZIP_ERR_UNSUPPORTED: return "encrypted, Zip64, multi-disk or unsupported entry";
    case APEX_ZIP_ERR_LIMIT: return "parser limit exceeded";
    case APEX_ZIP_ERR_MEMORY: return "allocation failed";
    case APEX_ZIP_ERR_PATH: return "unsafe entry path";
    case APEX_ZIP_ERR_CHECKSUM: return "CRC32 mismatch";
    case APEX_ZIP_ERR_RANGE: return "ZIP entry seek is outside the uncompressed data";
    default: return "unknown ZIP error";
    }
}
