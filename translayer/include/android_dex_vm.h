#ifndef APEX_ANDROID_DEX_VM_H
#define APEX_ANDROID_DEX_VM_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_DEX_VM_MAX_REGISTERS 4096u
#define APEX_ANDROID_DEX_VM_MAX_CODE_UNITS 1048576u
#define APEX_ANDROID_DEX_VM_MAX_BUDGET 10000000u

typedef enum {
    APEX_ANDROID_DEX_VM_OK = 0,
    APEX_ANDROID_DEX_VM_ERR_ARGUMENT = -1800,
    APEX_ANDROID_DEX_VM_ERR_LIMIT = -1801,
    APEX_ANDROID_DEX_VM_ERR_OPCODE = -1802,
    APEX_ANDROID_DEX_VM_ERR_REGISTER = -1803,
    APEX_ANDROID_DEX_VM_ERR_BRANCH = -1804,
    APEX_ANDROID_DEX_VM_ERR_DIV_ZERO = -1805,
    APEX_ANDROID_DEX_VM_ERR_BUDGET = -1806,
    APEX_ANDROID_DEX_VM_ERR_NO_RETURN = -1807,
    APEX_ANDROID_DEX_VM_ERR_CODE_ITEM = -1808,
    APEX_ANDROID_DEX_VM_ERR_TRY_CATCH = -1809,
    APEX_ANDROID_DEX_VM_ERR_INVOKE = -1810,
    APEX_ANDROID_DEX_VM_ERR_OBJECT = -1811
} ApexAndroidDexVmStatus;

typedef struct {
    uint32_t code_offset;
    uint16_t registers_size;
    uint16_t ins_size;
    uint16_t outs_size;
    uint16_t tries_size;
    uint32_t debug_info_off;
    uint32_t insns_size;
    const uint8_t *insns_data; /* borrowed slice inside the caller's DEX buffer */
} ApexAndroidDexCodeItemInfo;

typedef ApexAndroidDexVmStatus (*ApexAndroidDexInvokeCallback)(
    void *user_data, uint8_t invoke_opcode, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    uint32_t *out_return_value, uint64_t *out_return_value_wide,
    uint8_t *out_return_is_void, uint8_t *out_return_is_wide);

typedef enum {
    APEX_ANDROID_DEX_OBJECT_NEW_INSTANCE = 1,
    APEX_ANDROID_DEX_OBJECT_NEW_ARRAY,
    APEX_ANDROID_DEX_OBJECT_ARRAY_LENGTH,
    APEX_ANDROID_DEX_OBJECT_ARRAY_GET,
    APEX_ANDROID_DEX_OBJECT_ARRAY_SET,
    APEX_ANDROID_DEX_OBJECT_INSTANCE_GET,
    APEX_ANDROID_DEX_OBJECT_INSTANCE_SET,
    APEX_ANDROID_DEX_OBJECT_STATIC_GET,
    APEX_ANDROID_DEX_OBJECT_STATIC_SET
} ApexAndroidDexObjectOperation;

typedef enum {
    APEX_ANDROID_DEX_VALUE_INT = 0,
    APEX_ANDROID_DEX_VALUE_WIDE = 1,
    APEX_ANDROID_DEX_VALUE_OBJECT = 2,
    APEX_ANDROID_DEX_VALUE_BOOLEAN = 3,
    APEX_ANDROID_DEX_VALUE_BYTE = 4,
    APEX_ANDROID_DEX_VALUE_CHAR = 5,
    APEX_ANDROID_DEX_VALUE_SHORT = 6
} ApexAndroidDexValueKind;

/* Object callbacks own type checks and heap semantics. For NEW_INSTANCE and
 * NEW_ARRAY, member_index is a DEX type_idx and argument is array length.
 * For ARRAY_* and INSTANCE_*, object_ref is the receiver, member_index is the
 * element/field index and argument is ApexAndroidDexValueKind. */
typedef ApexAndroidDexVmStatus (*ApexAndroidDexObjectCallback)(
    void *user_data, uint8_t operation, uint32_t object_ref,
    uint32_t member_index, uint32_t argument, uint64_t value,
    uint64_t *out_value);

typedef struct {
    const uint16_t *code_units;
    uint32_t code_unit_count;
    uint32_t *registers;
    /* Optional wide-value bank, indexed by DEX register; wide ops require it. */
    uint64_t *wide_registers;
    uint32_t register_count;
    uint32_t instruction_budget;
    /* Optional ART-facing bridge for invoke-* instructions. Arguments are
     * 32-bit DEX register words in declaration order. */
    ApexAndroidDexInvokeCallback invoke_callback;
    void *invoke_user_data;
    /* Optional shared budget consumed across nested method invocations. */
    uint32_t *shared_budget_remaining;
    /* Optional ART heap bridge for object, instance-field and array opcodes. */
    ApexAndroidDexObjectCallback object_callback;
    void *object_user_data;
} ApexAndroidDexVmConfig;

typedef struct {
    uint32_t return_value;
    uint64_t return_value_wide;
    uint32_t final_pc;
    uint32_t instructions_executed;
    uint8_t returned;
    uint8_t return_is_void;
    uint8_t return_is_wide;
    uint8_t reserved[2];
    uint8_t unsupported_opcode;
    uint8_t reserved_opcode[3];
    ApexAndroidDexVmStatus status;
} ApexAndroidDexVmResult;

/*
 * Execute a deliberately bounded subset of Dalvik/DEX 32-bit instructions and selected wide-value operations.
 * Registers are caller-owned and are modified in place. Code units are the
 * little-endian 16-bit words from one already-validated DEX code_item.
 *
 * This first interpreter slice supports integer moves/constants, integer
 * arithmetic, selected literal forms, conditional branches and returns.
 *  * Object/array and instance-field operations are delegated through an
 * optional ART heap callback. Exceptions, monitor operations, static fields
 * and floating-point values still fail closed. Invoke
 * callbacks can return either a 32-bit or wide value.
 * invoke-* instructions are delegated through the optional callback; a
 * following move-result/move-result-object consumes its 32-bit return word.
 */
ApexAndroidDexVmStatus apex_android_dex_code_item_inspect(
    const uint8_t *dex_data, size_t dex_size, uint32_t code_offset,
    ApexAndroidDexCodeItemInfo *out_info);

ApexAndroidDexVmStatus apex_android_dex_vm_execute_code_item(
    const uint8_t *dex_data, size_t dex_size, uint32_t code_offset,
    uint32_t *registers, uint32_t register_count,
    uint32_t instruction_budget, ApexAndroidDexVmResult *out_result);

ApexAndroidDexVmStatus apex_android_dex_vm_execute(
    const ApexAndroidDexVmConfig *config,
    ApexAndroidDexVmResult *out_result);

const char *apex_android_dex_vm_status_string(ApexAndroidDexVmStatus status);

#ifdef __cplusplus
}
#endif

#endif
