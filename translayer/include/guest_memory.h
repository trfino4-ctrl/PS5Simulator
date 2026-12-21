#ifndef APEX_GUEST_MEMORY_H
#define APEX_GUEST_MEMORY_H

#include "a64_translate.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_GUEST_MEMORY_MAX_REGIONS 1024u

enum {
    APEX_GUEST_MEM_READ  = 1u,
    APEX_GUEST_MEM_WRITE = 2u,
    APEX_GUEST_MEM_EXEC  = 4u
};

typedef enum {
    APEX_GUEST_MEMORY_OK = 0,
    APEX_GUEST_MEMORY_ERR_ARGUMENT = -1400,
    APEX_GUEST_MEMORY_ERR_LIMIT = -1401,
    APEX_GUEST_MEMORY_ERR_OVERLAP = -1402,
    APEX_GUEST_MEMORY_ERR_NOT_FOUND = -1403,
    APEX_GUEST_MEMORY_ERR_ACCESS = -1404,
    APEX_GUEST_MEMORY_ERR_RANGE = -1405
} ApexGuestMemoryStatus;

typedef struct {
    uint64_t guest_base;
    uint64_t guest_end;
    size_t size;
    uint8_t *bytes;
    uint8_t permissions;
} ApexGuestMemoryRegion;

/*
 * Sparse, bounded guest virtual address space. Regions borrow their backing
 * buffers; the owner (normally ApexAndroidNativeLoadMap) must outlive the map.
 * An access must be contained in one region and satisfy its permissions.
 */
typedef struct {
    uint32_t region_count;
    uint64_t code_generation;
    ApexGuestMemoryRegion regions[APEX_GUEST_MEMORY_MAX_REGIONS];
} ApexGuestAddressSpace;

void apex_guest_address_space_init(ApexGuestAddressSpace *space);
void apex_guest_address_space_reset(ApexGuestAddressSpace *space);
ApexGuestMemoryStatus apex_guest_address_space_map(
    ApexGuestAddressSpace *space, uint64_t guest_base, size_t size,
    uint8_t *bytes, uint8_t permissions);
ApexGuestMemoryStatus apex_guest_address_space_unmap(
    ApexGuestAddressSpace *space, uint64_t guest_base, size_t size);
ApexGuestMemoryStatus apex_guest_address_space_check(
    const ApexGuestAddressSpace *space, uint64_t guest_address,
    size_t size, uint8_t required_permissions);
ApexGuestMemoryStatus apex_guest_address_space_fetch(
    const ApexGuestAddressSpace *space, uint64_t guest_address,
    void *destination, size_t capacity, size_t *out_read);
ApexGuestMemoryStatus apex_guest_address_space_read(
    const ApexGuestAddressSpace *space, uint64_t guest_address,
    void *destination, size_t size);
ApexGuestMemoryStatus apex_guest_address_space_write(
    ApexGuestAddressSpace *space, uint64_t guest_address,
    const void *source, size_t size);

/* Bind sparse memory to the AArch64 interpreter/JIT memory interface. */
void apex_guest_address_space_bind_a64(
    ApexGuestAddressSpace *space, A64Memory *out_memory);
const char *apex_guest_memory_status_string(ApexGuestMemoryStatus status);

#ifdef __cplusplus
}
#endif

#endif
