#include "android_jni.h"

#include <stddef.h>
#include <string.h>

static size_t bounded_length(const char *text, size_t capacity) {
    size_t length = 0;
    if (text == NULL) return capacity;
    while (length < capacity && text[length] != '\0') ++length;
    return length;
}

static int is_ascii_letter(char value) {
    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z');
}

static int is_ascii_digit(char value) {
    return value >= '0' && value <= '9';
}

static int is_class_name_valid(const char *name) {
    size_t length = bounded_length(name, APEX_JNI_CLASS_NAME_CAPACITY);
    size_t i;
    int previous_was_slash = 1;

    if (length == 0 || length >= APEX_JNI_CLASS_NAME_CAPACITY) return 0;
    for (i = 0; i < length; ++i) {
        char c = name[i];
        if (c == '/') {
            if (previous_was_slash) return 0;
            previous_was_slash = 1;
        } else {
            if (!(is_ascii_letter(c) || is_ascii_digit(c) ||
                  c == '_' || c == '$')) return 0;
            previous_was_slash = 0;
        }
    }
    return !previous_was_slash;
}

static int is_method_name_valid(const char *name) {
    size_t length = bounded_length(name, APEX_JNI_METHOD_NAME_CAPACITY);
    size_t i;

    if (length == 0 || length >= APEX_JNI_METHOD_NAME_CAPACITY) return 0;
    if (!(is_ascii_letter(name[0]) || name[0] == '_' || name[0] == '$'))
        return 0;
    for (i = 1; i < length; ++i) {
        char c = name[i];
        if (!(is_ascii_letter(c) || is_ascii_digit(c) ||
              c == '_' || c == '$')) return 0;
    }
    return 1;
}

static int parse_descriptor_type(const char **cursor, int allow_void) {
    const char *p;
    unsigned dimensions = 0;
    char type;

    if (cursor == NULL || *cursor == NULL) return 0;
    p = *cursor;
    while (*p == '[') {
        ++dimensions;
        ++p;
        if (dimensions > 16u) return 0;
    }

    type = *p;
    if (type == 'L') {
        int has_name = 0;
        ++p;
        while (*p != '\0' && *p != ';') {
            char c = *p;
            if (!(is_ascii_letter(c) || is_ascii_digit(c) ||
                  c == '_' || c == '$' || c == '/')) return 0;
            has_name = 1;
            ++p;
        }
        if (!has_name || *p != ';') return 0;
        *cursor = p + 1;
        return 1;
    }

    if (type == 'V') {
        if (!allow_void || dimensions != 0u) return 0;
        *cursor = p + 1;
        return 1;
    }

    if (type == 'B' || type == 'C' || type == 'D' || type == 'F' ||
        type == 'I' || type == 'J' || type == 'S' || type == 'Z') {
        *cursor = p + 1;
        return 1;
    }
    return 0;
}

static int is_method_signature_valid(const char *signature) {
    const char *p;
    size_t length = bounded_length(signature, APEX_JNI_SIGNATURE_CAPACITY);

    if (length < 3u || length >= APEX_JNI_SIGNATURE_CAPACITY ||
        signature[0] != '(') return 0;

    p = signature + 1;
    while (*p != '\0' && *p != ')') {
        if (!parse_descriptor_type(&p, 0)) return 0;
    }
    if (*p != ')') return 0;
    ++p;
    if (!parse_descriptor_type(&p, 1)) return 0;
    return *p == '\0';
}

static void copy_text(char *destination, const char *source, size_t length) {
    memcpy(destination, source, length);
    destination[length] = '\0';
}

static int same_key(const ApexJniRegisteredMethod *entry,
                    const char *class_name, const char *method_name,
                    const char *signature) {
    return strcmp(entry->class_name, class_name) == 0 &&
           strcmp(entry->name, method_name) == 0 &&
           strcmp(entry->signature, signature) == 0;
}

static int find_entry(const ApexJniRegistry *registry,
                      const char *class_name, const char *method_name,
                      const char *signature) {
    uint32_t i;
    for (i = 0; i < registry->count; ++i) {
        if (same_key(&registry->entries[i], class_name,
                     method_name, signature)) return (int)i;
    }
    return -1;
}

ApexJniStatus apex_jni_register_natives(ApexJniRegistry *registry,
    const char *class_name, const ApexJniNativeMethod *methods,
    uint32_t method_count) {
    uint32_t i;
    uint32_t j;
    uint32_t additions = 0;

    if (registry == NULL || class_name == NULL || methods == NULL ||
        method_count == 0u) return APEX_JNI_ERR_ARGUMENT;
    if (registry->count > APEX_JNI_MAX_METHODS) return APEX_JNI_ERR_CORRUPT;
    if (!is_class_name_valid(class_name)) return APEX_JNI_ERR_NAME;
    if (method_count > APEX_JNI_MAX_METHODS) return APEX_JNI_ERR_LIMIT;

    /* Validate the complete batch before mutating registry state. */
    for (i = 0; i < method_count; ++i) {
        size_t name_length;
        size_t signature_length;

        if (methods[i].name == NULL || methods[i].signature == NULL ||
            methods[i].function_address == 0u) return APEX_JNI_ERR_ARGUMENT;

        name_length = bounded_length(methods[i].name,
                                     APEX_JNI_METHOD_NAME_CAPACITY);
        signature_length = bounded_length(methods[i].signature,
                                           APEX_JNI_SIGNATURE_CAPACITY);
        if (!is_method_name_valid(methods[i].name))
            return APEX_JNI_ERR_NAME;
        if (!is_method_signature_valid(methods[i].signature))
            return APEX_JNI_ERR_DESCRIPTOR;
        if (name_length >= APEX_JNI_METHOD_NAME_CAPACITY ||
            signature_length >= APEX_JNI_SIGNATURE_CAPACITY)
            return APEX_JNI_ERR_LIMIT;

        for (j = 0; j < i; ++j) {
            if (strcmp(methods[i].name, methods[j].name) == 0 &&
                strcmp(methods[i].signature, methods[j].signature) == 0)
                return APEX_JNI_ERR_DUPLICATE;
        }
        if (find_entry(registry, class_name, methods[i].name,
                       methods[i].signature) < 0) ++additions;
    }

    if ((uint64_t)registry->count + (uint64_t)additions >
        (uint64_t)APEX_JNI_MAX_METHODS) return APEX_JNI_ERR_LIMIT;

    for (i = 0; i < method_count; ++i) {
        int index = find_entry(registry, class_name, methods[i].name,
                               methods[i].signature);
        ApexJniRegisteredMethod *entry;

        if (index >= 0) {
            entry = &registry->entries[(uint32_t)index];
        } else {
            entry = &registry->entries[registry->count++];
            copy_text(entry->class_name, class_name, strlen(class_name));
            copy_text(entry->name, methods[i].name, strlen(methods[i].name));
            copy_text(entry->signature, methods[i].signature,
                      strlen(methods[i].signature));
        }
        entry->function_address = methods[i].function_address;
    }
    return APEX_JNI_OK;
}

ApexJniStatus apex_jni_lookup_native(const ApexJniRegistry *registry,
    const char *class_name, const char *method_name,
    const char *signature, uint64_t *out_guest_address) {
    int index;

    if (out_guest_address != NULL) *out_guest_address = 0;
    if (registry == NULL || class_name == NULL || method_name == NULL ||
        signature == NULL || out_guest_address == NULL)
        return APEX_JNI_ERR_ARGUMENT;
    if (registry->count > APEX_JNI_MAX_METHODS) return APEX_JNI_ERR_CORRUPT;
    if (!is_class_name_valid(class_name) ||
        !is_method_name_valid(method_name)) return APEX_JNI_ERR_NAME;
    if (!is_method_signature_valid(signature)) return APEX_JNI_ERR_DESCRIPTOR;

    index = find_entry(registry, class_name, method_name, signature);
    if (index < 0) return APEX_JNI_ERR_NOT_FOUND;
    *out_guest_address = registry->entries[(uint32_t)index].function_address;
    return APEX_JNI_OK;
}

ApexJniStatus apex_jni_unregister_natives(ApexJniRegistry *registry,
    const char *class_name) {
    uint32_t read_index, write_index = 0u;
    if (registry == NULL || class_name == NULL) return APEX_JNI_ERR_ARGUMENT;
    if (registry->count > APEX_JNI_MAX_METHODS) return APEX_JNI_ERR_CORRUPT;
    if (!is_class_name_valid(class_name)) return APEX_JNI_ERR_NAME;

    /* Compact in place; no allocation and no partial mutation on validation failure. */
    for (read_index = 0u; read_index < registry->count; ++read_index) {
        ApexJniRegisteredMethod *entry = &registry->entries[read_index];
        if (strcmp(entry->class_name, class_name) != 0) {
            if (write_index != read_index)
                registry->entries[write_index] = *entry;
            ++write_index;
        }
    }
    if (write_index < registry->count) {
        memset(&registry->entries[write_index], 0,
               (size_t)(registry->count - write_index) *
               sizeof(registry->entries[0]));
    }
    registry->count = write_index;
    return APEX_JNI_OK;
}

void apex_jni_registry_reset(ApexJniRegistry *registry) {
    if (registry != NULL) memset(registry, 0, sizeof(*registry));
}

const char *apex_jni_status_string(ApexJniStatus status) {
    switch (status) {
        case APEX_JNI_OK: return "ok";
        case APEX_JNI_ERR_ARGUMENT: return "invalid argument";
        case APEX_JNI_ERR_LIMIT: return "registry capacity or string limit exceeded";
        case APEX_JNI_ERR_NAME: return "invalid JNI class or method name";
        case APEX_JNI_ERR_DESCRIPTOR: return "invalid JNI method descriptor";
        case APEX_JNI_ERR_DUPLICATE: return "duplicate method in registration batch";
        case APEX_JNI_ERR_NOT_FOUND: return "native method not registered";
        case APEX_JNI_ERR_CORRUPT: return "registry state is corrupt";
        default: return "unknown JNI status";
    }
}
