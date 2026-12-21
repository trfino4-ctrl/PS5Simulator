#include "android_linker.h"

#include <string.h>

#define ELF_SHN_UNDEF 0u
#define ELF_SHN_ABS 0xfff1u
#define ELF_STB_GLOBAL 1u
#define ELF_STB_WEAK 2u
#define ELF_STT_NOTYPE 0u
#define ELF_STT_OBJECT 1u
#define ELF_STT_FUNC 2u
#define ELF_STV_DEFAULT 0u
#define ELF_STV_PROTECTED 3u

static size_t bounded_length(const char *text, size_t capacity) {
    size_t length = 0;
    if (text == NULL) return capacity;
    while (length < capacity && text[length] != '\0') ++length;
    return length;
}

static int same_name(const char *left, const char *right, size_t capacity) {
    size_t a = bounded_length(left, capacity);
    size_t b = bounded_length(right, capacity);
    return a < capacity && b < capacity && a == b &&
           memcmp(left, right, a) == 0;
}

void apex_android_linker_reset(ApexAndroidLinker *linker) {
    if (linker != NULL) memset(linker, 0, sizeof(*linker));
}

ApexAndroidLinkerStatus apex_android_linker_add_loaded(
    ApexAndroidLinker *linker, const uint8_t *file, size_t file_size,
    const ApexElfInfo *loaded_info) {
    uint32_t i;
    ApexAndroidLinkerModule *module;

    if (linker == NULL || file == NULL || file_size == 0 ||
        loaded_info == NULL) return APEX_LINKER_ERR_ARGUMENT;
    if (!loaded_info->loaded || loaded_info->machine != 183u ||
        loaded_info->segment_count == 0 || loaded_info->soname[0] == '\0' ||
        bounded_length(loaded_info->soname, APEX_ELF_NAME_CAPACITY) >=
            APEX_ELF_NAME_CAPACITY)
        return APEX_LINKER_ERR_MODULE;
    if (linker->count > APEX_ANDROID_LINKER_MAX_MODULES)
        return APEX_LINKER_ERR_MODULE;

    for (i = 0; i < linker->count; ++i) {
        const ApexAndroidLinkerModule *existing = &linker->modules[i];
        if (existing->active &&
            same_name(existing->elf.soname, loaded_info->soname,
                      APEX_ELF_NAME_CAPACITY))
            return APEX_LINKER_ERR_DUPLICATE;
    }
    if (linker->count >= APEX_ANDROID_LINKER_MAX_MODULES)
        return APEX_LINKER_ERR_LIMIT;

    module = &linker->modules[linker->count];
    memset(module, 0, sizeof(*module));
    module->file = file;
    module->file_size = file_size;
    module->elf = *loaded_info;
    module->active = 1u;
    ++linker->count;
    return APEX_LINKER_OK;
}

ApexAndroidLinkerStatus apex_android_linker_add_callout(
    ApexAndroidLinker *linker, const char *provider_soname,
    const char *symbol_name, const char *version_name,
    uint64_t guest_address) {
    size_t provider_length, symbol_length, version_length;
    uint32_t i;
    ApexAndroidLinkerCallout *callout;
    if (linker == NULL || provider_soname == NULL || symbol_name == NULL ||
        version_name == NULL || guest_address == 0u)
        return APEX_LINKER_ERR_ARGUMENT;
    provider_length = bounded_length(provider_soname, APEX_ELF_NAME_CAPACITY);
    symbol_length = bounded_length(symbol_name, APEX_ELF_SYMBOL_NAME_CAPACITY);
    version_length = bounded_length(version_name, APEX_ELF_VERSION_NAME_CAPACITY);
    if (provider_length == 0u || provider_length >= APEX_ELF_NAME_CAPACITY ||
        symbol_length == 0u || symbol_length >= APEX_ELF_SYMBOL_NAME_CAPACITY ||
        version_length >= APEX_ELF_VERSION_NAME_CAPACITY)
        return APEX_LINKER_ERR_ARGUMENT;
    if (linker->callout_count > APEX_ANDROID_LINKER_MAX_CALLOUTS)
        return APEX_LINKER_ERR_MODULE;
    for (i = 0u; i < linker->callout_count; ++i) {
        const ApexAndroidLinkerCallout *existing = &linker->callouts[i];
        if (existing->active &&
            same_name(existing->provider_soname, provider_soname,
                      APEX_ELF_NAME_CAPACITY) &&
            same_name(existing->symbol_name, symbol_name,
                      APEX_ELF_SYMBOL_NAME_CAPACITY) &&
            same_name(existing->version_name, version_name,
                      APEX_ELF_VERSION_NAME_CAPACITY))
            return APEX_LINKER_ERR_CALLOUT_DUPLICATE;
    }
    if (linker->callout_count >= APEX_ANDROID_LINKER_MAX_CALLOUTS)
        return APEX_LINKER_ERR_CALLOUT_LIMIT;
    callout = &linker->callouts[linker->callout_count++];
    memset(callout, 0, sizeof(*callout));
    memcpy(callout->provider_soname, provider_soname, provider_length + 1u);
    memcpy(callout->symbol_name, symbol_name, symbol_length + 1u);
    memcpy(callout->version_name, version_name, version_length + 1u);
    callout->guest_address = guest_address;
    callout->active = 1u;
    return APEX_LINKER_OK;
}

int apex_android_linker_has_provider(const ApexAndroidLinker *linker,
    const char *provider_soname) {
    uint32_t i;
    if (linker == NULL || provider_soname == NULL ||
        bounded_length(provider_soname, APEX_ELF_NAME_CAPACITY) == 0u ||
        bounded_length(provider_soname, APEX_ELF_NAME_CAPACITY) >=
            APEX_ELF_NAME_CAPACITY) return 0;
    for (i = 0u; i < linker->count &&
         i < APEX_ANDROID_LINKER_MAX_MODULES; ++i) {
        if (linker->modules[i].active &&
            same_name(linker->modules[i].elf.soname, provider_soname,
                      APEX_ELF_NAME_CAPACITY)) return 1;
    }
    for (i = 0u; i < linker->callout_count &&
         i < APEX_ANDROID_LINKER_MAX_CALLOUTS; ++i) {
        if (linker->callouts[i].active &&
            same_name(linker->callouts[i].provider_soname, provider_soname,
                      APEX_ELF_NAME_CAPACITY)) return 1;
    }
    return 0;
}

int apex_android_linker_resolve(void *context, const ApexElfSymbol *imported,
    uint64_t *out_guest_address) {
    ApexAndroidLinker *linker = (ApexAndroidLinker *)context;
    uint32_t i;

    if (out_guest_address != NULL) *out_guest_address = 0;
    if (linker == NULL || imported == NULL || out_guest_address == NULL ||
        imported->name[0] == '\0') return 0;

    for (i = 0; i < linker->count; ++i) {
        const ApexAndroidLinkerModule *module = &linker->modules[i];
        uint32_t index;
        if (!module->active) continue;

        for (index = 1; index < module->elf.symbol_count; ++index) {
            ApexElfSymbol candidate;
            uint64_t address;

            if (apex_elf_get_symbol(module->file, module->file_size,
                                    &module->elf, index, &candidate) !=
                APEX_ELF_OK) return 0;
            if (candidate.section_index == ELF_SHN_UNDEF ||
                candidate.name[0] == '\0' ||
                !same_name(candidate.name, imported->name,
                           APEX_ELF_SYMBOL_NAME_CAPACITY))
                continue;
            if (candidate.binding != ELF_STB_GLOBAL &&
                candidate.binding != ELF_STB_WEAK) continue;
            if (candidate.visibility != ELF_STV_DEFAULT &&
                candidate.visibility != ELF_STV_PROTECTED) continue;
            if (candidate.type != ELF_STT_NOTYPE &&
                candidate.type != ELF_STT_OBJECT &&
                candidate.type != ELF_STT_FUNC) continue;
            if (imported->version_name[0] != '\0') {
                if (candidate.version_name[0] == '\0' ||
                    !same_name(candidate.version_name, imported->version_name,
                               APEX_ELF_VERSION_NAME_CAPACITY))
                    continue;
                if (imported->version_library[0] != '\0' &&
                    !same_name(module->elf.soname, imported->version_library,
                               APEX_ELF_NAME_CAPACITY))
                    continue;
            } else if (candidate.version_index > 1u &&
                       candidate.version_hidden) {
                /* A hidden/non-default version cannot satisfy an unversioned import. */
                continue;
            }

            if (candidate.section_index == ELF_SHN_ABS) {
                address = candidate.value;
            } else {
                if (candidate.value > UINT64_MAX - module->elf.load_bias)
                    return 0;
                address = module->elf.load_bias + candidate.value;
            }
            if (address == 0) return 0;
            *out_guest_address = address;
            return 1;
        }
    }
    for (i = 0u; i < linker->callout_count &&
         i < APEX_ANDROID_LINKER_MAX_CALLOUTS; ++i) {
        const ApexAndroidLinkerCallout *callout = &linker->callouts[i];
        if (!callout->active ||
            !same_name(callout->symbol_name, imported->name,
                       APEX_ELF_SYMBOL_NAME_CAPACITY))
            continue;
        if (imported->version_library[0] != '\0' &&
            !same_name(callout->provider_soname, imported->version_library,
                       APEX_ELF_NAME_CAPACITY))
            continue;
        if (imported->version_name[0] != '\0') {
            if (callout->version_name[0] == '\0' ||
                !same_name(callout->version_name, imported->version_name,
                           APEX_ELF_VERSION_NAME_CAPACITY))
                continue;
        } else if (callout->version_name[0] != '\0') {
            /* Unversioned imports bind only to a callout's default export. */
            continue;
        }
        *out_guest_address = callout->guest_address;
        return 1;
    }
    return 0;
}

ApexAndroidLinkerStatus apex_android_linker_check_dependencies(
    const ApexAndroidLinker *linker, const ApexElfInfo *module,
    char *missing_soname, size_t missing_capacity) {
    uint32_t i, j;
    if (missing_soname != NULL && missing_capacity != 0u)
        missing_soname[0] = '\0';
    if (linker == NULL || module == NULL)
        return APEX_LINKER_ERR_ARGUMENT;
    if (linker->count > APEX_ANDROID_LINKER_MAX_MODULES ||
        module->needed_count > APEX_ELF_MAX_NEEDED)
        return APEX_LINKER_ERR_MODULE;

    for (i = 0; i < module->needed_count; ++i) {
        const char *needed = module->needed[i];
        size_t length = bounded_length(needed, APEX_ELF_NAME_CAPACITY);
        int found = 0;
        if (length == 0u || length >= APEX_ELF_NAME_CAPACITY)
            return APEX_LINKER_ERR_MODULE;
        for (j = 0; j < linker->count; ++j) {
            const ApexAndroidLinkerModule *candidate = &linker->modules[j];
            if (candidate->active &&
                same_name(candidate->elf.soname, needed,
                          APEX_ELF_NAME_CAPACITY)) {
                found = 1;
                break;
            }
        }
        if (!found && apex_android_linker_has_provider(linker, needed))
            found = 1;
        if (!found) {
            if (missing_soname != NULL && missing_capacity != 0u) {
                size_t copy = length;
                if (copy >= missing_capacity) copy = missing_capacity - 1u;
                memcpy(missing_soname, needed, copy);
                missing_soname[copy] = '\0';
            }
            return APEX_LINKER_ERR_DEPENDENCY;
        }
    }
    return APEX_LINKER_OK;
}

const char *apex_android_linker_status_string(ApexAndroidLinkerStatus status) {
    switch (status) {
        case APEX_LINKER_OK: return "ok";
        case APEX_LINKER_ERR_ARGUMENT: return "invalid argument";
        case APEX_LINKER_ERR_LIMIT: return "module registry limit reached";
        case APEX_LINKER_ERR_DUPLICATE: return "duplicate module SONAME";
        case APEX_LINKER_ERR_MODULE: return "module is not a validated loaded AArch64 ELF";
        case APEX_LINKER_ERR_DEPENDENCY: return "required DT_NEEDED module is not loaded";
        case APEX_LINKER_ERR_CALLOUT_DUPLICATE: return "duplicate virtual callout export";
        case APEX_LINKER_ERR_CALLOUT_LIMIT: return "virtual callout export limit reached";
        default: return "unknown linker error";
    }
}
