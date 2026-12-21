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
static void update_nzcv(A64CpuState *state, uint64_t left, uint64_t right,
                         uint64_t result, uint8_t width, int subtract) {
 uint64_t mask=width_mask(width), sign=UINT64_C(1)<<(width-1);
 uint32_t flags=0;
 left&=mask; right&=mask; result&=mask;
 if (result&sign) flags|=UINT32_C(1)<<31;
 if (result==0) flags|=UINT32_C(1)<<30;
 if (subtract ? left>=right : left>mask-right) flags|=UINT32_C(1)<<29;
 if (subtract ? (((left^right)&(left^result)&sign)!=0)
              : (((~(left^right))&(left^result)&sign)!=0))
  flags|=UINT32_C(1)<<28;
 state->nzcv=flags;
}
static void update_carry_arithmetic_nzcv(
    A64CpuState *state, uint64_t left, uint64_t right,
    uint64_t result, uint8_t width, int subtract, uint32_t carry_in
) {
 uint64_t mask=width_mask(width), sign=UINT64_C(1)<<(width-1u);
 uint32_t flags=0;
 left&=mask; right&=mask; result&=mask;
 if (result&sign) flags|=UINT32_C(1)<<31;
 if (result==0) flags|=UINT32_C(1)<<30;
 if (subtract) {
  /* A64 C means no borrow. Borrow-in is (1-C). */
  if (carry_in ? left>=right : left>right) flags|=UINT32_C(1)<<29;
  if (((left^right)&(left^result)&sign)!=0) flags|=UINT32_C(1)<<28;
 } else {
  if (left>mask-right || (carry_in && left==mask-right))
   flags|=UINT32_C(1)<<29;
  if (((~(left^right))&(left^result)&sign)!=0)
   flags|=UINT32_C(1)<<28;
 }
 state->nzcv=flags;
}

static void update_nz_only(A64CpuState *state, uint64_t result, uint8_t width) {
 uint64_t masked=result&width_mask(width);
 uint32_t flags=0;
 if (masked&(UINT64_C(1)<<(width-1))) flags|=UINT32_C(1)<<31;
 if (masked==0) flags|=UINT32_C(1)<<30;
 state->nzcv=flags; /* Logical operations clear C and V. */
}
static int highest_set_bit(uint32_t value) {
 int bit=-1;
 while(value) { value>>=1; ++bit; }
 return bit;
}
static int decode_logical_immediate(uint8_t n, uint8_t immr, uint8_t imms,
                                    uint8_t width, uint64_t *out) {
 uint32_t selector=((uint32_t)n<<6)|((uint32_t)(~imms)&UINT32_C(0x3f));
 int len=highest_set_bit(selector);
 uint32_t esize,levels,s,r;
 uint64_t element,element_mask,rotated,value=0;
 uint32_t position;
 if (!out || (width!=32 && width!=64) || (width==32 && n!=0) ||
     len<1 || len>6)
  return 0;
 esize=UINT32_C(1)<<(uint32_t)len;
 if (esize>width) return 0;
 levels=esize-1u;
 s=(uint32_t)imms&levels;
 r=(uint32_t)immr&levels;
 if (s==levels) return 0; /* all-ones element is reserved */
 element=(UINT64_C(1)<<(s+1u))-1u;
 element_mask=esize==64?UINT64_MAX:((UINT64_C(1)<<esize)-1u);
 rotated=r?((element>>r)|(element<<(esize-r))):element;
 rotated&=element_mask;
 for(position=0;position<width;position+=esize)
  value|=rotated<<position;
 *out=value&width_mask(width);
 return 1;
}

static int decode_bitfield_masks(uint8_t n, uint8_t immr, uint8_t imms,
                                  uint8_t width, uint64_t *wmask_out,
                                  uint64_t *tmask_out) {
 uint32_t selector=((uint32_t)n<<6)|((uint32_t)(~imms)&UINT32_C(0x3f));
 int len=highest_set_bit(selector);
 uint32_t esize,levels,s,r,diff,position;
 uint64_t element_mask,welem,telem,wrot,wmask=0,tmask=0;
 if (!wmask_out || !tmask_out || (width!=32 && width!=64) ||
     (width==32 && n!=0) || len<1 || len>6)
  return 0;
 esize=UINT32_C(1)<<(uint32_t)len;
 if (esize>width) return 0;
 levels=esize-1u;
 s=(uint32_t)imms&levels;
 r=(uint32_t)immr&levels;
 diff=(s-r)&levels;
 element_mask=esize==64?UINT64_MAX:((UINT64_C(1)<<esize)-1u);
 welem=s==levels?element_mask:((UINT64_C(1)<<(s+1u))-1u);
 telem=diff==levels?element_mask:((UINT64_C(1)<<(diff+1u))-1u);
 wrot=r?((welem>>r)|(welem<<(esize-r))):welem;
 wrot&=element_mask;
 for(position=0;position<width;position+=esize) {
  wmask|=wrot<<position;
  tmask|=telem<<position;
 }
 *wmask_out=wmask&width_mask(width);
 *tmask_out=tmask&width_mask(width);
 return 1;
}

static int condition_holds(uint32_t nzcv, uint8_t condition) {
 int n=(int)((nzcv>>31)&1u), z=(int)((nzcv>>30)&1u);
 int c=(int)((nzcv>>29)&1u), v=(int)((nzcv>>28)&1u);
 switch (condition) {
  case 0: return z;
  case 1: return !z;
  case 2: return c;
  case 3: return !c;
  case 4: return n;
  case 5: return !n;
  case 6: return v;
  case 7: return !v;
  case 8: return c&&!z;
  case 9: return !c||z;
  case 10: return n==v;
  case 11: return n!=v;
  case 12: return !z&&(n==v);
  case 13: return z||(n!=v);
  case 14: return 1;
  default: return 0;
 }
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

 /* MRS/MSR TPIDR_EL0. Keep other system-register accesses fail-closed. */
 if ((insn & UINT32_C(0xffffffe0)) == UINT32_C(0xd53bd040)) {
  op->opcode=A64_OP_MRS_TPIDR_EL0; op->rd=(uint8_t)(insn&31u);
  op->width=64; return A64_OK;
 }
 if ((insn & UINT32_C(0xffffffe0)) == UINT32_C(0xd51bd040)) {
  op->opcode=A64_OP_MSR_TPIDR_EL0; op->rn=(uint8_t)(insn&31u);
  op->width=64; return A64_OK;
 }

 /* ADD/SUB immediate, S=0. Register 31 denotes SP in this encoding. */
 if ((insn & UINT32_C(0x1f000000)) == UINT32_C(0x11000000)) {
  uint8_t sf=(uint8_t)(insn>>31), flags=(uint8_t)((insn>>29)&1u);
  uint8_t subtract=(uint8_t)((insn>>30)&1u);
  uint8_t shift=(uint8_t)((insn>>22)&1u);
  uint64_t imm=(uint64_t)((insn>>10)&0xfffu);
  if (shift) imm <<= 12;
  op->opcode=flags?(subtract?A64_OP_SUBS_IMM:A64_OP_ADDS_IMM):
                    (subtract?A64_OP_SUB_IMM:A64_OP_ADD_IMM);
  op->width=sf?64:32; op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u); op->immediate=imm;
  return A64_OK;
 }

 /* ADC/ADCS/SBC/SBCS use C as carry-in (or NOT-borrow for subtraction). */
 if ((insn & UINT32_C(0x1fe0fc00)) == UINT32_C(0x1a000000)) {
  uint8_t subtract=(uint8_t)((insn>>30)&1u);
  uint8_t flags=(uint8_t)((insn>>29)&1u);
  op->opcode=flags?(subtract?A64_OP_SBCS:A64_OP_ADCS):
                    (subtract?A64_OP_SBC:A64_OP_ADC);
  op->width=(insn>>31)?64:32;
  op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);
  op->rm=(uint8_t)((insn>>16)&31u);
  return A64_OK;
 }

 /* CSEL/CSINC/CSINV/CSNEG: same base encoding; op and o2 select fallback transform. */
 if ((insn & UINT32_C(0x3fe00000)) == UINT32_C(0x1a800000)) {
  uint8_t invert=(uint8_t)((insn>>30)&1u);
  uint8_t increment=(uint8_t)((insn>>10)&1u);
  uint8_t condition=(uint8_t)((insn>>12)&15u);
  if (condition==15) return A64_ERR_UNSUPPORTED;
  op->opcode=A64_OP_CSEL;
  op->width=(insn>>31)?64:32;
  op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);
  op->rm=(uint8_t)((insn>>16)&31u);
  op->condition=condition;
  op->shift_type=(uint8_t)((invert<<1)|increment);
  return A64_OK;
 }

 /* MADD/MSUB: Rd = Ra +/- (Rn * Rm), modulo the selected register width. */
 if ((insn & UINT32_C(0x7fe00000)) == UINT32_C(0x1b000000)) {
  op->opcode=((insn>>15)&1u)?A64_OP_MSUB:A64_OP_MADD;
  op->width=(insn>>31)?64:32;
  op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);
  op->rm=(uint8_t)((insn>>16)&31u);
  op->condition=(uint8_t)((insn>>10)&31u);
  return A64_OK;
 }

 /* LSLV/LSRV/ASRV/RORV: data-processing two-source variable shifts. */
 key=insn & UINT32_C(0x7fe0fc00);
 if (key==UINT32_C(0x1ac02000) || key==UINT32_C(0x1ac02400) ||
     key==UINT32_C(0x1ac02800) || key==UINT32_C(0x1ac02c00)) {
  op->opcode=key==UINT32_C(0x1ac02000)?A64_OP_LSLV:
             (key==UINT32_C(0x1ac02400)?A64_OP_LSRV:
              (key==UINT32_C(0x1ac02800)?A64_OP_ASRV:A64_OP_RORV));
  op->width=(insn>>31)?64:32;
  op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);
  op->rm=(uint8_t)((insn>>16)&31u);
  return A64_OK;
 }

 /* ADD/SUB shifted-register forms, S=0, LSL/LSR only. */
 if ((insn & UINT32_C(0x1f200000)) == UINT32_C(0x0b000000)) {
  uint8_t sf=(uint8_t)(insn>>31), subtract=(uint8_t)((insn>>30)&1u);
  uint8_t flags=(uint8_t)((insn>>29)&1u), shift=(uint8_t)((insn>>22)&3u);
  uint8_t amount=(uint8_t)((insn>>10)&63u);
  if (((insn>>21)&1u) || shift>1 || (!sf && amount>=32))
   return A64_ERR_UNSUPPORTED;
  op->opcode=flags?(subtract?A64_OP_SUBS_REG:A64_OP_ADDS_REG):
                    (subtract?A64_OP_SUB_REG:A64_OP_ADD_REG);
  op->width=sf?64:32;op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);op->rm=(uint8_t)((insn>>16)&31u);
  op->shift_type=shift;op->shift_amount=amount;
  return A64_OK;
 }

 /* ADR and ADRP use a signed 21-bit PC-relative immediate. */
 key=insn & UINT32_C(0x9f000000);
 if (key==UINT32_C(0x10000000) || key==UINT32_C(0x90000000)) {
  uint32_t imm21=(((insn>>5)&UINT32_C(0x7ffff))<<2)|((insn>>29)&3u);
  int64_t signed_imm=(imm21&UINT32_C(0x100000))
      ? (int64_t)imm21-INT64_C(0x200000) : (int64_t)imm21;
  op->opcode=key==UINT32_C(0x10000000)?A64_OP_ADR:A64_OP_ADRP;
  op->width=64; op->rd=(uint8_t)(insn&31u);
  if (op->opcode==A64_OP_ADR)
   op->immediate=pc+(uint64_t)signed_imm;
  else
   op->immediate=(pc&~UINT64_C(0xfff))+(uint64_t)(signed_imm*INT64_C(4096));
  return A64_OK;
 }

 /* MOVZ, MOVK and MOVN wide-immediate forms. */
 key=insn & UINT32_C(0x7f800000);
 if (key==UINT32_C(0x52800000) || key==UINT32_C(0x72800000) ||
     key==UINT32_C(0x12800000)) {
  uint8_t sf=(uint8_t)(insn>>31), hw=(uint8_t)((insn>>21)&3u);
  if (!sf && hw>=2) return A64_ERR_UNSUPPORTED;
  op->opcode=key==UINT32_C(0x52800000)?A64_OP_MOVZ:
             (key==UINT32_C(0x72800000)?A64_OP_MOVK:A64_OP_MOVN);
  op->width=sf?64:32; op->rd=(uint8_t)(insn&31u);
  op->shift_amount=(uint8_t)(hw*16u);
  op->immediate=(uint64_t)((insn>>5)&0xffffu);
  return A64_OK;
 }

 /* Bitfield immediate SBFM/BFM/UBFM (including LSL/LSR/ASR aliases). */
 if ((insn & UINT32_C(0x1f800000)) == UINT32_C(0x13000000)) {
  uint8_t sf=(uint8_t)(insn>>31), opc=(uint8_t)((insn>>29)&3u);
  uint8_t n=(uint8_t)((insn>>22)&1u);
  uint8_t immr=(uint8_t)((insn>>16)&63u), imms=(uint8_t)((insn>>10)&63u);
  uint8_t width=sf?64:32;
  uint64_t wmask,tmask;
  if (opc==3 || n!=sf ||
      !decode_bitfield_masks(n,immr,imms,width,&wmask,&tmask))
   return A64_ERR_UNSUPPORTED;
  op->opcode=opc==0?A64_OP_SBFM:(opc==1?A64_OP_BFM:A64_OP_UBFM);
  op->width=width;
  op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);
  op->shift_amount=(uint8_t)(immr&(width-1u));
  op->condition=(uint8_t)(imms&(width-1u));
  op->immediate=wmask;
  op->immediate2=tmask;
  return A64_OK;
 }

 /* Logical-immediate AND/ORR/EOR/ANDS. Expand the ARM bitmask immediate. */
 if ((insn & UINT32_C(0x1f800000)) == UINT32_C(0x12000000)) {
  uint8_t sf=(uint8_t)(insn>>31), opc=(uint8_t)((insn>>29)&3u);
  uint8_t n=(uint8_t)((insn>>22)&1u);
  uint8_t immr=(uint8_t)((insn>>16)&63u), imms=(uint8_t)((insn>>10)&63u);
  uint8_t width=sf?64:32;
  op->opcode=opc==0?A64_OP_AND_IMM:
             (opc==1?A64_OP_ORR_IMM:
              (opc==2?A64_OP_EOR_IMM:A64_OP_ANDS_IMM));
  op->width=width;
  op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);
  if (!decode_logical_immediate(n,immr,imms,width,&op->immediate))
   return A64_ERR_UNSUPPORTED;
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

 /* Integer register-offset LDR/STR.
  * Extend options: UXTW(2), UXTX(3), SXTW(6), SXTX(7).
  * SIMD and signed-load opc variants are kept unsupported.
  */
 if ((insn & UINT32_C(0x3b200c00)) == UINT32_C(0x38200800)) {
  uint8_t size_code=(uint8_t)((insn>>30)&3u);
  uint8_t vector=(uint8_t)((insn>>26)&1u), opc=(uint8_t)((insn>>22)&3u);
  uint8_t option=(uint8_t)((insn>>13)&7u), scaled=(uint8_t)((insn>>12)&1u);
  if (vector || (opc>1 && (size_code==3 || (opc==3 && size_code==2))) ||
      (opc<2 && (opc>1 || (option!=2 && option!=3 && option!=6 && option!=7))) ||
      (option!=2 && option!=3 && option!=6 && option!=7))
   return A64_ERR_UNSUPPORTED;
  op->opcode=opc==1?A64_OP_LDR:(opc==0?A64_OP_STR:A64_OP_LDR_SIGNED);
  op->result_width=opc==2?64:(opc==3?32:0);
  op->width=(uint8_t)(1u<<size_code);
  op->rd=(uint8_t)(insn&31u);
  op->rn=(uint8_t)((insn>>5)&31u);
  op->rm=(uint8_t)((insn>>16)&31u);
  op->shift_type=3;
  op->condition=option;
  op->shift_amount=scaled?size_code:0;
  return A64_OK;
 }

 /* Integer unscaled-immediate and pre/post-index LDR/STR. */
 if ((insn & UINT32_C(0x3b200000)) == UINT32_C(0x38000000)) {
  uint8_t vector=(uint8_t)((insn>>26)&1u), size_code=(uint8_t)(insn>>30);
  uint8_t opc=(uint8_t)((insn>>22)&3u), mode=(uint8_t)((insn>>10)&3u);
  uint8_t rt=(uint8_t)(insn&31u), rn=(uint8_t)((insn>>5)&31u);
  uint32_t imm9=(insn>>12)&UINT32_C(0x1ff);
  int32_t signed_imm=(imm9&UINT32_C(0x100))
      ? (int32_t)imm9-512 : (int32_t)imm9;
  if (vector || (opc>1 && (size_code==3 || (opc==3 && size_code==2))) || mode==2)
   return A64_ERR_UNSUPPORTED;
  if (mode!=0 && rn!=31 && rn==rt)
   return A64_ERR_UNSUPPORTED;
  op->opcode=opc==1?A64_OP_LDR:(opc==0?A64_OP_STR:A64_OP_LDR_SIGNED);
  op->result_width=opc==2?64:(opc==3?32:0);
  op->width=(uint8_t)(1u<<size_code); op->rd=rt; op->rn=rn;
  op->shift_type=mode==3?1:(mode==1?2:0);
  op->immediate=(uint64_t)(int64_t)signed_imm;
  return A64_OK;
 }

 /* Integer LDP/STP pair forms: signed imm7 scaled by element width.
  * Address modes: 01 post-index, 10 signed offset, 11 pre-index.
  * SIMD, LDPSW, reserved modes and base/writeback overlaps are rejected.
  */
 if ((insn & UINT32_C(0x3a000000)) == UINT32_C(0x28000000)) {
  uint8_t opc=(uint8_t)(insn>>30), mode=(uint8_t)((insn>>23)&3u);
  uint8_t vector=(uint8_t)((insn>>26)&1u), load=(uint8_t)((insn>>22)&1u);
  uint8_t rt=(uint8_t)(insn&31u), rt2=(uint8_t)((insn>>10)&31u);
  uint8_t rn=(uint8_t)((insn>>5)&31u);
  uint32_t imm7=(insn>>15)&UINT32_C(0x7f);
  int32_t signed_imm=(imm7&UINT32_C(0x40))
      ? (int32_t)imm7-128 : (int32_t)imm7;
  uint8_t element_width;
  if (vector || (opc!=0 && opc!=2) || mode==0)
   return A64_ERR_UNSUPPORTED;
  element_width=opc==2?8:4;
  if (mode!=2 && rn!=31 && (rn==rt || rn==rt2))
   return A64_ERR_UNSUPPORTED;
  op->opcode=load?A64_OP_LDP:A64_OP_STP;
  op->width=element_width; op->rd=rt; op->rm=rt2; op->rn=rn;
  op->shift_type=mode==2?0:(mode==3?1:2);
  op->immediate=(uint64_t)((int64_t)signed_imm*(int64_t)element_width);
  return A64_OK;
 }

 /* Integer unsigned-immediate LDR/STR, 8/16/32/64-bit accesses. */
 if ((insn & UINT32_C(0x3b000000))==UINT32_C(0x39000000)) {
  uint8_t vector=(uint8_t)((insn>>26)&1u);
  uint8_t size_code=(uint8_t)((insn>>30)&3u), opc=(uint8_t)((insn>>22)&3u);
  if (vector || (opc>1 && (size_code==3 || (opc==3 && size_code==2)))) return A64_ERR_UNSUPPORTED;
  op->width=(uint8_t)(1u<<size_code);
  op->opcode=opc==1?A64_OP_LDR:(opc==0?A64_OP_STR:A64_OP_LDR_SIGNED);
  op->result_width=opc==2?64:(opc==3?32:0);
  op->rd=(uint8_t)(insn&31u); op->rn=(uint8_t)((insn>>5)&31u);
  op->shift_type=0;
  op->immediate=(uint64_t)((insn>>10)&0xfffu) << size_code;
  return A64_OK;
 }

 /* Integer LDR literal: signed imm19 scaled by four.
  * opc=00 loads W, opc=01 loads X, opc=10 loads/sign-extends a word.
  * SIMD literal and PRFM literal are intentionally rejected.
  */
 if ((insn & UINT32_C(0x3b000000)) == UINT32_C(0x18000000)) {
  uint8_t opc=(uint8_t)(insn>>30), vector=(uint8_t)((insn>>26)&1u);
  uint8_t rt=(uint8_t)(insn&31u);
  uint32_t imm19=(insn>>5)&UINT32_C(0x7ffff);
  int64_t signed_imm=(imm19&UINT32_C(0x40000))
      ? (int64_t)imm19-INT64_C(0x80000) : (int64_t)imm19;
  if (vector || opc==3) return A64_ERR_UNSUPPORTED;
  op->opcode=A64_OP_LDR_LITERAL;
  op->rd=rt;
  op->width=opc==1?8:4;
  op->shift_type=opc==2?1:0;
  op->immediate=pc+(uint64_t)(signed_imm*4);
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
 /* B.cond: signed imm19 scaled by four; condition 15 is reserved here. */
 if ((insn & UINT32_C(0xff000010)) == UINT32_C(0x54000000)) {
  uint32_t imm19=(insn>>5)&UINT32_C(0x7ffff);
  int64_t signed_imm=(imm19&UINT32_C(0x40000))
      ? (int64_t)imm19-INT64_C(0x80000) : (int64_t)imm19;
  uint8_t condition=(uint8_t)(insn&15u);
  if (condition==15) return A64_ERR_UNSUPPORTED;
  op->opcode=A64_OP_B_COND; op->condition=condition;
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

 /* TBZ/TBNZ: bit number is b5:b40; the branch displacement is signed imm14. */
 if ((insn & UINT32_C(0x7e000000)) == UINT32_C(0x36000000)) {
  uint32_t imm14=(insn>>5)&UINT32_C(0x3fff);
  int64_t signed_imm=(imm14&UINT32_C(0x2000))
      ? (int64_t)imm14-INT64_C(0x4000) : (int64_t)imm14;
  uint8_t bit=(uint8_t)(((insn>>19)&UINT32_C(0x1f)) |
                        (((insn>>31)&1u)<<5));
  op->opcode=((insn>>24)&1u)?A64_OP_CBNZ:A64_OP_CBZ;
  op->width=bit>=32?64:32;
  op->rn=(uint8_t)(insn&31u);
  op->shift_type=1; /* Conditional branch tests the selected register bit. */
  op->shift_amount=bit;
  op->immediate=pc+(uint64_t)(signed_imm*4);
  return A64_OK;
 }

 /* BR/BLR use an X register as the indirect branch target. */
 if ((insn & UINT32_C(0xfffffc1f)) == UINT32_C(0xd61f0000) ||
     (insn & UINT32_C(0xfffffc1f)) == UINT32_C(0xd63f0000)) {
  op->opcode=(insn & UINT32_C(0x00200000))?A64_OP_BLR:A64_OP_BR;
  op->rn=(uint8_t)((insn>>5)&31u);
  op->width=64;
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
      op.opcode==A64_OP_CBZ || op.opcode==A64_OP_CBNZ ||
      op.opcode==A64_OP_B_COND || op.opcode==A64_OP_BR ||
      op.opcode==A64_OP_BLR) {
   out->terminal=1; break;
  }
 }
 return A64_OK;
}

static int memory_range(const A64Memory *m, uint64_t address,
                         size_t size, int is_write, size_t *offset) {
 uint64_t delta;
 if (!m || size == 0u) return 0;
 if (m->data != NULL) {
  if (address < m->guest_base) return 0;
  delta = address - m->guest_base;
  if (delta > (uint64_t)m->size ||
      (uint64_t)size > (uint64_t)m->size - delta) return 0;
  if (offset != NULL) *offset = (size_t)delta;
  return 1;
 }
 return m->validate != NULL && m->read != NULL && m->write != NULL &&
        m->validate(m->context, address, size, is_write);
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
static int memory_read_value(A64Memory *m, uint64_t address,
                             uint8_t width, uint64_t *out_value) {
 size_t offset = 0u;
 if (out_value != NULL) *out_value = 0u;
 if (!out_value || (width != 1u && width != 2u &&
                    width != 4u && width != 8u) ||
     !memory_range(m, address, width, 0, &offset)) return 0;
 if (m->data != NULL) {
  *out_value = read_memory_le(m->data + offset, width);
  return 1;
 }
 return m->read(m->context, address, width, out_value);
}
static int memory_write_value(A64Memory *m, uint64_t address,
                              uint8_t width, uint64_t value) {
 size_t offset = 0u;
 if ((width != 1u && width != 2u && width != 4u && width != 8u) ||
     !memory_range(m, address, width, 1, &offset)) return 0;
 if (m->data != NULL) {
  write_memory_le(m->data + offset, width, value);
  return 1;
 }
 return m->write(m->context, address, width, value);
}

static int add_signed_address(uint64_t base, uint64_t encoded_offset,
                                uint64_t *out) {
 int64_t offset=(int64_t)encoded_offset;
 if (!out) return 0;
 if (offset>=0) {
  uint64_t amount=(uint64_t)offset;
  if (base>UINT64_MAX-amount) return 0;
  *out=base+amount;
 } else {
  uint64_t amount=(uint64_t)(-(offset+1))+1u;
  if (base<amount) return 0;
  *out=base-amount;
 }
 return 1;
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
   case A64_OP_MRS_TPIDR_EL0:
    write_gpr(state,op->rd,64,0,state->tpidr_el0); break;
   case A64_OP_MSR_TPIDR_EL0:
    state->tpidr_el0=read_gpr(state,op->rn,64,0); break;
   case A64_OP_MOVZ:
    result=op->immediate<<op->shift_amount;
    write_gpr(state,op->rd,op->width,0,result); break;
   case A64_OP_MOVN:
    result=(~(op->immediate<<op->shift_amount))&width_mask(op->width);
    write_gpr(state,op->rd,op->width,0,result); break;
   case A64_OP_ADR:
   case A64_OP_ADRP:
    write_gpr(state,op->rd,64,0,op->immediate); break;
   case A64_OP_MOVK: {
    uint64_t mask=UINT64_C(0xffff)<<op->shift_amount;
    left=read_gpr(state,op->rd,op->width,0);
    result=(left&~mask)|((op->immediate&UINT64_C(0xffff))<<op->shift_amount);
    write_gpr(state,op->rd,op->width,0,result); break;
   }
   case A64_OP_ADD_IMM:
   case A64_OP_SUB_IMM:
   case A64_OP_ADDS_IMM:
   case A64_OP_SUBS_IMM: {
    int subtract=(op->opcode==A64_OP_SUB_IMM || op->opcode==A64_OP_SUBS_IMM);
    int set_flags=(op->opcode==A64_OP_ADDS_IMM || op->opcode==A64_OP_SUBS_IMM);
    left=read_gpr(state,op->rn,op->width,1);
    right=op->immediate&width_mask(op->width);
    result=subtract?left-right:left+right;
    if (set_flags) update_nzcv(state,left,right,result,op->width,subtract);
    write_gpr(state,op->rd,op->width,set_flags?0:1,result);
    break;
   }
   case A64_OP_ADD_REG:
   case A64_OP_SUB_REG:
   case A64_OP_ADDS_REG:
   case A64_OP_SUBS_REG: {
    int subtract=(op->opcode==A64_OP_SUB_REG || op->opcode==A64_OP_SUBS_REG);
    int set_flags=(op->opcode==A64_OP_ADDS_REG || op->opcode==A64_OP_SUBS_REG);
    left=read_gpr(state,op->rn,op->width,0);
    right=read_gpr(state,op->rm,op->width,0);
    right=op->shift_type==0?(right<<op->shift_amount):(right>>op->shift_amount);
    result=subtract?left-right:left+right;
    if (set_flags) update_nzcv(state,left,right,result,op->width,subtract);
    write_gpr(state,op->rd,op->width,0,result);
    break;
   }
   case A64_OP_LSLV:
   case A64_OP_LSRV:
   case A64_OP_ASRV:
   case A64_OP_RORV: {
    uint64_t amount, mask=width_mask(op->width);
    left=read_gpr(state,op->rn,op->width,0);
    right=read_gpr(state,op->rm,op->width,0);
    amount=right&(uint64_t)(op->width-1u);
    if (op->opcode==A64_OP_LSLV) result=left<<amount;
    else if (op->opcode==A64_OP_LSRV) result=left>>amount;
    else if (op->opcode==A64_OP_ASRV) {
     result=left>>amount;
     if (amount!=0 && (left&(UINT64_C(1)<<(op->width-1u))))
      result|=mask^(mask>>amount);
    } else {
     result=amount==0?left:((left>>amount)|(left<<(op->width-amount)));
    }
    write_gpr(state,op->rd,op->width,0,result&mask);
    break;
   }
   case A64_OP_ADC:
   case A64_OP_SBC:
   case A64_OP_ADCS:
   case A64_OP_SBCS: {
    int subtract=(op->opcode==A64_OP_SBC || op->opcode==A64_OP_SBCS);
    int set_flags=(op->opcode==A64_OP_ADCS || op->opcode==A64_OP_SBCS);
    uint32_t carry_in=(state->nzcv>>29)&1u;
    uint64_t mask=width_mask(op->width);
    left=read_gpr(state,op->rn,op->width,0);
    right=read_gpr(state,op->rm,op->width,0);
    result=subtract?left-right-(uint64_t)(1u-carry_in)
                   :left+right+(uint64_t)carry_in;
    if (set_flags)
     update_carry_arithmetic_nzcv(state,left,right,result,op->width,subtract,carry_in);
    write_gpr(state,op->rd,op->width,0,result&mask);
    break;
   }
   case A64_OP_CSEL: {
    left=read_gpr(state,op->rn,op->width,0);
    right=read_gpr(state,op->rm,op->width,0);
    if (op->shift_type==1) right+=1u;
    else if (op->shift_type==2) right=~right;
    else if (op->shift_type==3) right=UINT64_C(0)-right;
    else if (op->shift_type!=0) return A64_ERR_INTERNAL;
    result=condition_holds(state->nzcv,op->condition)?left:right;
    write_gpr(state,op->rd,op->width,0,result);
    break;
   }
   case A64_OP_MADD:
   case A64_OP_MSUB: {
    left=read_gpr(state,op->rn,op->width,0);
    right=read_gpr(state,op->rm,op->width,0);
    result=left*right;
    left=read_gpr(state,op->condition,op->width,0);
    result=op->opcode==A64_OP_MADD?left+result:left-result;
    write_gpr(state,op->rd,op->width,0,result);
    break;
   }
   case A64_OP_SBFM:
   case A64_OP_BFM:
   case A64_OP_UBFM: {
    uint64_t source=read_gpr(state,op->rn,op->width,0);
    uint8_t rotate=op->shift_amount;
    uint64_t rotated=rotate?((source>>rotate)|(source<<(op->width-rotate))):source;
    rotated&=width_mask(op->width);
    if (op->opcode==A64_OP_UBFM) {
     result=rotated&op->immediate&op->immediate2;
    } else if (op->opcode==A64_OP_SBFM) {
     uint64_t top=((source>>op->condition)&1u)?width_mask(op->width):0;
     result=(top&~op->immediate2)|
             (rotated&op->immediate&op->immediate2);
    } else {
     left=read_gpr(state,op->rd,op->width,0);
     result=(left&~op->immediate)|(rotated&op->immediate);
    }
    write_gpr(state,op->rd,op->width,0,result);
    break;
   }
   case A64_OP_AND_IMM:
   case A64_OP_ORR_IMM:
   case A64_OP_EOR_IMM:
   case A64_OP_ANDS_IMM:
    left=read_gpr(state,op->rn,op->width,0);
    right=op->immediate&width_mask(op->width);
    result=op->opcode==A64_OP_AND_IMM || op->opcode==A64_OP_ANDS_IMM
           ? (left&right)
           : (op->opcode==A64_OP_ORR_IMM?(left|right):(left^right));
    if (op->opcode==A64_OP_ANDS_IMM)
     update_nz_only(state,result,op->width);
    write_gpr(state,op->rd,op->width,0,result);
    break;
   case A64_OP_AND:
   case A64_OP_ORR:
   case A64_OP_EOR:
    left=read_gpr(state,op->rn,op->width,0);
    right=read_gpr(state,op->rm,op->width,0);
    right=op->shift_type==0?(right<<op->shift_amount):(right>>op->shift_amount);
    result=op->opcode==A64_OP_AND?(left&right):
           (op->opcode==A64_OP_ORR?(left|right):(left^right));
    write_gpr(state,op->rd,op->width,0,result); break;
   case A64_OP_LDR_LITERAL: {
    if ((op->width!=4 && op->width!=8) ||
        (op->shift_type!=0 && !(op->width==4 && op->shift_type==1)))
     return A64_ERR_INTERNAL;
    if (!memory_read_value(memory,op->immediate,op->width,&result))
     return A64_ERR_MEMORY;
    if (op->shift_type==1)
     result=(uint64_t)(int64_t)(int32_t)(uint32_t)result;
    write_gpr(state,op->rd,
              (op->width==8 || op->shift_type==1)?64:32,0,result);
    break;
   }
   case A64_OP_LDR:
   case A64_OP_LDR_SIGNED:
   case A64_OP_STR: {
    uint64_t base=read_gpr(state,op->rn,64,1), address, writeback=0;
    if (op->shift_type==3) {
     uint64_t index;
     if (op->condition==2 || op->condition==6)
      index=read_gpr(state,op->rm,32,0);
     else if (op->condition==3 || op->condition==7)
      index=read_gpr(state,op->rm,64,0);
     else
      return A64_ERR_INTERNAL;
     if (op->condition==6)
      index=(uint64_t)(int64_t)(int32_t)(uint32_t)index;
     index <<= op->shift_amount;
     /* AArch64 effective-address addition wraps at 64 bits. */
     address=base+index;
    } else {
     if (op->shift_type>2) return A64_ERR_INTERNAL;
     if (op->shift_type==2) {
      address=base;
      if (!add_signed_address(base,op->immediate,&writeback)) return A64_ERR_MEMORY;
     } else {
      if (!add_signed_address(base,op->immediate,&address)) return A64_ERR_MEMORY;
      writeback=address;
     }
    }
    if (!memory_range(memory,address,op->width,
                      op->opcode==A64_OP_STR,NULL)) return A64_ERR_MEMORY;
    if (op->opcode==A64_OP_LDR_SIGNED) {
     if ((op->width!=1 && op->width!=2 && op->width!=4) ||
         (op->result_width!=32 && op->result_width!=64) ||
         (op->width==4 && op->result_width==32))
      return A64_ERR_INTERNAL;
     if (!memory_read_value(memory,address,op->width,&result))
      return A64_ERR_MEMORY;
     if (op->width==1) result=(uint64_t)(int64_t)(int8_t)result;
     else if (op->width==2) result=(uint64_t)(int64_t)(int16_t)result;
     else result=(uint64_t)(int64_t)(int32_t)result;
     write_gpr(state,op->rd,op->result_width,0,result);
    } else if (op->opcode==A64_OP_LDR) {
     if (!memory_read_value(memory,address,op->width,&result))
      return A64_ERR_MEMORY;
     write_gpr(state,op->rd,op->width==8?64:32,0,result);
    } else {
     result=read_gpr(state,op->rd,op->width==8?64:32,0);
     if (!memory_write_value(memory,address,op->width,result))
      return A64_ERR_MEMORY;
    }
    if (op->shift_type==1 || op->shift_type==2)
     write_gpr(state,op->rn,64,1,writeback);
    break;
   }
   case A64_OP_LDP:
   case A64_OP_STP: {
    uint64_t base=read_gpr(state,op->rn,64,1), address, writeback;
    uint64_t first_value=0, second_value=0;
    int64_t displacement=(int64_t)op->immediate;
    if ((op->width!=4 && op->width!=8) || op->shift_type>2)
     return A64_ERR_INTERNAL;
    if (op->shift_type==2) {
     address=base;
     if (displacement>=0) {
      if (base>UINT64_MAX-(uint64_t)displacement) return A64_ERR_MEMORY;
      writeback=base+(uint64_t)displacement;
     } else {
      uint64_t magnitude=(uint64_t)(-(displacement+1))+1u;
      if (base<magnitude) return A64_ERR_MEMORY;
      writeback=base-magnitude;
     }
    } else {
     if (displacement>=0) {
      if (base>UINT64_MAX-(uint64_t)displacement) return A64_ERR_MEMORY;
      address=base+(uint64_t)displacement;
     } else {
      uint64_t magnitude=(uint64_t)(-(displacement+1))+1u;
      if (base<magnitude) return A64_ERR_MEMORY;
      address=base-magnitude;
     }
     writeback=address;
    }
    if (!memory_range(memory,address,(size_t)(op->width*2u),
                      op->opcode==A64_OP_STP,NULL))
     return A64_ERR_MEMORY;
    if (op->opcode==A64_OP_LDP) {
     if (!memory_read_value(memory,address,op->width,&first_value) ||
         address > UINT64_MAX - op->width ||
         !memory_read_value(memory,address+op->width,op->width,&second_value))
      return A64_ERR_MEMORY;
     write_gpr(state,op->rd,op->width==8?64:32,0,first_value);
     write_gpr(state,op->rm,op->width==8?64:32,0,second_value);
    } else {
     first_value=read_gpr(state,op->rd,op->width==8?64:32,0);
     second_value=read_gpr(state,op->rm,op->width==8?64:32,0);
     if (!memory_write_value(memory,address,op->width,first_value) ||
         address > UINT64_MAX - op->width ||
         !memory_write_value(memory,address+op->width,op->width,second_value))
      return A64_ERR_MEMORY;
    }
    if (op->shift_type!=0)
     write_gpr(state,op->rn,64,1,writeback);
    break;
   }
   case A64_OP_CBZ:
   case A64_OP_CBNZ:
    if (op->shift_type==0) {
     left=read_gpr(state,op->rn,op->width,0);
    } else if (op->shift_type==1 && op->shift_amount<op->width) {
     left=(read_gpr(state,op->rn,op->width,0)>>op->shift_amount)&1u;
    } else {
     return A64_ERR_INTERNAL;
    }
    if ((op->opcode==A64_OP_CBZ && left==0) ||
        (op->opcode==A64_OP_CBNZ && left!=0))
     state->pc=op->immediate;
    return 1;
   case A64_OP_B_COND:
    if (condition_holds(state->nzcv,op->condition)) state->pc=op->immediate;
    return 1;
   case A64_OP_B: state->pc=op->immediate; return 1;
   case A64_OP_BL: state->x[30]=op->pc+4; state->pc=op->immediate; return 1;
   case A64_OP_BR: state->pc=read_gpr(state,op->rn,64,0); return 1;
   case A64_OP_BLR:
    state->x[30]=op->pc+4;
    state->pc=read_gpr(state,op->rn,64,0);
    return 1;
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
  "AND","ORR","EOR","LDR","STR","CBZ","CBNZ","B","BL","RET",
  "ADDS_IMM","SUBS_IMM","ADDS_REG","SUBS_REG","B_COND",
  "ADR","ADRP","MOVN","LDP","STP","LDR_LITERAL","BR","BLR","LDR_SIGNED",
  "AND_IMM","ORR_IMM","EOR_IMM","ANDS_IMM","SBFM","BFM","UBFM","MADD","MSUB","LSLV","LSRV","ASRV","RORV","CSEL","ADC","SBC","ADCS","SBCS"
 };
 if ((unsigned)opcode>=A64_SUPPORTED_OP_COUNT) return "INVALID";
 return names[(unsigned)opcode];
}
