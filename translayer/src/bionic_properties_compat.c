#include "bionic_properties_compat.h"

#include <string.h>

int apex_bionic_system_property_get(const ApexAndroidPropertyStore *store,
    const char *name, char value[APEX_ANDROID_PROPERTY_VALUE_MAX]) {
    return apex_android_property_get(store, name, value);
}

const ApexBionicPropInfo *apex_bionic_system_property_find(
    const ApexAndroidPropertyStore *store, const char *name) {
    return apex_android_property_find(store, name);
}

int apex_bionic_system_property_read(const ApexBionicPropInfo *property,
    char name[APEX_ANDROID_PROPERTY_NAME_MAX],
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX]) {
    int32_t serial;
    size_t value_length;

    if (name != NULL) name[0] = '\0';
    if (value != NULL) value[0] = '\0';
    if (property == NULL || name == NULL || value == NULL) return -1;

    serial = apex_android_property_read(property, name, value);
    if (serial < 0) return -1;
    value_length = strlen(value);
    if (value_length > (size_t)INT32_MAX) return -1;
    return (int)value_length;
}

ApexAndroidPropertyStatus apex_bionic_system_property_read_callback(
    const ApexBionicPropInfo *property,
    ApexBionicPropertyReadCallback callback, void *cookie) {
    return apex_android_property_read_callback(property, callback, cookie);
}

uint32_t apex_bionic_system_property_serial(
    const ApexBionicPropInfo *property) {
    return property != NULL ? property->serial : 0u;
}
