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

static void make_init_fixture(uint8_t file[FIXTURE_SIZE]) {
    make_fixture(file);
    /* Expand PT_DYNAMIC to 11 entries: the original seven tags, init tags,
     * then a terminating DT_NULL. It ends exactly at the string table. */
    put64(file + 64u + 56u + 32u, 11u * 16u);
    put64(file + 64u + 56u + 40u, 11u * 16u);
    put_dynamic(file, 7u, 12u, 0x100u);  /* DT_INIT */
    put_dynamic(file, 8u, 25u, 0x2a0u);  /* DT_INIT_ARRAY */
    put_dynamic(file, 9u, 27u, 24u);     /* DT_INIT_ARRAYSZ */
    put_dynamic(file, 10u, 0u, 0u);     /* DT_NULL */
    put64(file + 0x2a0u, UINT64_C(0x100180));
    put64(file + 0x2a8u, UINT64_MAX);   /* permitted end sentinel */
    put64(file + 0x2b0u, UINT64_C(0x100200));
}

static void make_tls_fixture(uint8_t file[FIXTURE_SIZE]) {
    uint8_t *ph;
    unsigned i;
    make_fixture(file);
    put16(file + 56u, 3u);
    ph = file + 64u + 2u * 56u;
    put32(ph, 7u);             /* PT_TLS */
    put32(ph + 4u, 4u);        /* PF_R */
    put64(ph + 8u, 0x124u);
    put64(ph + 16u, 0x124u);
    put64(ph + 32u, 8u);
    put64(ph + 40u, 24u);
    put64(ph + 48u, 8u);
    for (i = 0u; i < 8u; ++i) file[0x124u + i] = (uint8_t)(0xa0u + i);
}

static void test_tls_metadata_and_template(void) {
    uint8_t file[FIXTURE_SIZE], image[0x400];
    uint8_t tls_template[24], too_small[23], bss_template[16];
    ApexElfInfo info;
    size_t tls_size = 0u;
    unsigned i;

    make_tls_fixture(file);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "valid PT_TLS metadata is accepted");
    CHECK(info.has_tls && info.tls_vaddr == 0x124u &&
          info.tls_file_size == 8u && info.tls_memory_size == 24u &&
          info.tls_alignment == 8u && info.tls_alignment_skew == 4u,
          "PT_TLS bounds, effective alignment and nonzero alignment skew are retained");

    make_tls_fixture(file);
    put64(file + 64u + 2u * 56u + 48u, 0u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK &&
          info.tls_alignment == 1u && info.tls_alignment_skew == 0u,
          "zero PT_TLS alignment is normalized to one with zero skew");

    make_tls_fixture(file);
    CHECK(apex_elf_load_image(file, sizeof(file), UINT64_C(0x100000),
          image, sizeof(image), &info) == APEX_ELF_OK,
          "ELF containing PT_TLS is staged");
    memset(tls_template, 0xcc, sizeof(tls_template));
    CHECK(apex_elf_get_tls_template(&info, image, sizeof(image),
          tls_template, sizeof(tls_template), &tls_size) == APEX_ELF_OK,
          "relocated TLS initialization template is materialized");
    CHECK(tls_size == sizeof(tls_template),
          "TLS materializer reports p_memsz");
    for (i = 0u; i < 8u; ++i)
        CHECK(tls_template[i] == (uint8_t)(0xa0u + i),
              "TLS file-backed template bytes are preserved");
    for (i = 8u; i < sizeof(tls_template); ++i)
        CHECK(tls_template[i] == 0u,
              "TLS p_memsz tail is zero-filled");

    memset(too_small, 0xcc, sizeof(too_small));
    tls_size = 0u;
    CHECK(apex_elf_get_tls_template(&info, image, sizeof(image),
          too_small, sizeof(too_small), &tls_size) ==
          APEX_ELF_ERR_BUFFER_TOO_SMALL,
          "undersized TLS destination is rejected");
    CHECK(tls_size == sizeof(tls_template) && too_small[0] == 0xcc &&
          too_small[sizeof(too_small) - 1u] == 0xcc,
          "TLS capacity failure reports required size without partial writes");

    /* A TLS block with no file initializer consists entirely of zero-fill. */
    make_tls_fixture(file);
    put64(file + 64u + 2u * 56u + 8u, FIXTURE_SIZE);
    put64(file + 64u + 2u * 56u + 16u, 0x300u);
    put64(file + 64u + 2u * 56u + 32u, 0u);
    put64(file + 64u + 2u * 56u + 40u, 16u);
    put64(file + 64u + 2u * 56u + 48u, 1u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "BSS-only PT_TLS metadata is accepted");
    CHECK(apex_elf_load_image(file, sizeof(file), UINT64_C(0x100000),
          image, sizeof(image), &info) == APEX_ELF_OK,
          "BSS-only TLS image is staged");
    memset(bss_template, 0xcc, sizeof(bss_template));
    tls_size = 0u;
    CHECK(apex_elf_get_tls_template(&info, image, sizeof(image),
          bss_template, sizeof(bss_template), &tls_size) == APEX_ELF_OK &&
          tls_size == sizeof(bss_template),
          "BSS-only TLS template is materialized");
    for (i = 0u; i < sizeof(bss_template); ++i)
        CHECK(bss_template[i] == 0u, "BSS-only TLS data is zero-filled");

    make_fixture(file);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "ELF without PT_TLS remains accepted");
    CHECK(apex_elf_load_image(file, sizeof(file), UINT64_C(0x100000),
          image, sizeof(image), &info) == APEX_ELF_OK,
          "ELF without PT_TLS can still be staged");
    CHECK(apex_elf_get_tls_template(&info, image, sizeof(image),
          tls_template, sizeof(tls_template), &tls_size) == APEX_ELF_ERR_FORMAT,
          "TLS materializer rejects images without PT_TLS");
}

static void test_rejects_malformed_tls_metadata(void) {
    uint8_t file[FIXTURE_SIZE];
    ApexElfInfo info;
    uint8_t *ph;

    make_tls_fixture(file);
    ph = file + 64u + 2u * 56u;
    put64(ph + 40u, 4u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "PT_TLS p_filesz greater than p_memsz is rejected");

    make_tls_fixture(file);
    ph = file + 64u + 2u * 56u;
    put64(ph + 8u, 0x12cu);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "PT_TLS file offset must match its PT_LOAD mapping");

    make_tls_fixture(file);
    ph = file + 64u + 2u * 56u;
    put64(ph + 16u, 0x3f0u);
    put64(ph + 8u, FIXTURE_SIZE);
    put64(ph + 32u, 0u);
    put64(ph + 40u, 0x20u);
    put64(ph + 48u, 1u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "PT_TLS memory range outside PT_LOAD is rejected");

    make_tls_fixture(file);
    ph = file + 64u + 2u * 56u;
    put64(ph + 48u, 3u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_FORMAT,
          "PT_TLS alignment must be zero, one or a power of two");

    make_tls_fixture(file);
    put16(file + 56u, 4u);
    memcpy(file + 64u + 3u * 56u, ph, 56u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_FORMAT,
          "duplicate PT_TLS program headers are rejected");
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

static void test_init_function_metadata_and_collection(void) {
    uint8_t file[FIXTURE_SIZE], image[0x400];
    uint64_t functions[3] = {0u, 0u, 0u};
    uint64_t too_small[2] = {UINT64_C(0xaaaaaaaaaaaaaaaa),
                             UINT64_C(0xbbbbbbbbbbbbbbbb)};
    ApexElfInfo info;
    size_t count = 0u;

    make_init_fixture(file);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "DT_INIT and DT_INIT_ARRAY metadata are accepted");
    CHECK(info.has_init && info.init_vaddr == 0x100u,
          "DT_INIT address is retained");
    CHECK(info.has_init_array && info.init_array_vaddr == 0x2a0u &&
          info.init_array_size == 24u,
          "DT_INIT_ARRAY address and size are retained");

    CHECK(apex_elf_load_image(file, sizeof(file), UINT64_C(0x100000),
          image, sizeof(image), &info) == APEX_ELF_OK,
          "ELF with constructor metadata is staged");
    CHECK(apex_elf_get_init_functions(&info, image, sizeof(image),
          functions, 3u, &count) == APEX_ELF_OK,
          "loaded constructor addresses are collected");
    CHECK(count == 3u && functions[0] == UINT64_C(0x100100) &&
          functions[1] == UINT64_C(0x100180) &&
          functions[2] == UINT64_C(0x100200),
          "DT_INIT precedes non-null relocated init-array entries");

    count = 0u;
    CHECK(apex_elf_get_init_functions(&info, image, sizeof(image),
          too_small, 2u, &count) == APEX_ELF_ERR_BUFFER_TOO_SMALL,
          "insufficient output capacity is reported");
    CHECK(count == 3u && too_small[0] == UINT64_C(0xaaaaaaaaaaaaaaaa) &&
          too_small[1] == UINT64_C(0xbbbbbbbbbbbbbbbb),
          "capacity failure reports required count without partial writes");

    put64(image + 0x2a0u, UINT64_C(0x100181));
    count = 0u;
    CHECK(apex_elf_get_init_functions(&info, image, sizeof(image),
          functions, 3u, &count) == APEX_ELF_ERR_FORMAT,
          "unaligned init-array function pointer is rejected");

    make_init_fixture(file);
    put_dynamic(file, 8u, 25u, 0u);
    put_dynamic(file, 9u, 27u, 0u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_OK,
          "zero-sized init array may use a null address");
    CHECK(apex_elf_load_image(file, sizeof(file), UINT64_C(0x100000),
          image, sizeof(image), &info) == APEX_ELF_OK,
          "ELF with an empty init array is staged");
    count = 0u;
    CHECK(apex_elf_get_init_functions(&info, image, sizeof(image),
          functions, 3u, &count) == APEX_ELF_OK && count == 1u &&
          functions[0] == UINT64_C(0x100100),
          "empty init array is treated as no extra constructors");
}

static void test_rejects_malformed_init_metadata(void) {
    uint8_t file[FIXTURE_SIZE];
    ApexElfInfo info;

    make_init_fixture(file);
    put_dynamic(file, 9u, 27u, 10u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_FORMAT,
          "init-array size must be a multiple of pointer width");

    make_init_fixture(file);
    put_dynamic(file, 9u, 0u, 0u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_FORMAT,
          "DT_INIT_ARRAY without DT_INIT_ARRAYSZ is rejected");

    make_init_fixture(file);
    put_dynamic(file, 7u, 12u, 0x800u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "DT_INIT must point into an executable PT_LOAD segment");

    make_init_fixture(file);
    put_dynamic(file, 8u, 25u, 0x3f8u);
    put_dynamic(file, 9u, 27u, 16u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "init-array range outside PT_LOAD memory is rejected");

    make_init_fixture(file);
    put_dynamic(file, 8u, 25u, 0x2a4u);
    put_dynamic(file, 9u, 27u, 8u);
    CHECK(apex_elf_inspect(file, sizeof(file), &info) == APEX_ELF_ERR_RANGE,
          "non-empty init-array base must be pointer-aligned");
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
          info.unsupported_relocation_count == 1 &&
          info.symbol_relocation_count == 0,
          "ABS64 without dynsym remains unsupported to the basic loader");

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

static void make_relr_fixture(uint8_t file[FIXTURE_SIZE]) {
    uint8_t *ph=file+64+56;make_fixture(file);
    put64(ph+32,11u*16u);put64(ph+40,11u*16u);
    put_dynamic(file,7,UINT64_C(0x6fffe000),0x2a0);
    put_dynamic(file,8,UINT64_C(0x6fffe001),16);
    put_dynamic(file,9,UINT64_C(0x6fffe003),8);
    put_dynamic(file,10,0,0);put64(file+RELA_OFFSET,0x310);
    put64(file+0x2a0,0x300);put64(file+0x2a8,3);
}
static void test_android_relr(void) {
    uint8_t file[FIXTURE_SIZE],image[0x400];ApexElfInfo info;
    make_relr_fixture(file);memset(image,0xa5,sizeof(image));
    CHECK(apex_elf_inspect(file,sizeof(file),&info)==APEX_ELF_OK,
          "Android DT_ANDROID_RELR tags are accepted");
    CHECK(info.has_relr&&info.relr_entry_count==2&&info.relr_relocation_count==2,
          "RELR direct and bitmap expand into two addresses");
    CHECK(info.relative_relocation_count==3,"RELA and RELR relocation counts combine");
    CHECK(apex_elf_load_image(file,sizeof(file),0x100000,image,sizeof(image),&info)
          ==APEX_ELF_OK,"Android RELR is applied by basic loader");
    CHECK(get64(image+0x300)==0x100000,"direct RELR entry relocates BSS addend");
    CHECK(get64(image+0x308)==0x100000,"bitmap RELR entry relocates BSS addend");
    CHECK(get64(image+0x310)==0x100055,"ordinary RELA remains functional");
}
#define SYMBOL_FIXTURE_SIZE 0x700u
#define SDYN 0x180u
#define SHASH 0x280u
#define SSYM 0x300u
#define SSTR 0x360u
#define SVERS 0x3a0u
#define SVN 0x3a8u
#define SRELA 0x440u
#define SJMP 0x470u
static void make_symbol_fixture(uint8_t file[SYMBOL_FIXTURE_SIZE]) {
    static const char strings[]="\0external_fn\0internal_data\0LIBC\0libc.so\0";
    uint8_t *ph,*dyn;unsigned i;memset(file,0,SYMBOL_FIXTURE_SIZE);
    file[0]=0x7f;file[1]='E';file[2]='L';file[3]='F';file[4]=2;file[5]=1;file[6]=1;
    put16(file+16,3);put16(file+18,183);put32(file+20,1);put64(file+32,64);
    put16(file+52,64);put16(file+54,56);put16(file+56,2);
    ph=file+64;put32(ph,1);put32(ph+4,7);put64(ph+32,SYMBOL_FIXTURE_SIZE);
    put64(ph+40,0x800);put64(ph+48,0x1000);ph+=56;
    put32(ph,2);put32(ph+4,6);put64(ph+8,SDYN);put64(ph+16,SDYN);
    put64(ph+32,240);put64(ph+40,240);put64(ph+48,8);dyn=file+SDYN;
    {
        const uint64_t tags[15][2]={{5,SSTR},{10,sizeof(strings)},{6,SSYM},{11,24},
          {UINT64_C(0x6ffffef5),SHASH},{UINT64_C(0x6ffffff0),SVERS},
          {UINT64_C(0x6ffffffe),SVN},{UINT64_C(0x6fffffff),1},
          {7,SRELA},{8,48},{9,24},{23,SJMP},{2,24},{20,7},{0,0}};
        for(i=0;i<15;i++){put64(dyn+i*16,(uint64_t)(int64_t)tags[i][0]);put64(dyn+i*16+8,tags[i][1]);}
    }
    put32(file+SHASH,1);put32(file+SHASH+4,1);put32(file+SHASH+8,1);
    put32(file+SHASH+12,5);put32(file+SHASH+24,1);put32(file+SHASH+28,0);
    put32(file+SHASH+32,1);
    put32(file+SSYM+24,1);file[SSYM+28]=0x12;
    put32(file+SSYM+48,13);file[SSYM+52]=0x11;put16(file+SSYM+54,0xfff1);
    put64(file+SSYM+56,0x7770);put64(file+SSYM+64,8);
    memcpy(file+SSTR,strings,sizeof(strings));
    put16(file+SVERS+2,2);put16(file+SVERS+4,1);
    put16(file+SVN,1);put16(file+SVN+2,1);put32(file+SVN+4,32);
    put32(file+SVN+8,16);put32(file+SVN+16,0);put16(file+SVN+22,2);
    put32(file+SVN+24,27);
    put64(file+SRELA,0x600);put64(file+SRELA+8,(UINT64_C(2)<<32)|257u);put64(file+SRELA+16,4);
    put64(file+SRELA+24,0x608);put64(file+SRELA+32,(UINT64_C(1)<<32)|1025u);
    put64(file+SJMP,0x610);put64(file+SJMP+8,(UINT64_C(1)<<32)|1026u);
}
typedef struct {unsigned calls;} ResolveState;
static int resolve_import(void *ctx,const ApexElfSymbol *sym,uint64_t *value) {
    ResolveState *state=(ResolveState*)ctx;++state->calls;
    if(strcmp(sym->name,"external_fn")||strcmp(sym->version_name,"LIBC")||
       strcmp(sym->version_library,"libc.so")||sym->version_index!=2||
       sym->binding!=1||sym->type!=2||sym->section_index!=0)return 0;
    *value=UINT64_C(0x1122334455667788);return 1;
}
static int fail_import(void *ctx,const ApexElfSymbol *sym,uint64_t *value) {
    (void)ctx;(void)sym;(void)value;return 0;
}
static void test_symbol_resolution(void) {
    uint8_t file[SYMBOL_FIXTURE_SIZE],image[0x800];ApexElfInfo info;ApexElfSymbol sym;
    ResolveState state={0};make_symbol_fixture(file);memset(image,0xa5,sizeof(image));
    CHECK(apex_elf_inspect(file,sizeof(file),&info)==APEX_ELF_OK,"GNU hash symbol table is inspected");
    CHECK(info.symbol_count==3&&info.undefined_symbol_count==1,"dynamic symbol count and imports are correct");
    CHECK(info.absolute64_relocation_count==1&&info.glob_dat_relocation_count==1&&
          info.jump_slot_relocation_count==1&&info.symbol_relocation_count==3,
          "ABS64, GLOB_DAT and JUMP_SLOT counts are correct");
    CHECK(apex_elf_get_symbol(file,sizeof(file),&info,1,&sym)==APEX_ELF_OK,"versioned symbol is decoded");
    CHECK(!strcmp(sym.name,"external_fn")&&!strcmp(sym.version_name,"LIBC")&&
          !strcmp(sym.version_library,"libc.so"),"symbol version/provider metadata is decoded");
    CHECK(apex_elf_load_image(file,sizeof(file),0x100000,image,sizeof(image),&info)
          ==APEX_ELF_ERR_UNSUPPORTED_RELOCATION,"basic loader refuses symbol relocations");
    CHECK(image[0]==0xa5,"basic refusal leaves caller buffer unchanged");
    CHECK(apex_elf_load_image_resolved(file,sizeof(file),0x100000,resolve_import,&state,
          image,sizeof(image),&info)==APEX_ELF_OK,"resolved loader applies supported symbol relocations");
    CHECK(state.calls==1,"undefined symbol is resolved once despite multiple relocations");
    CHECK(get64(image+0x600)==0x7774,"ABS64 uses defined absolute symbol plus addend");
    CHECK(get64(image+0x608)==UINT64_C(0x1122334455667788),"GLOB_DAT stores guest symbol address");
    CHECK(get64(image+0x610)==UINT64_C(0x1122334455667788),"JUMP_SLOT stores guest symbol address");
    memset(image,0xa5,sizeof(image));
    CHECK(apex_elf_load_image_resolved(file,sizeof(file),0x100000,fail_import,NULL,
          image,sizeof(image),&info)==APEX_ELF_ERR_SYMBOL,"unresolved strong import fails");
    CHECK(image[0]==0xa5&&image[0x600]==0xa5,"failed resolution does not modify destination");
}
static void test_invalid_symbol_indices(void) {
    uint8_t file[SYMBOL_FIXTURE_SIZE];ApexElfInfo info;
    make_symbol_fixture(file);put64(file+SRELA+32,(UINT64_C(9)<<32)|1025u);
    CHECK(apex_elf_inspect(file,sizeof(file),&info)==APEX_ELF_ERR_FORMAT,"bad symbol index is rejected");
    make_symbol_fixture(file);put32(file+SHASH+24,0x10000);
    CHECK(apex_elf_inspect(file,sizeof(file),&info)!=APEX_ELF_OK,"bad GNU hash bucket is rejected");
}
int main(void) {
    test_inspection_and_relative_load();
    test_init_function_metadata_and_collection();
    test_rejects_malformed_init_metadata();
    test_tls_metadata_and_template();
    test_rejects_malformed_tls_metadata();
    test_rejects_bad_headers_and_ranges();
    test_rejects_unsupported_relocations_without_writing();
    test_relocation_type_inventory();
    test_android_relr();
    test_symbol_resolution();
    test_invalid_symbol_indices();
    test_buffer_and_dynamic_table_limits();
    if (failures != 0) {
        fprintf(stderr, "%d Android ELF test(s) failed\n", failures);
        return 1;
    }
    puts("AArch64 Android ELF inspector/stager: all tests passed");
    return 0;
}
