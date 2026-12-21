#ifndef A64_TRANSLATE_H
#define A64_TRANSLATE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define A64_MAX_BLOCK_OPS 64
#define A64_SUPPORTED_OP_COUNT 51
typedef enum {
 A64_OK=0, A64_ERR_ARGUMENT=-1, A64_ERR_SHORT_INSTRUCTION=-2,
 A64_ERR_UNSUPPORTED=-3, A64_ERR_BLOCK_FULL=-4, A64_ERR_MEMORY=-5,
 A64_ERR_INTERNAL=-6
} A64Status;
typedef enum {
 A64_OP_NOP=0, A64_OP_MOVZ, A64_OP_MOVK, A64_OP_ADD_IMM, A64_OP_SUB_IMM,
 A64_OP_ADD_REG, A64_OP_SUB_REG,
 A64_OP_AND, A64_OP_ORR, A64_OP_EOR, A64_OP_LDR, A64_OP_STR,
 A64_OP_CBZ, A64_OP_CBNZ, A64_OP_B, A64_OP_BL, A64_OP_RET,
 A64_OP_ADDS_IMM, A64_OP_SUBS_IMM, A64_OP_ADDS_REG, A64_OP_SUBS_REG, A64_OP_B_COND,
 A64_OP_ADR, A64_OP_ADRP, A64_OP_MOVN, A64_OP_LDP, A64_OP_STP,
 A64_OP_LDR_LITERAL, A64_OP_BR, A64_OP_BLR, A64_OP_LDR_SIGNED,
 A64_OP_AND_IMM, A64_OP_ORR_IMM, A64_OP_EOR_IMM, A64_OP_ANDS_IMM,
 A64_OP_SBFM, A64_OP_BFM, A64_OP_UBFM, A64_OP_MADD, A64_OP_MSUB,
 A64_OP_LSLV, A64_OP_LSRV, A64_OP_ASRV, A64_OP_RORV, A64_OP_CSEL,
 A64_OP_ADC, A64_OP_SBC, A64_OP_ADCS, A64_OP_SBCS,
 A64_OP_MRS_TPIDR_EL0, A64_OP_MSR_TPIDR_EL0
} A64IROpcode;
typedef struct {
 uint64_t x[31]; uint64_t sp; uint64_t pc; uint32_t nzcv;
 /* Guest AArch64 TPIDR_EL0; thread-local storage is not allocated yet. */
 uint64_t tpidr_el0;
} A64CpuState;
typedef int (*A64MemoryValidateFn)(void *context, uint64_t address,
                                   size_t size, int is_write);
typedef int (*A64MemoryReadFn)(void *context, uint64_t address,
                               uint8_t width, uint64_t *out_value);
typedef int (*A64MemoryWriteFn)(void *context, uint64_t address,
                                uint8_t width, uint64_t value);
typedef struct {
 uint8_t *data;
 uint64_t guest_base;
 size_t size;
 A64MemoryValidateFn validate;
 A64MemoryReadFn read;
 A64MemoryWriteFn write;
 void *context;
} A64Memory;
typedef struct {
 /* LDP/STP: rm=Rt2, shift_type=offset=0, pre=1, post=2.
  * LDR literal: shift_type=1 marks sign-extending LDRSW.
  * LDR/STR register-offset: shift_type=3, rm=index, condition=option,
  * and shift_amount is the optional scale (0 to log2(access width)).
  * MADD/MSUB: condition=Ra (third source register).
  * CSEL family: shift_type selects CSEL/CSINC/CSINV/CSNEG; condition=NZCV condition.
  */
 uint8_t opcode, rd, rn, rm, width, shift_type, shift_amount, condition;
 uint8_t result_width; /* destination width for sign-extending loads: 32 or 64 */
 uint64_t immediate, immediate2, pc; /* bitfield: wmask and tmask */
 uint32_t raw_instruction;
} A64IROp;
typedef struct {
 A64IROp ops[A64_MAX_BLOCK_OPS];
 uint32_t count, terminal;
 uint64_t start_pc, next_pc, error_pc;
 uint32_t error_instruction;
} A64Block;
A64Status a64_translate_block(const uint8_t *code, size_t code_size,
                              uint64_t guest_pc, A64Block *out);
int a64_execute_block(const A64Block *block, A64CpuState *state,
                      A64Memory *memory);
unsigned a64_engine_supported_instruction_count(void);
const char *a64_ir_opcode_name(A64IROpcode opcode);
#ifdef __cplusplus
}
#endif
#endif
