#include "android_vulkan_bridge.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    APEX_VK_CALLOUT_GET_INSTANCE_PROC_ADDR = 0,
    APEX_VK_CALLOUT_ENUMERATE_INSTANCE_VERSION = 1,
    APEX_VK_CALLOUT_ENUMERATE_INSTANCE_EXTENSIONS = 2,
    APEX_VK_CALLOUT_CREATE_INSTANCE = 3,
    APEX_VK_CALLOUT_DESTROY_INSTANCE = 4,
    APEX_VK_CALLOUT_ENUMERATE_PHYSICAL_DEVICES = 5,
    APEX_VK_CALLOUT_GET_PHYSICAL_DEVICE_PROPERTIES = 6,
    APEX_VK_CALLOUT_GET_PHYSICAL_DEVICE_FEATURES = 7,
    APEX_VK_CALLOUT_GET_QUEUE_FAMILY_PROPERTIES = 8,
    APEX_VK_CALLOUT_GET_PHYSICAL_DEVICE_MEMORY_PROPERTIES = 9,
    APEX_VK_CALLOUT_ENUMERATE_DEVICE_EXTENSIONS = 10,
    APEX_VK_CALLOUT_CREATE_DEVICE = 11,
    APEX_VK_CALLOUT_DESTROY_DEVICE = 12,
    APEX_VK_CALLOUT_GET_DEVICE_QUEUE = 13,
    APEX_VK_CALLOUT_DEVICE_WAIT_IDLE = 14,
    APEX_VK_CALLOUT_QUEUE_WAIT_IDLE = 15,
    APEX_VK_CALLOUT_GET_DEVICE_PROC_ADDR = 16
};

static const char *const g_callout_names[APEX_ANDROID_VULKAN_CALLOUT_COUNT] = {
    "vkGetInstanceProcAddr",
    "vkEnumerateInstanceVersion",
    "vkEnumerateInstanceExtensionProperties",
    "vkCreateInstance",
    "vkDestroyInstance",
    "vkEnumeratePhysicalDevices",
    "vkGetPhysicalDeviceProperties",
    "vkGetPhysicalDeviceFeatures",
    "vkGetPhysicalDeviceQueueFamilyProperties",
    "vkGetPhysicalDeviceMemoryProperties",
    "vkEnumerateDeviceExtensionProperties",
    "vkCreateDevice",
    "vkDestroyDevice",
    "vkGetDeviceQueue",
    "vkDeviceWaitIdle",
    "vkQueueWaitIdle",
    "vkGetDeviceProcAddr"
};

static int read_guest_bytes(
    const ApexGuestAddressSpace *space, uint64_t address,
    void *destination, size_t size) {
    return space != NULL && address != 0u && destination != NULL &&
        size != 0u &&
        apex_guest_address_space_read(space, address, destination, size) ==
            APEX_GUEST_MEMORY_OK;
}

static int write_guest_bytes(
    ApexGuestAddressSpace *space, uint64_t address,
    const void *source, size_t size) {
    return space != NULL && address != 0u && source != NULL &&
        size != 0u &&
        apex_guest_address_space_write(space, address, source, size) ==
            APEX_GUEST_MEMORY_OK;
}

static int read_guest_string(
    const ApexGuestAddressSpace *space, uint64_t address,
    char *destination, size_t capacity, int allow_null) {
    size_t i;
    if (destination == NULL || capacity == 0u) return 0;
    destination[0] = '\0';
    if (address == 0u) return allow_null;
    for (i = 0u; i < capacity; ++i) {
        uint8_t ch;
        if (address > UINT64_MAX - (uint64_t)i ||
            !read_guest_bytes(space, address + (uint64_t)i, &ch, 1u))
            return 0;
        destination[i] = (char)ch;
        if (ch == 0u) return 1;
    }
    destination[capacity - 1u] = '\0';
    return 0;
}

static int read_guest_name_array(
    const ApexGuestAddressSpace *space, uint64_t guest_array,
    uint32_t count,
    char storage[APEX_ANDROID_VULKAN_MAX_NAME_LIST]
                 [APEX_ANDROID_VULKAN_MAX_NAME],
    const char *names[APEX_ANDROID_VULKAN_MAX_NAME_LIST]) {
    uint64_t pointers[APEX_ANDROID_VULKAN_MAX_NAME_LIST];
    uint32_t i;
    if (count > APEX_ANDROID_VULKAN_MAX_NAME_LIST) return 0;
    if (count == 0u) return 1;
    if (guest_array == 0u ||
        !read_guest_bytes(space, guest_array, pointers,
                          (size_t)count * sizeof(pointers[0]))) return 0;
    for (i = 0u; i < count; ++i) {
        if (!read_guest_string(space, pointers[i], storage[i],
                               APEX_ANDROID_VULKAN_MAX_NAME, 0)) return 0;
        names[i] = storage[i];
    }
    return 1;
}

static int callout_id_for_name(const char *name) {
    uint32_t i;
    if (name == NULL) return -1;
    for (i = 0u; i < APEX_ANDROID_VULKAN_CALLOUT_COUNT; ++i) {
        if (strcmp(name, g_callout_names[i]) == 0) return (int)i;
    }
    return -1;
}

uint64_t apex_android_vulkan_bridge_get_proc_address(
    const ApexAndroidVulkanBridge *bridge, const char *name) {
    int id;
    if (bridge == NULL || !bridge->initialized || name == NULL) return 0u;
    id = callout_id_for_name(name);
    if (id < 0) return 0u;
    return bridge->guest_addresses[(uint32_t)id];
}

static ApexAndroidVulkanHandle *find_guest_handle(
    ApexAndroidVulkanBridge *bridge, uint8_t kind, uint64_t guest_handle) {
    uint32_t i;
    if (bridge == NULL || guest_handle == 0u) return NULL;
    for (i = 0u; i < APEX_ANDROID_VULKAN_MAX_HANDLES; ++i) {
        ApexAndroidVulkanHandle *entry = &bridge->handles[i];
        if (entry->active && entry->kind == kind &&
            entry->guest_handle == guest_handle) return entry;
    }
    return NULL;
}

static int find_or_add_guest_handle(
    ApexAndroidVulkanBridge *bridge, uint8_t kind, uint64_t host_handle,
    uint64_t owner_guest_handle, uint64_t *out_guest_handle) {
    uint32_t i;
    ApexAndroidVulkanHandle *free_entry = NULL;
    if (out_guest_handle != NULL) *out_guest_handle = 0u;
    if (bridge == NULL || out_guest_handle == NULL || host_handle == 0u)
        return 0;
    for (i = 0u; i < APEX_ANDROID_VULKAN_MAX_HANDLES; ++i) {
        ApexAndroidVulkanHandle *entry = &bridge->handles[i];
        if (entry->active && entry->kind == kind &&
            entry->host_handle == host_handle &&
            entry->owner_guest_handle == owner_guest_handle) {
            *out_guest_handle = entry->guest_handle;
            return 1;
        }
        if (!entry->active && free_entry == NULL) free_entry = entry;
    }
    if (free_entry == NULL || bridge->next_guest_handle == 0u ||
        bridge->next_guest_handle > UINT64_MAX - UINT64_C(0x10))
        return 0;
    free_entry->guest_handle = bridge->next_guest_handle;
    free_entry->host_handle = host_handle;
    free_entry->owner_guest_handle = owner_guest_handle;
    free_entry->kind = kind;
    free_entry->active = 1u;
    bridge->next_guest_handle += UINT64_C(0x10);
    *out_guest_handle = free_entry->guest_handle;
    return 1;
}

static int host_handle_for_guest(
    const ApexAndroidVulkanBridge *bridge, uint8_t kind,
    uint64_t guest_handle, uint64_t *out_host_handle) {
    uint32_t i;
    if (out_host_handle != NULL) *out_host_handle = 0u;
    if (bridge == NULL || guest_handle == 0u || out_host_handle == NULL)
        return 0;
    for (i = 0u; i < APEX_ANDROID_VULKAN_MAX_HANDLES; ++i) {
        const ApexAndroidVulkanHandle *entry = &bridge->handles[i];
        if (entry->active && entry->kind == kind &&
            entry->guest_handle == guest_handle) {
            *out_host_handle = entry->host_handle;
            return 1;
        }
    }
    return 0;
}

static void remove_guest_handle(
    ApexAndroidVulkanBridge *bridge, uint8_t kind, uint64_t guest_handle) {
    ApexAndroidVulkanHandle *entry =
        find_guest_handle(bridge, kind, guest_handle);
    if (entry != NULL) memset(entry, 0, sizeof(*entry));
}

static void remove_owned_guest_handles(
    ApexAndroidVulkanBridge *bridge, uint8_t kind, uint64_t owner_guest_handle) {
    uint32_t i;
    if (bridge == NULL || owner_guest_handle == 0u) return;
    for (i = 0u; i < APEX_ANDROID_VULKAN_MAX_HANDLES; ++i) {
        ApexAndroidVulkanHandle *entry = &bridge->handles[i];
        if (entry->active && entry->kind == kind &&
            entry->owner_guest_handle == owner_guest_handle)
            memset(entry, 0, sizeof(*entry));
    }
}

static int linker_has_symbol(
    const ApexAndroidLinker *linker, const char *provider,
    const char *symbol) {
    uint32_t i;
    for (i = 0u; i < linker->callout_count; ++i) {
        const ApexAndroidLinkerCallout *entry = &linker->callouts[i];
        if (entry->active &&
            strcmp(entry->provider_soname, provider) == 0 &&
            strcmp(entry->symbol_name, symbol) == 0 &&
            entry->version_name[0] == '\0') return 1;
    }
    return 0;
}

static ApexGuestCpuCalloutAction vulkan_guest_callout(
    A64CpuState *state, ApexGuestAddressSpace *space, void *context);

static ApexAndroidVulkanStatus register_bridge_callouts(
    ApexAndroidVulkanBridge *bridge) {
    uint32_t i;
    if (bridge->runner->callout_count >
        APEX_GUEST_CPU_MAX_CALLOUTS - APEX_ANDROID_VULKAN_CALLOUT_COUNT)
        return APEX_ANDROID_VULKAN_ERR_LIMIT;
    if (bridge->linker->callout_count >
        APEX_ANDROID_LINKER_MAX_CALLOUTS - APEX_ANDROID_VULKAN_CALLOUT_COUNT)
        return APEX_ANDROID_VULKAN_ERR_LIMIT;

    for (i = 0u; i < APEX_ANDROID_VULKAN_CALLOUT_COUNT; ++i) {
        uint64_t address = bridge->guest_address_base +
            (uint64_t)i * APEX_ANDROID_VULKAN_CALLOUT_STRIDE;
        ApexGuestMemoryStatus memory_status;
        if (address > UINT64_MAX - 4u || (address & 3u) != 0u)
            return APEX_ANDROID_VULKAN_ERR_ADDRESS;
        memory_status = apex_guest_address_space_check(
            bridge->runner->space, address, 4u, APEX_GUEST_MEM_READ);
        if (memory_status != APEX_GUEST_MEMORY_ERR_NOT_FOUND)
            return APEX_ANDROID_VULKAN_ERR_ADDRESS;
        if (linker_has_symbol(bridge->linker, "libvulkan.so",
                              g_callout_names[i]))
            return APEX_ANDROID_VULKAN_ERR_LINKER;
        bridge->guest_addresses[i] = address;
        bridge->contexts[i].bridge = bridge;
        bridge->contexts[i].callout_id = i;
    }

    for (i = 0u; i < APEX_ANDROID_VULKAN_CALLOUT_COUNT; ++i) {
        if (apex_guest_cpu_register_callout(
                bridge->runner, bridge->guest_addresses[i],
                vulkan_guest_callout, &bridge->contexts[i]) !=
            APEX_GUEST_CPU_OK) {
            uint32_t rollback;
            for (rollback = 0u; rollback < i; ++rollback)
                (void)apex_guest_cpu_unregister_callout(
                    bridge->runner, bridge->guest_addresses[rollback]);
            return APEX_ANDROID_VULKAN_ERR_LIMIT;
        }
    }

    for (i = 0u; i < APEX_ANDROID_VULKAN_CALLOUT_COUNT; ++i) {
        if (apex_android_linker_add_callout(
                bridge->linker, "libvulkan.so", g_callout_names[i], "",
                bridge->guest_addresses[i]) != APEX_LINKER_OK) {
            /* The linker is an owned staging object; fail closed. */
            return APEX_ANDROID_VULKAN_ERR_LINKER;
        }
    }
    return APEX_ANDROID_VULKAN_OK;
}

ApexAndroidVulkanStatus apex_android_vulkan_bridge_init(
    ApexAndroidVulkanBridge *bridge,
    ApexGuestCpuRunner *runner,
    ApexAndroidLinker *linker,
    uint64_t guest_address_base,
    PFN_vkGetInstanceProcAddr host_get_instance_proc_addr) {
    if (bridge == NULL || runner == NULL || linker == NULL ||
        !runner->initialized || runner->space == NULL ||
        guest_address_base == 0u || (guest_address_base & 3u) != 0u ||
        guest_address_base > UINT64_MAX -
            ((uint64_t)(APEX_ANDROID_VULKAN_CALLOUT_COUNT - 1u) *
             APEX_ANDROID_VULKAN_CALLOUT_STRIDE) - 4u ||
        host_get_instance_proc_addr == NULL ||
        linker->callout_count > APEX_ANDROID_LINKER_MAX_CALLOUTS ||
        runner->callout_count > APEX_GUEST_CPU_MAX_CALLOUTS)
        return APEX_ANDROID_VULKAN_ERR_ARGUMENT;

    memset(bridge, 0, sizeof(*bridge));
    bridge->runner = runner;
    bridge->linker = linker;
    bridge->host_get_instance_proc_addr = host_get_instance_proc_addr;
    bridge->instance = VK_NULL_HANDLE;
    bridge->guest_instance_handle = 0u;
    bridge->next_guest_handle = UINT64_C(0x0000A00000001000);
    bridge->guest_address_base = guest_address_base;

    {
        ApexAndroidVulkanStatus status = register_bridge_callouts(bridge);
        if (status != APEX_ANDROID_VULKAN_OK) {
            memset(bridge, 0, sizeof(*bridge));
            return status;
        }
    }
    bridge->initialized = 1u;
    return APEX_ANDROID_VULKAN_OK;
}

static PFN_vkVoidFunction resolve_host_function(
    ApexAndroidVulkanBridge *bridge, VkInstance instance,
    const char *name) {
    if (bridge == NULL || bridge->host_get_instance_proc_addr == NULL)
        return NULL;
    return bridge->host_get_instance_proc_addr(instance, name);
}

static ApexGuestCpuCalloutAction callout_get_instance_proc_addr(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    char name[APEX_ANDROID_VULKAN_MAX_NAME];
    uint64_t guest_address = 0u;
    VkInstance instance = (VkInstance)(uintptr_t)state->x[0];
    if (!read_guest_string(space, state->x[1], name, sizeof(name), 0))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    guest_address = apex_android_vulkan_bridge_get_proc_address(bridge, name);
    (void)instance;
    state->x[0] = guest_address;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_enumerate_instance_version(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    uint32_t version = VK_API_VERSION_1_0;
    VkResult result = VK_SUCCESS;
    PFN_vkEnumerateInstanceVersion function =
        (PFN_vkEnumerateInstanceVersion)resolve_host_function(
            bridge, VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
    if (state->x[0] == 0u) return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (function != NULL) result = function(&version);
    if (!write_guest_bytes(space, state->x[0], &version, sizeof(version)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_enumerate_instance_extensions(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    char layer_name[APEX_ANDROID_VULKAN_MAX_NAME];
    const char *layer = NULL;
    uint32_t guest_count, host_count, requested, written;
    VkExtensionProperties properties[APEX_ANDROID_VULKAN_MAX_NAME_LIST];
    VkResult result;
    PFN_vkEnumerateInstanceExtensionProperties function =
        (PFN_vkEnumerateInstanceExtensionProperties)resolve_host_function(
            bridge, VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");

    if (state->x[1] == 0u || function == NULL ||
        !read_guest_bytes(space, state->x[1], &guest_count,
                          sizeof(guest_count)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (state->x[0] != 0u) {
        if (!read_guest_string(space, state->x[0], layer_name,
                               sizeof(layer_name), 0))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        layer = layer_name;
    }
    if (state->x[2] == 0u) {
        host_count = 0u;
        result = function(layer, &host_count, NULL);
        if (!write_guest_bytes(space, state->x[1], &host_count,
                               sizeof(host_count)))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        state->x[0] = (uint64_t)(int64_t)result;
        return APEX_GUEST_CPU_CALLOUT_RETURN;
    }

    requested = guest_count;
    if (requested > APEX_ANDROID_VULKAN_MAX_NAME_LIST)
        requested = APEX_ANDROID_VULKAN_MAX_NAME_LIST;
    host_count = requested;
    memset(properties, 0, sizeof(properties));
    result = function(layer, &host_count, properties);
    written = host_count;
    if (written > requested) written = requested;
    if (written != 0u &&
        !write_guest_bytes(space, state->x[2], properties,
                           (size_t)written * sizeof(properties[0])))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (!write_guest_bytes(space, state->x[1], &written, sizeof(written)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_create_instance(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    VkInstanceCreateInfo guest_info;
    VkInstanceCreateInfo host_info;
    VkApplicationInfo guest_app;
    VkApplicationInfo host_app;
    char layer_storage[APEX_ANDROID_VULKAN_MAX_NAME_LIST]
                      [APEX_ANDROID_VULKAN_MAX_NAME];
    char extension_storage[APEX_ANDROID_VULKAN_MAX_NAME_LIST]
                          [APEX_ANDROID_VULKAN_MAX_NAME];
    const char *layers[APEX_ANDROID_VULKAN_MAX_NAME_LIST] = {0};
    const char *extensions[APEX_ANDROID_VULKAN_MAX_NAME_LIST] = {0};
    VkInstance instance = VK_NULL_HANDLE;
    VkResult result;
    PFN_vkCreateInstance function;

    if (state->x[0] == 0u || state->x[1] != 0u || state->x[2] == 0u ||
        !read_guest_bytes(space, state->x[0], &guest_info,
                          sizeof(guest_info)) ||
        guest_info.sType != VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO ||
        guest_info.pNext != NULL || guest_info.pApplicationInfo == NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;

    if (!read_guest_bytes(space,
            (uint64_t)(uintptr_t)guest_info.pApplicationInfo,
            &guest_app, sizeof(guest_app)) ||
        guest_app.sType != VK_STRUCTURE_TYPE_APPLICATION_INFO ||
        guest_app.pNext != NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;

    if (!read_guest_name_array(space,
            (uint64_t)(uintptr_t)guest_info.ppEnabledLayerNames,
            guest_info.enabledLayerCount, layer_storage, layers) ||
        !read_guest_name_array(space,
            (uint64_t)(uintptr_t)guest_info.ppEnabledExtensionNames,
            guest_info.enabledExtensionCount, extension_storage, extensions))
        return APEX_GUEST_CPU_CALLOUT_ERROR;

    {
        char application_name[APEX_ANDROID_VULKAN_MAX_NAME];
        char engine_name[APEX_ANDROID_VULKAN_MAX_NAME];
        if (!read_guest_string(space,
                (uint64_t)(uintptr_t)guest_app.pApplicationName,
                application_name, sizeof(application_name), 1) ||
            !read_guest_string(space,
                (uint64_t)(uintptr_t)guest_app.pEngineName,
                engine_name, sizeof(engine_name), 1))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        host_app = guest_app;
        host_app.pNext = NULL;
        host_app.pApplicationName =
            guest_app.pApplicationName != NULL ? application_name : NULL;
        host_app.pEngineName =
            guest_app.pEngineName != NULL ? engine_name : NULL;
        host_info = guest_info;
        host_info.pNext = NULL;
        host_info.pApplicationInfo = &host_app;
        host_info.ppEnabledLayerNames =
            guest_info.enabledLayerCount != 0u ? layers : NULL;
        host_info.ppEnabledExtensionNames =
            guest_info.enabledExtensionCount != 0u ? extensions : NULL;
    }

    function = (PFN_vkCreateInstance)resolve_host_function(
        bridge, VK_NULL_HANDLE, "vkCreateInstance");
    if (function == NULL) {
        result = VK_ERROR_INCOMPATIBLE_DRIVER;
    } else {
        result = function(&host_info, NULL, &instance);
    }
    if (result == VK_SUCCESS) {
        uint64_t guest_instance = 0u;
        if (!find_or_add_guest_handle(
                bridge, APEX_ANDROID_VULKAN_HANDLE_INSTANCE,
                (uint64_t)(uintptr_t)instance, 0u, &guest_instance)) {
            PFN_vkDestroyInstance destroy_function =
                (PFN_vkDestroyInstance)resolve_host_function(
                    bridge, instance, "vkDestroyInstance");
            if (destroy_function != NULL) destroy_function(instance, NULL);
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        }
        if (!write_guest_bytes(space, state->x[2], &guest_instance,
                               sizeof(guest_instance))) {
            PFN_vkDestroyInstance destroy_function =
                (PFN_vkDestroyInstance)resolve_host_function(
                    bridge, instance, "vkDestroyInstance");
            if (destroy_function != NULL) destroy_function(instance, NULL);
            remove_guest_handle(
                bridge, APEX_ANDROID_VULKAN_HANDLE_INSTANCE, guest_instance);
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        }
        bridge->instance = instance;
        bridge->guest_instance_handle = guest_instance;
    } else {
        uint64_t null_handle = 0u;
        if (!write_guest_bytes(space, state->x[2], &null_handle,
                               sizeof(null_handle)))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_instance(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state) {
    uint64_t host_value = 0u;
    uint64_t guest_instance = state->x[0];
    VkInstance instance;
    PFN_vkDestroyInstance function;
    if (guest_instance == 0u || state->x[1] != 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_INSTANCE,
                               guest_instance, &host_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    instance = (VkInstance)(uintptr_t)host_value;
    function = (PFN_vkDestroyInstance)resolve_host_function(
        bridge, instance, "vkDestroyInstance");
    if (function == NULL) return APEX_GUEST_CPU_CALLOUT_ERROR;
    function(instance, NULL);
    remove_owned_guest_handles(
        bridge, APEX_ANDROID_VULKAN_HANDLE_PHYSICAL_DEVICE, guest_instance);
    remove_guest_handle(
        bridge, APEX_ANDROID_VULKAN_HANDLE_INSTANCE, guest_instance);
    if (bridge->instance == instance) {
        bridge->instance = VK_NULL_HANDLE;
        bridge->guest_instance_handle = 0u;
    }
    state->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}


static ApexGuestCpuCalloutAction callout_enumerate_physical_devices(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    uint32_t guest_count, requested, host_count, written, i;
    uint64_t host_instance_value = 0u;
    VkPhysicalDevice devices[APEX_ANDROID_VULKAN_MAX_NAME_LIST];
    uint64_t guest_devices[APEX_ANDROID_VULKAN_MAX_NAME_LIST];
    VkInstance host_instance;
    VkResult result;
    PFN_vkEnumeratePhysicalDevices function;
    if (!host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_INSTANCE,
            state->x[0], &host_instance_value) || state->x[1] == 0u ||
        !read_guest_bytes(space, state->x[1], &guest_count, sizeof(guest_count)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    host_instance = (VkInstance)(uintptr_t)host_instance_value;
    function = (PFN_vkEnumeratePhysicalDevices)resolve_host_function(
        bridge, host_instance, "vkEnumeratePhysicalDevices");
    if (function == NULL) return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (state->x[2] == 0u) {
        host_count = 0u;
        result = function(host_instance, &host_count, NULL);
        if (!write_guest_bytes(space, state->x[1], &host_count, sizeof(host_count)))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        state->x[0] = (uint64_t)(int64_t)result;
        return APEX_GUEST_CPU_CALLOUT_RETURN;
    }
    requested = guest_count > APEX_ANDROID_VULKAN_MAX_NAME_LIST ?
        APEX_ANDROID_VULKAN_MAX_NAME_LIST : guest_count;
    host_count = requested;
    memset(devices, 0, sizeof(devices));
    memset(guest_devices, 0, sizeof(guest_devices));
    result = function(host_instance, &host_count, devices);
    written = host_count > requested ? requested : host_count;
    for (i = 0u; i < written; ++i) {
        if (!find_or_add_guest_handle(
                bridge, APEX_ANDROID_VULKAN_HANDLE_PHYSICAL_DEVICE,
                (uint64_t)(uintptr_t)devices[i], state->x[0],
                &guest_devices[i]))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if ((written != 0u && !write_guest_bytes(space, state->x[2], guest_devices,
            (size_t)written * sizeof(guest_devices[0]))) ||
        !write_guest_bytes(space, state->x[1], &written, sizeof(written)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_get_physical_device_properties(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space, int features) {
    uint64_t physical_value = 0u;
    VkPhysicalDevice physical;
    if (!host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_PHYSICAL_DEVICE,
                               state->x[0], &physical_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    physical = (VkPhysicalDevice)(uintptr_t)physical_value;
    if (features) {
        VkPhysicalDeviceFeatures output;
        PFN_vkGetPhysicalDeviceFeatures function =
            (PFN_vkGetPhysicalDeviceFeatures)resolve_host_function(
                bridge, bridge->instance, "vkGetPhysicalDeviceFeatures");
        if (function == NULL || state->x[1] == 0u)
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        memset(&output, 0, sizeof(output));
        function(physical, &output);
        return write_guest_bytes(space, state->x[1], &output, sizeof(output)) ?
            APEX_GUEST_CPU_CALLOUT_RETURN : APEX_GUEST_CPU_CALLOUT_ERROR;
    } else {
        VkPhysicalDeviceProperties output;
        PFN_vkGetPhysicalDeviceProperties function =
            (PFN_vkGetPhysicalDeviceProperties)resolve_host_function(
                bridge, bridge->instance, "vkGetPhysicalDeviceProperties");
        if (function == NULL || state->x[1] == 0u)
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        memset(&output, 0, sizeof(output));
        function(physical, &output);
        return write_guest_bytes(space, state->x[1], &output, sizeof(output)) ?
            APEX_GUEST_CPU_CALLOUT_RETURN : APEX_GUEST_CPU_CALLOUT_ERROR;
    }
}

static ApexGuestCpuCalloutAction callout_get_queue_family_properties(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    uint32_t guest_count, requested, host_count, written;
    VkQueueFamilyProperties properties[APEX_ANDROID_VULKAN_MAX_NAME_LIST];
    PFN_vkGetPhysicalDeviceQueueFamilyProperties function =
        (PFN_vkGetPhysicalDeviceQueueFamilyProperties)resolve_host_function(
            bridge, bridge->instance, "vkGetPhysicalDeviceQueueFamilyProperties");
    uint64_t physical_value = 0u;
    if (function == NULL || state->x[1] == 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_PHYSICAL_DEVICE,
                               state->x[0], &physical_value) ||
        !read_guest_bytes(space, state->x[1], &guest_count, sizeof(guest_count)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (state->x[2] == 0u) {
        host_count = 0u;
        function((VkPhysicalDevice)(uintptr_t)physical_value, &host_count, NULL);
        return write_guest_bytes(space, state->x[1], &host_count, sizeof(host_count)) ?
            APEX_GUEST_CPU_CALLOUT_RETURN : APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    requested = guest_count > APEX_ANDROID_VULKAN_MAX_NAME_LIST ?
        APEX_ANDROID_VULKAN_MAX_NAME_LIST : guest_count;
    host_count = requested;
    memset(properties, 0, sizeof(properties));
    function((VkPhysicalDevice)(uintptr_t)physical_value, &host_count, properties);
    written = host_count > requested ? requested : host_count;
    if ((written != 0u && !write_guest_bytes(space, state->x[2], properties,
            (size_t)written * sizeof(properties[0]))) ||
        !write_guest_bytes(space, state->x[1], &written, sizeof(written)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_get_physical_device_memory_properties(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    VkPhysicalDeviceMemoryProperties output;
    uint64_t physical_value = 0u;
    PFN_vkGetPhysicalDeviceMemoryProperties function =
        (PFN_vkGetPhysicalDeviceMemoryProperties)resolve_host_function(
            bridge, bridge->instance, "vkGetPhysicalDeviceMemoryProperties");
    if (function == NULL || state->x[1] == 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_PHYSICAL_DEVICE,
                               state->x[0], &physical_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    memset(&output, 0, sizeof(output));
    function((VkPhysicalDevice)(uintptr_t)physical_value, &output);
    return write_guest_bytes(space, state->x[1], &output, sizeof(output)) ?
        APEX_GUEST_CPU_CALLOUT_RETURN : APEX_GUEST_CPU_CALLOUT_ERROR;
}

static ApexGuestCpuCalloutAction callout_enumerate_device_extensions(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    char layer_name[APEX_ANDROID_VULKAN_MAX_NAME];
    const char *layer = NULL;
    uint32_t guest_count, requested, host_count, written;
    VkExtensionProperties properties[APEX_ANDROID_VULKAN_MAX_NAME_LIST];
    VkResult result;
    uint64_t physical_value = 0u;
    PFN_vkEnumerateDeviceExtensionProperties function =
        (PFN_vkEnumerateDeviceExtensionProperties)resolve_host_function(
            bridge, bridge->instance, "vkEnumerateDeviceExtensionProperties");
    if (function == NULL || state->x[2] == 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_PHYSICAL_DEVICE,
                               state->x[0], &physical_value) ||
        !read_guest_bytes(space, state->x[2], &guest_count, sizeof(guest_count)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (state->x[1] != 0u) {
        if (!read_guest_string(space, state->x[1], layer_name,
                               sizeof(layer_name), 0))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        layer = layer_name;
    }
    if (state->x[3] == 0u) {
        host_count = 0u;
        result = function((VkPhysicalDevice)(uintptr_t)physical_value,
                          layer, &host_count, NULL);
        if (!write_guest_bytes(space, state->x[2], &host_count, sizeof(host_count)))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        state->x[0] = (uint64_t)(int64_t)result;
        return APEX_GUEST_CPU_CALLOUT_RETURN;
    }
    requested = guest_count > APEX_ANDROID_VULKAN_MAX_NAME_LIST ?
        APEX_ANDROID_VULKAN_MAX_NAME_LIST : guest_count;
    host_count = requested;
    memset(properties, 0, sizeof(properties));
    result = function((VkPhysicalDevice)(uintptr_t)physical_value,
                      layer, &host_count, properties);
    written = host_count > requested ? requested : host_count;
    if ((written != 0u && !write_guest_bytes(space, state->x[3], properties,
            (size_t)written * sizeof(properties[0]))) ||
        !write_guest_bytes(space, state->x[2], &written, sizeof(written)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_create_device(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    enum { MAX_QUEUE_INFOS = 16u, MAX_QUEUES_PER_FAMILY = 64u };
    VkDeviceCreateInfo guest_info, host_info;
    VkDeviceQueueCreateInfo guest_queues[MAX_QUEUE_INFOS];
    VkDeviceQueueCreateInfo host_queues[MAX_QUEUE_INFOS];
    float priorities[MAX_QUEUE_INFOS][MAX_QUEUES_PER_FAMILY];
    VkPhysicalDeviceFeatures guest_features, host_features;
    char layer_storage[APEX_ANDROID_VULKAN_MAX_NAME_LIST][APEX_ANDROID_VULKAN_MAX_NAME];
    char extension_storage[APEX_ANDROID_VULKAN_MAX_NAME_LIST][APEX_ANDROID_VULKAN_MAX_NAME];
    const char *layers[APEX_ANDROID_VULKAN_MAX_NAME_LIST] = {0};
    const char *extensions[APEX_ANDROID_VULKAN_MAX_NAME_LIST] = {0};
    VkDevice device = VK_NULL_HANDLE;
    VkResult result;
    uint64_t physical_value = 0u;
    uint64_t guest_device = 0u;
    uint32_t i;
    PFN_vkCreateDevice function =
        (PFN_vkCreateDevice)resolve_host_function(
            bridge, bridge->instance, "vkCreateDevice");

    if (function == NULL || state->x[1] == 0u || state->x[2] != 0u ||
        state->x[3] == 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_PHYSICAL_DEVICE,
                               state->x[0], &physical_value) ||
        !read_guest_bytes(space, state->x[1], &guest_info, sizeof(guest_info)) ||
        guest_info.sType != VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO ||
        guest_info.pNext != NULL ||
        guest_info.queueCreateInfoCount > MAX_QUEUE_INFOS ||
        (guest_info.queueCreateInfoCount != 0u && guest_info.pQueueCreateInfos == NULL) ||
        !read_guest_name_array(space,
            (uint64_t)(uintptr_t)guest_info.ppEnabledLayerNames,
            guest_info.enabledLayerCount, layer_storage, layers) ||
        !read_guest_name_array(space,
            (uint64_t)(uintptr_t)guest_info.ppEnabledExtensionNames,
            guest_info.enabledExtensionCount, extension_storage, extensions))
        return APEX_GUEST_CPU_CALLOUT_ERROR;

    memset(guest_queues, 0, sizeof(guest_queues));
    memset(host_queues, 0, sizeof(host_queues));
    memset(priorities, 0, sizeof(priorities));
    for (i = 0u; i < guest_info.queueCreateInfoCount; ++i) {
        uint64_t queue_address =
            (uint64_t)(uintptr_t)guest_info.pQueueCreateInfos;
        uint64_t queue_offset = (uint64_t)i * sizeof(VkDeviceQueueCreateInfo);
        if (queue_address > UINT64_MAX - queue_offset ||
            !read_guest_bytes(space, queue_address + queue_offset,
                &guest_queues[i], sizeof(VkDeviceQueueCreateInfo)) ||
            guest_queues[i].sType != VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO ||
            guest_queues[i].pNext != NULL ||
            guest_queues[i].queueCount == 0u ||
            guest_queues[i].queueCount > MAX_QUEUES_PER_FAMILY ||
            guest_queues[i].pQueuePriorities == NULL ||
            !read_guest_bytes(space,
                (uint64_t)(uintptr_t)guest_queues[i].pQueuePriorities,
                priorities[i],
                (size_t)guest_queues[i].queueCount * sizeof(float)))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        host_queues[i] = guest_queues[i];
        host_queues[i].pNext = NULL;
        host_queues[i].pQueuePriorities = priorities[i];
    }

    host_info = guest_info;
    host_info.pNext = NULL;
    host_info.pQueueCreateInfos =
        guest_info.queueCreateInfoCount != 0u ? host_queues : NULL;
    host_info.ppEnabledLayerNames =
        guest_info.enabledLayerCount != 0u ? layers : NULL;
    host_info.ppEnabledExtensionNames =
        guest_info.enabledExtensionCount != 0u ? extensions : NULL;
    if (guest_info.pEnabledFeatures != NULL) {
        if (!read_guest_bytes(space,
                (uint64_t)(uintptr_t)guest_info.pEnabledFeatures,
                &guest_features, sizeof(guest_features)))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        host_features = guest_features;
        host_info.pEnabledFeatures = &host_features;
    }
    result = function((VkPhysicalDevice)(uintptr_t)physical_value,
                      &host_info, NULL, &device);
    if (result == VK_SUCCESS) {
        if (!find_or_add_guest_handle(
                bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                (uint64_t)(uintptr_t)device, state->x[0], &guest_device)) {
            PFN_vkDestroyDevice destroy_function =
                (PFN_vkDestroyDevice)resolve_host_function(
                    bridge, bridge->instance, "vkDestroyDevice");
            if (destroy_function != NULL) destroy_function(device, NULL);
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        }
    }
    if (!write_guest_bytes(space, state->x[3], &guest_device, sizeof(guest_device))) {
        if (result == VK_SUCCESS) {
            PFN_vkDestroyDevice destroy_function =
                (PFN_vkDestroyDevice)resolve_host_function(
                    bridge, bridge->instance, "vkDestroyDevice");
            if (destroy_function != NULL) destroy_function(device, NULL);
            remove_guest_handle(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE, guest_device);
        }
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_device(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state) {
    PFN_vkDestroyDevice function =
        (PFN_vkDestroyDevice)resolve_host_function(
            bridge, bridge->instance, "vkDestroyDevice");
    uint64_t device_value = 0u;
    uint64_t guest_device = state->x[0];
    VkDevice device;
    if (function == NULL || guest_device == 0u || state->x[1] != 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                               guest_device, &device_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    device = (VkDevice)(uintptr_t)device_value;
    function(device, NULL);
    remove_owned_guest_handles(
        bridge, APEX_ANDROID_VULKAN_HANDLE_QUEUE, guest_device);
    remove_guest_handle(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE, guest_device);
    state->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_get_device_queue(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    VkQueue queue = VK_NULL_HANDLE;
    uint64_t device_value = 0u;
    uint64_t guest_queue = 0u;
    PFN_vkGetDeviceQueue function =
        (PFN_vkGetDeviceQueue)resolve_host_function(
            bridge, bridge->instance, "vkGetDeviceQueue");
    if (function == NULL || state->x[3] == 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                               state->x[0], &device_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    function((VkDevice)(uintptr_t)device_value, (uint32_t)state->x[1],
             (uint32_t)state->x[2], &queue);
    if (queue != VK_NULL_HANDLE &&
        !find_or_add_guest_handle(
            bridge, APEX_ANDROID_VULKAN_HANDLE_QUEUE,
            (uint64_t)(uintptr_t)queue, state->x[0], &guest_queue))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    return write_guest_bytes(space, state->x[3], &guest_queue,
                             sizeof(guest_queue)) ?
        APEX_GUEST_CPU_CALLOUT_RETURN : APEX_GUEST_CPU_CALLOUT_ERROR;
}

static ApexGuestCpuCalloutAction callout_wait_idle(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state, int queue) {
    VkResult result;
    uint64_t host_value = 0u;
    if (queue) {
        PFN_vkQueueWaitIdle function =
            (PFN_vkQueueWaitIdle)resolve_host_function(
                bridge, bridge->instance, "vkQueueWaitIdle");
        if (function == NULL ||
            !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_QUEUE,
                                   state->x[0], &host_value))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        result = function((VkQueue)(uintptr_t)host_value);
    } else {
        PFN_vkDeviceWaitIdle function =
            (PFN_vkDeviceWaitIdle)resolve_host_function(
                bridge, bridge->instance, "vkDeviceWaitIdle");
        if (function == NULL ||
            !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                                   state->x[0], &host_value))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        result = function((VkDevice)(uintptr_t)host_value);
    }
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction vulkan_guest_callout(
    A64CpuState *state, ApexGuestAddressSpace *space, void *context) {
    ApexAndroidVulkanCalloutContext *callout =
        (ApexAndroidVulkanCalloutContext *)context;
    ApexAndroidVulkanBridge *bridge;
    if (state == NULL || space == NULL || callout == NULL ||
        callout->bridge == NULL || !callout->bridge->initialized)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    bridge = callout->bridge;
    switch (callout->callout_id) {
        case APEX_VK_CALLOUT_GET_INSTANCE_PROC_ADDR:
            return callout_get_instance_proc_addr(bridge, state, space);
        case APEX_VK_CALLOUT_ENUMERATE_INSTANCE_VERSION:
            return callout_enumerate_instance_version(bridge, state, space);
        case APEX_VK_CALLOUT_ENUMERATE_INSTANCE_EXTENSIONS:
            return callout_enumerate_instance_extensions(bridge, state, space);
        case APEX_VK_CALLOUT_CREATE_INSTANCE:
            return callout_create_instance(bridge, state, space);
        case APEX_VK_CALLOUT_DESTROY_INSTANCE:
            return callout_destroy_instance(bridge, state);
        case APEX_VK_CALLOUT_ENUMERATE_PHYSICAL_DEVICES:
            return callout_enumerate_physical_devices(bridge, state, space);
        case APEX_VK_CALLOUT_GET_PHYSICAL_DEVICE_PROPERTIES:
            return callout_get_physical_device_properties(bridge, state, space, 0);
        case APEX_VK_CALLOUT_GET_PHYSICAL_DEVICE_FEATURES:
            return callout_get_physical_device_properties(bridge, state, space, 1);
        case APEX_VK_CALLOUT_GET_QUEUE_FAMILY_PROPERTIES:
            return callout_get_queue_family_properties(bridge, state, space);
        case APEX_VK_CALLOUT_GET_PHYSICAL_DEVICE_MEMORY_PROPERTIES:
            return callout_get_physical_device_memory_properties(bridge, state, space);
        case APEX_VK_CALLOUT_ENUMERATE_DEVICE_EXTENSIONS:
            return callout_enumerate_device_extensions(bridge, state, space);
        case APEX_VK_CALLOUT_CREATE_DEVICE:
            return callout_create_device(bridge, state, space);
        case APEX_VK_CALLOUT_DESTROY_DEVICE:
            return callout_destroy_device(bridge, state);
        case APEX_VK_CALLOUT_GET_DEVICE_QUEUE:
            return callout_get_device_queue(bridge, state, space);
        case APEX_VK_CALLOUT_DEVICE_WAIT_IDLE:
            return callout_wait_idle(bridge, state, 0);
        case APEX_VK_CALLOUT_QUEUE_WAIT_IDLE:
            return callout_wait_idle(bridge, state, 1);
        case APEX_VK_CALLOUT_GET_DEVICE_PROC_ADDR:
            return callout_get_instance_proc_addr(bridge, state, space);
        default:
            return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
}

const char *apex_android_vulkan_status_string(ApexAndroidVulkanStatus status) {
    switch (status) {
        case APEX_ANDROID_VULKAN_OK: return "Vulkan guest bootstrap callouts registered";
        case APEX_ANDROID_VULKAN_ERR_ARGUMENT: return "invalid Vulkan bridge argument";
        case APEX_ANDROID_VULKAN_ERR_LIMIT: return "Vulkan bridge callout capacity exceeded";
        case APEX_ANDROID_VULKAN_ERR_ADDRESS: return "Vulkan synthetic guest callout address is unavailable";
        case APEX_ANDROID_VULKAN_ERR_LINKER: return "Vulkan linker callout registration failed";
        case APEX_ANDROID_VULKAN_ERR_GUEST_MEMORY: return "Vulkan guest memory access failed";
        case APEX_ANDROID_VULKAN_ERR_UNSUPPORTED: return "Vulkan function is not supported by this bridge";
        default: return "unknown Vulkan bridge status";
    }
}
