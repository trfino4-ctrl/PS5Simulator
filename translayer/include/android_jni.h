#ifndef APEX_ANDROID_JNI_H
#define APEX_ANDROID_JNI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_JNI_MAX_METHODS 128u
#define APEX_JNI_CLASS_NAME_CAPACITY 128u
#define APEX_JNI_METHOD_NAME_CAPACITY 96u
#define APEX_JNI_SIGNATURE_CAPACITY 128u

typedef enum {
    APEX_JNI_OK = 0,
    APEX_JNI_ERR_ARGUMENT = -400,
    APEX_JNI_ERR_LIMIT = -401,
    APEX_JNI_ERR_NAME = -402,
    APEX_JNI_ERR_DESCRIPTOR = -403,
    APEX_JNI_ERR_DUPLICATE = -404,
    APEX_JNI_ERR_NOT_FOUND = -405,
    APEX_JNI_ERR_CORRUPT = -406
} ApexJniStatus;

/*
 * A guest-side native method declaration. function_address is an AArch64
 * guest virtual address, never a host function pointer.
 */
typedef struct {
    const char *name;
    const char *signature;
    uint64_t function_address;
} ApexJniNativeMethod;

typedef struct {
    char class_name[APEX_JNI_CLASS_NAME_CAPACITY];
    char name[APEX_JNI_METHOD_NAME_CAPACITY];
    char signature[APEX_JNI_SIGNATURE_CAPACITY];
    uint64_t function_address;
} ApexJniRegisteredMethod;

/*
 * Keep this registry in the long-lived runtime object, not on a small PS4
 * thread stack. Access must be serialized by the caller until the runtime's
 * threading layer provides its lock implementation.
 */
typedef struct {
    uint32_t count;
    ApexJniRegisteredMethod entries[APEX_JNI_MAX_METHODS];
} ApexJniRegistry;

/*
 * Register a batch for one JNI internal class name (for example
 * "com/example/GameActivity"). Validation and capacity checks happen before
 * any entry is changed, so a failed batch leaves the registry untouched.
 * Re-registering an existing name+signature replaces its guest address.
 */
ApexJniStatus apex_jni_register_natives(ApexJniRegistry *registry,
    const char *class_name, const ApexJniNativeMethod *methods,
    uint32_t method_count);

/* Resolve an exact class/name/signature tuple to an AArch64 guest address. */
ApexJniStatus apex_jni_lookup_native(const ApexJniRegistry *registry,
    const char *class_name, const char *method_name,
    const char *signature, uint64_t *out_guest_address);

/* Remove every native binding registered for one class (JNI UnregisterNatives). */
ApexJniStatus apex_jni_unregister_natives(ApexJniRegistry *registry,
    const char *class_name);

void apex_jni_registry_reset(ApexJniRegistry *registry);
const char *apex_jni_status_string(ApexJniStatus status);

#ifdef __cplusplus
}
#endif

#endif
