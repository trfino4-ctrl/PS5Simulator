#include "android_properties.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned called;
    char name[APEX_ANDROID_PROPERTY_NAME_MAX];
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX];
    uint32_t serial;
} CallbackCapture;

static void capture_callback(void *cookie, const char *name,
                             const char *value, uint32_t serial) {
    CallbackCapture *capture = (CallbackCapture *)cookie;
    ++capture->called;
    (void)snprintf(capture->name, sizeof(capture->name), "%s", name);
    (void)snprintf(capture->value, sizeof(capture->value), "%s", value);
    capture->serial = serial;
}

static void test_set_get_find_read_and_callback(void) {
    ApexAndroidPropertyStore store;
    const ApexAndroidPropertyInfo *property;
    CallbackCapture capture;
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX];
    char name[APEX_ANDROID_PROPERTY_NAME_MAX];

    apex_android_property_store_reset(&store);
    memset(&capture, 0, sizeof(capture));

    assert(apex_android_property_set(&store, "ro.product.cpu.abi",
                                     "arm64-v8a") == APEX_PROPERTY_OK);
    assert(store.count == 1u);
    assert(apex_android_property_get(&store, "ro.product.cpu.abi", value) ==
           (int)strlen("arm64-v8a"));
    assert(strcmp(value, "arm64-v8a") == 0);
    assert(apex_android_property_get(&store, "ro.missing.value", value) == 0);
    assert(value[0] == '\0');

    property = apex_android_property_find(&store, "ro.product.cpu.abi");
    assert(property != NULL);
    assert(apex_android_property_read(property, name, value) == 1);
    assert(strcmp(name, "ro.product.cpu.abi") == 0);
    assert(strcmp(value, "arm64-v8a") == 0);

    assert(apex_android_property_read_callback(property, capture_callback,
                                               &capture) == APEX_PROPERTY_OK);
    assert(capture.called == 1u);
    assert(strcmp(capture.name, "ro.product.cpu.abi") == 0);
    assert(strcmp(capture.value, "arm64-v8a") == 0);
    assert(capture.serial == 1u);

    assert(apex_android_property_set(&store, "ro.product.cpu.abi",
                                     "x86_64") == APEX_PROPERTY_OK);
    assert(store.count == 1u);
    assert(apex_android_property_get(&store, "ro.product.cpu.abi", value) == 6);
    assert(strcmp(value, "x86_64") == 0);
    property = apex_android_property_find(&store, "ro.product.cpu.abi");
    assert(property != NULL && property->serial == 2u);
}

static void test_validation_and_limits(void) {
    ApexAndroidPropertyStore store;
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX];
    char long_value[APEX_ANDROID_PROPERTY_VALUE_MAX + 1u];
    char name[APEX_ANDROID_PROPERTY_NAME_MAX];

    apex_android_property_store_reset(&store);
    memset(long_value, 'x', sizeof(long_value));
    long_value[sizeof(long_value) - 1u] = '\0';

    assert(apex_android_property_set(NULL, "ro.test", "1") ==
           APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_android_property_set(&store, NULL, "1") ==
           APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_android_property_set(&store, "ro.test", NULL) ==
           APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_android_property_set(&store, "", "1") ==
           APEX_PROPERTY_ERR_NAME);
    assert(apex_android_property_set(&store, ".ro.test", "1") ==
           APEX_PROPERTY_ERR_NAME);
    assert(apex_android_property_set(&store, "ro..test", "1") ==
           APEX_PROPERTY_ERR_NAME);
    assert(apex_android_property_set(&store, "ro.test.", "1") ==
           APEX_PROPERTY_ERR_NAME);
    assert(apex_android_property_set(&store, "ro test", "1") ==
           APEX_PROPERTY_ERR_NAME);
    assert(apex_android_property_set(&store, "ro.test", long_value) ==
           APEX_PROPERTY_ERR_VALUE);
    assert(apex_android_property_get(&store, "bad name", value) ==
           APEX_PROPERTY_ERR_NAME);
    assert(value[0] == '\0');
    assert(apex_android_property_get(&store, "ro.test", NULL) ==
           APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_android_property_find(&store, "ro.missing") == NULL);
    assert(apex_android_property_read(NULL, name, value) ==
           APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_android_property_read_callback(NULL, capture_callback, NULL) ==
           APEX_PROPERTY_ERR_ARGUMENT);

    for (unsigned i = 0; i < APEX_ANDROID_PROPERTY_MAX_COUNT; ++i) {
        char property_name[APEX_ANDROID_PROPERTY_NAME_MAX];
        (void)snprintf(property_name, sizeof(property_name), "test.p%02u",
                       i);
        assert(apex_android_property_set(&store, property_name, "1") ==
               APEX_PROPERTY_OK);
    }
    assert(store.count == APEX_ANDROID_PROPERTY_MAX_COUNT);
    assert(apex_android_property_set(&store, "test.overflow", "1") ==
           APEX_PROPERTY_ERR_LIMIT);

    apex_android_property_store_reset(&store);
    assert(store.count == 0u);
    assert(apex_android_property_status_string(APEX_PROPERTY_OK) != NULL);
}

int main(void) {
    test_set_get_find_read_and_callback();
    test_validation_and_limits();
    puts("APEX Android system property tests: PASS");
    return 0;
}
