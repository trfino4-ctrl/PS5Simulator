#ifndef APEX_ANDROID_DEX_VM_H
#define APEX_ANDROID_DEX_VM_H

#include <stdint.h>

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
    APEX_ANDROID_DEX_VM_ERR_NO_RETURN = -1807
} ApexAndroidDexVmStatus;

typedef struct {
    const uint16_t *code_units;
    uint32_t code_unit_count;
    uint32_t *registers;
    uint32_t register_count;
    uint32_t instruction_budget;
} ApexAndroidDexVmConfig;

typedef struct {
    uint32_t return_value;
    uint32_t final_pc;
    uint32_t instructions_executed;
    uint8_t returned;
    uint8_t return_is_void;
    uint8_t reserved[2];
    uint8_t unsupported_opcode;
    uint8_t reserved_opcode[3];
    ApexAndroidDexVmStatus status;
} ApexAndroidDexVmResult;

/*
 * Execute a deliberately bounded subset of Dalvik/DEX 32-bit instructions.
 * Registers are caller-owned and are modified in place. Code units are the
 * little-endian 16-bit words from one already-validated DEX code_item.
 *
 * This first interpreter slice supports integer moves/constants, integer
 * arithmetic, selected literal forms, conditional branches and returns.
 * Object/array operations, invokes, exceptions, monitor operations, wide and
 * floating-point values require the ART object/runtime layer and fail closed.
 */
ApexAndroidDexVmStatus apex_android_dex_vm_execute(
    const ApexAndroidDexVmConfig *config,
    ApexAndroidDexVmResult *out_result);

const char *apex_android_dex_vm_status_string(ApexAndroidDexVmStatus status);

#ifdef __cplusplus
}
#endif

#endif
