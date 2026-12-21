#include "bionic_properties_compat.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    unsigned called;
    char name[APEX_ANDROID_PROPERTY_NAME_MAX];
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX];
    uint32_t serial;
} PropertyCallbackCapture;

static void capture_property(void *cookie, const char *name,
                             const char *value, uint32_t serial) {
    PropertyCallbackCapture *capture = (PropertyCallbackCapture *)cookie;
    ++capture->called;
    (void)snprintf(capture->name, sizeof(capture->name), "%s", name);
    (void)snprintf(capture->value, sizeof(capture->value), "%s", value);
    capture->serial = serial;
}

static void test_get_find_read_and_serial(void) {
    ApexAndroidPropertyStore store;
    const ApexBionicPropInfo *property;
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX];
    char name[APEX_ANDROID_PROPERTY_NAME_MAX];

    apex_android_property_store_reset(&store);
    assert(apex_android_property_set(&store, "ro.product.cpu.abi",
                                     "x86_64") == APEX_PROPERTY_OK);
    assert(apex_android_property_set(&store, "ro.build.version.sdk",
                                     "35") == APEX_PROPERTY_OK);

    assert(apex_bionic_system_property_get(&store, "ro.product.cpu.abi",
                                           value) == 6);
    assert(strcmp(value, "x86_64") == 0);
    assert(apex_bionic_system_property_get(&store, "ro.not.present",
                                           value) == 0);
    assert(value[0] == '\0');

    property = apex_bionic_system_property_find(&store,
                                                 "ro.product.cpu.abi");
    assert(property != NULL);
    assert(apex_bionic_system_property_serial(property) == 1u);
    assert(apex_bionic_system_property_read(property, name, value) == 6);
    assert(strcmp(name, "ro.product.cpu.abi") == 0);
    assert(strcmp(value, "x86_64") == 0);

    assert(apex_android_property_set(&store, "ro.product.cpu.abi",
                                     "arm64-v8a") == APEX_PROPERTY_OK);
    assert(apex_bionic_system_property_serial(property) == 2u);
    assert(apex_bionic_system_property_read(property, name, value) == 9);
    assert(strcmp(value, "arm64-v8a") == 0);

    assert(apex_bionic_system_property_find(&store, "ro.unknown") == NULL);
    assert(apex_bionic_system_property_serial(NULL) == 0u);
}

static void test_callback_and_invalid_arguments(void) {
    ApexAndroidPropertyStore store;
    const ApexBionicPropInfo *property;
    PropertyCallbackCapture capture;
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX];
    char name[APEX_ANDROID_PROPERTY_NAME_MAX];

    apex_android_property_store_reset(&store);
    memset(&capture, 0, sizeof(capture));
    assert(apex_android_property_set(&store, "ro.apex.runtime", "ready") ==
           APEX_PROPERTY_OK);
    property = apex_bionic_system_property_find(&store, "ro.apex.runtime");
    assert(property != NULL);

    assert(apex_bionic_system_property_read_callback(
        property, capture_property, &capture) == APEX_PROPERTY_OK);
    assert(capture.called == 1u);
    assert(strcmp(capture.name, "ro.apex.runtime") == 0);
    assert(strcmp(capture.value, "ready") == 0);
    assert(capture.serial == 1u);

    assert(apex_bionic_system_property_get(NULL, "ro.apex.runtime", value) ==
           APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_bionic_system_property_get(&store, NULL, value) ==
           APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_bionic_system_property_get(&store, "ro.apex.runtime", NULL) ==
           APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_bionic_system_property_read(NULL, name, value) == -1);
    assert(apex_bionic_system_property_read(property, NULL, value) == -1);
    assert(apex_bionic_system_property_read(property, name, NULL) == -1);
    assert(apex_bionic_system_property_read_callback(
        NULL, capture_property, &capture) == APEX_PROPERTY_ERR_ARGUMENT);
    assert(apex_bionic_system_property_read_callback(
        property, NULL, &capture) == APEX_PROPERTY_ERR_ARGUMENT);
}

int main(void) {
    test_get_find_read_and_serial();
    test_callback_and_invalid_arguments();
    puts("APEX Bionic system property compatibility tests: PASS");
    return 0;
}
