#include "a64_jit.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#if !defined(__x86_64__) && !defined(_M_X64)
#error "APEX TransLayer JIT currently requires an x86-64 host"
#endif

enum {
    X_RAX = 0, X_RCX = 1, X_RDX = 2,
    X_RSI = 6, X_RDI = 7, X_R10 = 10, X_R11 = 11
};

typedef struct {
    uint8_t *bytes;
    size_t capacity;
    size_t length;
    size_t fail_jumps[A64_MAX_BLOCK_OPS * 8];
    size_t fail_jump_count;
    int failed;
} CodeWriter;

static void emit_u8(CodeWriter *w, uint8_t value) {
    if (w->failed || w->length >= w->capacity) {
        w->failed = 1;
        return;
    }
    w->bytes[w->length++] = value;
}

static void emit_u32(CodeWriter *w, uint32_t value) {
    emit_u8(w, (uint8_t)value);
    emit_u8(w, (uint8_t)(value >> 8));
    emit_u8(w, (uint8_t)(value >> 16));
    emit_u8(w, (uint8_t)(value >> 24));
}

static void emit_u64(CodeWriter *w, uint64_t value) {
    emit_u32(w, (uint32_t)value);
    emit_u32(w, (uint32_t)(value >> 32));
}

static void emit_rex(CodeWriter *w, int width64, unsigned reg, unsigned index,
                     unsigned base) {
    uint8_t rex = (uint8_t)(0x40u |
        (width64 ? 0x08u : 0u) |
        ((reg & 8u) ? 0x04u : 0u) |
        ((index & 8u) ? 0x02u : 0u) |
        ((base & 8u) ? 0x01u : 0u));
    if (rex != 0x40u) emit_u8(w, rex);
}

static void emit_modrm_disp32(CodeWriter *w, unsigned reg, unsigned base,
                              int32_t displacement) {
    emit_u8(w, (uint8_t)(0x80u | ((reg & 7u) << 3) | (base & 7u)));
    emit_u32(w, (uint32_t)displacement);
}

static void emit_mov_reg_mem(CodeWriter *w, unsigned reg, unsigned base,
                             int32_t displacement, int width64) {
    emit_rex(w, width64, reg, 0, base);
    emit_u8(w, 0x8b);
    emit_modrm_disp32(w, reg, base, displacement);
}

static void emit_mov_mem_reg(CodeWriter *w, unsigned base, int32_t displacement,
                             unsigned reg, int width64) {
    emit_rex(w, width64, reg, 0, base);
    emit_u8(w, 0x89);
    emit_modrm_disp32(w, reg, base, displacement);
}

static void emit_movabs_rax(CodeWriter *w, uint64_t value) {
    emit_u8(w, 0x48);
    emit_u8(w, 0xb8);
    emit_u64(w, value);
}

static void emit_movabs_rcx(CodeWriter *w, uint64_t value) {
    emit_u8(w, 0x48);
    emit_u8(w, 0xb9);
    emit_u64(w, value);
}

static void emit_mov_eax_imm32(CodeWriter *w, uint32_t value) {
    emit_u8(w, 0xb8);
    emit_u32(w, value);
}

static void emit_store_rax_state(CodeWriter *w, size_t offset) {
    emit_mov_mem_reg(w, X_RDI, (int32_t)offset, X_RAX, 1);
}

static void emit_zero_eax(CodeWriter *w) {
    emit_u8(w, 0x31);
    emit_u8(w, 0xc0);
}

static void emit_jump_if(CodeWriter *w, uint8_t condition) {
    size_t patch;
    emit_u8(w, 0x0f);
    emit_u8(w, (uint8_t)(0x80u | condition));
    patch = w->length;
    emit_u32(w, 0);
    if (w->fail_jump_count >= A64_MAX_BLOCK_OPS * 8) {
        w->failed = 1;
        return;
    }
    w->fail_jumps[w->fail_jump_count++] = patch;
}

static int patch_fail_jumps(CodeWriter *w, size_t target) {
    size_t i;
    for (i = 0; i < w->fail_jump_count; ++i) {
        int64_t delta = (int64_t)target - (int64_t)(w->fail_jumps[i] + 4);
        if (delta < INT32_MIN || delta > INT32_MAX) return 0;
        w->bytes[w->fail_jumps[i] + 0] = (uint8_t)delta;
        w->bytes[w->fail_jumps[i] + 1] = (uint8_t)((uint64_t)delta >> 8);
        w->bytes[w->fail_jumps[i] + 2] = (uint8_t)((uint64_t)delta >> 16);
        w->bytes[w->fail_jumps[i] + 3] = (uint8_t)((uint64_t)delta >> 24);
    }
    return 1;
}

static int32_t state_x_offset(uint8_t reg) {
    return (int32_t)(offsetof(A64CpuState, x) + ((size_t)reg * sizeof(uint64_t)));
}

static int32_t state_sp_offset(void) {
    return (int32_t)offsetof(A64CpuState, sp);
}

static int32_t state_pc_offset(void) {
    return (int32_t)offsetof(A64CpuState, pc);
}

static int32_t state_nzcv_offset(void) {
    return (int32_t)offsetof(A64CpuState, nzcv);
}

static int32_t state_tpidr_el0_offset(void) {
    return (int32_t)offsetof(A64CpuState, tpidr_el0);
}

static void emit_guest_read(CodeWriter *w, uint8_t reg, uint8_t width,
                            int reg31_is_sp, unsigned host_reg) {
    if (reg == 31 && !reg31_is_sp) {
        if (host_reg == X_RAX) emit_zero_eax(w);
        else if (host_reg == X_RCX) {
            emit_u8(w, 0x31);
            emit_u8(w, 0xc9);
        } else if (host_reg == X_RDX) {
            emit_u8(w, 0x31); emit_u8(w, 0xd2);
        } else if (host_reg == X_R10) {
            emit_u8(w, 0x45); emit_u8(w, 0x31); emit_u8(w, 0xd2);
        } else {
            w->failed = 1;
        }
        return;
    }
    emit_mov_reg_mem(w, host_reg, X_RDI,
        reg == 31 ? state_sp_offset() : state_x_offset(reg),
        width == 64);
}

static void emit_guest_write_rax(CodeWriter *w, uint8_t reg,
                                 int reg31_is_sp) {
    if (reg == 31 && !reg31_is_sp) return;
    emit_store_rax_state(w, (size_t)(reg == 31 ? state_sp_offset()
                                                : state_x_offset(reg)));
}

static void emit_pc_advance(CodeWriter *w, uint64_t pc) {
    emit_movabs_rax(w, pc + 4);
    emit_store_rax_state(w, (size_t)state_pc_offset());
}

static void emit_mov_wide(CodeWriter *w, const A64IROp *op) {
    uint64_t immediate = op->immediate << op->shift_amount;
    if (op->rd == 31) return;
    if (op->opcode == A64_OP_MOVZ) {
        if (op->width == 64) emit_movabs_rax(w, immediate);
        else emit_mov_eax_imm32(w, (uint32_t)immediate);
    } else if (op->opcode == A64_OP_MOVN) {
        if (op->width == 64) emit_movabs_rax(w, ~immediate);
        else emit_mov_eax_imm32(w, ~(uint32_t)immediate);
    } else if (op->opcode == A64_OP_MOVK) {
        uint64_t lane_mask = UINT64_C(0xffff) << op->shift_amount;
        if (op->width == 64) {
            emit_mov_reg_mem(w, X_RAX, X_RDI, state_x_offset(op->rd), 1);
            emit_movabs_rcx(w, ~lane_mask);
            emit_u8(w, 0x48); emit_u8(w, 0x21); emit_u8(w, 0xc8);
            emit_movabs_rcx(w, immediate);
            emit_u8(w, 0x48); emit_u8(w, 0x09); emit_u8(w, 0xc8);
        } else {
            emit_mov_reg_mem(w, X_RAX, X_RDI, state_x_offset(op->rd), 0);
            emit_u8(w, 0x25);
            emit_u32(w, (uint32_t)~lane_mask);
            emit_u8(w, 0x0d);
            emit_u32(w, (uint32_t)immediate);
        }
    } else {
        w->failed = 1;
        return;
    }
    emit_guest_write_rax(w, op->rd, 0);
}

static void emit_store_nzcv_from_host_flags(CodeWriter *w, int subtract) {
    /* Capture arithmetic flags before any flag-changing instruction executes. */
    emit_u8(w, 0x9c); /* pushfq */
    emit_u8(w, 0x59); /* pop rcx */
    emit_u8(w, 0x31); emit_u8(w, 0xc0); /* xor eax,eax */

    /* N = SF (RFLAGS bit 7) -> NZCV bit 31. */
    emit_u8(w, 0x89); emit_u8(w, 0xca); /* mov edx,ecx */
    emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 7);
    emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
    emit_u8(w, 0xc1); emit_u8(w, 0xe2); emit_u8(w, 31);
    emit_u8(w, 0x09); emit_u8(w, 0xd0); /* or eax,edx */

    /* Z = ZF (RFLAGS bit 6) -> NZCV bit 30. */
    emit_u8(w, 0x89); emit_u8(w, 0xca);
    emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 6);
    emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
    emit_u8(w, 0xc1); emit_u8(w, 0xe2); emit_u8(w, 30);
    emit_u8(w, 0x09); emit_u8(w, 0xd0);

    /* C = CF for addition, !CF for subtraction (no borrow). */
    emit_u8(w, 0x89); emit_u8(w, 0xca);
    emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
    if (subtract) { emit_u8(w, 0x83); emit_u8(w, 0xf2); emit_u8(w, 1); }
    emit_u8(w, 0xc1); emit_u8(w, 0xe2); emit_u8(w, 29);
    emit_u8(w, 0x09); emit_u8(w, 0xd0);

    /* V = OF (RFLAGS bit 11) -> NZCV bit 28. */
    emit_u8(w, 0x89); emit_u8(w, 0xca);
    emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 11);
    emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
    emit_u8(w, 0xc1); emit_u8(w, 0xe2); emit_u8(w, 28);
    emit_u8(w, 0x09); emit_u8(w, 0xd0);
    emit_mov_mem_reg(w, X_RDI, state_nzcv_offset(), X_RAX, 0);
}

static void emit_add_sub_imm(CodeWriter *w, const A64IROp *op) {
    int set_flags = op->opcode == A64_OP_ADDS_IMM || op->opcode == A64_OP_SUBS_IMM;
    int subtract = op->opcode == A64_OP_SUB_IMM || op->opcode == A64_OP_SUBS_IMM;
    emit_guest_read(w, op->rn, op->width, 1, X_RAX);
    if (op->width == 64) emit_u8(w, 0x48);
    emit_u8(w, subtract ? 0x2d : 0x05);
    emit_u32(w, (uint32_t)op->immediate);
    emit_guest_write_rax(w, op->rd, set_flags ? 0 : 1);
    if (set_flags) emit_store_nzcv_from_host_flags(w, subtract);
}

static void emit_add_sub_reg(CodeWriter *w, const A64IROp *op) {
    int set_flags = op->opcode == A64_OP_ADDS_REG || op->opcode == A64_OP_SUBS_REG;
    int subtract = op->opcode == A64_OP_SUB_REG || op->opcode == A64_OP_SUBS_REG;
    emit_guest_read(w, op->rn, op->width, 0, X_RAX);
    emit_guest_read(w, op->rm, op->width, 0, X_RCX);
    if (op->shift_amount != 0) {
        if (op->width == 64) emit_u8(w, 0x48);
        emit_u8(w, 0xc1);
        emit_u8(w, (uint8_t)(op->shift_type == 0 ? 0xe1 : 0xe9));
        emit_u8(w, op->shift_amount);
    }
    if (op->width == 64) emit_u8(w, 0x48);
    emit_u8(w, subtract ? 0x29 : 0x01);
    emit_u8(w, 0xc8); /* RAX = RAX +/- RCX */
    emit_guest_write_rax(w, op->rd, 0);
    if (set_flags) emit_store_nzcv_from_host_flags(w, subtract);
}

static void emit_condition_boolean(CodeWriter *w, uint8_t condition);

static void emit_adc_sbc(CodeWriter *w, const A64IROp *op) {
    int subtract = op->opcode == A64_OP_SBC || op->opcode == A64_OP_SBCS;
    int set_flags = op->opcode == A64_OP_ADCS || op->opcode == A64_OP_SBCS;

    emit_guest_read(w, op->rn, op->width, 0, X_RAX);
    emit_guest_read(w, op->rm, op->width, 0, X_RCX);
    emit_mov_reg_mem(w, X_RDX, X_RDI, state_nzcv_offset(), 0);
    emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 29); /* SHR EDX,29 */
    emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);  /* AND EDX,1 */
    if (subtract) {
        emit_u8(w, 0x83); emit_u8(w, 0xf2); emit_u8(w, 1); /* XOR EDX,1 */
    }
    emit_u8(w, 0x0f); emit_u8(w, 0xba); emit_u8(w, 0xe2); emit_u8(w, 0); /* BT EDX,0 -> CF */

    if (op->width == 64) emit_u8(w, 0x48);
    emit_u8(w, subtract ? 0x19 : 0x11);
    emit_u8(w, 0xc8); /* SBB/ADC RAX/EAX,RCX/ECX */

    emit_guest_write_rax(w, op->rd, 0);
    if (set_flags) emit_store_nzcv_from_host_flags(w, subtract);
}

static void emit_csel(CodeWriter *w, const A64IROp *op) {
    int width64 = op->width == 64;

    if (op->condition > 14 || op->shift_type > 3) {
        w->failed = 1;
        return;
    }

    /* RCX starts as the false-case operand and receives its CS* transform. */
    emit_guest_read(w, op->rm, op->width, 0, X_RCX);
    if (op->shift_type == 1) {
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x83); emit_u8(w, 0xc1); emit_u8(w, 0x01); /* inc rcx/ecx */
    } else if (op->shift_type == 2) {
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0xf7); emit_u8(w, 0xd1); /* not rcx/ecx */
    } else if (op->shift_type == 3) {
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0xf7); emit_u8(w, 0xd9); /* neg rcx/ecx */
    }

    /* R10 carries the true-case operand across the NZCV predicate calculation. */
    emit_guest_read(w, op->rn, op->width, 0, X_R10);
    emit_mov_reg_mem(w, X_RAX, X_RDI, state_nzcv_offset(), 0);
    emit_u8(w, 0xc1); emit_u8(w, 0xe8); emit_u8(w, 28); /* NZCV -> low condition nibble */
    emit_condition_boolean(w, op->condition);
    emit_u8(w, 0x85); emit_u8(w, 0xc0); /* test eax,eax */
    emit_u8(w, 0x4c); emit_u8(w, 0x0f); emit_u8(w, 0x44);
    emit_u8(w, 0xd1); /* cmove r10,rcx: false selects transformed Xm */
    emit_u8(w, 0x4c); emit_u8(w, 0x89); emit_u8(w, 0xd0); /* mov rax,r10 */
    emit_guest_write_rax(w, op->rd, 0);
}

static void emit_variable_shift(CodeWriter *w, const A64IROp *op) {
    uint8_t modrm;
    emit_guest_read(w, op->rn, op->width, 0, X_RAX);
    emit_guest_read(w, op->rm, op->width, 0, X_RCX);
    if (op->width == 64) emit_u8(w, 0x48);
    emit_u8(w, 0xd3); /* shift/rotate r/m, CL */
    switch ((A64IROpcode)op->opcode) {
        case A64_OP_LSLV: modrm = 0xe0; break; /* SHL */
        case A64_OP_LSRV: modrm = 0xe8; break; /* SHR */
        case A64_OP_ASRV: modrm = 0xf8; break; /* SAR */
        case A64_OP_RORV: modrm = 0xc8; break; /* ROR */
        default: w->failed = 1; return;
    }
    emit_u8(w, modrm);
    emit_guest_write_rax(w, op->rd, 0);
}

static void emit_madd_msub(CodeWriter *w, const A64IROp *op) {
    int width64 = op->width == 64;

    /* x86-64 IMUL returns the low register-width product, matching A64 wraparound. */
    emit_guest_read(w, op->rn, op->width, 0, X_RAX);
    emit_guest_read(w, op->rm, op->width, 0, X_RCX);
    emit_guest_read(w, op->condition, op->width, 0, X_RDX);

    if (width64) emit_u8(w, 0x48);
    emit_u8(w, 0x0f); emit_u8(w, 0xaf); emit_u8(w, 0xc1); /* imul rax/eax,rcx/ecx */

    if (op->opcode == A64_OP_MADD) {
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x01); emit_u8(w, 0xd0); /* add rax/eax,rdx/edx */
    } else if (op->opcode == A64_OP_MSUB) {
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x29); emit_u8(w, 0xc2); /* sub rdx/edx,rax/eax */
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x89); emit_u8(w, 0xd0); /* mov rax/eax,rdx/edx */
    } else {
        w->failed = 1;
        return;
    }

    emit_guest_write_rax(w, op->rd, 0);
}

static void emit_logical(CodeWriter *w, const A64IROp *op) {
    emit_guest_read(w, op->rn, op->width, 0, X_RAX);
    emit_guest_read(w, op->rm, op->width, 0, X_RCX);

    if (op->shift_amount != 0) {
        if (op->width == 64) emit_u8(w, 0x48);
        emit_u8(w, 0xc1);
        emit_u8(w, (uint8_t)(op->shift_type == 0 ? 0xe1 : 0xe9));
        emit_u8(w, op->shift_amount);
    }

    if (op->width == 64) emit_u8(w, 0x48);
    if (op->opcode == A64_OP_AND) {
        emit_u8(w, 0x21); emit_u8(w, 0xc8);
    } else if (op->opcode == A64_OP_ORR) {
        emit_u8(w, 0x09); emit_u8(w, 0xc8);
    } else if (op->opcode == A64_OP_EOR) {
        emit_u8(w, 0x31); emit_u8(w, 0xc8);
    } else {
        w->failed = 1;
        return;
    }
    emit_guest_write_rax(w, op->rd, 0);
}

static void emit_bitfield(CodeWriter *w, const A64IROp *op) {
    int width64 = op->width == 64;
    if (op->opcode == A64_OP_BFM) {
        /* Rotate and mask the source, then merge into the old destination. */
        emit_guest_read(w, op->rn, op->width, 0, X_RAX);
        if (op->shift_amount != 0) {
            if (width64) emit_u8(w, 0x48);
            emit_u8(w, 0xc1); emit_u8(w, 0xc8);
            emit_u8(w, op->shift_amount); /* ror rax/eax,imm */
        }
        emit_movabs_rcx(w, op->immediate);
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x21); emit_u8(w, 0xc8); /* and rax/eax,rcx/ecx */
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x89); emit_u8(w, 0xc2); /* rdx/edx = bot */
        emit_guest_read(w, op->rd, op->width, 0, X_RAX);
        emit_movabs_rcx(w, ~op->immediate);
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x21); emit_u8(w, 0xc8); /* preserve bits outside wmask */
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x09); emit_u8(w, 0xd0); /* or rax/eax,rdx/edx */
    } else if (op->opcode == A64_OP_UBFM) {
        emit_guest_read(w, op->rn, op->width, 0, X_RAX);
        if (op->shift_amount != 0) {
            if (width64) emit_u8(w, 0x48);
            emit_u8(w, 0xc1); emit_u8(w, 0xc8);
            emit_u8(w, op->shift_amount);
        }
        emit_movabs_rcx(w, op->immediate & op->immediate2);
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x21); emit_u8(w, 0xc8); /* bot & wmask & tmask */
    } else if (op->opcode == A64_OP_SBFM) {
        /* RDX keeps the unrotated source for the arithmetic sign fill. */
        emit_guest_read(w, op->rn, op->width, 0, X_RDX);
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x89); emit_u8(w, 0xd0); /* rax/eax = source */
        if (op->shift_amount != 0) {
            if (width64) emit_u8(w, 0x48);
            emit_u8(w, 0xc1); emit_u8(w, 0xc8);
            emit_u8(w, op->shift_amount); /* ror bot */
        }
        emit_movabs_rcx(w, op->immediate & op->immediate2);
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x21); emit_u8(w, 0xc8); /* bot & wmask & tmask */
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0xc1); emit_u8(w, 0xea);
        emit_u8(w, op->condition); /* lsr source,imms */
        emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 0x01); /* isolate src[imms] */
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0xf7); emit_u8(w, 0xda); /* negate to form all-zero/all-one sign fill */
        emit_movabs_rcx(w, ~op->immediate2);
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x21); emit_u8(w, 0xca); /* top & ~tmask */
        if (width64) emit_u8(w, 0x48);
        emit_u8(w, 0x09); emit_u8(w, 0xd0); /* merge top and bot */
    } else {
        w->failed = 1;
        return;
    }
    emit_guest_write_rax(w, op->rd, 0);
}

static void emit_logical_immediate(CodeWriter *w, const A64IROp *op) {
    int set_flags = op->opcode == A64_OP_ANDS_IMM;
    emit_guest_read(w, op->rn, op->width, 0, X_RAX);
    emit_movabs_rcx(w, op->immediate);
    if (op->width == 64) emit_u8(w, 0x48);
    if (op->opcode == A64_OP_AND_IMM || set_flags) {
        emit_u8(w, 0x21); emit_u8(w, 0xc8); /* and rax/eax,rcx/ecx */
    } else if (op->opcode == A64_OP_ORR_IMM) {
        emit_u8(w, 0x09); emit_u8(w, 0xc8); /* or rax/eax,rcx/ecx */
    } else if (op->opcode == A64_OP_EOR_IMM) {
        emit_u8(w, 0x31); emit_u8(w, 0xc8); /* xor rax/eax,rcx/ecx */
    } else {
        w->failed = 1;
        return;
    }
    emit_guest_write_rax(w, op->rd, 0);
    if (set_flags) emit_store_nzcv_from_host_flags(w, 0);
}

static void emit_add_signed_offset(CodeWriter *w, uint64_t encoded_offset);

static void emit_memory_access(CodeWriter *w, const A64IROp *op) {
    /* RAX = effective address; RDX preserves checked pre/post writeback. */
    int post_index = op->opcode != A64_OP_LDR_LITERAL && op->shift_type == 2;
    if (op->opcode == A64_OP_LDR_LITERAL) {
        emit_movabs_rax(w, op->immediate);
    } else if (op->shift_type == 3) {
        int signed_offset = op->condition == 6 || op->condition == 7;
        emit_guest_read(w, op->rn, 64, 1, X_RAX);
        emit_guest_read(w, op->rm,
                        (op->condition == 2 || op->condition == 6) ? 32 : 64,
                        0, X_RCX);
        if (op->condition == 6) {
            emit_u8(w, 0x48); emit_u8(w, 0x63); emit_u8(w, 0xc9); /* movsxd rcx,ecx */
        }
        if (op->shift_amount != 0) {
            emit_u8(w, 0x48); emit_u8(w, 0xc1); emit_u8(w, 0xe1);
            emit_u8(w, op->shift_amount); /* shl rcx,scale */
        }
        emit_u8(w, 0x48); emit_u8(w, 0x01); emit_u8(w, 0xc8); /* add rax,rcx */
        if (!signed_offset)
            emit_jump_if(w, 0x2); /* unsigned effective-address overflow */
    } else {
        emit_guest_read(w, op->rn, 64, 1, X_RAX);
        if (post_index) {
            emit_add_signed_offset(w, op->immediate);
            emit_u8(w, 0x48); emit_u8(w, 0x89); emit_u8(w, 0xc2); /* rdx = updated base */
            emit_guest_read(w, op->rn, 64, 1, X_RAX); /* restore old base for access */
        } else if (op->shift_type == 1) {
            emit_add_signed_offset(w, op->immediate);
            emit_u8(w, 0x48); emit_u8(w, 0x89); emit_u8(w, 0xc2); /* rdx = writeback */
        } else {
            emit_add_signed_offset(w, op->immediate);
        }
    }

    /* Validate the guest range before constructing a host pointer. */
    emit_u8(w, 0x48); emit_u8(w, 0x85); emit_u8(w, 0xf6); /* test rsi,rsi */
    emit_jump_if(w, 0x4); /* zero */
    emit_u8(w, 0x4c); emit_u8(w, 0x8b); emit_u8(w, 0x96);
    emit_u32(w, (uint32_t)offsetof(A64Memory, guest_base)); /* r10 = guest_base */
    emit_u8(w, 0x4c); emit_u8(w, 0x39); emit_u8(w, 0xd0); /* cmp rax,r10 */
    emit_jump_if(w, 0x2); /* below base */
    emit_u8(w, 0x4c); emit_u8(w, 0x29); emit_u8(w, 0xd0); /* rax -= r10 */

    emit_u8(w, 0x4c); emit_u8(w, 0x8b); emit_u8(w, 0x9e);
    emit_u32(w, (uint32_t)offsetof(A64Memory, size)); /* r11 = size */
    emit_u8(w, 0x4c); emit_u8(w, 0x39); emit_u8(w, 0xd8); /* cmp rax,r11 */
    emit_jump_if(w, 0x7); /* above size */
    emit_u8(w, 0x49); emit_u8(w, 0x29); emit_u8(w, 0xc3); /* r11 -= rax */
    emit_u8(w, 0x49); emit_u8(w, 0x83); emit_u8(w, 0xfb); emit_u8(w, op->width);
    emit_jump_if(w, 0x2); /* remaining bytes < access width */

    emit_u8(w, 0x48); emit_u8(w, 0x8b); emit_u8(w, 0x0e); /* rcx = data */
    emit_u8(w, 0x48); emit_u8(w, 0x85); emit_u8(w, 0xc9); /* test rcx,rcx */
    emit_jump_if(w, 0x4); /* null data pointer */
    emit_u8(w, 0x48); emit_u8(w, 0x01); emit_u8(w, 0xc1); /* rcx += delta */

    if (op->opcode == A64_OP_LDR_SIGNED) {
        if (op->result_width == 64) {
            if (op->width == 1) {
                emit_u8(w, 0x48); emit_u8(w, 0x0f); emit_u8(w, 0xbe); emit_u8(w, 0x01);
            } else if (op->width == 2) {
                emit_u8(w, 0x48); emit_u8(w, 0x0f); emit_u8(w, 0xbf); emit_u8(w, 0x01);
            } else if (op->width == 4) {
                emit_u8(w, 0x48); emit_u8(w, 0x63); emit_u8(w, 0x01);
            } else {
                w->failed = 1;
                return;
            }
        } else if (op->result_width == 32) {
            if (op->width == 1) {
                emit_u8(w, 0x0f); emit_u8(w, 0xbe); emit_u8(w, 0x01);
            } else if (op->width == 2) {
                emit_u8(w, 0x0f); emit_u8(w, 0xbf); emit_u8(w, 0x01);
            } else if (op->width == 4) {
                emit_u8(w, 0x8b); emit_u8(w, 0x01);
            } else {
                w->failed = 1;
                return;
            }
        } else {
            w->failed = 1;
            return;
        }
        emit_guest_write_rax(w, op->rd, 0);
    } else if (op->opcode == A64_OP_LDR || op->opcode == A64_OP_LDR_LITERAL) {
        if (op->opcode == A64_OP_LDR_LITERAL && op->shift_type == 1) {
            emit_u8(w, 0x48); emit_u8(w, 0x63); emit_u8(w, 0x01); /* movsxd rax,[rcx] */
        } else if (op->width == 1) {
            emit_u8(w, 0x0f); emit_u8(w, 0xb6); emit_u8(w, 0x01);
        } else if (op->width == 2) {
            emit_u8(w, 0x0f); emit_u8(w, 0xb7); emit_u8(w, 0x01);
        } else if (op->width == 4) {
            emit_u8(w, 0x8b); emit_u8(w, 0x01);
        } else if (op->width == 8) {
            emit_u8(w, 0x48); emit_u8(w, 0x8b); emit_u8(w, 0x01);
        } else {
            w->failed = 1;
            return;
        }
        emit_guest_write_rax(w, op->rd, 0);
    } else if (op->opcode == A64_OP_STR) {
        if (op->rd == 31) emit_zero_eax(w);
        else emit_mov_reg_mem(w, X_RAX, X_RDI, state_x_offset(op->rd),
                              op->width == 8);
        if (op->width == 1) {
            emit_u8(w, 0x88); emit_u8(w, 0x01);
        } else if (op->width == 2) {
            emit_u8(w, 0x66); emit_u8(w, 0x89); emit_u8(w, 0x01);
        } else if (op->width == 4) {
            emit_u8(w, 0x89); emit_u8(w, 0x01);
        } else if (op->width == 8) {
            emit_u8(w, 0x48); emit_u8(w, 0x89); emit_u8(w, 0x01);
        } else {
            w->failed = 1;
            return;
        }
    } else {
        w->failed = 1;
    }

    /* Apply writeback only after successful memory access. */
    if (op->opcode != A64_OP_LDR_LITERAL &&
        (op->shift_type == 1 || op->shift_type == 2)) {
        emit_u8(w, 0x48); emit_u8(w, 0x89); emit_u8(w, 0xd0); /* rax = rdx */
        emit_guest_write_rax(w, op->rn, 1);
    }
}

static void emit_condition_boolean(CodeWriter *w, uint8_t condition) {
    switch (condition) {
        case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7: {
            uint8_t shift = condition <= 1 ? 2 :
                            (condition <= 3 ? 1 : (condition <= 5 ? 3 : 0));
            if (shift != 0) {
                emit_u8(w, 0xc1); emit_u8(w, 0xe8); emit_u8(w, shift);
            }
            emit_u8(w, 0x83); emit_u8(w, 0xe0); emit_u8(w, 1);
            if ((condition & 1u) != 0) {
                emit_u8(w, 0x83); emit_u8(w, 0xf0); emit_u8(w, 1);
            }
            break;
        }
        case 8: /* HI: C && !Z */
            emit_u8(w, 0x89); emit_u8(w, 0xc2);
            emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 1);
            emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
            emit_u8(w, 0xc1); emit_u8(w, 0xe8); emit_u8(w, 2);
            emit_u8(w, 0x83); emit_u8(w, 0xe0); emit_u8(w, 1);
            emit_u8(w, 0x83); emit_u8(w, 0xf0); emit_u8(w, 1);
            emit_u8(w, 0x21); emit_u8(w, 0xd0);
            break;
        case 9: /* LS: !C || Z */
            emit_u8(w, 0x89); emit_u8(w, 0xc2);
            emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 1);
            emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
            emit_u8(w, 0x83); emit_u8(w, 0xf2); emit_u8(w, 1);
            emit_u8(w, 0xc1); emit_u8(w, 0xe8); emit_u8(w, 2);
            emit_u8(w, 0x83); emit_u8(w, 0xe0); emit_u8(w, 1);
            emit_u8(w, 0x09); emit_u8(w, 0xd0);
            break;
        case 10: case 11: /* GE/LT: N ==/!= V */
            emit_u8(w, 0x89); emit_u8(w, 0xc2);
            emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 3);
            emit_u8(w, 0x31); emit_u8(w, 0xc2);
            emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
            if (condition == 10) {
                emit_u8(w, 0x83); emit_u8(w, 0xf2); emit_u8(w, 1);
            }
            emit_u8(w, 0x89); emit_u8(w, 0xd0);
            break;
        case 12: /* GT: !Z && (N == V) */
            emit_u8(w, 0x89); emit_u8(w, 0xc2);
            emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 3);
            emit_u8(w, 0x31); emit_u8(w, 0xc2);
            emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
            emit_u8(w, 0x83); emit_u8(w, 0xf2); emit_u8(w, 1);
            emit_u8(w, 0xc1); emit_u8(w, 0xe8); emit_u8(w, 2);
            emit_u8(w, 0x83); emit_u8(w, 0xe0); emit_u8(w, 1);
            emit_u8(w, 0x83); emit_u8(w, 0xf0); emit_u8(w, 1);
            emit_u8(w, 0x21); emit_u8(w, 0xd0);
            break;
        case 13: /* LE: Z || (N != V) */
            emit_u8(w, 0x89); emit_u8(w, 0xc2);
            emit_u8(w, 0xc1); emit_u8(w, 0xea); emit_u8(w, 3);
            emit_u8(w, 0x31); emit_u8(w, 0xc2);
            emit_u8(w, 0x83); emit_u8(w, 0xe2); emit_u8(w, 1);
            emit_u8(w, 0xc1); emit_u8(w, 0xe8); emit_u8(w, 2);
            emit_u8(w, 0x83); emit_u8(w, 0xe0); emit_u8(w, 1);
            emit_u8(w, 0x09); emit_u8(w, 0xd0);
            break;
        case 14:
            emit_mov_eax_imm32(w, 1);
            break;
        default:
            w->failed = 1;
            break;
    }
}

static void emit_branch(CodeWriter *w, const A64IROp *op) {
    if (op->opcode == A64_OP_B) {
        emit_movabs_rax(w, op->immediate);
    } else if (op->opcode == A64_OP_BL) {
        emit_movabs_rax(w, op->pc + 4);
        emit_store_rax_state(w, (size_t)state_x_offset(30));
        emit_movabs_rax(w, op->immediate);
    } else if (op->opcode == A64_OP_RET) {
        emit_guest_read(w, op->rn, 64, 0, X_RAX);
    } else if (op->opcode == A64_OP_BR || op->opcode == A64_OP_BLR) {
        if (op->opcode == A64_OP_BLR) {
            emit_movabs_rax(w, op->pc + 4);
            emit_guest_write_rax(w, 30, 0);
        }
        emit_guest_read(w, op->rn, 64, 0, X_RAX);
    } else if (op->opcode == A64_OP_CBZ || op->opcode == A64_OP_CBNZ) {
        emit_guest_read(w, op->rn, op->width, 0, X_R10);
        if (op->shift_type == 1) {
            if ((op->width != 32 && op->width != 64) ||
                op->shift_amount >= op->width) {
                w->failed = 1;
                return;
            }
            emit_u8(w, op->width == 64 ? 0x49 : 0x41);
            emit_u8(w, 0x0f); emit_u8(w, 0xba); emit_u8(w, 0xe2);
            emit_u8(w, op->shift_amount); /* BT R10/R10D, imm8 */
        } else {
            if (op->shift_type != 0 ||
                (op->width != 32 && op->width != 64)) {
                w->failed = 1;
                return;
            }
            if (op->width == 64) {
                emit_u8(w, 0x4d); emit_u8(w, 0x85); emit_u8(w, 0xd2);
            } else {
                emit_u8(w, 0x45); emit_u8(w, 0x85); emit_u8(w, 0xd2);
            }
        }
        emit_movabs_rax(w, op->pc + 4);
        emit_movabs_rcx(w, op->immediate);
        emit_u8(w, 0x48); emit_u8(w, 0x0f);
        if (op->shift_type == 1)
            emit_u8(w, op->opcode == A64_OP_CBZ ? 0x43 : 0x42);
        else
            emit_u8(w, op->opcode == A64_OP_CBZ ? 0x44 : 0x45);
        emit_u8(w, 0xc1); /* CMOVNC/CMOVC for TBZ/TBNZ; CMOVZ/CMOVNZ for CBZ/CBNZ */
    } else if (op->opcode == A64_OP_B_COND) {
        emit_mov_reg_mem(w, X_RAX, X_RDI, state_nzcv_offset(), 0);
        emit_u8(w, 0xc1); emit_u8(w, 0xe8); emit_u8(w, 28); /* shr eax,28 */
        emit_condition_boolean(w, op->condition);
        emit_u8(w, 0x85); emit_u8(w, 0xc0); /* test eax,eax */
        emit_movabs_rax(w, op->pc + 4);
        emit_movabs_rcx(w, op->immediate);
        emit_u8(w, 0x48); emit_u8(w, 0x0f); emit_u8(w, 0x45);
        emit_u8(w, 0xc1); /* cmovne rax,rcx */
    } else {
        w->failed = 1;
        return;
    }
    emit_store_rax_state(w, (size_t)state_pc_offset());
    emit_mov_eax_imm32(w, 1);
    emit_u8(w, 0xc3);
}

static void emit_add_signed_offset(CodeWriter *w, uint64_t encoded_offset) {
    int64_t offset = (int64_t)encoded_offset;
    uint64_t magnitude;
    if (offset == 0) return;
    if (offset > 0) {
        magnitude = (uint64_t)offset;
        emit_movabs_rcx(w, magnitude);
        emit_u8(w, 0x48); emit_u8(w, 0x01); emit_u8(w, 0xc8); /* add rax,rcx */
        emit_jump_if(w, 0x2); /* unsigned address overflow */
    } else {
        magnitude = (uint64_t)(-(offset + 1)) + 1u;
        emit_movabs_rcx(w, magnitude);
        emit_u8(w, 0x48); emit_u8(w, 0x29); emit_u8(w, 0xc8); /* sub rax,rcx */
        emit_jump_if(w, 0x2); /* unsigned address underflow */
    }
}

static void emit_pair_memory_access(CodeWriter *w, const A64IROp *op) {
    uint8_t total_width = (uint8_t)(op->width * 2u);
    int post_index = op->shift_type == 2;

    /* RAX = effective address; RDX preserves checked writeback until success. */
    emit_guest_read(w, op->rn, 64, 1, X_RAX);
    if (post_index) {
        emit_add_signed_offset(w, op->immediate);
        emit_u8(w, 0x48); emit_u8(w, 0x89); emit_u8(w, 0xc2); /* rdx = updated base */
        emit_guest_read(w, op->rn, 64, 1, X_RAX); /* restore original access address */
    } else {
        if (op->shift_type == 1) {
            emit_add_signed_offset(w, op->immediate);
            emit_u8(w, 0x48); emit_u8(w, 0x89); emit_u8(w, 0xc2); /* rdx = writeback */
        } else {
            emit_add_signed_offset(w, op->immediate);
        }
    }

    /* Validate both elements as one contiguous range before touching memory. */
    emit_u8(w, 0x48); emit_u8(w, 0x85); emit_u8(w, 0xf6); /* test rsi,rsi */
    emit_jump_if(w, 0x4);
    emit_u8(w, 0x4c); emit_u8(w, 0x8b); emit_u8(w, 0x96);
    emit_u32(w, (uint32_t)offsetof(A64Memory, guest_base)); /* r10 = guest_base */
    emit_u8(w, 0x4c); emit_u8(w, 0x39); emit_u8(w, 0xd0); /* cmp rax,r10 */
    emit_jump_if(w, 0x2);
    emit_u8(w, 0x4c); emit_u8(w, 0x29); emit_u8(w, 0xd0); /* rax -= r10 */
    emit_u8(w, 0x4c); emit_u8(w, 0x8b); emit_u8(w, 0x9e);
    emit_u32(w, (uint32_t)offsetof(A64Memory, size)); /* r11 = size */
    emit_u8(w, 0x4c); emit_u8(w, 0x39); emit_u8(w, 0xd8); /* cmp rax,r11 */
    emit_jump_if(w, 0x7);
    emit_u8(w, 0x49); emit_u8(w, 0x29); emit_u8(w, 0xc3); /* r11 -= rax */
    emit_u8(w, 0x49); emit_u8(w, 0x83); emit_u8(w, 0xfb); emit_u8(w, total_width);
    emit_jump_if(w, 0x2);
    emit_u8(w, 0x48); emit_u8(w, 0x8b); emit_u8(w, 0x0e); /* rcx = data */
    emit_u8(w, 0x48); emit_u8(w, 0x85); emit_u8(w, 0xc9);
    emit_jump_if(w, 0x4);
    emit_u8(w, 0x48); emit_u8(w, 0x01); emit_u8(w, 0xc1); /* rcx += delta */

    if (op->opcode == A64_OP_LDP) {
        emit_mov_reg_mem(w, X_RAX, X_RCX, 0, op->width == 8);
        emit_guest_write_rax(w, op->rd, 0);
        emit_mov_reg_mem(w, X_RAX, X_RCX, (int32_t)op->width, op->width == 8);
        emit_guest_write_rax(w, op->rm, 0);
    } else if (op->opcode == A64_OP_STP) {
        emit_guest_read(w, op->rd, op->width == 8 ? 64 : 32, 0, X_RAX);
        emit_mov_mem_reg(w, X_RCX, 0, X_RAX, op->width == 8);
        emit_guest_read(w, op->rm, op->width == 8 ? 64 : 32, 0, X_RAX);
        emit_mov_mem_reg(w, X_RCX, (int32_t)op->width, X_RAX, op->width == 8);
    } else {
        w->failed = 1;
        return;
    }

    /* The writeback value was overflow-checked before memory was touched. */
    if (op->shift_type != 0) {
        emit_u8(w, 0x48); emit_u8(w, 0x89); emit_u8(w, 0xd0); /* rax = rdx */
        emit_guest_write_rax(w, op->rn, 1);
    }
}

static A64JitStatus emit_block(const A64Block *block, CodeWriter *w) {
    uint32_t i;
    for (i = 0; i < block->count && !w->failed; ++i) {
        const A64IROp *op = &block->ops[i];
        emit_pc_advance(w, op->pc);
        switch ((A64IROpcode)op->opcode) {
            case A64_OP_NOP:
                break;
            case A64_OP_MRS_TPIDR_EL0:
                if (op->width != 64) return A64_JIT_ERR_UNSUPPORTED;
                emit_mov_reg_mem(w, X_RAX, X_RDI, state_tpidr_el0_offset(), 1);
                emit_guest_write_rax(w, op->rd, 0);
                break;
            case A64_OP_MSR_TPIDR_EL0:
                if (op->width != 64) return A64_JIT_ERR_UNSUPPORTED;
                emit_guest_read(w, op->rn, 64, 0, X_RAX);
                emit_store_rax_state(w, (size_t)state_tpidr_el0_offset());
                break;
            case A64_OP_MOVZ:
            case A64_OP_MOVK:
            case A64_OP_MOVN:
                if ((op->width != 32 && op->width != 64) ||
                    op->immediate > UINT64_C(0xffff) ||
                    op->shift_amount > 48 || (op->shift_amount % 16) != 0 ||
                    (op->width == 32 && op->shift_amount > 16))
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_mov_wide(w, op);
                break;
            case A64_OP_ADR:
            case A64_OP_ADRP:
                emit_movabs_rax(w, op->immediate);
                emit_guest_write_rax(w, op->rd, 0);
                break;
            case A64_OP_ADD_IMM:
            case A64_OP_SUB_IMM:
            case A64_OP_ADDS_IMM:
            case A64_OP_SUBS_IMM:
                if (op->width != 32 && op->width != 64)
                    return A64_JIT_ERR_UNSUPPORTED;
                if (op->immediate > UINT32_MAX)
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_add_sub_imm(w, op);
                break;
            case A64_OP_ADD_REG:
            case A64_OP_SUB_REG:
            case A64_OP_ADDS_REG:
            case A64_OP_SUBS_REG:
                if ((op->width != 32 && op->width != 64) ||
                    op->shift_type > 1 || op->shift_amount >= op->width)
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_add_sub_reg(w, op);
                break;
            case A64_OP_ADC:
            case A64_OP_SBC:
            case A64_OP_ADCS:
            case A64_OP_SBCS:
                if (op->width != 32 && op->width != 64)
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_adc_sbc(w, op);
                if (w->failed) return A64_JIT_ERR_CAPACITY;
                break;
            case A64_OP_CSEL:
                if ((op->width != 32 && op->width != 64) ||
                    op->condition > 14 || op->shift_type > 3)
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_csel(w, op);
                if (w->failed) return A64_JIT_ERR_CAPACITY;
                break;
            case A64_OP_LSLV:
            case A64_OP_LSRV:
            case A64_OP_ASRV:
            case A64_OP_RORV:
                if (op->width != 32 && op->width != 64)
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_variable_shift(w, op);
                if (w->failed) return A64_JIT_ERR_CAPACITY;
                break;
            case A64_OP_MADD:
            case A64_OP_MSUB:
                if (op->width != 32 && op->width != 64)
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_madd_msub(w, op);
                if (w->failed) return A64_JIT_ERR_CAPACITY;
                break;
            case A64_OP_SBFM:
            case A64_OP_BFM:
            case A64_OP_UBFM:
                if ((op->width != 32 && op->width != 64) ||
                    op->shift_amount >= op->width ||
                    op->condition >= op->width ||
                    (op->width == 32 &&
                     ((op->immediate >> 32) != 0 || (op->immediate2 >> 32) != 0)))
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_bitfield(w, op);
                if (w->failed) return A64_JIT_ERR_CAPACITY;
                break;
            case A64_OP_AND_IMM:
            case A64_OP_ORR_IMM:
            case A64_OP_EOR_IMM:
            case A64_OP_ANDS_IMM:
                if (op->width != 32 && op->width != 64)
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_logical_immediate(w, op);
                if (w->failed) return A64_JIT_ERR_CAPACITY;
                break;
            case A64_OP_AND:
            case A64_OP_ORR:
            case A64_OP_EOR:
                if ((op->width != 32 && op->width != 64) ||
                    op->shift_type > 1 || op->shift_amount >= op->width)
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_logical(w, op);
                break;
            case A64_OP_LDP:
            case A64_OP_STP:
                if ((op->width != 4 && op->width != 8) ||
                    op->shift_type > 2 ||
                    (op->shift_type != 0 && op->rn != 31 &&
                     (op->rn == op->rd || op->rn == op->rm)))
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_pair_memory_access(w, op);
                break;
            case A64_OP_LDR_LITERAL:
                if ((op->width != 4 && op->width != 8) ||
                    (op->shift_type != 0 && !(op->width == 4 && op->shift_type == 1)))
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_memory_access(w, op);
                break;
            case A64_OP_LDR:
            case A64_OP_LDR_SIGNED:
            case A64_OP_STR:
                if (op->width != 1 && op->width != 2 &&
                    op->width != 4 && op->width != 8)
                    return A64_JIT_ERR_UNSUPPORTED;
                if (op->opcode == A64_OP_LDR_SIGNED &&
                    ((op->width != 1 && op->width != 2 && op->width != 4) ||
                     (op->result_width != 32 && op->result_width != 64) ||
                     (op->width == 4 && op->result_width == 32)))
                    return A64_JIT_ERR_UNSUPPORTED;
                if (op->shift_type == 3) {
                    if ((op->condition != 2 && op->condition != 3 &&
                         op->condition != 6 && op->condition != 7) ||
                        op->shift_amount > 3 ||
                        (op->opcode == A64_OP_LDR_SIGNED &&
                         op->shift_amount > (op->width == 4 ? 2 : (op->width == 2 ? 1 : 0))))
                        return A64_JIT_ERR_UNSUPPORTED;
                } else if (op->shift_type > 2 ||
                           (op->shift_type != 0 && op->rn != 31 && op->rn == op->rd)) {
                    return A64_JIT_ERR_UNSUPPORTED;
                }
                emit_memory_access(w, op);
                break;
            case A64_OP_CBZ:
            case A64_OP_CBNZ:
            case A64_OP_B_COND:
                if (op->opcode == A64_OP_B_COND && op->condition > 14)
                    return A64_JIT_ERR_UNSUPPORTED;
                if ((op->opcode == A64_OP_CBZ || op->opcode == A64_OP_CBNZ) &&
                    ((op->width != 32 && op->width != 64) ||
                     op->shift_type > 1 ||
                     (op->shift_type == 1 && op->shift_amount >= op->width)))
                    return A64_JIT_ERR_UNSUPPORTED;
                emit_branch(w, op);
                if (w->failed) return A64_JIT_ERR_CAPACITY;
                if (i + 1 != block->count)
                    return A64_JIT_ERR_UNSUPPORTED;
                break;
            case A64_OP_B:
            case A64_OP_BL:
            case A64_OP_BR:
            case A64_OP_BLR:
            case A64_OP_RET:
                emit_branch(w, op);
                if (w->failed) return A64_JIT_ERR_CAPACITY;
                /* Translate blocks stop at control-flow terminators. */
                if (i + 1 != block->count)
                    return A64_JIT_ERR_UNSUPPORTED;
                break;
            default:
                return A64_JIT_ERR_UNSUPPORTED;
        }
    }
    if (w->failed) return A64_JIT_ERR_CAPACITY;

    emit_zero_eax(w);
    emit_u8(w, 0xc3); /* ret 0 */

    if (w->fail_jump_count != 0) {
        size_t error_label = w->length;
        if (!patch_fail_jumps(w, error_label)) return A64_JIT_ERR_CAPACITY;
        emit_mov_eax_imm32(w, (uint32_t)A64_ERR_MEMORY);
        emit_u8(w, 0xc3);
    }
    return w->failed ? A64_JIT_ERR_CAPACITY : A64_JIT_OK;
}

A64JitStatus a64_jit_compile(const A64Block *block,
                             const A64JitAllocator *allocator,
                             A64JitCode *out) {
    CodeWriter writer;
    A64JitStatus status;
    int rc;

    if (!block || !allocator || !out || !allocator->allocate ||
        !allocator->seal || !allocator->release ||
        block->count > A64_MAX_BLOCK_OPS)
        return A64_JIT_ERR_ARGUMENT;

    memset(out, 0, sizeof(*out));
    out->allocator = *allocator;
    out->fallback_block = *block;
    memset(&out->buffer, 0, sizeof(out->buffer));

    rc = out->allocator.allocate(out->allocator.context,
                                 A64_JIT_DEFAULT_CAPACITY, &out->buffer);
    if (rc != 0 || !out->buffer.writable ||
        out->buffer.capacity < A64_JIT_DEFAULT_CAPACITY) {
        if (out->buffer.writable || out->buffer.executable)
            out->allocator.release(out->allocator.context, &out->buffer);
        memset(out, 0, sizeof(*out));
        return A64_JIT_ERR_ALLOC;
    }

    memset(&writer, 0, sizeof(writer));
    writer.bytes = out->buffer.writable;
    writer.capacity = out->buffer.capacity;
    status = emit_block(block, &writer);
    if (status != A64_JIT_OK) {
        a64_jit_destroy(out);
        return status;
    }

    rc = out->allocator.seal(out->allocator.context, &out->buffer, writer.length);
    if (rc != 0) {
        a64_jit_destroy(out);
        return A64_JIT_ERR_PROTECTION;
    }
    out->code_size = writer.length;
    return A64_JIT_OK;
}

int a64_jit_execute(const A64JitCode *code, A64CpuState *state,
                    A64Memory *memory) {
    union {
        void *object;
        A64JitFunction function;
    } entry;
    if (!code || !state) return A64_ERR_ARGUMENT;
    /* Sparse guest address spaces are callback-backed and not contiguous host
     * buffers. Execute their IR through the checked interpreter until a JIT
     * callback stub is emitted for each memory instruction. */
    if (memory != NULL && memory->data == NULL && memory->validate != NULL &&
        memory->read != NULL && memory->write != NULL)
        return a64_execute_block(&code->fallback_block, state, memory);
    if (!code->buffer.executable) return A64_ERR_ARGUMENT;
    entry.object = code->buffer.executable;
    return entry.function(state, memory);
}

void a64_jit_destroy(A64JitCode *code) {
    if (!code) return;
    if (code->allocator.release &&
        (code->buffer.writable || code->buffer.executable)) {
        code->allocator.release(code->allocator.context, &code->buffer);
    }
    memset(code, 0, sizeof(*code));
}
