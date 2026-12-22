#include "android_art.h"

#include <stdlib.h>
#include <string.h>

static uint16_t art_read_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static ApexAndroidArtStatus art_execute_internal(
    ApexAndroidArtSession *session, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    ApexAndroidArtResult *out_result);

static ApexAndroidDexVmStatus art_invoke(
    void *user_data, uint8_t opcode, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    uint32_t *out_return_value, uint64_t *out_return_value_wide,
    uint8_t *out_return_is_void, uint8_t *out_return_is_wide) {
    ApexAndroidArtSession *session = (ApexAndroidArtSession *)user_data;
    ApexAndroidArtResult nested;
    ApexAndroidArtStatus status;

    if (session == NULL || out_return_value == NULL ||
        out_return_value_wide == NULL || out_return_is_void == NULL ||
        out_return_is_wide == NULL)
        return APEX_ANDROID_DEX_VM_ERR_ARGUMENT;

    /* invoke-polymorphic/custom require call-site and proto semantics that
       this first same-DEX interpreter layer does not implement. */
    if (opcode == 0xfau || opcode == 0xfbu ||
        opcode == 0xfcu || opcode == 0xfdu)
        return APEX_ANDROID_DEX_VM_ERR_INVOKE;

    status = art_execute_internal(session, method_idx, arguments,
                                  argument_count, &nested);
    if (status != APEX_ANDROID_ART_OK)
        return APEX_ANDROID_DEX_VM_ERR_INVOKE;
    *out_return_value = nested.return_value;
    *out_return_value_wide = nested.return_value_wide;
    *out_return_is_void = nested.return_is_void;
    *out_return_is_wide = nested.returned && !nested.return_is_void &&
                          nested.return_value_wide != 0u ? 1u : 0u;
    return APEX_ANDROID_DEX_VM_OK;
}

ApexAndroidArtStatus apex_android_art_session_init(
    ApexAndroidArtSession *session, const ApexAndroidDexImage *image,
    uint32_t instruction_budget, uint32_t max_depth) {
    if (session == NULL || image == NULL || image->data == NULL ||
        image->size == 0u || instruction_budget == 0u ||
        instruction_budget > APEX_ANDROID_DEX_VM_MAX_BUDGET ||
        max_depth == 0u || max_depth > APEX_ANDROID_ART_MAX_DEPTH)
        return APEX_ANDROID_ART_ERR_ARGUMENT;
    memset(session, 0, sizeof(*session));
    session->image = image;
    session->instruction_budget = instruction_budget;
    session->budget_remaining = instruction_budget;
    session->max_depth = max_depth;
    session->status = APEX_ANDROID_ART_OK;
    return APEX_ANDROID_ART_OK;
}

static ApexAndroidArtStatus art_execute_internal(
    ApexAndroidArtSession *session, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    ApexAndroidArtResult *out_result) {
    ApexAndroidDexMethodInfo method;
    ApexAndroidDexCodeItemInfo code;
    ApexAndroidDexVmConfig config;
    ApexAndroidDexVmResult vm_result;
    ApexAndroidDexStatus dex_status;
    ApexAndroidDexVmStatus vm_status;
    uint32_t *registers = NULL;
    uint64_t *wide_registers = NULL;
    uint16_t *code_units = NULL;
    uint32_t i;
    ApexAndroidArtStatus result = APEX_ANDROID_ART_ERR_VM;

    if (out_result != NULL) memset(out_result, 0, sizeof(*out_result));
    if (session == NULL || session->image == NULL ||
        session->image->data == NULL || out_result == NULL ||
        (arguments == NULL && argument_count != 0u))
        return APEX_ANDROID_ART_ERR_ARGUMENT;
    if (session->current_depth >= session->max_depth) {
        out_result->status = APEX_ANDROID_ART_ERR_RECURSION;
        return out_result->status;
    }
    if (session->budget_remaining == 0u) {
        out_result->status = APEX_ANDROID_ART_ERR_BUDGET;
        return out_result->status;
    }

    dex_status = apex_android_dex_find_method_by_index(
        session->image->data, session->image->size, method_idx, &method);
    if (dex_status != APEX_ANDROID_DEX_OK) {
        out_result->status = APEX_ANDROID_ART_ERR_METHOD;
        return out_result->status;
    }
    if (method.code_offset == 0u) {
        out_result->status = APEX_ANDROID_ART_ERR_NATIVE_OR_ABSTRACT;
        return out_result->status;
    }
    vm_status = apex_android_dex_code_item_inspect(
        session->image->data, session->image->size, method.code_offset, &code);
    if (vm_status != APEX_ANDROID_DEX_VM_OK) {
        out_result->status = APEX_ANDROID_ART_ERR_VM;
        return out_result->status;
    }
    if (argument_count != code.ins_size) {
        out_result->status = APEX_ANDROID_ART_ERR_ARGUMENT_WORDS;
        return out_result->status;
    }
    if (code.tries_size != 0u) {
        out_result->status = APEX_ANDROID_ART_ERR_UNSUPPORTED;
        return out_result->status;
    }

    registers = (uint32_t *)calloc(code.registers_size == 0u ? 1u :
                                   code.registers_size, sizeof(uint32_t));
    wide_registers = (uint64_t *)calloc(code.registers_size == 0u ? 1u :
                                        code.registers_size, sizeof(uint64_t));
    code_units = (uint16_t *)malloc((size_t)code.insns_size * sizeof(uint16_t));
    if (registers == NULL || wide_registers == NULL || code_units == NULL) {
        result = APEX_ANDROID_ART_ERR_VM;
        goto cleanup;
    }
    for (i = 0u; i < argument_count; ++i)
        registers[(uint32_t)code.registers_size - argument_count + i] =
            arguments[i];
    for (i = 0u; i < code.insns_size; ++i)
        code_units[i] = art_read_u16(code.insns_data + (size_t)i * 2u);

    memset(&config, 0, sizeof(config));
    config.code_units = code_units;
    config.code_unit_count = code.insns_size;
    config.registers = registers;
    config.wide_registers = wide_registers;
    config.register_count = code.registers_size;
    config.instruction_budget = session->budget_remaining;
    config.invoke_callback = art_invoke;
    config.invoke_user_data = session;
    config.shared_budget_remaining = &session->budget_remaining;

    ++session->current_depth;
    vm_status = apex_android_dex_vm_execute(&config, &vm_result);
    --session->current_depth;
    session->instructions_executed += vm_result.instructions_executed;

    if (vm_status != APEX_ANDROID_DEX_VM_OK) {
        result = vm_status == APEX_ANDROID_DEX_VM_ERR_BUDGET ?
            APEX_ANDROID_ART_ERR_BUDGET : APEX_ANDROID_ART_ERR_VM;
        goto cleanup;
    }
    out_result->return_value = vm_result.return_value;
    out_result->return_value_wide = vm_result.return_value_wide;
    out_result->returned = vm_result.returned;
    out_result->return_is_void = vm_result.return_is_void;
    out_result->instructions_executed = session->instructions_executed;
    result = APEX_ANDROID_ART_OK;

cleanup:
    free(code_units);
    free(registers);
    free(wide_registers);
    out_result->status = result;
    session->status = result;
    return result;
}

ApexAndroidArtStatus apex_android_art_execute_method(
    ApexAndroidArtSession *session, uint32_t method_idx,
    const uint32_t *arguments, uint32_t argument_count,
    ApexAndroidArtResult *out_result) {
    if (session == NULL) return APEX_ANDROID_ART_ERR_ARGUMENT;
    session->instructions_executed = 0u;
    session->budget_remaining = session->instruction_budget;
    session->current_depth = 0u;
    return art_execute_internal(session, method_idx, arguments,
                                argument_count, out_result);
}

const char *apex_android_art_status_string(ApexAndroidArtStatus status) {
    switch (status) {
        case APEX_ANDROID_ART_OK: return "ok";
        case APEX_ANDROID_ART_ERR_ARGUMENT: return "invalid ART session argument";
        case APEX_ANDROID_ART_ERR_METHOD: return "DEX method could not be resolved";
        case APEX_ANDROID_ART_ERR_NATIVE_OR_ABSTRACT: return "method has no DEX code";
        case APEX_ANDROID_ART_ERR_ARGUMENT_WORDS: return "DEX invoke argument word count mismatch";
        case APEX_ANDROID_ART_ERR_RECURSION: return "DEX call stack depth limit reached";
        case APEX_ANDROID_ART_ERR_BUDGET: return "DEX instruction budget exhausted";
        case APEX_ANDROID_ART_ERR_VM: return "DEX virtual machine execution failed";
        case APEX_ANDROID_ART_ERR_UNSUPPORTED: return "DEX exception or unsupported runtime feature";
        default: return "unknown ART execution status";
    }
}
