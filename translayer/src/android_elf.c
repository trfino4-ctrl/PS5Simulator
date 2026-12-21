#include "android_elf.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* ELF64 / AArch64 constants are defined locally to avoid SDK elf.h variance. */
enum {
    ELFCLASS64 = 2,
    ELFDATA2LSB = 1,
    EV_CURRENT = 1,
    ET_EXEC = 2,
    ET_DYN = 3,
    EM_AARCH64 = 183,
    PT_LOAD = 1,
    PT_DYNAMIC = 2,
    PT_TLS = 7,
    PF_X = 1,
    DT_NULL = 0,
    DT_NEEDED = 1,
    DT_STRTAB = 5,
    DT_RELA = 7,
    DT_RELASZ = 8,
    DT_RELAENT = 9,
    DT_STRSZ = 10,
    DT_SONAME = 14,
    DT_INIT = 12,
    DT_INIT_ARRAY = 25,
    DT_INIT_ARRAYSZ = 27,
    DT_HASH = 4,
    DT_REL = 17,
    DT_RELSZ = 18,
    DT_PLTRELSZ = 2,
    DT_TEXTREL = 22,
    DT_JMPREL = 23,
    DT_PLTREL = 20,
    DT_RELR = 36,
    DT_RELRSZ = 35,
    DT_RELRENT = 37,
    DT_RELA_AARCH64_RELATIVE = 1027
};

#define DT_ANDROID_REL UINT64_C(0x6000000f)
#define DT_ANDROID_RELSZ UINT64_C(0x60000010)
#define DT_ANDROID_RELA UINT64_C(0x60000011)
#define DT_ANDROID_RELASZ UINT64_C(0x60000012)
#define DT_GNU_HASH UINT64_C(0x6ffffef5)
#define DT_SYMTAB 6u
#define DT_SYMENT 11u
#define DT_VERSYM UINT64_C(0x6ffffff0)
#define DT_VERNEED UINT64_C(0x6ffffffe)
#define DT_VERNEEDNUM UINT64_C(0x6fffffff)
#define DT_VERDEF UINT64_C(0x6ffffffc)
#define DT_VERDEFNUM UINT64_C(0x6ffffffd)
#define DT_ANDROID_RELR UINT64_C(0x6fffe000)
#define DT_ANDROID_RELRSZ UINT64_C(0x6fffe001)
#define DT_ANDROID_RELRENT UINT64_C(0x6fffe003)
#define DT_ANDROID_RELRCOUNT UINT64_C(0x6fffe005)
#define ELF_SYMBOL_ENTRY_SIZE 24u
#define ELF_RELR_ENTRY_SIZE 8u
#define ELF_INIT_ARRAY_ENTRY_SIZE 8u
#define ELF_SHN_UNDEF 0u
#define ELF_SHN_ABS 0xfff1u
#define ELF_SHN_LORESERVE 0xff00u
#define ELF_STB_WEAK 2u
#define ELF_MAX_VERNEED 64u
#define ELF_MAX_VERNAUX 128u
#define ELF_MAX_VERDEF 128u

#define ELF_HEADER_SIZE 64u
#define ELF_PROGRAM_HEADER_SIZE 56u
#define ELF_DYNAMIC_ENTRY_SIZE 16u
#define ELF_RELA_ENTRY_SIZE 24u

static uint16_t read_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t read_u64(const uint8_t *p) {
    return (uint64_t)read_u32(p) | ((uint64_t)read_u32(p + 4) << 32);
}

static int range_valid(uint64_t total, uint64_t offset, uint64_t length) {
    return offset <= total && length <= total - offset;
}

static int is_power_of_two(uint64_t value) {
    return value != 0 && (value & (value - 1)) == 0;
}

static int add_signed_u64(uint64_t base, int64_t addend, uint64_t *out) {
    if (addend >= 0) {
        uint64_t amount = (uint64_t)addend;
        if (base > UINT64_MAX - amount) return 0;
        *out = base + amount;
    } else {
        uint64_t amount = (uint64_t)(-(addend + 1)) + 1u;
        if (base < amount) return 0;
        *out = base - amount;
    }
    return 1;
}

static void write_u64(uint8_t *p, uint64_t value) {
    unsigned i;
    for (i = 0; i < 8; ++i) p[i] = (uint8_t)(value >> (i * 8u));
}

static int vaddr_in_segments(const ApexElfInfo *info,
                             uint64_t address, uint64_t length) {
    uint32_t i;
    for (i = 0; i < info->segment_count; ++i) {
        const ApexElfSegment *segment = &info->segments[i];
        uint64_t delta;
        if (address < segment->virtual_address) continue;
        delta = address - segment->virtual_address;
        if (delta <= segment->memory_size &&
            length <= segment->memory_size - delta) return 1;
    }
    return 0;
}

static int vaddr_in_executable_segment(const ApexElfInfo *info,
                                       uint64_t address, uint64_t length) {
    uint32_t i;
    for (i = 0; i < info->segment_count; ++i) {
        const ApexElfSegment *segment = &info->segments[i];
        uint64_t delta;
        if ((segment->flags & PF_X) == 0u || address < segment->virtual_address)
            continue;
        delta = address - segment->virtual_address;
        if (delta <= segment->memory_size &&
            length <= segment->memory_size - delta) return 1;
    }
    return 0;
}

static int vaddr_to_file_offset(const ApexElfInfo *info, uint64_t address,
                                uint64_t length, uint64_t *file_offset) {
    uint32_t i;
    for (i = 0; i < info->segment_count; ++i) {
        const ApexElfSegment *segment = &info->segments[i];
        uint64_t delta;
        if (address < segment->virtual_address) continue;
        delta = address - segment->virtual_address;
        if (delta <= segment->file_size &&
            length <= segment->file_size - delta) {
            if (segment->file_offset > UINT64_MAX - delta) return 0;
            *file_offset = segment->file_offset + delta;
            return 1;
        }
    }
    return 0;
}

static int read_virtual(const uint8_t *f,size_t n,const ApexElfInfo *info,
                        uint64_t va,void *out,size_t len) {
    uint64_t off;
    if(!out||!vaddr_to_file_offset(info,va,len,&off)||
       !range_valid((uint64_t)n,off,(uint64_t)len))return 0;
    memcpy(out,f+(size_t)off,len);return 1;
}
static ApexElfStatus dynstr_sized(const uint8_t *f,size_t n,
 const ApexElfInfo *info,uint64_t idx,char *out,size_t cap) {
    uint64_t va,avail,off;const uint8_t *start,*end;size_t len;
    if(!f||!info||!out||!cap||idx>=info->strtab_size)return APEX_ELF_ERR_RANGE;
    if(info->strtab_vaddr>UINT64_MAX-idx)return APEX_ELF_ERR_OVERFLOW;
    va=info->strtab_vaddr+idx;avail=info->strtab_size-idx;
    if(!vaddr_to_file_offset(info,va,avail,&off)||
       !range_valid((uint64_t)n,off,avail))return APEX_ELF_ERR_RANGE;
    start=f+(size_t)off;end=(const uint8_t *)memchr(start,0,(size_t)avail);
    if(!end)return APEX_ELF_ERR_FORMAT;
    len=(size_t)(end-start);if(len>=cap)return APEX_ELF_ERR_LIMIT;
    memcpy(out,start,len);out[len]='\0';return APEX_ELF_OK;
}
static ApexElfStatus derive_symbol_count(const uint8_t *f,size_t n,
 const ApexElfInfo *info,uint64_t hash,uint64_t gnu,uint32_t *out) {
    uint32_t sysv=0,gcount=0;int hs=0,hg=0;
    if(!out)return APEX_ELF_ERR_ARGUMENT;
    if(hash) {
        uint8_t b[8];if(!read_virtual(f,n,info,hash,b,8))return APEX_ELF_ERR_RANGE;
        sysv=read_u32(b+4);if(!sysv||sysv>APEX_ELF_MAX_SYMBOLS)return APEX_ELF_ERR_LIMIT;
        hs=1;
    }
    if(gnu) {
        uint8_t b[16];uint32_t nb,so,bc,i,max;uint64_t ba,ca;
        if(!read_virtual(f,n,info,gnu,b,16))return APEX_ELF_ERR_RANGE;
        nb=read_u32(b);so=read_u32(b+4);bc=read_u32(b+8);
        if(!nb||nb>APEX_ELF_MAX_SYMBOLS||!bc||bc>APEX_ELF_MAX_SYMBOLS||
           so>APEX_ELF_MAX_SYMBOLS)return APEX_ELF_ERR_LIMIT;
        if(gnu>UINT64_MAX-16u||(uint64_t)bc>(UINT64_MAX-gnu-16u)/8u)
            return APEX_ELF_ERR_OVERFLOW;
        ba=gnu+16u+(uint64_t)bc*8u;
        if(ba>UINT64_MAX-(uint64_t)nb*4u)return APEX_ELF_ERR_OVERFLOW;
        ca=ba+(uint64_t)nb*4u;max=so?so-1u:0u;
        for(i=0;i<nb;i++) {
            uint8_t bkt[4];uint32_t sym,steps=0;
            if(!read_virtual(f,n,info,ba+(uint64_t)i*4u,bkt,4))return APEX_ELF_ERR_RANGE;
            sym=read_u32(bkt);if(!sym)continue;
            if(sym<so||sym>=APEX_ELF_MAX_SYMBOLS)return APEX_ELF_ERR_FORMAT;
            for(;;) {
                uint8_t ch[4];uint64_t ci=(uint64_t)(sym-so);
                if(ci>(UINT64_MAX-ca)/4u)return APEX_ELF_ERR_OVERFLOW;
                if(!read_virtual(f,n,info,ca+ci*4u,ch,4))return APEX_ELF_ERR_RANGE;
                if(sym>max)max=sym;
                if(read_u32(ch)&1u)break;
                if(++steps>=APEX_ELF_MAX_SYMBOLS||sym+1u>=APEX_ELF_MAX_SYMBOLS)
                    return APEX_ELF_ERR_LIMIT;
                ++sym;
            }
        }
        gcount=max+1u;if(!gcount||gcount>APEX_ELF_MAX_SYMBOLS)return APEX_ELF_ERR_LIMIT;
        hg=1;
    }
    if(!hs&&!hg)return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
    if(hs&&hg&&gcount>sysv)return APEX_ELF_ERR_FORMAT;
    *out=hs?sysv:gcount;return APEX_ELF_OK;
}
static ApexElfStatus inspect_symbols(const uint8_t *f,size_t n,ApexElfInfo *info,
 uint64_t symtab,uint64_t syment,uint64_t hash,uint64_t gnu,uint64_t versym,
 uint64_t verneed,uint64_t vnnum,uint64_t verdef,uint64_t vdnum,
 int hv,int hvn,int hvd) {
    uint64_t bytes,off;uint32_t i;ApexElfStatus st;
    if(!symtab) {
        if(hv||hvn||hvd||versym||verneed||vnnum||verdef||vdnum)return APEX_ELF_ERR_FORMAT;
        return APEX_ELF_OK;
    }
    if(syment!=24u||!info->strtab_size)return APEX_ELF_ERR_FORMAT;
    st=derive_symbol_count(f,n,info,hash,gnu,&info->symbol_count);
    if(st!=APEX_ELF_OK)return st;
    bytes=(uint64_t)info->symbol_count*24u;
    if(!vaddr_to_file_offset(info,symtab,bytes,&off)||!range_valid(n,off,bytes))
        return APEX_ELF_ERR_RANGE;
    info->symtab_vaddr=symtab;info->has_symtab=1;
    if(hv) {
        bytes=(uint64_t)info->symbol_count*2u;
        if(!versym||!vaddr_to_file_offset(info,versym,bytes,&off)||!range_valid(n,off,bytes))
            return APEX_ELF_ERR_RANGE;
        info->versym_vaddr=versym;info->has_versym=1;
    }
    if(hvn||vnnum) {
        uint8_t b[16];
        if(!verneed||!vnnum||vnnum>ELF_MAX_VERNEED||
           !read_virtual(f,n,info,verneed,b,16))return APEX_ELF_ERR_RANGE;
        info->verneed_vaddr=verneed;info->verneed_count=(uint32_t)vnnum;
        info->has_verneed=1;
    }
    if(hvd||vdnum) {
        uint8_t b[20];
        if(!verdef||!vdnum||vdnum>ELF_MAX_VERDEF||
           !read_virtual(f,n,info,verdef,b,20))return APEX_ELF_ERR_RANGE;
        info->verdef_vaddr=verdef;info->verdef_count=(uint32_t)vdnum;
        info->has_verdef=1;
    }
    for(i=1;i<info->symbol_count;i++) {
        uint8_t b[24];
        if(!read_virtual(f,n,info,symtab+(uint64_t)i*24u,b,24))return APEX_ELF_ERR_RANGE;
        if(read_u16(b+6)==ELF_SHN_UNDEF)++info->undefined_symbol_count;
    }
    return APEX_ELF_OK;
}


static ApexElfStatus copy_dynamic_string(const uint8_t *file, size_t file_size,
                                         const ApexElfInfo *info,
                                         uint64_t string_vaddr,
                                         uint64_t string_size,
                                         uint64_t string_index,
                                         char out[APEX_ELF_NAME_CAPACITY]) {
    uint64_t offset;
    uint64_t available;
    const uint8_t *start;
    const uint8_t *end;
    size_t length;

    if (string_index >= string_size) return APEX_ELF_ERR_RANGE;
    if (string_vaddr > UINT64_MAX - string_index) return APEX_ELF_ERR_OVERFLOW;
    available = string_size - string_index;
    if (!vaddr_to_file_offset(info, string_vaddr + string_index,
                              available, &offset) ||
        !range_valid((uint64_t)file_size, offset, available))
        return APEX_ELF_ERR_RANGE;

    start = file + (size_t)offset;
    end = (const uint8_t *)memchr(start, 0, (size_t)available);
    if (!end) return APEX_ELF_ERR_FORMAT;
    length = (size_t)(end - start);
    if (length >= APEX_ELF_NAME_CAPACITY) return APEX_ELF_ERR_LIMIT;
    memcpy(out, start, length);
    out[length] = '\0';
    return APEX_ELF_OK;
}

static ApexElfStatus inspect_rela_table(const uint8_t *f,size_t n,
 ApexElfInfo *info,uint64_t va,uint64_t size) {
    uint64_t off,c;
    if(!size)return APEX_ELF_OK;
    if(size%24u||!vaddr_to_file_offset(info,va,size,&off)||!range_valid(n,off,size))
        return APEX_ELF_ERR_RANGE;
    for(c=0;c<size;c+=24u) {
        const uint8_t *e=f+(size_t)(off+c);
        uint64_t target=read_u64(e),ri=read_u64(e+8);
        uint32_t type=(uint32_t)ri,sym=(uint32_t)(ri>>32),*counter=NULL;
        if(!type)continue;
        if(!vaddr_in_segments(info,target,8))return APEX_ELF_ERR_RANGE;
        ++info->relocation_count;
        if(type==1027u&&!sym){++info->relative_relocation_count;continue;}
        if(type==257u)counter=&info->absolute64_relocation_count;
        else if(type==1025u)counter=&info->glob_dat_relocation_count;
        else if(type==1026u)counter=&info->jump_slot_relocation_count;
        if(counter) {
            ++*counter;
            if(info->has_symtab) {
                if(sym>=info->symbol_count)return APEX_ELF_ERR_FORMAT;
                ++info->symbol_relocation_count;
            } else ++info->unsupported_relocation_count;
        } else ++info->unsupported_relocation_count;
    }
    return APEX_ELF_OK;
}
typedef ApexElfStatus (*RelrCallback)(uint64_t,void*,const ApexElfInfo*);
typedef struct {uint32_t count;} RelrCount;
static ApexElfStatus count_relr(uint64_t target,void *ctx,const ApexElfInfo *info) {
    RelrCount *c=(RelrCount*)ctx;
    if((target&7u)||!vaddr_in_segments(info,target,8))return APEX_ELF_ERR_RANGE;
    ++c->count;return APEX_ELF_OK;
}
static ApexElfStatus visit_relr(const uint8_t *f,size_t n,const ApexElfInfo *info,
 RelrCallback cb,void *ctx) {
    uint64_t off,c,where=0;int have=0;
    if(!info->has_relr||!info->relr_size)return APEX_ELF_OK;
    if(info->relr_entry_size!=8u||info->relr_size%8u||
       !vaddr_to_file_offset(info,info->relr_vaddr,info->relr_size,&off)||
       !range_valid(n,off,info->relr_size))return APEX_ELF_ERR_FORMAT;
    for(c=0;c<info->relr_size;c+=8u) {
        uint64_t e=read_u64(f+(size_t)(off+c));
        if(!(e&1u)) {
            ApexElfStatus st;if((e&7u)||e>UINT64_MAX-8u)return APEX_ELF_ERR_FORMAT;
            st=cb(e,ctx,info);if(st!=APEX_ELF_OK)return st;
            where=e+8u;have=1;
        } else {
            unsigned bit;if(!have)return APEX_ELF_ERR_FORMAT;
            for(bit=1;bit<64;bit++)if(e&(UINT64_C(1)<<bit)) {
                uint64_t delta=(uint64_t)(bit-1u)*8u;ApexElfStatus st;
                if(where>UINT64_MAX-delta)return APEX_ELF_ERR_OVERFLOW;
                st=cb(where+delta,ctx,info);if(st!=APEX_ELF_OK)return st;
            }
            if(where>UINT64_MAX-504u)return APEX_ELF_ERR_OVERFLOW;
            where+=504u;
        }
    }
    return APEX_ELF_OK;
}
ApexElfStatus apex_elf_inspect(const uint8_t *file, size_t file_size,
                               ApexElfInfo *out) {
    ApexElfInfo info;
    uint64_t phoff;
    uint16_t phnum;
    uint16_t phentsize;
    uint16_t type;
    uint16_t machine;
    uint64_t dynamic_offset = 0;
    uint64_t dynamic_vaddr = 0;
    uint64_t dynamic_size = 0;
    uint64_t init_vaddr = 0, init_array_vaddr = 0, init_array_size = 0;
    uint64_t tls_offset = 0, tls_vaddr = 0, tls_file_size = 0;
    uint64_t tls_memory_size = 0, tls_alignment = 1;
    uint64_t tls_alignment_skew = 0;
    uint64_t strtab=0,strsz=0,symtab=0,syment=0,hash=0,gnu_hash=0;
    uint64_t versym=0,verneed=0,verneednum=0,verdef=0,verdefnum=0;
    uint64_t soname_index=UINT64_MAX,needed_indices[APEX_ELF_MAX_NEEDED];
    uint32_t needed_count=0,i;
    uint64_t rela=0,relasz=0,relaent=ELF_RELA_ENTRY_SIZE;
    uint64_t jmprel=0,pltrelsz=0,pltrel=0;
    uint64_t relsz=0,relrsz=0,android_relsz=0,android_relasz=0;
    uint64_t relr=0,relrent=8,android_relr=0,android_relrsz=0;
    uint64_t android_relrent=8,android_relrcount=0;
    int has_rel=0,has_relr=0,has_android_rel=0,has_android_rela=0;
    int have_symtab=0,have_syment=0,have_versym=0,have_verneed=0,have_verdef=0;
    int have_android_relr=0;
    int dynamic_terminated=0;
    int have_init=0, have_init_array=0, have_init_array_size=0;
    int have_tls=0;

    if (!file || !out) return APEX_ELF_ERR_ARGUMENT;
    memset(&info, 0, sizeof(info));
    if (file_size < ELF_HEADER_SIZE) return APEX_ELF_ERR_SHORT_FILE;
    if (file[0] != 0x7f || file[1] != 'E' || file[2] != 'L' ||
        file[3] != 'F' || file[4] != ELFCLASS64 ||
        file[5] != ELFDATA2LSB || file[6] != EV_CURRENT)
        return APEX_ELF_ERR_FORMAT;

    type = read_u16(file + 16);
    machine = read_u16(file + 18);
    if (type != ET_DYN && type != ET_EXEC) return APEX_ELF_ERR_FORMAT;
    if (machine != EM_AARCH64) return APEX_ELF_ERR_ARCH;
    if (read_u32(file + 20) != EV_CURRENT) return APEX_ELF_ERR_FORMAT;
    if (read_u16(file + 52) != ELF_HEADER_SIZE)
        return APEX_ELF_ERR_FORMAT;

    phoff = read_u64(file + 32);
    phentsize = read_u16(file + 54);
    phnum = read_u16(file + 56);
    if (phentsize != ELF_PROGRAM_HEADER_SIZE || phnum == 0)
        return APEX_ELF_ERR_FORMAT;
    if (phnum > APEX_ELF_MAX_PHDRS) return APEX_ELF_ERR_LIMIT;
    if (phoff > UINT64_MAX - ((uint64_t)phnum * phentsize) ||
        !range_valid((uint64_t)file_size, phoff,
                     (uint64_t)phnum * phentsize))
        return APEX_ELF_ERR_RANGE;

    info.elf_type = type;
    info.machine = machine;
    info.entry = read_u64(file + 24);
    info.min_vaddr = UINT64_MAX;

    for (i = 0; i < phnum; ++i) {
        const uint8_t *ph = file + (size_t)(phoff + (uint64_t)i * phentsize);
        uint32_t p_type = read_u32(ph);
        uint32_t p_flags = read_u32(ph + 4);
        uint64_t p_offset = read_u64(ph + 8);
        uint64_t p_vaddr = read_u64(ph + 16);
        uint64_t p_filesz = read_u64(ph + 32);
        uint64_t p_memsz = read_u64(ph + 40);
        uint64_t p_align = read_u64(ph + 48);

        if (p_filesz > p_memsz ||
            !range_valid((uint64_t)file_size, p_offset, p_filesz))
            return APEX_ELF_ERR_RANGE;
        if (p_align > 1 &&
            (!is_power_of_two(p_align) ||
             (p_offset % p_align) != (p_vaddr % p_align)))
            return APEX_ELF_ERR_FORMAT;
        if (p_vaddr > UINT64_MAX - p_memsz) return APEX_ELF_ERR_OVERFLOW;

        if (p_type == PT_LOAD && p_memsz != 0) {
            ApexElfSegment *segment;
            uint32_t j;
            uint64_t segment_end = p_vaddr + p_memsz;
            if (info.segment_count >= APEX_ELF_MAX_SEGMENTS)
                return APEX_ELF_ERR_LIMIT;
            for (j = 0; j < info.segment_count; ++j) {
                const ApexElfSegment *prior = &info.segments[j];
                uint64_t prior_end = prior->virtual_address + prior->memory_size;
                if (p_vaddr < prior_end && prior->virtual_address < segment_end)
                    return APEX_ELF_ERR_FORMAT;
            }
            segment = &info.segments[info.segment_count++];
            segment->file_offset = p_offset;
            segment->virtual_address = p_vaddr;
            segment->file_size = p_filesz;
            segment->memory_size = p_memsz;
            segment->alignment = p_align;
            segment->flags = p_flags;
            if (p_vaddr < info.min_vaddr) info.min_vaddr = p_vaddr;
            if (segment_end > info.max_vaddr) info.max_vaddr = segment_end;
        } else if (p_type == PT_DYNAMIC) {
            if (info.has_dynamic) return APEX_ELF_ERR_FORMAT;
            if (p_filesz < ELF_DYNAMIC_ENTRY_SIZE ||
                p_filesz % ELF_DYNAMIC_ENTRY_SIZE != 0)
                return APEX_ELF_ERR_FORMAT;
            info.has_dynamic = 1;
            dynamic_offset = p_offset;
            dynamic_vaddr = p_vaddr;
            dynamic_size = p_filesz;
            info.dynamic_vaddr = p_vaddr;
            info.dynamic_size = p_filesz;
        } else if (p_type == PT_TLS) {
            if (have_tls) return APEX_ELF_ERR_FORMAT;
            have_tls = 1;
            tls_offset = p_offset;
            tls_vaddr = p_vaddr;
            tls_file_size = p_filesz;
            tls_memory_size = p_memsz;
            tls_alignment = p_align > 1u ? p_align : 1u;
            tls_alignment_skew = p_vaddr % tls_alignment;
        }
    }

    if (info.segment_count == 0 || info.min_vaddr == UINT64_MAX)
        return APEX_ELF_ERR_FORMAT;
    info.image_size = info.max_vaddr - info.min_vaddr;
    if (info.image_size == 0 || info.image_size > (uint64_t)SIZE_MAX)
        return APEX_ELF_ERR_LIMIT;
    if (info.entry != 0) {
        int entry_is_executable = 0;
        for (i = 0; i < info.segment_count; ++i) {
            const ApexElfSegment *segment = &info.segments[i];
            if ((segment->flags & PF_X) && info.entry >= segment->virtual_address &&
                info.entry - segment->virtual_address < segment->memory_size) {
                entry_is_executable = 1;
                break;
            }
        }
        if (!entry_is_executable) return APEX_ELF_ERR_RANGE;
    }

    for (i = 0; i < info.segment_count; ++i) {
        const ApexElfSegment *segment = &info.segments[i];
        if (!vaddr_in_segments(&info, segment->virtual_address,
                               segment->memory_size))
            return APEX_ELF_ERR_RANGE;
    }

    if (have_tls) {
        uint64_t mapped_tls_offset = 0u;
        if (tls_file_size > tls_memory_size)
            return APEX_ELF_ERR_RANGE;
        if (tls_memory_size != 0u &&
            !vaddr_in_segments(&info, tls_vaddr, tls_memory_size))
            return APEX_ELF_ERR_RANGE;
        if (tls_file_size != 0u &&
            (!vaddr_to_file_offset(&info, tls_vaddr, tls_file_size,
                                   &mapped_tls_offset) ||
             mapped_tls_offset != tls_offset))
            return APEX_ELF_ERR_RANGE;
        info.has_tls = 1u;
        info.tls_vaddr = tls_vaddr;
        info.tls_file_size = tls_file_size;
        info.tls_memory_size = tls_memory_size;
        info.tls_alignment = tls_alignment;
        info.tls_alignment_skew = tls_alignment_skew;
    }

    if (info.has_dynamic) {
        uint64_t cursor;
        int have_strtab = 0;
        int have_strsz = 0;
        {
            uint64_t mapped_dynamic_offset;
            if (!range_valid((uint64_t)file_size, dynamic_offset, dynamic_size) ||
                !vaddr_in_segments(&info, dynamic_vaddr, dynamic_size) ||
                !vaddr_to_file_offset(&info, dynamic_vaddr, dynamic_size,
                                      &mapped_dynamic_offset) ||
                mapped_dynamic_offset != dynamic_offset)
                return APEX_ELF_ERR_RANGE;
        }

        for (cursor = 0; cursor < dynamic_size; cursor += ELF_DYNAMIC_ENTRY_SIZE) {
            const uint8_t *entry = file + (size_t)(dynamic_offset + cursor);
            uint64_t tag = read_u64(entry);
            uint64_t value = read_u64(entry + 8);
            if (tag == DT_NULL) {
                dynamic_terminated = 1;
                break;
            }
            switch (tag) {
                case DT_NEEDED:
                    if (needed_count >= APEX_ELF_MAX_NEEDED)
                        return APEX_ELF_ERR_LIMIT;
                    needed_indices[needed_count++] = value;
                    break;
                case DT_STRTAB: strtab=value;have_strtab=1;break;
                case DT_STRSZ: strsz=value;have_strsz=1;break;
                case DT_SYMTAB: symtab=value;have_symtab=1;break;
                case DT_SYMENT: syment=value;have_syment=1;break;
                case DT_HASH: hash=value;break;
                case DT_GNU_HASH: gnu_hash=value;break;
                case DT_VERSYM: versym=value;have_versym=1;break;
                case DT_VERNEED: verneed=value;have_verneed=1;break;
                case DT_VERNEEDNUM: verneednum=value;break;
                case DT_VERDEF: verdef=value;have_verdef=1;break;
                case DT_VERDEFNUM: verdefnum=value;break;
                case DT_SONAME: soname_index=value;break;
                case DT_INIT: init_vaddr=value;have_init=1;break;
                case DT_INIT_ARRAY: init_array_vaddr=value;have_init_array=1;break;
                case DT_INIT_ARRAYSZ: init_array_size=value;have_init_array_size=1;break;
                case DT_RELA: rela = value; break;
                case DT_RELASZ: relasz = value; break;
                case DT_RELAENT: relaent = value; break;
                case DT_JMPREL: jmprel = value; break;
                case DT_PLTRELSZ: pltrelsz = value; break;
                case DT_PLTREL: pltrel = value; break;
                case DT_REL: has_rel = 1; break;
                case DT_RELSZ: relsz = value; break;
                case DT_RELR: has_relr=1;relr=value;break;
                case DT_RELRSZ: relrsz=value;break;
                case DT_RELRENT: relrent=value;break;
                case DT_ANDROID_RELR: have_android_relr=1;android_relr=value;break;
                case DT_ANDROID_RELRSZ: android_relrsz=value;break;
                case DT_ANDROID_RELRENT: android_relrent=value;break;
                case DT_ANDROID_RELRCOUNT: android_relrcount=value;break;
                case DT_ANDROID_REL: has_android_rel=1;break;
                case DT_ANDROID_RELSZ: android_relsz = value; break;
                case DT_ANDROID_RELA: has_android_rela = 1; break;
                case DT_ANDROID_RELASZ: android_relasz = value; break;
                case DT_TEXTREL:
                    ++info.unsupported_relocation_count;
                    break;
                default: break;
            }
        }
        if (!dynamic_terminated) return APEX_ELF_ERR_FORMAT;

        if (have_init) {
            info.has_init = 1u;
            info.init_vaddr = init_vaddr;
            if (init_vaddr != 0u &&
                ((init_vaddr & 3u) != 0u ||
                 !vaddr_in_executable_segment(&info, init_vaddr, 4u)))
                return APEX_ELF_ERR_RANGE;
        }
        if (have_init_array != have_init_array_size)
            return APEX_ELF_ERR_FORMAT;
        if (have_init_array) {
            if ((init_array_size % ELF_INIT_ARRAY_ENTRY_SIZE) != 0u)
                return APEX_ELF_ERR_FORMAT;
            if (init_array_size != 0u &&
                (init_array_vaddr == 0u ||
                 (init_array_vaddr & (ELF_INIT_ARRAY_ENTRY_SIZE - 1u)) != 0u ||
                 !vaddr_in_segments(&info, init_array_vaddr, init_array_size)))
                return APEX_ELF_ERR_RANGE;
            info.has_init_array = 1u;
            info.init_array_vaddr = init_array_vaddr;
            info.init_array_size = init_array_size;
        }

        if(needed_count||soname_index!=UINT64_MAX||have_symtab||have_strtab||have_strsz) {
            uint64_t stroff;
            if(!have_strtab||!have_strsz||!strsz)return APEX_ELF_ERR_FORMAT;
            if(!vaddr_to_file_offset(&info,strtab,strsz,&stroff)||
               !range_valid((uint64_t)file_size,stroff,strsz))return APEX_ELF_ERR_RANGE;
            info.strtab_vaddr=strtab;info.strtab_size=strsz;
            if(soname_index!=UINT64_MAX) {
                ApexElfStatus st=copy_dynamic_string(file,file_size,&info,strtab,strsz,soname_index,info.soname);
                if(st!=APEX_ELF_OK)return st;
            }
            for(i=0;i<needed_count;i++) {
                ApexElfStatus st=copy_dynamic_string(file,file_size,&info,strtab,strsz,needed_indices[i],info.needed[i]);
                if(st!=APEX_ELF_OK)return st;
            }
            info.needed_count=needed_count;
        }
        if(have_symtab) {
            ApexElfStatus st;
            if(!have_syment)return APEX_ELF_ERR_FORMAT;
            st=inspect_symbols(file,file_size,&info,symtab,syment,hash,gnu_hash,
                               versym,verneed,verneednum,verdef,verdefnum,have_versym,have_verneed,have_verdef);
            if(st!=APEX_ELF_OK)return st;
        } else if(have_syment||hash||gnu_hash||have_versym||have_verneed||have_verdef||verneednum||verdefnum)return APEX_ELF_ERR_FORMAT;

        if(have_android_relr&&has_relr) {
            if(android_relr!=relr||android_relrsz!=relrsz||android_relrent!=relrent)
                return APEX_ELF_ERR_FORMAT;
        }
        if(have_android_relr) {
            if(relr&&relr!=android_relr)return APEX_ELF_ERR_FORMAT;
            relr=android_relr;relrsz=android_relrsz;relrent=android_relrent;has_relr=1;
        }
        if(has_relr||relrsz||android_relrsz) {
            RelrCount count;ApexElfStatus st;
            if(!has_relr||!relr||!relrsz||relrent!=8u||relrsz%8u||
               relrsz/8u>UINT32_MAX)return APEX_ELF_ERR_FORMAT;
            info.has_relr=1;info.relr_vaddr=relr;info.relr_size=relrsz;
            info.relr_entry_size=relrent;info.relr_entry_count=(uint32_t)(relrsz/8u);
            count.count=0;st=visit_relr(file,file_size,&info,count_relr,&count);
            if(st!=APEX_ELF_OK)return st;
            info.relr_relocation_count=count.count;
            if(android_relrcount&&android_relrcount!=count.count)return APEX_ELF_ERR_FORMAT;
            info.relocation_count+=count.count;
            info.relative_relocation_count+=count.count;
        } else if(android_relrent!=8u||android_relrcount)return APEX_ELF_ERR_FORMAT;

        if (relasz != 0) {
            uint64_t rela_file_offset;
            if (relaent != ELF_RELA_ENTRY_SIZE ||
                !vaddr_to_file_offset(&info, rela, relasz, &rela_file_offset))
                return APEX_ELF_ERR_FORMAT;
            info.rela_vaddr = rela;
            info.rela_size = relasz;
            info.rela_entry_size = relaent;
            {
                ApexElfStatus status = inspect_rela_table(
                    file, file_size, &info, rela, relasz);
                if (status != APEX_ELF_OK) return status;
            }
        }

        if(pltrelsz!=0) {
            if(pltrel!=DT_RELA||pltrelsz%ELF_RELA_ENTRY_SIZE)
                return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
            info.jmprel_vaddr=jmprel;info.jmprel_size=pltrelsz;
            {
                ApexElfStatus status=inspect_rela_table(file,file_size,&info,jmprel,pltrelsz);
                if(status!=APEX_ELF_OK)return status;
            }
        }
        if(has_rel||relsz!=0||has_android_rel||android_relsz!=0||
           has_android_rela||android_relasz!=0||(jmprel!=0&&pltrelsz==0)) {
            if (info.unsupported_relocation_count == UINT32_MAX)
                return APEX_ELF_ERR_LIMIT;
            ++info.unsupported_relocation_count;
        }
    }

    *out = info;
    return APEX_ELF_OK;
}

static ApexElfStatus get_version(const uint8_t *f,size_t n,
 const ApexElfInfo *info,uint16_t wanted,char *version,size_t vcap,
 char *library,size_t lcap) {
    uint64_t cur=info->verneed_vaddr;uint32_t i;
    if(wanted<=1u)return APEX_ELF_OK;
    if(!info->has_verneed)return APEX_ELF_ERR_FORMAT;
    for(i=0;i<info->verneed_count;i++) {
        uint8_t vn[16];uint16_t cnt;uint32_t fileidx,auxoff,next;uint64_t aux;uint32_t j;
        if(!read_virtual(f,n,info,cur,vn,16))return APEX_ELF_ERR_RANGE;
        if(read_u16(vn)!=1u)return APEX_ELF_ERR_FORMAT;
        cnt=read_u16(vn+2);fileidx=read_u32(vn+4);auxoff=read_u32(vn+8);next=read_u32(vn+12);
        if(cnt>ELF_MAX_VERNAUX||!auxoff||cur>UINT64_MAX-auxoff)return APEX_ELF_ERR_FORMAT;
        aux=cur+auxoff;
        for(j=0;j<cnt;j++) {
            uint8_t va[16];uint16_t idx;uint32_t name,anext;ApexElfStatus st;
            if(!read_virtual(f,n,info,aux,va,16))return APEX_ELF_ERR_RANGE;
            idx=(uint16_t)(read_u16(va+6)&0x7fffu);name=read_u32(va+8);anext=read_u32(va+12);
            if(idx==wanted) {
                st=dynstr_sized(f,n,info,name,version,vcap);if(st!=APEX_ELF_OK)return st;
                return dynstr_sized(f,n,info,fileidx,library,lcap);
            }
            if(j+1u<cnt){if(!anext||aux>UINT64_MAX-anext)return APEX_ELF_ERR_FORMAT;aux+=anext;}
        }
        if(i+1u<info->verneed_count){if(!next||cur>UINT64_MAX-next)return APEX_ELF_ERR_FORMAT;cur+=next;}
    }
    return APEX_ELF_ERR_FORMAT;
}
static ApexElfStatus get_definition_version(const uint8_t *f,size_t n,
 const ApexElfInfo *info,uint16_t wanted,char *version,size_t vcap) {
    uint64_t cur=info->verdef_vaddr;uint32_t i;
    if(wanted<=1u)return APEX_ELF_OK;
    if(!info->has_verdef)return APEX_ELF_ERR_FORMAT;
    for(i=0;i<info->verdef_count;i++) {
        uint8_t vd[20];uint16_t ndx,cnt;uint32_t auxoff,next;uint64_t aux;
        if(!read_virtual(f,n,info,cur,vd,20))return APEX_ELF_ERR_RANGE;
        if(read_u16(vd)!=1u)return APEX_ELF_ERR_FORMAT;
        ndx=(uint16_t)(read_u16(vd+4)&0x7fffu);
        cnt=read_u16(vd+6);auxoff=read_u32(vd+12);next=read_u32(vd+16);
        if(!cnt||cnt>ELF_MAX_VERNAUX||!auxoff||cur>UINT64_MAX-auxoff)
            return APEX_ELF_ERR_FORMAT;
        aux=cur+auxoff;
        if(ndx==wanted) {
            uint8_t va[8];
            if(!read_virtual(f,n,info,aux,va,8))return APEX_ELF_ERR_RANGE;
            return dynstr_sized(f,n,info,read_u32(va),version,vcap);
        }
        if(i+1u<info->verdef_count) {
            if(!next||cur>UINT64_MAX-next)return APEX_ELF_ERR_FORMAT;
            cur+=next;
        }
    }
    return APEX_ELF_ERR_FORMAT;
}
ApexElfStatus apex_elf_get_symbol(const uint8_t *f,size_t n,
 const ApexElfInfo *info,uint32_t index,ApexElfSymbol *out) {
    uint8_t raw[24];uint64_t va;ApexElfStatus st;
    if(!f||!info||!out)return APEX_ELF_ERR_ARGUMENT;
    memset(out,0,sizeof(*out));
    if(!info->has_symtab||index>=info->symbol_count)return APEX_ELF_ERR_RANGE;
    if(index>(UINT64_MAX-info->symtab_vaddr)/24u)return APEX_ELF_ERR_OVERFLOW;
    va=info->symtab_vaddr+(uint64_t)index*24u;
    if(!read_virtual(f,n,info,va,raw,24))return APEX_ELF_ERR_RANGE;
    out->index=index;out->binding=(uint8_t)(raw[4]>>4);out->type=(uint8_t)(raw[4]&15u);
    out->visibility=(uint8_t)(raw[5]&3u);out->section_index=read_u16(raw+6);
    out->value=read_u64(raw+8);out->size=read_u64(raw+16);
    st=dynstr_sized(f,n,info,read_u32(raw),out->name,sizeof(out->name));
    if(st!=APEX_ELF_OK)return st;
    if(info->has_versym) {
        uint8_t b[2];uint16_t v;
        if(!read_virtual(f,n,info,info->versym_vaddr+(uint64_t)index*2u,b,2))
            return APEX_ELF_ERR_RANGE;
        v=read_u16(b);out->version_hidden=(uint8_t)((v&0x8000u)!=0);
        out->version_index=(uint16_t)(v&0x7fffu);
        if(out->section_index==ELF_SHN_UNDEF&&out->version_index>1u) {
            st=get_version(f,n,info,out->version_index,out->version_name,sizeof(out->version_name),
                           out->version_library,sizeof(out->version_library));
            if(st!=APEX_ELF_OK)return st;
        } else if(out->section_index!=ELF_SHN_UNDEF&&out->version_index>1u) {
            st=get_definition_version(f,n,info,out->version_index,
                                      out->version_name,sizeof(out->version_name));
            if(st!=APEX_ELF_OK)return st;
        }
    }
    return APEX_ELF_OK;
}
static ApexElfStatus read_implicit(const uint8_t *f,size_t n,const ApexElfInfo *info,
 uint64_t target,uint64_t *value) {
    uint32_t i;uint8_t b[8]={0,0,0,0,0,0,0,0};
    for(i=0;i<info->segment_count;i++) {
        const ApexElfSegment *sg=&info->segments[i];uint64_t d,copy,off;
        if (target < sg->virtual_address) continue;
        d = target - sg->virtual_address;
        if(d>sg->memory_size||8u>sg->memory_size-d)continue;
        if(d>=sg->file_size){*value=0;return APEX_ELF_OK;}
        copy=sg->file_size-d;if(copy>8u)copy=8u;
        if(sg->file_offset>UINT64_MAX-d)return APEX_ELF_ERR_OVERFLOW;
        off=sg->file_offset+d;if(!range_valid(n,off,copy))return APEX_ELF_ERR_RANGE;
        memcpy(b,f+(size_t)off,(size_t)copy);*value=read_u64(b);return APEX_ELF_OK;
    }
    return APEX_ELF_ERR_RANGE;
}
typedef struct {const uint8_t *f;size_t n;uint64_t bias;} RelrPre;
static ApexElfStatus relr_pre(uint64_t target,void *ctx,const ApexElfInfo *info) {
    RelrPre *p=(RelrPre*)ctx;uint64_t add;ApexElfStatus st=read_implicit(p->f,p->n,info,target,&add);
    if (st != APEX_ELF_OK) return st;
    return p->bias > UINT64_MAX - add ? APEX_ELF_ERR_OVERFLOW : APEX_ELF_OK;
}
typedef struct {uint8_t *image;size_t size;uint64_t bias;} RelrPost;
static ApexElfStatus relr_post(uint64_t target,void *ctx,const ApexElfInfo *info) {
    RelrPost *p=(RelrPost*)ctx;uint64_t off,v;
    if (target < info->min_vaddr) return APEX_ELF_ERR_RANGE;
    off = target - info->min_vaddr;
    if(off>p->size||8u>p->size-off)return APEX_ELF_ERR_RANGE;
    v=read_u64(p->image+(size_t)off);
    if(p->bias>UINT64_MAX-v)return APEX_ELF_ERR_OVERFLOW;
    write_u64(p->image+(size_t)off,p->bias+v);return APEX_ELF_OK;
}
static void copy_pt_loads(const uint8_t *f,const ApexElfInfo *info,uint8_t *image) {
    uint32_t i;memset(image,0,(size_t)info->image_size);
    for(i=0;i<info->segment_count;i++) {
        const ApexElfSegment *sg=&info->segments[i];uint64_t d=sg->virtual_address-info->min_vaddr;
        if(sg->file_size)memcpy(image+(size_t)d,f+(size_t)sg->file_offset,(size_t)sg->file_size);
    }
}
ApexElfStatus apex_elf_load_image(const uint8_t *file, size_t file_size,
                                  uint64_t load_bias, uint8_t *image,
                                  size_t image_capacity, ApexElfInfo *out) {
    ApexElfInfo info;
    ApexElfStatus status;
    uint64_t cursor;

    if (!file || !image || !out) return APEX_ELF_ERR_ARGUMENT;
    status = apex_elf_inspect(file, file_size, &info);
    if (status != APEX_ELF_OK) return status;
    if(info.unsupported_relocation_count||info.symbol_relocation_count)
        return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
    if (info.image_size > (uint64_t)image_capacity)
        return APEX_ELF_ERR_BUFFER_TOO_SMALL;

    /*
     * Preflight every relocation before touching the destination. This keeps
     * malformed targets and address overflow from leaving a partial image.
     */
    if (info.rela_size != 0) {
        uint64_t source_offset;
        if (!vaddr_to_file_offset(&info, info.rela_vaddr, info.rela_size,
                                  &source_offset) ||
            !range_valid((uint64_t)file_size, source_offset, info.rela_size))
            return APEX_ELF_ERR_RANGE;
        for (cursor = 0; cursor < info.rela_size;
             cursor += ELF_RELA_ENTRY_SIZE) {
            const uint8_t *entry = file + (size_t)source_offset + (size_t)cursor;
            uint64_t target = read_u64(entry);
            uint64_t relocation_info = read_u64(entry + 8);
            uint32_t relocation_type = (uint32_t)relocation_info;
            uint32_t symbol = (uint32_t)(relocation_info >> 32);
            int64_t addend = (int64_t)read_u64(entry + 16);
            uint64_t ignored_value;
            if (relocation_type == 0) continue;
            if (relocation_type != DT_RELA_AARCH64_RELATIVE || symbol != 0)
                return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
            if (!vaddr_in_segments(&info, target, 8))
                return APEX_ELF_ERR_RANGE;
            if (!add_signed_u64(load_bias, addend, &ignored_value))
                return APEX_ELF_ERR_OVERFLOW;
        }
    }

    if(info.has_relr) {
        RelrPre ctx;ctx.f=file;ctx.n=file_size;ctx.bias=load_bias;
        {
            ApexElfStatus st=visit_relr(file,file_size,&info,relr_pre,&ctx);
            if(st!=APEX_ELF_OK)return st;
        }
    }
    copy_pt_loads(file,&info,image);

    if (info.rela_size != 0) {
        uint64_t table_offset = info.rela_vaddr - info.min_vaddr;
        for (cursor = 0; cursor < info.rela_size;
             cursor += ELF_RELA_ENTRY_SIZE) {
            const uint8_t *entry = image + (size_t)table_offset + (size_t)cursor;
            uint64_t target = read_u64(entry);
            uint64_t relocation_info = read_u64(entry + 8);
            uint32_t relocation_type = (uint32_t)relocation_info;
            uint32_t symbol = (uint32_t)(relocation_info >> 32);
            int64_t addend = (int64_t)read_u64(entry + 16);
            uint64_t relocated_value;
            uint64_t destination_offset;

            if (relocation_type == 0) continue;
            if (relocation_type != DT_RELA_AARCH64_RELATIVE || symbol != 0)
                return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
            if (target < info.min_vaddr ||
                target - info.min_vaddr > info.image_size ||
                8u > info.image_size - (target - info.min_vaddr))
                return APEX_ELF_ERR_RANGE;
            if (!add_signed_u64(load_bias, addend, &relocated_value))
                return APEX_ELF_ERR_OVERFLOW;
            destination_offset = target - info.min_vaddr;
            write_u64(image + (size_t)destination_offset, relocated_value);
        }
    }
    if(info.has_relr) {
        RelrPost ctx;ctx.image=image;ctx.size=(size_t)info.image_size;ctx.bias=load_bias;
        {
            ApexElfStatus st=visit_relr(file,file_size,&info,relr_post,&ctx);
            if(st!=APEX_ELF_OK)return st;
        }
    }


    info.load_bias = load_bias;
    info.loaded = 1;
    *out = info;
    return APEX_ELF_OK;
}

static ApexElfStatus mark_used_symbols(const uint8_t *f,size_t n,
 const ApexElfInfo *info,uint64_t va,uint64_t size,uint8_t *used) {
    uint64_t off,c;if(!size)return APEX_ELF_OK;
    if(size%24u||!vaddr_to_file_offset(info,va,size,&off)||!range_valid(n,off,size))
        return APEX_ELF_ERR_RANGE;
    for(c=0;c<size;c+=24u) {
        uint64_t ri=read_u64(f+(size_t)(off+c)+8u);
        uint32_t type=(uint32_t)ri,sym=(uint32_t)(ri>>32);
        if(type==257u||type==1025u||type==1026u) {
            if(!info->has_symtab||sym>=info->symbol_count)return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
            used[sym]=1;
        } else if(type!=0&&type!=1027u)return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
        else if(type==1027u&&sym)return APEX_ELF_ERR_FORMAT;
    }
    return APEX_ELF_OK;
}
static ApexElfStatus preflight_rela(const uint8_t *f,size_t n,const ApexElfInfo *info,
 uint64_t va,uint64_t size,uint64_t bias,const uint64_t *symbols) {
    uint64_t off,c;if(!size)return APEX_ELF_OK;
    if(size%24u||!vaddr_to_file_offset(info,va,size,&off)||!range_valid(n,off,size))
        return APEX_ELF_ERR_RANGE;
    for(c=0;c<size;c+=24u) {
        const uint8_t *e=f+(size_t)(off+c);uint64_t target=read_u64(e),ri=read_u64(e+8),v=0;
        uint32_t type=(uint32_t)ri,sym=(uint32_t)(ri>>32);
        int64_t add=(int64_t)read_u64(e+16);
        if (!type) continue;
        if (!vaddr_in_segments(info, target, 8)) return APEX_ELF_ERR_RANGE;
        if(type==1027u) {
            if(sym)return APEX_ELF_ERR_FORMAT;
            if(!add_signed_u64(bias,add,&v))return APEX_ELF_ERR_OVERFLOW;
        } else if(type==257u||type==1025u||type==1026u) {
            if(sym>=info->symbol_count)return APEX_ELF_ERR_RANGE;
            if(!add_signed_u64(symbols[sym],add,&v))return APEX_ELF_ERR_OVERFLOW;
        } else return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
    }
    return APEX_ELF_OK;
}
static void apply_rela(const uint8_t *f,const ApexElfInfo *info,uint64_t va,
 uint64_t size,uint64_t bias,const uint64_t *symbols,uint8_t *image) {
    uint64_t off,c;if(!size||!vaddr_to_file_offset(info,va,size,&off))return;
    for(c=0;c<size;c+=24u) {
        const uint8_t *e=f+(size_t)(off+c);uint64_t target=read_u64(e),ri=read_u64(e+8),v=0;
        uint32_t type=(uint32_t)ri,sym=(uint32_t)(ri>>32);
        int64_t add=(int64_t)read_u64(e+16);if(!type)continue;
        if(type==1027u)(void)add_signed_u64(bias,add,&v);
        else (void)add_signed_u64(symbols[sym],add,&v);
        write_u64(image+(size_t)(target-info->min_vaddr),v);
    }
}
ApexElfStatus apex_elf_load_image_resolved(const uint8_t *f,size_t n,uint64_t bias,
 ApexElfSymbolResolver resolver,void *resolver_ctx,uint8_t *image,size_t capacity,
 ApexElfInfo *out) {
    ApexElfInfo info;ApexElfStatus st;uint8_t *used=NULL;uint64_t *values=NULL;uint32_t i;
    if(!f||!image||!out)return APEX_ELF_ERR_ARGUMENT;
    st=apex_elf_inspect(f,n,&info);if(st!=APEX_ELF_OK)return st;
    if(info.unsupported_relocation_count)return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
    if(info.image_size>capacity)return APEX_ELF_ERR_BUFFER_TOO_SMALL;
    if(info.symbol_count) {
        used=(uint8_t*)calloc(info.symbol_count,1);
        values=(uint64_t*)calloc(info.symbol_count,sizeof(uint64_t));
        if(!used||!values){st=APEX_ELF_ERR_LIMIT;goto done;}
    }
    st=mark_used_symbols(f,n,&info,info.rela_vaddr,info.rela_size,used);
    if(st!=APEX_ELF_OK)goto done;
    st=mark_used_symbols(f,n,&info,info.jmprel_vaddr,info.jmprel_size,used);
    if(st!=APEX_ELF_OK)goto done;
    for(i=0;i<info.symbol_count;i++)if(used[i]) {
        ApexElfSymbol sym;uint64_t val=0;
        st=apex_elf_get_symbol(f,n,&info,i,&sym);if(st!=APEX_ELF_OK)goto done;
        if(sym.section_index==ELF_SHN_UNDEF) {
            if(sym.binding==ELF_STB_WEAK) {
                if(resolver&&resolver(resolver_ctx,&sym,&val))values[i]=val;
            } else {
                if(!resolver||!resolver(resolver_ctx,&sym,&val)){st=APEX_ELF_ERR_SYMBOL;goto done;}
                values[i]=val;
            }
        } else if(sym.section_index==ELF_SHN_ABS)values[i]=sym.value;
        else if(sym.section_index>=ELF_SHN_LORESERVE){st=APEX_ELF_ERR_UNSUPPORTED_RELOCATION;goto done;}
        else {
            if(sym.value>INT64_MAX||!add_signed_u64(bias,(int64_t)sym.value,&values[i])) {
                st=APEX_ELF_ERR_OVERFLOW;goto done;
            }
        }
    }
    st=preflight_rela(f,n,&info,info.rela_vaddr,info.rela_size,bias,values);
    if(st!=APEX_ELF_OK)goto done;
    st=preflight_rela(f,n,&info,info.jmprel_vaddr,info.jmprel_size,bias,values);
    if(st!=APEX_ELF_OK)goto done;
    if(info.has_relr) {
        RelrPre ctx;ctx.f=f;ctx.n=n;ctx.bias=bias;
        st=visit_relr(f,n,&info,relr_pre,&ctx);if(st!=APEX_ELF_OK)goto done;
    }
    copy_pt_loads(f,&info,image);
    apply_rela(f,&info,info.rela_vaddr,info.rela_size,bias,values,image);
    apply_rela(f,&info,info.jmprel_vaddr,info.jmprel_size,bias,values,image);
    if(info.has_relr) {
        RelrPost ctx;ctx.image=image;ctx.size=(size_t)info.image_size;ctx.bias=bias;
        st=visit_relr(f,n,&info,relr_post,&ctx);if(st!=APEX_ELF_OK)goto done;
    }
    info.load_bias=bias;info.loaded=1;*out=info;st=APEX_ELF_OK;
done: free(used);free(values);return st;
}

ApexElfStatus apex_elf_get_init_functions(const ApexElfInfo *info,
    const uint8_t *image, size_t image_capacity,
    uint64_t *out_functions, size_t function_capacity, size_t *out_count) {
    uint64_t array_offset = 0u, index;
    size_t required = 0u, written = 0u;

    if (out_count != NULL) *out_count = 0u;
    if (info == NULL || image == NULL || out_count == NULL ||
        (function_capacity != 0u && out_functions == NULL) || !info->loaded)
        return APEX_ELF_ERR_ARGUMENT;
    if (info->image_size > (uint64_t)image_capacity)
        return APEX_ELF_ERR_BUFFER_TOO_SMALL;
    if (!info->has_init && info->init_vaddr != 0u)
        return APEX_ELF_ERR_FORMAT;
    if (!info->has_init_array && info->init_array_size != 0u)
        return APEX_ELF_ERR_FORMAT;

    if (info->has_init && info->init_vaddr != 0u) {
        if ((info->init_vaddr & 3u) != 0u ||
            !vaddr_in_executable_segment(info, info->init_vaddr, 4u))
            return APEX_ELF_ERR_RANGE;
        if (info->load_bias > UINT64_MAX - info->init_vaddr)
            return APEX_ELF_ERR_OVERFLOW;
        ++required;
    }

    if (info->has_init_array) {
        if ((info->init_array_size % ELF_INIT_ARRAY_ENTRY_SIZE) != 0u)
            return APEX_ELF_ERR_FORMAT;
        if (info->init_array_size != 0u) {
            if (info->init_array_vaddr < info->min_vaddr)
                return APEX_ELF_ERR_FORMAT;
            array_offset = info->init_array_vaddr - info->min_vaddr;
            if (array_offset > info->image_size ||
                info->init_array_size > info->image_size - array_offset)
                return APEX_ELF_ERR_RANGE;
        }
        for (index = 0u; index < info->init_array_size;
             index += ELF_INIT_ARRAY_ENTRY_SIZE) {
            uint64_t function = read_u64(image + (size_t)(array_offset + index));
            if (function == 0u || function == UINT64_MAX) continue;
            if ((function & 3u) != 0u) return APEX_ELF_ERR_FORMAT;
            if (required == SIZE_MAX) return APEX_ELF_ERR_OVERFLOW;
            ++required;
        }
    }

    *out_count = required;
    if (required > function_capacity) return APEX_ELF_ERR_BUFFER_TOO_SMALL;

    if (info->has_init && info->init_vaddr != 0u)
        out_functions[written++] = info->load_bias + info->init_vaddr;
    if (info->has_init_array) {
        for (index = 0u; index < info->init_array_size;
             index += ELF_INIT_ARRAY_ENTRY_SIZE) {
            uint64_t function = read_u64(image + (size_t)(array_offset + index));
            if (function == 0u || function == UINT64_MAX) continue;
            out_functions[written++] = function;
        }
    }
    return APEX_ELF_OK;
}

ApexElfStatus apex_elf_get_tls_template(const ApexElfInfo *info,
    const uint8_t *image, size_t image_capacity,
    uint8_t *out_template, size_t template_capacity, size_t *out_size) {
    uint64_t image_offset;
    size_t file_size, memory_size;

    if (out_size != NULL) *out_size = 0u;
    if (info == NULL || image == NULL || out_size == NULL || !info->loaded)
        return APEX_ELF_ERR_ARGUMENT;
    if (!info->has_tls) return APEX_ELF_ERR_FORMAT;
    if (info->image_size > (uint64_t)image_capacity)
        return APEX_ELF_ERR_BUFFER_TOO_SMALL;
    if (info->tls_file_size > info->tls_memory_size)
        return APEX_ELF_ERR_FORMAT;
    if (info->tls_file_size > (uint64_t)SIZE_MAX ||
        info->tls_memory_size > (uint64_t)SIZE_MAX)
        return APEX_ELF_ERR_LIMIT;
    if (info->tls_vaddr < info->min_vaddr)
        return APEX_ELF_ERR_FORMAT;

    file_size = (size_t)info->tls_file_size;
    memory_size = (size_t)info->tls_memory_size;
    *out_size = memory_size;
    if (memory_size > template_capacity ||
        (memory_size != 0u && out_template == NULL))
        return APEX_ELF_ERR_BUFFER_TOO_SMALL;

    image_offset = info->tls_vaddr - info->min_vaddr;
    if (image_offset > info->image_size ||
        info->tls_memory_size > info->image_size - image_offset ||
        info->tls_memory_size > (uint64_t)image_capacity ||
        !vaddr_in_segments(info, info->tls_vaddr, info->tls_memory_size))
        return APEX_ELF_ERR_RANGE;

    if (file_size != 0u)
        memmove(out_template, image + (size_t)image_offset, file_size);
    if (memory_size > file_size)
        memset(out_template + file_size, 0, memory_size - file_size);
    return APEX_ELF_OK;
}

const char *apex_elf_status_string(ApexElfStatus status) {
    switch (status) {
        case APEX_ELF_OK: return "ok";
        case APEX_ELF_ERR_ARGUMENT: return "invalid argument";
        case APEX_ELF_ERR_SHORT_FILE: return "truncated ELF header";
        case APEX_ELF_ERR_FORMAT: return "invalid ELF format";
        case APEX_ELF_ERR_ARCH: return "ELF is not AArch64";
        case APEX_ELF_ERR_RANGE: return "ELF range is out of bounds";
        case APEX_ELF_ERR_LIMIT: return "ELF exceeds parser limits";
        case APEX_ELF_ERR_BUFFER_TOO_SMALL: return "guest image buffer too small";
        case APEX_ELF_ERR_UNSUPPORTED_RELOCATION:
            return "symbol or packed relocation is not supported";
        case APEX_ELF_ERR_OVERFLOW: return "ELF address overflow";
        case APEX_ELF_ERR_SYMBOL: return "required dynamic symbol could not be resolved";
        default: return "unknown ELF error";
    }
}
