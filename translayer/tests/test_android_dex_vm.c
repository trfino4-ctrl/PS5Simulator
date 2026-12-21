#include "android_dex_vm.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static ApexAndroidDexVmStatus run(const uint16_t *code, uint32_t code_count,
    uint32_t *registers, uint32_t register_count, uint32_t budget,
    ApexAndroidDexVmResult *result) {
    ApexAndroidDexVmConfig config;
    config.code_units = code;
    config.code_unit_count = code_count;
    config.registers = registers;
    config.register_count = register_count;
    config.instruction_budget = budget;
    return apex_android_dex_vm_execute(&config, result);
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

static void test_conditional_branch_taken_and_not_taken(void) {
    const uint16_t code[] = {
        UINT16_C(0x0012), /* const/4 v0, #0 */
        UINT16_C(0x0038), UINT16_C(0x0004), /* if-eqz v0, +4 -> pc 5 (skip fall-through block) */
        UINT16_C(0x1112), /* const/4 v1, #1 */
        UINT16_C(0x010f), /* return v1 */
        UINT16_C(0x9112), /* const/4 v1, #9 */
        UINT16_C(0x010f)
    };
    uint32_t registers[2] = {0u, 0u};
    ApexAndroidDexVmResult result;
    assert(run(code, (uint32_t)(sizeof(code) / sizeof(code[0])),
        registers, 2u, 32u, &result) == APEX_ANDROID_DEX_VM_OK);
    if (result.return_value != 9u) {
        (void)fprintf(stderr, "branch debug: return=%u v0=%u v1=%u pc=%u steps=%u\\n",
            result.return_value, registers[0], registers[1],
            result.final_pc, result.instructions_executed);
    }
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
        UINT16_C(0x0912), /* const/4 v0, #-7 */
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
           APEX_ANDROID_DEX_VM_ERR_OPCODE);
    assert(result.unsupported_opcode == 0x6eu);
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
    uint8_t dex[64] = {0};
    uint32_t registers[1] = {0u};
    ApexAndroidDexCodeItemInfo info;
    ApexAndroidDexVmResult result;
    const uint32_t code_off = 16u;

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

int main(void) {
    test_const_arithmetic_return();
    test_move_formats_and_const16();
    test_conditional_branch_taken_and_not_taken();
    test_literal_arithmetic_and_signed_shift();
    test_division_by_zero_and_register_bounds();
    test_budget_and_unsupported_fail_closed();
    test_void_return_and_no_return();
    test_real_code_item_decode_and_execute();
    test_code_item_rejects_bad_ranges_and_handlers();
    puts("DEX integer interpreter subset and safety bounds: PASS");
    return 0;
}
