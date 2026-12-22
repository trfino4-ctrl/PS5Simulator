#include "android_dex_vm.h"
#include "android_art.h"
#include "android_dex.h"
#include <zlib.h>

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ApexAndroidDexVmStatus run(const uint16_t *code, uint32_t code_count,
    uint32_t *registers, uint32_t register_count, uint32_t budget,
    ApexAndroidDexVmResult *result) {
    ApexAndroidDexVmConfig config;
    config.code_units = code;
    config.code_unit_count = code_count;
    config.registers = registers;
    config.wide_registers = NULL;
    config.register_count = register_count;
    config.instruction_budget = budget;
    config.invoke_callback = NULL;
    config.invoke_user_data = NULL;
    config.shared_budget_remaining = NULL;
    config.object_callback = NULL;
    config.object_user_data = NULL;
    return apex_android_dex_vm_execute(&config, result);
}


typedef struct {
    uint32_t expected_method;
    uint32_t expected_count;
    uint32_t expected_arguments[5];
    uint32_t return_value;
    uint64_t return_value_wide;
    uint8_t return_is_wide;
    uint32_t calls;
} InvokeFixture;

static ApexAndroidDexVmStatus test_invoke_callback(
    void *user_data, uint8_t opcode, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    uint32_t *out_return_value, uint64_t *out_return_value_wide,
    uint8_t *out_return_is_void, uint8_t *out_return_is_wide) {
    InvokeFixture *fixture = (InvokeFixture *)user_data;
    uint32_t i;
    assert(fixture != NULL);
    assert(opcode == 0x71u || opcode == 0x77u);
    assert(method_idx == fixture->expected_method);
    assert(argument_count == fixture->expected_count);
    for (i = 0u; i < argument_count; ++i)
        assert(arguments[i] == fixture->expected_arguments[i]);
    ++fixture->calls;
    *out_return_value = fixture->return_value;
    *out_return_value_wide = fixture->return_value_wide;
    *out_return_is_void = 0u;
    *out_return_is_wide = fixture->return_is_wide;
    return APEX_ANDROID_DEX_VM_OK;
}


static void test_invoke_move_result_wide(void) {
    const uint16_t code[] = {
        UINT16_C(0x0071), UINT16_C(0x0008), UINT16_C(0x0000),
        UINT16_C(0x000b), /* move-result-wide v0 */
        UINT16_C(0x0010)  /* return-wide v0 */
    };
    uint32_t registers[2] = {0u, 0u};
    uint64_t wide[2] = {0u, 0u};
    ApexAndroidDexVmConfig config;
    ApexAndroidDexVmResult result;
    InvokeFixture fixture = {8u, 0u, {0u,0u,0u,0u,0u}, 0u,
                             UINT64_C(0x123456789abcdef0), 1u, 0u};
    memset(&config, 0, sizeof(config));
    config.code_units = code;
    config.code_unit_count = (uint32_t)(sizeof(code) / sizeof(code[0]));
    config.registers = registers;
    config.wide_registers = wide;
    config.register_count = 2u;
    config.instruction_budget = 16u;
    config.invoke_callback = test_invoke_callback;
    config.invoke_user_data = &fixture;
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_is_wide);
    assert(result.return_value_wide == UINT64_C(0x123456789abcdef0));
    assert(wide[0] == UINT64_C(0x123456789abcdef0));
    assert(fixture.calls == 1u);
}

static void test_invoke_static_and_range_dispatch(void) {
    /* const v0=4, v1=9; invoke-static {v0,v1}, method@3; move-result v2; return v2 */
    const uint16_t short_code[] = {
        UINT16_C(0x4012), /* const/4 v0, #4 */
        UINT16_C(0x0113), UINT16_C(0x0009), /* const/16 v1, #9 */
        UINT16_C(0x2071), UINT16_C(0x0003), UINT16_C(0x0010),
        UINT16_C(0x020a), UINT16_C(0x020f)
    };
    /* invoke-static/range {v1 .. v2}, method@7; move-result v0; return v0 */
    const uint16_t range_code[] = {
        UINT16_C(0x0277), UINT16_C(0x0007), UINT16_C(0x0001),
        UINT16_C(0x000a), UINT16_C(0x000f)
    };
    uint32_t registers[3] = {0u, 4u, 9u};
    ApexAndroidDexVmConfig config;
    ApexAndroidDexVmResult result;
    InvokeFixture fixture = {3u, 2u, {4u, 9u, 0u, 0u, 0u}, 13u, 0u, 0u, 0u};

    memset(&config, 0, sizeof(config));
    config.code_units = short_code;
    config.code_unit_count = (uint32_t)(sizeof(short_code) / sizeof(short_code[0]));
    config.registers = registers;
    config.register_count = 3u;
    config.instruction_budget = 32u;
    config.invoke_callback = test_invoke_callback;
    config.invoke_user_data = &fixture;
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_value == 13u && fixture.calls == 1u);

    fixture.expected_method = 7u;
    fixture.expected_arguments[0] = 4u;
    fixture.expected_arguments[1] = 9u;
    fixture.calls = 0u;
    /* The range-form test starts with its own register inputs, not the
       result register left behind by the preceding invoke test. */
    registers[0] = 0u;
    registers[1] = 4u;
    registers[2] = 9u;
    config.code_units = range_code;
    config.code_unit_count = (uint32_t)(sizeof(range_code) / sizeof(range_code[0]));
    config.register_count = 3u;
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_value == 13u && fixture.calls == 1u);
}

static void test_invoke_requires_dispatcher_and_immediate_result(void) {
    const uint16_t invoke[] = {
        UINT16_C(0x0071), UINT16_C(0x0001), UINT16_C(0x0000),
        UINT16_C(0x000a), UINT16_C(0x000f)
    };
    uint32_t registers[1] = {0u};
    ApexAndroidDexVmResult result;
    assert(run(invoke, 5u, registers, 1u, 16u, &result) ==
           APEX_ANDROID_DEX_VM_ERR_INVOKE);
}

typedef struct {
    uint32_t calls;
    uint64_t static_value;
} ObjectFixture;

static ApexAndroidDexVmStatus test_object_callback(
    void *user_data, uint8_t operation, uint32_t object_ref,
    uint32_t member_index, uint32_t argument, uint64_t value,
    uint64_t *out_value) {
    ObjectFixture *fixture = (ObjectFixture *)user_data;
    assert(fixture != NULL && out_value != NULL);
    ++fixture->calls;
    switch (operation) {
        case APEX_ANDROID_DEX_OBJECT_NEW_INSTANCE:
            assert(object_ref == 0u && member_index == 7u);
            *out_value = 100u;
            return APEX_ANDROID_DEX_VM_OK;
        case APEX_ANDROID_DEX_OBJECT_NEW_ARRAY:
            assert(object_ref == 0u && member_index == 9u && argument == 3u);
            *out_value = 200u;
            return APEX_ANDROID_DEX_VM_OK;
        case APEX_ANDROID_DEX_OBJECT_ARRAY_SET:
            assert(object_ref == 200u && member_index == 2u);
            assert(argument == APEX_ANDROID_DEX_VALUE_INT && value == 13u);
            *out_value = 0u;
            return APEX_ANDROID_DEX_VM_OK;
        case APEX_ANDROID_DEX_OBJECT_ARRAY_GET:
            assert(object_ref == 200u && member_index == 2u);
            assert(argument == APEX_ANDROID_DEX_VALUE_INT);
            *out_value = 13u;
            return APEX_ANDROID_DEX_VM_OK;
        case APEX_ANDROID_DEX_OBJECT_ARRAY_LENGTH:
            assert(object_ref == 200u);
            *out_value = 3u;
            return APEX_ANDROID_DEX_VM_OK;
        case APEX_ANDROID_DEX_OBJECT_INSTANCE_SET:
            assert(object_ref == 100u && member_index == 11u);
            assert(argument == APEX_ANDROID_DEX_VALUE_INT && value == 13u);
            *out_value = 0u;
            return APEX_ANDROID_DEX_VM_OK;
        case APEX_ANDROID_DEX_OBJECT_INSTANCE_GET:
            assert(object_ref == 100u && member_index == 11u);
            assert(argument == APEX_ANDROID_DEX_VALUE_INT);
            *out_value = 13u;
            return APEX_ANDROID_DEX_VM_OK;
        case APEX_ANDROID_DEX_OBJECT_STATIC_SET:
            assert(object_ref == 0u && member_index == 4u);
            assert(argument == APEX_ANDROID_DEX_VALUE_INT);
            fixture->static_value = value;
            *out_value = 0u;
            return APEX_ANDROID_DEX_VM_OK;
        case APEX_ANDROID_DEX_OBJECT_STATIC_GET:
            assert(object_ref == 0u && member_index == 4u);
            assert(argument == APEX_ANDROID_DEX_VALUE_INT);
            *out_value = fixture->static_value;
            return APEX_ANDROID_DEX_VM_OK;
        default:
            return APEX_ANDROID_DEX_VM_ERR_OBJECT;
    }
}

static void test_object_array_and_instance_field_callbacks(void) {
    const uint16_t code[] = {
        UINT16_C(0x0213), UINT16_C(0x0003), /* const/16 v2, 3 */
        UINT16_C(0x0313), UINT16_C(0x000d), /* const/16 v3, 13 */
        UINT16_C(0x0513), UINT16_C(0x0002), /* const/16 v5, 2 (array index) */
        UINT16_C(0x0022), UINT16_C(0x0007), /* new-instance v0, type@7 */
        UINT16_C(0x2123), UINT16_C(0x0009), /* new-array v1, v2, type@9 */
        UINT16_C(0x034b), UINT16_C(0x0501), /* aput v3, v1, v5 */
        UINT16_C(0x0644), UINT16_C(0x0501), /* aget v6, v1, v5 */
        UINT16_C(0x1421),                   /* array-length v4, v1 */
        UINT16_C(0x0359), UINT16_C(0x000b), /* iput v3, v0, field@11 */
        UINT16_C(0x0752), UINT16_C(0x000b), /* iget v7, v0, field@11 */
        UINT16_C(0x070f)                    /* return v7 */
    };
    uint32_t registers[8] = {0u};
    ApexAndroidDexVmConfig config;
    ApexAndroidDexVmResult result;
    ObjectFixture fixture = {0u};
    memset(&config, 0, sizeof(config));
    config.code_units = code;
    config.code_unit_count = (uint32_t)(sizeof(code) / sizeof(code[0]));
    config.registers = registers;
    config.register_count = 8u;
    config.instruction_budget = 32u;
    config.object_callback = test_object_callback;
    config.object_user_data = &fixture;
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_value == 13u);
    assert(registers[6] == 13u && registers[7] == 13u);
    assert(fixture.calls == 7u);
}

static void test_static_field_opcode_callbacks(void) {
    const uint16_t code[] = {
        UINT16_C(0x0167), UINT16_C(0x0004), /* sput v1, field@4 */
        UINT16_C(0x0260), UINT16_C(0x0004), /* sget v2, field@4 */
        UINT16_C(0x020f)                    /* return v2 */
    };
    uint32_t registers[3] = {0u, UINT32_C(0x12345678), 0u};
    ApexAndroidDexVmConfig config;
    ApexAndroidDexVmResult result;
    ObjectFixture fixture = {0u, 0u};
    memset(&config, 0, sizeof(config));
    config.code_units = code;
    config.code_unit_count = (uint32_t)(sizeof(code) / sizeof(code[0]));
    config.registers = registers;
    config.register_count = 3u;
    config.instruction_budget = 16u;
    config.object_callback = test_object_callback;
    config.object_user_data = &fixture;
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_value == UINT32_C(0x12345678));
    assert(fixture.static_value == UINT32_C(0x12345678));
    assert(fixture.calls == 2u);
}

static void test_const_arithmetic_return(void) {
    const uint16_t code[] = {
        UINT16_C(0x7012), /* const/4 v0, #7 */
        UINT16_C(0x5112), /* const/4 v1, #5 */
        UINT16_C(0x0290), UINT16_C(0x0100), /* add-int v2, v0, v1 */
        UINT16_C(0x020f) /* return v2 */
    };
    uint32_t registers[3] = {0u, 0u, 0u};
    ApexAndroidDexVmResult result;
    assert(run(code, (uint32_t)(sizeof(code) / sizeof(code[0])),
        registers, 3u, 32u, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && !result.return_is_void);
    assert(result.return_value == 12u && registers[2] == 12u);
    assert(result.instructions_executed == 4u);
}

static void test_move_formats_and_const16(void) {
    const uint16_t code[] = {
        UINT16_C(0x0013), UINT16_C(0x1234), /* const/16 v0, 0x1234 */
        UINT16_C(0x0102), UINT16_C(0x0000), /* move/from16 v1, v0 */
        UINT16_C(0x0003), UINT16_C(0x0002), UINT16_C(0x0001), /* move/16 v2, v1 */
        UINT16_C(0x020f)
    };
    uint32_t registers[3] = {0u, 0u, 0u};
    ApexAndroidDexVmResult result;
    assert(run(code, (uint32_t)(sizeof(code) / sizeof(code[0])),
        registers, 3u, 32u, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value == UINT32_C(0x1234));
}


static void test_wide_constants_moves_and_return(void) {
    const uint16_t code[] = {
        UINT16_C(0x0016), UINT16_C(0xfffe), /* const-wide/16 v0, -2 */
        UINT16_C(0x0204),                  /* move-wide v2, v0 */
        UINT16_C(0x0210)                   /* return-wide v2 */
    };
    const uint16_t full_code[] = {
        UINT16_C(0x0018), UINT16_C(0xdef0), UINT16_C(0x9abc),
        UINT16_C(0x5678), UINT16_C(0x1234), /* const-wide v0, 0x123456789abcdef0 */
        UINT16_C(0x0010)                    /* return-wide v0 */
    };
    const uint16_t wide32_code[] = {
        UINT16_C(0x0017), UINT16_C(0xcdef), UINT16_C(0x89ab),
        UINT16_C(0x0010)
    };
    const uint16_t high16_code[] = {
        UINT16_C(0x0019), UINT16_C(0x8000),
        UINT16_C(0x0010)
    };
    const uint16_t long_binary_code[] = {
        UINT16_C(0x0016), UINT16_C(0x0014), /* const-wide/16 v0, 20 */
        UINT16_C(0x0216), UINT16_C(0x0016), /* const-wide/16 v2, 22 */
        UINT16_C(0x049b), UINT16_C(0x0200), /* add-long v4, v0, v2 */
        UINT16_C(0x0410)
    };
    const uint16_t long_2addr_code[] = {
        UINT16_C(0x0016), UINT16_C(0x0014),
        UINT16_C(0x0216), UINT16_C(0x0016),
        UINT16_C(0x20bb), /* add-long/2addr v0, v2 */
        UINT16_C(0x0010)
    };
    const uint16_t long_shift_code[] = {
        UINT16_C(0x0019), UINT16_C(0x8000), /* const-wide/high16 v0, MIN */
        UINT16_C(0x1212),                  /* const/4 v2, #1 */
        UINT16_C(0x04a4), UINT16_C(0x0200), /* shr-long v4, v0, v2 */
        UINT16_C(0x0410)
    };
    uint32_t registers[6] = {0u, 0u, 0u, 0u, 0u, 0u};
    uint64_t wide[6] = {0u, 0u, 0u, 0u, 0u, 0u};
    ApexAndroidDexVmConfig config;
    ApexAndroidDexVmResult result;
    memset(&config, 0, sizeof(config));
    config.code_units = code;
    config.code_unit_count = (uint32_t)(sizeof(code) / sizeof(code[0]));
    config.registers = registers;
    config.wide_registers = wide;
    config.register_count = 6u;
    config.instruction_budget = 16u;
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && !result.return_is_void);
    assert(result.return_value_wide == UINT64_C(0xfffffffffffffffe));
    assert(wide[2] == UINT64_C(0xfffffffffffffffe));

    config.code_units = full_code;
    config.code_unit_count = (uint32_t)(sizeof(full_code) / sizeof(full_code[0]));
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value_wide == UINT64_C(0x123456789abcdef0));

    config.code_units = wide32_code;
    config.code_unit_count = (uint32_t)(sizeof(wide32_code) / sizeof(wide32_code[0]));
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value_wide == UINT64_C(0xffffffff89abcdef));

    config.code_units = high16_code;
    config.code_unit_count = (uint32_t)(sizeof(high16_code) / sizeof(high16_code[0]));
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value_wide == UINT64_C(0x8000000000000000));

    config.code_units = long_binary_code;
    config.code_unit_count = (uint32_t)(sizeof(long_binary_code) / sizeof(long_binary_code[0]));
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value_wide == UINT64_C(42));

    config.code_units = long_2addr_code;
    config.code_unit_count = (uint32_t)(sizeof(long_2addr_code) / sizeof(long_2addr_code[0]));
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value_wide == UINT64_C(42));

    config.code_units = long_shift_code;
    config.code_unit_count = (uint32_t)(sizeof(long_shift_code) / sizeof(long_shift_code[0]));
    assert(apex_android_dex_vm_execute(&config, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value_wide == UINT64_C(0xc000000000000000));

    config.wide_registers = NULL;
    assert(apex_android_dex_vm_execute(&config, &result) ==
           APEX_ANDROID_DEX_VM_ERR_REGISTER);
}

static void test_conditional_branch_taken_and_not_taken(void) {
    const uint16_t code[] = {
        UINT16_C(0x0000), /* nop: v0 is supplied by each test path */
        UINT16_C(0x0038), UINT16_C(0x0004), /* if-eqz v0, +4 -> pc 5 (skip fall-through block) */
        UINT16_C(0x1112), /* const/4 v1, #1 */
        UINT16_C(0x010f), /* return v1 */
        UINT16_C(0x0113), UINT16_C(0x0009), /* const/16 v1, #9 */
        UINT16_C(0x010f)
    };
    uint32_t registers[2] = {0u, 0u};
    ApexAndroidDexVmResult result;
    assert(run(code, (uint32_t)(sizeof(code) / sizeof(code[0])),
        registers, 2u, 32u, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value == 9u);

    registers[0] = 1u;
    registers[1] = 0u;
    assert(run(code, (uint32_t)(sizeof(code) / sizeof(code[0])),
        registers, 2u, 32u, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value == 1u);
}

static void test_literal_arithmetic_and_signed_shift(void) {
    const uint16_t literal_code[] = {
        UINT16_C(0x0013), UINT16_C(0xfff8), /* const/16 v0, -8 */
        UINT16_C(0x00d8), UINT16_C(0x0200), /* add-int/lit8 v0, v0, +2 */
        UINT16_C(0x000f)
    };
    const uint16_t shift_code[] = {
        UINT16_C(0x0013), UINT16_C(0xfff8), /* const/16 v0, -8 */
        UINT16_C(0x1112), /* const/4 v1, #1 */
        UINT16_C(0x0299), UINT16_C(0x0100), /* shr-int v2, v0, v1 */
        UINT16_C(0x020f)
    };
    uint32_t literal_registers[1] = {0u};
    uint32_t shift_registers[3] = {0u, 0u, 0u};
    ApexAndroidDexVmResult result;
    assert(run(literal_code, (uint32_t)(sizeof(literal_code) / sizeof(literal_code[0])),
        literal_registers, 1u, 32u, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value == UINT32_C(0xfffffffa));
    assert(run(shift_code, (uint32_t)(sizeof(shift_code) / sizeof(shift_code[0])),
        shift_registers, 3u, 32u, &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.return_value == UINT32_C(0xfffffffc));
}

static void test_division_by_zero_and_register_bounds(void) {
    const uint16_t divide[] = {
        UINT16_C(0x9012), /* const/4 v0, #-7 */
        UINT16_C(0x0012), /* const/4 v1, #0 */
        UINT16_C(0x0293), UINT16_C(0x0100), /* div-int v2, v0, v1 */
        UINT16_C(0x020f)
    };
    const uint16_t bad_register[] = {
        UINT16_C(0x0212), /* const/4 v2, #0 */
        UINT16_C(0x020f)
    };
    uint32_t registers[3] = {0u, 0u, 0u};
    ApexAndroidDexVmResult result;
    assert(run(divide, 4u, registers, 3u, 32u, &result) ==
           APEX_ANDROID_DEX_VM_ERR_DIV_ZERO);
    assert(run(bad_register, 2u, registers, 2u, 32u, &result) ==
           APEX_ANDROID_DEX_VM_ERR_REGISTER);
}

static void test_budget_and_unsupported_fail_closed(void) {
    const uint16_t loop[] = { UINT16_C(0x0028) }; /* goto +0 */
    const uint16_t invoke[] = { UINT16_C(0x006e) }; /* invoke-virtual */
    uint32_t registers[1] = {0u};
    ApexAndroidDexVmResult result;
    assert(run(loop, 1u, registers, 1u, 3u, &result) ==
           APEX_ANDROID_DEX_VM_ERR_BUDGET);
    assert(result.instructions_executed == 3u);
    assert(run(invoke, 1u, registers, 1u, 3u, &result) ==
           APEX_ANDROID_DEX_VM_ERR_INVOKE);
    assert(result.unsupported_opcode == 0u);
}

static void test_void_return_and_no_return(void) {
    const uint16_t return_void[] = { UINT16_C(0x000e) };
    const uint16_t fallthrough[] = { UINT16_C(0x0000) };
    uint32_t registers[1] = {0u};
    ApexAndroidDexVmResult result;
    assert(run(return_void, 1u, registers, 1u, 2u, &result) ==
           APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_is_void);
    assert(run(fallthrough, 1u, registers, 1u, 2u, &result) ==
           APEX_ANDROID_DEX_VM_ERR_NO_RETURN);
}


static void put16(uint8_t *data, uint16_t value) {
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *data, uint32_t value) {
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

static void test_real_code_item_decode_and_execute(void) {
    uint8_t dex[160] = {0};
    uint32_t registers[1] = {0u};
    ApexAndroidDexCodeItemInfo info;
    ApexAndroidDexVmResult result;
    const uint32_t code_off = 112u;

    put16(dex + code_off, 1u);     /* registers_size */
    put16(dex + code_off + 2u, 0u); /* ins_size */
    put16(dex + code_off + 4u, 0u); /* outs_size */
    put16(dex + code_off + 6u, 0u); /* tries_size */
    put32(dex + code_off + 8u, 0u); /* debug_info_off */
    put32(dex + code_off + 12u, 2u); /* insns_size */
    put16(dex + code_off + 16u, UINT16_C(0x7012)); /* const/4 v0, #7 */
    put16(dex + code_off + 18u, UINT16_C(0x000f)); /* return v0 */

    assert(apex_android_dex_code_item_inspect(
        dex, code_off + 20u, code_off, &info) == APEX_ANDROID_DEX_VM_OK);
    assert(info.registers_size == 1u && info.insns_size == 2u);
    assert(apex_android_dex_vm_execute_code_item(
        dex, code_off + 20u, code_off, registers, 1u, 16u,
        &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_value == 7u);
}

static void test_code_item_rejects_bad_ranges_and_handlers(void) {
    uint8_t dex[160] = {0};
    uint32_t registers[1] = {0u};
    ApexAndroidDexCodeItemInfo info;
    ApexAndroidDexVmResult result;
    const uint32_t code_off = 112u;

    put16(dex + code_off, 1u);
    put32(dex + code_off + 12u, 2u);
    put16(dex + code_off + 16u, UINT16_C(0x000e));
    assert(apex_android_dex_code_item_inspect(
        dex, code_off + 20u, code_off + 1u, &info) ==
        APEX_ANDROID_DEX_VM_ERR_CODE_ITEM);
    assert(apex_android_dex_code_item_inspect(
        dex, code_off + 19u, code_off, &info) ==
        APEX_ANDROID_DEX_VM_ERR_CODE_ITEM);

    /* A structurally bounded try_item table is recognized but not executed. */
    put16(dex + code_off + 6u, 1u);
    put32(dex + code_off + 12u, 1u);
    put16(dex + code_off + 16u, UINT16_C(0x000e));
    /* One code unit requires two bytes of padding, then one 8-byte try_item
       and at least the encoded handler-list count byte. */
    assert(apex_android_dex_code_item_inspect(
        dex, code_off + 16u + 2u + 2u + 8u + 1u, code_off, &info) ==
        APEX_ANDROID_DEX_VM_OK);
    assert(apex_android_dex_vm_execute_code_item(
        dex, code_off + 16u + 2u + 2u + 8u + 1u, code_off, registers, 1u,
        16u, &result) == APEX_ANDROID_DEX_VM_ERR_TRY_CATCH);
}


static void build_method_dex(uint8_t dex[356]) {
    const char descriptor[] = "Lcom/example/Test;";
    const char method_name[] = "run";
    const struct {
        uint16_t type;
        uint32_t count;
        uint32_t offset;
    } map_items[] = {
        {UINT16_C(0x0000), 1u, 0u},
        {UINT16_C(0x0001), 2u, 112u},
        {UINT16_C(0x0002), 1u, 120u},
        {UINT16_C(0x0003), 1u, 124u},
        {UINT16_C(0x0005), 1u, 136u},
        {UINT16_C(0x0006), 1u, 144u},
        {UINT16_C(0x1000), 1u, 176u},
        {UINT16_C(0x2000), 1u, 300u},
        {UINT16_C(0x2002), 2u, 308u},
        {UINT16_C(0x2001), 1u, 336u}
    };
    size_t i;
    uint32_t checksum;

    memset(dex, 0, 356u);
    memcpy(dex, "dex\n035\0", 8u);
    put32(dex + 32u, 356u); /* file_size */
    put32(dex + 36u, 112u); /* header_size */
    put32(dex + 40u, UINT32_C(0x12345678)); /* endian_tag */
    put32(dex + 52u, 176u); /* map_off */

    put32(dex + 56u, 2u); put32(dex + 60u, 112u); /* string_ids */
    put32(dex + 64u, 1u); put32(dex + 68u, 120u); /* type_ids */
    put32(dex + 72u, 1u); put32(dex + 76u, 124u); /* proto_ids */
    put32(dex + 80u, 0u); put32(dex + 84u, 0u);   /* field_ids */
    put32(dex + 88u, 1u); put32(dex + 92u, 136u); /* method_ids */
    put32(dex + 96u, 1u); put32(dex + 100u, 144u); /* class_defs */
    put32(dex + 104u, 180u); put32(dex + 108u, 176u); /* data */

    put32(dex + 112u, 308u); /* string_id[0] -> class descriptor */
    put32(dex + 116u, 328u); /* string_id[1] -> method name */
    put32(dex + 120u, 0u);   /* type_id[0].descriptor_idx */
    put32(dex + 124u, 0u);   /* proto shorty_idx */
    put32(dex + 128u, 0u);   /* proto return_type_idx */
    put32(dex + 132u, 0u);   /* proto parameters_off */
    put16(dex + 136u, 0u);   /* method class_idx */
    put16(dex + 138u, 0u);   /* method proto_idx */
    put32(dex + 140u, 1u);   /* method name_idx */

    put32(dex + 144u, 0u); /* class_idx */
    put32(dex + 148u, 1u); /* access_flags */
    put32(dex + 152u, UINT32_MAX); /* superclass_idx */
    put32(dex + 156u, 0u); /* interfaces_off */
    put32(dex + 160u, UINT32_MAX); /* source_file_idx */
    put32(dex + 164u, 0u); /* annotations_off */
    put32(dex + 168u, 300u); /* class_data_off */
    put32(dex + 172u, 0u); /* static_values_off */

    put32(dex + 176u, (uint32_t)(sizeof(map_items) / sizeof(map_items[0])));
    for (i = 0u; i < sizeof(map_items) / sizeof(map_items[0]); ++i) {
        uint8_t *item = dex + 180u + i * 12u;
        put16(item, map_items[i].type);
        put16(item + 2u, 0u);
        put32(item + 4u, map_items[i].count);
        put32(item + 8u, map_items[i].offset);
    }

    /* class_data_item: 0 static, 0 instance, 1 direct, 0 virtual. */
    dex[300u] = 0u; dex[301u] = 0u;
    dex[302u] = 1u; dex[303u] = 0u;
    dex[304u] = 0u; /* method_idx_diff = 0 */
    dex[305u] = 9u; /* public static: no receiver word */
    dex[306u] = 0xd0u; dex[307u] = 0x02u; /* code_off = 336 */

    dex[308u] = (uint8_t)(sizeof(descriptor) - 1u);
    memcpy(dex + 309u, descriptor, sizeof(descriptor) - 1u);
    dex[309u + sizeof(descriptor) - 1u] = 0u;
    dex[328u] = (uint8_t)(sizeof(method_name) - 1u);
    memcpy(dex + 329u, method_name, sizeof(method_name));

    put16(dex + 336u, 1u);  /* registers_size */
    put16(dex + 338u, 0u);  /* ins_size */
    put16(dex + 340u, 0u);  /* outs_size */
    put16(dex + 342u, 0u);  /* tries_size */
    put32(dex + 344u, 0u);  /* debug_info_off */
    put32(dex + 348u, 2u);  /* insns_size */
    put16(dex + 352u, UINT16_C(0x7012)); /* const/4 v0, #7 */
    put16(dex + 354u, UINT16_C(0x000f)); /* return v0 */

    checksum = (uint32_t)adler32(0L, Z_NULL, 0);
    checksum = (uint32_t)adler32(checksum, dex + 12u, 344u);
    put32(dex + 8u, checksum);
}


static void build_wide_argument_dex(uint8_t dex[382]) {
    const char descriptor[] = "Lcom/example/Test;";
    const char method_name[] = "run";
    const struct { uint16_t type; uint32_t count; uint32_t offset; } map_items[] = {
        {UINT16_C(0x0000),1u,0u}, {UINT16_C(0x0001),3u,112u},
        {UINT16_C(0x0002),2u,124u}, {UINT16_C(0x0003),1u,132u},
        {UINT16_C(0x0005),1u,144u}, {UINT16_C(0x0006),1u,152u},
        {UINT16_C(0x1000),1u,184u}, {UINT16_C(0x2000),1u,320u},
        {UINT16_C(0x1001),1u,328u}, {UINT16_C(0x2002),3u,336u},
        {UINT16_C(0x2001),1u,364u}
    };
    size_t i;
    uint32_t checksum;
    memset(dex,0,382u);
    memcpy(dex,"dex\n035\0",8u);
    put32(dex+32u,382u); put32(dex+36u,112u);
    put32(dex+40u,UINT32_C(0x12345678)); put32(dex+52u,184u);
    put32(dex+56u,3u); put32(dex+60u,112u);
    put32(dex+64u,2u); put32(dex+68u,124u);
    put32(dex+72u,1u); put32(dex+76u,132u);
    put32(dex+88u,1u); put32(dex+92u,144u);
    put32(dex+96u,1u); put32(dex+100u,152u);
    put32(dex+104u,198u); put32(dex+108u,184u);
    put32(dex+112u,336u); put32(dex+116u,356u); put32(dex+120u,361u);
    put32(dex+124u,0u); put32(dex+128u,2u);
    put32(dex+132u,2u); put32(dex+136u,0u); put32(dex+140u,328u);
    put16(dex+144u,0u); put16(dex+146u,0u); put32(dex+148u,1u);
    put32(dex+152u,0u); put32(dex+156u,9u);
    put32(dex+160u,UINT32_MAX); put32(dex+164u,0u);
    put32(dex+168u,UINT32_MAX); put32(dex+172u,0u);
    put32(dex+176u,320u); put32(dex+180u,0u);
    put32(dex+184u,(uint32_t)(sizeof(map_items)/sizeof(map_items[0])));
    for(i=0u;i<sizeof(map_items)/sizeof(map_items[0]);++i) {
        uint8_t *item=dex+188u+i*12u;
        put16(item,map_items[i].type); put16(item+2u,0u);
        put32(item+4u,map_items[i].count); put32(item+8u,map_items[i].offset);
    }
    /* static method, one J parameter; code_item begins at 364 (ULEB 0x16c). */
    dex[320u]=0u; dex[321u]=0u; dex[322u]=1u; dex[323u]=0u;
    dex[324u]=0u; dex[325u]=9u; dex[326u]=0xecu; dex[327u]=0x02u;
    put32(dex+328u,1u); put16(dex+332u,1u);
    dex[336u]=(uint8_t)(sizeof(descriptor)-1u);
    memcpy(dex+337u,descriptor,sizeof(descriptor)-1u); dex[355u]=0u;
    dex[356u]=(uint8_t)(sizeof(method_name)-1u);
    memcpy(dex+357u,method_name,sizeof(method_name)-1u); dex[360u]=0u;
    dex[361u]=1u; dex[362u]='J'; dex[363u]=0u;
    put16(dex+364u,2u); put16(dex+366u,2u);
    put16(dex+368u,0u); put16(dex+370u,0u);
    put32(dex+372u,0u); put32(dex+376u,1u);
    put16(dex+380u,UINT16_C(0x0010)); /* return-wide v0 */
    checksum=(uint32_t)adler32(0L,Z_NULL,0);
    checksum=(uint32_t)adler32(checksum,dex+12u,370u);
    put32(dex+8u,checksum);
}

static void test_art_session_binds_heap_and_executes_new_instance(void) {
    uint8_t seed[356], dex[358];
    uint32_t checksum;
    ApexAndroidDexImage image;
    ApexAndroidArtSession session;
    ApexAndroidArtHeap heap;
    ApexAndroidArtResult result;

    build_method_dex(seed);
    memcpy(dex, seed, sizeof(seed));
    memset(dex + sizeof(seed), 0, sizeof(dex) - sizeof(seed));
    put32(dex + 32u, (uint32_t)sizeof(dex));
    put32(dex + 104u, 182u); /* data_size grows with the extra code unit */
    put32(dex + 348u, 3u);    /* three code units */
    put16(dex + 352u, UINT16_C(0x0022)); /* new-instance v0, type@0 */
    put16(dex + 354u, 0u);
    put16(dex + 356u, UINT16_C(0x0011)); /* return-object v0 */
    checksum = (uint32_t)adler32(0L, Z_NULL, 0);
    checksum = (uint32_t)adler32(checksum, dex + 12u,
                                 (uInt)(sizeof(dex) - 12u));
    put32(dex + 8u, checksum);

    memset(&image, 0, sizeof(image));
    image.data = dex;
    image.size = sizeof(dex);
    apex_android_art_heap_init(&heap);
    assert(heap.objects != NULL && heap.classes != NULL);
    assert(apex_android_art_session_init(
        &session, &image, 128u, 8u) == APEX_ANDROID_ART_OK);
    assert(apex_android_art_session_bind_heap(
        &session, &heap) == APEX_ANDROID_ART_OK);
    /* <clinit> is not interpreted yet; model a successfully completed
       class-initialization transition before the new-instance opcode. */
    assert(apex_android_art_heap_class_begin_init(
        &heap, 0u) == APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_heap_class_finish_init(
        &heap, 0u, 1) == APEX_ANDROID_ART_HEAP_OK);
    assert(apex_android_art_execute_method(
        &session, 0u, NULL, 0u, &result) == APEX_ANDROID_ART_OK);
    assert(result.returned && !result.return_is_void);
    assert(result.return_value != 0u);
    assert(heap.object_count == 1u);
    apex_android_art_heap_reset(&heap);
}

static void test_art_rejects_abstract_and_interface_instantiation(void) {
    const uint32_t invalid_flags[] = {UINT32_C(0x0401), UINT32_C(0x0201)};
    uint32_t i;
    for (i = 0u; i < (uint32_t)(sizeof(invalid_flags) /
                                 sizeof(invalid_flags[0])); ++i) {
        uint8_t seed[356], dex[358];
        uint32_t checksum;
        ApexAndroidDexImage image;
        ApexAndroidArtSession session;
        ApexAndroidArtHeap heap;
        ApexAndroidArtResult result;

        build_method_dex(seed);
        memcpy(dex, seed, sizeof(seed));
        memset(dex + sizeof(seed), 0, sizeof(dex) - sizeof(seed));
        put32(dex + 32u, (uint32_t)sizeof(dex));
        put32(dex + 104u, 182u);
        put32(dex + 148u, invalid_flags[i]); /* abstract class or interface */
        put32(dex + 348u, 3u);
        put16(dex + 352u, UINT16_C(0x0022)); /* new-instance v0, type@0 */
        put16(dex + 354u, 0u);
        put16(dex + 356u, UINT16_C(0x0011)); /* return-object v0 */
        checksum = (uint32_t)adler32(0L, Z_NULL, 0);
        checksum = (uint32_t)adler32(checksum, dex + 12u,
                                     (uInt)(sizeof(dex) - 12u));
        put32(dex + 8u, checksum);

        memset(&image, 0, sizeof(image));
        image.data = dex;
        image.size = sizeof(dex);
        apex_android_art_heap_init(&heap);
        assert(heap.objects != NULL && heap.classes != NULL);
        assert(apex_android_art_session_init(
            &session, &image, 128u, 8u) == APEX_ANDROID_ART_OK);
        assert(apex_android_art_session_bind_heap(
            &session, &heap) == APEX_ANDROID_ART_OK);
        assert(apex_android_art_execute_method(
            &session, 0u, NULL, 0u, &result) == APEX_ANDROID_ART_ERR_VM);
        assert(heap.object_count == 0u);
        apex_android_art_heap_reset(&heap);
    }
}

static void test_art_maps_wide_parameter_words(void) {
    uint8_t dex[382];
    const uint32_t args[2]={UINT32_C(0x9abcdef0),UINT32_C(0x12345678)};
    ApexAndroidDexImage image;
    ApexAndroidArtSession session;
    ApexAndroidArtResult result;
    memset(&image,0,sizeof(image));
    build_wide_argument_dex(dex);
    image.data=dex; image.size=sizeof(dex);
    assert(apex_android_art_session_init(&session,&image,64u,4u)==APEX_ANDROID_ART_OK);
    assert(apex_android_art_execute_method(&session,0u,args,2u,&result)==APEX_ANDROID_ART_OK);
    assert(result.returned && result.return_is_wide);
    assert(result.return_value_wide==UINT64_C(0x123456789abcdef0));
}


static void test_art_session_executes_resolved_dex_method(void) {
    uint8_t dex[356];
    ApexAndroidDexImage image;
    ApexAndroidArtSession session;
    ApexAndroidArtResult result;
    memset(&image, 0, sizeof(image));
    build_method_dex(dex);
    image.data = dex;
    image.size = sizeof(dex);
    assert(apex_android_art_session_init(
        &session, &image, 128u, 8u) == APEX_ANDROID_ART_OK);
    {
        const uint32_t unexpected_argument = 0x1234u;
        assert(apex_android_art_execute_method(
            &session, 0u, &unexpected_argument, 1u, &result) ==
            APEX_ANDROID_ART_ERR_ARGUMENT_WORDS);
    }
    assert(apex_android_art_execute_method(
        &session, 0u, NULL, 0u, &result) == APEX_ANDROID_ART_OK);
    assert(result.returned && !result.return_is_void);
    assert(result.return_value == 7u);
    assert(result.instructions_executed == 2u);
}

static void test_method_id_resolves_code_item_and_executes(void) {
    uint8_t dex[356];
    uint32_t registers[1] = {0u};
    ApexAndroidDexMethodInfo method;
    ApexAndroidDexVmResult result;
    build_method_dex(dex);

    assert(apex_android_dex_find_method_by_index(
        dex, sizeof(dex), 0u, &method) == APEX_ANDROID_DEX_OK);
    assert(method.method_idx == 0u && method.class_idx == 0u);
    assert(method.proto_idx == 0u && method.name_idx == 1u);
    assert(method.access_flags == 9u && method.is_direct == 1u);
    assert(method.code_offset == 336u);
    assert(apex_android_dex_vm_execute_code_item(
        dex, sizeof(dex), method.code_offset, registers, 1u, 16u,
        &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_value == 7u);
}

static void test_method_resolver_rejects_bad_indices_and_class_data(void) {
    uint8_t dex[356];
    ApexAndroidDexMethodInfo method;
    build_method_dex(dex);
    assert(apex_android_dex_find_method_by_index(
        dex, sizeof(dex), 1u, &method) ==
        APEX_ANDROID_DEX_ERR_METHOD_INDEX);
    put32(dex + 168u, 355u); /* class_data_off points into truncated tail */
    assert(apex_android_dex_find_method_by_index(
        dex, sizeof(dex), 0u, &method) ==
        APEX_ANDROID_DEX_ERR_CLASS_DATA);
}


static void test_dex_class_and_method_name_lookup(void) {
    uint8_t dex[356];
    uint32_t class_idx = UINT32_MAX;
    ApexAndroidDexMethodInfo method;
    build_method_dex(dex);

    assert(apex_android_dex_find_class_by_descriptor(
        dex, sizeof(dex), "Lcom/example/Test;", &class_idx) ==
        APEX_ANDROID_DEX_OK);
    assert(class_idx == 0u);
    assert(apex_android_dex_find_method_by_name(
        dex, sizeof(dex), class_idx, "run", UINT32_MAX, &method) ==
        APEX_ANDROID_DEX_OK);
    assert(method.method_idx == 0u && method.code_offset == 336u);

    assert(apex_android_dex_find_class_by_descriptor(
        dex, sizeof(dex), "Lcom/example/Missing;", &class_idx) ==
        APEX_ANDROID_DEX_ERR_CLASS_NOT_FOUND);
    assert(apex_android_dex_find_method_by_name(
        dex, sizeof(dex), 0u, "missing", UINT32_MAX, &method) ==
        APEX_ANDROID_DEX_ERR_METHOD_NOT_FOUND);
}

static void test_dex_mutf8_malformed_data_fails_closed(void) {
    uint8_t dex[356];
    uint32_t class_idx = UINT32_MAX;
    build_method_dex(dex);
    dex[309u] = 0xc2u; /* truncated modified UTF-8 sequence */
    dex[310u] = 0u;
    assert(apex_android_dex_find_class_by_descriptor(
        dex, sizeof(dex), "Lcom/example/Test;", &class_idx) ==
        APEX_ANDROID_DEX_ERR_STRING_DATA);
}


static void write_test_dex_apk(const char *path, const char *entry_name,
                               const uint8_t *dex, size_t dex_size) {
    const size_t name_size = strlen(entry_name);
    const uint16_t name_length = (uint16_t)name_size;
    const uint32_t crc = (uint32_t)crc32(0L, dex, (uInt)dex_size);
    const size_t local_size = 30u + name_length + dex_size;
    const size_t central_size = 46u + name_length;
    const size_t total_size = local_size + central_size + 22u;
    uint8_t *zip = (uint8_t *)calloc(total_size, 1u);
    size_t central_offset, eocd_offset;
    FILE *file;
    assert(zip != NULL);

    put32(zip, UINT32_C(0x04034b50));
    put16(zip + 4u, 20u);
    put16(zip + 6u, 0u);
    put16(zip + 8u, 0u); /* stored */
    put32(zip + 14u, crc);
    put32(zip + 18u, (uint32_t)dex_size);
    put32(zip + 22u, (uint32_t)dex_size);
    put16(zip + 26u, name_length);
    put16(zip + 28u, 0u);
    memcpy(zip + 30u, entry_name, name_length);
    memcpy(zip + 30u + name_length, dex, dex_size);

    central_offset = local_size;
    put32(zip + central_offset, UINT32_C(0x02014b50));
    put16(zip + central_offset + 4u, 20u);
    put16(zip + central_offset + 6u, 20u);
    put16(zip + central_offset + 8u, 0u);
    put16(zip + central_offset + 10u, 0u);
    put32(zip + central_offset + 16u, crc);
    put32(zip + central_offset + 20u, (uint32_t)dex_size);
    put32(zip + central_offset + 24u, (uint32_t)dex_size);
    put16(zip + central_offset + 28u, name_length);
    put16(zip + central_offset + 30u, 0u);
    put16(zip + central_offset + 32u, 0u);
    put16(zip + central_offset + 34u, 0u);
    put16(zip + central_offset + 36u, 0u);
    put32(zip + central_offset + 38u, 0u);
    put32(zip + central_offset + 42u, 0u);
    memcpy(zip + central_offset + 46u, entry_name, name_length);

    eocd_offset = central_offset + central_size;
    put32(zip + eocd_offset, UINT32_C(0x06054b50));
    put16(zip + eocd_offset + 4u, 0u);
    put16(zip + eocd_offset + 6u, 0u);
    put16(zip + eocd_offset + 8u, 1u);
    put16(zip + eocd_offset + 10u, 1u);
    put32(zip + eocd_offset + 12u, (uint32_t)central_size);
    put32(zip + eocd_offset + 16u, (uint32_t)central_offset);
    put16(zip + eocd_offset + 20u, 0u);

    file = fopen(path, "wb");
    assert(file != NULL);
    assert(fwrite(zip, 1u, total_size, file) == total_size);
    assert(fclose(file) == 0);
    free(zip);
}

static void test_full_dex_validation_and_apk_image_load(void) {
    uint8_t dex[356];
    uint8_t corrupt[356];
    ApexAndroidDexInfo info;
    ApexAndroidDexImage image;
    ApexAndroidDexMethodInfo method;
    ApexAndroidDexVmResult result;
    uint32_t registers[1] = {0u};
    const char *path = "build/test_dex_image.apk";

    build_method_dex(dex);
    assert(apex_android_dex_inspect_buffer(
        dex, sizeof(dex), &info) == APEX_ANDROID_DEX_OK);
    assert(info.file_size == sizeof(dex) && info.method_ids_count == 1u);

    memcpy(corrupt, dex, sizeof(corrupt));
    corrupt[352u] ^= 1u;
    assert(apex_android_dex_inspect_buffer(
        corrupt, sizeof(corrupt), &info) == APEX_ANDROID_DEX_ERR_CHECKSUM);

    write_test_dex_apk(path, "classes.dex", dex, sizeof(dex));
    memset(&image, 0, sizeof(image));
    assert(apex_android_dex_image_open_apk_entry(
        path, "classes.dex", sizeof(dex), &image) == APEX_ANDROID_DEX_OK);
    assert(image.data != NULL && image.size == sizeof(dex));
    {
        ApexAndroidDexImage limited;
        memset(&limited, 0, sizeof(limited));
        assert(apex_android_dex_image_open_apk_entry(
            path, "classes.dex", sizeof(dex) - 1u, &limited) ==
            APEX_ANDROID_DEX_ERR_LIMIT);
        assert(limited.data == NULL);
    }
    assert(apex_android_dex_image_find_method(
        &image, "Lcom/example/Test;", "run", UINT32_MAX, &method) ==
        APEX_ANDROID_DEX_OK);
    assert(method.code_offset == 336u);
    assert(apex_android_dex_vm_execute_code_item(
        image.data, image.size, method.code_offset, registers, 1u, 16u,
        &result) == APEX_ANDROID_DEX_VM_OK);
    assert(result.returned && result.return_value == 7u);
    apex_android_dex_image_close(&image);
    assert(image.data == NULL && image.size == 0u);
    (void)remove(path);
}

static void test_dex_image_rejects_non_dex_entry(void) {
    ApexAndroidDexImage image;
    memset(&image, 0, sizeof(image));
    assert(apex_android_dex_image_open_apk_entry(
        "unused.apk", "AndroidManifest.xml", 1024u, &image) ==
        APEX_ANDROID_DEX_ERR_ARGUMENT);
}


static void test_multidex_class_search_finds_secondary_dex(void) {
    uint8_t dex[356];
    ApexAndroidDexImage image;
    ApexAndroidDexMethodInfo method;
    char entry_name[64];
    const char *path = "build/test_secondary_dex.apk";
    build_method_dex(dex);
    write_test_dex_apk(path, "classes2.dex", dex, sizeof(dex));
    memset(&image, 0, sizeof(image));
    entry_name[0] = '\0';
    assert(apex_android_dex_image_open_class_apk(
        path, "Lcom/example/Test;", sizeof(dex), &image,
        entry_name, sizeof(entry_name)) == APEX_ANDROID_DEX_OK);
    assert(strcmp(entry_name, "classes2.dex") == 0);
    assert(apex_android_dex_image_find_method(
        &image, "Lcom/example/Test;", "run", UINT32_MAX, &method) ==
        APEX_ANDROID_DEX_OK);
    assert(method.code_offset == 336u);
    apex_android_dex_image_close(&image);
    (void)remove(path);
}

int main(void) {
    test_art_session_executes_resolved_dex_method();
    test_art_session_binds_heap_and_executes_new_instance();
    test_art_rejects_abstract_and_interface_instantiation();
    test_art_maps_wide_parameter_words();
    test_invoke_static_and_range_dispatch();
    test_invoke_move_result_wide();
    test_invoke_requires_dispatcher_and_immediate_result();
    test_const_arithmetic_return();
    test_object_array_and_instance_field_callbacks();
    test_static_field_opcode_callbacks();
    test_move_formats_and_const16();
    test_wide_constants_moves_and_return();
    test_conditional_branch_taken_and_not_taken();
    test_literal_arithmetic_and_signed_shift();
    test_division_by_zero_and_register_bounds();
    test_budget_and_unsupported_fail_closed();
    test_void_return_and_no_return();
    test_real_code_item_decode_and_execute();
    test_code_item_rejects_bad_ranges_and_handlers();
    test_method_id_resolves_code_item_and_executes();
    test_method_resolver_rejects_bad_indices_and_class_data();
    test_dex_class_and_method_name_lookup();
    test_dex_mutf8_malformed_data_fails_closed();
    test_full_dex_validation_and_apk_image_load();
    test_multidex_class_search_finds_secondary_dex();
    test_dex_image_rejects_non_dex_entry();
    puts("DEX integer interpreter subset and safety bounds: PASS");
    return 0;
}
