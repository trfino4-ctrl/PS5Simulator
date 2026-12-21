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
    if (guest_address == 0u &&
        resolve_host_function(bridge, instance, name) != NULL) {
        int id = callout_id_for_name(name);
        if (id >= 0) guest_address = bridge->guest_addresses[(uint32_t)id];
    }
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
    if (!write_guest_bytes(space, state->x[2], &instance, sizeof(instance)))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (result == VK_SUCCESS) bridge->instance = instance;
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_instance(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state) {
    VkInstance instance = (VkInstance)(uintptr_t)state->x[0];
    PFN_vkDestroyInstance function;
    if (instance == VK_NULL_HANDLE || state->x[1] != 0u)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    function = (PFN_vkDestroyInstance)resolve_host_function(
        bridge, instance, "vkDestroyInstance");
    if (function == NULL) return APEX_GUEST_CPU_CALLOUT_ERROR;
    function(instance, NULL);
    if (bridge->instance == instance) bridge->instance = VK_NULL_HANDLE;
    state->x[0] = 0u;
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
