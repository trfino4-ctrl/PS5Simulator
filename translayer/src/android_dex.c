#include "android_dex.h"
#include "android_zip.h"
#include <string.h>
#include <stdlib.h>
#define DEX_ENDIAN_CONSTANT UINT32_C(0x12345678)
#define DEX_ADLER_MODULUS UINT32_C(65521)
#define DEX_ADLER_BLOCK 5552u
typedef struct { uint64_t start, end; } DexRange;
static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int range_add(DexRange *ranges, uint32_t *count, uint32_t capacity,
                     uint64_t offset, uint64_t length, uint64_t file_size) {
    uint32_t i; uint64_t end;
    if (!ranges || !count || !length || offset > file_size ||
        length > file_size - offset) return 0;
    end = offset + length;
    for (i = 0; i < *count; ++i)
        if (offset < ranges[i].end && ranges[i].start < end) return 0;
    if (*count >= capacity) return 0;
    ranges[*count].start = offset; ranges[*count].end = end; ++*count;
    return 1;
}
static int add_header_section(const uint8_t *header, uint32_t size_offset,
    uint32_t data_offset, uint32_t element_size, uint64_t file_size,
    DexRange *ranges, uint32_t *range_count) {
    uint32_t count = read_u32(header + size_offset);
    uint32_t offset = read_u32(header + data_offset);
    uint64_t length;
    if (count == 0u) return offset == 0u;
    if (offset == 0u || (offset & 3u) != 0u) return 0;
    length = (uint64_t)count * element_size;
    return range_add(ranges, range_count, 8u, offset, length, file_size);
}
static int supported_version(uint32_t version) {
    return version == 35u || version == 37u || version == 38u ||
           version == 39u || version == 40u;
}
ApexAndroidDexStatus apex_android_dex_inspect_header(
    const uint8_t *header, size_t header_size, uint64_t archive_file_size,
    ApexAndroidDexInfo *out_info) {
    ApexAndroidDexInfo info; DexRange ranges[8];
    uint32_t range_count = 0u, first_id_range, version, file_size;
    uint32_t header_field_size, endian_tag, link_size, link_offset;
    uint32_t map_offset, data_size, data_offset, i;
    const uint32_t element_sizes[6] = {4u,4u,12u,8u,8u,32u};
    const uint32_t size_offsets[6] = {56u,64u,72u,80u,88u,96u};
    const uint32_t offset_offsets[6] = {60u,68u,76u,84u,92u,100u};
    if (out_info) memset(out_info, 0, sizeof(*out_info));
    if (!header || !out_info) return APEX_ANDROID_DEX_ERR_ARGUMENT;
    if (header_size < APEX_ANDROID_DEX_HEADER_SIZE ||
        archive_file_size < APEX_ANDROID_DEX_HEADER_SIZE)
        return APEX_ANDROID_DEX_ERR_TRUNCATED;
    if (memcmp(header, "dex\n", 4u) != 0 || header[7] != 0u ||
        header[4] < '0' || header[4] > '9' ||
        header[5] < '0' || header[5] > '9' ||
        header[6] < '0' || header[6] > '9')
        return APEX_ANDROID_DEX_ERR_MAGIC;
    version = (uint32_t)(header[4]-'0')*100u +
              (uint32_t)(header[5]-'0')*10u + (uint32_t)(header[6]-'0');
    if (!supported_version(version))
        return version == 41u ? APEX_ANDROID_DEX_ERR_UNSUPPORTED_VERSION :
                               APEX_ANDROID_DEX_ERR_VERSION;
    file_size = read_u32(header + 32u);
    header_field_size = read_u32(header + 36u);
    endian_tag = read_u32(header + 40u);
    if (header_field_size != APEX_ANDROID_DEX_HEADER_SIZE)
        return APEX_ANDROID_DEX_ERR_HEADER;
    if (endian_tag != DEX_ENDIAN_CONSTANT)
        return APEX_ANDROID_DEX_ERR_ENDIAN;
    if ((uint64_t)file_size != archive_file_size ||
        file_size < APEX_ANDROID_DEX_HEADER_SIZE)
        return APEX_ANDROID_DEX_ERR_SIZE;
    memset(ranges, 0, sizeof(ranges));
    link_size = read_u32(header + 44u);
    link_offset = read_u32(header + 48u);
    if ((link_size == 0u) != (link_offset == 0u))
        return APEX_ANDROID_DEX_ERR_RANGE;
    if (link_size != 0u &&
        ((link_offset & 3u) != 0u ||
         !range_add(ranges,&range_count,8u,link_offset,link_size,file_size)))
        return APEX_ANDROID_DEX_ERR_RANGE;
    first_id_range = range_count;
    for (i=0u;i<6u;++i)
        if (!add_header_section(header,size_offsets[i],offset_offsets[i],
             element_sizes[i],file_size,ranges,&range_count))
            return APEX_ANDROID_DEX_ERR_RANGE;
    data_size=read_u32(header+104u); data_offset=read_u32(header+108u);
    if ((data_size==0u)!=(data_offset==0u) || data_size==0u ||
        (data_offset&3u)!=0u || data_offset<APEX_ANDROID_DEX_HEADER_SIZE ||
        data_offset>file_size ||
        (uint64_t)data_size!=(uint64_t)file_size-data_offset ||
        !range_add(ranges,&range_count,8u,data_offset,data_size,file_size))
        return APEX_ANDROID_DEX_ERR_RANGE;
    /* Identifier tables cannot extend into the data section. */
    for(i=first_id_range;i+1u<range_count;++i)
        if(ranges[i].end>data_offset)return APEX_ANDROID_DEX_ERR_RANGE;
    map_offset=read_u32(header+52u);
    if(map_offset==0u || (map_offset&3u)!=0u || map_offset<data_offset ||
       map_offset>file_size || 4u>(uint64_t)file_size-map_offset ||
       (uint64_t)map_offset >= (uint64_t)data_offset+data_size)
        return APEX_ANDROID_DEX_ERR_RANGE;
    memset(&info,0,sizeof(info));
    info.version=version; info.file_size=file_size;
    info.header_size=header_field_size; info.map_offset=map_offset;
    info.string_ids_count=read_u32(header+56u);
    info.type_ids_count=read_u32(header+64u);
    info.proto_ids_count=read_u32(header+72u);
    info.field_ids_count=read_u32(header+80u);
    info.method_ids_count=read_u32(header+88u);
    info.class_defs_count=read_u32(header+96u);
    info.data_size=data_size; info.data_offset=data_offset;
    *out_info=info; return APEX_ANDROID_DEX_OK;
}
#define DEX_MAX_MAP_ITEMS 256u

static int validate_map_list(const uint8_t *data, size_t data_size,
    uint32_t map_offset, uint64_t file_size, const uint8_t *header) {
    uint8_t seen[6] = {0,0,0,0,0,0};
    uint32_t item_count, i, map_list_items = 0u;
    uint32_t previous_offset = 0u;
    static const uint32_t count_offsets[6] = {56u,64u,72u,80u,88u,96u};
    static const uint32_t file_offsets[6] = {60u,68u,76u,84u,92u,100u};
    uint32_t data_offset;

    if (!data || !header || data_size < 4u) return 0;
    item_count = read_u32(data);
    if (item_count == 0u || item_count > DEX_MAX_MAP_ITEMS ||
        data_size != 4u + (size_t)item_count * 12u) return 0;
    data_offset = read_u32(header + 108u);

    for (i = 0u; i < item_count; ++i) {
        const uint8_t *item = data + 4u + (size_t)i * 12u;
        uint16_t type = (uint16_t)((uint16_t)item[0] |
                                   ((uint16_t)item[1] << 8));
        uint16_t unused = (uint16_t)((uint16_t)item[2] |
                                     ((uint16_t)item[3] << 8));
        uint32_t size = read_u32(item + 4u);
        uint32_t offset = read_u32(item + 8u);
        uint32_t j;

        if (unused != 0u || size == 0u || (uint64_t)offset >= file_size)
            return 0;
        if (i == 0u) {
            if (type != 0u || size != 1u || offset != 0u) return 0;
        } else if (offset <= previous_offset) {
            return 0;
        }
        previous_offset = offset;

        for (j = 0u; j < i; ++j) {
            const uint8_t *prior = data + 4u + (size_t)j * 12u;
            uint16_t prior_type = (uint16_t)((uint16_t)prior[0] |
                                             ((uint16_t)prior[1] << 8));
            if (prior_type == type) return 0;
        }

        if (type >= 1u && type <= 6u) {
            uint32_t index = (uint32_t)type - 1u;
            uint32_t expected_count = read_u32(header + count_offsets[index]);
            uint32_t expected_offset = read_u32(header + file_offsets[index]);
            if (expected_count == 0u || size != expected_count ||
                offset != expected_offset) return 0;
            seen[index] = 1u;
        } else if (type == UINT16_C(0x1000)) {
            if (size != 1u || offset != map_offset) return 0;
            ++map_list_items;
        } else if (type != 0u && offset < data_offset) {
            return 0;
        }
    }

    if (map_list_items != 1u) return 0;
    for (i = 0u; i < 6u; ++i) {
        if ((read_u32(header + count_offsets[i]) != 0u) != (seen[i] != 0u))
            return 0;
    }
    return 1;
}


static void adler32_update(uint32_t *a, uint32_t *b, const uint8_t *data, size_t size);

ApexAndroidDexStatus apex_android_dex_inspect_buffer(
    const uint8_t *dex_data, size_t dex_size,
    ApexAndroidDexInfo *out_info) {
    ApexAndroidDexInfo info;
    ApexAndroidDexStatus status;
    uint32_t map_offset, map_count, adler_a = 1u, adler_b = 0u;
    uint64_t map_bytes;
    uint32_t stored_checksum;
    uint32_t computed_checksum;

    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (dex_data == NULL || out_info == NULL)
        return APEX_ANDROID_DEX_ERR_ARGUMENT;

    status = apex_android_dex_inspect_header(
        dex_data, APEX_ANDROID_DEX_HEADER_SIZE, dex_size, &info);
    if (status != APEX_ANDROID_DEX_OK) return status;
    if (info.file_size != dex_size)
        return APEX_ANDROID_DEX_ERR_SIZE;

    stored_checksum = read_u32(dex_data + 8u);
    adler32_update(&adler_a, &adler_b, dex_data + 12u, dex_size - 12u);
    computed_checksum = (adler_b << 16) | adler_a;
    if (computed_checksum != stored_checksum)
        return APEX_ANDROID_DEX_ERR_CHECKSUM;

    map_offset = info.map_offset;
    if (map_offset < APEX_ANDROID_DEX_HEADER_SIZE ||
        (uint64_t)map_offset > (uint64_t)dex_size ||
        4u > (uint64_t)dex_size - map_offset)
        return APEX_ANDROID_DEX_ERR_MAP;
    map_count = read_u32(dex_data + map_offset);
    if (map_count == 0u || map_count > DEX_MAX_MAP_ITEMS)
        return APEX_ANDROID_DEX_ERR_MAP;
    map_bytes = 4u + (uint64_t)map_count * 12u;
    if (map_bytes > (uint64_t)dex_size - map_offset ||
        !validate_map_list(dex_data + map_offset, (size_t)map_bytes,
                           map_offset, dex_size, dex_data))
        return APEX_ANDROID_DEX_ERR_MAP;

    *out_info = info;
    return APEX_ANDROID_DEX_OK;
}

static int capture_map_chunk(uint64_t chunk_start, const uint8_t *chunk,
    size_t chunk_size, uint32_t map_offset, uint64_t file_size,
    uint8_t map_count_header[4], size_t *map_header_bytes,
    uint8_t **map_data, size_t *map_data_size, size_t *map_data_bytes) {
    uint64_t chunk_end = chunk_start + chunk_size;
    uint64_t copy_start, copy_end;

    if (*map_header_bytes < 4u && chunk_end > map_offset) {
        copy_start = chunk_start > map_offset ? chunk_start : map_offset;
        copy_end = chunk_end < (uint64_t)map_offset + 4u ?
                   chunk_end : (uint64_t)map_offset + 4u;
        if (copy_end > copy_start) {
            size_t destination = (size_t)(copy_start - map_offset);
            size_t source = (size_t)(copy_start - chunk_start);
            size_t amount = (size_t)(copy_end - copy_start);
            if (destination != *map_header_bytes) return 0;
            memcpy(map_count_header + destination, chunk + source, amount);
            *map_header_bytes += amount;
        }
    }

    if (*map_header_bytes == 4u && *map_data == NULL) {
        uint32_t count = read_u32(map_count_header);
        size_t total;
        if (count == 0u || count > DEX_MAX_MAP_ITEMS) return 0;
        total = 4u + (size_t)count * 12u;
        if ((uint64_t)total > file_size - map_offset) return 0;
        *map_data = (uint8_t *)malloc(total);
        if (!*map_data) return 0;
        memcpy(*map_data, map_count_header, 4u);
        *map_data_size = total;
        *map_data_bytes = 4u;
    }

    if (*map_data != NULL && *map_data_bytes < *map_data_size) {
        copy_start = chunk_start > (uint64_t)map_offset + *map_data_bytes ?
                     chunk_start : (uint64_t)map_offset + *map_data_bytes;
        copy_end = chunk_end < (uint64_t)map_offset + *map_data_size ?
                   chunk_end : (uint64_t)map_offset + *map_data_size;
        if (copy_end > copy_start) {
            size_t destination = (size_t)(copy_start - map_offset);
            size_t source = (size_t)(copy_start - chunk_start);
            size_t amount = (size_t)(copy_end - copy_start);
            if (destination != *map_data_bytes) return 0;
            memcpy(*map_data + destination, chunk + source, amount);
            *map_data_bytes += amount;
        }
    }
    return 1;
}

static int is_dex_entry(const char *name) {
    size_t n;
    if (!name || strncmp(name,"classes",7u)!=0) return 0;
    n=strlen(name);
    return n>=11u && name[n-4u]=='.' &&
       (name[n-3u]=='d'||name[n-3u]=='D') &&
       (name[n-2u]=='e'||name[n-2u]=='E') &&
       (name[n-1u]=='x'||name[n-1u]=='X');
}
static void adler32_update(uint32_t *a,uint32_t *b,const uint8_t *data,size_t size) {
    while(size) {
        size_t block=size>DEX_ADLER_BLOCK?DEX_ADLER_BLOCK:size,i;
        for(i=0;i<block;++i){*a+=data[i];*b+=*a;}
        *a%=DEX_ADLER_MODULUS;*b%=DEX_ADLER_MODULUS;
        data+=block;size-=block;
    }
}
static ApexAndroidDexStatus inspect_one_dex(ApexZipArchive *archive,
    const ApexZipEntryInfo *entry,ApexAndroidDexInfo *out_info) {
    ApexZipReader *reader=NULL; ApexZipEntryInfo opened;
    ApexAndroidDexStatus status; ApexZipStatus zs;
    uint8_t header[APEX_ANDROID_DEX_HEADER_SIZE],buffer[32768];
    uint8_t map_count_header[4] = {0,0,0,0};
    uint8_t *map_data = NULL;
    size_t map_header_bytes = 0u, map_data_size = 0u, map_data_bytes = 0u;
    uint32_t map_offset;
    uint32_t a=1u,b=0u; uint64_t consumed=0u; size_t got=0u;
    int map_invalid = 0;

    if(entry->uncompressed_size<APEX_ANDROID_DEX_HEADER_SIZE ||
       entry->uncompressed_size>APEX_ANDROID_DEX_MAX_TOTAL_BYTES)
        return APEX_ANDROID_DEX_ERR_LIMIT;
    zs=apex_zip_entry_open(archive,entry->name,&reader,&opened);
    if(zs!=APEX_ZIP_OK)return APEX_ANDROID_DEX_ERR_ARCHIVE;
    if(opened.uncompressed_size!=entry->uncompressed_size) {
        (void)apex_zip_reader_close(reader);return APEX_ANDROID_DEX_ERR_ARCHIVE;
    }
    zs=apex_zip_reader_read(reader,header,sizeof(header),&got);
    if(zs!=APEX_ZIP_OK||got!=sizeof(header)) {
        (void)apex_zip_reader_close(reader);return APEX_ANDROID_DEX_ERR_ARCHIVE;
    }
    status=apex_android_dex_inspect_header(header,sizeof(header),
        entry->uncompressed_size,out_info);
    if(status!=APEX_ANDROID_DEX_OK) {
        (void)apex_zip_reader_close(reader);return status;
    }
    map_offset = read_u32(header + 52u);
    adler32_update(&a,&b,header+12u,sizeof(header)-12u);
    consumed=sizeof(header);

    while(consumed<entry->uncompressed_size) {
        uint64_t chunk_start = consumed;
        size_t request=entry->uncompressed_size-consumed>sizeof(buffer)?
            sizeof(buffer):(size_t)(entry->uncompressed_size-consumed);
        got=0u;
        zs=apex_zip_reader_read(reader,buffer,request,&got);
        if(zs!=APEX_ZIP_OK||got==0u) {
            status = APEX_ANDROID_DEX_ERR_ARCHIVE;
            break;
        }
        adler32_update(&a,&b,buffer,got);
        if (!map_invalid && !capture_map_chunk(chunk_start, buffer, got,
                map_offset, entry->uncompressed_size, map_count_header,
                &map_header_bytes, &map_data, &map_data_size,
                &map_data_bytes)) {
            map_invalid = 1;
            free(map_data);
            map_data = NULL;
            map_data_size = 0u;
            map_data_bytes = 0u;
        }
        consumed+=got;
    }

    if(apex_zip_reader_close(reader)!=APEX_ZIP_OK) {
        free(map_data);
        return APEX_ANDROID_DEX_ERR_ARCHIVE;
    }
    if(status==APEX_ANDROID_DEX_ERR_ARCHIVE) {
        free(map_data);
        return status;
    }
    if(((b<<16)|a)!=read_u32(header+8u)) {
        free(map_data);
        return APEX_ANDROID_DEX_ERR_CHECKSUM;
    }
    if (map_invalid || map_data == NULL ||
        map_data_bytes != map_data_size ||
        !validate_map_list(map_data, map_data_size, map_offset,
                           entry->uncompressed_size, header)) {
        free(map_data);
        return APEX_ANDROID_DEX_ERR_MAP;
    }
    free(map_data);
    return APEX_ANDROID_DEX_OK;
}
ApexAndroidDexStatus apex_android_dex_inspect_apk(
    const char *apk_path,ApexAndroidDexArchiveInfo *out_info) {
    ApexZipArchive *archive=NULL; ApexAndroidDexStatus result=APEX_ANDROID_DEX_OK;
    ApexZipStatus zs; uint32_t count=0u,i;
    if(out_info)memset(out_info,0,sizeof(*out_info));
    if(!apk_path||!out_info||apk_path[0]=='\0')return APEX_ANDROID_DEX_ERR_ARGUMENT;
    zs=apex_zip_archive_open(apk_path,&archive);
    if(zs!=APEX_ZIP_OK){out_info->status=APEX_ANDROID_DEX_ERR_ARCHIVE;return APEX_ANDROID_DEX_ERR_ARCHIVE;}
    zs=apex_zip_archive_entry_count(archive,&count);
    if(zs!=APEX_ZIP_OK){apex_zip_archive_close(archive);out_info->status=APEX_ANDROID_DEX_ERR_ARCHIVE;return APEX_ANDROID_DEX_ERR_ARCHIVE;}
    for(i=0u;i<count;++i) {
        ApexZipEntryInfo entry; ApexAndroidDexInfo dex;
        zs=apex_zip_archive_entry_info(archive,i,&entry);
        if(zs==APEX_ZIP_ERR_UNSUPPORTED)continue;
        if(zs!=APEX_ZIP_OK){result=APEX_ANDROID_DEX_ERR_ARCHIVE;break;}
        if(entry.is_directory||!is_dex_entry(entry.name))continue;
        if(out_info->dex_file_count>=APEX_ANDROID_DEX_MAX_FILES ||
           entry.uncompressed_size>APEX_ANDROID_DEX_MAX_TOTAL_BYTES-out_info->total_uncompressed_bytes) {
            result=APEX_ANDROID_DEX_ERR_LIMIT;break;
        }
        ++out_info->dex_file_count;
        result=inspect_one_dex(archive,&entry,&dex);
        if(result!=APEX_ANDROID_DEX_OK)break;
        if(out_info->validated_file_count==0u)out_info->first_version=dex.version;
        ++out_info->validated_file_count;
        out_info->total_uncompressed_bytes+=entry.uncompressed_size;
    }
    apex_zip_archive_close(archive);out_info->status=result;return result;
}
const char *apex_android_dex_status_string(ApexAndroidDexStatus s) {
    switch(s) {
        case APEX_ANDROID_DEX_OK:return "ok";
        case APEX_ANDROID_DEX_ERR_ARGUMENT:return "invalid DEX inspection argument";
        case APEX_ANDROID_DEX_ERR_ARCHIVE:return "DEX ZIP entry failed extraction or CRC validation";
        case APEX_ANDROID_DEX_ERR_TRUNCATED:return "DEX header is truncated";
        case APEX_ANDROID_DEX_ERR_MAGIC:return "DEX magic is invalid";
        case APEX_ANDROID_DEX_ERR_VERSION:return "DEX format version is invalid or unsupported";
        case APEX_ANDROID_DEX_ERR_UNSUPPORTED_VERSION:return "DEX 041 container format is not supported";
        case APEX_ANDROID_DEX_ERR_HEADER:return "DEX header size is invalid";
        case APEX_ANDROID_DEX_ERR_ENDIAN:return "DEX endianness is unsupported";
        case APEX_ANDROID_DEX_ERR_SIZE:return "DEX file size does not match ZIP entry size";
        case APEX_ANDROID_DEX_ERR_RANGE:return "DEX section offset or size is out of bounds";
        case APEX_ANDROID_DEX_ERR_CHECKSUM:return "DEX Adler-32 checksum mismatch";
        case APEX_ANDROID_DEX_ERR_LIMIT:return "DEX file count or total size limit exceeded";
        case APEX_ANDROID_DEX_ERR_MAP:return "DEX map list is malformed or inconsistent with its header";
        case APEX_ANDROID_DEX_ERR_METHOD_INDEX:return "DEX method index is out of range";
        case APEX_ANDROID_DEX_ERR_CLASS_DATA:return "DEX class_data_item is malformed or out of bounds";
        case APEX_ANDROID_DEX_ERR_METHOD_NOT_FOUND:return "DEX method is not defined by its class data";
        case APEX_ANDROID_DEX_ERR_NO_CODE:return "DEX method has no executable code item";
        case APEX_ANDROID_DEX_ERR_METHOD_AMBIGUOUS:return "DEX method name is overloaded; a prototype is required";
        case APEX_ANDROID_DEX_ERR_CLASS_NOT_FOUND:return "DEX class descriptor is not defined";
        case APEX_ANDROID_DEX_ERR_STRING_DATA:return "DEX modified UTF-8 string data is malformed";
        default:return "unknown DEX inspection status";
    }
}
