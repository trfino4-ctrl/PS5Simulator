#ifndef APEX_ANDROID_PROPERTIES_H
#define APEX_ANDROID_PROPERTIES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_PROPERTY_MAX_COUNT 96u
#define APEX_ANDROID_PROPERTY_NAME_MAX 32u
#define APEX_ANDROID_PROPERTY_VALUE_MAX 92u

typedef enum {
    APEX_PROPERTY_OK = 0,
    APEX_PROPERTY_ERR_ARGUMENT = -700,
    APEX_PROPERTY_ERR_NAME = -701,
    APEX_PROPERTY_ERR_VALUE = -702,
    APEX_PROPERTY_ERR_LIMIT = -703,
    APEX_PROPERTY_ERR_NOT_FOUND = -704
} ApexAndroidPropertyStatus;

typedef struct {
    char name[APEX_ANDROID_PROPERTY_NAME_MAX];
    char value[APEX_ANDROID_PROPERTY_VALUE_MAX];
    uint32_t serial;
} ApexAndroidPropertyInfo;

typedef struct {
    uint32_t count;
    ApexAndroidPropertyInfo entries[APEX_ANDROID_PROPERTY_MAX_COUNT];
} ApexAndroidPropertyStore;

typedef void (*ApexAndroidPropertyReadCallback)(
    void *cookie, const char *name, const char *value, uint32_t serial);

void apex_android_property_store_reset(ApexAndroidPropertyStore *store);
ApexAndroidPropertyStatus apex_android_property_set(
    ApexAndroidPropertyStore *store, const char *name, const char *value);

/* Returns the value length, zero when the property does not exist, negative on error. */
int apex_android_property_get(const ApexAndroidPropertyStore *store,
    const char *name, char out_value[APEX_ANDROID_PROPERTY_VALUE_MAX]);

/* Pointer is borrowed from the store and remains valid until store mutation/reset. */
const ApexAndroidPropertyInfo *apex_android_property_find(
    const ApexAndroidPropertyStore *store, const char *name);

/* Copies optional outputs and returns the property's serial, or a negative status. */
int32_t apex_android_property_read(const ApexAndroidPropertyInfo *property,
    char out_name[APEX_ANDROID_PROPERTY_NAME_MAX],
    char out_value[APEX_ANDROID_PROPERTY_VALUE_MAX]);

ApexAndroidPropertyStatus apex_android_property_read_callback(
    const ApexAndroidPropertyInfo *property,
    ApexAndroidPropertyReadCallback callback, void *cookie);

const char *apex_android_property_status_string(
    ApexAndroidPropertyStatus status);

#ifdef __cplusplus
}
#endif

#endif
