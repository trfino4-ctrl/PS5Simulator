#ifndef APEX_ANDROID_ELF_H
#define APEX_ANDROID_ELF_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ELF_MAX_SEGMENTS 32u
#define APEX_ELF_MAX_PHDRS 128u
#define APEX_ELF_MAX_NEEDED 16u
#define APEX_ELF_NAME_CAPACITY 96u
#define APEX_ELF_MAX_SYMBOLS 65536u
#define APEX_ELF_SYMBOL_NAME_CAPACITY 128u
#define APEX_ELF_VERSION_NAME_CAPACITY 64u

typedef enum {
    APEX_ELF_OK = 0,
    APEX_ELF_ERR_ARGUMENT = -200,
    APEX_ELF_ERR_SHORT_FILE = -201,
    APEX_ELF_ERR_FORMAT = -202,
    APEX_ELF_ERR_ARCH = -203,
    APEX_ELF_ERR_RANGE = -204,
    APEX_ELF_ERR_LIMIT = -205,
    APEX_ELF_ERR_BUFFER_TOO_SMALL = -206,
    APEX_ELF_ERR_UNSUPPORTED_RELOCATION = -207,
    APEX_ELF_ERR_OVERFLOW = -208,
    APEX_ELF_ERR_SYMBOL = -209
} ApexElfStatus;

typedef struct {
    uint64_t file_offset;
    uint64_t virtual_address;
    uint64_t file_size;
    uint64_t memory_size;
    uint64_t alignment;
    uint32_t flags;
} ApexElfSegment;

typedef struct {
    uint64_t min_vaddr;
    uint64_t max_vaddr;
    uint64_t image_size;
    uint64_t entry;
    uint64_t load_bias;
    uint64_t dynamic_vaddr;
    uint64_t dynamic_size;
    uint64_t init_vaddr;
    uint64_t init_array_vaddr;
    uint64_t init_array_size;
    uint64_t tls_vaddr;
    uint64_t tls_file_size;
    uint64_t tls_memory_size;
    uint64_t tls_alignment; /* PT_TLS p_align; 0/1 is normalized to 1. */
    uint64_t tls_alignment_skew; /* PT_TLS p_vaddr modulo effective alignment. */
    uint64_t rela_vaddr;
    uint64_t rela_size;
    uint64_t rela_entry_size;
    uint64_t jmprel_vaddr, jmprel_size;
    uint64_t relr_vaddr, relr_size, relr_entry_size;
    uint64_t symtab_vaddr, strtab_vaddr, strtab_size;
    uint64_t versym_vaddr, verneed_vaddr, verdef_vaddr;
    uint32_t verneed_count, verdef_count, symbol_count, undefined_symbol_count;
    uint32_t relr_entry_count, relr_relocation_count, symbol_relocation_count;
    uint32_t relocation_count;
    uint32_t relative_relocation_count;
    uint32_t absolute64_relocation_count;
    uint32_t glob_dat_relocation_count;
    uint32_t jump_slot_relocation_count;
    uint32_t unsupported_relocation_count;
    uint32_t segment_count;
    uint32_t needed_count;
    uint16_t elf_type;
    uint16_t machine;
    uint8_t has_dynamic, loaded;
    uint8_t has_init, has_init_array, has_tls;
    uint8_t has_symtab, has_versym, has_verneed, has_verdef, has_relr;
    char soname[APEX_ELF_NAME_CAPACITY];
    char needed[APEX_ELF_MAX_NEEDED][APEX_ELF_NAME_CAPACITY];
    ApexElfSegment segments[APEX_ELF_MAX_SEGMENTS];
} ApexElfInfo; 

typedef struct {
    uint32_t index;
    uint64_t value, size;
    uint16_t section_index, version_index;
    uint8_t binding, type, visibility, version_hidden;
    char name[APEX_ELF_SYMBOL_NAME_CAPACITY];
    char version_name[APEX_ELF_VERSION_NAME_CAPACITY];
    char version_library[APEX_ELF_NAME_CAPACITY];
} ApexElfSymbol;
typedef int (*ApexElfSymbolResolver)(void *context,
    const ApexElfSymbol *symbol, uint64_t *resolved_guest_address);


/*
 * Inspect an ELF64 little-endian AArch64 ET_DYN/ET_EXEC image.
 * This only parses metadata; it never maps or executes guest code.
 */
ApexElfStatus apex_elf_inspect(const uint8_t *file, size_t file_size,
                               ApexElfInfo *out);

/*
 * Basic staging supports R_AARCH64_RELATIVE and standard/Android RELR.
 * Symbol-based and other unsupported relocation tables fail closed.
 */
ApexElfStatus apex_elf_load_image(const uint8_t *file, size_t file_size,
                                  uint64_t load_bias, uint8_t *image,
                                  size_t image_capacity, ApexElfInfo *out);
ApexElfStatus apex_elf_get_symbol(const uint8_t *file, size_t file_size,
    const ApexElfInfo *info, uint32_t index, ApexElfSymbol *out);
/* Resolver returns a guest address, not a host pointer. The resolved loader
 * handles ABS64/GLOB_DAT/JUMP_SLOT and leaves image untouched on failure. */
ApexElfStatus apex_elf_load_image_resolved(const uint8_t *file,size_t file_size,
    uint64_t load_bias,ApexElfSymbolResolver resolver,void *resolver_context,
    uint8_t *image,size_t image_capacity,ApexElfInfo *out);
/* Read DT_INIT followed by relocated DT_INIT_ARRAY entries from a loaded image.
 * Zero and -1 array sentinels are skipped. The caller must check that every
 * returned guest address is executable in the complete process address space. */
ApexElfStatus apex_elf_get_init_functions(const ApexElfInfo *info,
    const uint8_t *loaded_image, size_t image_capacity,
    uint64_t *out_functions, size_t function_capacity, size_t *out_count);
/* Materialize a validated PT_TLS template from the relocated guest image.
 * The result contains p_filesz bytes followed by a zero-filled p_memsz tail.
 * This does not allocate per-thread TLS or construct a TCB/DTV. */
ApexElfStatus apex_elf_get_tls_template(const ApexElfInfo *info,
    const uint8_t *loaded_image, size_t image_capacity,
    uint8_t *out_template, size_t template_capacity, size_t *out_size);

const char *apex_elf_status_string(ApexElfStatus status);

#ifdef __cplusplus
}
#endif

#endif
