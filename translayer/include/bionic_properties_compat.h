#ifndef APEX_BIONIC_PROPERTIES_COMPAT_H
#define APEX_BIONIC_PROPERTIES_COMPAT_H

#include "android_properties.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Host-side compatibility surface for a small Bionic system-property subset.
 * These are namespaced functions; guest ARM64 call trampolines are separate.
 */
typedef ApexAndroidPropertyInfo ApexBionicPropInfo;
typedef ApexAndroidPropertyReadCallback ApexBionicPropertyReadCallback;

int apex_bionic_system_property_get(const ApexAndroidPropertyStore *store,
    const char *name, char value[APEX_ANDROID_PROPERTY_VALUE_MAX]);

const ApexBionicPropInfo *apex_bionic_system_property_find(
    const ApexAndroidPropertyStore *store, const char *name);

int apex_bionic_system_property_read(const ApexBionicPropInfo *property,
    char name[APEX_ANDROID_PROPERTY_NAME_MAX],
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX]);

ApexAndroidPropertyStatus apex_bionic_system_property_read_callback(
    const ApexBionicPropInfo *property,
    ApexBionicPropertyReadCallback callback, void *cookie);

uint32_t apex_bionic_system_property_serial(
    const ApexBionicPropInfo *property);

#ifdef __cplusplus
}
#endif

#endif
