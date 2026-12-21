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
 test_add_sub_and_w_zero_extension();test_add_sub_register();test_movz_movk();test_logical_ops();
 test_load_store_bounds();test_branch_link_and_return();test_cbz_cbnz();
 test_adds_and_conditional_branch();test_pc_relative_addresses_and_movn();
 test_error_reporting();
 if(failures){fprintf(stderr,"%d translator test(s) failed\n",failures);return 1;}
 printf("A64 translator: all tests passed (%u IR operations supported)\n",
        a64_engine_supported_instruction_count());return 0;
}
