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

int main(void) {
    test_arithmetic_and_move_wide();
    test_add_sub_register_operations();
    test_logical_register_operations();
    test_shifted_logical_and_zero_register();
    test_memory_load_store_and_bounds();
    test_control_flow();
    test_cbz_cbnz_jit();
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
