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
    APEX_ELF_ERR_OVERFLOW = -208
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
    uint64_t rela_vaddr;
    uint64_t rela_size;
    uint64_t rela_entry_size;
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
    uint8_t has_dynamic;
    uint8_t loaded;
    char soname[APEX_ELF_NAME_CAPACITY];
    char needed[APEX_ELF_MAX_NEEDED][APEX_ELF_NAME_CAPACITY];
    ApexElfSegment segments[APEX_ELF_MAX_SEGMENTS];
} ApexElfInfo;

/*
 * Inspect an ELF64 little-endian AArch64 ET_DYN/ET_EXEC image.
 * This only parses metadata; it never maps or executes guest code.
 */
ApexElfStatus apex_elf_inspect(const uint8_t *file, size_t file_size,
                               ApexElfInfo *out);

/*
 * Stage PT_LOAD segments into a caller-owned guest image buffer and apply
 * R_AARCH64_RELATIVE RELA entries. load_bias is the runtime guest address
 * bias (runtime address = load_bias + ELF virtual address).
 *
 * Any symbol-based, PLT, REL, RELR, Android-packed, or text relocation is
 * rejected before the output image is modified. This is not a dynamic linker.
 */
ApexElfStatus apex_elf_load_image(const uint8_t *file, size_t file_size,
                                  uint64_t load_bias, uint8_t *image,
                                  size_t image_capacity, ApexElfInfo *out);

const char *apex_elf_status_string(ApexElfStatus status);

#ifdef __cplusplus
}
#endif

#endif
