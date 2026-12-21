#include "a64_translate.h"
#include <limits.h>
#include <string.h>

static uint32_t load_u32_le(const uint8_t *p) {
 return (uint32_t)p[0] | ((uint32_t)p[1]<<8) |
        ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static uint64_t width_mask(uint8_t width) {
 return width == 32 ? UINT64_C(0xffffffff) : UINT64_MAX;
}
static uint64_t read_gpr(const A64CpuState *s, uint8_t r, uint8_t width, int r31_sp) {
 uint64_t v = r == 31 ? (r31_sp ? s->sp : 0) : s->x[r];
 return v & width_mask(width);
}
static void write_gpr(A64CpuState *s, uint8_t r, uint8_t width, int r31_sp, uint64_t v) {
 v &= width_mask(width);
 if (r == 31) { if (r31_sp) s->sp = v; }
 else s->x[r] = v;
}

static A64Status decode_instruction(uint32_t insn, uint64_t pc, A64IROp *op) {
 uint32_t key;
 memset(op, 0, sizeof(*op));
 op->pc = pc;
 op->raw_instruction = insn;
 if (insn == UINT32_C(0xd503201f)) { op->opcode=A64_OP_NOP; return A64_OK; }

 /* ADD/SUB immediate, S=0. Register 31 denotes SP in this encoding. */
 if ((insn & UINT32_C(0x1f000000)) == UINT32_C(0x11000000)) {
  uint8_t sf=(uint8_t)(insn>>31), flags=(uint8_t)((insn>>29)&1u);
  uint8_t shift=(uint8_t)((insn>>22)&1u);
  uint64_t imm=(uint64_t)((insn>>10)&0xfffu);
  if (flags) return A64_ERR_UNSUPPORTED;
  if (shift) imm <<= 12;
  op->opcode=((insn>>30)&1u)?A64_OP_SUB_IMM:A64_OP_ADD_IMM;
  op->width=sf?64:32; op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u); op->immediate=imm;
  return A64_OK;
 }

 /* ADD/SUB shifted-register forms, S=0, LSL/LSR only. */
 if ((insn & UINT32_C(0x1f200000)) == UINT32_C(0x0b000000)) {
  uint8_t sf=(uint8_t)(insn>>31), subtract=(uint8_t)((insn>>30)&1u);
  uint8_t flags=(uint8_t)((insn>>29)&1u), shift=(uint8_t)((insn>>22)&3u);
  uint8_t amount=(uint8_t)((insn>>10)&63u);
  if (flags || ((insn>>21)&1u) || shift>1 || (!sf && amount>=32))
   return A64_ERR_UNSUPPORTED;
  op->opcode=subtract?A64_OP_SUB_REG:A64_OP_ADD_REG;
  op->width=sf?64:32;op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);op->rm=(uint8_t)((insn>>16)&31u);
  op->shift_type=shift;op->shift_amount=amount;
  return A64_OK;
 }

 /* MOVZ and MOVK. MOVN is intentionally not approximated. */
 key=insn & UINT32_C(0x7f800000);
 if (key==UINT32_C(0x52800000) || key==UINT32_C(0x72800000)) {
  uint8_t sf=(uint8_t)(insn>>31), hw=(uint8_t)((insn>>21)&3u);
  if (!sf && hw>=2) return A64_ERR_UNSUPPORTED;
  op->opcode=key==UINT32_C(0x52800000)?A64_OP_MOVZ:A64_OP_MOVK;
  op->width=sf?64:32; op->rd=(uint8_t)(insn&31u);
  op->shift_amount=(uint8_t)(hw*16u);
  op->immediate=(uint64_t)((insn>>5)&0xffffu);
  return A64_OK;
 }

 /* AND/ORR/EOR shifted-register forms, LSL and LSR only. */
 if ((insn & UINT32_C(0x1f000000))==UINT32_C(0x0a000000)) {
  uint8_t sf=(uint8_t)(insn>>31), opc=(uint8_t)((insn>>29)&3u);
  uint8_t invert=(uint8_t)((insn>>21)&1u);
  uint8_t shift=(uint8_t)((insn>>22)&3u), amount=(uint8_t)((insn>>10)&63u);
  if (opc==3 || invert || shift>1) return A64_ERR_UNSUPPORTED;
  if (!sf && amount>=32) return A64_ERR_UNSUPPORTED;
  op->opcode=opc==0?A64_OP_AND:(opc==1?A64_OP_ORR:A64_OP_EOR);
  op->width=sf?64:32; op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u); op->rm=(uint8_t)((insn>>16)&31u);
  op->shift_type=shift; op->shift_amount=amount;
  return A64_OK;
 }

 /* Integer unsigned-immediate LDR/STR, 8/16/32/64-bit accesses. */
 if ((insn & UINT32_C(0x3b000000))==UINT32_C(0x39000000)) {
  uint8_t vector=(uint8_t)((insn>>26)&1u);
  uint8_t size_code=(uint8_t)((insn>>30)&3u), opc=(uint8_t)((insn>>22)&3u);
  if (vector || opc>1) return A64_ERR_UNSUPPORTED;
  op->width=(uint8_t)(1u<<size_code);
  op->opcode=opc==1?A64_OP_LDR:A64_OP_STR;
  op->rd=(uint8_t)(insn&31u); op->rn=(uint8_t)((insn>>5)&31u);
  op->immediate=(uint64_t)((insn>>10)&0xfffu) << size_code;
  return A64_OK;
 }

 /* B and BL use a signed PC-relative imm26 scaled by four. */
 if ((insn & UINT32_C(0x7c000000))==UINT32_C(0x14000000)) {
  uint32_t imm26=insn & UINT32_C(0x03ffffff);
  int64_t signed_imm=(imm26 & UINT32_C(0x02000000))
      ? (int64_t)imm26-INT64_C(0x04000000) : (int64_t)imm26;
  op->opcode=(insn & UINT32_C(0x80000000))?A64_OP_BL:A64_OP_B;
  op->immediate=pc+(uint64_t)(signed_imm*4);
  return A64_OK;
 }
 /* CBZ/CBNZ: signed imm19 scaled by four; Rt==31 is XZR/WZR. */
 if ((insn & UINT32_C(0x7e000000)) == UINT32_C(0x34000000)) {
  uint32_t imm19=(insn>>5)&UINT32_C(0x7ffff);
  int64_t signed_imm=(imm19&UINT32_C(0x40000))
      ? (int64_t)imm19-INT64_C(0x80000) : (int64_t)imm19;
  op->opcode=((insn>>24)&1u)?A64_OP_CBNZ:A64_OP_CBZ;
  op->width=(insn>>31)?64:32;
  op->rn=(uint8_t)(insn&31u);
  op->immediate=pc+(uint64_t)(signed_imm*4);
  return A64_OK;
 }

 if ((insn & UINT32_C(0xfffffc1f))==UINT32_C(0xd65f0000)) {
  op->opcode=A64_OP_RET; op->rn=(uint8_t)((insn>>5)&31u); op->width=64;
  return A64_OK;
 }
 return A64_ERR_UNSUPPORTED;
}

A64Status a64_translate_block(const uint8_t *code, size_t code_size,
                              uint64_t guest_pc, A64Block *out) {
 size_t offset=0;
 if (!code || !out) return A64_ERR_ARGUMENT;
 memset(out,0,sizeof(*out));
 out->start_pc=guest_pc; out->next_pc=guest_pc;
 while (offset<code_size) {
  A64IROp op; A64Status status; uint64_t pc;
  if (code_size-offset<4) { out->error_pc=guest_pc+offset; return A64_ERR_SHORT_INSTRUCTION; }
  if (out->count>=A64_MAX_BLOCK_OPS) { out->next_pc=guest_pc+offset; return A64_ERR_BLOCK_FULL; }
  pc=guest_pc+offset;
  status=decode_instruction(load_u32_le(code+offset),pc,&op);
  if (status!=A64_OK) {
   out->error_pc=pc; out->error_instruction=load_u32_le(code+offset); return status;
  }
  out->ops[out->count++]=op; offset+=4; out->next_pc=guest_pc+offset;
  if (op.opcode==A64_OP_B || op.opcode==A64_OP_BL || op.opcode==A64_OP_RET ||
      op.opcode==A64_OP_CBZ || op.opcode==A64_OP_CBNZ) {
   out->terminal=1; break;
  }
 }
 return A64_OK;
}

static int memory_range(const A64Memory *m, uint64_t address, uint8_t width, size_t *offset) {
 uint64_t delta;
 if (!m || !m->data || address<m->guest_base) return 0;
 delta=address-m->guest_base;
 if (delta>(uint64_t)m->size || (uint64_t)width>(uint64_t)m->size-delta) return 0;
 *offset=(size_t)delta; return 1;
}
static uint64_t read_memory_le(const uint8_t *p, uint8_t width) {
 uint64_t v=0; uint8_t i;
 for (i=0;i<width;++i) v|=(uint64_t)p[i]<<(8u*i);
 return v;
}
static void write_memory_le(uint8_t *p, uint8_t width, uint64_t value) {
 uint8_t i;
 for (i=0;i<width;++i) p[i]=(uint8_t)(value>>(8u*i));
}

int a64_execute_block(const A64Block *block, A64CpuState *state, A64Memory *memory) {
 uint32_t i;
 if (!block || !state) return A64_ERR_ARGUMENT;
 for (i=0;i<block->count;++i) {
  const A64IROp *op=&block->ops[i];
  uint64_t left,right,result;
  state->pc=op->pc+4;
  switch ((A64IROpcode)op->opcode) {
   case A64_OP_NOP: break;
   case A64_OP_MOVZ:
    result=op->immediate<<op->shift_amount;
    write_gpr(state,op->rd,op->width,0,result); break;
   case A64_OP_MOVK: {
    uint64_t mask=UINT64_C(0xffff)<<op->shift_amount;
    left=read_gpr(state,op->rd,op->width,0);
    result=(left&~mask)|((op->immediate&UINT64_C(0xffff))<<op->shift_amount);
    write_gpr(state,op->rd,op->width,0,result); break;
   }
   case A64_OP_ADD_IMM:
    left=read_gpr(state,op->rn,op->width,1);
    write_gpr(state,op->rd,op->width,1,left+op->immediate); break;
   case A64_OP_SUB_IMM:
    left=read_gpr(state,op->rn,op->width,1);
    write_gpr(state,op->rd,op->width,1,left-op->immediate); break;
   case A64_OP_ADD_REG:
   case A64_OP_SUB_REG:
    left=read_gpr(state,op->rn,op->width,0);
    right=read_gpr(state,op->rm,op->width,0);
    right=op->shift_type==0?(right<<op->shift_amount):(right>>op->shift_amount);
    result=op->opcode==A64_OP_ADD_REG?left+right:left-right;
    write_gpr(state,op->rd,op->width,0,result); break;
   case A64_OP_AND:
   case A64_OP_ORR:
   case A64_OP_EOR:
    left=read_gpr(state,op->rn,op->width,0);
    right=read_gpr(state,op->rm,op->width,0);
    right=op->shift_type==0?(right<<op->shift_amount):(right>>op->shift_amount);
    result=op->opcode==A64_OP_AND?(left&right):
           (op->opcode==A64_OP_ORR?(left|right):(left^right));
    write_gpr(state,op->rd,op->width,0,result); break;
   case A64_OP_LDR:
   case A64_OP_STR: {
    size_t off;
    left=read_gpr(state,op->rn,64,1);
    if (left>UINT64_MAX-op->immediate) return A64_ERR_MEMORY;
    if (!memory_range(memory,left+op->immediate,op->width,&off)) return A64_ERR_MEMORY;
    if (op->opcode==A64_OP_LDR) {
     result=read_memory_le(memory->data+off,op->width);
     write_gpr(state,op->rd,op->width==8?64:32,0,result);
    } else {
     result=read_gpr(state,op->rd,op->width==8?64:32,0);
     write_memory_le(memory->data+off,op->width,result);
    }
    break;
   }
   case A64_OP_CBZ:
   case A64_OP_CBNZ:
    left=read_gpr(state,op->rn,op->width,0);
    if ((op->opcode==A64_OP_CBZ && left==0) ||
        (op->opcode==A64_OP_CBNZ && left!=0))
     state->pc=op->immediate;
    return 1;
   case A64_OP_B: state->pc=op->immediate; return 1;
   case A64_OP_BL: state->x[30]=op->pc+4; state->pc=op->immediate; return 1;
   case A64_OP_RET: state->pc=read_gpr(state,op->rn,64,0); return 1;
   default: return A64_ERR_INTERNAL;
  }
 }
 return A64_OK;
}
unsigned a64_engine_supported_instruction_count(void) { return A64_SUPPORTED_OP_COUNT; }
const char *a64_ir_opcode_name(A64IROpcode opcode) {
 static const char *names[A64_SUPPORTED_OP_COUNT]={
  "NOP","MOVZ","MOVK","ADD_IMM","SUB_IMM","ADD_REG","SUB_REG",
  "AND","ORR","EOR","LDR","STR","CBZ","CBNZ","B","BL","RET"
 };
 if ((unsigned)opcode>=A64_SUPPORTED_OP_COUNT) return "INVALID";
 return names[(unsigned)opcode];
}
