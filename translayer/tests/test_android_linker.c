#include "android_linker.h"

#include <stdio.h>
#include <string.h>

#define FILE_SIZE 0x700u
#define DYNAMIC_OFFSET 0x180u
#define HASH_OFFSET 0x2c0u
#define SYMBOL_OFFSET 0x300u
#define STRING_OFFSET 0x360u
#define VERSION_OFFSET 0x3a0u
#define VERSION_NEED_OFFSET 0x3a8u
#define VERSION_DEF_OFFSET 0x4a0u
#define RELA_OFFSET 0x440u
#define JMP_OFFSET 0x470u

static int failures;
#define CHECK(c, m) do { if (!(c)) { \
    fprintf(stderr, "FAIL: %s (line %d)\n", m, __LINE__); ++failures; \
} } while (0)

static void put16(uint8_t *p, uint16_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8);
}
static void put32(uint8_t *p, uint32_t v) {
    p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8);
    p[2]=(uint8_t)(v>>16); p[3]=(uint8_t)(v>>24);
}
static void put64(uint8_t *p, uint64_t v) {
    put32(p,(uint32_t)v); put32(p+4,(uint32_t)(v>>32));
}
static void make_module(uint8_t f[FILE_SIZE]) {
    static const char strings[]="\0external_fn\0internal_data\0LIBC\0libc.so\0";
    uint8_t *ph,*dyn; unsigned i;
    memset(f,0,FILE_SIZE);
    f[0]=0x7f;f[1]='E';f[2]='L';f[3]='F';f[4]=2;f[5]=1;f[6]=1;
    put16(f+16,3);put16(f+18,183);put32(f+20,1);put64(f+32,64);
    put16(f+52,64);put16(f+54,56);put16(f+56,2);
    ph=f+64;put32(ph,1);put32(ph+4,7);put64(ph+32,FILE_SIZE);
    put64(ph+40,0x800);put64(ph+48,0x1000);
    ph+=56;put32(ph,2);put32(ph+4,6);put64(ph+8,DYNAMIC_OFFSET);
    put64(ph+16,DYNAMIC_OFFSET);put64(ph+32,288);put64(ph+40,288);put64(ph+48,8);
    dyn=f+DYNAMIC_OFFSET;
    {
        const uint64_t tags[18][2]={{5,STRING_OFFSET},{10,sizeof(strings)},
          {6,SYMBOL_OFFSET},{11,24},{UINT64_C(0x6ffffef5),HASH_OFFSET},
          {UINT64_C(0x6ffffff0),VERSION_OFFSET},
          {UINT64_C(0x6ffffffe),VERSION_NEED_OFFSET},
          {UINT64_C(0x6fffffff),1},{UINT64_C(0x6ffffffc),VERSION_DEF_OFFSET},
          {UINT64_C(0x6ffffffd),1},{7,RELA_OFFSET},{8,48},{9,24},
          {23,JMP_OFFSET},{2,24},{20,7},{14,32},{0,0}};
        for(i=0;i<18;i++){put64(dyn+i*16,tags[i][0]);put64(dyn+i*16+8,tags[i][1]);}
    }
    put32(f+HASH_OFFSET,1);put32(f+HASH_OFFSET+4,1);
    put32(f+HASH_OFFSET+8,1);put32(f+HASH_OFFSET+12,5);
    put32(f+HASH_OFFSET+24,1);put32(f+HASH_OFFSET+28,0);
    put32(f+HASH_OFFSET+32,1);
    put32(f+SYMBOL_OFFSET+24,1);f[SYMBOL_OFFSET+28]=0x12;
    put32(f+SYMBOL_OFFSET+48,13);f[SYMBOL_OFFSET+52]=0x11;
    put16(f+SYMBOL_OFFSET+54,0xfff1);put64(f+SYMBOL_OFFSET+56,0x7770);
    put64(f+SYMBOL_OFFSET+64,8);
    memcpy(f+STRING_OFFSET,strings,sizeof(strings));
    put16(f+VERSION_OFFSET+2,2);put16(f+VERSION_OFFSET+4,1);
    put16(f+VERSION_NEED_OFFSET,1);put16(f+VERSION_NEED_OFFSET+2,1);
    put32(f+VERSION_NEED_OFFSET+4,32);put32(f+VERSION_NEED_OFFSET+8,16);
    put32(f+VERSION_NEED_OFFSET+16,0);put16(f+VERSION_NEED_OFFSET+22,2);
    put32(f+VERSION_NEED_OFFSET+24,27);
    put16(f+VERSION_DEF_OFFSET,1);put16(f+VERSION_DEF_OFFSET+4,2);
    put16(f+VERSION_DEF_OFFSET+6,1);put32(f+VERSION_DEF_OFFSET+12,20);
    put32(f+VERSION_DEF_OFFSET+20,27);
    put64(f+RELA_OFFSET,0x600);put64(f+RELA_OFFSET+8,(UINT64_C(2)<<32)|257u);
    put64(f+RELA_OFFSET+16,4);
    put64(f+RELA_OFFSET+24,0x608);put64(f+RELA_OFFSET+32,(UINT64_C(1)<<32)|1025u);
    put64(f+JMP_OFFSET,0x610);put64(f+JMP_OFFSET+8,(UINT64_C(1)<<32)|1026u);
}
static void test_loaded_module_registry_and_resolution(void) {
    uint8_t provider[FILE_SIZE]; ApexElfInfo info, root_info;
    ApexAndroidLinker linker; ApexElfSymbol imported; uint64_t address=0;
    char missing[APEX_ELF_NAME_CAPACITY];
    make_module(provider);
    CHECK(apex_elf_inspect(provider,sizeof(provider),&info)==APEX_ELF_OK,
          "provider ELF metadata inspected");
    info.loaded=1; info.load_bias=UINT64_C(0x200000);
    /* Convert symbol 1 into an exported, unversioned function. */
    put16(provider+SYMBOL_OFFSET+30,1);
    put16(provider+VERSION_OFFSET+2,1);
    CHECK(apex_elf_inspect(provider,sizeof(provider),&info)==APEX_ELF_OK,
          "export provider remains valid after fixture adjustment");
    info.loaded=1;info.load_bias=UINT64_C(0x200000);
    memset(&imported,0,sizeof(imported));
    strcpy(imported.name,"external_fn");imported.binding=1;imported.type=2;
    apex_android_linker_reset(&linker);
    CHECK(apex_android_linker_add_loaded(&linker,provider,sizeof(provider),&info)
          ==APEX_LINKER_OK,"validated loaded module is registered");
    CHECK(linker.count==1,"module count advances");
    root_info=info;strcpy(root_info.soname,"libgame.so");
    root_info.needed_count=1;strcpy(root_info.needed[0],"libc.so");
    CHECK(apex_android_linker_check_dependencies(&linker,&root_info,missing,
          sizeof(missing))==APEX_LINKER_OK,
          "DT_NEEDED is satisfied by a loaded SONAME");
    strcpy(root_info.needed[0],"libmissing.so");
    CHECK(apex_android_linker_check_dependencies(&linker,&root_info,missing,
          sizeof(missing))==APEX_LINKER_ERR_DEPENDENCY,
          "missing DT_NEEDED dependency is reported");
    CHECK(strcmp(missing,"libmissing.so")==0,
          "missing dependency SONAME is returned");
    CHECK(apex_android_linker_resolve(&linker,&imported,&address)==1,
          "unversioned import resolves from loaded module");
    CHECK(address==UINT64_C(0x200000),"symbol address is load bias plus value");
    CHECK(apex_android_linker_add_loaded(&linker,provider,sizeof(provider),&info)
          ==APEX_LINKER_ERR_DUPLICATE,"duplicate SONAME is rejected");

    /* Register a provider exporting the requested LIBC version. */
    put16(provider+VERSION_OFFSET+2,2);
    CHECK(apex_elf_inspect(provider,sizeof(provider),&info)==APEX_ELF_OK,
          "versioned provider metadata inspected");
    info.loaded=1;info.load_bias=UINT64_C(0x200000);
    apex_android_linker_reset(&linker);
    CHECK(apex_android_linker_add_loaded(&linker,provider,sizeof(provider),&info)
          ==APEX_LINKER_OK,"versioned provider is registered");
    strcpy(imported.version_name,"LIBC");strcpy(imported.version_library,"libc.so");
    address=0;
    CHECK(apex_android_linker_resolve(&linker,&imported,&address)==1,
          "versioned import resolves against provider DT_VERDEF");
    CHECK(address==UINT64_C(0x200000),"versioned export resolves to load-bias address");

    /* Unknown versions must not bind to a similarly named symbol. */
    strcpy(imported.version_name,"LIBC_999");
    address=99;
    CHECK(apex_android_linker_resolve(&linker,&imported,&address)==0,
          "unknown provider version is rejected");
    CHECK(address==0,"failed lookup clears output address");

    info.loaded=0;
    CHECK(apex_android_linker_add_loaded(&linker,provider,sizeof(provider),&info)
          ==APEX_LINKER_ERR_MODULE,"unloaded module cannot be registered");
    CHECK(apex_android_linker_add_loaded(NULL,provider,sizeof(provider),&info)
          ==APEX_LINKER_ERR_ARGUMENT,"null registry is rejected");
}
static void test_virtual_callout_exports_and_dependency_provider(void) {
    ApexAndroidLinker linker;
    ApexElfSymbol imported;
    ApexElfInfo consumer;
    uint64_t address = 0u;
    char missing[APEX_ELF_NAME_CAPACITY];

    memset(&consumer, 0, sizeof(consumer));
    strcpy(consumer.soname, "libgame.so");
    consumer.needed_count = 1u;
    strcpy(consumer.needed[0], "liblog.so");

    apex_android_linker_reset(&linker);
    CHECK(apex_android_linker_add_callout(&linker, "liblog.so",
          "__android_log_write", "", UINT64_C(0x7f0000000100)) ==
          APEX_LINKER_OK, "virtual liblog export is registered");
    CHECK(apex_android_linker_add_callout(&linker, "liblog.so",
          "__android_log_write", "", UINT64_C(0x7f0000000100)) ==
          APEX_LINKER_ERR_CALLOUT_DUPLICATE,
          "duplicate virtual export is rejected");
    CHECK(apex_android_linker_has_provider(&linker, "liblog.so") == 1,
          "virtual SONAME counts as an available dependency provider");
    CHECK(apex_android_linker_has_provider(&linker, "libmissing.so") == 0,
          "unknown virtual SONAME is not reported as available");

    CHECK(apex_android_linker_check_dependencies(&linker, &consumer, missing,
          sizeof(missing)) == APEX_LINKER_OK,
          "DT_NEEDED is satisfied by a virtual Android provider");

    memset(&imported, 0, sizeof(imported));
    strcpy(imported.name, "__android_log_write");
    imported.binding = 1u;
    imported.type = 2u;
    CHECK(apex_android_linker_resolve(&linker, &imported, &address) == 1,
          "unversioned native import resolves to registered host callout");
    CHECK(address == UINT64_C(0x7f0000000100),
          "unversioned callout returns its guest trampoline address");

    strcpy(imported.version_library, "libc.so");
    address = 99u;
    CHECK(apex_android_linker_resolve(&linker, &imported, &address) == 0,
          "same symbol name from a different SONAME does not bind");
    CHECK(address == 0u, "failed virtual lookup clears output address");

    CHECK(apex_android_linker_add_callout(&linker, "libc.so", "memcpy",
          "LIBC", UINT64_C(0x7f0000000200)) == APEX_LINKER_OK,
          "versioned virtual libc export is registered");
    memset(&imported, 0, sizeof(imported));
    strcpy(imported.name, "memcpy");
    strcpy(imported.version_name, "LIBC");
    strcpy(imported.version_library, "libc.so");
    imported.binding = 1u;
    imported.type = 2u;
    address = 0u;
    CHECK(apex_android_linker_resolve(&linker, &imported, &address) == 1,
          "matching versioned import resolves to virtual libc export");
    CHECK(address == UINT64_C(0x7f0000000200),
          "versioned virtual import returns the exact guest address");

    strcpy(imported.version_name, "LIBC_999");
    address = 99u;
    CHECK(apex_android_linker_resolve(&linker, &imported, &address) == 0,
          "unknown virtual symbol version does not bind");
    CHECK(address == 0u, "failed version lookup clears output address");

    strcpy(consumer.needed[0], "libmissing.so");
    CHECK(apex_android_linker_check_dependencies(&linker, &consumer, missing,
          sizeof(missing)) == APEX_LINKER_ERR_DEPENDENCY,
          "missing virtual provider still fails DT_NEEDED check");
    CHECK(strcmp(missing, "libmissing.so") == 0,
          "virtual dependency failure reports the missing SONAME");

    CHECK(apex_android_linker_add_callout(NULL, "liblog.so", "f", "",
          UINT64_C(0x7f0000000300)) == APEX_LINKER_ERR_ARGUMENT,
          "null linker is rejected for virtual callout registration");
}

int main(void) {
    test_loaded_module_registry_and_resolution();
    test_virtual_callout_exports_and_dependency_provider();
    if(failures){fprintf(stderr,"%d linker test(s) failed\n",failures);return 1;}
    puts("Android loaded-module symbol linker: all tests passed");
    return 0;
}
