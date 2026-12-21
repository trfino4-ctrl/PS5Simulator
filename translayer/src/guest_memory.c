#include "guest_memory.h"

#include <string.h>

static int valid_permissions(uint8_t permissions) {
    return permissions != 0u &&
        (permissions & (uint8_t)~(APEX_GUEST_MEM_READ |
                                  APEX_GUEST_MEM_WRITE |
                                  APEX_GUEST_MEM_EXEC)) == 0u;
}

static void bump_code_generation(ApexGuestAddressSpace *space) {
    if (space == NULL) return;
    ++space->code_generation;
    if (space->code_generation == 0u) space->code_generation = 1u;
}

void apex_guest_address_space_init(ApexGuestAddressSpace *space) {
    if (space != NULL) {
        memset(space, 0, sizeof(*space));
        space->code_generation = 1u;
    }
}

void apex_guest_address_space_reset(ApexGuestAddressSpace *space) {
    uint64_t generation;
    if (space == NULL) return;
    generation = space->code_generation;
    memset(space, 0, sizeof(*space));
    space->code_generation = generation == UINT64_MAX ? 1u : generation + 1u;
    if (space->code_generation == 0u) space->code_generation = 1u;
}

ApexGuestMemoryStatus apex_guest_address_space_map(
    ApexGuestAddressSpace *space, uint64_t guest_base, size_t size,
    uint8_t *bytes, uint8_t permissions) {
    uint64_t guest_end;
    uint32_t i;
    if (space == NULL || bytes == NULL || size == 0u ||
        !valid_permissions(permissions)) return APEX_GUEST_MEMORY_ERR_ARGUMENT;
    if ((uint64_t)size > UINT64_MAX - guest_base)
        return APEX_GUEST_MEMORY_ERR_RANGE;
    guest_end = guest_base + (uint64_t)size;
    if (space->region_count > APEX_GUEST_MEMORY_MAX_REGIONS)
        return APEX_GUEST_MEMORY_ERR_LIMIT;
    if (space->region_count >= APEX_GUEST_MEMORY_MAX_REGIONS)
        return APEX_GUEST_MEMORY_ERR_LIMIT;

    for (i = 0u; i < space->region_count; ++i) {
        const ApexGuestMemoryRegion *region = &space->regions[i];
        if (guest_base < region->guest_end &&
            region->guest_base < guest_end)
            return APEX_GUEST_MEMORY_ERR_OVERLAP;
    }

    {
        ApexGuestMemoryRegion *region = &space->regions[space->region_count++];
        region->guest_base = guest_base;
        region->guest_end = guest_end;
        region->size = size;
        region->bytes = bytes;
        region->permissions = permissions;
    }
    bump_code_generation(space);
    return APEX_GUEST_MEMORY_OK;
}

ApexGuestMemoryStatus apex_guest_address_space_unmap(
    ApexGuestAddressSpace *space, uint64_t guest_base, size_t size) {
    uint32_t i;
    if (space == NULL || size == 0u) return APEX_GUEST_MEMORY_ERR_ARGUMENT;
    if ((uint64_t)size > UINT64_MAX - guest_base)
        return APEX_GUEST_MEMORY_ERR_RANGE;
    if (space->region_count > APEX_GUEST_MEMORY_MAX_REGIONS)
        return APEX_GUEST_MEMORY_ERR_LIMIT;
    for (i = 0u; i < space->region_count; ++i) {
        ApexGuestMemoryRegion *region = &space->regions[i];
        if (region->guest_base == guest_base && region->size == size) {
            uint32_t j;
            for (j = i + 1u; j < space->region_count; ++j)
                space->regions[j - 1u] = space->regions[j];
            --space->region_count;
            memset(&space->regions[space->region_count], 0,
                   sizeof(space->regions[0]));
            bump_code_generation(space);
            return APEX_GUEST_MEMORY_OK;
        }
    }
    return APEX_GUEST_MEMORY_ERR_NOT_FOUND;
}

ApexGuestMemoryStatus apex_guest_address_space_check(
    const ApexGuestAddressSpace *space, uint64_t guest_address,
    size_t size, uint8_t required_permissions) {
    uint32_t i;
    uint64_t access_size = (uint64_t)size;
    if (space == NULL || size == 0u || !valid_permissions(required_permissions))
        return APEX_GUEST_MEMORY_ERR_ARGUMENT;
    if ((uint64_t)size > UINT64_MAX - guest_address)
        return APEX_GUEST_MEMORY_ERR_RANGE;
    if (space->region_count > APEX_GUEST_MEMORY_MAX_REGIONS)
        return APEX_GUEST_MEMORY_ERR_LIMIT;
    for (i = 0u; i < space->region_count; ++i) {
        const ApexGuestMemoryRegion *region = &space->regions[i];
        if (guest_address < region->guest_base ||
            guest_address >= region->guest_end) continue;
        if (access_size > region->guest_end - guest_address)
            return APEX_GUEST_MEMORY_ERR_RANGE;
        if ((region->permissions & required_permissions) !=
            required_permissions) return APEX_GUEST_MEMORY_ERR_ACCESS;
        return APEX_GUEST_MEMORY_OK;
    }
    return APEX_GUEST_MEMORY_ERR_NOT_FOUND;
}

static ApexGuestMemoryRegion *find_region_mutable(
    ApexGuestAddressSpace *space, uint64_t guest_address, size_t size) {
    uint32_t i;
    if (space == NULL || size == 0u ||
        (uint64_t)size > UINT64_MAX - guest_address) return NULL;
    for (i = 0u; i < space->region_count; ++i) {
        ApexGuestMemoryRegion *region = &space->regions[i];
        if (guest_address >= region->guest_base &&
            guest_address < region->guest_end &&
            (uint64_t)size <= region->guest_end - guest_address)
            return region;
    }
    return NULL;
}

static const ApexGuestMemoryRegion *find_region_const(
    const ApexGuestAddressSpace *space, uint64_t guest_address, size_t size) {
    uint32_t i;
    if (space == NULL || size == 0u ||
        (uint64_t)size > UINT64_MAX - guest_address) return NULL;
    for (i = 0u; i < space->region_count; ++i) {
        const ApexGuestMemoryRegion *region = &space->regions[i];
        if (guest_address >= region->guest_base &&
            guest_address < region->guest_end &&
            (uint64_t)size <= region->guest_end - guest_address)
            return region;
    }
    return NULL;
}

ApexGuestMemoryStatus apex_guest_address_space_fetch(
    const ApexGuestAddressSpace *space, uint64_t guest_address,
    void *destination, size_t capacity, size_t *out_read) {
    const ApexGuestMemoryRegion *region;
    uint64_t remaining;
    size_t copy_size;
    ApexGuestMemoryStatus status;
    if (out_read != NULL) *out_read = 0u;
    if (destination == NULL || out_read == NULL || capacity == 0u)
        return APEX_GUEST_MEMORY_ERR_ARGUMENT;
    status = apex_guest_address_space_check(space, guest_address, 1u,
                                             APEX_GUEST_MEM_EXEC);
    if (status != APEX_GUEST_MEMORY_OK) return status;
    region = find_region_const(space, guest_address, 1u);
    if (region == NULL) return APEX_GUEST_MEMORY_ERR_NOT_FOUND;
    remaining = region->guest_end - guest_address;
    copy_size = remaining < (uint64_t)capacity ?
                (size_t)remaining : capacity;
    memcpy(destination, region->bytes +
           (size_t)(guest_address - region->guest_base), copy_size);
    *out_read = copy_size;
    return APEX_GUEST_MEMORY_OK;
}

ApexGuestMemoryStatus apex_guest_address_space_read(
    const ApexGuestAddressSpace *space, uint64_t guest_address,
    void *destination, size_t size) {
    const ApexGuestMemoryRegion *region;
    ApexGuestMemoryStatus status;
    size_t offset;
    if (destination == NULL) return APEX_GUEST_MEMORY_ERR_ARGUMENT;
    status = apex_guest_address_space_check(space, guest_address, size,
                                             APEX_GUEST_MEM_READ);
    if (status != APEX_GUEST_MEMORY_OK) return status;
    region = find_region_const(space, guest_address, size);
    if (region == NULL) return APEX_GUEST_MEMORY_ERR_NOT_FOUND;
    offset = (size_t)(guest_address - region->guest_base);
    memcpy(destination, region->bytes + offset, size);
    return APEX_GUEST_MEMORY_OK;
}

ApexGuestMemoryStatus apex_guest_address_space_write(
    ApexGuestAddressSpace *space, uint64_t guest_address,
    const void *source, size_t size) {
    ApexGuestMemoryRegion *region;
    ApexGuestMemoryStatus status;
    size_t offset;
    if (source == NULL) return APEX_GUEST_MEMORY_ERR_ARGUMENT;
    status = apex_guest_address_space_check(space, guest_address, size,
                                             APEX_GUEST_MEM_WRITE);
    if (status != APEX_GUEST_MEMORY_OK) return status;
    region = find_region_mutable(space, guest_address, size);
    if (region == NULL) return APEX_GUEST_MEMORY_ERR_NOT_FOUND;
    offset = (size_t)(guest_address - region->guest_base);
    memcpy(region->bytes + offset, source, size);
    if ((region->permissions & APEX_GUEST_MEM_EXEC) != 0u)
        bump_code_generation(space);
    return APEX_GUEST_MEMORY_OK;
}

static int a64_guest_validate(void *context, uint64_t address,
                              size_t size, int is_write) {
    ApexGuestAddressSpace *space = (ApexGuestAddressSpace *)context;
    uint8_t permission = is_write ? APEX_GUEST_MEM_WRITE : APEX_GUEST_MEM_READ;
    return apex_guest_address_space_check(space, address, size, permission) ==
           APEX_GUEST_MEMORY_OK;
}

static int a64_guest_read(void *context, uint64_t address,
                          uint8_t width, uint64_t *out_value) {
    uint8_t bytes[8] = {0u};
    uint64_t value = 0u;
    uint8_t i;
    if (out_value != NULL) *out_value = 0u;
    if (out_value == NULL || (width != 1u && width != 2u &&
                              width != 4u && width != 8u) ||
        apex_guest_address_space_read((const ApexGuestAddressSpace *)context,
                                      address, bytes, width) !=
            APEX_GUEST_MEMORY_OK) return 0;
    for (i = 0u; i < width; ++i)
        value |= (uint64_t)bytes[i] << (8u * i);
    *out_value = value;
    return 1;
}

static int a64_guest_write(void *context, uint64_t address,
                           uint8_t width, uint64_t value) {
    uint8_t bytes[8];
    uint8_t i;
    if (width != 1u && width != 2u && width != 4u && width != 8u)
        return 0;
    for (i = 0u; i < width; ++i)
        bytes[i] = (uint8_t)(value >> (8u * i));
    return apex_guest_address_space_write((ApexGuestAddressSpace *)context,
                                          address, bytes, width) ==
           APEX_GUEST_MEMORY_OK;
}

void apex_guest_address_space_bind_a64(
    ApexGuestAddressSpace *space, A64Memory *out_memory) {
    if (out_memory == NULL) return;
    memset(out_memory, 0, sizeof(*out_memory));
    if (space == NULL) return;
    out_memory->validate = a64_guest_validate;
    out_memory->read = a64_guest_read;
    out_memory->write = a64_guest_write;
    out_memory->context = space;
}

const char *apex_guest_memory_status_string(ApexGuestMemoryStatus status) {
    switch (status) {
        case APEX_GUEST_MEMORY_OK: return "ok";
        case APEX_GUEST_MEMORY_ERR_ARGUMENT: return "invalid guest memory argument";
        case APEX_GUEST_MEMORY_ERR_LIMIT: return "guest memory region limit exceeded";
        case APEX_GUEST_MEMORY_ERR_OVERLAP: return "guest memory region overlaps an existing region";
        case APEX_GUEST_MEMORY_ERR_NOT_FOUND: return "guest address is not mapped";
        case APEX_GUEST_MEMORY_ERR_ACCESS: return "guest memory permission denied";
        case APEX_GUEST_MEMORY_ERR_RANGE: return "guest memory access exceeds mapped region";
        default: return "unknown guest memory status";
    }
}
