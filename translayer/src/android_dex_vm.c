#include "android_dex_vm.h"

#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>


static uint16_t read_dex_u16(const uint8_t *data) {
    return (uint16_t)((uint16_t)data[0] |
                      ((uint16_t)data[1] << 8));
}

static uint32_t read_dex_u32(const uint8_t *data) {
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

ApexAndroidDexVmStatus apex_android_dex_code_item_inspect(
    const uint8_t *dex_data, size_t dex_size, uint32_t code_offset,
    ApexAndroidDexCodeItemInfo *out_info) {
    ApexAndroidDexCodeItemInfo info;
    uint64_t insns_bytes, insns_end, try_offset, try_bytes;

    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (dex_data == NULL || out_info == NULL)
        return APEX_ANDROID_DEX_VM_ERR_ARGUMENT;
    if (code_offset < 112u || (code_offset & 3u) != 0u ||
        (uint64_t)code_offset > (uint64_t)dex_size ||
        16u > (uint64_t)dex_size - (uint64_t)code_offset)
        return APEX_ANDROID_DEX_VM_ERR_CODE_ITEM;

    memset(&info, 0, sizeof(info));
    info.code_offset = code_offset;
    info.registers_size = read_dex_u16(dex_data + code_offset);
    info.ins_size = read_dex_u16(dex_data + code_offset + 2u);
    info.outs_size = read_dex_u16(dex_data + code_offset + 4u);
    info.tries_size = read_dex_u16(dex_data + code_offset + 6u);
    info.debug_info_off = read_dex_u32(dex_data + code_offset + 8u);
    info.insns_size = read_dex_u32(dex_data + code_offset + 12u);

    if (info.registers_size > APEX_ANDROID_DEX_VM_MAX_REGISTERS ||
        info.ins_size > info.registers_size ||
        info.insns_size == 0u)
        return APEX_ANDROID_DEX_VM_ERR_CODE_ITEM;
    if (info.insns_size > APEX_ANDROID_DEX_VM_MAX_CODE_UNITS)
        return APEX_ANDROID_DEX_VM_ERR_LIMIT;
    if (info.debug_info_off != 0u &&
        (info.debug_info_off < 112u ||
         (uint64_t)info.debug_info_off >= (uint64_t)dex_size))
        return APEX_ANDROID_DEX_VM_ERR_CODE_ITEM;

    insns_bytes = (uint64_t)info.insns_size * 2u;
    insns_end = (uint64_t)code_offset + 16u + insns_bytes;
    if (insns_end > (uint64_t)dex_size)
        return APEX_ANDROID_DEX_VM_ERR_CODE_ITEM;

    if (info.tries_size != 0u) {
        try_offset = insns_end;
        if ((info.insns_size & 1u) != 0u)
            try_offset += 2u; /* four-byte alignment before try_item[] */
        try_bytes = (uint64_t)info.tries_size * 8u;
        if (try_offset > (uint64_t)dex_size ||
            try_bytes > (uint64_t)dex_size - try_offset ||
            try_offset + try_bytes >= (uint64_t)dex_size)
            return APEX_ANDROID_DEX_VM_ERR_CODE_ITEM;
    }

    info.insns_data = dex_data + code_offset + 16u;
    *out_info = info;
    return APEX_ANDROID_DEX_VM_OK;
}

ApexAndroidDexVmStatus apex_android_dex_vm_execute_code_item(
    const uint8_t *dex_data, size_t dex_size, uint32_t code_offset,
    uint32_t *registers, uint32_t register_count,
    uint32_t instruction_budget, ApexAndroidDexVmResult *out_result) {
    ApexAndroidDexCodeItemInfo info;
    ApexAndroidDexVmConfig config;
    ApexAndroidDexVmResult result;
    uint16_t *code_units;
    uint32_t i;
    ApexAndroidDexVmStatus status;

    memset(&result, 0, sizeof(result));
    result.status = APEX_ANDROID_DEX_VM_ERR_ARGUMENT;
    if (out_result != NULL) *out_result = result;
    if (out_result == NULL) return APEX_ANDROID_DEX_VM_ERR_ARGUMENT;

    status = apex_android_dex_code_item_inspect(
        dex_data, dex_size, code_offset, &info);
    if (status != APEX_ANDROID_DEX_VM_OK) {
        result.status = status;
        *out_result = result;
        return status;
    }
    if (info.tries_size != 0u) {
        result.status = APEX_ANDROID_DEX_VM_ERR_TRY_CATCH;
        *out_result = result;
        return result.status;
    }
    if (register_count != info.registers_size ||
        (register_count != 0u && registers == NULL)) {
        result.status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
        *out_result = result;
        return result.status;
    }
    if (instruction_budget == 0u ||
        instruction_budget > APEX_ANDROID_DEX_VM_MAX_BUDGET) {
        result.status = APEX_ANDROID_DEX_VM_ERR_LIMIT;
        *out_result = result;
        return result.status;
    }

    code_units = (uint16_t *)malloc((size_t)info.insns_size * sizeof(uint16_t));
    if (code_units == NULL) {
        result.status = APEX_ANDROID_DEX_VM_ERR_LIMIT;
        *out_result = result;
        return result.status;
    }
    for (i = 0u; i < info.insns_size; ++i)
        code_units[i] = read_dex_u16(info.insns_data + (size_t)i * 2u);

    config.code_units = code_units;
    config.code_unit_count = info.insns_size;
    config.registers = registers;
    config.register_count = register_count;
    config.instruction_budget = instruction_budget;
    config.invoke_callback = NULL;
    config.invoke_user_data = NULL;
    config.shared_budget_remaining = NULL;
    config.wide_registers = NULL;
    config.object_callback = NULL;
    config.object_user_data = NULL;
    status = apex_android_dex_vm_execute(&config, &result);
    free(code_units);
    *out_result = result;
    return status;
}

static int32_t sign_extend8(uint32_t value) {
    value &= UINT32_C(0xff);
    return (value & UINT32_C(0x80)) != 0u ?
        (int32_t)value - INT32_C(256) : (int32_t)value;
}

static int32_t sign_extend16(uint32_t value) {
    value &= UINT32_C(0xffff);
    return (value & UINT32_C(0x8000)) != 0u ?
        (int32_t)value - INT32_C(65536) : (int32_t)value;
}

static int32_t sign_extend4(uint32_t value) {
    value &= UINT32_C(0x0f);
    return (value & UINT32_C(0x08)) != 0u ?
        (int32_t)value - INT32_C(16) : (int32_t)value;
}

static int64_t signed32(uint32_t value) {
    return value <= (uint32_t)INT32_MAX ?
        (int64_t)value : (int64_t)value - INT64_C(4294967296);
}

static uint32_t arithmetic_shift_right(uint32_t value, uint32_t shift) {
    uint32_t result;
    if (shift == 0u) return value;
    result = value >> shift;
    if ((value & UINT32_C(0x80000000)) != 0u)
        result |= UINT32_MAX << (32u - shift);
    return result;
}

static int fetch_unit(const ApexAndroidDexVmConfig *config,
                      uint32_t pc, uint16_t *out_value) {
    if (config == NULL || out_value == NULL ||
        pc >= config->code_unit_count)
        return 0;
    *out_value = config->code_units[pc];
    return 1;
}

static int register_valid(const ApexAndroidDexVmConfig *config,
                          uint32_t index) {
    return config != NULL && index < config->register_count;
}

static int branch_target(const ApexAndroidDexVmConfig *config,
                         uint32_t pc, int32_t offset, uint32_t *out_target) {
    int64_t target = (int64_t)pc + (int64_t)offset;
    if (target < 0 || target >= (int64_t)config->code_unit_count)
        return 0;
    *out_target = (uint32_t)target;
    return 1;
}

static ApexAndroidDexVmStatus integer_binary(
    uint8_t operation, uint32_t left, uint32_t right, uint32_t *out_value) {
    int64_t lhs = signed32(left);
    int64_t rhs = signed32(right);
    if (out_value == NULL) return APEX_ANDROID_DEX_VM_ERR_ARGUMENT;

    switch (operation) {
        case 0u: *out_value = left + right; return APEX_ANDROID_DEX_VM_OK;
        case 1u: *out_value = left - right; return APEX_ANDROID_DEX_VM_OK;
        case 2u: *out_value = left * right; return APEX_ANDROID_DEX_VM_OK;
        case 3u:
            if (rhs == 0) return APEX_ANDROID_DEX_VM_ERR_DIV_ZERO;
            *out_value = (uint32_t)(lhs / rhs);
            return APEX_ANDROID_DEX_VM_OK;
        case 4u:
            if (rhs == 0) return APEX_ANDROID_DEX_VM_ERR_DIV_ZERO;
            *out_value = (uint32_t)(lhs % rhs);
            return APEX_ANDROID_DEX_VM_OK;
        case 5u: *out_value = left & right; return APEX_ANDROID_DEX_VM_OK;
        case 6u: *out_value = left | right; return APEX_ANDROID_DEX_VM_OK;
        case 7u: *out_value = left ^ right; return APEX_ANDROID_DEX_VM_OK;
        case 8u: *out_value = left << (right & 31u); return APEX_ANDROID_DEX_VM_OK;
        case 9u:
            *out_value = arithmetic_shift_right(left, right & 31u);
            return APEX_ANDROID_DEX_VM_OK;
        case 10u: *out_value = left >> (right & 31u); return APEX_ANDROID_DEX_VM_OK;
        default: return APEX_ANDROID_DEX_VM_ERR_OPCODE;
    }
}


static int64_t signed64(uint64_t value) {
    if (value <= (uint64_t)INT64_MAX) return (int64_t)value;
    return -INT64_C(1) - (int64_t)(~value);
}

static uint64_t arithmetic_shift_right64(uint64_t value, uint32_t shift) {
    uint64_t result;
    if (shift == 0u) return value;
    result = value >> shift;
    if ((value & UINT64_C(0x8000000000000000)) != 0u)
        result |= UINT64_MAX << (64u - shift);
    return result;
}

static ApexAndroidDexVmStatus long_binary(
    uint8_t operation, uint64_t left, uint64_t right, uint64_t *out_value) {
    int64_t lhs = signed64(left), rhs = signed64(right);
    if (out_value == NULL) return APEX_ANDROID_DEX_VM_ERR_ARGUMENT;
    switch (operation) {
        case 0u: *out_value = left + right; return APEX_ANDROID_DEX_VM_OK;
        case 1u: *out_value = left - right; return APEX_ANDROID_DEX_VM_OK;
        case 2u: *out_value = left * right; return APEX_ANDROID_DEX_VM_OK;
        case 3u:
            if (rhs == 0) return APEX_ANDROID_DEX_VM_ERR_DIV_ZERO;
            if (lhs == INT64_MIN && rhs == -1) *out_value = (uint64_t)INT64_MIN;
            else *out_value = (uint64_t)(lhs / rhs);
            return APEX_ANDROID_DEX_VM_OK;
        case 4u:
            if (rhs == 0) return APEX_ANDROID_DEX_VM_ERR_DIV_ZERO;
            if (lhs == INT64_MIN && rhs == -1) *out_value = 0u;
            else *out_value = (uint64_t)(lhs % rhs);
            return APEX_ANDROID_DEX_VM_OK;
        case 5u: *out_value = left & right; return APEX_ANDROID_DEX_VM_OK;
        case 6u: *out_value = left | right; return APEX_ANDROID_DEX_VM_OK;
        case 7u: *out_value = left ^ right; return APEX_ANDROID_DEX_VM_OK;
        case 8u: *out_value = left << ((uint32_t)right & 63u); return APEX_ANDROID_DEX_VM_OK;
        case 9u: *out_value = arithmetic_shift_right64(left, (uint32_t)right & 63u); return APEX_ANDROID_DEX_VM_OK;
        case 10u: *out_value = left >> ((uint32_t)right & 63u); return APEX_ANDROID_DEX_VM_OK;
        default: return APEX_ANDROID_DEX_VM_ERR_OPCODE;
    }
}

static int compare_condition(uint8_t opcode, uint32_t left, uint32_t right) {
    int64_t lhs = signed32(left);
    int64_t rhs = signed32(right);
    switch (opcode) {
        case 0x32u: return left == right;
        case 0x33u: return left != right;
        case 0x34u: return lhs < rhs;
        case 0x35u: return lhs >= rhs;
        case 0x36u: return lhs > rhs;
        case 0x37u: return lhs <= rhs;
        case 0x38u: return left == 0u;
        case 0x39u: return left != 0u;
        case 0x3au: return lhs < 0;
        case 0x3bu: return lhs >= 0;
        case 0x3cu: return lhs > 0;
        case 0x3du: return lhs <= 0;
        default: return 0;
    }
}

ApexAndroidDexVmStatus apex_android_dex_vm_execute(
    const ApexAndroidDexVmConfig *config,
    ApexAndroidDexVmResult *out_result) {
    ApexAndroidDexVmResult result;
    uint32_t pc = 0u;
    uint32_t pending_return_value = 0u;
    uint64_t pending_return_value_wide = 0u;
    uint8_t pending_return_valid = 0u;
    uint8_t pending_return_void = 1u;
    uint8_t pending_return_is_wide = 0u;

    memset(&result, 0, sizeof(result));
    result.status = APEX_ANDROID_DEX_VM_ERR_ARGUMENT;
    if (out_result != NULL) *out_result = result;
    if (config == NULL || out_result == NULL ||
        config->code_units == NULL ||
        (config->registers == NULL && config->register_count != 0u) ||
        config->code_unit_count == 0u ||
        config->instruction_budget == 0u)
        return result.status;
    if (config->code_unit_count > APEX_ANDROID_DEX_VM_MAX_CODE_UNITS ||
        config->register_count > APEX_ANDROID_DEX_VM_MAX_REGISTERS ||
        config->instruction_budget > APEX_ANDROID_DEX_VM_MAX_BUDGET) {
        result.status = APEX_ANDROID_DEX_VM_ERR_LIMIT;
        *out_result = result;
        return result.status;
    }

    while (pc < config->code_unit_count) {
        uint16_t first;
        uint8_t opcode, high;
        uint32_t next_pc;
        ApexAndroidDexVmStatus status = APEX_ANDROID_DEX_VM_OK;

        if (result.instructions_executed >= config->instruction_budget ||
            (config->shared_budget_remaining != NULL &&
             *config->shared_budget_remaining == 0u)) {
            result.status = APEX_ANDROID_DEX_VM_ERR_BUDGET;
            result.final_pc = pc;
            *out_result = result;
            return result.status;
        }
        if (!fetch_unit(config, pc, &first)) {
            result.status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
            result.final_pc = pc;
            *out_result = result;
            return result.status;
        }

        opcode = (uint8_t)(first & UINT16_C(0x00ff));
        high = (uint8_t)(first >> 8);
        next_pc = pc + 1u;
        ++result.instructions_executed;
        if (config->shared_budget_remaining != NULL)
            --*config->shared_budget_remaining;

        /* DEX move-result must immediately follow an invoke instruction. */
        if (opcode != 0x0au && opcode != 0x0bu && opcode != 0x0cu) {
            pending_return_valid = 0u;
            pending_return_void = 1u;
            pending_return_is_wide = 0u;
        }

        switch (opcode) {
            case 0x00u:
                break;

            /* Wide registers are stored separately, one uint64_t per DEX
               register index. The adjacent 32-bit register slot is still
               range-checked to preserve DEX pair bounds. */
            case 0x04u: case 0x05u: case 0x06u: {
                uint32_t a, b;
                uint16_t raw_a, raw_b;
                if (opcode == 0x04u) {
                    a = (uint32_t)(high & 0x0fu);
                    b = (uint32_t)(high >> 4);
                } else if (opcode == 0x05u) {
                    if (!fetch_unit(config, pc + 1u, &raw_b)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                        break;
                    }
                    a = high; b = (uint32_t)raw_b; next_pc = pc + 2u;
                } else {
                    if (!fetch_unit(config, pc + 1u, &raw_a) ||
                        !fetch_unit(config, pc + 2u, &raw_b)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                        break;
                    }
                    a = (uint32_t)raw_a; b = (uint32_t)raw_b;
                    next_pc = pc + 3u;
                }
                if (config->wide_registers == NULL ||
                    !register_valid(config, a) || a + 1u >= config->register_count ||
                    !register_valid(config, b) || b + 1u >= config->register_count)
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->wide_registers[a] = config->wide_registers[b];
                break;
            }

            case 0x01u: {
                uint32_t a = (uint32_t)(high & 0x0fu);
                uint32_t b = (uint32_t)(high >> 4);
                if (!register_valid(config, a) || !register_valid(config, b))
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->registers[a] = config->registers[b];
                break;
            }

            case 0x02u: {
                uint16_t source;
                uint32_t a = high;
                if (!fetch_unit(config, pc + 1u, &source)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                if (!register_valid(config, a) ||
                    !register_valid(config, (uint32_t)source))
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->registers[a] = config->registers[source];
                break;
            }

            case 0x03u: {
                uint16_t destination, source;
                if (!fetch_unit(config, pc + 1u, &destination) ||
                    !fetch_unit(config, pc + 2u, &source)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 3u;
                if (!register_valid(config, (uint32_t)destination) ||
                    !register_valid(config, (uint32_t)source))
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->registers[destination] = config->registers[source];
                break;
            }


            case 0x07u: case 0x08u: case 0x09u: {
                uint32_t a, b;
                uint16_t raw_a, raw_b;
                if (opcode == 0x07u) {
                    a = (uint32_t)(high & 0x0fu);
                    b = (uint32_t)(high >> 4);
                } else if (opcode == 0x08u) {
                    if (!fetch_unit(config, pc + 1u, &raw_b)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                        break;
                    }
                    a = high; b = (uint32_t)raw_b; next_pc = pc + 2u;
                } else {
                    if (!fetch_unit(config, pc + 1u, &raw_a) ||
                        !fetch_unit(config, pc + 2u, &raw_b)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                        break;
                    }
                    a = (uint32_t)raw_a; b = (uint32_t)raw_b;
                    next_pc = pc + 3u;
                }
                if (!register_valid(config, a) || !register_valid(config, b))
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->registers[a] = config->registers[b];
                break;
            }

            case 0x0au:
            case 0x0bu:
            case 0x0cu: {
                uint32_t destination = high;
                if (!pending_return_valid || pending_return_void ||
                    (opcode == 0x0bu) != (pending_return_is_wide != 0u)) {
                    status = APEX_ANDROID_DEX_VM_ERR_INVOKE;
                    break;
                }
                if (!register_valid(config, destination) ||
                    (opcode == 0x0bu && (config->wide_registers == NULL ||
                     destination + 1u >= config->register_count))) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (opcode == 0x0bu)
                    config->wide_registers[destination] = pending_return_value_wide;
                else
                    config->registers[destination] = pending_return_value;
                pending_return_valid = 0u;
                break;
            }

            case 0x10u: {
                if (config->wide_registers == NULL ||
                    !register_valid(config, high) ||
                    (uint32_t)high + 1u >= config->register_count) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                result.return_value_wide = config->wide_registers[high];
                result.return_is_wide = 1u;
                result.returned = 1u;
                result.return_is_void = 0u;
                result.final_pc = pc;
                result.status = APEX_ANDROID_DEX_VM_OK;
                *out_result = result;
                return result.status;
            }

            case 0x0eu:
                result.returned = 1u;
                result.return_is_void = 1u;
                result.final_pc = pc;
                result.status = APEX_ANDROID_DEX_VM_OK;
                *out_result = result;
                return result.status;

            case 0x0fu:
            case 0x11u: {
                uint32_t a = high;
                if (!register_valid(config, a)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                result.return_value = config->registers[a];
                result.returned = 1u;
                result.final_pc = pc;
                result.status = APEX_ANDROID_DEX_VM_OK;
                *out_result = result;
                return result.status;
            }

            case 0x12u: {
                /* 11n stores A in the low nibble and signed B in the high. */
                uint32_t a = (uint32_t)(high & 0x0fu);
                int32_t literal = sign_extend4((uint32_t)(high >> 4));
                if (!register_valid(config, a))
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->registers[a] = (uint32_t)literal;
                break;
            }

            case 0x13u: {
                uint16_t immediate;
                if (!fetch_unit(config, pc + 1u, &immediate)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                if (!register_valid(config, high))
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->registers[high] =
                        (uint32_t)sign_extend16((uint32_t)immediate);
                break;
            }

            case 0x14u: {
                uint16_t low, upper;
                uint32_t value;
                if (!fetch_unit(config, pc + 1u, &low) ||
                    !fetch_unit(config, pc + 2u, &upper)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 3u;
                value = (uint32_t)low | ((uint32_t)upper << 16);
                if (!register_valid(config, high))
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->registers[high] = value;
                break;
            }

            case 0x15u: {
                uint16_t immediate;
                if (!fetch_unit(config, pc + 1u, &immediate)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                if (!register_valid(config, high))
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                else
                    config->registers[high] = (uint32_t)immediate << 16;
                break;
            }

            case 0x16u: case 0x17u: case 0x18u: case 0x19u: {
                uint32_t a = high;
                uint64_t value = 0u;
                uint16_t w0, w1, w2, w3;
                if (config->wide_registers == NULL ||
                    !register_valid(config, a) || a + 1u >= config->register_count) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (opcode == 0x16u) {
                    if (!fetch_unit(config, pc + 1u, &w0)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE; break;
                    }
                    next_pc = pc + 2u;
                    value = (uint64_t)(int64_t)sign_extend16(w0);
                } else if (opcode == 0x17u) {
                    if (!fetch_unit(config, pc + 1u, &w0) ||
                        !fetch_unit(config, pc + 2u, &w1)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE; break;
                    }
                    next_pc = pc + 3u;
                    value = (uint32_t)w0 | ((uint64_t)w1 << 16);
                    value = (uint64_t)(int64_t)(int32_t)(uint32_t)value;
                } else if (opcode == 0x18u) {
                    if (!fetch_unit(config, pc + 1u, &w0) ||
                        !fetch_unit(config, pc + 2u, &w1) ||
                        !fetch_unit(config, pc + 3u, &w2) ||
                        !fetch_unit(config, pc + 4u, &w3)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE; break;
                    }
                    next_pc = pc + 5u;
                    value = (uint64_t)w0 | ((uint64_t)w1 << 16) |
                            ((uint64_t)w2 << 32) | ((uint64_t)w3 << 48);
                } else {
                    if (!fetch_unit(config, pc + 1u, &w0)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE; break;
                    }
                    next_pc = pc + 2u;
                    value = (uint64_t)(int64_t)(int16_t)w0;
                    value <<= 48;
                }
                config->wide_registers[a] = value;
                break;
            }


            case 0x21u: {
                uint32_t destination = (uint32_t)(high & 0x0fu);
                uint32_t array_register = (uint32_t)(high >> 4);
                uint64_t length = 0u;
                if (config->object_callback == NULL) {
                    status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    break;
                }
                if (!register_valid(config, destination) ||
                    !register_valid(config, array_register)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                status = config->object_callback(config->object_user_data,
                    APEX_ANDROID_DEX_OBJECT_ARRAY_LENGTH,
                    config->registers[array_register], 0u, 0u, 0u, &length);
                if (status == APEX_ANDROID_DEX_VM_OK) {
                    if (length > UINT32_MAX)
                        status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    else
                        config->registers[destination] = (uint32_t)length;
                }
                break;
            }

            case 0x22u: {
                uint16_t type_idx;
                uint64_t handle = 0u;
                if (!fetch_unit(config, pc + 1u, &type_idx)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                if (!register_valid(config, high)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (config->object_callback == NULL) {
                    status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    break;
                }
                status = config->object_callback(config->object_user_data,
                    APEX_ANDROID_DEX_OBJECT_NEW_INSTANCE, 0u,
                    (uint32_t)type_idx, 0u, 0u, &handle);
                if (status == APEX_ANDROID_DEX_VM_OK) {
                    if (handle > UINT32_MAX)
                        status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    else
                        config->registers[high] = (uint32_t)handle;
                }
                break;
            }

            case 0x23u: {
                uint16_t type_idx;
                uint32_t destination = (uint32_t)(high & 0x0fu);
                uint32_t length_register = (uint32_t)(high >> 4);
                uint64_t handle = 0u;
                if (!fetch_unit(config, pc + 1u, &type_idx)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                if (!register_valid(config, destination) ||
                    !register_valid(config, length_register)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (config->object_callback == NULL) {
                    status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    break;
                }
                status = config->object_callback(config->object_user_data,
                    APEX_ANDROID_DEX_OBJECT_NEW_ARRAY, 0u,
                    (uint32_t)type_idx,
                    config->registers[length_register], 0u, &handle);
                if (status == APEX_ANDROID_DEX_VM_OK) {
                    if (handle > UINT32_MAX)
                        status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    else
                        config->registers[destination] = (uint32_t)handle;
                }
                break;
            }

            case 0x28u: {
                int32_t offset = sign_extend8((uint32_t)high);
                if (!branch_target(config, pc, offset, &next_pc))
                    status = APEX_ANDROID_DEX_VM_ERR_BRANCH;
                break;
            }

            case 0x29u: {
                uint16_t raw;
                if (!fetch_unit(config, pc + 1u, &raw)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                if (!branch_target(config, pc, sign_extend16(raw), &next_pc))
                    status = APEX_ANDROID_DEX_VM_ERR_BRANCH;
                break;
            }

            case 0x2au: {
                uint16_t low, upper;
                uint32_t raw;
                int32_t offset;
                if (!fetch_unit(config, pc + 1u, &low) ||
                    !fetch_unit(config, pc + 2u, &upper)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                raw = (uint32_t)low | ((uint32_t)upper << 16);
                if (raw <= (uint32_t)INT32_MAX)
                    offset = (int32_t)raw;
                else
                    offset = (int32_t)((int64_t)raw - INT64_C(4294967296));
                if (!branch_target(config, pc, offset, &next_pc))
                    status = APEX_ANDROID_DEX_VM_ERR_BRANCH;
                break;
            }

            case 0x32u: case 0x33u: case 0x34u: case 0x35u:
            case 0x36u: case 0x37u: {
                uint16_t raw_offset;
                uint32_t a = (uint32_t)(high & 0x0fu);
                uint32_t b = (uint32_t)(high >> 4);
                if (!fetch_unit(config, pc + 1u, &raw_offset)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                if (!register_valid(config, a) || !register_valid(config, b)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (compare_condition(opcode, config->registers[a],
                                      config->registers[b]) &&
                    !branch_target(config, pc, sign_extend16(raw_offset),
                                   &next_pc))
                    status = APEX_ANDROID_DEX_VM_ERR_BRANCH;
                break;
            }

            case 0x38u: case 0x39u: case 0x3au:
            case 0x3bu: case 0x3cu: case 0x3du: {
                uint16_t raw_offset;
                if (!fetch_unit(config, pc + 1u, &raw_offset)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                if (!register_valid(config, high)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (compare_condition(opcode, config->registers[high], 0u)) {
                    if (!branch_target(config, pc, sign_extend16(raw_offset),
                                       &next_pc))
                        status = APEX_ANDROID_DEX_VM_ERR_BRANCH;
                }
                break;
            }


            case 0x44u: case 0x45u: case 0x46u: case 0x47u:
            case 0x48u: case 0x49u: case 0x4au:
            case 0x4bu: case 0x4cu: case 0x4du: case 0x4eu:
            case 0x4fu: case 0x50u: case 0x51u: {
                uint16_t operands;
                uint32_t value_register = (uint32_t)high;
                uint32_t array_register, index_register;
                uint32_t kind, is_put;
                uint64_t value = 0u;
                uint8_t operation;
                if (!fetch_unit(config, pc + 1u, &operands)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                array_register = (uint32_t)(operands & 0x00ffu);
                index_register = (uint32_t)(operands >> 8);
                is_put = opcode >= 0x4bu;
                kind = is_put ? (uint32_t)(opcode - 0x4bu) :
                                (uint32_t)(opcode - 0x44u);
                operation = is_put ? APEX_ANDROID_DEX_OBJECT_ARRAY_SET :
                                     APEX_ANDROID_DEX_OBJECT_ARRAY_GET;
                if (!register_valid(config, value_register) ||
                    !register_valid(config, array_register) ||
                    !register_valid(config, index_register)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (config->object_callback == NULL) {
                    status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    break;
                }
                if (kind == APEX_ANDROID_DEX_VALUE_WIDE) {
                    if (config->wide_registers == NULL ||
                        value_register + 1u >= config->register_count) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                        break;
                    }
                    if (is_put) value = config->wide_registers[value_register];
                } else if (is_put) {
                    value = config->registers[value_register];
                }
                status = config->object_callback(config->object_user_data,
                    operation, config->registers[array_register],
                    config->registers[index_register], kind, value, &value);
                if (status == APEX_ANDROID_DEX_VM_OK && !is_put) {
                    if (kind == APEX_ANDROID_DEX_VALUE_WIDE)
                        config->wide_registers[value_register] = value;
                    else
                        config->registers[value_register] = (uint32_t)value;
                }
                break;
            }

            case 0x7bu:
            case 0x7cu: {
                uint32_t a = (uint32_t)(high & 0x0fu);
                uint32_t b = (uint32_t)(high >> 4);
                if (!register_valid(config, a) || !register_valid(config, b)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                config->registers[a] = opcode == 0x7bu ?
                    (uint32_t)(0u - config->registers[b]) :
                    ~config->registers[b];
                break;
            }


            case 0x7du:
            case 0x7eu: {
                uint32_t a = (uint32_t)(high & 0x0fu);
                uint32_t b = (uint32_t)(high >> 4);
                if (config->wide_registers == NULL ||
                    !register_valid(config, a) || a + 1u >= config->register_count ||
                    !register_valid(config, b) || b + 1u >= config->register_count) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                config->wide_registers[a] = opcode == 0x7du ?
                    (uint64_t)(0u - config->wide_registers[b]) :
                    ~config->wide_registers[b];
                break;
            }


            case 0x52u: case 0x53u: case 0x54u: case 0x55u:
            case 0x56u: case 0x57u: case 0x58u:
            case 0x59u: case 0x5au: case 0x5bu: case 0x5cu:
            case 0x5du: case 0x5eu: case 0x5fu: {
                uint16_t field_idx;
                uint32_t value_register = (uint32_t)(high & 0x0fu);
                uint32_t object_register = (uint32_t)(high >> 4);
                uint32_t kind, is_put;
                uint64_t value = 0u;
                uint8_t operation;
                if (!fetch_unit(config, pc + 1u, &field_idx)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                is_put = opcode >= 0x59u;
                kind = is_put ? (uint32_t)(opcode - 0x59u) :
                                (uint32_t)(opcode - 0x52u);
                operation = is_put ? APEX_ANDROID_DEX_OBJECT_INSTANCE_SET :
                                     APEX_ANDROID_DEX_OBJECT_INSTANCE_GET;
                if (!register_valid(config, value_register) ||
                    !register_valid(config, object_register)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (config->object_callback == NULL) {
                    status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    break;
                }
                if (kind == APEX_ANDROID_DEX_VALUE_WIDE) {
                    if (config->wide_registers == NULL ||
                        value_register + 1u >= config->register_count) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                        break;
                    }
                    if (is_put) value = config->wide_registers[value_register];
                } else if (is_put) {
                    value = config->registers[value_register];
                }
                status = config->object_callback(config->object_user_data,
                    operation, config->registers[object_register],
                    (uint32_t)field_idx, kind, value, &value);
                if (status == APEX_ANDROID_DEX_VM_OK && !is_put) {
                    if (kind == APEX_ANDROID_DEX_VALUE_WIDE)
                        config->wide_registers[value_register] = value;
                    else
                        config->registers[value_register] = (uint32_t)value;
                }
                break;
            }

            case 0x60u: case 0x61u: case 0x62u: case 0x63u:
            case 0x64u: case 0x65u: case 0x66u:
            case 0x67u: case 0x68u: case 0x69u: case 0x6au:
            case 0x6bu: case 0x6cu: case 0x6du: {
                uint16_t field_idx;
                uint32_t value_register = (uint32_t)high;
                uint32_t kind = opcode < 0x67u ?
                    (uint32_t)(opcode - 0x60u) :
                    (uint32_t)(opcode - 0x67u);
                uint32_t is_put = opcode >= 0x67u;
                uint64_t value = 0u;
                uint8_t operation = is_put ?
                    APEX_ANDROID_DEX_OBJECT_STATIC_SET :
                    APEX_ANDROID_DEX_OBJECT_STATIC_GET;
                if (!fetch_unit(config, pc + 1u, &field_idx)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 2u;
                if (!register_valid(config, value_register)) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (config->object_callback == NULL) {
                    status = APEX_ANDROID_DEX_VM_ERR_OBJECT;
                    break;
                }
                if (kind == APEX_ANDROID_DEX_VALUE_WIDE) {
                    if (config->wide_registers == NULL ||
                        value_register + 1u >= config->register_count) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                        break;
                    }
                    if (is_put) value = config->wide_registers[value_register];
                } else if (is_put) {
                    value = config->registers[value_register];
                }
                status = config->object_callback(config->object_user_data,
                    operation, 0u, (uint32_t)field_idx, kind, value, &value);
                if (status == APEX_ANDROID_DEX_VM_OK && !is_put) {
                    if (kind == APEX_ANDROID_DEX_VALUE_WIDE)
                        config->wide_registers[value_register] = value;
                    else
                        config->registers[value_register] = (uint32_t)value;
                }
                break;
            }

            case 0x6eu: case 0x6fu: case 0x70u:
            case 0x71u: case 0x72u:
            case 0x74u: case 0x75u: case 0x76u:
            case 0x77u: case 0x78u: {
                uint16_t method_idx, register_word;
                uint32_t argument_count, arguments[255];
                uint32_t i, return_value = 0u;
                uint64_t return_value_wide = 0u;
                uint8_t return_is_void = 1u, return_is_wide = 0u;
                int range_form = opcode >= 0x74u;

                if (config->invoke_callback == NULL) {
                    status = APEX_ANDROID_DEX_VM_ERR_INVOKE;
                    break;
                }
                if (!fetch_unit(config, pc + 1u, &method_idx) ||
                    !fetch_unit(config, pc + 2u, &register_word)) {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    break;
                }
                next_pc = pc + 3u;
                argument_count = range_form ? (uint32_t)high :
                                 (uint32_t)(high >> 4);
                if (argument_count > config->register_count) {
                    status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                    break;
                }
                if (range_form) {
                    uint32_t first_register = (uint32_t)register_word;
                    if (argument_count > config->register_count -
                        (first_register <= config->register_count ?
                         first_register : config->register_count)) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                        break;
                    }
                    for (i = 0u; i < argument_count; ++i)
                        arguments[i] = config->registers[first_register + i];
                } else {
                    uint32_t encoded[5];
                    encoded[0] = (uint32_t)(register_word & 0x0fu);
                    encoded[1] = (uint32_t)((register_word >> 4) & 0x0fu);
                    encoded[2] = (uint32_t)((register_word >> 8) & 0x0fu);
                    encoded[3] = (uint32_t)((register_word >> 12) & 0x0fu);
                    encoded[4] = (uint32_t)(high & 0x0fu);
                    for (i = 0u; i < argument_count; ++i) {
                        if (!register_valid(config, encoded[i])) {
                            status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                            break;
                        }
                        arguments[i] = config->registers[encoded[i]];
                    }
                    if (status != APEX_ANDROID_DEX_VM_OK) break;
                }
                status = config->invoke_callback(
                    config->invoke_user_data, opcode, (uint32_t)method_idx,
                    arguments, argument_count, &return_value, &return_value_wide,
                    &return_is_void, &return_is_wide);
                if (status != APEX_ANDROID_DEX_VM_OK) break;
                pending_return_value = return_value;
                pending_return_value_wide = return_value_wide;
                pending_return_void = return_is_void ? 1u : 0u;
                pending_return_is_wide = return_is_wide ? 1u : 0u;
                pending_return_valid = 1u;
                break;
            }

            default:
                if (opcode >= 0x90u && opcode <= 0x9au) {
                    uint16_t operands;
                    uint32_t a = high;
                    uint32_t b, c;
                    if (!fetch_unit(config, pc + 1u, &operands)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                        break;
                    }
                    next_pc = pc + 2u;
                    b = (uint32_t)(operands & UINT16_C(0x00ff));
                    c = (uint32_t)(operands >> 8);
                    if (!register_valid(config, a) ||
                        !register_valid(config, b) ||
                        !register_valid(config, c)) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                        break;
                    }
                    status = integer_binary((uint8_t)(opcode - 0x90u),
                        config->registers[b], config->registers[c],
                        &config->registers[a]);

                } else if (opcode >= 0x9bu && opcode <= 0xa5u) {
                    uint16_t operands;
                    uint32_t a = high, b, c;
                    uint8_t operation = (uint8_t)(opcode - 0x9bu);
                    if (!fetch_unit(config, pc + 1u, &operands)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE; break;
                    }
                    next_pc = pc + 2u;
                    b = (uint32_t)(operands & 0x00ffu);
                    c = (uint32_t)(operands >> 8);
                    if (config->wide_registers == NULL ||
                        !register_valid(config, a) || a + 1u >= config->register_count ||
                        !register_valid(config, b) || !register_valid(config, c) ||
                        (operation < 8u &&
                         (b + 1u >= config->register_count ||
                          c + 1u >= config->register_count))) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER; break;
                    }
                    status = long_binary(operation, config->wide_registers[b],
                        operation < 8u ? config->wide_registers[c] :
                                         (uint64_t)config->registers[c],
                        &config->wide_registers[a]);
                } else if (opcode >= 0xbbu && opcode <= 0xc5u) {
                    uint32_t a = (uint32_t)(high & 0x0fu);
                    uint32_t b = (uint32_t)(high >> 4);
                    uint8_t operation = (uint8_t)(opcode - 0xbbu);
                    if (config->wide_registers == NULL ||
                        !register_valid(config, a) || a + 1u >= config->register_count ||
                        !register_valid(config, b) ||
                        (operation < 8u && b + 1u >= config->register_count)) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER; break;
                    }
                    status = long_binary(operation, config->wide_registers[a],
                        operation < 8u ? config->wide_registers[b] :
                                         (uint64_t)config->registers[b],
                        &config->wide_registers[a]);
                } else if (opcode >= 0xb0u && opcode <= 0xbau) {
                    uint32_t a = (uint32_t)(high & 0x0fu);
                    uint32_t b = (uint32_t)(high >> 4);
                    if (!register_valid(config, a) || !register_valid(config, b)) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                        break;
                    }
                    status = integer_binary((uint8_t)(opcode - 0xb0u),
                        config->registers[a], config->registers[b],
                        &config->registers[a]);
                } else if (opcode >= 0xd0u && opcode <= 0xd7u) {
                    uint16_t raw_literal;
                    uint32_t a = high;
                    int32_t literal;
                    uint32_t left, right, value;
                    uint8_t operation = (uint8_t)(opcode - 0xd0u);
                    if (!fetch_unit(config, pc + 1u, &raw_literal)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                        break;
                    }
                    next_pc = pc + 2u;
                    if (!register_valid(config, a)) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                        break;
                    }
                    literal = sign_extend16(raw_literal);
                    left = config->registers[a];
                    right = (uint32_t)literal;
                    if (operation == 1u)
                        status = integer_binary(1u, right, left, &value);
                    else
                        status = integer_binary(operation, left, right, &value);
                    if (status == APEX_ANDROID_DEX_VM_OK)
                        config->registers[a] = value;
                } else if (opcode >= 0xd8u && opcode <= 0xe2u) {
                    uint16_t operands;
                    uint32_t a = high;
                    uint32_t raw, b;
                    int32_t literal;
                    uint32_t value;
                    uint8_t operation = (uint8_t)(opcode - 0xd8u);
                    if (!fetch_unit(config, pc + 1u, &operands)) {
                        status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                        break;
                    }
                    next_pc = pc + 2u;
                    b = (uint32_t)(operands & UINT16_C(0x00ff));
                    raw = (uint32_t)(operands >> 8);
                    if (!register_valid(config, a) || !register_valid(config, b)) {
                        status = APEX_ANDROID_DEX_VM_ERR_REGISTER;
                        break;
                    }
                    literal = sign_extend8(raw);
                    if (operation == 1u)
                        status = integer_binary(1u, (uint32_t)literal,
                                                config->registers[b], &value);
                    else
                        status = integer_binary(operation, config->registers[b],
                                                (uint32_t)literal, &value);
                    if (status == APEX_ANDROID_DEX_VM_OK)
                        config->registers[a] = value;
                } else {
                    status = APEX_ANDROID_DEX_VM_ERR_OPCODE;
                    result.unsupported_opcode = opcode;
                }
                break;
        }

        if (status != APEX_ANDROID_DEX_VM_OK) {
            result.status = status;
            result.final_pc = pc;
            *out_result = result;
            return status;
        }
        pc = next_pc;
    }

    result.status = APEX_ANDROID_DEX_VM_ERR_NO_RETURN;
    result.final_pc = pc;
    *out_result = result;
    return result.status;
}

const char *apex_android_dex_vm_status_string(ApexAndroidDexVmStatus status) {
    switch (status) {
        case APEX_ANDROID_DEX_VM_OK: return "ok";
        case APEX_ANDROID_DEX_VM_ERR_ARGUMENT: return "invalid DEX VM input";
        case APEX_ANDROID_DEX_VM_ERR_LIMIT: return "DEX VM safety limit exceeded";
        case APEX_ANDROID_DEX_VM_ERR_OPCODE: return "DEX opcode is unsupported";
        case APEX_ANDROID_DEX_VM_ERR_REGISTER: return "DEX register index is out of range";
        case APEX_ANDROID_DEX_VM_ERR_BRANCH: return "DEX branch target is out of range";
        case APEX_ANDROID_DEX_VM_ERR_DIV_ZERO: return "integer division by zero";
        case APEX_ANDROID_DEX_VM_ERR_BUDGET: return "DEX instruction budget exhausted";
        case APEX_ANDROID_DEX_VM_ERR_NO_RETURN: return "DEX method ended without a return";
        case APEX_ANDROID_DEX_VM_ERR_CODE_ITEM: return "DEX code_item metadata or range is invalid";
        case APEX_ANDROID_DEX_VM_ERR_TRY_CATCH: return "DEX exception handlers require ART exception support";
        case APEX_ANDROID_DEX_VM_ERR_INVOKE: return "DEX invoke requires a registered method dispatcher or valid return";
        case APEX_ANDROID_DEX_VM_ERR_OBJECT: return "DEX object or array operation requires a valid ART heap callback";
        default: return "unknown DEX VM status";
    }
}
