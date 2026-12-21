#include "android_properties.h"

#include <stddef.h>
#include <string.h>

static size_t bounded_length(const char *text, size_t capacity) {
    size_t length = 0;
    if (text == NULL) return capacity;
    while (length < capacity && text[length] != '\0') ++length;
    return length;
}

static int is_ascii_alnum(char c) {
    return (c >= 'A' && c <= 'Z') ||
           (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9');
}

static int valid_property_name(const char *name) {
    size_t length = bounded_length(name, APEX_ANDROID_PROPERTY_NAME_MAX);
    size_t i;
    int segment_start = 1;

    if (length == 0u || length >= APEX_ANDROID_PROPERTY_NAME_MAX) return 0;
    for (i = 0; i < length; ++i) {
        char c = name[i];
        if (c == '.') {
            if (segment_start) return 0;
            segment_start = 1;
        } else if (is_ascii_alnum(c) || c == '_' || c == '-') {
            segment_start = 0;
        } else {
            return 0;
        }
    }
    return !segment_start;
}

static int find_index(const ApexAndroidPropertyStore *store,
                      const char *name) {
    uint32_t i;
    for (i = 0; i < store->count; ++i) {
        if (strcmp(store->entries[i].name, name) == 0) return (int)i;
    }
    return -1;
}

void apex_android_property_store_reset(ApexAndroidPropertyStore *store) {
    if (store != NULL) memset(store, 0, sizeof(*store));
}

ApexAndroidPropertyStatus apex_android_property_set(
    ApexAndroidPropertyStore *store, const char *name, const char *value) {
    size_t name_length;
    size_t value_length;
    int index;
    ApexAndroidPropertyInfo *entry;

    if (store == NULL || name == NULL || value == NULL)
        return APEX_PROPERTY_ERR_ARGUMENT;
    if (store->count > APEX_ANDROID_PROPERTY_MAX_COUNT)
        return APEX_PROPERTY_ERR_LIMIT;
    if (!valid_property_name(name)) return APEX_PROPERTY_ERR_NAME;

    name_length = strlen(name);
    value_length = bounded_length(value, APEX_ANDROID_PROPERTY_VALUE_MAX);
    if (value_length >= APEX_ANDROID_PROPERTY_VALUE_MAX)
        return APEX_PROPERTY_ERR_VALUE;

    index = find_index(store, name);
    if (index >= 0) {
        entry = &store->entries[(uint32_t)index];
        memcpy(entry->value, value, value_length + 1u);
        ++entry->serial;
        if (entry->serial == 0u) entry->serial = 1u;
        return APEX_PROPERTY_OK;
    }

    if (store->count >= APEX_ANDROID_PROPERTY_MAX_COUNT)
        return APEX_PROPERTY_ERR_LIMIT;

    entry = &store->entries[store->count++];
    memset(entry, 0, sizeof(*entry));
    memcpy(entry->name, name, name_length + 1u);
    memcpy(entry->value, value, value_length + 1u);
    entry->serial = 1u;
    return APEX_PROPERTY_OK;
}

int apex_android_property_get(const ApexAndroidPropertyStore *store,
    const char *name, char out_value[APEX_ANDROID_PROPERTY_VALUE_MAX]) {
    int index;
    size_t length;

    if (out_value != NULL) out_value[0] = '\0';
    if (store == NULL || name == NULL || out_value == NULL)
        return APEX_PROPERTY_ERR_ARGUMENT;
    if (store->count > APEX_ANDROID_PROPERTY_MAX_COUNT ||
        !valid_property_name(name)) return APEX_PROPERTY_ERR_NAME;

    index = find_index(store, name);
    if (index < 0) return 0;
    length = strlen(store->entries[(uint32_t)index].value);
    memcpy(out_value, store->entries[(uint32_t)index].value, length + 1u);
    return (int)length;
}

const ApexAndroidPropertyInfo *apex_android_property_find(
    const ApexAndroidPropertyStore *store, const char *name) {
    int index;
    if (store == NULL || name == NULL ||
        store->count > APEX_ANDROID_PROPERTY_MAX_COUNT ||
        !valid_property_name(name)) return NULL;
    index = find_index(store, name);
    if (index < 0) return NULL;
    return &store->entries[(uint32_t)index];
}

int32_t apex_android_property_read(const ApexAndroidPropertyInfo *property,
    char out_name[APEX_ANDROID_PROPERTY_NAME_MAX],
    char out_value[APEX_ANDROID_PROPERTY_VALUE_MAX]) {
    if (out_name != NULL) out_name[0] = '\0';
    if (out_value != NULL) out_value[0] = '\0';
    if (property == NULL) return APEX_PROPERTY_ERR_ARGUMENT;
    if (out_name != NULL)
        memcpy(out_name, property->name, strlen(property->name) + 1u);
    if (out_value != NULL)
        memcpy(out_value, property->value, strlen(property->value) + 1u);
    return (int32_t)property->serial;
}

ApexAndroidPropertyStatus apex_android_property_read_callback(
    const ApexAndroidPropertyInfo *property,
    ApexAndroidPropertyReadCallback callback, void *cookie) {
    if (property == NULL || callback == NULL)
        return APEX_PROPERTY_ERR_ARGUMENT;
    callback(cookie, property->name, property->value, property->serial);
    return APEX_PROPERTY_OK;
}

const char *apex_android_property_status_string(
    ApexAndroidPropertyStatus status) {
    switch (status) {
        case APEX_PROPERTY_OK: return "ok";
        case APEX_PROPERTY_ERR_ARGUMENT: return "invalid argument";
        case APEX_PROPERTY_ERR_NAME: return "invalid property name";
        case APEX_PROPERTY_ERR_VALUE: return "property value too long";
        case APEX_PROPERTY_ERR_LIMIT: return "property store capacity or state limit exceeded";
        case APEX_PROPERTY_ERR_NOT_FOUND: return "property not found";
        default: return "unknown property status";
    }
}
