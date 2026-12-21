#include "android_package.h"
#include "android_manifest.h"
#include "android_boot.h"
#include "android_dex.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

#define NO_INDEX UINT32_C(0xffffffff)
#define ROOT_CHUNK 0x0003u
#define STRING_POOL 0x0001u
#define START_ELEMENT 0x0102u
#define END_ELEMENT 0x0103u
#define VALUE_STRING 0x03u
#define VALUE_INT 0x10u
#define VALUE_BOOL 0x12u

typedef struct { uint8_t data[8192]; size_t size; } Buffer;

static void put16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void put32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24);
}
static void append8(Buffer *b, uint8_t v) { assert(b->size<sizeof(b->data)); b->data[b->size++]=v; }
static void append16(Buffer *b, uint16_t v) { assert(b->size+2u<=sizeof(b->data)); put16(b->data+b->size,v); b->size+=2u; }
static void append32(Buffer *b, uint32_t v) { assert(b->size+4u<=sizeof(b->data)); put32(b->data+b->size,v); b->size+=4u; }

static void append_pool(Buffer *b, const char **strings, uint32_t count) {
    size_t start=b->size, offsets=start+28u, strings_start=28u+(size_t)count*4u;
    size_t data_start=start+strings_start, i;
    append16(b,STRING_POOL); append16(b,28u); append32(b,0u);
    append32(b,count); append32(b,0u); append32(b,0x100u);
    append32(b,(uint32_t)strings_start); append32(b,0u);
    for(i=0;i<count;++i) append32(b,0u);
    for(i=0;i<count;++i) {
        size_t n=strlen(strings[i]), rel=b->size-data_start;
        assert(n<128u); put32(b->data+offsets+i*4u,(uint32_t)rel);
        append8(b,(uint8_t)n); append8(b,(uint8_t)n);
        assert(b->size+n+1u<=sizeof(b->data));
        memcpy(b->data+b->size,strings[i],n); b->size+=n; append8(b,0u);
    }
    while((b->size-start)%4u) append8(b,0u);
    put32(b->data+start+4u,(uint32_t)(b->size-start));
}
static void append_start(Buffer *b,uint32_t element,const uint32_t *names,
                         const uint8_t *types,const uint32_t *values,uint32_t count) {
    uint32_t i, chunk=36u+count*20u;
    append16(b,START_ELEMENT); append16(b,16u); append32(b,chunk);
    append32(b,1u); append32(b,NO_INDEX); append32(b,NO_INDEX); append32(b,element);
    append16(b,20u); append16(b,20u); append16(b,(uint16_t)count);
    append16(b,0u); append16(b,0u); append16(b,0u);
    for(i=0;i<count;++i) {
        append32(b,NO_INDEX); append32(b,names[i]);
        append32(b,types[i]==VALUE_STRING?values[i]:NO_INDEX);
        append16(b,8u); append8(b,0u); append8(b,types[i]); append32(b,values[i]);
    }
}
static void append_end(Buffer *b,uint32_t element) {
    append16(b,END_ELEMENT); append16(b,16u); append32(b,24u);
    append32(b,1u); append32(b,NO_INDEX); append32(b,NO_INDEX); append32(b,element);
}
static size_t build_manifest_variant(Buffer *b, int include_activity) {
    static const char *strings[]={"manifest","package","com.apex.payback","versionCode",
      "uses-sdk","minSdkVersion","targetSdkVersion","application","activity","name",
      "com.apex.payback.MainActivity","android.app.NativeActivity"};
    const uint32_t root_names[]={1u,3u}, sdk_names[]={5u,6u}, activity_names[]={9u};
    const uint8_t root_types[]={VALUE_STRING,VALUE_INT}, sdk_types[]={VALUE_INT,VALUE_INT};
    const uint8_t activity_types[]={VALUE_STRING};
    const uint32_t root_values[]={2u,304u}, sdk_values[]={23u,35u}, activity_values[]={11u};
    size_t root_size_pos;
    memset(b,0,sizeof(*b));
    append16(b,ROOT_CHUNK); append16(b,8u); root_size_pos=b->size; append32(b,0u);
    append_pool(b,strings,(uint32_t)(sizeof(strings)/sizeof(strings[0])));
    append_start(b,0u,root_names,root_types,root_values,2u);
    append_start(b,4u,sdk_names,sdk_types,sdk_values,2u); append_end(b,4u);
    append_start(b,7u,NULL,NULL,NULL,0u);
    if (include_activity) {
        append_start(b,8u,activity_names,activity_types,activity_values,1u);
        append_end(b,8u);
    }
    append_end(b,7u); append_end(b,0u);
    put32(b->data+root_size_pos,(uint32_t)b->size);
    return b->size;
}
static size_t build_manifest(Buffer *b) {
    return build_manifest_variant(b, 1);
}
static size_t build_manifest_without_activity(Buffer *b) {
    return build_manifest_variant(b, 0);
}
static size_t build_xapk_config_manifest(Buffer *b, int target_feature_split) {
    static const char *strings[]={"manifest","package","com.apex.payback",
      "versionCode","split","configForSplit","isFeatureSplit","application",
      "hasCode","config.arm64_v8a","","feature.video"};
    const uint32_t root_names[]={1u,3u,4u,5u,6u};
    const uint8_t root_types[]={VALUE_STRING,VALUE_INT,VALUE_STRING,
                                VALUE_STRING,VALUE_BOOL};
    const uint32_t root_values[]={2u,304u,9u,target_feature_split?11u:10u,0u};
    const uint32_t app_names[]={8u};
    const uint8_t app_types[]={VALUE_BOOL};
    const uint32_t app_values[]={0u};
    size_t root_size_pos;
    memset(b,0,sizeof(*b));
    append16(b,ROOT_CHUNK); append16(b,8u);
    root_size_pos=b->size; append32(b,0u);
    append_pool(b,strings,(uint32_t)(sizeof(strings)/sizeof(strings[0])));
    append_start(b,0u,root_names,root_types,root_values,5u);
    append_start(b,7u,app_names,app_types,app_values,1u);
    append_end(b,7u); append_end(b,0u);
    put32(b->data+root_size_pos,(uint32_t)b->size);
    return b->size;
}
static size_t build_zip_one(uint8_t *out,size_t cap,const char *name,
                            const uint8_t *payload,size_t payload_size,uint16_t method,
                            int corrupt_crc) {
    uint8_t compressed[8192];
    size_t name_len=strlen(name), comp_size=payload_size, pos=0u, cd;
    uint32_t crc=(uint32_t)crc32(0L,payload,(uInt)payload_size);
    if(corrupt_crc) crc ^= UINT32_C(1);
    if(method==8u) {
        z_stream stream; int ret;
        memset(&stream,0,sizeof(stream));
        if(deflateInit2(&stream,Z_BEST_COMPRESSION,Z_DEFLATED,-MAX_WBITS,8,Z_DEFAULT_STRATEGY)!=Z_OK) return 0u;
        stream.next_in=(Bytef *)payload; stream.avail_in=(uInt)payload_size;
        stream.next_out=compressed; stream.avail_out=sizeof(compressed);
        ret=deflate(&stream,Z_FINISH); comp_size=(size_t)stream.total_out;
        if(deflateEnd(&stream)!=Z_OK || ret!=Z_STREAM_END) return 0u;
    } else if(method==0u) memcpy(compressed,payload,payload_size);
    else return 0u;
    if(name_len>UINT16_MAX || 30u+name_len+comp_size+46u+name_len+22u>cap) return 0u;
    memset(out+pos,0,30u); put32(out+pos,UINT32_C(0x04034b50));
    put16(out+pos+4u,20u); put16(out+pos+8u,method); put32(out+pos+14u,crc);
    put32(out+pos+18u,(uint32_t)comp_size); put32(out+pos+22u,(uint32_t)payload_size);
    put16(out+pos+26u,(uint16_t)name_len); pos+=30u;
    memcpy(out+pos,name,name_len); pos+=name_len;
    memcpy(out+pos,compressed,comp_size); pos+=comp_size;
    cd=pos; memset(out+pos,0,46u); put32(out+pos,UINT32_C(0x02014b50));
    put16(out+pos+4u,20u); put16(out+pos+6u,20u); put16(out+pos+10u,method);
    put32(out+pos+16u,crc); put32(out+pos+20u,(uint32_t)comp_size);
    put32(out+pos+24u,(uint32_t)payload_size); put16(out+pos+28u,(uint16_t)name_len);
    put32(out+pos+42u,0u); pos+=46u; memcpy(out+pos,name,name_len); pos+=name_len;
    memset(out+pos,0,22u); put32(out+pos,UINT32_C(0x06054b50));
    put16(out+pos+8u,1u); put16(out+pos+10u,1u);
    put32(out+pos+12u,(uint32_t)(pos-cd)); put32(out+pos+16u,(uint32_t)cd);
    return pos+22u;
}

static size_t build_zip_two(uint8_t *out, size_t capacity,
                            const char *name_a, const uint8_t *data_a, size_t size_a,
                            const char *name_b, const uint8_t *data_b, size_t size_b) {
    const char *names[2] = { name_a, name_b };
    const uint8_t *payloads[2] = { data_a, data_b };
    size_t sizes[2] = { size_a, size_b };
    uint32_t offsets[2], crcs[2];
    size_t position = 0u, central_offset;
    uint32_t i;
    uint8_t local[30], central[46], eocd[22];

    for (i = 0u; i < 2u; ++i) {
        size_t name_length = strlen(names[i]);
        if (name_length > UINT16_MAX || sizes[i] > UINT32_MAX ||
            position > capacity || 30u + name_length > capacity - position ||
            sizes[i] > capacity - position - 30u - name_length)
            return 0u;
        offsets[i] = (uint32_t)position;
        crcs[i] = (uint32_t)crc32(0L, payloads[i], (uInt)sizes[i]);
        memset(local, 0, sizeof(local));
        put32(local, UINT32_C(0x04034b50));
        put16(local + 4u, 20u);
        put32(local + 14u, crcs[i]);
        put32(local + 18u, (uint32_t)sizes[i]);
        put32(local + 22u, (uint32_t)sizes[i]);
        put16(local + 26u, (uint16_t)name_length);
        memcpy(out + position, local, sizeof(local)); position += sizeof(local);
        memcpy(out + position, names[i], name_length); position += name_length;
        memcpy(out + position, payloads[i], sizes[i]); position += sizes[i];
    }

    central_offset = position;
    for (i = 0u; i < 2u; ++i) {
        size_t name_length = strlen(names[i]);
        if (position > capacity || 46u + name_length > capacity - position)
            return 0u;
        memset(central, 0, sizeof(central));
        put32(central, UINT32_C(0x02014b50));
        put16(central + 4u, 20u);
        put16(central + 6u, 20u);
        put32(central + 16u, crcs[i]);
        put32(central + 20u, (uint32_t)sizes[i]);
        put32(central + 24u, (uint32_t)sizes[i]);
        put16(central + 28u, (uint16_t)name_length);
        put32(central + 42u, offsets[i]);
        memcpy(out + position, central, sizeof(central)); position += sizeof(central);
        memcpy(out + position, names[i], name_length); position += name_length;
    }

    if (position > capacity || sizeof(eocd) > capacity - position)
        return 0u;
    memset(eocd, 0, sizeof(eocd));
    put32(eocd, UINT32_C(0x06054b50));
    put16(eocd + 8u, 2u);
    put16(eocd + 10u, 2u);
    put32(eocd + 12u, (uint32_t)(position - central_offset));
    put32(eocd + 16u, (uint32_t)central_offset);
    memcpy(out + position, eocd, sizeof(eocd));
    return position + sizeof(eocd);
}

static void write_file(const char *path,const uint8_t *data,size_t size) {
    FILE *f=fopen(path,"wb"); assert(f); assert(fwrite(data,1u,size,f)==size); assert(fclose(f)==0);
}
static uint32_t adler32_test(const uint8_t *data,size_t size) {
    uint32_t a=1u,b=0u; size_t i;
    for(i=0;i<size;++i){a=(a+data[i])%65521u;b=(b+a)%65521u;}
    return (b<<16)|a;
}
static void build_minimal_dex(uint8_t dex[140]) {
    memset(dex,0,140u);
    memcpy(dex,"dex\n039\0",8u);
    put32(dex+32u,140u); put32(dex+36u,112u);
    put32(dex+40u,UINT32_C(0x12345678));
    put32(dex+52u,112u); /* map_off */
    put32(dex+104u,28u); put32(dex+108u,112u); /* data_size/data_off */
    put32(dex+112u,2u); /* header_item and map_list */
    put16(dex+116u,0u); put16(dex+118u,0u);
    put32(dex+120u,1u); put32(dex+124u,0u);
    put16(dex+128u,UINT16_C(0x1000)); put16(dex+130u,0u);
    put32(dex+132u,1u); put32(dex+136u,112u);
    put32(dex+8u,adler32_test(dex+12u,128u));
}
static void test_dex_header_and_archive_validation(void) {
    uint8_t dex[140],bad[140],apk[32768];size_t apk_size;
    ApexAndroidDexInfo info;ApexAndroidDexArchiveInfo archive_info;
    build_minimal_dex(dex);
    assert(apex_android_dex_inspect_header(dex,112u,sizeof(dex),&info)==APEX_ANDROID_DEX_OK);
    assert(info.version==39u&&info.file_size==140u&&info.map_offset==112u);
    memcpy(bad,dex,sizeof(bad));memcpy(bad+4u,"041",3u);put32(bad+36u,120u);
    assert(apex_android_dex_inspect_header(bad,112u,sizeof(bad),&info)==
           APEX_ANDROID_DEX_ERR_UNSUPPORTED_VERSION);
    memcpy(bad,dex,sizeof(bad));put32(bad+60u,124u);put32(bad+56u,1u);
    assert(apex_android_dex_inspect_header(bad,112u,sizeof(bad),&info)==
           APEX_ANDROID_DEX_ERR_RANGE);

    apk_size=build_zip_one(apk,sizeof(apk),"classes.dex",dex,sizeof(dex),8u,0);
    assert(apk_size!=0u);write_file("build/test_dex_only.apk",apk,apk_size);
    assert(apex_android_dex_inspect_apk("build/test_dex_only.apk",&archive_info)==
           APEX_ANDROID_DEX_OK);
    assert(archive_info.dex_file_count==1u&&archive_info.validated_file_count==1u&&
           archive_info.first_version==39u&&archive_info.total_uncompressed_bytes==140u);
    remove("build/test_dex_only.apk");

    memcpy(bad,dex,sizeof(bad));put32(bad+8u,UINT32_C(0x12345678));
    apk_size=build_zip_one(apk,sizeof(apk),"classes.dex",bad,sizeof(bad),8u,0);
    assert(apk_size!=0u);write_file("build/test_dex_bad_checksum.apk",apk,apk_size);
    assert(apex_android_dex_inspect_apk("build/test_dex_bad_checksum.apk",&archive_info)==
           APEX_ANDROID_DEX_ERR_CHECKSUM);
    remove("build/test_dex_bad_checksum.apk");

    /* A valid checksum must not hide a malformed or incomplete map list. */
    memcpy(bad,dex,sizeof(bad));
    put32(bad+112u,UINT32_C(0xffffffff));
    put32(bad+8u,adler32_test(bad+12u,sizeof(bad)-12u));
    apk_size=build_zip_one(apk,sizeof(apk),"classes.dex",bad,sizeof(bad),8u,0);
    assert(apk_size!=0u);write_file("build/test_dex_bad_map.apk",apk,apk_size);
    assert(apex_android_dex_inspect_apk("build/test_dex_bad_map.apk",&archive_info)==
           APEX_ANDROID_DEX_ERR_MAP);
    remove("build/test_dex_bad_map.apk");

    memcpy(bad,dex,sizeof(bad));
    put16(bad+128u,UINT16_C(0x1001)); /* map_list entry is missing */
    put32(bad+8u,adler32_test(bad+12u,sizeof(bad)-12u));
    apk_size=build_zip_one(apk,sizeof(apk),"classes.dex",bad,sizeof(bad),8u,0);
    assert(apk_size!=0u);write_file("build/test_dex_missing_map_item.apk",apk,apk_size);
    assert(apex_android_dex_inspect_apk("build/test_dex_missing_map_item.apk",&archive_info)==
           APEX_ANDROID_DEX_ERR_MAP);
    remove("build/test_dex_missing_map_item.apk");
}

static void assert_manifest(const ApexPackageInfo *info) {
    assert(info->has_manifest && info->manifest_parsed);
    assert(info->manifest_status==APEX_MANIFEST_OK);
    assert(strcmp(info->manifest.package_name,"com.apex.payback")==0);
    assert(info->manifest.version_code==304u && info->manifest.has_version_code);
    assert(info->manifest.min_sdk==23u && info->manifest.has_min_sdk);
    assert(info->manifest.target_sdk==35u && info->manifest.has_target_sdk);
    assert(info->manifest.has_application && info->manifest.has_activity);
    assert(info->manifest.has_native_activity);
    assert(strcmp(info->manifest.main_activity,"android.app.NativeActivity")==0);
}
static void test_standalone_compressed_apk_manifest(void) {
    Buffer manifest; uint8_t apk[16384]; size_t m,b; ApexPackageInfo info;
    m=build_manifest(&manifest);
    b=build_zip_one(apk,sizeof(apk),"AndroidManifest.xml",manifest.data,m,8u,0);
    assert(b!=0u); write_file("build/test_manifest.apk",apk,b);
    assert(apex_package_inspect_path("build/test_manifest.apk",&info)==APEX_PACKAGE_OK);
    ApexAndroidBootSession boot;
    apex_android_boot_init(&boot);
    assert(info.inspected_apk_count==1u); assert_manifest(&info);
    assert(apex_android_boot_prepare(&boot, "build/test_manifest.apk") ==
           APEX_ANDROID_BOOT_BLOCKED_ART);
    assert(boot.state == APEX_ANDROID_BOOT_STATE_BLOCKED_ART);
    assert(boot.runtime.state == APEX_ANDROID_STATE_CONFIGURED);
    assert(strcmp(boot.runtime.package_name, "com.apex.payback") == 0);
    assert(boot.package.manifest_parsed && boot.package.zip_valid);
    assert(boot.dex.dex_file_count == 0u &&
           boot.dex.validated_file_count == 0u);
    apex_android_boot_reset(&boot);
    assert(boot.state == APEX_ANDROID_BOOT_STATE_IDLE);
    remove("build/test_manifest.apk");
}
static void test_compressed_xapk_split_manifest(void) {
    Buffer manifest; uint8_t apk[16384],xapk[32768]; size_t m,a,x; ApexPackageInfo info;
    m=build_manifest(&manifest);
    a=build_zip_one(apk,sizeof(apk),"AndroidManifest.xml",manifest.data,m,8u,0);
    assert(a!=0u);
    x=build_zip_one(xapk,sizeof(xapk),"base.apk",apk,a,8u,0);
    assert(x!=0u); write_file("build/test_manifest_split.xapk",xapk,x);
    assert(apex_package_inspect_path("build/test_manifest_split.xapk",&info)==APEX_PACKAGE_OK);
    ApexAndroidBootSession boot;
    apex_android_boot_init(&boot);
    char staged_directory[APEX_ANDROID_BOOT_PATH_CAPACITY];
    char staged_base[APEX_ANDROID_BOOT_PATH_CAPACITY];
    assert(info.nested_apk_count==1u && info.inspected_apk_count==1u);
    assert_manifest(&info);
    assert(apex_android_boot_prepare(&boot, "build/test_manifest_split.xapk") ==
           APEX_ANDROID_BOOT_BLOCKED_ART);
    assert(boot.state == APEX_ANDROID_BOOT_STATE_BLOCKED_ART);
    assert(boot.runtime.state == APEX_ANDROID_STATE_CONFIGURED);
    assert(boot.xapk_stage.staged_split_count == 1u);
    assert(boot.dex.dex_file_count == 0u &&
           boot.dex.validated_file_count == 0u);
    assert(snprintf(staged_directory, sizeof(staged_directory), "%s",
                    boot.xapk_stage_directory) > 0);
    assert(snprintf(staged_base, sizeof(staged_base), "%s/base.apk",
                    boot.xapk_stage_directory) > 0);
    assert(access(staged_base, F_OK) == 0);
    apex_android_boot_reset(&boot);
    assert(access(staged_base, F_OK) != 0);
    assert(access(staged_directory, F_OK) != 0);
    remove("build/test_manifest_split.xapk");
}
static void test_xapk_boot_preflights_dex_across_splits(void) {
    Buffer manifest, config_manifest;
    uint8_t dex[140], base_apk[16384], config_apk[16384], xapk[32768];
    size_t manifest_size, config_manifest_size, base_size, config_size, xapk_size;
    ApexPackageInfo package_info;
    ApexAndroidBootSession boot;
    char staged_directory[APEX_ANDROID_BOOT_PATH_CAPACITY];
    char staged_base[APEX_ANDROID_BOOT_PATH_CAPACITY];
    char staged_config[APEX_ANDROID_BOOT_PATH_CAPACITY];

    apex_android_boot_init(&boot);
    manifest_size = build_manifest(&manifest);
    config_manifest_size = build_xapk_config_manifest(&config_manifest, 0);
    build_minimal_dex(dex);
    base_size = build_zip_two(base_apk, sizeof(base_apk),
        "AndroidManifest.xml", manifest.data, manifest_size,
        "classes.dex", dex, sizeof(dex));
    config_size = build_zip_two(config_apk, sizeof(config_apk),
        "AndroidManifest.xml", config_manifest.data, config_manifest_size,
        "classes2.dex", dex, sizeof(dex));
    assert(base_size != 0u && config_size != 0u);

    /* Deliberately put config.apk first: the base manifest must still win. */
    xapk_size = build_zip_two(xapk, sizeof(xapk),
        "config.apk", config_apk, config_size,
        "base.apk", base_apk, base_size);
    assert(xapk_size != 0u);
    write_file("build/test_xapk_two_dex_splits.xapk", xapk, xapk_size);

    assert(apex_package_inspect_path("build/test_xapk_two_dex_splits.xapk",
                                    &package_info) == APEX_PACKAGE_OK);
    assert(package_info.nested_apk_count == 2u);
    assert(package_info.inspected_apk_count == 2u);
    assert(package_info.dex_file_count == 2u);
    assert(package_info.manifest_parsed);
    assert(!package_info.manifest.has_activity);
    {
        ApexManifestInfo config_info;
        assert(apex_manifest_parse(config_manifest.data, config_manifest_size,
                                   &config_info) == APEX_MANIFEST_OK);
        assert(config_info.has_split);
        assert(strcmp(config_info.split_name, "config.arm64_v8a") == 0);
        assert(config_info.has_config_for_split);
        assert(config_info.config_for_split[0] == '\0');
        assert(config_info.has_is_feature_split && !config_info.is_feature_split);
        assert(config_info.has_application_has_code && !config_info.application_has_code);
    }

    assert(apex_android_boot_prepare(&boot,
        "build/test_xapk_two_dex_splits.xapk") ==
        APEX_ANDROID_BOOT_BLOCKED_ART);
    assert(boot.xapk_stage.staged_split_count == 2u);
    assert(boot.package.manifest.has_activity);
    assert(strcmp(boot.package.manifest.main_activity,
                  "android.app.NativeActivity") == 0);
    assert(strcmp(boot.runtime.manifest.main_activity,
                  "android.app.NativeActivity") == 0);
    assert(boot.dex.dex_file_count == 2u);
    assert(boot.dex.validated_file_count == 2u);
    assert(boot.dex.first_version == 39u);
    assert(boot.dex.total_uncompressed_bytes == 280u);

    assert(snprintf(staged_directory, sizeof(staged_directory), "%s",
                    boot.xapk_stage_directory) > 0);
    assert(snprintf(staged_base, sizeof(staged_base), "%s/base.apk",
                    boot.xapk_stage_directory) > 0);
    assert(snprintf(staged_config, sizeof(staged_config), "%s/config.apk",
                    boot.xapk_stage_directory) > 0);
    assert(access(staged_base, F_OK) == 0);
    assert(access(staged_config, F_OK) == 0);
    apex_android_boot_reset(&boot);
    assert(access(staged_base, F_OK) != 0);
    assert(access(staged_config, F_OK) != 0);
    assert(access(staged_directory, F_OK) != 0);
    remove("build/test_xapk_two_dex_splits.xapk");
}

static void test_xapk_boot_rejects_missing_config_target(void) {
    Buffer manifest, config_manifest;
    uint8_t dex[140], base_apk[16384], config_apk[16384], xapk[32768];
    size_t manifest_size, config_manifest_size, base_size, config_size, xapk_size;
    ApexAndroidBootSession boot;

    apex_android_boot_init(&boot);
    manifest_size = build_manifest(&manifest);
    config_manifest_size = build_xapk_config_manifest(&config_manifest, 1);
    build_minimal_dex(dex);
    base_size = build_zip_two(base_apk, sizeof(base_apk),
        "AndroidManifest.xml", manifest.data, manifest_size,
        "classes.dex", dex, sizeof(dex));
    config_size = build_zip_two(config_apk, sizeof(config_apk),
        "AndroidManifest.xml", config_manifest.data, config_manifest_size,
        "classes2.dex", dex, sizeof(dex));
    assert(base_size != 0u && config_size != 0u);
    xapk_size = build_zip_two(xapk, sizeof(xapk),
        "config.apk", config_apk, config_size,
        "base.apk", base_apk, base_size);
    assert(xapk_size != 0u);
    write_file("build/test_xapk_missing_config_target.xapk", xapk, xapk_size);

    assert(apex_android_boot_prepare(&boot,
        "build/test_xapk_missing_config_target.xapk") ==
        APEX_ANDROID_BOOT_ERR_METADATA);
    assert(boot.state == APEX_ANDROID_BOOT_STATE_FAILED);
    assert(boot.xapk_stage_directory[0] == '\0');
    apex_android_boot_reset(&boot);
    remove("build/test_xapk_missing_config_target.xapk");
}

static void test_manifest_crc_failure_fails_closed(void) {
    Buffer manifest; uint8_t apk[16384]; size_t m,b; ApexPackageInfo info;
    m=build_manifest(&manifest);
    b=build_zip_one(apk,sizeof(apk),"AndroidManifest.xml",manifest.data,m,8u,1);
    assert(b!=0u); write_file("build/test_manifest_bad_crc.apk",apk,b);
    assert(apex_package_inspect_path("build/test_manifest_bad_crc.apk",&info)==APEX_PACKAGE_OK);
    assert(info.has_manifest && !info.manifest_parsed);
    ApexAndroidBootSession boot;
    apex_android_boot_init(&boot);
    assert(info.manifest_status==APEX_MANIFEST_ERR_FORMAT);
    assert(info.manifest.package_name[0]=='\0');
    assert(apex_android_boot_prepare(&boot, "build/test_manifest_bad_crc.apk") ==
           APEX_ANDROID_BOOT_ERR_METADATA);
    assert(boot.state == APEX_ANDROID_BOOT_STATE_FAILED);
    apex_android_boot_reset(&boot);
    remove("build/test_manifest_bad_crc.apk");
}

int main(void) {
    test_standalone_compressed_apk_manifest();
    test_compressed_xapk_split_manifest();
    test_xapk_boot_preflights_dex_across_splits();
    test_xapk_boot_rejects_missing_config_target();
    test_manifest_crc_failure_fails_closed();
    test_dex_header_and_archive_validation();
    puts("APK/XAPK manifest, DEX inspection and boot preflight: PASS");
    return 0;
}
