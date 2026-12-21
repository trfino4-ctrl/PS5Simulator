#include "android_manifest.h"
#include "android_runtime.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define NO_INDEX UINT32_C(0xffffffff)
#define ROOT_CHUNK 0x0003u
#define STRING_POOL 0x0001u
#define START_ELEMENT 0x0102u
#define END_ELEMENT 0x0103u
#define VALUE_STRING 0x03u
#define VALUE_INT 0x10u
#define VALUE_BOOL 0x12u

typedef struct {
    uint8_t data[8192];
    size_t size;
} Buffer;

static void put_u16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put_u32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void append_u8(Buffer *b, uint8_t value) {
    assert(b->size < sizeof(b->data));
    b->data[b->size++] = value;
}

static void append_u16(Buffer *b, uint16_t value) {
    assert(b->size + 2u <= sizeof(b->data));
    put_u16(b->data + b->size, value);
    b->size += 2u;
}

static void append_u32(Buffer *b, uint32_t value) {
    assert(b->size + 4u <= sizeof(b->data));
    put_u32(b->data + b->size, value);
    b->size += 4u;
}

static size_t append_string_pool(Buffer *b, const char **strings,
                                 uint32_t count) {
    size_t chunk_start = b->size;
    size_t header_size = 28u;
    size_t offsets_start = chunk_start + header_size;
    size_t strings_start = header_size + (size_t)count * 4u;
    size_t string_data_start = chunk_start + strings_start;
    size_t i;

    append_u16(b, STRING_POOL);
    append_u16(b, 28u);
    append_u32(b, 0u);
    append_u32(b, count);
    append_u32(b, 0u);
    append_u32(b, 0x100u);
    append_u32(b, (uint32_t)strings_start);
    append_u32(b, 0u);

    /* Reserve the string-offset table. */
    for (i = 0; i < count; ++i) append_u32(b, 0u);

    for (i = 0; i < count; ++i) {
        size_t length = strlen(strings[i]);
        size_t relative = b->size - string_data_start;
        assert(length < 128u);
        put_u32(b->data + offsets_start + i * 4u, (uint32_t)relative);
        append_u8(b, (uint8_t)length);
        append_u8(b, (uint8_t)length);
        assert(b->size + length + 1u <= sizeof(b->data));
        memcpy(b->data + b->size, strings[i], length);
        b->size += length;
        append_u8(b, 0u);
    }

    while ((b->size - chunk_start) % 4u != 0u) append_u8(b, 0u);
    put_u32(b->data + chunk_start + 4u,
            (uint32_t)(b->size - chunk_start));
    return chunk_start;
}

static void append_start_element(Buffer *b, uint32_t element_index,
                                 const uint32_t *name_indices,
                                 const uint8_t *value_types,
                                 const uint32_t *value_data,
                                 uint32_t attribute_count) {
    size_t start = b->size;
    uint32_t i;
    uint32_t chunk_size = 16u + 20u + attribute_count * 20u;

    append_u16(b, START_ELEMENT);
    append_u16(b, 16u);
    append_u32(b, chunk_size);
    append_u32(b, 1u); /* line number */
    append_u32(b, NO_INDEX);
    append_u32(b, NO_INDEX); /* namespace */
    append_u32(b, element_index);
    append_u16(b, 20u); /* attributeStart relative to attrExt */
    append_u16(b, 20u); /* attributeSize */
    append_u16(b, (uint16_t)attribute_count);
    append_u16(b, 0u); append_u16(b, 0u); append_u16(b, 0u);

    for (i = 0; i < attribute_count; ++i) {
        append_u32(b, NO_INDEX); /* namespace; parser matches local names */
        append_u32(b, name_indices[i]);
        append_u32(b, value_types[i] == VALUE_STRING ? value_data[i] : NO_INDEX);
        append_u16(b, 8u);
        append_u8(b, 0u);
        append_u8(b, value_types[i]);
        append_u32(b, value_data[i]);
    }
    assert(b->size - start == chunk_size);
}

static void append_end_element(Buffer *b, uint32_t element_index) {
    append_u16(b, END_ELEMENT);
    append_u16(b, 16u);
    append_u32(b, 24u);
    append_u32(b, 1u);
    append_u32(b, NO_INDEX);
    append_u32(b, NO_INDEX);
    append_u32(b, element_index);
}

static size_t build_manifest(Buffer *b, uint32_t min_sdk, uint32_t target_sdk,
                             int include_native_activity) {
    static const char *strings[] = {
        "manifest", "package", "com.apex.payback", "versionCode",
        "uses-sdk", "minSdkVersion", "targetSdkVersion",
        "application", "activity", "name",
        "com.apex.payback.MainActivity", "android.app.NativeActivity"
    };
    const uint32_t manifest_names[] = {1u, 3u};
    const uint8_t manifest_types[] = {VALUE_STRING, VALUE_INT};
    const uint32_t manifest_values[] = {2u, 304u};
    const uint32_t sdk_names[] = {5u, 6u};
    const uint8_t sdk_types[] = {VALUE_INT, VALUE_INT};
    uint32_t sdk_values[] = {min_sdk, target_sdk};
    const uint32_t activity_name[] = {9u};
    const uint8_t activity_type[] = {VALUE_STRING};
    uint32_t activity_value[] = {include_native_activity ? 11u : 10u};
    size_t root_size_pos;

    memset(b, 0, sizeof(*b));
    append_u16(b, ROOT_CHUNK);
    append_u16(b, 8u);
    root_size_pos = b->size;
    append_u32(b, 0u);

    append_string_pool(b, strings,
                       (uint32_t)(sizeof(strings) / sizeof(strings[0])));
    append_start_element(b, 0u, manifest_names, manifest_types,
                         manifest_values, 2u);
    if (min_sdk != 0u || target_sdk != 0u) {
        append_start_element(b, 4u, sdk_names, sdk_types, sdk_values, 2u);
        append_end_element(b, 4u);
    }
    append_start_element(b, 7u, NULL, NULL, NULL, 0u);
    append_start_element(b, 8u, activity_name, activity_type,
                         activity_value, 1u);
    append_end_element(b, 8u);
    append_end_element(b, 7u);
    append_end_element(b, 0u);

    put_u32(b->data + root_size_pos, (uint32_t)b->size);
    return b->size;
}

static size_t build_split_manifest(Buffer *b) {
    static const char *strings[] = {
        "manifest", "package", "com.apex.payback", "versionCode",
        "split", "configForSplit", "isFeatureSplit", "uses-split", "name",
        "", "config.arm64_v8a", "feature.video", "application", "hasCode"
    };
    const uint32_t root_names[] = {1u,3u,4u,5u,6u};
    const uint8_t root_types[] = {
        VALUE_STRING,VALUE_INT,VALUE_STRING,VALUE_STRING,VALUE_BOOL
    };
    const uint32_t root_values[] = {2u,304u,10u,9u,UINT32_MAX};
    const uint32_t dependency_name[] = {8u};
    const uint8_t dependency_type[] = {VALUE_STRING};
    const uint32_t dependency_value[] = {11u};
    const uint32_t app_name[] = {13u};
    const uint8_t app_type[] = {VALUE_BOOL};
    const uint32_t app_value[] = {UINT32_MAX};
    size_t root_size_pos;

    memset(b,0,sizeof(*b));
    append_u16(b,ROOT_CHUNK); append_u16(b,8u);
    root_size_pos=b->size; append_u32(b,0u);
    append_string_pool(b,strings,
        (uint32_t)(sizeof(strings)/sizeof(strings[0])));
    append_start_element(b,0u,root_names,root_types,root_values,5u);
    append_start_element(b,7u,dependency_name,dependency_type,
                         dependency_value,1u);
    append_end_element(b,7u);
    append_start_element(b,12u,app_name,app_type,app_value,1u);
    append_end_element(b,12u);
    append_end_element(b,0u);
    put_u32(b->data+root_size_pos,(uint32_t)b->size);
    return b->size;
}

static void test_split_manifest_metadata(void) {
    Buffer b;
    ApexManifestInfo info;
    size_t size=build_split_manifest(&b);
    assert(apex_manifest_parse(b.data,size,&info)==APEX_MANIFEST_OK);
    assert(strcmp(info.package_name,"com.apex.payback")==0);
    assert(info.has_split && strcmp(info.split_name,"config.arm64_v8a")==0);
    assert(info.has_config_for_split && info.config_for_split[0]=='\0');
    assert(info.has_is_feature_split && info.is_feature_split);
    assert(info.has_application && info.has_application_has_code);
    assert(info.application_has_code);
    assert(info.uses_split_count==1u);
    assert(strcmp(info.uses_splits[0],"feature.video")==0);
}

static void test_utf8_manifest_metadata(void) {
    Buffer b;
    ApexManifestInfo info;
    size_t size = build_manifest(&b, 23u, 35u, 1);

    assert(apex_manifest_parse(b.data, size, &info) == APEX_MANIFEST_OK);
    assert(strcmp(info.package_name, "com.apex.payback") == 0);
    assert(info.version_code == 304u && info.has_version_code);
    assert(info.min_sdk == 23u && info.has_min_sdk);
    assert(info.target_sdk == 35u && info.has_target_sdk);
    assert(info.has_application && info.has_activity);
    assert(info.has_native_activity);
    assert(strcmp(info.main_activity, "android.app.NativeActivity") == 0);
}

static void test_missing_and_malformed_data(void) {
    Buffer b;
    ApexManifestInfo info;
    size_t size = build_manifest(&b, 26u, 33u, 0);

    assert(apex_manifest_parse(NULL, size, &info) == APEX_MANIFEST_ERR_ARGUMENT);
    assert(apex_manifest_parse(b.data, 7u, &info) == APEX_MANIFEST_ERR_ARGUMENT);

    /* Truncated root length must fail closed and clear output. */
    put_u32(b.data + 4u, (uint32_t)size + 1u);
    memset(&info, 0xff, sizeof(info));
    assert(apex_manifest_parse(b.data, size, &info) != APEX_MANIFEST_OK);
    assert(info.package_name[0] == '\0');
    assert(info.min_sdk == 0u);
}

static void test_sdk_version_values(void) {
    Buffer b;
    ApexManifestInfo info;
    size_t size = build_manifest(&b, 26u, 33u, 0);

    assert(apex_manifest_parse(b.data, size, &info) == APEX_MANIFEST_OK);
    assert(info.min_sdk == 26u);
    assert(info.target_sdk == 33u);
    assert(!info.has_native_activity);
}


static void test_manifest_runtime_integration(void) {
    Buffer b;
    ApexAndroidRuntime runtime;
    size_t size;

    size = build_manifest(&b, 23u, 35u, 1);
    assert(apex_android_runtime_init_from_manifest(&runtime, b.data, size) ==
           APEX_ANDROID_OK);
    assert(runtime.state == APEX_ANDROID_STATE_CONFIGURED);
    assert(strcmp(runtime.package_name, "com.apex.payback") == 0);
    assert(runtime.min_sdk == 23u && runtime.target_sdk == 35u);
    assert(runtime.manifest.has_native_activity);
    assert(strcmp(runtime.manifest.main_activity,
                  "android.app.NativeActivity") == 0);

    /* Match Android's documented defaults when <uses-sdk> is absent. */
    size = build_manifest(&b, 0u, 0u, 0);
    assert(apex_android_runtime_init_from_manifest(&runtime, b.data, size) ==
           APEX_ANDROID_OK);
    assert(runtime.min_sdk == 1u && runtime.target_sdk == 1u);
    assert(!runtime.manifest.has_min_sdk);
    assert(!runtime.manifest.has_target_sdk);

    /* Invalid input clears the partially prepared session and fails closed. */
    assert(apex_android_runtime_init_from_manifest(&runtime, b.data, 7u) ==
           APEX_ANDROID_ERR_METADATA);
    assert(runtime.state == APEX_ANDROID_STATE_UNINITIALIZED);
    assert(runtime.package_name[0] == '\0');
}

int main(void) {
    test_utf8_manifest_metadata();
    test_missing_and_malformed_data();
    test_sdk_version_values();
    test_split_manifest_metadata();
    test_manifest_runtime_integration();
    puts("APEX Android binary manifest parser tests: PASS");
    return 0;
}
