#include "android_elf.h"

#include <stdio.h>
#include <string.h>

#define FIXTURE_SIZE 0x300u
#define DYNAMIC_OFFSET 0x180u
#define STRINGS_OFFSET 0x230u
#define RELA_OFFSET 0x280u
#define RELATIVE_RELOCATION 1027u

static int failures = 0;
#define CHECK(condition, message) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL: %s (line %d)\n", message, __LINE__); \
        ++failures; \
    } \
} while (0)

static void put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *p, uint32_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void put64(uint8_t *p, uint64_t value) {
    put32(p, (uint32_t)value);
    put32(p + 4, (uint32_t)(value >> 32));
}

static void put_dynamic(uint8_t *file, unsigned index,
                        uint64_t tag, uint64_t value) {
    uint8_t *entry = file + DYNAMIC_OFFSET + index * 16u;
    put64(entry, tag);
    put64(entry + 8, value);
}

static void make_fixture(uint8_t file[FIXTURE_SIZE]) {
    uint8_t *ph;
    memset(file, 0, FIXTURE_SIZE);
    file[0] = 0x7f; file[1] = 'E'; file[2] = 'L'; file[3] = 'F';
    file[4] = 2; file[5] = 1; file[6] = 1;
    put16(file + 16, 3);       /* ET_DYN */
    put16(file + 18, 183);     /* EM_AARCH64 */
    put32(file + 20, 1);
    put64(file + 24, 0x100);
    put64(file + 32, 64);
    put16(file + 52, 64);
    put16(file + 54, 56);
    put16(file + 56, 2);

    ph = file + 64;
    put32(ph, 1);              /* PT_LOAD */
    put32(ph + 4, 7);          /* PF_R | PF_W | PF_X */
    put64(ph + 8, 0);
    put64(ph + 16, 0);
    put64(ph + 32, FIXTURE_SIZE);
    put64(ph + 40, 0x400);
    put64(ph + 48, 0x1000);

    ph += 56;
    put32(ph, 2);              /* PT_DYNAMIC */
    put32(ph + 4, 6);
    put64(ph + 8, DYNAMIC_OFFSET);
    put64(ph + 16, DYNAMIC_OFFSET);
    put64(ph + 32, 8u * 16u);
    put64(ph + 40, 8u * 16u);
    put64(ph + 48, 8);

    put_dynamic(file, 0, 5, STRINGS_OFFSET); /* DT_STRTAB */
    put_dynamic(file, 1, 10, 20);            /* DT_STRSZ */
    put_dynamic(file, 2, 14, 1);             /* DT_SONAME */
    put_dynamic(file, 3, 1, 12);             /* DT_NEEDED */
    put_dynamic(file, 4, 7, RELA_OFFSET);    /* DT_RELA */
    put_dynamic(file, 5, 8, 24);             /* DT_RELASZ */
    put_dynamic(file, 6, 9, 24);             /* DT_RELAENT */
    put_dynamic(file, 7, 0, 0);              /* DT_NULL */

    memcpy(file + STRINGS_OFFSET, "\0libdemo.so\0libc.so\0", 20);
    put64(file + RELA_OFFSET, 0x300);        /* target in zero-fill BSS */
    put64(file + RELA_OFFSET + 8, RELATIVE_RELOCATION);
    put64(file + RELA_OFFSET + 16, 0x55);
}

static uint64_t get64(const uint8_t *p) {
    return (uint64_t)p[0] | ((uint64_t)p[1] << 8) |
           ((uint64_t)p[2] << 16) | ((uint64_t)p[3] << 24) |
           ((uint64_t)p[4] << 32) | ((uint64_t)p[5] << 40) |
           ((uint64_t)p[6] << 48) | ((uint64_t)p[7] << 56);
}

static void test_inspection_and_relative_load(void) {
    uint8_t file[FIXTURE_SIZE];
    uint8_t image[0x400];
    ApexElfInfo info;
    ApexElfStatus status;
    make_fixture(file);
    memset(image, 0xcc, sizeof(image));

    status = apex_elf_inspect(file, sizeof(file), &info);
    CHECK(status == APEX_ELF_OK, "valid AArch64 ELF64 is inspected");
    CHECK(info.machine == 183 && info.elf_type == 3, "machine and ELF type are reported");
    CHECK(info.segment_count == 1 && info.image_size == sizeof(image),
          "PT_LOAD memory image size is derived");
    CHECK(info.has_dynamic, "PT_DYNAMIC is detected");
    CHECK(strcmp(info.soname, "libdemo.so") == 0, "DT_SONAME is read");
    CHECK(info.needed_count == 1 && strcmp(info.needed[0], "libc.so") == 0,
          "DT_NEEDED dependency is read");
    CHECK(info.relocation_count == 1 && info.relative_relocation_count == 1,
          "relative RELA relocation is identified");
    CHECK(info.unsupported_relocation_count == 0,
          "fixture has no unsupported relocations");

    status = apex_elf_load_image(file, sizeof(file), 0x100000,
                                 image, sizeof(image), &info);
    CHECK(status == APEX_ELF_OK, "PT_LOAD image is staged");
    CHECK(info.loaded && info.load_bias == 0x100000,
          "load result records guest load bias");
    CHECK(get64(image + 0x300) == 0x100055,
          "R_AARCH64_RELATIVE is applied to BSS target");
    CHECK(image[0x3ff] == 0, "PT_LOAD memory tail is zero-filled");
}

static void test_rejects_bad_headers_and_ranges(void) {
    uint8_t file[FIXTURE_SIZE];
    ApexElfInfo info;
    make_fixture(file);
    CHECK(apex_elf_inspect(file, 20, &info) == APEX_ELF_ERR_SHORT_FILE,
          "short ELF header is rejected");

    make_fixture(file);
    put16(file + 18, 62); /* x86-64 */
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_ARCH,
          "wrong ELF machine is rejected");

    make_fixture(file);
    put64(file + 64 + 40, 0x100); /* PT_LOAD memsz smaller than filesz */
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "filesz larger than memsz is rejected");

    make_fixture(file);
    put64(file + 32, UINT64_MAX - 8);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "overflowing program-header table is rejected");

    make_fixture(file);
    put64(file + 64 + 56 + 16, 0x500); /* PT_DYNAMIC vaddr outside PT_LOAD */
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "dynamic segment outside a loadable range is rejected");
}

static void test_rejects_unsupported_relocations_without_writing(void) {
    uint8_t file[FIXTURE_SIZE];
    uint8_t image[0x400];
    ApexElfInfo info;
    make_fixture(file);
    put64(file + RELA_OFFSET + 8, 257); /* R_AARCH64_ABS64 needs symbol lookup */
    memset(image, 0xa5, sizeof(image));

    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "symbol relocation remains inspectable");
    CHECK(info.unsupported_relocation_count == 1,
          "symbol relocation is counted as unsupported");
    CHECK(apex_elf_load_image(file, sizeof(file), 0x100000,
                              image, sizeof(image), &info) ==
          APEX_ELF_ERR_UNSUPPORTED_RELOCATION,
          "loader rejects unresolved symbol relocation");
    CHECK(image[0] == 0xa5 && image[0x300] == 0xa5,
          "unsupported relocation is rejected before output is modified");
}

static void test_relocation_type_inventory(void) {
    uint8_t file[FIXTURE_SIZE];
    ApexElfInfo info;

    make_fixture(file);
    put64(file + RELA_OFFSET + 8, (UINT64_C(1) << 32) | 257u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "ABS64 relocation remains inspectable");
    CHECK(info.absolute64_relocation_count == 1 &&
          info.unsupported_relocation_count == 1,
          "ABS64 relocation is separately counted as unsupported");

    make_fixture(file);
    put64(file + RELA_OFFSET + 8, (UINT64_C(1) << 32) | 1025u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "GLOB_DAT relocation remains inspectable");
    CHECK(info.glob_dat_relocation_count == 1,
          "GLOB_DAT relocation is separately counted");

    make_fixture(file);
    put64(file + RELA_OFFSET + 8, (UINT64_C(1) << 32) | 1026u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "JUMP_SLOT relocation remains inspectable");
    CHECK(info.jump_slot_relocation_count == 1,
          "JUMP_SLOT relocation is separately counted");
}

static void test_buffer_and_dynamic_table_limits(void) {
    uint8_t file[FIXTURE_SIZE];
    uint8_t image[0x3ff];
    ApexElfInfo info;
    make_fixture(file);
    CHECK(apex_elf_load_image(file, sizeof(file), 0, image, sizeof(image),
                              &info) == APEX_ELF_ERR_BUFFER_TOO_SMALL,
          "undersized guest image buffer is rejected");

    make_fixture(file);
    put64(file + DYNAMIC_OFFSET + 7u * 16u, 0x1234); /* no DT_NULL */
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_FORMAT,
          "unterminated dynamic table is rejected");
}

int main(void) {
    test_inspection_and_relative_load();
    test_rejects_bad_headers_and_ranges();
    test_rejects_unsupported_relocations_without_writing();
    test_relocation_type_inventory();
    test_buffer_and_dynamic_table_limits();
    if (failures != 0) {
        fprintf(stderr, "%d Android ELF test(s) failed\n", failures);
        return 1;
    }
    puts("AArch64 Android ELF inspector/stager: all tests passed");
    return 0;
}
