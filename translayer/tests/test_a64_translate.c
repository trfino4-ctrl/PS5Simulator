#include "a64_translate.h"
#include <stdio.h>
#include <string.h>
static int failures=0;
#define CHECK(c,m) do { if(!(c)){fprintf(stderr,"FAIL: %s (line %d)\n",m,__LINE__);++failures;} } while(0)
static void put32(uint8_t *p,uint32_t w){p[0]=(uint8_t)w;p[1]=(uint8_t)(w>>8);p[2]=(uint8_t)(w>>16);p[3]=(uint8_t)(w>>24);}
static A64Status translate_words(const uint32_t *words,size_t count,uint64_t pc,A64Block *block){
 uint8_t bytes[A64_MAX_BLOCK_OPS*4];size_t i;
 for(i=0;i<count;++i)put32(bytes+i*4,words[i]);
 return a64_translate_block(bytes,count*4,pc,block);
}
static void test_tpidr_el0_system_registers(void){
 const uint32_t code[]={UINT32_C(0xd51bd041),UINT32_C(0xd53bd040),
                        UINT32_C(0xd53bd05f),UINT32_C(0xd51bd05f)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=UINT64_C(0x123456789abcdef0);
 CHECK(translate_words(code,4,UINT64_C(0x2900),&block)==A64_OK,
       "MRS/MSR TPIDR_EL0 encodings translate");
 CHECK(block.count==4 && block.ops[0].opcode==A64_OP_MSR_TPIDR_EL0 &&
       block.ops[1].opcode==A64_OP_MRS_TPIDR_EL0,
       "TPIDR_EL0 access directions and instruction count decode correctly");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "TPIDR_EL0 accesses execute in the interpreter");
 CHECK(cpu.x[0]==UINT64_C(0x123456789abcdef0),
       "MRS reads the value previously written by MSR");
 CHECK(cpu.tpidr_el0==0,
       "MSR from XZR writes zero and MRS to XZR discards its result");
}
static void test_add_sub_and_w_zero_extension(void){
 const uint32_t code[]={UINT32_C(0x91001420),UINT32_C(0xd1000c04),UINT32_C(0x11001c62)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=10;cpu.x[3]=UINT64_C(0xffffffff00000001);
 CHECK(translate_words(code,3,0x1000,&block)==A64_OK,"ADD/SUB immediate translates");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,"ADD/SUB immediate executes");
 CHECK(cpu.x[0]==15,"ADD X0, X1, #5");
 CHECK(cpu.x[4]==12,"SUB X4, X0, #3");
 CHECK(cpu.x[2]==8,"ADD W2, W3, #7 reads low W bits");
}
static void test_movz_movk(void){
 const uint32_t code[]={UINT32_C(0xd2a24685),UINT32_C(0xf28acf05)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(code,2,0x2000,&block)==A64_OK,"MOVZ/MOVK translates");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,"MOVZ/MOVK executes");
 CHECK(cpu.x[5]==UINT64_C(0x12345678),"MOVK replaces selected 16-bit lane");
}
static void test_madd_msub(void){
 const uint32_t code[]={
  UINT32_C(0x9b020c20), /* MADD X0,X1,X2,X3 */
  UINT32_C(0x9b069ca4), /* MSUB X4,X5,X6,X7 */
  UINT32_C(0x1b0a2d28)  /* MADD W8,W9,W10,W11 */
 };
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=7;cpu.x[2]=9;cpu.x[3]=5;
 cpu.x[5]=5;cpu.x[6]=6;cpu.x[7]=50;
 cpu.x[9]=UINT32_C(0xfffffffe);cpu.x[10]=3;cpu.x[11]=5;
 CHECK(translate_words(code,3,UINT64_C(0x2400),&block)==A64_OK,
       "MADD/MSUB encodings translate");
 CHECK(block.count==3 && block.ops[0].opcode==A64_OP_MADD &&
       block.ops[0].condition==3 && block.ops[1].opcode==A64_OP_MSUB &&
       block.ops[1].condition==7 && block.ops[2].width==32,
       "MADD/MSUB source registers and widths decode correctly");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "MADD/MSUB interpreter executes");
 CHECK(cpu.x[0]==68,"MADD X computes accumulator plus product");
 CHECK(cpu.x[4]==20,"MSUB X subtracts product from accumulator");
 CHECK(cpu.x[8]==UINT64_C(0xffffffff),
       "MADD W wraps at 32 bits and zero-extends its result");
}
static void test_variable_shifts(void){
 const uint32_t code[]={
  UINT32_C(0x9ac22020), /* LSLV X0,X1,X2 */
  UINT32_C(0x9ac52483), /* LSRV X3,X4,X5 */
  UINT32_C(0x1ac828e6), /* ASRV W6,W7,W8 */
  UINT32_C(0x1acb2d49)  /* RORV W9,W10,W11 */
 };
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=UINT64_C(0x0123456789abcdef);cpu.x[2]=4;
 cpu.x[4]=UINT64_C(0x8000000000000000);cpu.x[5]=1;
 cpu.x[7]=UINT32_C(0x80000000);cpu.x[8]=4;
 cpu.x[10]=UINT32_C(0x80000001);cpu.x[11]=33;
 CHECK(translate_words(code,4,UINT64_C(0x2600),&block)==A64_OK,
       "LSLV/LSRV/ASRV/RORV encodings translate");
 CHECK(block.count==4 && block.ops[0].opcode==A64_OP_LSLV &&
       block.ops[1].opcode==A64_OP_LSRV && block.ops[2].opcode==A64_OP_ASRV &&
       block.ops[3].opcode==A64_OP_RORV,
       "variable shift opcodes decode correctly");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "variable shifts execute in the interpreter");
 CHECK(cpu.x[0]==UINT64_C(0x123456789abcdef0),"LSLV shifts 64-bit input left");
 CHECK(cpu.x[3]==UINT64_C(0x4000000000000000),"LSRV shifts 64-bit input right");
 CHECK(cpu.x[6]==UINT64_C(0xf8000000),"ASRV preserves the 32-bit sign");
 CHECK(cpu.x[9]==UINT64_C(0xc0000000),
       "RORV masks 32-bit shift count and rotates right");
}
static void test_csel_family(void){
 const uint32_t code[]={
  UINT32_C(0x9a820020), /* CSEL X0,X1,X2,EQ */
  UINT32_C(0x1a851483), /* CSINC W3,W4,W5,NE */
  UINT32_C(0xda8840e6), /* CSINV X6,X7,X8,MI */
  UINT32_C(0x5a8ba549)  /* CSNEG W9,W10,W11,GE */
 };
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=11;cpu.x[2]=22;
 cpu.x[4]=31;cpu.x[5]=40;
 cpu.x[7]=UINT64_C(0x123456789abcdef0);cpu.x[8]=UINT64_C(0x0f0f0f0f0f0f0f0f);
 cpu.x[10]=8;cpu.x[11]=5;
 cpu.nzcv=UINT32_C(0x80000000); /* N=1, Z=0, C=0, V=0 */
 CHECK(translate_words(code,4,UINT64_C(0x2700),&block)==A64_OK,
       "CSEL/CSINC/CSINV/CSNEG encodings translate");
 CHECK(block.count==4 && block.ops[0].opcode==A64_OP_CSEL &&
       block.ops[0].shift_type==0 && block.ops[1].shift_type==1 &&
       block.ops[2].shift_type==2 && block.ops[3].shift_type==3,
       "CSEL family variants decode from op/o2 bits");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "CSEL family executes in the interpreter");
 CHECK(cpu.x[0]==22,"CSEL takes Xm when EQ is false");
 CHECK(cpu.x[3]==31,"CSINC takes Xn when NE is true");
 CHECK(cpu.x[6]==UINT64_C(0x123456789abcdef0),
       "CSINV takes Xn when MI is true");
 CHECK(cpu.x[9]==UINT64_C(0xfffffffb),
       "CSNEG negates Wm when GE is false");

 memset(&cpu,0,sizeof(cpu));cpu.x[1]=11;cpu.x[2]=22;
 cpu.x[4]=31;cpu.x[5]=40;
 cpu.nzcv=UINT32_C(0x40000000); /* Z=1 => EQ true */
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "CSEL family takes true predicates");
 CHECK(cpu.x[0]==11,"CSEL takes Xn when EQ is true");
 CHECK(cpu.x[3]==41,"CSINC uses Xm+1 when NE is false");
 CHECK(cpu.x[3]==41,"CSINC uses Xm+1 when NE is false");
}
static void test_adc_sbc_family(void){
 const uint32_t code[]={
  UINT32_C(0x9a020020), /* ADC X0,X1,X2 */
  UINT32_C(0x3a050083), /* ADCS W3,W4,W5 */
  UINT32_C(0xda0800e6), /* SBC X6,X7,X8 */
  UINT32_C(0x7a0b0149)  /* SBCS W9,W10,W11 */
 };
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.nzcv=UINT32_C(0x20000000); /* C=1 */
 cpu.x[1]=5;cpu.x[2]=7;
 cpu.x[4]=UINT32_C(0xffffffff);cpu.x[5]=0;
 cpu.x[7]=10;cpu.x[8]=3;
 cpu.x[10]=0;cpu.x[11]=1;
 CHECK(translate_words(code,4,UINT64_C(0x2800),&block)==A64_OK,
       "ADC/ADCS/SBC/SBCS encodings translate");
 CHECK(block.count==4 && block.ops[0].opcode==A64_OP_ADC &&
       block.ops[1].opcode==A64_OP_ADCS && block.ops[2].opcode==A64_OP_SBC &&
       block.ops[3].opcode==A64_OP_SBCS,
       "carry arithmetic opcodes decode correctly");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "carry arithmetic executes in the interpreter");
 CHECK(cpu.x[0]==13,"ADC consumes the incoming carry bit");
 CHECK(cpu.x[3]==0,"ADCS wraps the 32-bit sum with carry");
 CHECK(cpu.x[6]==7,"SBC subtracts without borrow when C is set");
 CHECK(cpu.x[9]==UINT64_C(0xffffffff),"SBCS subtracts with the expected W result");
 CHECK(cpu.nzcv==UINT32_C(0x80000000),
       "SBCS updates N/Z/C/V using no-borrow carry semantics");

 memset(&cpu,0,sizeof(cpu));cpu.nzcv=0;cpu.x[7]=9;cpu.x[8]=3;
 CHECK(translate_words(code+2,1,UINT64_C(0x2810),&block)==A64_OK,
       "SBC encoding translates for borrow input");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "SBC executes with incoming borrow");
 CHECK(cpu.x[6]==5,"SBC uses C=0 as an incoming borrow");
}
static void test_add_sub_register(void){
 const uint32_t code[]={UINT32_C(0x8b020020),UINT32_C(0xcb020023),
                        UINT32_C(0x0b0604a4)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=15;cpu.x[2]=7;cpu.x[5]=9;cpu.x[6]=3;
 CHECK(translate_words(code,3,0x2800,&block)==A64_OK,
       "ADD/SUB shifted-register translates");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "ADD/SUB shifted-register executes");
 CHECK(cpu.x[0]==22,"ADD X0, X1, X2");
 CHECK(cpu.x[3]==8,"SUB X3, X1, X2");
 CHECK(cpu.x[4]==15,"ADD W4, W5, W6, LSL #1 zero extends");
}
static void test_logical_ops(void){
 const uint32_t code[]={UINT32_C(0x8a020020),UINT32_C(0xaa010003),UINT32_C(0xca010004)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=UINT64_C(0xf0f0);cpu.x[2]=UINT64_C(0x0ff0);
 CHECK(translate_words(code,3,0x3000,&block)==A64_OK,"AND/ORR/EOR translates");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,"AND/ORR/EOR executes");
 CHECK(cpu.x[0]==UINT64_C(0x00f0),"AND result");
 CHECK(cpu.x[3]==UINT64_C(0xf0f0),"ORR result");
 CHECK(cpu.x[4]==UINT64_C(0xf000),"EOR result");
}
static void test_load_store_bounds(void){
 const uint32_t code[]={UINT32_C(0xb9000422),UINT32_C(0xb9400423)};
 A64Block block;A64CpuState cpu;uint8_t bytes[32];A64Memory memory;
 memset(&cpu,0,sizeof(cpu));memset(bytes,0,sizeof(bytes));
 memory.data=bytes;memory.guest_base=UINT64_C(0x4000);memory.size=sizeof(bytes);
 cpu.x[1]=UINT64_C(0x4000);cpu.x[2]=UINT64_C(0xdeadbeef);
 CHECK(translate_words(code,2,0x5000,&block)==A64_OK,"STR/LDR translates");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,"STR/LDR executes");
 CHECK(cpu.x[3]==UINT64_C(0xdeadbeef),"LDR reads value stored by STR");
 cpu.x[1]=UINT64_C(0x401c);cpu.x[2]=0x1234;
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_ERR_MEMORY,"out-of-range access rejected");
}
static void test_branch_link_and_return(void){
 const uint32_t branch[]={UINT32_C(0x94000002)};
 const uint32_t ret[]={UINT32_C(0xd65f03c0)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(branch,1,0x6000,&block)==A64_OK,"BL translates");
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"BL exits the block");
 CHECK(cpu.pc==0x6008,"BL computes PC-relative target");
 CHECK(cpu.x[30]==0x6004,"BL writes link register");
 CHECK(translate_words(ret,1,0x7000,&block)==A64_OK,"RET translates");
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"RET exits the block");
 CHECK(cpu.pc==0x6004,"RET uses X30");
}
static void test_cbz_cbnz(void){
 const uint32_t cbz[]={UINT32_C(0xb4000040)};
 const uint32_t cbnz[]={UINT32_C(0x35ffffe1)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(cbz,1,0x8000,&block)==A64_OK,"CBZ translates");
 CHECK(block.terminal==1,"CBZ ends translated block");
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"CBZ exits block");
 CHECK(cpu.pc==0x8008,"CBZ takes zero branch");
 memset(&cpu,0,sizeof(cpu));cpu.x[1]=7;
 CHECK(translate_words(cbnz,1,0x9000,&block)==A64_OK,"CBNZ translates");
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"CBNZ exits block");
 CHECK(cpu.pc==0x8ffc,"CBNZ sign-extends backward branch");
}
static void test_tbz_tbnz(void){
 const uint32_t tbz[]={UINT32_C(0x36280040)}; /* TBZ W0,#5, PC+8 */
 const uint32_t tbnz[]={UINT32_C(0xb747ffe1)}; /* TBNZ X1,#40, PC-4 */
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(tbz,1,0xa000,&block)==A64_OK,"TBZ X,#5 translates");
 CHECK(block.terminal==1 && block.ops[0].opcode==A64_OP_CBZ,
       "TBZ is represented as a terminal zero-bit branch");
 CHECK(block.ops[0].shift_type==1 && block.ops[0].shift_amount==5 &&
       block.ops[0].width==32,"TBZ bit index and W width decode correctly");
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"TBZ executes");
 CHECK(cpu.pc==0xa008,"TBZ takes the branch when selected bit is zero");
 memset(&cpu,0,sizeof(cpu));cpu.x[0]=UINT64_C(1)<<5;
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"not-taken TBZ exits block");
 CHECK(cpu.pc==0xa004,"TBZ falls through when selected bit is one");

 memset(&cpu,0,sizeof(cpu));cpu.x[1]=UINT64_C(1)<<40;
 CHECK(translate_words(tbnz,1,0xb000,&block)==A64_OK,"TBNZ X,#40 translates");
 CHECK(block.ops[0].opcode==A64_OP_CBNZ && block.ops[0].shift_amount==40,
       "TBNZ high X-register bit index decodes correctly");
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"TBNZ executes");
 CHECK(cpu.pc==0xaffc,"TBNZ takes signed backward imm14 branch when bit is one");
 memset(&cpu,0,sizeof(cpu));
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"not-taken TBNZ exits block");
 CHECK(cpu.pc==0xb004,"TBNZ falls through when selected bit is zero");
}
static void test_adds_and_conditional_branch(void){
 const uint32_t add_branch[]={UINT32_C(0xb1000420),UINT32_C(0x54000040)};
 const uint32_t sub_branch[]={UINT32_C(0xf1000420),UINT32_C(0x54000044)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=UINT64_MAX;
 CHECK(translate_words(add_branch,2,0xa000,&block)==A64_OK,
       "ADDS immediate and B.EQ translate");
 CHECK(block.count==2 && block.terminal==1,"B.cond terminates the translated block");
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"ADDS/B.EQ executes");
 CHECK(cpu.x[0]==0,"ADDS writes the zero result");
 CHECK(cpu.nzcv==UINT32_C(0x60000000),"ADDS sets Z and C for unsigned wraparound");
 CHECK(cpu.pc==UINT64_C(0xa00c),"B.EQ uses the conditional PC-relative target");
 memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(sub_branch,2,0xb000,&block)==A64_OK,
       "SUBS immediate and B.MI translate");
 CHECK(a64_execute_block(&block,&cpu,NULL)==1,"SUBS/B.MI executes");
 CHECK(cpu.x[0]==UINT64_MAX,"SUBS wraps a 64-bit underflow");
 CHECK(cpu.nzcv==UINT32_C(0x80000000),"SUBS sets N and clears C on borrow");
 CHECK(cpu.pc==UINT64_C(0xb00c),"B.MI takes the negative-result branch");
}
static void test_pc_relative_addresses_and_movn(void){
 const uint32_t code[]={UINT32_C(0x10000100),UINT32_C(0xf0000001),
                        UINT32_C(0x92824682)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(code,3,UINT64_C(0x12345008),&block)==A64_OK,
       "ADR ADRP and MOVN encodings translate");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "ADR ADRP and MOVN execute");
 CHECK(cpu.x[0]==UINT64_C(0x12345028),"ADR adds signed byte offset to PC");
 CHECK(cpu.x[1]==UINT64_C(0x12348000),"ADRP uses page-aligned PC and page offset");
 CHECK(cpu.x[2]==UINT64_C(0xffffffffffffedcb),"MOVN inverts the selected 16-bit lane");
}
static void put64(uint8_t *p,uint64_t value){
 size_t i;for(i=0;i<8;++i)p[i]=(uint8_t)(value>>(i*8u));
}
static uint64_t get64(const uint8_t *p){
 uint64_t value=0;size_t i;for(i=0;i<8;++i)value|=(uint64_t)p[i]<<(i*8u);
 return value;
}
static void test_ldp_stp_pairs(void){
 const uint32_t ldp_offset[]={UINT32_C(0xa9410440)};
 const uint32_t stp_pre[]={UINT32_C(0xa9bf10a3)};
 const uint32_t ldp_post_w[]={UINT32_C(0x28c11d06)};
 A64Block block;A64CpuState cpu;uint8_t bytes[64];A64Memory memory;
 memset(bytes,0,sizeof(bytes));
 memory.data=bytes;memory.guest_base=UINT64_C(0x4000);memory.size=sizeof(bytes);
 put64(bytes+16,UINT64_C(0x1122334455667788));
 put64(bytes+24,UINT64_C(0x8877665544332211));
 memset(&cpu,0,sizeof(cpu));cpu.x[2]=UINT64_C(0x4000);
 CHECK(translate_words(ldp_offset,1,0x6000,&block)==A64_OK,"LDP X offset translates");
 CHECK(block.ops[0].opcode==A64_OP_LDP && block.ops[0].width==8,
       "LDP X pair metadata is preserved");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,"LDP X offset executes");
 CHECK(cpu.x[0]==UINT64_C(0x1122334455667788) &&
       cpu.x[1]==UINT64_C(0x8877665544332211),"LDP X loads both registers");

 memset(&cpu,0,sizeof(cpu));cpu.x[3]=UINT64_C(0xaabbccddeeff0011);
 cpu.x[4]=UINT64_C(0x1020304050607080);cpu.x[5]=UINT64_C(0x4020);
 CHECK(translate_words(stp_pre,1,0x6100,&block)==A64_OK,"STP X pre-index translates");
 CHECK(block.ops[0].shift_type==1,"STP pre-index mode is recorded");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,"STP X pre-index executes");
 CHECK(cpu.x[5]==UINT64_C(0x4010),"STP pre-index writes back signed address");
 CHECK(get64(bytes+16)==UINT64_C(0xaabbccddeeff0011) &&
       get64(bytes+24)==UINT64_C(0x1020304050607080),"STP writes both values");

 memset(&cpu,0,sizeof(cpu));cpu.x[8]=UINT64_C(0x4000);
 put32(bytes,UINT32_C(0x12345678));put32(bytes+4,UINT32_C(0xabcdef01));
 CHECK(translate_words(ldp_post_w,1,0x6200,&block)==A64_OK,"LDP W post-index translates");
 CHECK(block.ops[0].shift_type==2 && block.ops[0].width==4,
       "LDP W post-index metadata is preserved");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,"LDP W post-index executes");
 CHECK(cpu.x[6]==UINT64_C(0x12345678) && cpu.x[7]==UINT64_C(0xabcdef01),
       "LDP W zero-extends both loaded registers");
 CHECK(cpu.x[8]==UINT64_C(0x4008),"LDP post-index updates base after loading");
}
static void test_single_load_store_indexed(void){
 const uint32_t ldr_pre[]={UINT32_C(0xf85f8c20)}; /* LDR X0,[X1,#-8]! */
 const uint32_t str_post[]={UINT32_C(0xf81f8462)}; /* STR X2,[X3],#-8 */
 const uint32_t ldur_w[]={UINT32_C(0xb85fc0a4)}; /* LDUR W4,[X5,#-4] */
 A64Block block;A64CpuState cpu;uint8_t bytes[64];A64Memory memory;
 memset(bytes,0,sizeof(bytes));
 memory.data=bytes;memory.guest_base=UINT64_C(0x4000);memory.size=sizeof(bytes);
 put64(bytes+24,UINT64_C(0x123456789abcdef0));
 memset(&cpu,0,sizeof(cpu));cpu.x[1]=UINT64_C(0x4020);
 CHECK(translate_words(ldr_pre,1,0x6400,&block)==A64_OK,"LDR pre-index translates");
 CHECK(block.ops[0].shift_type==1 && (int64_t)block.ops[0].immediate==-8,
       "LDR pre-index signed immediate is preserved");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,"LDR pre-index executes");
 CHECK(cpu.x[0]==UINT64_C(0x123456789abcdef0) &&
       cpu.x[1]==UINT64_C(0x4018),"LDR pre-index loads and writes back");

 memset(&cpu,0,sizeof(cpu));cpu.x[2]=UINT64_C(0xfeedfacecafebeef);
 cpu.x[3]=UINT64_C(0x4028);
 CHECK(translate_words(str_post,1,0x6410,&block)==A64_OK,"STR post-index translates");
 CHECK(block.ops[0].shift_type==2 && (int64_t)block.ops[0].immediate==-8,
       "STR post-index signed immediate is preserved");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,"STR post-index executes");
 CHECK(get64(bytes+40)==UINT64_C(0xfeedfacecafebeef) &&
       cpu.x[3]==UINT64_C(0x4020),"STR post-index stores and updates base");

 put32(bytes+28,UINT32_C(0xa1b2c3d4));
 memset(&cpu,0,sizeof(cpu));cpu.x[5]=UINT64_C(0x4020);
 CHECK(translate_words(ldur_w,1,0x6420,&block)==A64_OK,"LDUR W signed offset translates");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,"LDUR W signed offset executes");
 CHECK(cpu.x[4]==UINT64_C(0xa1b2c3d4),"LDUR W reads at negative byte offset");
}
static void test_literal_load_and_indirect_branches(void){
 const uint32_t ldr_x[]={UINT32_C(0x58000040)};       /* LDR X0, PC+8 */
 const uint32_t ldr_w_back[]={UINT32_C(0x18ffffe1)};  /* LDR W1, PC-4 */
 const uint32_t ldrsw[]={UINT32_C(0x98000022)};       /* LDRSW X2, PC+4 */
 const uint32_t br[]={UINT32_C(0xd61f0060)};          /* BR X3 */
 const uint32_t blr[]={UINT32_C(0xd63f0080)};         /* BLR X4 */
 A64Block block;A64CpuState cpu;uint8_t bytes[64];A64Memory memory;
 memset(bytes,0,sizeof(bytes));
 memory.data=bytes;memory.guest_base=UINT64_C(0x6000);memory.size=sizeof(bytes);
 put64(bytes+8,UINT64_C(0x1122334455667788));
 put32(bytes+28,UINT32_C(0x89abcdef));
 put32(bytes+44,UINT32_C(0x80000001));

 memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(ldr_x,1,UINT64_C(0x6000),&block)==A64_OK,
       "LDR X literal encoding translates");
 CHECK(block.ops[0].opcode==A64_OP_LDR_LITERAL && block.ops[0].immediate==UINT64_C(0x6008),
       "LDR X literal computes PC-relative address");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,
       "LDR X literal interpreter executes");
 CHECK(cpu.x[0]==UINT64_C(0x1122334455667788),"LDR X literal loads 64-bit value");

 memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(ldr_w_back,1,UINT64_C(0x6020),&block)==A64_OK,
       "LDR W backward literal translates");
 CHECK(block.ops[0].immediate==UINT64_C(0x601c),"LDR W sign-extends negative literal offset");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,
       "LDR W backward literal executes");
 CHECK(cpu.x[1]==UINT64_C(0x89abcdef),"LDR W literal zero-extends loaded word");

 memset(&cpu,0,sizeof(cpu));
 CHECK(translate_words(ldrsw,1,UINT64_C(0x6028),&block)==A64_OK,
       "LDRSW literal translates");
 CHECK(block.ops[0].width==4 && block.ops[0].shift_type==1,
       "LDRSW literal sign-extension mode is recorded");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,
       "LDRSW literal executes");
 CHECK(cpu.x[2]==UINT64_C(0xffffffff80000001),"LDRSW literal sign-extends to X register");

 memset(&cpu,0,sizeof(cpu));cpu.x[3]=UINT64_C(0x123456789abcdef0);
 CHECK(translate_words(br,1,UINT64_C(0x7000),&block)==A64_OK,
       "BR Xn instruction translates");
 CHECK(block.terminal==1 && a64_execute_block(&block,&cpu,NULL)==1,
       "BR Xn terminates interpreter block");
 CHECK(cpu.pc==UINT64_C(0x123456789abcdef0),"BR Xn uses register target");

 memset(&cpu,0,sizeof(cpu));cpu.x[4]=UINT64_C(0xabcdef0123456789);
 CHECK(translate_words(blr,1,UINT64_C(0x7100),&block)==A64_OK,
       "BLR Xn instruction translates");
 CHECK(block.terminal==1 && a64_execute_block(&block,&cpu,NULL)==1,
       "BLR Xn terminates interpreter block");
 CHECK(cpu.pc==UINT64_C(0xabcdef0123456789) && cpu.x[30]==UINT64_C(0x7104),
       "BLR Xn branches and writes X30 link address");
}
static void test_register_offset_load_store(void){
 const uint32_t code[]={
  UINT32_C(0xf8626820), /* LDR X0,[X1,X2] UXTX */
  UINT32_C(0xf8657883), /* LDR X3,[X4,X5,LSL #3] */
  UINT32_C(0xb86858e6), /* LDR W6,[X7,W8,UXTW #2] */
  UINT32_C(0xf86bd949), /* LDR X9,[X10,W11,SXTW #3] */
  UINT32_C(0xf82e69ac), /* STR X12,[X13,X14] */
  UINT32_C(0xf871fa0f)  /* LDR X15,[X16,X17,SXTX #3] */
 };
 A64Block block;A64CpuState cpu;uint8_t bytes[128];A64Memory memory;
 memset(bytes,0,sizeof(bytes));
 memory.data=bytes;memory.guest_base=UINT64_C(0x4000);memory.size=sizeof(bytes);
 put64(bytes+8,UINT64_C(0x1111222233334444));
 put64(bytes+32,UINT64_C(0x2222333344445555));
 put32(bytes+60,UINT32_C(0xaabbccdd));
 put64(bytes+48,UINT64_C(0x3333444455556666));
 put64(bytes+104,UINT64_C(0x5555666677778888));
 memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=UINT64_C(0x4000);cpu.x[2]=8;
 cpu.x[4]=UINT64_C(0x4010);cpu.x[5]=2;
 cpu.x[7]=UINT64_C(0x4030);cpu.x[8]=3;
 cpu.x[10]=UINT64_C(0x4040);cpu.x[11]=UINT64_C(0xfffffffe);
 cpu.x[12]=UINT64_C(0x4444555566667777);
 cpu.x[13]=UINT64_C(0x4050);cpu.x[14]=8;
 cpu.x[16]=UINT64_C(0x4070);cpu.x[17]=UINT64_MAX;
 CHECK(translate_words(code,6,UINT64_C(0x8000),&block)==A64_OK,
       "register-offset LDR/STR encodings translate");
 CHECK(block.count==6,"register-offset block retains every operation");
 CHECK(block.ops[0].shift_type==3 && block.ops[0].condition==3,
       "UXTX register offset metadata is preserved");
 CHECK(block.ops[1].shift_amount==3 && block.ops[1].condition==3,
       "LSL-scaled register offset metadata is preserved");
 CHECK(block.ops[2].shift_amount==2 && block.ops[2].condition==2,
       "UXTW register offset metadata is preserved");
 CHECK(block.ops[3].shift_amount==3 && block.ops[3].condition==6,
       "SXTW register offset metadata is preserved");
 CHECK(block.ops[5].shift_amount==3 && block.ops[5].condition==7,
       "SXTX register offset metadata is preserved");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,
       "register-offset LDR/STR block executes");
 CHECK(cpu.x[0]==UINT64_C(0x1111222233334444),
       "UXTX offset load reads the base plus X index");
 CHECK(cpu.x[3]==UINT64_C(0x2222333344445555),
       "LSL-scaled offset load scales the X index");
 CHECK(cpu.x[6]==UINT64_C(0xaabbccdd),
       "UXTW scaled offset load zero-extends the W index");
 CHECK(cpu.x[9]==UINT64_C(0x3333444455556666),
       "SXTW scaled offset load sign-extends the W index");
 CHECK(get64(bytes+88)==UINT64_C(0x4444555566667777),
       "register-offset STR writes to base plus X index");
 CHECK(cpu.x[15]==UINT64_C(0x5555666677778888),
       "SXTX scaled offset load sign-extends the X index");

 memset(&cpu,0,sizeof(cpu));cpu.x[1]=UINT64_C(0x4078);cpu.x[2]=8;
 CHECK(translate_words(code,1,UINT64_C(0x8100),&block)==A64_OK,
       "register-offset out-of-range load translates");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_ERR_MEMORY,
       "register-offset out-of-range load is rejected");
}
static void test_signed_narrow_loads(void){
 const uint32_t code[]={
  UINT32_C(0x39802020), /* LDRSB X0,[X1,#8] */
  UINT32_C(0x39c01062), /* LDRSB W2,[X3,#4] */
  UINT32_C(0x79800ca4), /* LDRSH X4,[X5,#6] */
  UINT32_C(0x79c004e6), /* LDRSH W6,[X7,#2] */
  UINT32_C(0xb9800d28), /* LDRSW X8,[X9,#12] */
  UINT32_C(0x38ace96a), /* LDRSB X10,[X11,X12,SXTX] */
  UINT32_C(0x78ef69cd), /* LDRSH W13,[X14,X15] */
  UINT32_C(0xb8b27a30), /* LDRSW X16,[X17,X18,LSL #2] */
  UINT32_C(0x389ff293), /* LDURSB X19,[X20,#-1] */
  UINT32_C(0x78802ed5), /* LDRSH X21,[X22,#2]! */
  UINT32_C(0xb8804717)  /* LDRSW X23,[X24],#4 */
 };
 A64Block block;A64CpuState cpu;uint8_t bytes[256];A64Memory memory;
 memset(bytes,0,sizeof(bytes));
 memory.data=bytes;memory.guest_base=UINT64_C(0x5000);memory.size=sizeof(bytes);
 bytes[8]=0x80;bytes[20]=0xfe;
 put32(bytes+38,UINT32_C(0x00008001));
 put32(bytes+50,UINT32_C(0x00008002));
 put32(bytes+76,UINT32_C(0x80000001));
 bytes[96]=0x7f;
 put32(bytes+114,UINT32_C(0x0000fffe));
 put32(bytes+128,UINT32_C(0x80000007));
 bytes[152]=0x80;
 put32(bytes+164,UINT32_C(0x00008005));
 put32(bytes+184,UINT32_C(0x80000009));

 memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=UINT64_C(0x5000);
 cpu.x[3]=UINT64_C(0x5010);
 cpu.x[5]=UINT64_C(0x5020);
 cpu.x[7]=UINT64_C(0x5030);
 cpu.x[9]=UINT64_C(0x5040);
 cpu.x[11]=UINT64_C(0x5090);cpu.x[12]=8;
 cpu.x[14]=UINT64_C(0x50a0);cpu.x[15]=4;
 cpu.x[17]=UINT64_C(0x50b0);cpu.x[18]=2;
 cpu.x[20]=UINT64_C(0x5061);
 cpu.x[22]=UINT64_C(0x5070);
 cpu.x[24]=UINT64_C(0x5080);

 CHECK(translate_words(code,11,UINT64_C(0x9000),&block)==A64_OK,
       "LDRSB/LDRSH/LDRSW instructions translate");
 CHECK(block.count==11,"signed narrow-load block keeps all addressing forms");
 CHECK(block.ops[0].opcode==A64_OP_LDR_SIGNED &&
       block.ops[0].width==1 && block.ops[0].result_width==64,
       "LDRSB X metadata records byte source and X destination");
 CHECK(block.ops[1].result_width==32,
       "LDRSB W metadata records W destination");
 CHECK(block.ops[4].width==4 && block.ops[4].result_width==64,
       "LDRSW metadata records signed 32-to-64-bit load");
 CHECK(block.ops[8].shift_type==0 &&
       (int64_t)block.ops[8].immediate==-1,
       "LDURSB retains negative unscaled offset");
 CHECK(block.ops[9].shift_type==1 && block.ops[10].shift_type==2,
       "signed pre-index and post-index modes are decoded");
 CHECK(a64_execute_block(&block,&cpu,&memory)==A64_OK,
       "signed narrow-load interpreter executes");
 CHECK(cpu.x[0]==UINT64_C(0xffffffffffffff80),
       "LDRSB X sign-extends byte to 64 bits");
 CHECK(cpu.x[2]==UINT64_C(0x00000000fffffffe),
       "LDRSB W sign-extends byte to 32 bits then zero-extends W");
 CHECK(cpu.x[4]==UINT64_C(0xffffffffffff8001),
       "LDRSH X sign-extends halfword to 64 bits");
 CHECK(cpu.x[6]==UINT64_C(0x00000000ffff8002),
       "LDRSH W sign-extends halfword to 32 bits");
 CHECK(cpu.x[8]==UINT64_C(0xffffffff80000001),
       "LDRSW X sign-extends word to 64 bits");
 CHECK(cpu.x[10]==UINT64_C(0xffffffffffffff80),
       "register-offset LDRSB sign-extends with SXTX index");
 CHECK(cpu.x[13]==UINT64_C(0x00000000ffff8005),
       "register-offset LDRSH W sign-extends to W width");
 CHECK(cpu.x[16]==UINT64_C(0xffffffff80000009),
       "register-offset LDRSW scales index and sign-extends");
 CHECK(cpu.x[19]==UINT64_C(0x7f),
       "LDURSB reads through negative unscaled displacement");
 CHECK(cpu.x[21]==UINT64_C(0xfffffffffffffffe) &&
       cpu.x[22]==UINT64_C(0x5072),
       "pre-index LDRSH sign-extends and writes back base");
 CHECK(cpu.x[23]==UINT64_C(0xffffffff80000007) &&
       cpu.x[24]==UINT64_C(0x5084),
       "post-index LDRSW sign-extends and writes back base");

 {
  const uint32_t invalid[]={UINT32_C(0xb9c00d28)}; /* reserved LDRSW W form */
  CHECK(translate_words(invalid,1,UINT64_C(0xa000),&block)==A64_ERR_UNSUPPORTED,
        "reserved signed-load destination width is rejected");
 }
}
static void test_logical_immediates(void){
 const uint32_t code[]={
  UINT32_C(0x92089c20), /* AND X0,X1,#0xff00ff00ff00ff00 */
  UINT32_C(0x32009c62), /* ORR W2,W3,#0x00ff00ff */
  UINT32_C(0xd201f0a4), /* EOR X4,X5,#0xaaaaaaaaaaaaaaaa */
  UINT32_C(0xf24104e6), /* ANDS X6,X7,#0x8000000000000001 */
  UINT32_C(0x72001928), /* ANDS W8,W9,#0x7f */
  UINT32_C(0x92003d6a), /* AND X10,X11,#0x0000ffff0000ffff */
  UINT32_C(0xb2103dac)  /* ORR X12,X13,#0xffff0000ffff0000 */
 };
 const uint32_t invalid[]={UINT32_C(0x9240fc20)};
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=UINT64_MAX;
 cpu.x[3]=UINT64_C(0x1234);
 cpu.x[5]=UINT64_C(0xffff);
 cpu.x[7]=UINT64_MAX;
 cpu.x[9]=UINT64_C(0x100);
 cpu.x[11]=UINT64_MAX;
 cpu.x[13]=UINT64_C(0x1234);
 CHECK(translate_words(code,7,UINT64_C(0xb000),&block)==A64_OK,
       "logical immediate encodings translate");
 CHECK(block.count==7,"logical immediate block keeps every instruction");
 CHECK(block.ops[0].opcode==A64_OP_AND_IMM &&
       block.ops[0].immediate==UINT64_C(0xff00ff00ff00ff00),
       "AND logical bitmask expands exactly");
 CHECK(block.ops[1].opcode==A64_OP_ORR_IMM &&
       block.ops[1].immediate==UINT64_C(0x00ff00ff),
       "ORR W logical bitmask expands exactly");
 CHECK(block.ops[2].opcode==A64_OP_EOR_IMM &&
       block.ops[2].immediate==UINT64_C(0xaaaaaaaaaaaaaaaa),
       "EOR logical bitmask expands exactly");
 CHECK(block.ops[3].opcode==A64_OP_ANDS_IMM && block.ops[3].width==64,
       "ANDS X logical immediate metadata is correct");
 CHECK(block.ops[4].opcode==A64_OP_ANDS_IMM && block.ops[4].width==32,
       "ANDS W logical immediate metadata is correct");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "logical immediate interpreter executes");
 CHECK(cpu.x[0]==UINT64_C(0xff00ff00ff00ff00),
       "AND X applies repeated 16-bit mask");
 CHECK(cpu.x[2]==UINT64_C(0x00ff12ff),
       "ORR W masks result to 32 bits");
 CHECK(cpu.x[4]==UINT64_C(0xaaaaaaaaaaaa5555),
       "EOR X applies rotated bitmask");
 CHECK(cpu.x[6]==UINT64_C(0x8000000000000001),
       "ANDS X writes the bitmask result");
 CHECK(cpu.x[8]==0,"ANDS W writes zero and zero-extends");
 CHECK(cpu.x[10]==UINT64_C(0x0000ffff0000ffff),
       "AND X handles a repeated 32-bit mask");
 CHECK(cpu.x[12]==UINT64_C(0xffff0000ffff1234),
       "ORR X merges a rotated repeated mask");
 CHECK(cpu.nzcv==UINT32_C(0x40000000),
       "ANDS W sets Z and clears N,C,V");

 memset(&cpu,0,sizeof(cpu));cpu.x[1]=UINT64_MAX;cpu.x[7]=UINT64_MAX;
 CHECK(translate_words(&code[3],1,UINT64_C(0xb100),&block)==A64_OK,
       "single ANDS X instruction translates");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "single ANDS X instruction executes");
 CHECK(cpu.x[6]==UINT64_C(0x8000000000000001) &&
       cpu.nzcv==UINT32_C(0x80000000),
       "ANDS X sets N and clears Z,C,V");

 CHECK(translate_words(invalid,1,UINT64_C(0xb200),&block)==A64_ERR_UNSUPPORTED,
       "reserved all-ones logical-immediate encoding is rejected");
}
static void test_bitfield_immediates(void){
 const uint32_t code[]={
  UINT32_C(0xd348fc20), /* UBFM X0,X1,#8,#63: LSR #8 */
  UINT32_C(0x93401c62), /* SBFM X2,X3,#0,#7: SXTB */
  UINT32_C(0xb3781ca4), /* BFM X4,X5,#56,#7: BFI #8,#8 */
  UINT32_C(0x53087cc7), /* UBFM W7,W6,#8,#31: LSR #8 */
  UINT32_C(0x13001d09), /* SBFM W9,W8,#0,#7: SXTB */
  UINT32_C(0x331d114b), /* BFM W11,W10,#29,#4: BFI #3,#5 */
  UINT32_C(0xd378ddcc), /* UBFM X12,X14,#56,#55: LSL #8 */
  UINT32_C(0x9348fdcd)  /* SBFM X13,X14,#8,#63: ASR #8 */
 };
 const uint32_t invalid[]={UINT32_C(0x93001c62)}; /* N does not match SF */
 A64Block block;A64CpuState cpu;memset(&cpu,0,sizeof(cpu));
 cpu.x[1]=UINT64_C(0x8123456789abcdef);
 cpu.x[3]=UINT64_C(0x80);
 cpu.x[4]=UINT64_C(0x1122334455667788);
 cpu.x[5]=UINT64_C(0xaa);
 cpu.x[6]=UINT64_C(0x89abcdef);
 cpu.x[8]=UINT64_C(0x80);
 cpu.x[10]=UINT64_C(0x1b);
 cpu.x[11]=UINT64_C(0xdeadbeef);
 cpu.x[14]=UINT64_C(0x8123456789abcdef);

 CHECK(translate_words(code,8,UINT64_C(0xc000),&block)==A64_OK,
       "SBFM/BFM/UBFM bitfield encodings translate");
 CHECK(block.count==8,"bitfield block retains all instructions");
 CHECK(block.ops[0].opcode==A64_OP_UBFM &&
       block.ops[0].immediate==UINT64_MAX &&
       block.ops[0].immediate2==UINT64_C(0x00ffffffffffffff),
       "UBFM LSR masks are decoded");
 CHECK(block.ops[2].opcode==A64_OP_BFM &&
       block.ops[2].immediate==UINT64_C(0xff00),
       "BFM insertion mask is decoded");
 CHECK(block.ops[6].opcode==A64_OP_UBFM &&
       block.ops[6].immediate==UINT64_C(0xffffffffffffff00) &&
       block.ops[6].immediate2==UINT64_MAX,
       "UBFM LSL masks are decoded");
 CHECK(a64_execute_block(&block,&cpu,NULL)==A64_OK,
       "SBFM/BFM/UBFM interpreter executes");
 CHECK(cpu.x[0]==UINT64_C(0x008123456789abcd),
       "UBFM LSR extracts a 64-bit logical shift");
 CHECK(cpu.x[2]==UINT64_C(0xffffffffffffff80),
       "SBFM SXTB sign-extends to X register");
 CHECK(cpu.x[4]==UINT64_C(0x112233445566aa88),
       "BFM inserts a byte while preserving other destination bits");
 CHECK(cpu.x[7]==UINT64_C(0x0089abcd),
       "UBFM W LSR shifts and zero-extends");
 CHECK(cpu.x[9]==UINT64_C(0x00000000ffffff80),
       "SBFM W SXTB sign-extends to 32 bits then zero-extends");
 CHECK(cpu.x[11]==UINT64_C(0xdeadbedf),
       "BFM W inserts a five-bit field");
 CHECK(cpu.x[12]==UINT64_C(0x23456789abcdef00),
       "UBFM LSL inserts zeros into low bits");
 CHECK(cpu.x[13]==UINT64_C(0xff8123456789abcd),
       "SBFM ASR sign-fills high bits");

 CHECK(translate_words(invalid,1,UINT64_C(0xc100),&block)==A64_ERR_UNSUPPORTED,
       "bitfield instruction with mismatched N/SF is rejected");
}
static void test_error_reporting(void){
 const uint32_t unsupported[]={UINT32_C(0xd4000001)};
 const uint8_t short_code[]={0x1f,0x20};A64Block block;
 CHECK(translate_words(unsupported,1,0x8000,&block)==A64_ERR_UNSUPPORTED,"unknown opcode rejected");
 CHECK(block.error_pc==0x8000,"unsupported PC reported");
 CHECK(block.error_instruction==UINT32_C(0xd4000001),"raw opcode reported");
 CHECK(a64_translate_block(short_code,sizeof(short_code),0x9000,&block)==A64_ERR_SHORT_INSTRUCTION,
       "truncated instruction rejected");
}
int main(void){
 test_tpidr_el0_system_registers();
 test_add_sub_and_w_zero_extension();test_madd_msub();test_variable_shifts();test_csel_family();test_adc_sbc_family();test_add_sub_register();test_movz_movk();test_logical_ops();
 test_load_store_bounds();test_branch_link_and_return();test_cbz_cbnz();
 test_tbz_tbnz();test_adds_and_conditional_branch();test_pc_relative_addresses_and_movn();
 test_ldp_stp_pairs();test_single_load_store_indexed();
 test_literal_load_and_indirect_branches();test_register_offset_load_store();
 test_signed_narrow_loads();test_logical_immediates();
 test_bitfield_immediates();test_error_reporting();
 if(failures){fprintf(stderr,"%d translator test(s) failed\n",failures);return 1;}
 printf("A64 translator: all tests passed (%u IR operations supported)\n",
        a64_engine_supported_instruction_count());return 0;
}
