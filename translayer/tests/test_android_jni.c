#include "android_jni.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_register_and_lookup(void) {
    ApexJniRegistry registry;
    ApexJniNativeMethod methods[2];
    uint64_t address = UINT64_C(0xDEADBEEF);

    apex_jni_registry_reset(&registry);
    methods[0].name = "nativeInit";
    methods[0].signature = "()V";
    methods[0].function_address = UINT64_C(0x1000);
    methods[1].name = "nativeTick";
    methods[1].signature = "(J[BLjava/lang/String;)I";
    methods[1].function_address = UINT64_C(0x2000);

    assert(apex_jni_register_natives(&registry, "com/example/GameActivity",
                                     methods, 2u) == APEX_JNI_OK);
    assert(registry.count == 2u);
    assert(apex_jni_lookup_native(&registry, "com/example/GameActivity",
                                  "nativeInit", "()V", &address) == APEX_JNI_OK);
    assert(address == UINT64_C(0x1000));
    assert(apex_jni_lookup_native(&registry, "com/example/GameActivity",
                                  "nativeTick", "(J[BLjava/lang/String;)I",
                                  &address) == APEX_JNI_OK);
    assert(address == UINT64_C(0x2000));

    address = UINT64_C(0xDEADBEEF);
    assert(apex_jni_lookup_native(&registry, "com/example/GameActivity",
                                  "nativeTick", "(I)I", &address) ==
           APEX_JNI_ERR_NOT_FOUND);
    assert(address == 0u);
}

static void test_replacement_and_atomic_failure(void) {
    ApexJniRegistry registry;
    ApexJniNativeMethod initial;
    ApexJniNativeMethod batch[2];
    uint64_t address = 0;

    apex_jni_registry_reset(&registry);
    initial.name = "nativeStart";
    initial.signature = "()V";
    initial.function_address = UINT64_C(0x1000);
    assert(apex_jni_register_natives(&registry, "com/apex/Game",
                                     &initial, 1u) == APEX_JNI_OK);

    initial.function_address = UINT64_C(0x3000);
    assert(apex_jni_register_natives(&registry, "com/apex/Game",
                                     &initial, 1u) == APEX_JNI_OK);
    assert(registry.count == 1u);
    assert(apex_jni_lookup_native(&registry, "com/apex/Game", "nativeStart",
                                  "()V", &address) == APEX_JNI_OK);
    assert(address == UINT64_C(0x3000));

    batch[0].name = "nativeNew";
    batch[0].signature = "(I)V";
    batch[0].function_address = UINT64_C(0x4000);
    batch[1].name = "nativeStart";
    batch[1].signature = "()V";
    batch[1].function_address = UINT64_C(0x5000);
    assert(apex_jni_register_natives(&registry, "com/apex/Game", batch, 2u) ==
           APEX_JNI_OK);
    assert(registry.count == 2u);
    assert(apex_jni_lookup_native(&registry, "com/apex/Game", "nativeStart",
                                  "()V", &address) == APEX_JNI_OK);
    assert(address == UINT64_C(0x5000));
}

static void test_invalid_inputs_and_batch_atomicity(void) {
    ApexJniRegistry registry;
    ApexJniNativeMethod batch[2];
    uint64_t address = UINT64_C(0xFFFF);

    apex_jni_registry_reset(&registry);
    batch[0].name = "nativeWouldBeAdded";
    batch[0].signature = "()V";
    batch[0].function_address = UINT64_C(0x6000);
    batch[1].name = "nativeDuplicate";
    batch[1].signature = "(V)V";
    batch[1].function_address = UINT64_C(0x7000);

    assert(apex_jni_register_natives(&registry, "com/apex/Game", batch, 2u) ==
           APEX_JNI_ERR_DESCRIPTOR);
    assert(registry.count == 0u);

    batch[1].name = "nativeWouldBeAdded";
    batch[1].signature = "()V";
    assert(apex_jni_register_natives(&registry, "com/apex/Game", batch, 2u) ==
           APEX_JNI_ERR_DUPLICATE);
    assert(registry.count == 0u);

    assert(apex_jni_register_natives(&registry, "com..apex/Game",
                                     batch, 1u) == APEX_JNI_ERR_NAME);
    assert(apex_jni_register_natives(&registry, "com/apex/Game",
                                     NULL, 1u) == APEX_JNI_ERR_ARGUMENT);
    assert(apex_jni_register_natives(&registry, "com/apex/Game",
                                     batch, 0u) == APEX_JNI_ERR_ARGUMENT);

    batch[0].function_address = 0;
    assert(apex_jni_register_natives(&registry, "com/apex/Game",
                                     batch, 1u) == APEX_JNI_ERR_ARGUMENT);
    batch[0].function_address = UINT64_C(0x6000);
    batch[0].signature = "([V)V";
    assert(apex_jni_register_natives(&registry, "com/apex/Game",
                                     batch, 1u) == APEX_JNI_ERR_DESCRIPTOR);

    assert(apex_jni_lookup_native(&registry, "com/apex/Game", "nativeX",
                                  "()V", &address) == APEX_JNI_ERR_NOT_FOUND);
    assert(address == 0u);
    assert(apex_jni_lookup_native(&registry, "com/apex/Game", "nativeX",
                                  "(V)V", &address) ==
           APEX_JNI_ERR_DESCRIPTOR);
    assert(apex_jni_lookup_native(&registry, "com/apex/Game", "nativeX",
                                  "()V", NULL) == APEX_JNI_ERR_ARGUMENT);
}

static void test_capacity_and_reset(void) {
    ApexJniRegistry registry;
    ApexJniNativeMethod methods[APEX_JNI_MAX_METHODS + 1u];
    char names[APEX_JNI_MAX_METHODS + 1u][APEX_JNI_METHOD_NAME_CAPACITY];
    uint32_t i;

    apex_jni_registry_reset(&registry);
    for (i = 0; i < APEX_JNI_MAX_METHODS + 1u; ++i) {
        (void)snprintf(names[i], sizeof(names[i]), "native%03u", (unsigned)i);
        methods[i].name = names[i];
        methods[i].signature = "()V";
        methods[i].function_address = UINT64_C(0x100000) + (uint64_t)i * 4u;
    }

    assert(apex_jni_register_natives(&registry, "com/apex/Capacity",
                                     methods, APEX_JNI_MAX_METHODS) == APEX_JNI_OK);
    assert(registry.count == APEX_JNI_MAX_METHODS);
    assert(apex_jni_register_natives(&registry, "com/apex/Capacity",
                                     &methods[APEX_JNI_MAX_METHODS], 1u) ==
           APEX_JNI_ERR_LIMIT);
    assert(registry.count == APEX_JNI_MAX_METHODS);

    apex_jni_registry_reset(&registry);
    assert(registry.count == 0u);
    assert(apex_jni_status_string(APEX_JNI_OK) != NULL);
}

static void test_unregister_natives_by_class(void) {
    ApexJniRegistry registry;
    ApexJniNativeMethod methods[2];
    uint64_t address = UINT64_C(0xFFFF);

    apex_jni_registry_reset(&registry);
    methods[0].name = "nativeA";
    methods[0].signature = "()V";
    methods[0].function_address = UINT64_C(0x1000);
    methods[1].name = "nativeB";
    methods[1].signature = "(I)I";
    methods[1].function_address = UINT64_C(0x2000);
    assert(apex_jni_register_natives(&registry, "com/apex/One",
                                     methods, 2u) == APEX_JNI_OK);
    assert(apex_jni_register_natives(&registry, "com/apex/Two",
                                     methods, 1u) == APEX_JNI_OK);
    assert(apex_jni_unregister_natives(&registry, "com/apex/One") == APEX_JNI_OK);
    assert(registry.count == 1u);
    assert(apex_jni_lookup_native(&registry, "com/apex/One", "nativeA",
                                  "()V", &address) == APEX_JNI_ERR_NOT_FOUND);
    assert(address == 0u);
    assert(apex_jni_lookup_native(&registry, "com/apex/Two", "nativeA",
                                  "()V", &address) == APEX_JNI_OK);
    assert(address == UINT64_C(0x1000));
    assert(apex_jni_unregister_natives(&registry, "com/apex/One") == APEX_JNI_OK);
    assert(apex_jni_unregister_natives(&registry, "invalid//class") ==
           APEX_JNI_ERR_NAME);
    assert(registry.count == 1u);
}

int main(void) {
    test_register_and_lookup();
    test_replacement_and_atomic_failure();
    test_invalid_inputs_and_batch_atomicity();
    test_capacity_and_reset();
    test_unregister_natives_by_class();
    puts("APEX Android JNI native registry tests: PASS");
    return 0;
}
