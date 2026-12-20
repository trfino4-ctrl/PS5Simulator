#include "android_elf.h"

#include <limits.h>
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
    PF_X = 1,
    DT_NULL = 0,
    DT_NEEDED = 1,
    DT_STRTAB = 5,
    DT_RELA = 7,
    DT_RELASZ = 8,
    DT_RELAENT = 9,
    DT_STRSZ = 10,
    DT_SONAME = 14,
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

static ApexElfStatus inspect_rela_table(const uint8_t *file, size_t file_size,
                                        ApexElfInfo *info, uint64_t address,
                                        uint64_t size, int force_unsupported) {
    uint64_t file_offset;
    uint64_t cursor;
    if (size == 0) return APEX_ELF_OK;
    if (size % ELF_RELA_ENTRY_SIZE != 0 ||
        !vaddr_to_file_offset(info, address, size, &file_offset) ||
        !range_valid((uint64_t)file_size, file_offset, size))
        return APEX_ELF_ERR_RANGE;

    for (cursor = 0; cursor < size; cursor += ELF_RELA_ENTRY_SIZE) {
        const uint8_t *entry = file + (size_t)(file_offset + cursor);
        uint64_t target = read_u64(entry);
        uint64_t relocation_info = read_u64(entry + 8);
        uint32_t type = (uint32_t)relocation_info;
        uint32_t symbol = (uint32_t)(relocation_info >> 32);

        if (type == 0) continue; /* R_AARCH64_NONE */
        if (!vaddr_in_segments(info, target, 8)) return APEX_ELF_ERR_RANGE;
        if (info->relocation_count == UINT32_MAX) return APEX_ELF_ERR_LIMIT;
        ++info->relocation_count;

        /* Keep a type-specific inventory even when the loader cannot apply
           the relocation yet. This makes unsupported imports measurable. */
        if (type == 257u) {
            if (info->absolute64_relocation_count == UINT32_MAX)
                return APEX_ELF_ERR_LIMIT;
            ++info->absolute64_relocation_count;
        } else if (type == 1025u) {
            if (info->glob_dat_relocation_count == UINT32_MAX)
                return APEX_ELF_ERR_LIMIT;
            ++info->glob_dat_relocation_count;
        } else if (type == 1026u) {
            if (info->jump_slot_relocation_count == UINT32_MAX)
                return APEX_ELF_ERR_LIMIT;
            ++info->jump_slot_relocation_count;
        }

        if (!force_unsupported && type == DT_RELA_AARCH64_RELATIVE &&
            symbol == 0) {
            if (info->relative_relocation_count == UINT32_MAX)
                return APEX_ELF_ERR_LIMIT;
            ++info->relative_relocation_count;
        } else {
            if (info->unsupported_relocation_count == UINT32_MAX)
                return APEX_ELF_ERR_LIMIT;
            ++info->unsupported_relocation_count;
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
    uint64_t strtab = 0;
    uint64_t strsz = 0;
    uint64_t soname_index = UINT64_MAX;
    uint64_t needed_indices[APEX_ELF_MAX_NEEDED];
    uint32_t needed_count = 0;
    uint64_t rela = 0;
    uint64_t relasz = 0;
    uint64_t relaent = ELF_RELA_ENTRY_SIZE;
    uint64_t jmprel = 0;
    uint64_t pltrelsz = 0;
    uint64_t pltrel = 0;
    uint64_t relsz = 0;
    uint64_t relrsz = 0;
    uint64_t android_relsz = 0;
    uint64_t android_relasz = 0;
    int has_rel = 0;
    int has_relr = 0;
    int has_android_rel = 0;
    int has_android_rela = 0;
    uint32_t i;
    int dynamic_terminated = 0;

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
                case DT_STRTAB: strtab = value; have_strtab = 1; break;
                case DT_STRSZ: strsz = value; have_strsz = 1; break;
                case DT_SONAME: soname_index = value; break;
                case DT_RELA: rela = value; break;
                case DT_RELASZ: relasz = value; break;
                case DT_RELAENT: relaent = value; break;
                case DT_JMPREL: jmprel = value; break;
                case DT_PLTRELSZ: pltrelsz = value; break;
                case DT_PLTREL: pltrel = value; break;
                case DT_REL: has_rel = 1; break;
                case DT_RELSZ: relsz = value; break;
                case DT_RELR: has_relr = 1; break;
                case DT_RELRSZ: relrsz = value; break;
                case DT_ANDROID_REL: has_android_rel = 1; break;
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

        if (needed_count != 0 || soname_index != UINT64_MAX) {
            if (!have_strtab || !have_strsz || strsz == 0)
                return APEX_ELF_ERR_FORMAT;
            if (!vaddr_in_segments(&info, strtab, strsz))
                return APEX_ELF_ERR_RANGE;
            if (soname_index != UINT64_MAX) {
                ApexElfStatus status = copy_dynamic_string(
                    file, file_size, &info, strtab, strsz, soname_index,
                    info.soname);
                if (status != APEX_ELF_OK) return status;
            }
            for (i = 0; i < needed_count; ++i) {
                ApexElfStatus status = copy_dynamic_string(
                    file, file_size, &info, strtab, strsz, needed_indices[i],
                    info.needed[i]);
                if (status != APEX_ELF_OK) return status;
            }
            info.needed_count = needed_count;
        }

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
                    file, file_size, &info, rela, relasz, 0);
                if (status != APEX_ELF_OK) return status;
            }
        }

        if (pltrelsz != 0) {
            if (pltrel != DT_RELA || pltrelsz % ELF_RELA_ENTRY_SIZE != 0)
                return APEX_ELF_ERR_UNSUPPORTED_RELOCATION;
            {
                ApexElfStatus status = inspect_rela_table(
                    file, file_size, &info, jmprel, pltrelsz, 1);
                if (status != APEX_ELF_OK) return status;
            }
        }
        if (has_rel || relsz != 0 || has_relr || relrsz != 0 ||
            has_android_rel || android_relsz != 0 ||
            has_android_rela || android_relasz != 0 ||
            (jmprel != 0 && pltrelsz == 0)) {
            if (info.unsupported_relocation_count == UINT32_MAX)
                return APEX_ELF_ERR_LIMIT;
            ++info.unsupported_relocation_count;
        }
    }

    *out = info;
    return APEX_ELF_OK;
}

ApexElfStatus apex_elf_load_image(const uint8_t *file, size_t file_size,
                                  uint64_t load_bias, uint8_t *image,
                                  size_t image_capacity, ApexElfInfo *out) {
    ApexElfInfo info;
    ApexElfStatus status;
    uint32_t i;
    uint64_t cursor;

    if (!file || !image || !out) return APEX_ELF_ERR_ARGUMENT;
    status = apex_elf_inspect(file, file_size, &info);
    if (status != APEX_ELF_OK) return status;
    if (info.unsupported_relocation_count != 0)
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

    memset(image, 0, (size_t)info.image_size);
    for (i = 0; i < info.segment_count; ++i) {
        const ApexElfSegment *segment = &info.segments[i];
        uint64_t destination_offset = segment->virtual_address - info.min_vaddr;
        if (segment->file_size != 0) {
            memcpy(image + (size_t)destination_offset,
                   file + (size_t)segment->file_offset,
                   (size_t)segment->file_size);
        }
    }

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

    info.load_bias = load_bias;
    info.loaded = 1;
    *out = info;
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
        default: return "unknown ELF error";
    }
}
