#include "android_native_loader.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NATIVE_LOADER_GUEST_ALIGNMENT UINT64_C(0x10000)
#define NATIVE_LOADER_MAX_SEGMENT_ALIGNMENT UINT64_C(0x40000000)
#define NATIVE_LOADER_GUEST_GAP UINT64_C(0x10000)

static int safe_file_name(const char *name) {
    size_t i, length;
    if (name == NULL) return 0;
    length = strlen(name);
    if (length < 4u || length >= APEX_ANDROID_NATIVE_NAME_CAPACITY ||
        name[0] == '.' || strstr(name, "..") != NULL ||
        memcmp(name + length - 3u, ".so", 3u) != 0) return 0;
    for (i = 0u; i < length; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
              ch == '.' || ch == '+')) return 0;
    }
    return 1;
}

static int align_up_u64(uint64_t value, uint64_t alignment, uint64_t *out) {
    uint64_t mask;
    if (out == NULL || alignment == 0u ||
        (alignment & (alignment - 1u)) != 0u) return 0;
    mask = alignment - 1u;
    if (value > UINT64_MAX - mask) return 0;
    *out = (value + mask) & ~mask;
    return 1;
}

static ApexAndroidNativeLoadStatus read_module_file(
    const char *directory, const char *file_name,
    uint8_t **out_bytes, size_t *out_size) {
    char path[APEX_ANDROID_NATIVE_PATH_CAPACITY];
    struct stat before, after;
    uint8_t *bytes;
    size_t directory_length, offset = 0u;
    int written, fd;

    if (out_bytes != NULL) *out_bytes = NULL;
    if (out_size != NULL) *out_size = 0u;
    if (directory == NULL || file_name == NULL ||
        out_bytes == NULL || out_size == NULL || !safe_file_name(file_name))
        return APEX_NATIVE_LOAD_ERR_ARGUMENT;

    directory_length = strlen(directory);
    if (directory_length == 0u) return APEX_NATIVE_LOAD_ERR_ARGUMENT;
    written = snprintf(path, sizeof(path), "%s%s%s", directory,
        directory[directory_length - 1u] == '/' ? "" : "/", file_name);
    if (written < 0 || (size_t)written >= sizeof(path))
        return APEX_NATIVE_LOAD_ERR_LIMIT;

    if (lstat(path, &before) != 0 || !S_ISREG(before.st_mode) ||
        before.st_size <= 0) return APEX_NATIVE_LOAD_ERR_IO;
    if ((uint64_t)before.st_size > APEX_ANDROID_NATIVE_MAX_LIBRARY_SIZE ||
        (uint64_t)before.st_size > (uint64_t)SIZE_MAX)
        return APEX_NATIVE_LOAD_ERR_LIMIT;

    fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return APEX_NATIVE_LOAD_ERR_IO;
    if (fstat(fd, &after) != 0 || !S_ISREG(after.st_mode) ||
        after.st_dev != before.st_dev || after.st_ino != before.st_ino ||
        after.st_size != before.st_size) {
        (void)close(fd);
        return APEX_NATIVE_LOAD_ERR_IO;
    }

    bytes = (uint8_t *)malloc((size_t)after.st_size);
    if (bytes == NULL) {
        (void)close(fd);
        return APEX_NATIVE_LOAD_ERR_MEMORY;
    }
    while (offset < (size_t)after.st_size) {
        ssize_t got = read(fd, bytes + offset, (size_t)after.st_size - offset);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) {
            free(bytes);
            (void)close(fd);
            return APEX_NATIVE_LOAD_ERR_IO;
        }
        offset += (size_t)got;
    }
    if (close(fd) != 0) {
        free(bytes);
        return APEX_NATIVE_LOAD_ERR_IO;
    }

    *out_bytes = bytes;
    *out_size = offset;
    return APEX_NATIVE_LOAD_OK;
}

void apex_android_native_load_map_destroy(ApexAndroidNativeLoadMap *map) {
    uint32_t i;
    if (map == NULL) return;
    /* The linker borrows file buffers; clear its references before freeing. */
    apex_android_linker_reset(&map->linker);
    for (i = 0u; i < map->module_count &&
         i < APEX_ANDROID_DEPS_MAX_MODULES; ++i) {
        free((void *)map->modules[i].file_bytes);
        free(map->modules[i].image_bytes);
    }
    memset(map, 0, sizeof(*map));
}

static int dependency_plan_contains_soname(
    const ApexAndroidDependencyPlan *plan, const char *soname) {
    uint32_t i;
    if (plan == NULL || soname == NULL) return 0;
    for (i = 0u; i < plan->discovered_count; ++i) {
        if (strcmp(plan->nodes[i].elf.soname, soname) == 0) return 1;
    }
    return 0;
}

static ApexAndroidNativeLoadStatus copy_platform_exports(
    ApexAndroidNativeLoadMap *out_map,
    const ApexAndroidLinker *platform_linker,
    const ApexAndroidDependencyPlan *plan) {
    uint32_t i;
    if (platform_linker == NULL) return APEX_NATIVE_LOAD_OK;
    if (platform_linker->count > APEX_ANDROID_LINKER_MAX_MODULES ||
        platform_linker->callout_count > APEX_ANDROID_LINKER_MAX_CALLOUTS)
        return APEX_NATIVE_LOAD_ERR_LINKER;

    /* Keep local APK modules earlier in lookup order than platform providers. */
    for (i = 0u; i < platform_linker->count; ++i) {
        const ApexAndroidLinkerModule *external = &platform_linker->modules[i];
        ApexAndroidLinkerStatus linker_status;
        if (!external->active ||
            dependency_plan_contains_soname(plan, external->elf.soname))
            continue;
        linker_status = apex_android_linker_add_loaded(
            &out_map->linker, external->file, external->file_size,
            &external->elf);
        if (linker_status != APEX_LINKER_OK)
            return linker_status == APEX_LINKER_ERR_LIMIT ?
                APEX_NATIVE_LOAD_ERR_LIMIT : APEX_NATIVE_LOAD_ERR_LINKER;
    }

    for (i = 0u; i < platform_linker->callout_count; ++i) {
        const ApexAndroidLinkerCallout *callout =
            &platform_linker->callouts[i];
        ApexAndroidLinkerStatus linker_status;
        if (!callout->active) continue;
        linker_status = apex_android_linker_add_callout(
            &out_map->linker, callout->provider_soname,
            callout->symbol_name, callout->version_name,
            callout->guest_address);
        if (linker_status != APEX_LINKER_OK)
            return linker_status == APEX_LINKER_ERR_CALLOUT_LIMIT ?
                APEX_NATIVE_LOAD_ERR_LIMIT : APEX_NATIVE_LOAD_ERR_LINKER;
    }
    return APEX_NATIVE_LOAD_OK;
}

ApexAndroidNativeLoadStatus apex_android_native_load_map_create_with_linker(
    const char *staging_directory, const char *root_file_name,
    uint64_t guest_base, const ApexAndroidLinker *platform_linker,
    ApexAndroidNativeLoadMap *out_map) {
    ApexAndroidDependencyPlan *plan;
    ApexAndroidDependencyStatus dependency_status;
    ApexAndroidNativeLoadStatus status = APEX_NATIVE_LOAD_ERR_ELF;
    uint64_t guest_cursor, total_file_bytes = 0u;
    uint32_t i;

    if (out_map == NULL || staging_directory == NULL ||
        root_file_name == NULL || !safe_file_name(root_file_name) ||
        guest_base == 0u) return APEX_NATIVE_LOAD_ERR_ARGUMENT;
    memset(out_map, 0, sizeof(*out_map));
    apex_android_linker_reset(&out_map->linker);
    out_map->guest_base = guest_base;

    plan = (ApexAndroidDependencyPlan *)calloc(1u, sizeof(*plan));
    if (plan == NULL) return APEX_NATIVE_LOAD_ERR_MEMORY;
    dependency_status = apex_android_native_build_dependency_plan_with_linker(
        staging_directory, root_file_name, platform_linker, plan);
    if (dependency_status == APEX_DEPS_ERR_MISSING) {
        out_map->dependency_cycle_count = plan->cycle_count;
        memcpy(out_map->first_missing_from_soname,
               plan->first_missing_from_soname,
               sizeof(out_map->first_missing_from_soname));
        memcpy(out_map->first_missing_soname, plan->first_missing_soname,
               sizeof(out_map->first_missing_soname));
        free(plan);
        return APEX_NATIVE_LOAD_ERR_DEPENDENCY;
    }
    if (dependency_status != APEX_DEPS_OK) {
        free(plan);
        return dependency_status == APEX_DEPS_ERR_LIMIT ?
            APEX_NATIVE_LOAD_ERR_LIMIT :
            dependency_status == APEX_DEPS_ERR_IO ?
            APEX_NATIVE_LOAD_ERR_IO : APEX_NATIVE_LOAD_ERR_ELF;
    }

    out_map->dependency_cycle_count = plan->cycle_count;
    guest_cursor = guest_base;

    /*
     * Phase 1: retain every file, inspect it again, and assign non-overlapping
     * synthetic guest address ranges. No relocations are applied in this phase.
     */
    for (i = 0u; i < plan->load_order_count; ++i) {
        uint8_t plan_index = plan->load_order[i];
        const ApexAndroidDependencyNode *planned = &plan->nodes[plan_index];
        ApexAndroidLoadedNativeModule *module = &out_map->modules[i];
        ApexElfInfo inspected;
        uint64_t alignment = NATIVE_LOADER_GUEST_ALIGNMENT;
        uint64_t bias, guest_start, guest_end, next_cursor;
        uint32_t segment_index;

        out_map->module_count = i + 1u;
        memcpy(module->file_name, planned->file_name,
               strlen(planned->file_name) + 1u);

        {
            uint8_t *file_bytes = NULL;
            status = read_module_file(staging_directory, planned->file_name,
                                      &file_bytes, &module->file_size);
            if (status != APEX_NATIVE_LOAD_OK) goto failed;
            module->file_bytes = file_bytes;
        }
        if (module->file_size > APEX_ANDROID_NATIVE_MAX_TOTAL_SIZE -
                                    total_file_bytes) {
            status = APEX_NATIVE_LOAD_ERR_LIMIT;
            goto failed;
        }
        total_file_bytes += module->file_size;

        if (apex_elf_inspect(module->file_bytes, module->file_size,
                             &inspected) != APEX_ELF_OK ||
            inspected.elf_type != 3u || inspected.machine != 183u ||
            strcmp(inspected.soname, planned->elf.soname) != 0 ||
            inspected.image_size == 0u ||
            inspected.image_size > APEX_ANDROID_NATIVE_LOADER_MAX_IMAGE_BYTES) {
            status = APEX_NATIVE_LOAD_ERR_ELF;
            goto failed;
        }
        module->elf = inspected;
        memcpy(module->soname, inspected.soname, strlen(inspected.soname) + 1u);

        for (segment_index = 0u; segment_index < inspected.segment_count;
             ++segment_index) {
            uint64_t segment_alignment =
                inspected.segments[segment_index].alignment;
            if (segment_alignment > NATIVE_LOADER_MAX_SEGMENT_ALIGNMENT) {
                status = APEX_NATIVE_LOAD_ERR_LIMIT;
                goto failed;
            }
            if (segment_alignment > alignment) alignment = segment_alignment;
        }
        if (!align_up_u64(guest_cursor, alignment, &bias) ||
            bias > UINT64_MAX - inspected.min_vaddr ||
            bias > UINT64_MAX - inspected.max_vaddr) {
            status = APEX_NATIVE_LOAD_ERR_LIMIT;
            goto failed;
        }
        guest_start = bias + inspected.min_vaddr;
        guest_end = bias + inspected.max_vaddr;
        if (guest_end <= guest_start ||
            guest_end > UINT64_MAX - NATIVE_LOADER_GUEST_GAP ||
            !align_up_u64(guest_end + NATIVE_LOADER_GUEST_GAP,
                          NATIVE_LOADER_GUEST_ALIGNMENT, &next_cursor)) {
            status = APEX_NATIVE_LOAD_ERR_LIMIT;
            goto failed;
        }
        module->load_bias = bias;
        module->guest_start = guest_start;
        module->guest_end = guest_end;
        module->image_size = (size_t)inspected.image_size;
        if (module->image_size > APEX_ANDROID_NATIVE_LOADER_MAX_TOTAL_IMAGE_BYTES -
                                     out_map->total_image_bytes) {
            status = APEX_NATIVE_LOAD_ERR_LIMIT;
            goto failed;
        }
        out_map->total_image_bytes += module->image_size;
        module->image_bytes = (uint8_t *)calloc(1u, module->image_size);
        if (module->image_bytes == NULL) {
            status = APEX_NATIVE_LOAD_ERR_MEMORY;
            goto failed;
        }
        if (guest_end > out_map->guest_end) out_map->guest_end = guest_end;
        if (plan_index == plan->root_index) out_map->root_module_index = i;
        guest_cursor = next_cursor;
    }

    if (out_map->module_count == 0u ||
        out_map->root_module_index >= out_map->module_count) {
        status = APEX_NATIVE_LOAD_ERR_ELF;
        goto failed;
    }

    /*
     * Phase 2: publish every local module, then registered platform modules
     * and virtual callout exports in the same symbol scope before relocations.
     */
    for (i = 0u; i < out_map->module_count; ++i) {
        ApexAndroidLoadedNativeModule *module = &out_map->modules[i];
        ApexElfInfo loaded_info = module->elf;
        ApexAndroidLinkerStatus linker_status;
        loaded_info.load_bias = module->load_bias;
        loaded_info.loaded = 1u;
        linker_status = apex_android_linker_add_loaded(
            &out_map->linker, module->file_bytes, module->file_size,
            &loaded_info);
        if (linker_status != APEX_LINKER_OK) {
            status = linker_status == APEX_LINKER_ERR_LIMIT ?
                APEX_NATIVE_LOAD_ERR_LIMIT : APEX_NATIVE_LOAD_ERR_LINKER;
            goto failed;
        }
        module->elf = loaded_info;
    }

    status = copy_platform_exports(out_map, platform_linker, plan);
    if (status != APEX_NATIVE_LOAD_OK) goto failed;

    /*
     * Phase 3: stage each PT_LOAD image and resolve supported symbol relocations
     * using the now-complete application link map.
     */
    for (i = 0u; i < out_map->module_count; ++i) {
        ApexAndroidLoadedNativeModule *module = &out_map->modules[i];
        ApexElfInfo loaded_info;
        ApexElfStatus elf_status = apex_elf_load_image_resolved(
            module->file_bytes, module->file_size, module->load_bias,
            apex_android_linker_resolve, &out_map->linker,
            module->image_bytes, module->image_size, &loaded_info);
        if (elf_status != APEX_ELF_OK) {
            status = elf_status == APEX_ELF_ERR_SYMBOL ?
                APEX_NATIVE_LOAD_ERR_SYMBOL :
                elf_status == APEX_ELF_ERR_LIMIT ||
                elf_status == APEX_ELF_ERR_BUFFER_TOO_SMALL ?
                APEX_NATIVE_LOAD_ERR_LIMIT : APEX_NATIVE_LOAD_ERR_ELF;
            goto failed;
        }
        module->elf = loaded_info;
    }

    free(plan);
    return APEX_NATIVE_LOAD_OK;

failed:
    free(plan);
    apex_android_native_load_map_destroy(out_map);
    return status;
}

ApexAndroidNativeLoadStatus apex_android_native_load_map_create(
    const char *staging_directory, const char *root_file_name,
    uint64_t guest_base, ApexAndroidNativeLoadMap *out_map) {
    return apex_android_native_load_map_create_with_linker(
        staging_directory, root_file_name, guest_base, NULL, out_map);
}

static ApexAndroidNativeLoadStatus guest_memory_status_to_loader(
    ApexGuestMemoryStatus status) {
    if (status == APEX_GUEST_MEMORY_ERR_LIMIT)
        return APEX_NATIVE_LOAD_ERR_LIMIT;
    if (status == APEX_GUEST_MEMORY_ERR_ARGUMENT ||
        status == APEX_GUEST_MEMORY_ERR_RANGE)
        return APEX_NATIVE_LOAD_ERR_ARGUMENT;
    return APEX_NATIVE_LOAD_ERR_MEMORY;
}

ApexAndroidNativeLoadStatus apex_android_native_load_map_map_guest(
    const ApexAndroidNativeLoadMap *map, ApexGuestAddressSpace *space) {
    uint64_t mapped_base[APEX_GUEST_MEMORY_MAX_REGIONS];
    size_t mapped_size[APEX_GUEST_MEMORY_MAX_REGIONS];
    uint32_t mapped_count = 0u, i, j;
    if (map == NULL || space == NULL || map->module_count == 0u ||
        map->module_count > APEX_ANDROID_DEPS_MAX_MODULES)
        return APEX_NATIVE_LOAD_ERR_ARGUMENT;

    for (i = 0u; i < map->module_count; ++i) {
        const ApexAndroidLoadedNativeModule *module = &map->modules[i];
        if (module->image_bytes == NULL || module->image_size == 0u ||
            module->elf.segment_count == 0u ||
            module->elf.segment_count > APEX_ELF_MAX_SEGMENTS)
            goto invalid_module;

        for (j = 0u; j < module->elf.segment_count; ++j) {
            const ApexElfSegment *segment = &module->elf.segments[j];
            uint64_t image_offset = segment->virtual_address -
                                    module->elf.min_vaddr;
            uint64_t guest_address;
            uint8_t permissions = 0u;
            ApexGuestMemoryStatus memory_status;

            if ((segment->flags & 4u) != 0u)
                permissions |= APEX_GUEST_MEM_READ;
            if ((segment->flags & 2u) != 0u)
                permissions |= APEX_GUEST_MEM_WRITE;
            if ((segment->flags & 1u) != 0u)
                permissions |= APEX_GUEST_MEM_EXEC;
            if (permissions == 0u || segment->memory_size == 0u ||
                segment->memory_size > (uint64_t)SIZE_MAX ||
                image_offset > module->image_size ||
                segment->memory_size >
                    (uint64_t)module->image_size - image_offset ||
                segment->virtual_address > UINT64_MAX - module->load_bias ||
                mapped_count >= APEX_GUEST_MEMORY_MAX_REGIONS)
                goto invalid_module;

            guest_address = module->load_bias + segment->virtual_address;
            memory_status = apex_guest_address_space_map(
                space, guest_address, (size_t)segment->memory_size,
                module->image_bytes + (size_t)image_offset, permissions);
            if (memory_status != APEX_GUEST_MEMORY_OK) {
                while (mapped_count != 0u) {
                    --mapped_count;
                    (void)apex_guest_address_space_unmap(
                        space, mapped_base[mapped_count],
                        mapped_size[mapped_count]);
                }
                return guest_memory_status_to_loader(memory_status);
            }
            mapped_base[mapped_count] = guest_address;
            mapped_size[mapped_count] = (size_t)segment->memory_size;
            ++mapped_count;
        }
    }
    return APEX_NATIVE_LOAD_OK;

invalid_module:
    while (mapped_count != 0u) {
        --mapped_count;
        (void)apex_guest_address_space_unmap(
            space, mapped_base[mapped_count], mapped_size[mapped_count]);
    }
    return APEX_NATIVE_LOAD_ERR_ELF;
}

ApexAndroidNativeLoadStatus apex_android_native_load_map_unmap_guest(
    const ApexAndroidNativeLoadMap *map, ApexGuestAddressSpace *space) {
    uint32_t i, j, removed = 0u;
    if (map == NULL || space == NULL || map->module_count == 0u ||
        map->module_count > APEX_ANDROID_DEPS_MAX_MODULES)
        return APEX_NATIVE_LOAD_ERR_ARGUMENT;
    for (i = 0u; i < map->module_count; ++i) {
        const ApexAndroidLoadedNativeModule *module = &map->modules[i];
        for (j = 0u; j < module->elf.segment_count; ++j) {
            const ApexElfSegment *segment = &module->elf.segments[j];
            ApexGuestMemoryStatus memory_status;
            uint64_t guest_address;
            if (segment->virtual_address > UINT64_MAX - module->load_bias ||
                segment->memory_size > (uint64_t)SIZE_MAX)
                return APEX_NATIVE_LOAD_ERR_ELF;
            guest_address = module->load_bias + segment->virtual_address;
            memory_status = apex_guest_address_space_unmap(
                space, guest_address, (size_t)segment->memory_size);
            if (memory_status == APEX_GUEST_MEMORY_OK) {
                ++removed;
            } else if (memory_status != APEX_GUEST_MEMORY_ERR_NOT_FOUND) {
                return guest_memory_status_to_loader(memory_status);
            }
        }
    }
    return removed != 0u ? APEX_NATIVE_LOAD_OK :
                           APEX_NATIVE_LOAD_ERR_MEMORY;
}

const ApexAndroidLoadedNativeModule *apex_android_native_load_map_find(
    const ApexAndroidNativeLoadMap *map, const char *soname) {
    uint32_t i;
    if (map == NULL || soname == NULL || soname[0] == '\0') return NULL;
    for (i = 0u; i < map->module_count; ++i) {
        if (strcmp(map->modules[i].soname, soname) == 0)
            return &map->modules[i];
    }
    return NULL;
}

ApexAndroidNativeLoadStatus apex_android_native_load_map_run_constructors(
    const ApexAndroidNativeLoadMap *map, ApexGuestCpuRunner *runner,
    uint64_t argc, uint64_t argv, uint64_t envp,
    uint64_t instruction_budget_per_constructor, uint32_t *out_executed) {
    uint32_t module_index;
    ApexGuestAddressSpace *space;

    if (out_executed != NULL) *out_executed = 0u;
    if (map == NULL || runner == NULL || out_executed == NULL ||
        map->module_count == 0u ||
        map->module_count > APEX_ANDROID_DEPS_MAX_MODULES ||
        !runner->initialized || runner->space == NULL ||
        instruction_budget_per_constructor == 0u ||
        runner->stop_pc != APEX_ANDROID_NATIVE_CONSTRUCTOR_RETURN_PC)
        return APEX_NATIVE_LOAD_ERR_ARGUMENT;

    space = runner->space;
    if (runner->state.sp < 16u || (runner->state.sp & 15u) != 0u ||
        apex_guest_address_space_check(space, runner->state.sp - 1u, 1u,
            APEX_GUEST_MEM_WRITE) != APEX_GUEST_MEMORY_OK)
        return APEX_NATIVE_LOAD_ERR_MEMORY;

    /* Module array order is dependency-first, as produced by the planner. */
    for (module_index = 0u; module_index < map->module_count; ++module_index) {
        const ApexAndroidLoadedNativeModule *module = &map->modules[module_index];
        uint64_t *functions = NULL;
        size_t function_count = 0u, i;
        ApexElfStatus elf_status;

        if (module->image_bytes == NULL || !module->elf.loaded)
            return APEX_NATIVE_LOAD_ERR_ELF;
        elf_status = apex_elf_get_init_functions(&module->elf,
            module->image_bytes, module->image_size, NULL, 0u, &function_count);
        if (elf_status != APEX_ELF_OK &&
            elf_status != APEX_ELF_ERR_BUFFER_TOO_SMALL)
            return APEX_NATIVE_LOAD_ERR_ELF;
        if (function_count == 0u) continue;
        if (function_count > APEX_ANDROID_NATIVE_MAX_CONSTRUCTORS ||
            function_count > SIZE_MAX / sizeof(*functions))
            return APEX_NATIVE_LOAD_ERR_LIMIT;
        functions = (uint64_t *)malloc(function_count * sizeof(*functions));
        if (functions == NULL) return APEX_NATIVE_LOAD_ERR_MEMORY;
        elf_status = apex_elf_get_init_functions(&module->elf,
            module->image_bytes, module->image_size, functions,
            function_count, &function_count);
        if (elf_status != APEX_ELF_OK) {
            free(functions);
            return APEX_NATIVE_LOAD_ERR_ELF;
        }
        for (i = 0u; i < function_count; ++i) {
            ApexGuestCpuStatus cpu_status;
            if ((functions[i] & 3u) != 0u ||
                apex_guest_address_space_check(space, functions[i], 4u,
                    APEX_GUEST_MEM_EXEC) != APEX_GUEST_MEMORY_OK) {
                free(functions);
                return APEX_NATIVE_LOAD_ERR_MEMORY;
            }
            runner->state.pc = functions[i];
            runner->state.x[0] = argc;
            runner->state.x[1] = argv;
            runner->state.x[2] = envp;
            runner->state.x[30] = APEX_ANDROID_NATIVE_CONSTRUCTOR_RETURN_PC;
            cpu_status = apex_guest_cpu_run(runner,
                instruction_budget_per_constructor, NULL);
            if (cpu_status != APEX_GUEST_CPU_HALTED) {
                free(functions);
                return cpu_status == APEX_GUEST_CPU_BUDGET_EXHAUSTED ?
                    APEX_NATIVE_LOAD_ERR_CONSTRUCTOR_BUDGET :
                    APEX_NATIVE_LOAD_ERR_CONSTRUCTOR;
            }
            ++(*out_executed);
        }
        free(functions);
    }
    return APEX_NATIVE_LOAD_OK;
}

const char *apex_android_native_load_status_string(
    ApexAndroidNativeLoadStatus status) {
    switch (status) {
        case APEX_NATIVE_LOAD_OK: return "all local native modules mapped and supported relocations applied";
        case APEX_NATIVE_LOAD_ERR_ARGUMENT: return "invalid load-map argument";
        case APEX_NATIVE_LOAD_ERR_DEPENDENCY: return "one or more DT_NEEDED libraries are missing";
        case APEX_NATIVE_LOAD_ERR_IO: return "native library file read failed";
        case APEX_NATIVE_LOAD_ERR_ELF: return "unsupported or invalid ELF image";
        case APEX_NATIVE_LOAD_ERR_SYMBOL: return "unresolved strong ELF symbol import";
        case APEX_NATIVE_LOAD_ERR_LIMIT: return "native load-map resource limit exceeded";
        case APEX_NATIVE_LOAD_ERR_MEMORY: return "native load-map allocation failed";
        case APEX_NATIVE_LOAD_ERR_LINKER: return "native module registration failed";
        case APEX_NATIVE_LOAD_ERR_CONSTRUCTOR: return "native constructor execution failed";
        case APEX_NATIVE_LOAD_ERR_CONSTRUCTOR_BUDGET: return "native constructor instruction budget exhausted";
        default: return "unknown native load-map error";
    }
}
