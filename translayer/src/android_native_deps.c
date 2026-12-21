#include "android_native_deps.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NATIVE_DEPS_FILE_LIMIT APEX_ANDROID_NATIVE_MAX_LIBRARY_SIZE
#define NATIVE_DEPS_TOTAL_LIMIT APEX_ANDROID_NATIVE_MAX_TOTAL_SIZE

static int has_so_suffix(const char *name) {
    size_t length;
    if (name == NULL) return 0;
    length = strlen(name);
    return length > 3u && memcmp(name + length - 3u, ".so", 3u) == 0;
}

static int safe_library_file_name(const char *name) {
    size_t i, length;
    if (name == NULL) return 0;
    length = strlen(name);
    if (length < 4u || length >= APEX_ANDROID_NATIVE_NAME_CAPACITY ||
        name[0] == '.' || !has_so_suffix(name) || strstr(name, "..") != NULL)
        return 0;
    for (i = 0u; i < length; ++i) {
        unsigned char ch = (unsigned char)name[i];
        if (!(isalnum(ch) || ch == '_' || ch == '-' || ch == '.' || ch == '+'))
            return 0;
    }
    return 1;
}

static int safe_module_name(const char *name) {
    size_t length = 0u;
    if (name == NULL) return 0;
    while (length < APEX_ELF_NAME_CAPACITY && name[length] != '\0') ++length;
    return length > 0u && length < APEX_ELF_NAME_CAPACITY;
}

static int build_path(const char *directory, const char *file_name,
                      char *out_path, size_t capacity) {
    size_t directory_length;
    int written;
    if (directory == NULL || file_name == NULL || out_path == NULL ||
        capacity == 0u || !safe_library_file_name(file_name)) return 0;
    directory_length = strlen(directory);
    if (directory_length == 0u) return 0;
    written = snprintf(out_path, capacity, "%s%s%s", directory,
        directory[directory_length - 1u] == '/' ? "" : "/", file_name);
    return written >= 0 && (size_t)written < capacity;
}

static ApexAndroidDependencyStatus inspect_library_file(
    const char *directory, const char *file_name, uint8_t **out_bytes,
    size_t *out_size, ApexElfInfo *out_info) {
    char path[APEX_ANDROID_NATIVE_PATH_CAPACITY];
    struct stat before, after;
    uint8_t *bytes = NULL;
    size_t offset = 0u;
    int fd = -1;

    if (out_bytes != NULL) *out_bytes = NULL;
    if (out_size != NULL) *out_size = 0u;
    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (directory == NULL || out_bytes == NULL || out_size == NULL ||
        out_info == NULL || !build_path(directory, file_name, path, sizeof(path)))
        return APEX_DEPS_ERR_ARGUMENT;

    if (lstat(path, &before) != 0) return APEX_DEPS_ERR_IO;
    if (!S_ISREG(before.st_mode) || before.st_size <= 0)
        return APEX_DEPS_ERR_IO;
    if ((uint64_t)before.st_size > NATIVE_DEPS_FILE_LIMIT ||
        (uint64_t)before.st_size > (uint64_t)SIZE_MAX)
        return APEX_DEPS_ERR_LIMIT;

    fd = open(path, O_RDONLY | O_NOFOLLOW);
    if (fd < 0) return APEX_DEPS_ERR_IO;
    if (fstat(fd, &after) != 0 || !S_ISREG(after.st_mode) ||
        after.st_dev != before.st_dev || after.st_ino != before.st_ino ||
        after.st_size != before.st_size) {
        (void)close(fd);
        return APEX_DEPS_ERR_IO;
    }

    bytes = (uint8_t *)malloc((size_t)after.st_size);
    if (bytes == NULL) {
        (void)close(fd);
        return APEX_DEPS_ERR_LIMIT;
    }

    while (offset < (size_t)after.st_size) {
        ssize_t got = read(fd, bytes + offset, (size_t)after.st_size - offset);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) {
            free(bytes);
            (void)close(fd);
            return APEX_DEPS_ERR_IO;
        }
        offset += (size_t)got;
    }
    if (close(fd) != 0) {
        free(bytes);
        return APEX_DEPS_ERR_IO;
    }

    if (apex_elf_inspect(bytes, offset, out_info) != APEX_ELF_OK ||
        out_info->machine != 183u || out_info->segment_count == 0u ||
        !safe_module_name(out_info->soname)) {
        free(bytes);
        memset(out_info, 0, sizeof(*out_info));
        return APEX_DEPS_ERR_ELF;
    }

    *out_bytes = bytes;
    *out_size = offset;
    return APEX_DEPS_OK;
}

static int find_soname(const ApexAndroidDependencyPlan *plan,
                       const char *soname) {
    uint32_t i;
    for (i = 0u; i < plan->discovered_count; ++i) {
        if (strcmp(plan->nodes[i].elf.soname, soname) == 0)
            return (int)i;
    }
    return -1;
}

static int find_file_name(const ApexAndroidDependencyPlan *plan,
                          const char *file_name) {
    uint32_t i;
    for (i = 0u; i < plan->discovered_count; ++i) {
        if (strcmp(plan->nodes[i].file_name, file_name) == 0)
            return (int)i;
    }
    return -1;
}

static ApexAndroidDependencyStatus visit_dependencies(
    ApexAndroidDependencyPlan *plan, uint8_t index,
    uint8_t state[APEX_ANDROID_DEPS_MAX_MODULES],
    const ApexAndroidLinker *platform_linker) {
    ApexAndroidDependencyNode *node;
    uint32_t i;
    if (index >= plan->discovered_count) return APEX_DEPS_ERR_ELF;
    if (state[index] == 2u) return APEX_DEPS_OK;
    if (state[index] == 1u) {
        ++plan->cycle_count;
        return APEX_DEPS_OK;
    }

    state[index] = 1u;
    node = &plan->nodes[index];
    for (i = 0u; i < node->elf.needed_count; ++i) {
        const char *needed = node->elf.needed[i];
        int provider;
        node->needed_provider[i] = APEX_ANDROID_DEPS_NO_PROVIDER;
        if (!safe_module_name(needed)) return APEX_DEPS_ERR_ELF;
        provider = find_soname(plan, needed);
        if (provider < 0) {
            if (apex_android_linker_has_provider(platform_linker, needed)) {
                node->needed_provider[i] =
                    (uint8_t)APEX_ANDROID_DEPS_EXTERNAL_PROVIDER;
                continue;
            }
            if (plan->missing_dependency_count == 0u) {
                memcpy(plan->first_missing_from_soname, node->elf.soname,
                       strlen(node->elf.soname) + 1u);
                memcpy(plan->first_missing_soname, needed, strlen(needed) + 1u);
            }
            ++plan->missing_dependency_count;
            continue;
        }

        node->needed_provider[i] = (uint8_t)provider;
        if (state[provider] == 1u) {
            ++plan->cycle_count;
            continue;
        }
        if (state[provider] == 0u) {
            ApexAndroidDependencyStatus status =
                visit_dependencies(plan, (uint8_t)provider, state,
                                   platform_linker);
            if (status != APEX_DEPS_OK) return status;
        }
    }

    state[index] = 2u;
    ++plan->reachable_count;
    if (plan->load_order_count >= APEX_ANDROID_DEPS_MAX_MODULES)
        return APEX_DEPS_ERR_LIMIT;
    plan->load_order[plan->load_order_count++] = index;
    return APEX_DEPS_OK;
}

ApexAndroidDependencyStatus apex_android_native_build_dependency_plan_with_linker(
    const char *staging_directory, const char *root_file_name,
    const ApexAndroidLinker *platform_linker,
    ApexAndroidDependencyPlan *out_plan) {
    struct stat directory_stat;
    DIR *directory = NULL;
    struct dirent *entry;
    uint64_t total_bytes = 0u;
    uint8_t visit_state[APEX_ANDROID_DEPS_MAX_MODULES];
    int root_index;

    if (out_plan != NULL) memset(out_plan, 0, sizeof(*out_plan));
    if (staging_directory == NULL || root_file_name == NULL ||
        out_plan == NULL || !safe_library_file_name(root_file_name))
        return APEX_DEPS_ERR_ARGUMENT;

    if (lstat(staging_directory, &directory_stat) != 0 ||
        !S_ISDIR(directory_stat.st_mode))
        return APEX_DEPS_ERR_IO;
    directory = opendir(staging_directory);
    if (directory == NULL) return APEX_DEPS_ERR_IO;

    while ((entry = readdir(directory)) != NULL) {
        struct stat entry_stat;
        char path[APEX_ANDROID_NATIVE_PATH_CAPACITY];
        ApexAndroidDependencyNode *node;
        uint8_t *bytes = NULL;
        size_t byte_count = 0u;
        ApexElfInfo info;
        ApexAndroidDependencyStatus status;
        uint32_t i;
        int written;

        if (entry->d_name[0] == '.' || !safe_library_file_name(entry->d_name))
            continue;
        written = snprintf(path, sizeof(path), "%s%s%s", staging_directory,
            staging_directory[strlen(staging_directory) - 1u] == '/' ? "" : "/",
            entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(path)) {
            (void)closedir(directory);
            return APEX_DEPS_ERR_LIMIT;
        }
        if (lstat(path, &entry_stat) != 0) {
            (void)closedir(directory);
            return APEX_DEPS_ERR_IO;
        }
        /* Ignore symlinks and non-regular objects; never follow them. */
        if (!S_ISREG(entry_stat.st_mode)) continue;
        if (out_plan->discovered_count >= APEX_ANDROID_DEPS_MAX_MODULES) {
            (void)closedir(directory);
            return APEX_DEPS_ERR_LIMIT;
        }
        if (entry_stat.st_size <= 0 ||
            (uint64_t)entry_stat.st_size > NATIVE_DEPS_FILE_LIMIT ||
            total_bytes > NATIVE_DEPS_TOTAL_LIMIT -
                              (uint64_t)entry_stat.st_size) {
            (void)closedir(directory);
            return APEX_DEPS_ERR_LIMIT;
        }

        status = inspect_library_file(staging_directory, entry->d_name,
                                      &bytes, &byte_count, &info);
        if (status != APEX_DEPS_OK) {
            (void)closedir(directory);
            return status;
        }
        free(bytes);
        total_bytes += byte_count;

        for (i = 0u; i < out_plan->discovered_count; ++i) {
            if (strcmp(out_plan->nodes[i].elf.soname, info.soname) == 0) {
                (void)closedir(directory);
                return APEX_DEPS_ERR_DUPLICATE_SONAME;
            }
        }

        node = &out_plan->nodes[out_plan->discovered_count];
        memset(node, 0, sizeof(*node));
        memcpy(node->file_name, entry->d_name, strlen(entry->d_name) + 1u);
        node->elf = info;
        memset(node->needed_provider, APEX_ANDROID_DEPS_NO_PROVIDER,
               sizeof(node->needed_provider));
        ++out_plan->discovered_count;
    }
    (void)closedir(directory);

    root_index = find_file_name(out_plan, root_file_name);
    if (root_index < 0) return APEX_DEPS_ERR_ROOT_NOT_FOUND;
    out_plan->root_index = (uint8_t)root_index;
    memset(visit_state, 0, sizeof(visit_state));
    {
        ApexAndroidDependencyStatus status = visit_dependencies(
            out_plan, (uint8_t)root_index, visit_state, platform_linker);
        if (status != APEX_DEPS_OK) return status;
    }
    return out_plan->missing_dependency_count == 0u ?
        APEX_DEPS_OK : APEX_DEPS_ERR_MISSING;
}

ApexAndroidDependencyStatus apex_android_native_build_dependency_plan(
    const char *staging_directory, const char *root_file_name,
    ApexAndroidDependencyPlan *out_plan) {
    return apex_android_native_build_dependency_plan_with_linker(
        staging_directory, root_file_name, NULL, out_plan);
}

const char *apex_android_dependency_status_string(
    ApexAndroidDependencyStatus status) {
    switch (status) {
        case APEX_DEPS_OK: return "all APK native dependencies are present";
        case APEX_DEPS_ERR_ARGUMENT: return "invalid argument or unsafe library filename";
        case APEX_DEPS_ERR_IO: return "staged native library directory read failed";
        case APEX_DEPS_ERR_ELF: return "invalid ARM64 ELF metadata or missing SONAME";
        case APEX_DEPS_ERR_LIMIT: return "native dependency scan limit exceeded";
        case APEX_DEPS_ERR_DUPLICATE_SONAME: return "duplicate native library SONAME";
        case APEX_DEPS_ERR_ROOT_NOT_FOUND: return "selected root native library was not found";
        case APEX_DEPS_ERR_MISSING: return "one or more DT_NEEDED libraries are not staged";
        default: return "unknown native dependency error";
    }
}
