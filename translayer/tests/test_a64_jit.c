#include "a64_jit.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(condition, message) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", message, __LINE__); \
        ++failures; \
    } \
} while (0)

static A64IROp make_op(A64IROpcode opcode, uint8_t rd, uint8_t rn,
                       uint8_t rm, uint8_t width, uint64_t immediate,
                       uint8_t shift_type, uint8_t shift_amount,
                       uint64_t pc) {
    A64IROp op;
    memset(&op, 0, sizeof(op));
    op.opcode = (uint8_t)opcode;
    op.rd = rd;
    op.rn = rn;
    op.rm = rm;
    op.width = width;
    op.immediate = immediate;
    op.shift_type = shift_type;
    op.shift_amount = shift_amount;
    op.pc = pc;
    return op;
}

static int compile_and_run(const A64Block *block, A64CpuState *state,
                           A64Memory *memory, int *execution_result) {
    A64JitAllocator allocator;
    A64JitCode code;
    A64JitStatus status;
    int result;

    memset(&code, 0, sizeof(code));
    a64_jit_native_allocator(&allocator);
    status = a64_jit_compile(block, &allocator, &code);
    CHECK(status == A64_JIT_OK, "JIT compilation succeeds");
    if (status != A64_JIT_OK) return 0;
    CHECK(code.code_size > 0, "JIT emitted native machine code");
    result = a64_jit_execute(&code, state, memory);
    if (execution_result) *execution_result = result;
    a64_jit_destroy(&code);
    CHECK(code.buffer.executable == NULL, "JIT destroy releases executable memory");
    return 1;
}

static void test_arithmetic_and_move_wide(void) {
    A64Block block;
    A64CpuState jit_state;
    A64CpuState ir_state;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&jit_state, 0, sizeof(jit_state));
    block.count = 4;
    block.ops[0] = make_op(A64_OP_MOVZ, 0, 0, 0, 64, 34, 0, 0, 0x1000);
    block.ops[1] = make_op(A64_OP_ADD_IMM, 1, 0, 0, 64, 8, 0, 0, 0x1004);
    block.ops[2] = make_op(A64_OP_MOVZ, 2, 0, 0, 32, 0x1234, 0, 0, 0x1008);
    block.ops[3] = make_op(A64_OP_MOVK, 2, 0, 0, 32, 0xabcd, 0, 16, 0x100c);

    ir_state = jit_state;
    CHECK(a64_execute_block(&block, &ir_state, NULL) == A64_OK,
          "reference IR arithmetic executes");
    CHECK(compile_and_run(&block, &jit_state, NULL, &result),
          "arithmetic block JIT compiles");
    CHECK(result == A64_OK, "arithmetic JIT returns normal block status");
    CHECK(jit_state.x[0] == 34, "MOVZ writes X register");
    CHECK(jit_state.x[1] == 42, "native ADD computes expected result");
    CHECK(jit_state.x[2] == UINT64_C(0xabcd1234), "MOVK updates W register lane");
    CHECK(jit_state.x[1] == ir_state.x[1] &&
          jit_state.x[2] == ir_state.x[2], "JIT agrees with IR interpreter");
}

static void test_madd_msub_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = 7; state.x[2] = 9; state.x[3] = 5;
    state.x[5] = 5; state.x[6] = 6; state.x[7] = 50;
    state.x[9] = UINT32_C(0xfffffffe); state.x[10] = 3;
    block.count = 3;
    block.ops[0] = make_op(A64_OP_MADD, 0, 1, 2, 64, 0, 0, 0, 0x2100);
    block.ops[0].condition = 3;
    block.ops[1] = make_op(A64_OP_MSUB, 4, 5, 6, 64, 0, 0, 0, 0x2104);
    block.ops[1].condition = 7;
    block.ops[2] = make_op(A64_OP_MADD, 8, 9, 10, 32, 0, 0, 0, 0x2108);
    block.ops[2].condition = 31; /* MUL alias: accumulator is WZR. */

    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == A64_OK,
          "MADD/MSUB reference interpreter executes");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "MADD/MSUB JIT compiles");
    CHECK(result == A64_OK, "MADD/MSUB JIT returns normally");
    CHECK(state.x[0] == 68 && state.x[4] == 20,
          "MADD/MSUB JIT calculates 64-bit results");
    CHECK(state.x[8] == UINT64_C(0xfffffffa),
          "MUL W alias wraps to 32 bits and zero-extends");
    CHECK(state.x[0] == reference.x[0] && state.x[4] == reference.x[4] &&
          state.x[8] == reference.x[8],
          "MADD/MSUB JIT matches the reference interpreter");
}

static void test_variable_shifts_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(0x0123456789abcdef); state.x[2] = 4;
    state.x[4] = UINT64_C(0x8000000000000000); state.x[5] = 1;
    state.x[7] = UINT32_C(0x80000000); state.x[8] = 4;
    state.x[10] = UINT32_C(0x80000001); state.x[11] = 33;
    block.count = 4;
    block.ops[0] = make_op(A64_OP_LSLV, 0, 1, 2, 64, 0, 0, 0, 0x2200);
    block.ops[1] = make_op(A64_OP_LSRV, 3, 4, 5, 64, 0, 0, 0, 0x2204);
    block.ops[2] = make_op(A64_OP_ASRV, 6, 7, 8, 32, 0, 0, 0, 0x2208);
    block.ops[3] = make_op(A64_OP_RORV, 9, 10, 11, 32, 0, 0, 0, 0x220c);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == A64_OK,
          "variable shift reference interpreter executes");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "variable shift JIT compiles");
    CHECK(result == A64_OK, "variable shift JIT returns normally");
    CHECK(state.x[0] == UINT64_C(0x123456789abcdef0) &&
          state.x[3] == UINT64_C(0x4000000000000000),
          "LSLV/LSRV JIT compute 64-bit results");
    CHECK(state.x[6] == UINT64_C(0xf8000000) &&
          state.x[9] == UINT64_C(0xc0000000),
          "ASRV/RORV JIT compute 32-bit results");
    CHECK(state.x[0] == reference.x[0] && state.x[3] == reference.x[3] &&
          state.x[6] == reference.x[6] && state.x[9] == reference.x[9],
          "variable shift JIT matches the reference interpreter");
}

static void test_csel_family_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1]=11; state.x[2]=22;
    state.x[4]=31; state.x[5]=40;
    state.x[7]=UINT64_C(0x123456789abcdef0);
    state.x[8]=UINT64_C(0x0f0f0f0f0f0f0f0f);
    state.x[10]=8; state.x[11]=5;
    state.nzcv=UINT32_C(0x80000000); /* N=1, Z=0, C=0, V=0 */
    block.count=4;
    block.ops[0]=make_op(A64_OP_CSEL,0,1,2,64,0,0,0,0x2300);
    block.ops[0].condition=0; /* EQ is false. */
    block.ops[1]=make_op(A64_OP_CSEL,3,4,5,32,0,1,0,0x2304);
    block.ops[1].condition=1; /* NE is true. */
    block.ops[2]=make_op(A64_OP_CSEL,6,7,8,64,0,2,0,0x2308);
    block.ops[2].condition=4; /* MI is true. */
    block.ops[3]=make_op(A64_OP_CSEL,9,10,11,32,0,3,0,0x230c);
    block.ops[3].condition=10; /* GE is false. */

    reference=state;
    CHECK(a64_execute_block(&block,&reference,NULL)==A64_OK,
          "CSEL family reference interpreter executes");
    CHECK(compile_and_run(&block,&state,NULL,&result),
          "CSEL family JIT compiles");
    CHECK(result==A64_OK,"CSEL family JIT returns normally");
    CHECK(state.x[0]==22 && state.x[3]==31 &&
          state.x[6]==UINT64_C(0x123456789abcdef0) &&
          state.x[9]==UINT64_C(0xfffffffb),
          "CSEL/CSINC/CSINV/CSNEG JIT values are correct");
    CHECK(state.x[0]==reference.x[0] && state.x[3]==reference.x[3] &&
          state.x[6]==reference.x[6] && state.x[9]==reference.x[9],
          "CSEL family JIT agrees with interpreter");

    memset(&block,0,sizeof(block));
    memset(&state,0,sizeof(state));
    state.x[1]=11;state.x[2]=22;state.nzcv=UINT32_C(0x40000000);
    block.count=1;
    block.ops[0]=make_op(A64_OP_CSEL,0,1,2,64,0,0,0,0x2310);
    block.ops[0].condition=0;
    reference=state;
    CHECK(a64_execute_block(&block,&reference,NULL)==A64_OK,
          "CSEL true-path interpreter executes");
    CHECK(compile_and_run(&block,&state,NULL,&result),
          "CSEL true-path JIT compiles");
    CHECK(state.x[0]==11 && state.x[0]==reference.x[0],
          "CSEL JIT takes Xn when condition is true");
}

static void test_adc_sbc_family_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result=-99;

    memset(&block,0,sizeof(block));
    memset(&state,0,sizeof(state));
    state.nzcv=UINT32_C(0x20000000); /* C=1 */
    state.x[1]=5;state.x[2]=7;
    state.x[4]=UINT32_C(0xffffffff);state.x[5]=0;
    state.x[7]=10;state.x[8]=3;
    state.x[10]=0;state.x[11]=1;
    block.count=4;
    block.ops[0]=make_op(A64_OP_ADC,0,1,2,64,0,0,0,0x2400);
    block.ops[1]=make_op(A64_OP_ADCS,3,4,5,32,0,0,0,0x2404);
    block.ops[2]=make_op(A64_OP_SBC,6,7,8,64,0,0,0,0x2408);
    block.ops[3]=make_op(A64_OP_SBCS,9,10,11,32,0,0,0,0x240c);
    reference=state;
    CHECK(a64_execute_block(&block,&reference,NULL)==A64_OK,
          "ADC/SBC reference interpreter executes");
    CHECK(compile_and_run(&block,&state,NULL,&result),
          "ADC/SBC JIT compiles");
    CHECK(result==A64_OK,"ADC/SBC JIT returns normally");
    CHECK(state.x[0]==13 && state.x[3]==0 && state.x[6]==7 &&
          state.x[9]==UINT64_C(0xffffffff),
          "ADC/ADCS/SBC/SBCS JIT arithmetic results are correct");
    CHECK(state.nzcv==reference.nzcv,
          "ADCS/SBCS JIT NZCV flags match the interpreter");
    CHECK(state.x[0]==reference.x[0] && state.x[3]==reference.x[3] &&
          state.x[6]==reference.x[6] && state.x[9]==reference.x[9],
          "ADC/SBC JIT agrees with interpreter");

    memset(&block,0,sizeof(block));
    memset(&state,0,sizeof(state));
    state.x[1]=9;state.x[2]=3;state.nzcv=0;
    block.count=1;
    block.ops[0]=make_op(A64_OP_SBC,0,1,2,64,0,0,0,0x2410);
    reference=state;
    CHECK(a64_execute_block(&block,&reference,NULL)==A64_OK,
          "SBC borrow reference executes");
    CHECK(compile_and_run(&block,&state,NULL,&result),
          "SBC borrow JIT compiles");
    CHECK(state.x[0]==5 && state.x[0]==reference.x[0],
          "SBC JIT treats C=0 as one unit of borrow");
}

static void test_add_sub_register_operations(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = 15;
    state.x[2] = 7;
    state.x[5] = 9;
    state.x[6] = 3;
    block.count = 3;
    block.ops[0] = make_op(A64_OP_ADD_REG, 0, 1, 2, 64, 0, 0, 0, 0x1800);
    block.ops[1] = make_op(A64_OP_SUB_REG, 3, 1, 2, 64, 0, 0, 0, 0x1804);
    block.ops[2] = make_op(A64_OP_ADD_REG, 4, 5, 6, 32, 0, 0, 1, 0x1808);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == A64_OK,
          "register arithmetic reference executes");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "register arithmetic JIT compiles");
    CHECK(result == A64_OK, "register arithmetic JIT returns normally");
    CHECK(state.x[0] == 22, "native ADD X result");
    CHECK(state.x[3] == 8, "native SUB X result");
    CHECK(state.x[4] == 15, "native shifted ADD W result");
    CHECK(state.x[0] == reference.x[0] && state.x[3] == reference.x[3] &&
          state.x[4] == reference.x[4], "register arithmetic JIT matches IR");
}

static void test_logical_register_operations(void) {
    A64Block block;
    A64CpuState state;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(0xf0f0);
    state.x[2] = UINT64_C(0x0ff0);
    block.count = 3;
    block.ops[0] = make_op(A64_OP_AND, 3, 1, 2, 64, 0, 0, 0, 0x2000);
    block.ops[1] = make_op(A64_OP_ORR, 4, 1, 2, 64, 0, 0, 0, 0x2004);
    block.ops[2] = make_op(A64_OP_EOR, 5, 1, 2, 64, 0, 0, 0, 0x2008);

    CHECK(compile_and_run(&block, &state, NULL, &result),
          "logical block JIT compiles");
    CHECK(result == A64_OK, "logical block returns normally");
    CHECK(state.x[3] == UINT64_C(0x00f0), "native AND result");
    CHECK(state.x[4] == UINT64_C(0xfff0), "native ORR result");
    CHECK(state.x[5] == UINT64_C(0xff00), "native EOR result");
}

static void test_shifted_logical_and_zero_register(void) {
    A64Block block;
    A64CpuState state;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = 3;
    state.x[2] = 5;
    block.count = 2;
    block.ops[0] = make_op(A64_OP_ORR, 3, 1, 2, 64, 0, 0, 2, 0x3000);
    block.ops[1] = make_op(A64_OP_ADD_IMM, 31, 3, 0, 64, 7, 0, 0, 0x3004);

    CHECK(compile_and_run(&block, &state, NULL, &result),
          "shifted logical block JIT compiles");
    CHECK(result == A64_OK, "shifted logical block returns normally");
    CHECK(state.x[3] == 23, "LSL operand is applied before ORR");
    CHECK(state.sp == 30, "ADD to register 31 writes SP in immediate form");
}

static void test_memory_load_store_and_bounds(void) {
    A64Block block;
    A64CpuState state;
    uint8_t bytes[64];
    A64Memory memory;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    memset(bytes, 0, sizeof(bytes));
    memory.data = bytes;
    memory.guest_base = UINT64_C(0x4000);
    memory.size = sizeof(bytes);
    state.x[1] = UINT64_C(0x4008);
    state.x[2] = UINT64_C(0x12345678);
    state.x[3] = UINT64_C(0xfeedfacecafebeef);
    block.count = 4;
    block.ops[0] = make_op(A64_OP_STR, 2, 1, 0, 4, 4, 0, 0, 0x4000);
    block.ops[1] = make_op(A64_OP_LDR, 4, 1, 0, 4, 4, 0, 0, 0x4004);
    block.ops[2] = make_op(A64_OP_STR, 3, 1, 0, 8, 16, 0, 0, 0x4008);
    block.ops[3] = make_op(A64_OP_LDR, 5, 1, 0, 8, 16, 0, 0, 0x400c);

    CHECK(compile_and_run(&block, &state, &memory, &result),
          "load/store JIT compiles");
    CHECK(result == A64_OK, "load/store JIT returns normally");
    CHECK(state.x[4] == UINT64_C(0x12345678), "LDR W reads STR W value");
    CHECK(state.x[5] == UINT64_C(0xfeedfacecafebeef), "LDR X reads STR X value");

    memset(&block, 0, sizeof(block));
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDR, 0, 1, 0, 8, 0, 0, 0, 0x5000);
    state.x[1] = UINT64_C(0x403c);
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "out-of-range load block compiles");
    CHECK(result == A64_ERR_MEMORY, "out-of-range JIT load returns memory error");
}

static void put_test_le(uint8_t *p, uint64_t value, uint8_t width) {
    uint8_t i;
    for (i = 0; i < width; ++i) p[i] = (uint8_t)(value >> (i * 8u));
}
static uint64_t get_test_le(const uint8_t *p, uint8_t width) {
    uint64_t value = 0;
    uint8_t i;
    for (i = 0; i < width; ++i) value |= (uint64_t)p[i] << (i * 8u);
    return value;
}

static void test_ldp_stp_pair_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    uint8_t bytes[64];
    A64Memory memory;
    int result = -99;

    memset(bytes, 0, sizeof(bytes));
    memory.data = bytes;
    memory.guest_base = UINT64_C(0x4000);
    memory.size = sizeof(bytes);

    /* LDP X0,X1,[X2,#16] */
    put_test_le(bytes + 16, UINT64_C(0x1122334455667788), 8);
    put_test_le(bytes + 24, UINT64_C(0x8877665544332211), 8);
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[2] = UINT64_C(0x4000);
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDP, 0, 2, 1, 8, 16, 0, 0, 0x5000);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, &memory) == A64_OK,
          "LDP offset interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "LDP offset JIT compiles");
    CHECK(result == A64_OK && state.x[0] == reference.x[0] &&
          state.x[1] == reference.x[1], "LDP offset JIT matches interpreter");

    /* STP X3,X4,[X5,#-16]! */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[3] = UINT64_C(0xaabbccddeeff0011);
    state.x[4] = UINT64_C(0x1020304050607080);
    state.x[5] = UINT64_C(0x4020);
    block.count = 1;
    block.ops[0] = make_op(A64_OP_STP, 3, 5, 4, 8, (uint64_t)(int64_t)-16,
                           1, 0, 0x5100);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, &memory) == A64_OK,
          "STP pre-index interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "STP pre-index JIT compiles");
    CHECK(result == A64_OK && state.x[5] == UINT64_C(0x4010) &&
          state.x[5] == reference.x[5], "STP pre-index writes back and matches interpreter");
    CHECK(get_test_le(bytes + 16, 8) == UINT64_C(0xaabbccddeeff0011) &&
          get_test_le(bytes + 24, 8) == UINT64_C(0x1020304050607080),
          "STP pre-index stores both values");

    /* LDP W6,W7,[X8],#8 */
    memset(bytes, 0, sizeof(bytes));
    put_test_le(bytes, UINT32_C(0x12345678), 4);
    put_test_le(bytes + 4, UINT32_C(0xabcdef01), 4);
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[8] = UINT64_C(0x4000);
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDP, 6, 8, 7, 4, 8, 2, 0, 0x5200);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, &memory) == A64_OK,
          "LDP post-index interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "LDP post-index JIT compiles");
    CHECK(result == A64_OK && state.x[6] == UINT64_C(0x12345678) &&
          state.x[7] == UINT64_C(0xabcdef01) && state.x[8] == UINT64_C(0x4008),
          "LDP post-index W loads and writes back base");
    CHECK(state.x[6] == reference.x[6] && state.x[7] == reference.x[7] &&
          state.x[8] == reference.x[8], "LDP post-index JIT matches interpreter");

    /* Pair range is checked in full; failure must not write back the base. */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[2] = UINT64_C(0x4038);
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDP, 0, 2, 1, 8, 0, 1, 0, 0x5300);
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "out-of-range LDP pair JIT compiles");
    CHECK(result == A64_ERR_MEMORY && state.x[2] == UINT64_C(0x4038),
          "out-of-range LDP pair fails before writeback");
}

static void test_single_load_store_indexed_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    uint8_t bytes[64];
    A64Memory memory;
    int result = -99;

    memset(bytes, 0, sizeof(bytes));
    memory.data = bytes;
    memory.guest_base = UINT64_C(0x4000);
    memory.size = sizeof(bytes);

    /* LDR X0,[X1,#-8]! */
    put_test_le(bytes + 24, UINT64_C(0x123456789abcdef0), 8);
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(0x4020);
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDR, 0, 1, 0, 8,
                           (uint64_t)(int64_t)-8, 1, 0, 0x5400);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, &memory) == A64_OK,
          "LDR pre-index interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "LDR pre-index JIT compiles");
    CHECK(result == A64_OK && state.x[0] == reference.x[0] &&
          state.x[1] == reference.x[1], "LDR pre-index JIT matches interpreter");

    /* STR X2,[X3],#-8 */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[2] = UINT64_C(0xfeedfacecafebeef);
    state.x[3] = UINT64_C(0x4028);
    block.count = 1;
    block.ops[0] = make_op(A64_OP_STR, 2, 3, 0, 8,
                           (uint64_t)(int64_t)-8, 2, 0, 0x5410);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, &memory) == A64_OK,
          "STR post-index interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "STR post-index JIT compiles");
    CHECK(result == A64_OK && state.x[3] == UINT64_C(0x4020) &&
          state.x[3] == reference.x[3], "STR post-index JIT updates base");
    CHECK(get_test_le(bytes + 40, 8) == UINT64_C(0xfeedfacecafebeef),
          "STR post-index JIT stores payload");

    /* LDUR W4,[X5,#-4] */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    put_test_le(bytes + 28, UINT32_C(0xa1b2c3d4), 4);
    state.x[5] = UINT64_C(0x4020);
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDR, 4, 5, 0, 4,
                           (uint64_t)(int64_t)-4, 0, 0, 0x5420);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, &memory) == A64_OK,
          "LDUR W interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "LDUR W JIT compiles");
    CHECK(result == A64_OK && state.x[4] == UINT64_C(0xa1b2c3d4) &&
          state.x[4] == reference.x[4], "LDUR W JIT matches interpreter");
}
static void test_literal_load_and_indirect_branch_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    uint8_t bytes[64];
    A64Memory memory;
    int result = -99;

    memset(bytes, 0, sizeof(bytes));
    memory.data = bytes;
    memory.guest_base = UINT64_C(0x6000);
    memory.size = sizeof(bytes);
    put_test_le(bytes + 8, UINT64_C(0x1122334455667788), 8);
    put_test_le(bytes + 36, UINT32_C(0x80000001), 4);

    /* LDR X0, literal at PC+8. */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDR_LITERAL, 0, 0, 0, 8,
                           UINT64_C(0x6008), 0, 0, 0x6000);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, &memory) == A64_OK,
          "LDR literal interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "LDR literal JIT compiles");
    CHECK(result == A64_OK && state.x[0] == UINT64_C(0x1122334455667788) &&
          state.x[0] == reference.x[0], "LDR literal JIT matches interpreter");

    /* LDRSW X2, literal at PC+4. */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDR_LITERAL, 2, 0, 0, 4,
                           UINT64_C(0x6024), 1, 0, 0x6020);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, &memory) == A64_OK,
          "LDRSW literal interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "LDRSW literal JIT compiles");
    CHECK(result == A64_OK && state.x[2] == UINT64_C(0xffffffff80000001) &&
          state.x[2] == reference.x[2], "LDRSW literal JIT sign-extends and matches interpreter");

    /* BR X3. */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[3] = UINT64_C(0x123456789abcdef0);
    block.count = 1;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_BR, 0, 3, 0, 64, 0, 0, 0, 0x7000);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == 1,
          "BR reference interpreter exits");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "BR JIT compiles");
    CHECK(result == 1 && state.pc == reference.pc,
          "BR JIT matches indirect interpreter target");

    /* BLR X4. */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[4] = UINT64_C(0xabcdef0123456789);
    block.count = 1;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_BLR, 0, 4, 0, 64, 0, 0, 0, 0x7100);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == 1,
          "BLR reference interpreter exits");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "BLR JIT compiles");
    CHECK(result == 1 && state.pc == reference.pc &&
          state.x[30] == UINT64_C(0x7104) && state.x[30] == reference.x[30],
          "BLR JIT branches and preserves link register parity");

    /* An unmapped literal must fail in both engines rather than dereference a host pointer. */
    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDR_LITERAL, 0, 0, 0, 8,
                           UINT64_C(0x7000), 0, 0, 0x7200);
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "unmapped literal JIT compiles");
    CHECK(result == A64_ERR_MEMORY,
          "unmapped literal JIT returns guest memory error safely");
}

static void test_register_offset_load_store_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    uint8_t bytes[128];
    uint8_t reference_bytes[128];
    A64Memory memory;
    A64Memory reference_memory;
    int result = -99;

    memset(bytes, 0, sizeof(bytes));
    memory.data = bytes;
    memory.guest_base = UINT64_C(0x4000);
    memory.size = sizeof(bytes);
    put_test_le(bytes + 8, UINT64_C(0x1111222233334444), 8);
    put_test_le(bytes + 32, UINT64_C(0x2222333344445555), 8);
    put_test_le(bytes + 60, UINT32_C(0xaabbccdd), 4);
    put_test_le(bytes + 48, UINT64_C(0x3333444455556666), 8);
    put_test_le(bytes + 104, UINT64_C(0x5555666677778888), 8);
    memcpy(reference_bytes, bytes, sizeof(bytes));
    reference_memory.data = reference_bytes;
    reference_memory.guest_base = memory.guest_base;
    reference_memory.size = memory.size;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(0x4000); state.x[2] = 8;
    state.x[4] = UINT64_C(0x4010); state.x[5] = 2;
    state.x[7] = UINT64_C(0x4030); state.x[8] = 3;
    state.x[10] = UINT64_C(0x4040); state.x[11] = UINT64_C(0xfffffffe);
    state.x[12] = UINT64_C(0x4444555566667777);
    state.x[13] = UINT64_C(0x4050); state.x[14] = 8;
    state.x[16] = UINT64_C(0x4070); state.x[17] = UINT64_MAX;

    block.count = 6;
    block.ops[0] = make_op(A64_OP_LDR, 0, 1, 2, 8, 0, 3, 0, 0x8000);
    block.ops[0].condition = 3; /* UXTX */
    block.ops[1] = make_op(A64_OP_LDR, 3, 4, 5, 8, 0, 3, 3, 0x8004);
    block.ops[1].condition = 3; /* UXTX / LSL #3 */
    block.ops[2] = make_op(A64_OP_LDR, 6, 7, 8, 4, 0, 3, 2, 0x8008);
    block.ops[2].condition = 2; /* UXTW #2 */
    block.ops[3] = make_op(A64_OP_LDR, 9, 10, 11, 8, 0, 3, 3, 0x800c);
    block.ops[3].condition = 6; /* SXTW #3 */
    block.ops[4] = make_op(A64_OP_STR, 12, 13, 14, 8, 0, 3, 0, 0x8010);
    block.ops[4].condition = 3; /* UXTX */
    block.ops[5] = make_op(A64_OP_LDR, 15, 16, 17, 8, 0, 3, 3, 0x8014);
    block.ops[5].condition = 7; /* SXTX #3 */

    reference = state;
    CHECK(a64_execute_block(&block, &reference, &reference_memory) == A64_OK,
          "register-offset interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "register-offset JIT compiles");
    CHECK(result == A64_OK, "register-offset JIT returns normally");
    CHECK(state.x[0] == UINT64_C(0x1111222233334444) &&
          state.x[3] == UINT64_C(0x2222333344445555) &&
          state.x[6] == UINT64_C(0xaabbccdd) &&
          state.x[9] == UINT64_C(0x3333444455556666) &&
          state.x[15] == UINT64_C(0x5555666677778888),
          "register-offset JIT loads all expected values");
    CHECK(state.x[0] == reference.x[0] && state.x[3] == reference.x[3] &&
          state.x[6] == reference.x[6] && state.x[9] == reference.x[9] &&
          state.x[15] == reference.x[15],
          "register-offset loads match interpreter");
    CHECK(memcmp(bytes, reference_bytes, sizeof(bytes)) == 0,
          "register-offset store matches interpreter memory");

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(0x4078); state.x[2] = 8;
    block.count = 1;
    block.ops[0] = make_op(A64_OP_LDR, 0, 1, 2, 8, 0, 3, 0, 0x8100);
    block.ops[0].condition = 3;
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "out-of-range register-offset JIT compiles");
    CHECK(result == A64_ERR_MEMORY,
          "out-of-range register-offset JIT fails through guest bounds check");
}
static void test_signed_narrow_loads_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    uint8_t bytes[256];
    uint8_t reference_bytes[256];
    A64Memory memory;
    A64Memory reference_memory;
    int result = -99;

    memset(bytes, 0, sizeof(bytes));
    memory.data = bytes;
    memory.guest_base = UINT64_C(0x5000);
    memory.size = sizeof(bytes);
    bytes[8] = 0x80;
    bytes[20] = 0xfe;
    put_test_le(bytes + 38, UINT16_C(0x8001), 2);
    put_test_le(bytes + 50, UINT16_C(0x8002), 2);
    put_test_le(bytes + 76, UINT32_C(0x80000001), 4);
    bytes[96] = 0x7f;
    put_test_le(bytes + 114, UINT16_C(0xfffe), 2);
    put_test_le(bytes + 128, UINT32_C(0x80000007), 4);
    bytes[152] = 0x80;
    put_test_le(bytes + 164, UINT16_C(0x8005), 2);
    put_test_le(bytes + 184, UINT32_C(0x80000009), 4);
    memcpy(reference_bytes, bytes, sizeof(bytes));
    reference_memory.data = reference_bytes;
    reference_memory.guest_base = memory.guest_base;
    reference_memory.size = memory.size;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(0x5000);
    state.x[3] = UINT64_C(0x5010);
    state.x[5] = UINT64_C(0x5020);
    state.x[7] = UINT64_C(0x5030);
    state.x[9] = UINT64_C(0x5040);
    state.x[11] = UINT64_C(0x5090); state.x[12] = 8;
    state.x[14] = UINT64_C(0x50a0); state.x[15] = 4;
    state.x[17] = UINT64_C(0x50b0); state.x[18] = 2;
    state.x[20] = UINT64_C(0x5061);
    state.x[22] = UINT64_C(0x5070);
    state.x[24] = UINT64_C(0x5080);

    block.count = 11;
    block.ops[0] = make_op(A64_OP_LDR_SIGNED, 0, 1, 0, 1, 8, 0, 0, 0x9000);
    block.ops[0].result_width = 64; /* LDRSB X */
    block.ops[1] = make_op(A64_OP_LDR_SIGNED, 2, 3, 0, 1, 4, 0, 0, 0x9004);
    block.ops[1].result_width = 32; /* LDRSB W */
    block.ops[2] = make_op(A64_OP_LDR_SIGNED, 4, 5, 0, 2, 6, 0, 0, 0x9008);
    block.ops[2].result_width = 64; /* LDRSH X */
    block.ops[3] = make_op(A64_OP_LDR_SIGNED, 6, 7, 0, 2, 2, 0, 0, 0x900c);
    block.ops[3].result_width = 32; /* LDRSH W */
    block.ops[4] = make_op(A64_OP_LDR_SIGNED, 8, 9, 0, 4, 12, 0, 0, 0x9010);
    block.ops[4].result_width = 64; /* LDRSW X */
    block.ops[5] = make_op(A64_OP_LDR_SIGNED, 10, 11, 12, 1, 0, 3, 0, 0x9014);
    block.ops[5].condition = 7; block.ops[5].result_width = 64; /* SXTX */
    block.ops[6] = make_op(A64_OP_LDR_SIGNED, 13, 14, 15, 2, 0, 3, 0, 0x9018);
    block.ops[6].condition = 3; block.ops[6].result_width = 32; /* UXTX */
    block.ops[7] = make_op(A64_OP_LDR_SIGNED, 16, 17, 18, 4, 0, 3, 2, 0x901c);
    block.ops[7].condition = 3; block.ops[7].result_width = 64; /* UXTX #2 */
    block.ops[8] = make_op(A64_OP_LDR_SIGNED, 19, 20, 0, 1,
                           (uint64_t)(int64_t)-1, 0, 0, 0x9020);
    block.ops[8].result_width = 64; /* LDURSB */
    block.ops[9] = make_op(A64_OP_LDR_SIGNED, 21, 22, 0, 2, 2, 1, 0, 0x9024);
    block.ops[9].result_width = 64; /* pre-index LDRSH */
    block.ops[10] = make_op(A64_OP_LDR_SIGNED, 23, 24, 0, 4, 4, 2, 0, 0x9028);
    block.ops[10].result_width = 64; /* post-index LDRSW */

    reference = state;
    CHECK(a64_execute_block(&block, &reference, &reference_memory) == A64_OK,
          "signed narrow-load interpreter executes");
    CHECK(compile_and_run(&block, &state, &memory, &result),
          "signed narrow-load JIT compiles");
    CHECK(result == A64_OK, "signed narrow-load JIT returns normally");
    CHECK(state.x[0] == UINT64_C(0xffffffffffffff80) &&
          state.x[2] == UINT64_C(0x00000000fffffffe) &&
          state.x[4] == UINT64_C(0xffffffffffff8001) &&
          state.x[6] == UINT64_C(0x00000000ffff8002) &&
          state.x[8] == UINT64_C(0xffffffff80000001) &&
          state.x[10] == UINT64_C(0xffffffffffffff80) &&
          state.x[13] == UINT64_C(0x00000000ffff8005) &&
          state.x[16] == UINT64_C(0xffffffff80000009) &&
          state.x[19] == UINT64_C(0x7f) &&
          state.x[21] == UINT64_C(0xfffffffffffffffe) &&
          state.x[23] == UINT64_C(0xffffffff80000007),
          "JIT sign-extends byte, halfword and word loads correctly");
    CHECK(state.x[22] == UINT64_C(0x5072) &&
          state.x[24] == UINT64_C(0x5084),
          "signed pre/post-index loads update base registers");
    CHECK(state.x[0] == reference.x[0] && state.x[2] == reference.x[2] &&
          state.x[4] == reference.x[4] && state.x[6] == reference.x[6] &&
          state.x[8] == reference.x[8] && state.x[10] == reference.x[10] &&
          state.x[13] == reference.x[13] && state.x[16] == reference.x[16] &&
          state.x[19] == reference.x[19] && state.x[21] == reference.x[21] &&
          state.x[22] == reference.x[22] && state.x[23] == reference.x[23] &&
          state.x[24] == reference.x[24],
          "signed narrow-load JIT state matches interpreter");
}
static void test_logical_immediates_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_MAX;
    state.x[3] = UINT64_C(0x1234);
    state.x[5] = UINT64_C(0xffff);
    state.x[7] = UINT64_MAX;
    state.x[9] = UINT64_C(0x100);
    state.x[11] = UINT64_MAX;
    state.x[13] = UINT64_C(0x1234);

    block.count = 7;
    block.ops[0] = make_op(A64_OP_AND_IMM, 0, 1, 0, 64,
                           UINT64_C(0xff00ff00ff00ff00), 0, 0, 0xb000);
    block.ops[1] = make_op(A64_OP_ORR_IMM, 2, 3, 0, 32,
                           UINT64_C(0x00ff00ff), 0, 0, 0xb004);
    block.ops[2] = make_op(A64_OP_EOR_IMM, 4, 5, 0, 64,
                           UINT64_C(0xaaaaaaaaaaaaaaaa), 0, 0, 0xb008);
    block.ops[3] = make_op(A64_OP_ANDS_IMM, 6, 7, 0, 64,
                           UINT64_C(0x8000000000000001), 0, 0, 0xb00c);
    block.ops[4] = make_op(A64_OP_ANDS_IMM, 8, 9, 0, 32,
                           UINT64_C(0x7f), 0, 0, 0xb010);
    block.ops[5] = make_op(A64_OP_AND_IMM, 10, 11, 0, 64,
                           UINT64_C(0x0000ffff0000ffff), 0, 0, 0xb014);
    block.ops[6] = make_op(A64_OP_ORR_IMM, 12, 13, 0, 64,
                           UINT64_C(0xffff0000ffff0000), 0, 0, 0xb018);

    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == A64_OK,
          "logical immediate interpreter executes");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "logical immediate JIT compiles");
    CHECK(result == A64_OK, "logical immediate JIT returns normally");
    CHECK(state.x[0] == UINT64_C(0xff00ff00ff00ff00) &&
          state.x[2] == UINT64_C(0x00ff12ff) &&
          state.x[4] == UINT64_C(0xaaaaaaaaaaaa5555) &&
          state.x[6] == UINT64_C(0x8000000000000001) &&
          state.x[8] == 0 &&
          state.x[10] == UINT64_C(0x0000ffff0000ffff) &&
          state.x[12] == UINT64_C(0xffff0000ffff1234),
          "logical immediate JIT computes 32-bit and 64-bit results");
    CHECK(state.nzcv == UINT32_C(0x40000000),
          "ANDS W sets Z and clears C/V");
    CHECK(state.x[0] == reference.x[0] && state.x[2] == reference.x[2] &&
          state.x[4] == reference.x[4] && state.x[6] == reference.x[6] &&
          state.x[8] == reference.x[8] && state.x[10] == reference.x[10] &&
          state.x[12] == reference.x[12] && state.nzcv == reference.nzcv,
          "logical immediate JIT matches interpreter state");

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_MAX;
    block.count = 1;
    block.ops[0] = make_op(A64_OP_ANDS_IMM, 6, 1, 0, 64,
                           UINT64_C(0x8000000000000001), 0, 0, 0xb100);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == A64_OK,
          "ANDS X reference executes");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "ANDS X JIT compiles");
    CHECK(result == A64_OK && state.x[6] == UINT64_C(0x8000000000000001) &&
          state.nzcv == UINT32_C(0x80000000),
          "ANDS X sets N and clears Z,C,V");
    CHECK(state.nzcv == reference.nzcv && state.x[6] == reference.x[6],
          "ANDS X JIT flags and result match interpreter");
}
static void test_bitfield_immediates_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(0x8123456789abcdef);
    state.x[3] = UINT64_C(0x80);
    state.x[4] = UINT64_C(0x1122334455667788);
    state.x[5] = UINT64_C(0xaa);
    state.x[6] = UINT64_C(0x89abcdef);
    state.x[8] = UINT64_C(0x80);
    state.x[10] = UINT64_C(0x1b);
    state.x[11] = UINT64_C(0xdeadbeef);
    state.x[14] = UINT64_C(0x8123456789abcdef);

    block.count = 8;
    block.ops[0] = make_op(A64_OP_UBFM, 0, 1, 0, 64, UINT64_MAX,
                           0, 8, 0xc000);
    block.ops[0].condition = 63;
    block.ops[0].immediate2 = UINT64_C(0x00ffffffffffffff);
    block.ops[1] = make_op(A64_OP_SBFM, 2, 3, 0, 64, UINT64_C(0xff),
                           0, 0, 0xc004);
    block.ops[1].condition = 7;
    block.ops[1].immediate2 = UINT64_C(0xff);
    block.ops[2] = make_op(A64_OP_BFM, 4, 5, 0, 64, UINT64_C(0xff00),
                           0, 56, 0xc008);
    block.ops[2].condition = 7;
    block.ops[2].immediate2 = UINT64_C(0xffff);
    block.ops[3] = make_op(A64_OP_UBFM, 7, 6, 0, 32, UINT32_MAX,
                           0, 8, 0xc00c);
    block.ops[3].condition = 31;
    block.ops[3].immediate2 = UINT64_C(0x00ffffff);
    block.ops[4] = make_op(A64_OP_SBFM, 9, 8, 0, 32, UINT64_C(0xff),
                           0, 0, 0xc010);
    block.ops[4].condition = 7;
    block.ops[4].immediate2 = UINT64_C(0xff);
    block.ops[5] = make_op(A64_OP_BFM, 11, 10, 0, 32, UINT64_C(0xf8),
                           0, 29, 0xc014);
    block.ops[5].condition = 4;
    block.ops[5].immediate2 = UINT64_C(0xff);
    block.ops[6] = make_op(A64_OP_UBFM, 12, 14, 0, 64,
                           UINT64_C(0xffffffffffffff00), 0, 56, 0xc018);
    block.ops[6].condition = 55;
    block.ops[6].immediate2 = UINT64_MAX;
    block.ops[7] = make_op(A64_OP_SBFM, 13, 14, 0, 64, UINT64_MAX,
                           0, 8, 0xc01c);
    block.ops[7].condition = 63;
    block.ops[7].immediate2 = UINT64_C(0x00ffffffffffffff);

    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == A64_OK,
          "bitfield interpreter executes");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "bitfield JIT compiles");
    CHECK(result == A64_OK, "bitfield JIT returns normally");
    CHECK(state.x[0] == UINT64_C(0x008123456789abcd) &&
          state.x[2] == UINT64_C(0xffffffffffffff80) &&
          state.x[4] == UINT64_C(0x112233445566aa88) &&
          state.x[7] == UINT64_C(0x0089abcd) &&
          state.x[9] == UINT64_C(0x00000000ffffff80) &&
          state.x[11] == UINT64_C(0xdeadbedf) &&
          state.x[12] == UINT64_C(0x23456789abcdef00) &&
          state.x[13] == UINT64_C(0xff8123456789abcd),
          "bitfield JIT computes LSR/SXTB/BFI/LSL/ASR results");
    CHECK(state.x[0] == reference.x[0] && state.x[2] == reference.x[2] &&
          state.x[4] == reference.x[4] && state.x[7] == reference.x[7] &&
          state.x[9] == reference.x[9] && state.x[11] == reference.x[11] &&
          state.x[12] == reference.x[12] && state.x[13] == reference.x[13],
          "bitfield JIT matches interpreter state");
}
static void test_control_flow(void) {
    A64Block block;
    A64CpuState state;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    block.count = 1;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_BL, 0, 0, 0, 0, UINT64_C(0x8000), 0, 0, 0x6000);
    CHECK(compile_and_run(&block, &state, NULL, &result), "BL JIT compiles");
    CHECK(result == 1, "BL exits generated block");
    CHECK(state.pc == UINT64_C(0x8000), "BL sets branch target");
    CHECK(state.x[30] == UINT64_C(0x6004), "BL writes link register");

    memset(&block, 0, sizeof(block));
    block.count = 1;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_RET, 0, 30, 0, 64, 0, 0, 0, 0x7000);
    CHECK(compile_and_run(&block, &state, NULL, &result), "RET JIT compiles");
    CHECK(result == 1, "RET exits generated block");
    CHECK(state.pc == UINT64_C(0x6004), "RET branches to X30");
}

static void test_cbz_cbnz_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    block.count = 1;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_CBZ, 0, 0, 0, 64, UINT64_C(0x9000), 0, 0, 0x8000);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == 1,
          "CBZ reference exits");
    CHECK(compile_and_run(&block, &state, NULL, &result), "CBZ JIT compiles");
    CHECK(result == 1 && state.pc == UINT64_C(0x9000),
          "CBZ JIT takes zero branch");
    CHECK(state.pc == reference.pc, "CBZ JIT matches reference");

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    block.count = 1;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_CBNZ, 0, 1, 0, 32, UINT64_C(0xa000), 0, 0, 0x8100);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == 1,
          "CBNZ reference exits");
    CHECK(compile_and_run(&block, &state, NULL, &result), "CBNZ JIT compiles");
    CHECK(result == 1 && state.pc == UINT64_C(0x8104),
          "CBNZ JIT preserves fallthrough when zero");
    CHECK(state.pc == reference.pc, "CBNZ JIT matches reference");
}

static void test_tbz_tbnz_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    block.count = 1;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_CBZ, 0, 0, 0, 32,
                           UINT64_C(0x9200), 1, 5, 0x9100);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == 1,
          "TBZ reference exits");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "TBZ JIT compiles");
    CHECK(result == 1 && state.pc == UINT64_C(0x9200) &&
          state.pc == reference.pc, "TBZ JIT agrees with interpreter");

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(1) << 40;
    block.count = 1;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_CBNZ, 0, 1, 0, 64,
                           UINT64_C(0x9300), 1, 40, 0x9200);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == 1,
          "TBNZ reference exits");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "TBNZ JIT compiles");
    CHECK(result == 1 && state.pc == UINT64_C(0x9300) &&
          state.pc == reference.pc, "TBNZ JIT agrees with interpreter");
}

static void test_nzcv_and_conditional_branch_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;
    unsigned condition;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    state.x[1] = UINT64_C(0x7fffffffffffffff);
    state.x[2] = 1;
    block.count = 2;
    block.terminal = 1;
    block.ops[0] = make_op(A64_OP_ADDS_REG, 0, 1, 2, 64, 0, 0, 0, 0x8800);
    block.ops[1] = make_op(A64_OP_B_COND, 0, 0, 0, 0, UINT64_C(0x9900), 0, 0, 0x8804);
    block.ops[1].condition = 6; /* VS: signed overflow */
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == 1,
          "ADDS/B.VS reference exits");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "ADDS/B.VS JIT compiles");
    CHECK(result == 1 && state.pc == UINT64_C(0x9900),
          "ADDS sets overflow and B.VS takes the branch");
    CHECK(state.x[0] == UINT64_C(0x8000000000000000),
          "ADDS JIT computes signed-overflow result");
    CHECK(state.nzcv == UINT32_C(0x90000000),
          "ADDS JIT stores N and V in guest NZCV");
    CHECK(state.nzcv == reference.nzcv && state.pc == reference.pc,
          "ADDS/B.VS JIT matches the interpreter");

    /* Exercise every defined B.cond predicate against the reference interpreter. */
    for (condition = 0; condition <= 14; ++condition) {
        memset(&block, 0, sizeof(block));
        memset(&state, 0, sizeof(state));
        state.nzcv = UINT32_C(0x60000000); /* Z=1, C=1, N=V=0 */
        block.count = 1;
        block.terminal = 1;
        block.ops[0] = make_op(A64_OP_B_COND, 0, 0, 0, 0,
                               UINT64_C(0xaa00), 0, 0, 0x8900);
        block.ops[0].condition = (uint8_t)condition;
        reference = state;
        CHECK(a64_execute_block(&block, &reference, NULL) == 1,
              "B.cond interpreter exits");
        CHECK(compile_and_run(&block, &state, NULL, &result),
              "B.cond JIT compiles for every condition code");
        CHECK(result == 1 && state.pc == reference.pc,
              "B.cond JIT agrees with interpreter for condition code");
    }
}

static void test_pc_relative_and_movn_jit(void) {
    A64Block block;
    A64CpuState state;
    A64CpuState reference;
    int result = -99;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    block.count = 3;
    block.ops[0] = make_op(A64_OP_ADR, 0, 0, 0, 64,
                           UINT64_C(0x12345028), 0, 0, 0x1200);
    block.ops[1] = make_op(A64_OP_ADRP, 1, 0, 0, 64,
                           UINT64_C(0x12348000), 0, 0, 0x1204);
    block.ops[2] = make_op(A64_OP_MOVN, 2, 0, 0, 64, 0x1234, 0, 0, 0x1208);
    reference = state;
    CHECK(a64_execute_block(&block, &reference, NULL) == A64_OK,
          "ADR/ADRP/MOVN reference executes");
    CHECK(compile_and_run(&block, &state, NULL, &result),
          "ADR/ADRP/MOVN JIT compiles");
    CHECK(result == A64_OK, "ADR/ADRP/MOVN JIT returns normally");
    CHECK(state.x[0] == UINT64_C(0x12345028), "ADR JIT writes PC-relative address");
    CHECK(state.x[1] == UINT64_C(0x12348000), "ADRP JIT writes page-relative address");
    CHECK(state.x[2] == UINT64_C(0xffffffffffffedcb), "MOVN JIT produces inverted immediate");
    CHECK(state.x[0] == reference.x[0] && state.x[1] == reference.x[1] &&
          state.x[2] == reference.x[2], "ADR/ADRP/MOVN JIT matches interpreter");
}

static void test_rejects_unsupported_and_invalid(void) {
    A64Block block;
    A64CpuState state;
    A64JitCode code;
    A64JitAllocator allocator;
    A64JitStatus status;

    memset(&block, 0, sizeof(block));
    memset(&state, 0, sizeof(state));
    memset(&code, 0, sizeof(code));
    block.count = 1;
    block.ops[0] = make_op((A64IROpcode)99, 0, 0, 0, 64, 0, 0, 0, 0x9000);
    a64_jit_native_allocator(&allocator);
    status = a64_jit_compile(&block, &allocator, &code);
    CHECK(status == A64_JIT_ERR_UNSUPPORTED,
          "unknown IR op is rejected instead of approximated");
    CHECK(code.buffer.executable == NULL, "failed compilation releases memory");

    CHECK(a64_jit_compile(NULL, &allocator, &code) == A64_JIT_ERR_ARGUMENT,
          "null block is rejected");
}

static void test_tpidr_el0_system_registers_jit(void) {
    A64Block block;
    A64CpuState jit_state, reference_state;
    int result = -99;
    memset(&block, 0, sizeof(block));
    memset(&jit_state, 0, sizeof(jit_state));
    jit_state.x[1] = UINT64_C(0x0fedcba987654321);
    jit_state.tpidr_el0 = UINT64_C(0xaaaaaaaa55555555);
    block.count = 4;
    block.ops[0] = make_op(A64_OP_MSR_TPIDR_EL0, 0, 1, 0, 64, 0, 0, 0, 0x2a00);
    block.ops[1] = make_op(A64_OP_MRS_TPIDR_EL0, 0, 0, 0, 64, 0, 0, 0, 0x2a04);
    block.ops[2] = make_op(A64_OP_MRS_TPIDR_EL0, 31, 0, 0, 64, 0, 0, 0, 0x2a08);
    block.ops[3] = make_op(A64_OP_MSR_TPIDR_EL0, 0, 31, 0, 64, 0, 0, 0, 0x2a0c);
    reference_state = jit_state;
    CHECK(a64_execute_block(&block, &reference_state, NULL) == A64_OK,
          "TPIDR_EL0 reference interpreter executes");
    CHECK(compile_and_run(&block, &jit_state, NULL, &result),
          "TPIDR_EL0 JIT block compiles and executes");
    CHECK(result == A64_OK, "TPIDR_EL0 JIT returns normal block status");
    CHECK(jit_state.x[0] == UINT64_C(0x0fedcba987654321),
          "JIT MRS reads the TPIDR_EL0 value written by MSR");
    CHECK(jit_state.tpidr_el0 == 0,
          "JIT treats XZR correctly for TPIDR_EL0 writes");
    CHECK(jit_state.x[0] == reference_state.x[0] &&
          jit_state.tpidr_el0 == reference_state.tpidr_el0 &&
          jit_state.pc == reference_state.pc,
          "TPIDR_EL0 JIT matches the reference interpreter");
}

int main(void) {
    test_tpidr_el0_system_registers_jit();
    test_arithmetic_and_move_wide();
    test_add_sub_register_operations();
    test_adc_sbc_family_jit();
    test_csel_family_jit();
    test_variable_shifts_jit();
    test_madd_msub_jit();
    test_logical_register_operations();
    test_shifted_logical_and_zero_register();
    test_memory_load_store_and_bounds();
    test_ldp_stp_pair_jit();
    test_single_load_store_indexed_jit();
    test_literal_load_and_indirect_branch_jit();
    test_register_offset_load_store_jit();
    test_signed_narrow_loads_jit();
    test_logical_immediates_jit();
    test_bitfield_immediates_jit();
    test_control_flow();
    test_cbz_cbnz_jit();
    test_tbz_tbnz_jit();
    test_nzcv_and_conditional_branch_jit();
    test_pc_relative_and_movn_jit();
    test_rejects_unsupported_and_invalid();

    if (failures != 0) {
        fprintf(stderr, "%d JIT test(s) failed\n", failures);
        return 1;
    }
    puts("A64 x86-64 JIT: all tests passed");
    return 0;
}
