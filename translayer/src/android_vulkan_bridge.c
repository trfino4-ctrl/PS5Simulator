#include "android_vulkan_bridge.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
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
    APEX_VK_CALLOUT_GET_DEVICE_PROC_ADDR = 16,
    APEX_VK_CALLOUT_ALLOCATE_MEMORY = 17,
    APEX_VK_CALLOUT_FREE_MEMORY = 18,
    APEX_VK_CALLOUT_MAP_MEMORY = 19,
    APEX_VK_CALLOUT_UNMAP_MEMORY = 20,
    APEX_VK_CALLOUT_FLUSH_MAPPED_MEMORY_RANGES = 21,
    APEX_VK_CALLOUT_INVALIDATE_MAPPED_MEMORY_RANGES = 22,
    APEX_VK_CALLOUT_CREATE_BUFFER = 23,
    APEX_VK_CALLOUT_DESTROY_BUFFER = 24,
    APEX_VK_CALLOUT_GET_BUFFER_MEMORY_REQUIREMENTS = 25,
    APEX_VK_CALLOUT_BIND_BUFFER_MEMORY = 26,
    APEX_VK_CALLOUT_CREATE_IMAGE = 27,
    APEX_VK_CALLOUT_DESTROY_IMAGE = 28,
    APEX_VK_CALLOUT_GET_IMAGE_MEMORY_REQUIREMENTS = 29,
    APEX_VK_CALLOUT_BIND_IMAGE_MEMORY = 30,
    APEX_VK_CALLOUT_CREATE_COMMAND_POOL = 31,
    APEX_VK_CALLOUT_DESTROY_COMMAND_POOL = 32,
    APEX_VK_CALLOUT_ALLOCATE_COMMAND_BUFFERS = 33,
    APEX_VK_CALLOUT_FREE_COMMAND_BUFFERS = 34,
    APEX_VK_CALLOUT_BEGIN_COMMAND_BUFFER = 35,
    APEX_VK_CALLOUT_END_COMMAND_BUFFER = 36,
    APEX_VK_CALLOUT_RESET_COMMAND_BUFFER = 37,
    APEX_VK_CALLOUT_CMD_DRAW = 38,
    APEX_VK_CALLOUT_CMD_DRAW_INDEXED = 39,
    APEX_VK_CALLOUT_CMD_SET_VIEWPORT = 40,
    APEX_VK_CALLOUT_CMD_SET_SCISSOR = 41,
    APEX_VK_CALLOUT_QUEUE_SUBMIT = 42,
    APEX_VK_CALLOUT_CREATE_SHADER_MODULE = 43,
    APEX_VK_CALLOUT_DESTROY_SHADER_MODULE = 44,
    APEX_VK_CALLOUT_CREATE_DESCRIPTOR_SET_LAYOUT = 45,
    APEX_VK_CALLOUT_DESTROY_DESCRIPTOR_SET_LAYOUT = 46,
    APEX_VK_CALLOUT_CREATE_PIPELINE_LAYOUT = 47,
    APEX_VK_CALLOUT_DESTROY_PIPELINE_LAYOUT = 48,
    APEX_VK_CALLOUT_CMD_BIND_PIPELINE = 49,
    APEX_VK_CALLOUT_CREATE_GRAPHICS_PIPELINES = 50,
    APEX_VK_CALLOUT_DESTROY_PIPELINE = 51,
    APEX_VK_CALLOUT_CREATE_RENDER_PASS = 52,
    APEX_VK_CALLOUT_DESTROY_RENDER_PASS = 53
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
    "vkGetDeviceProcAddr",
    "vkAllocateMemory",
    "vkFreeMemory",
    "vkMapMemory",
    "vkUnmapMemory",
    "vkFlushMappedMemoryRanges",
    "vkInvalidateMappedMemoryRanges",
    "vkCreateBuffer", "vkDestroyBuffer", "vkGetBufferMemoryRequirements", "vkBindBufferMemory",
    "vkCreateImage", "vkDestroyImage", "vkGetImageMemoryRequirements", "vkBindImageMemory",
    "vkCreateCommandPool", "vkDestroyCommandPool",
    "vkAllocateCommandBuffers", "vkFreeCommandBuffers",
    "vkBeginCommandBuffer", "vkEndCommandBuffer", "vkResetCommandBuffer",
    "vkCmdDraw", "vkCmdDrawIndexed", "vkCmdSetViewport",
    "vkCmdSetScissor", "vkQueueSubmit",
    "vkCreateShaderModule", "vkDestroyShaderModule",
    "vkCreateDescriptorSetLayout", "vkDestroyDescriptorSetLayout",
    "vkCreatePipelineLayout", "vkDestroyPipelineLayout",
    "vkCmdBindPipeline", "vkCreateGraphicsPipelines", "vkDestroyPipeline",
    "vkCreateRenderPass", "vkDestroyRenderPass"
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
    bridge->next_guest_memory_address = UINT64_C(0x0000600000000000);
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
    {
        uint32_t i;
        PFN_vkUnmapMemory unmap_function =
            (PFN_vkUnmapMemory)resolve_host_function(
                bridge, bridge->instance, "vkUnmapMemory");
        for (i = 0u; i < APEX_ANDROID_VULKAN_MAX_HANDLES; ++i) {
            ApexAndroidVulkanHandle *memory_entry = &bridge->handles[i];
            if (memory_entry->active &&
                memory_entry->kind == APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY &&
                memory_entry->owner_guest_handle == guest_device &&
                memory_entry->mapped_guest_base != 0u) {
                if (unmap_function == NULL) return APEX_GUEST_CPU_CALLOUT_ERROR;
                unmap_function(device,
                    (VkDeviceMemory)(uintptr_t)memory_entry->host_handle);
                if (apex_guest_address_space_unmap(
                        bridge->runner->space,
                        memory_entry->mapped_guest_base,
                        (size_t)memory_entry->mapped_size) !=
                    APEX_GUEST_MEMORY_OK)
                    return APEX_GUEST_CPU_CALLOUT_ERROR;
                memory_entry->mapped_guest_base = 0u;
                memory_entry->mapped_size = 0u;
            }
        }
    }
    function(device, NULL);
    remove_owned_guest_handles(
        bridge, APEX_ANDROID_VULKAN_HANDLE_QUEUE, guest_device);
    remove_owned_guest_handles(
        bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY, guest_device);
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


static int align_up_guest_address(
    uint64_t value, uint64_t alignment, uint64_t *out_value) {
    uint64_t mask;
    if (out_value == NULL || alignment == 0u ||
        (alignment & (alignment - 1u)) != 0u)
        return 0;
    mask = alignment - 1u;
    if (value > UINT64_MAX - mask) return 0;
    *out_value = (value + mask) & ~mask;
    return 1;
}

static int map_host_memory_into_guest(
    ApexAndroidVulkanBridge *bridge, uint8_t *host_bytes, size_t size,
    uint64_t *out_guest_base) {
    ApexGuestAddressSpace *space;
    uint64_t candidate, end, next, aligned_size;
    uint32_t attempt, i;
    if (out_guest_base != NULL) *out_guest_base = 0u;
    if (bridge == NULL || bridge->runner == NULL ||
        bridge->runner->space == NULL || host_bytes == NULL ||
        size == 0u || out_guest_base == NULL)
        return 0;
    space = bridge->runner->space;
    candidate = bridge->next_guest_memory_address;
    if (!align_up_guest_address(candidate, UINT64_C(0x10000), &candidate) ||
        !align_up_guest_address((uint64_t)size, UINT64_C(0x10000),
                                &aligned_size))
        return 0;

    for (attempt = 0u; attempt <= APEX_GUEST_MEMORY_MAX_REGIONS; ++attempt) {
        int overlap = 0;
        if ((uint64_t)size > UINT64_MAX - candidate) return 0;
        end = candidate + (uint64_t)size;
        for (i = 0u; i < space->region_count &&
             i < APEX_GUEST_MEMORY_MAX_REGIONS; ++i) {
            const ApexGuestMemoryRegion *region = &space->regions[i];
            if (candidate < region->guest_end && region->guest_base < end) {
                uint64_t after_region;
                if (region->guest_end > UINT64_MAX - UINT64_C(0x10000) ||
                    !align_up_guest_address(
                        region->guest_end + UINT64_C(0x10000),
                        UINT64_C(0x10000), &after_region))
                    return 0;
                candidate = after_region;
                overlap = 1;
                break;
            }
        }
        if (overlap) continue;
        if (apex_guest_address_space_map(
                space, candidate, size, host_bytes,
                APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE) !=
            APEX_GUEST_MEMORY_OK)
            return 0;
        if (aligned_size > UINT64_MAX - UINT64_C(0x10000) ||
            candidate > UINT64_MAX - aligned_size - UINT64_C(0x10000))
            next = UINT64_MAX;
        else
            next = candidate + aligned_size + UINT64_C(0x10000);
        bridge->next_guest_memory_address = next;
        *out_guest_base = candidate;
        return 1;
    }
    return 0;
}

static ApexGuestCpuCalloutAction callout_allocate_memory(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    VkMemoryAllocateInfo info;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkResult result;
    uint64_t device_value = 0u, guest_memory = 0u;
    PFN_vkAllocateMemory function =
        (PFN_vkAllocateMemory)resolve_host_function(
            bridge, bridge->instance, "vkAllocateMemory");
    if (function == NULL || state->x[1] == 0u ||
        state->x[2] != 0u || state->x[3] == 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                               state->x[0], &device_value) ||
        !read_guest_bytes(space, state->x[1], &info, sizeof(info)) ||
        info.sType != VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO ||
        info.pNext != NULL || info.allocationSize == 0u)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    result = function((VkDevice)(uintptr_t)device_value, &info, NULL, &memory);
    if (result == VK_SUCCESS) {
        ApexAndroidVulkanHandle *entry;
        if (!find_or_add_guest_handle(
                bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,
                (uint64_t)(uintptr_t)memory, state->x[0], &guest_memory)) {
            PFN_vkFreeMemory free_function =
                (PFN_vkFreeMemory)resolve_host_function(
                    bridge, bridge->instance, "vkFreeMemory");
            if (free_function != NULL)
                free_function((VkDevice)(uintptr_t)device_value, memory, NULL);
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        }
        entry = find_guest_handle(
            bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY, guest_memory);
        if (entry == NULL) {
            PFN_vkFreeMemory free_function =
                (PFN_vkFreeMemory)resolve_host_function(
                    bridge, bridge->instance, "vkFreeMemory");
            if (free_function != NULL)
                free_function((VkDevice)(uintptr_t)device_value, memory, NULL);
            remove_guest_handle(
                bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY, guest_memory);
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        }
        entry->allocation_size = info.allocationSize;
    }
    if (!write_guest_bytes(space, state->x[3], &guest_memory, sizeof(guest_memory))) {
        if (result == VK_SUCCESS) {
            PFN_vkFreeMemory free_function =
                (PFN_vkFreeMemory)resolve_host_function(
                    bridge, bridge->instance, "vkFreeMemory");
            if (free_function != NULL)
                free_function((VkDevice)(uintptr_t)device_value, memory, NULL);
            remove_guest_handle(
                bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY, guest_memory);
        }
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_free_memory(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state) {
    uint64_t device_value = 0u, memory_value = 0u;
    uint64_t guest_device = state->x[0], guest_memory = state->x[1];
    ApexAndroidVulkanHandle *entry;
    VkDevice device;
    VkDeviceMemory memory;
    PFN_vkFreeMemory free_function =
        (PFN_vkFreeMemory)resolve_host_function(
            bridge, bridge->instance, "vkFreeMemory");
    if (free_function == NULL || state->x[2] != 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                               guest_device, &device_value) ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,
                               guest_memory, &memory_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    entry = find_guest_handle(
        bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY, guest_memory);
    if (entry == NULL || entry->owner_guest_handle != guest_device)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    device = (VkDevice)(uintptr_t)device_value;
    memory = (VkDeviceMemory)(uintptr_t)memory_value;
    if (entry->mapped_guest_base != 0u) {
        PFN_vkUnmapMemory unmap_function =
            (PFN_vkUnmapMemory)resolve_host_function(
                bridge, bridge->instance, "vkUnmapMemory");
        if (unmap_function == NULL) return APEX_GUEST_CPU_CALLOUT_ERROR;
        unmap_function(device, memory);
        if (apex_guest_address_space_unmap(
                bridge->runner->space, entry->mapped_guest_base,
                (size_t)entry->mapped_size) != APEX_GUEST_MEMORY_OK)
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        entry->mapped_guest_base = 0u;
        entry->mapped_size = 0u;
    }
    free_function(device, memory, NULL);
    remove_guest_handle(
        bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY, guest_memory);
    state->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_map_memory(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space) {
    uint64_t device_value = 0u, memory_value = 0u, map_size;
    uint64_t guest_base = 0u, guest_device = state->x[0];
    uint64_t guest_memory = state->x[1];
    VkDevice device;
    VkDeviceMemory memory;
    VkDeviceSize offset = state->x[2], requested_size = state->x[3];
    VkResult result;
    void *host_pointer = NULL;
    ApexAndroidVulkanHandle *entry;
    PFN_vkMapMemory function =
        (PFN_vkMapMemory)resolve_host_function(
            bridge, bridge->instance, "vkMapMemory");
    if (function == NULL || state->x[5] == 0u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                               guest_device, &device_value) ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,
                               guest_memory, &memory_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    entry = find_guest_handle(
        bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY, guest_memory);
    if (entry == NULL || entry->owner_guest_handle != guest_device ||
        entry->mapped_guest_base != 0u || offset > entry->allocation_size)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    map_size = requested_size == VK_WHOLE_SIZE ?
        entry->allocation_size - offset : requested_size;
    if (map_size == 0u || map_size > entry->allocation_size - offset ||
        map_size > (uint64_t)SIZE_MAX)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    device = (VkDevice)(uintptr_t)device_value;
    memory = (VkDeviceMemory)(uintptr_t)memory_value;
    result = function(device, memory, offset, (VkDeviceSize)map_size,
                      (VkMemoryMapFlags)state->x[4], &host_pointer);
    if (result != VK_SUCCESS) {
        state->x[0] = (uint64_t)(int64_t)result;
        return APEX_GUEST_CPU_CALLOUT_RETURN;
    }
    if (host_pointer == NULL ||
        !map_host_memory_into_guest(
            bridge, (uint8_t *)host_pointer, (size_t)map_size, &guest_base)) {
        PFN_vkUnmapMemory unmap_function =
            (PFN_vkUnmapMemory)resolve_host_function(
                bridge, bridge->instance, "vkUnmapMemory");
        if (unmap_function != NULL) unmap_function(device, memory);
        state->x[0] = (uint64_t)(int64_t)VK_ERROR_MEMORY_MAP_FAILED;
        return APEX_GUEST_CPU_CALLOUT_RETURN;
    }
    if (!write_guest_bytes(space, state->x[5], &guest_base, sizeof(guest_base))) {
        PFN_vkUnmapMemory unmap_function =
            (PFN_vkUnmapMemory)resolve_host_function(
                bridge, bridge->instance, "vkUnmapMemory");
        if (unmap_function != NULL) unmap_function(device, memory);
        (void)apex_guest_address_space_unmap(
            bridge->runner->space, guest_base, (size_t)map_size);
        state->x[0] = (uint64_t)(int64_t)VK_ERROR_MEMORY_MAP_FAILED;
        return APEX_GUEST_CPU_CALLOUT_RETURN;
    }
    entry->mapped_guest_base = guest_base;
    entry->mapped_size = map_size;
    state->x[0] = (uint64_t)(int64_t)VK_SUCCESS;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_unmap_memory(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state) {
    uint64_t device_value = 0u, memory_value = 0u;
    uint64_t guest_memory = state->x[1];
    ApexAndroidVulkanHandle *entry;
    PFN_vkUnmapMemory function =
        (PFN_vkUnmapMemory)resolve_host_function(
            bridge, bridge->instance, "vkUnmapMemory");
    if (function == NULL ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                               state->x[0], &device_value) ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,
                               guest_memory, &memory_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    entry = find_guest_handle(
        bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY, guest_memory);
    if (entry == NULL || entry->owner_guest_handle != state->x[0] ||
        entry->mapped_guest_base == 0u)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    function((VkDevice)(uintptr_t)device_value,
             (VkDeviceMemory)(uintptr_t)memory_value);
    if (apex_guest_address_space_unmap(
            bridge->runner->space, entry->mapped_guest_base,
            (size_t)entry->mapped_size) != APEX_GUEST_MEMORY_OK)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    entry->mapped_guest_base = 0u;
    entry->mapped_size = 0u;
    state->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_mapped_memory_ranges(
    ApexAndroidVulkanBridge *bridge, A64CpuState *state,
    ApexGuestAddressSpace *space, int invalidate) {
    VkMappedMemoryRange guest_ranges[64];
    VkMappedMemoryRange host_ranges[64];
    uint64_t device_value = 0u;
    uint64_t guest_count = state->x[1];
    uint32_t i, count;
    VkResult result;
    PFN_vkVoidFunction raw_function;
    if (guest_count > 64u ||
        !host_handle_for_guest(bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE,
                               state->x[0], &device_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    count = (uint32_t)guest_count;
    if (count == 0u) {
        state->x[0] = (uint64_t)(int64_t)VK_SUCCESS;
        return APEX_GUEST_CPU_CALLOUT_RETURN;
    }
    if (state->x[2] == 0u ||
        !read_guest_bytes(space, state->x[2], guest_ranges,
                          (size_t)count * sizeof(guest_ranges[0])))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    for (i = 0u; i < count; ++i) {
        uint64_t memory_value = 0u;
        ApexAndroidVulkanHandle *entry;
        if (guest_ranges[i].sType != VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE ||
            guest_ranges[i].pNext != NULL ||
            !host_handle_for_guest(
                bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,
                (uint64_t)(uintptr_t)guest_ranges[i].memory, &memory_value))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        entry = find_guest_handle(
            bridge, APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,
            (uint64_t)(uintptr_t)guest_ranges[i].memory);
        if (entry == NULL || entry->owner_guest_handle != state->x[0] ||
            entry->mapped_guest_base == 0u)
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        host_ranges[i] = guest_ranges[i];
        host_ranges[i].pNext = NULL;
        host_ranges[i].memory = (VkDeviceMemory)(uintptr_t)memory_value;
    }
    raw_function = resolve_host_function(
        bridge, bridge->instance,
        invalidate ? "vkInvalidateMappedMemoryRanges" :
                     "vkFlushMappedMemoryRanges");
    if (raw_function == NULL) return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (invalidate) {
        PFN_vkInvalidateMappedMemoryRanges function =
            (PFN_vkInvalidateMappedMemoryRanges)raw_function;
        result = function((VkDevice)(uintptr_t)device_value,
                          count, host_ranges);
    } else {
        PFN_vkFlushMappedMemoryRanges function =
            (PFN_vkFlushMappedMemoryRanges)raw_function;
        result = function((VkDevice)(uintptr_t)device_value,
                          count, host_ranges);
    }
    state->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}



static ApexAndroidVulkanHandle *find_owned_handle(
    ApexAndroidVulkanBridge *b, uint8_t kind, uint64_t guest, uint64_t owner) {
    ApexAndroidVulkanHandle *e = find_guest_handle(b, kind, guest);
    return e != NULL && e->owner_guest_handle == owner ? e : NULL;
}

static ApexGuestCpuCalloutAction callout_create_shader_module(
    ApexAndroidVulkanBridge *b, A64CpuState *st, ApexGuestAddressSpace *sp) {
    VkShaderModuleCreateInfo gi, hi;
    VkShaderModule host = VK_NULL_HANDLE;
    uint32_t *code = NULL;
    uint64_t dv = 0u, guest = 0u;
    VkResult r;
    PFN_vkCreateShaderModule fn = (PFN_vkCreateShaderModule)
        resolve_host_function(b, b->instance, "vkCreateShaderModule");
    if (fn == NULL || st->x[1] == 0u || st->x[2] != 0u || st->x[3] == 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !read_guest_bytes(sp, st->x[1], &gi, sizeof(gi)) ||
        gi.sType != VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO ||
        gi.pNext != NULL || gi.codeSize == 0u || (gi.codeSize & 3u) != 0u ||
        gi.codeSize > 16u * 1024u * 1024u || gi.pCode == NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    code = (uint32_t *)malloc((size_t)gi.codeSize);
    if (code == NULL) {
        st->x[0] = (uint64_t)(int64_t)VK_ERROR_OUT_OF_HOST_MEMORY;
        return APEX_GUEST_CPU_CALLOUT_RETURN;
    }
    if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)gi.pCode, code, (size_t)gi.codeSize)) {
        free(code);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    hi = gi; hi.pNext = NULL; hi.pCode = code;
    r = fn((VkDevice)(uintptr_t)dv, &hi, NULL, &host);
    free(code);
    if (r == VK_SUCCESS && !find_or_add_guest_handle(
            b, APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE,
            (uint64_t)(uintptr_t)host, st->x[0], &guest)) {
        PFN_vkDestroyShaderModule destroy_fn = (PFN_vkDestroyShaderModule)
            resolve_host_function(b, b->instance, "vkDestroyShaderModule");
        if (destroy_fn != NULL) destroy_fn((VkDevice)(uintptr_t)dv, host, NULL);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if (!write_guest_bytes(sp, st->x[3], &guest, sizeof(guest))) {
        if (r == VK_SUCCESS) {
            PFN_vkDestroyShaderModule destroy_fn = (PFN_vkDestroyShaderModule)
                resolve_host_function(b, b->instance, "vkDestroyShaderModule");
            if (destroy_fn != NULL) destroy_fn((VkDevice)(uintptr_t)dv, host, NULL);
            remove_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE, guest);
        }
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    st->x[0] = (uint64_t)(int64_t)r;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_shader_module(
    ApexAndroidVulkanBridge *b, A64CpuState *st) {
    uint64_t dv = 0u, hv = 0u;
    PFN_vkDestroyShaderModule fn = (PFN_vkDestroyShaderModule)
        resolve_host_function(b, b->instance, "vkDestroyShaderModule");
    if (fn == NULL || st->x[2] != 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE, st->x[1], &hv) ||
        find_owned_handle(b, APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE, st->x[1], st->x[0]) == NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkDevice)(uintptr_t)dv, (VkShaderModule)(uintptr_t)hv, NULL);
    remove_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE, st->x[1]);
    st->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_create_descriptor_set_layout(
    ApexAndroidVulkanBridge *b, A64CpuState *st, ApexGuestAddressSpace *sp) {
    VkDescriptorSetLayoutCreateInfo gi, hi;
    VkDescriptorSetLayoutBinding bindings[64];
    VkDescriptorSetLayout host = VK_NULL_HANDLE;
    uint64_t dv = 0u, guest = 0u;
    VkResult r;
    PFN_vkCreateDescriptorSetLayout fn = (PFN_vkCreateDescriptorSetLayout)
        resolve_host_function(b, b->instance, "vkCreateDescriptorSetLayout");
    if (fn == NULL || st->x[1] == 0u || st->x[2] != 0u || st->x[3] == 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !read_guest_bytes(sp, st->x[1], &gi, sizeof(gi)) ||
        gi.sType != VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO ||
        gi.pNext != NULL || gi.bindingCount > 64u ||
        (gi.bindingCount != 0u && gi.pBindings == NULL))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    hi = gi; hi.pNext = NULL;
    if (gi.bindingCount != 0u) {
        if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)gi.pBindings, bindings,
                (size_t)gi.bindingCount * sizeof(bindings[0])))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        for (uint32_t i = 0u; i < gi.bindingCount; ++i) {
            /* Immutable sampler handles need their own guest-handle marshaller. */
            if (bindings[i].pImmutableSamplers != NULL)
                return APEX_GUEST_CPU_CALLOUT_ERROR;
        }
        hi.pBindings = bindings;
    } else hi.pBindings = NULL;
    r = fn((VkDevice)(uintptr_t)dv, &hi, NULL, &host);
    if (r == VK_SUCCESS && !find_or_add_guest_handle(
            b, APEX_ANDROID_VULKAN_HANDLE_DESCRIPTOR_SET_LAYOUT,
            (uint64_t)(uintptr_t)host, st->x[0], &guest)) {
        PFN_vkDestroyDescriptorSetLayout destroy_fn =
            (PFN_vkDestroyDescriptorSetLayout)resolve_host_function(
                b, b->instance, "vkDestroyDescriptorSetLayout");
        if (destroy_fn != NULL) destroy_fn((VkDevice)(uintptr_t)dv, host, NULL);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if (!write_guest_bytes(sp, st->x[3], &guest, sizeof(guest))) {
        if (r == VK_SUCCESS) {
            PFN_vkDestroyDescriptorSetLayout destroy_fn =
                (PFN_vkDestroyDescriptorSetLayout)resolve_host_function(
                    b, b->instance, "vkDestroyDescriptorSetLayout");
            if (destroy_fn != NULL) destroy_fn((VkDevice)(uintptr_t)dv, host, NULL);
            remove_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_DESCRIPTOR_SET_LAYOUT, guest);
        }
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    st->x[0] = (uint64_t)(int64_t)r;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_descriptor_set_layout(
    ApexAndroidVulkanBridge *b, A64CpuState *st) {
    uint64_t dv = 0u, hv = 0u;
    PFN_vkDestroyDescriptorSetLayout fn = (PFN_vkDestroyDescriptorSetLayout)
        resolve_host_function(b, b->instance, "vkDestroyDescriptorSetLayout");
    if (fn == NULL || st->x[2] != 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DESCRIPTOR_SET_LAYOUT, st->x[1], &hv) ||
        find_owned_handle(b, APEX_ANDROID_VULKAN_HANDLE_DESCRIPTOR_SET_LAYOUT, st->x[1], st->x[0]) == NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkDevice)(uintptr_t)dv, (VkDescriptorSetLayout)(uintptr_t)hv, NULL);
    remove_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_DESCRIPTOR_SET_LAYOUT, st->x[1]);
    st->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_create_pipeline_layout(
    ApexAndroidVulkanBridge *b, A64CpuState *st, ApexGuestAddressSpace *sp) {
    VkPipelineLayoutCreateInfo gi, hi;
    VkDescriptorSetLayoutBinding *unused = NULL;
    VkDescriptorSetLayout guest_layouts[64], host_layouts[64];
    VkPushConstantRange ranges[64];
    VkPipelineLayout host = VK_NULL_HANDLE;
    uint64_t dv = 0u, guest = 0u;
    uint32_t i;
    VkResult r;
    PFN_vkCreatePipelineLayout fn = (PFN_vkCreatePipelineLayout)
        resolve_host_function(b, b->instance, "vkCreatePipelineLayout");
    (void)unused;
    if (fn == NULL || st->x[1] == 0u || st->x[2] != 0u || st->x[3] == 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !read_guest_bytes(sp, st->x[1], &gi, sizeof(gi)) ||
        gi.sType != VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO ||
        gi.pNext != NULL || gi.setLayoutCount > 64u || gi.pushConstantRangeCount > 64u ||
        (gi.setLayoutCount != 0u && gi.pSetLayouts == NULL) ||
        (gi.pushConstantRangeCount != 0u && gi.pPushConstantRanges == NULL))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    hi = gi; hi.pNext = NULL;
    if (gi.setLayoutCount != 0u) {
        if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)gi.pSetLayouts, guest_layouts,
                (size_t)gi.setLayoutCount * sizeof(guest_layouts[0])))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        for (i = 0u; i < gi.setLayoutCount; ++i) {
            uint64_t hv = 0u;
            if (!host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DESCRIPTOR_SET_LAYOUT,
                    (uint64_t)(uintptr_t)guest_layouts[i], &hv) ||
                find_owned_handle(b, APEX_ANDROID_VULKAN_HANDLE_DESCRIPTOR_SET_LAYOUT,
                    (uint64_t)(uintptr_t)guest_layouts[i], st->x[0]) == NULL)
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            host_layouts[i] = (VkDescriptorSetLayout)(uintptr_t)hv;
        }
        hi.pSetLayouts = host_layouts;
    } else hi.pSetLayouts = NULL;
    if (gi.pushConstantRangeCount != 0u) {
        if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)gi.pPushConstantRanges, ranges,
                (size_t)gi.pushConstantRangeCount * sizeof(ranges[0])))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        hi.pPushConstantRanges = ranges;
    } else hi.pPushConstantRanges = NULL;
    r = fn((VkDevice)(uintptr_t)dv, &hi, NULL, &host);
    if (r == VK_SUCCESS && !find_or_add_guest_handle(
            b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT,
            (uint64_t)(uintptr_t)host, st->x[0], &guest)) {
        PFN_vkDestroyPipelineLayout destroy_fn = (PFN_vkDestroyPipelineLayout)
            resolve_host_function(b, b->instance, "vkDestroyPipelineLayout");
        if (destroy_fn != NULL) destroy_fn((VkDevice)(uintptr_t)dv, host, NULL);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if (!write_guest_bytes(sp, st->x[3], &guest, sizeof(guest))) {
        if (r == VK_SUCCESS) {
            PFN_vkDestroyPipelineLayout destroy_fn = (PFN_vkDestroyPipelineLayout)
                resolve_host_function(b, b->instance, "vkDestroyPipelineLayout");
            if (destroy_fn != NULL) destroy_fn((VkDevice)(uintptr_t)dv, host, NULL);
            remove_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT, guest);
        }
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    st->x[0] = (uint64_t)(int64_t)r;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_pipeline_layout(
    ApexAndroidVulkanBridge *b, A64CpuState *st) {
    uint64_t dv = 0u, hv = 0u;
    PFN_vkDestroyPipelineLayout fn = (PFN_vkDestroyPipelineLayout)
        resolve_host_function(b, b->instance, "vkDestroyPipelineLayout");
    if (fn == NULL || st->x[2] != 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT, st->x[1], &hv) ||
        find_owned_handle(b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT, st->x[1], st->x[0]) == NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkDevice)(uintptr_t)dv, (VkPipelineLayout)(uintptr_t)hv, NULL);
    remove_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT, st->x[1]);
    st->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_create_buffer(
    ApexAndroidVulkanBridge *b, A64CpuState *st, ApexGuestAddressSpace *sp) {
    VkBufferCreateInfo gi, hi; uint32_t qf[64]; VkBuffer host=VK_NULL_HANDLE;
    VkResult r; uint64_t dv=0, guest=0;
    PFN_vkCreateBuffer fn=(PFN_vkCreateBuffer)resolve_host_function(b,b->instance,"vkCreateBuffer");
    if(!fn||!st->x[1]||st->x[2]||!st->x[3]||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !read_guest_bytes(sp,st->x[1],&gi,sizeof(gi))||
       gi.sType!=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO||gi.pNext||
       gi.queueFamilyIndexCount>64u||(gi.queueFamilyIndexCount&&!gi.pQueueFamilyIndices))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    hi=gi; hi.pNext=NULL;
    if(gi.queueFamilyIndexCount){
        if(!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pQueueFamilyIndices,qf,
              (size_t)gi.queueFamilyIndexCount*sizeof(qf[0]))) return APEX_GUEST_CPU_CALLOUT_ERROR;
        hi.pQueueFamilyIndices=qf;
    } else hi.pQueueFamilyIndices=NULL;
    r=fn((VkDevice)(uintptr_t)dv,&hi,NULL,&host);
    if(r==VK_SUCCESS&&!find_or_add_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,
        (uint64_t)(uintptr_t)host,st->x[0],&guest)){
        PFN_vkDestroyBuffer d=(PFN_vkDestroyBuffer)resolve_host_function(b,b->instance,"vkDestroyBuffer");
        if(d)d((VkDevice)(uintptr_t)dv,host,NULL);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if(!write_guest_bytes(sp,st->x[3],&guest,sizeof(guest))){
        if(r==VK_SUCCESS){PFN_vkDestroyBuffer d=(PFN_vkDestroyBuffer)resolve_host_function(b,b->instance,"vkDestroyBuffer");
            if(d)d((VkDevice)(uintptr_t)dv,host,NULL);
            remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,guest);}
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    st->x[0]=(uint64_t)(int64_t)r; return APEX_GUEST_CPU_CALLOUT_RETURN;
}
static ApexGuestCpuCalloutAction callout_destroy_buffer(
    ApexAndroidVulkanBridge *b,A64CpuState *st) {
    uint64_t dv=0,bv=0; ApexAndroidVulkanHandle *e;
    PFN_vkDestroyBuffer fn=(PFN_vkDestroyBuffer)resolve_host_function(b,b->instance,"vkDestroyBuffer");
    if(!fn||st->x[2]||!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,st->x[1],&bv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    e=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,st->x[1]);
    if(!e||e->owner_guest_handle!=st->x[0])return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkDevice)(uintptr_t)dv,(VkBuffer)(uintptr_t)bv,NULL);
    remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,st->x[1]);
    st->x[0]=0; return APEX_GUEST_CPU_CALLOUT_RETURN;
}
static ApexGuestCpuCalloutAction callout_get_buffer_memory_requirements(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp) {
    uint64_t dv=0,bv=0; VkMemoryRequirements req; ApexAndroidVulkanHandle *e;
    PFN_vkGetBufferMemoryRequirements fn=(PFN_vkGetBufferMemoryRequirements)
        resolve_host_function(b,b->instance,"vkGetBufferMemoryRequirements");
    if(!fn||!st->x[2]||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,st->x[1],&bv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    e=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,st->x[1]);
    if(!e||e->owner_guest_handle!=st->x[0])return APEX_GUEST_CPU_CALLOUT_ERROR;
    memset(&req,0,sizeof(req)); fn((VkDevice)(uintptr_t)dv,(VkBuffer)(uintptr_t)bv,&req);
    return write_guest_bytes(sp,st->x[2],&req,sizeof(req))?
        APEX_GUEST_CPU_CALLOUT_RETURN:APEX_GUEST_CPU_CALLOUT_ERROR;
}
static ApexGuestCpuCalloutAction callout_bind_buffer_memory(
    ApexAndroidVulkanBridge *b,A64CpuState *st) {
    uint64_t dv=0,bv=0,mv=0; ApexAndroidVulkanHandle *be,*me; VkResult r;
    PFN_vkBindBufferMemory fn=(PFN_vkBindBufferMemory)resolve_host_function(b,b->instance,"vkBindBufferMemory");
    if(!fn||!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,st->x[1],&bv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,st->x[2],&mv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    be=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_BUFFER,st->x[1]);
    me=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,st->x[2]);
    if(!be||!me||be->owner_guest_handle!=st->x[0]||me->owner_guest_handle!=st->x[0])
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    r=fn((VkDevice)(uintptr_t)dv,(VkBuffer)(uintptr_t)bv,
         (VkDeviceMemory)(uintptr_t)mv,(VkDeviceSize)st->x[3]);
    st->x[0]=(uint64_t)(int64_t)r; return APEX_GUEST_CPU_CALLOUT_RETURN;
}
static ApexGuestCpuCalloutAction callout_create_image(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp) {
    VkImageCreateInfo gi,hi; uint32_t qf[64]; VkImage host=VK_NULL_HANDLE;
    VkResult r; uint64_t dv=0,guest=0;
    PFN_vkCreateImage fn=(PFN_vkCreateImage)resolve_host_function(b,b->instance,"vkCreateImage");
    if(!fn||!st->x[1]||st->x[2]||!st->x[3]||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !read_guest_bytes(sp,st->x[1],&gi,sizeof(gi))||
       gi.sType!=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO||gi.pNext||
       gi.queueFamilyIndexCount>64u||(gi.queueFamilyIndexCount&&!gi.pQueueFamilyIndices))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    hi=gi; hi.pNext=NULL;
    if(gi.queueFamilyIndexCount){
        if(!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pQueueFamilyIndices,qf,
             (size_t)gi.queueFamilyIndexCount*sizeof(qf[0])))return APEX_GUEST_CPU_CALLOUT_ERROR;
        hi.pQueueFamilyIndices=qf;
    }else hi.pQueueFamilyIndices=NULL;
    r=fn((VkDevice)(uintptr_t)dv,&hi,NULL,&host);
    if(r==VK_SUCCESS&&!find_or_add_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,
       (uint64_t)(uintptr_t)host,st->x[0],&guest)){
        PFN_vkDestroyImage d=(PFN_vkDestroyImage)resolve_host_function(b,b->instance,"vkDestroyImage");
        if (d != NULL) d((VkDevice)(uintptr_t)dv, host, NULL);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if(!write_guest_bytes(sp,st->x[3],&guest,sizeof(guest))){
        if(r==VK_SUCCESS){PFN_vkDestroyImage d=(PFN_vkDestroyImage)resolve_host_function(b,b->instance,"vkDestroyImage");
            if(d)d((VkDevice)(uintptr_t)dv,host,NULL);
            remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,guest);}
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    st->x[0]=(uint64_t)(int64_t)r; return APEX_GUEST_CPU_CALLOUT_RETURN;
}
static ApexGuestCpuCalloutAction callout_destroy_image(
    ApexAndroidVulkanBridge *b,A64CpuState *st) {
    uint64_t dv=0,iv=0; ApexAndroidVulkanHandle *e;
    PFN_vkDestroyImage fn=(PFN_vkDestroyImage)resolve_host_function(b,b->instance,"vkDestroyImage");
    if(!fn||st->x[2]||!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,st->x[1],&iv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    e=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,st->x[1]);
    if(!e||e->owner_guest_handle!=st->x[0])return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkDevice)(uintptr_t)dv,(VkImage)(uintptr_t)iv,NULL);
    remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,st->x[1]);
    st->x[0]=0; return APEX_GUEST_CPU_CALLOUT_RETURN;
}
static ApexGuestCpuCalloutAction callout_get_image_memory_requirements(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp) {
    uint64_t dv=0,iv=0; VkMemoryRequirements req; ApexAndroidVulkanHandle *e;
    PFN_vkGetImageMemoryRequirements fn=(PFN_vkGetImageMemoryRequirements)
        resolve_host_function(b,b->instance,"vkGetImageMemoryRequirements");
    if(!fn||!st->x[2]||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,st->x[1],&iv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    e=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,st->x[1]);
    if(!e||e->owner_guest_handle!=st->x[0])return APEX_GUEST_CPU_CALLOUT_ERROR;
    memset(&req,0,sizeof(req)); fn((VkDevice)(uintptr_t)dv,(VkImage)(uintptr_t)iv,&req);
    return write_guest_bytes(sp,st->x[2],&req,sizeof(req))?
        APEX_GUEST_CPU_CALLOUT_RETURN:APEX_GUEST_CPU_CALLOUT_ERROR;
}
static ApexGuestCpuCalloutAction callout_bind_image_memory(
    ApexAndroidVulkanBridge *b,A64CpuState *st) {
    uint64_t dv=0,iv=0,mv=0; ApexAndroidVulkanHandle *ie,*me; VkResult r;
    PFN_vkBindImageMemory fn=(PFN_vkBindImageMemory)resolve_host_function(b,b->instance,"vkBindImageMemory");
    if(!fn||!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,st->x[1],&iv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,st->x[2],&mv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    ie=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_IMAGE,st->x[1]);
    me=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY,st->x[2]);
    if(!ie||!me||ie->owner_guest_handle!=st->x[0]||me->owner_guest_handle!=st->x[0])
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    r=fn((VkDevice)(uintptr_t)dv,(VkImage)(uintptr_t)iv,
         (VkDeviceMemory)(uintptr_t)mv,(VkDeviceSize)st->x[3]);
    st->x[0]=(uint64_t)(int64_t)r; return APEX_GUEST_CPU_CALLOUT_RETURN;
}


static ApexGuestCpuCalloutAction callout_create_command_pool(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp) {
    VkCommandPoolCreateInfo info; VkCommandPool host=VK_NULL_HANDLE;
    VkResult r; uint64_t dv=0,guest=0;
    PFN_vkCreateCommandPool fn=(PFN_vkCreateCommandPool)resolve_host_function(b,b->instance,"vkCreateCommandPool");
    if(!fn||!st->x[1]||st->x[2]||!st->x[3]||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !read_guest_bytes(sp,st->x[1],&info,sizeof(info))||
       info.sType!=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO||info.pNext)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    r=fn((VkDevice)(uintptr_t)dv,&info,NULL,&host);
    if(r==VK_SUCCESS&&!find_or_add_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,
        (uint64_t)(uintptr_t)host,st->x[0],&guest)){
        PFN_vkDestroyCommandPool d=(PFN_vkDestroyCommandPool)resolve_host_function(b,b->instance,"vkDestroyCommandPool");
        if(d)d((VkDevice)(uintptr_t)dv,host,NULL);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if(!write_guest_bytes(sp,st->x[3],&guest,sizeof(guest))){
        if(r==VK_SUCCESS){PFN_vkDestroyCommandPool d=(PFN_vkDestroyCommandPool)resolve_host_function(b,b->instance,"vkDestroyCommandPool");
            if(d)d((VkDevice)(uintptr_t)dv,host,NULL);
            remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,guest);}
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    st->x[0]=(uint64_t)(int64_t)r; return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_command_pool(
    ApexAndroidVulkanBridge *b,A64CpuState *st) {
    uint64_t dv=0,pv=0; ApexAndroidVulkanHandle *entry; uint32_t i;
    PFN_vkDestroyCommandPool fn=(PFN_vkDestroyCommandPool)resolve_host_function(b,b->instance,"vkDestroyCommandPool");
    if(!fn||st->x[2]||!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,st->x[1],&pv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    entry=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,st->x[1]);
    if(!entry||entry->owner_guest_handle!=st->x[0])return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkDevice)(uintptr_t)dv,(VkCommandPool)(uintptr_t)pv,NULL);
    for(i=0;i<APEX_ANDROID_VULKAN_MAX_HANDLES;++i){
        ApexAndroidVulkanHandle *child=&b->handles[i];
        if(child->active&&child->kind==APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER&&
           child->owner_guest_handle==st->x[1])memset(child,0,sizeof(*child));
    }
    remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,st->x[1]);
    st->x[0]=0; return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_allocate_command_buffers(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp) {
    VkCommandBufferAllocateInfo gi,hi;
    VkCommandBuffer host_buffers[64]; uint64_t guest_buffers[64];
    uint64_t dv=0,pv=0; uint32_t i; VkResult r;
    PFN_vkAllocateCommandBuffers fn=(PFN_vkAllocateCommandBuffers)
        resolve_host_function(b,b->instance,"vkAllocateCommandBuffers");
    if(!fn||!st->x[1]||!st->x[2]||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !read_guest_bytes(sp,st->x[1],&gi,sizeof(gi))||
       gi.sType!=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO||gi.pNext||
       gi.commandBufferCount==0u||gi.commandBufferCount>64u||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,
                              (uint64_t)(uintptr_t)gi.commandPool,&pv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    {
        ApexAndroidVulkanHandle *pool=find_guest_handle(
            b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,(uint64_t)(uintptr_t)gi.commandPool);
        if(!pool||pool->owner_guest_handle!=st->x[0])return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    hi=gi; hi.pNext=NULL; hi.commandPool=(VkCommandPool)(uintptr_t)pv;
    memset(host_buffers,0,sizeof(host_buffers)); memset(guest_buffers,0,sizeof(guest_buffers));
    r=fn((VkDevice)(uintptr_t)dv,&hi,host_buffers);
    if(r==VK_SUCCESS){
        for(i=0;i<gi.commandBufferCount;++i){
            if(!find_or_add_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,
                (uint64_t)(uintptr_t)host_buffers[i],
                (uint64_t)(uintptr_t)gi.commandPool,&guest_buffers[i])){
                PFN_vkFreeCommandBuffers free_fn=(PFN_vkFreeCommandBuffers)
                    resolve_host_function(b,b->instance,"vkFreeCommandBuffers");
                if(free_fn)free_fn((VkDevice)(uintptr_t)dv,
                    (VkCommandPool)(uintptr_t)pv,gi.commandBufferCount,host_buffers);
                for(uint32_t j=0;j<i;++j)remove_guest_handle(
                    b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,guest_buffers[j]);
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            }
        }
        if(!write_guest_bytes(sp,st->x[2],guest_buffers,
             (size_t)gi.commandBufferCount*sizeof(guest_buffers[0]))){
            PFN_vkFreeCommandBuffers free_fn=(PFN_vkFreeCommandBuffers)
                resolve_host_function(b,b->instance,"vkFreeCommandBuffers");
            if(free_fn)free_fn((VkDevice)(uintptr_t)dv,
                (VkCommandPool)(uintptr_t)pv,gi.commandBufferCount,host_buffers);
            for(i=0;i<gi.commandBufferCount;++i)remove_guest_handle(
                b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,guest_buffers[i]);
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        }
    }
    st->x[0]=(uint64_t)(int64_t)r; return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_free_command_buffers(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp) {
    VkCommandBuffer host_buffers[64]; uint64_t guest_buffers[64];
    uint64_t dv=0,pv=0; uint32_t i,count=(uint32_t)st->x[2];
    PFN_vkFreeCommandBuffers fn=(PFN_vkFreeCommandBuffers)
        resolve_host_function(b,b->instance,"vkFreeCommandBuffers");
    if(!fn||count==0u||count>64u||!st->x[3]||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv)||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,st->x[1],&pv)||
       !read_guest_bytes(sp,st->x[3],guest_buffers,(size_t)count*sizeof(guest_buffers[0])))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    {
        ApexAndroidVulkanHandle *pool=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,st->x[1]);
        if(!pool||pool->owner_guest_handle!=st->x[0])return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    for(i=0;i<count;++i){
        uint64_t hv=0; ApexAndroidVulkanHandle *e;
        if(!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,guest_buffers[i],&hv))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        e=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,guest_buffers[i]);
        if(!e||e->owner_guest_handle!=st->x[1])return APEX_GUEST_CPU_CALLOUT_ERROR;
        host_buffers[i]=(VkCommandBuffer)(uintptr_t)hv;
    }
    fn((VkDevice)(uintptr_t)dv,(VkCommandPool)(uintptr_t)pv,count,host_buffers);
    for(i=0;i<count;++i)remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,guest_buffers[i]);
    st->x[0]=0; return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_begin_command_buffer(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp) {
    uint64_t hv=0; VkCommandBufferBeginInfo gi,hi;
    PFN_vkBeginCommandBuffer fn=(PFN_vkBeginCommandBuffer)
        resolve_host_function(b,b->instance,"vkBeginCommandBuffer");
    if(!fn||!st->x[1]||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,st->x[0],&hv)||
       !read_guest_bytes(sp,st->x[1],&gi,sizeof(gi))||
       gi.sType!=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO||
       gi.pNext||gi.pInheritanceInfo!=NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    hi=gi; hi.pNext=NULL; hi.pInheritanceInfo=NULL;
    st->x[0]=(uint64_t)(int64_t)fn((VkCommandBuffer)(uintptr_t)hv,&hi);
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_end_command_buffer(
    ApexAndroidVulkanBridge *b,A64CpuState *st) {
    uint64_t hv=0; PFN_vkEndCommandBuffer fn=(PFN_vkEndCommandBuffer)
        resolve_host_function(b,b->instance,"vkEndCommandBuffer");
    if(!fn||!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,st->x[0],&hv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    st->x[0]=(uint64_t)(int64_t)fn((VkCommandBuffer)(uintptr_t)hv);
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_reset_command_buffer(
    ApexAndroidVulkanBridge *b,A64CpuState *st) {
    uint64_t hv=0; PFN_vkResetCommandBuffer fn=(PFN_vkResetCommandBuffer)
        resolve_host_function(b,b->instance,"vkResetCommandBuffer");
    if(!fn||!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,st->x[0],&hv))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    st->x[0]=(uint64_t)(int64_t)fn((VkCommandBuffer)(uintptr_t)hv,
                                  (VkCommandBufferResetFlags)st->x[1]);
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}


static ApexGuestCpuCalloutAction callout_cmd_draw(
    ApexAndroidVulkanBridge *b, A64CpuState *st, int indexed) {
    uint64_t cb_value = 0u;
    if (!host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,
                               st->x[0], &cb_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (indexed) {
        PFN_vkCmdDrawIndexed fn=(PFN_vkCmdDrawIndexed)
            resolve_host_function(b,b->instance,"vkCmdDrawIndexed");
        if(!fn)return APEX_GUEST_CPU_CALLOUT_ERROR;
        fn((VkCommandBuffer)(uintptr_t)cb_value,
           (uint32_t)st->x[1],(uint32_t)st->x[2],(uint32_t)st->x[3],
           (int32_t)st->x[4],(uint32_t)st->x[5]);
        st->x[0]=0u;
    } else {
        PFN_vkCmdDraw fn=(PFN_vkCmdDraw)
            resolve_host_function(b,b->instance,"vkCmdDraw");
        if(!fn)return APEX_GUEST_CPU_CALLOUT_ERROR;
        fn((VkCommandBuffer)(uintptr_t)cb_value,
           (uint32_t)st->x[1],(uint32_t)st->x[2],(uint32_t)st->x[3],
           (uint32_t)st->x[4]);
        st->x[0]=0u;
    }
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_cmd_dynamic_state(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp,
    int scissor) {
    VkCommandBuffer cmd;
    uint64_t cb_value=0u;
    uint32_t first=(uint32_t)st->x[1], count=(uint32_t)st->x[2];
    if(count==0u || count>64u || st->x[3]==0u ||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,
                              st->x[0],&cb_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    cmd=(VkCommandBuffer)(uintptr_t)cb_value;
    if(scissor){
        VkRect2D rects[64];
        PFN_vkCmdSetScissor fn=(PFN_vkCmdSetScissor)
            resolve_host_function(b,b->instance,"vkCmdSetScissor");
        if(!fn || !read_guest_bytes(sp,st->x[3],rects,
               (size_t)count*sizeof(rects[0])))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        fn(cmd,first,count,rects);
        st->x[0]=0u;
    }else{
        VkViewport viewports[64];
        PFN_vkCmdSetViewport fn=(PFN_vkCmdSetViewport)
            resolve_host_function(b,b->instance,"vkCmdSetViewport");
        if(!fn || !read_guest_bytes(sp,st->x[3],viewports,
               (size_t)count*sizeof(viewports[0])))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        fn(cmd,first,count,viewports);
        st->x[0]=0u;
    }
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_create_graphics_pipelines(
    ApexAndroidVulkanBridge *b, A64CpuState *st, ApexGuestAddressSpace *sp) {
    VkGraphicsPipelineCreateInfo gi, hi;
    VkPipelineShaderStageCreateInfo guest_stages[8], host_stages[8];
    VkSpecializationInfo specializations[8];
    VkSpecializationMapEntry specialization_maps[8][64];
    uint8_t specialization_data[8][4096];
    char entry_names[8][APEX_ANDROID_VULKAN_MAX_NAME];
    VkPipeline host_pipeline = VK_NULL_HANDLE;
    uint64_t dv = 0u, layout_value = 0u, render_value = 0u, guest = 0u;
    uint32_t i;
    VkResult result;
    PFN_vkCreateGraphicsPipelines fn = (PFN_vkCreateGraphicsPipelines)
        resolve_host_function(b, b->instance, "vkCreateGraphicsPipelines");
    if (fn == NULL || st->x[1] != 0u || st->x[2] != 1u ||
        st->x[3] == 0u || st->x[4] != 0u || st->x[5] == 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !read_guest_bytes(sp, st->x[3], &gi, sizeof(gi)) ||
        gi.sType != VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO ||
        gi.pNext != NULL || gi.flags != 0u || gi.stageCount == 0u ||
        gi.stageCount > 8u || gi.pStages == NULL ||
        gi.basePipelineHandle != VK_NULL_HANDLE || gi.basePipelineIndex != -1 ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT,
            (uint64_t)(uintptr_t)gi.layout, &layout_value) ||
        find_owned_handle(b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT,
            (uint64_t)(uintptr_t)gi.layout, st->x[0]) == NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    if (gi.renderPass != VK_NULL_HANDLE) {
        if (!host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_RENDER_PASS,
                (uint64_t)(uintptr_t)gi.renderPass, &render_value) ||
            find_owned_handle(b, APEX_ANDROID_VULKAN_HANDLE_RENDER_PASS,
                (uint64_t)(uintptr_t)gi.renderPass, st->x[0]) == NULL)
            return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)gi.pStages, guest_stages,
            (size_t)gi.stageCount * sizeof(guest_stages[0])))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    for (i = 0u; i < gi.stageCount; ++i) {
        uint64_t module_value = 0u;
        if (guest_stages[i].sType != VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO ||
            guest_stages[i].pNext != NULL || guest_stages[i].flags != 0u ||
            !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE,
                (uint64_t)(uintptr_t)guest_stages[i].module, &module_value) ||
            find_owned_handle(b, APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE,
                (uint64_t)(uintptr_t)guest_stages[i].module, st->x[0]) == NULL ||
            !read_guest_string(sp, (uint64_t)(uintptr_t)guest_stages[i].pName,
                entry_names[i], sizeof(entry_names[i]), 0))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        host_stages[i] = guest_stages[i];
        host_stages[i].pNext = NULL;
        host_stages[i].module = (VkShaderModule)(uintptr_t)module_value;
        host_stages[i].pName = entry_names[i];
        if (guest_stages[i].pSpecializationInfo != NULL) {
            VkSpecializationInfo spec;
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)guest_stages[i].pSpecializationInfo,
                    &spec,sizeof(spec)) || spec.mapEntryCount>64u || spec.dataSize>sizeof(specialization_data[i]) ||
                (spec.mapEntryCount && !spec.pMapEntries) || (spec.dataSize && !spec.pData))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (spec.mapEntryCount &&
                !read_guest_bytes(sp,(uint64_t)(uintptr_t)spec.pMapEntries,
                    specialization_maps[i],(size_t)spec.mapEntryCount*sizeof(specialization_maps[i][0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (spec.dataSize &&
                !read_guest_bytes(sp,(uint64_t)(uintptr_t)spec.pData,
                    specialization_data[i],(size_t)spec.dataSize))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            specializations[i]=spec;
            specializations[i].pMapEntries=spec.mapEntryCount?specialization_maps[i]:NULL;
            specializations[i].pData=spec.dataSize?specialization_data[i]:NULL;
            host_stages[i].pSpecializationInfo=&specializations[i];
        }
    }
    /* Copy fixed-function state and every pointer-backed array from guest memory. */
    hi = gi;
    hi.pNext = NULL;
    hi.pStages = host_stages;
    hi.layout = (VkPipelineLayout)(uintptr_t)layout_value;
    hi.renderPass = (VkRenderPass)(uintptr_t)render_value;
    {
        enum { MAX_PIPELINE_ITEMS = 64 };
        VkPipelineVertexInputStateCreateInfo vertex;
        VkVertexInputBindingDescription bindings[MAX_PIPELINE_ITEMS];
        VkVertexInputAttributeDescription attributes[MAX_PIPELINE_ITEMS];
        VkPipelineInputAssemblyStateCreateInfo assembly;
        VkPipelineTessellationStateCreateInfo tessellation;
        VkPipelineViewportStateCreateInfo viewport;
        VkViewport viewports[MAX_PIPELINE_ITEMS];
        VkRect2D scissors[MAX_PIPELINE_ITEMS];
        VkPipelineRasterizationStateCreateInfo raster;
        VkPipelineMultisampleStateCreateInfo multisample;
        VkSampleMask sample_mask[2];
        VkPipelineDepthStencilStateCreateInfo depth;
        VkPipelineColorBlendStateCreateInfo blend;
        VkPipelineColorBlendAttachmentState blend_attachments[MAX_PIPELINE_ITEMS];
        VkPipelineDynamicStateCreateInfo dynamic;
        VkDynamicState dynamic_states[MAX_PIPELINE_ITEMS];
        if (gi.pVertexInputState) {
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pVertexInputState,&vertex,sizeof(vertex)) ||
                vertex.sType!=VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO || vertex.pNext ||
                vertex.vertexBindingDescriptionCount>MAX_PIPELINE_ITEMS ||
                vertex.vertexAttributeDescriptionCount>MAX_PIPELINE_ITEMS ||
                (vertex.vertexBindingDescriptionCount && !vertex.pVertexBindingDescriptions) ||
                (vertex.vertexAttributeDescriptionCount && !vertex.pVertexAttributeDescriptions))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (vertex.vertexBindingDescriptionCount &&
                !read_guest_bytes(sp,(uint64_t)(uintptr_t)vertex.pVertexBindingDescriptions,
                    bindings,(size_t)vertex.vertexBindingDescriptionCount*sizeof(bindings[0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (vertex.vertexAttributeDescriptionCount &&
                !read_guest_bytes(sp,(uint64_t)(uintptr_t)vertex.pVertexAttributeDescriptions,
                    attributes,(size_t)vertex.vertexAttributeDescriptionCount*sizeof(attributes[0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            vertex.pVertexBindingDescriptions=vertex.vertexBindingDescriptionCount?bindings:NULL;
            vertex.pVertexAttributeDescriptions=vertex.vertexAttributeDescriptionCount?attributes:NULL;
            hi.pVertexInputState=&vertex;
        }
        if (gi.pInputAssemblyState) {
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pInputAssemblyState,&assembly,sizeof(assembly)) ||
                assembly.sType!=VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO || assembly.pNext)
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            hi.pInputAssemblyState=&assembly;
        }
        if (gi.pTessellationState) {
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pTessellationState,&tessellation,sizeof(tessellation)) ||
                tessellation.sType!=VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO || tessellation.pNext)
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            hi.pTessellationState=&tessellation;
        }
        if (gi.pViewportState) {
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pViewportState,&viewport,sizeof(viewport)) ||
                viewport.sType!=VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO || viewport.pNext ||
                viewport.viewportCount>MAX_PIPELINE_ITEMS || viewport.scissorCount>MAX_PIPELINE_ITEMS ||
                (viewport.viewportCount && !viewport.pViewports) ||
                (viewport.scissorCount && !viewport.pScissors))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (viewport.viewportCount &&
                !read_guest_bytes(sp,(uint64_t)(uintptr_t)viewport.pViewports,viewports,
                    (size_t)viewport.viewportCount*sizeof(viewports[0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (viewport.scissorCount &&
                !read_guest_bytes(sp,(uint64_t)(uintptr_t)viewport.pScissors,scissors,
                    (size_t)viewport.scissorCount*sizeof(scissors[0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            viewport.pViewports=viewport.viewportCount?viewports:NULL;
            viewport.pScissors=viewport.scissorCount?scissors:NULL;
            hi.pViewportState=&viewport;
        }
        if (gi.pRasterizationState) {
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pRasterizationState,&raster,sizeof(raster)) ||
                raster.sType!=VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO || raster.pNext)
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            hi.pRasterizationState=&raster;
        }
        if (gi.pMultisampleState) {
            uint32_t mask_words;
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pMultisampleState,&multisample,sizeof(multisample)) ||
                multisample.sType!=VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO || multisample.pNext)
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            mask_words = (uint32_t)((multisample.rasterizationSamples + 31u) / 32u);
            if (mask_words > 2u || (multisample.pSampleMask && mask_words == 0u))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (multisample.pSampleMask) {
                if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)multisample.pSampleMask,
                    sample_mask,(size_t)mask_words*sizeof(sample_mask[0])))
                    return APEX_GUEST_CPU_CALLOUT_ERROR;
                multisample.pSampleMask=sample_mask;
            }
            hi.pMultisampleState=&multisample;
        }
        if (gi.pDepthStencilState) {
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pDepthStencilState,&depth,sizeof(depth)) ||
                depth.sType!=VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO || depth.pNext)
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            hi.pDepthStencilState=&depth;
        }
        if (gi.pColorBlendState) {
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pColorBlendState,&blend,sizeof(blend)) ||
                blend.sType!=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO || blend.pNext ||
                blend.attachmentCount>MAX_PIPELINE_ITEMS ||
                (blend.attachmentCount && !blend.pAttachments))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (blend.attachmentCount &&
                !read_guest_bytes(sp,(uint64_t)(uintptr_t)blend.pAttachments,blend_attachments,
                    (size_t)blend.attachmentCount*sizeof(blend_attachments[0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            blend.pAttachments=blend.attachmentCount?blend_attachments:NULL;
            hi.pColorBlendState=&blend;
        }
        if (gi.pDynamicState) {
            if (!read_guest_bytes(sp,(uint64_t)(uintptr_t)gi.pDynamicState,&dynamic,sizeof(dynamic)) ||
                dynamic.sType!=VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO || dynamic.pNext ||
                dynamic.dynamicStateCount>MAX_PIPELINE_ITEMS ||
                (dynamic.dynamicStateCount && !dynamic.pDynamicStates))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            if (dynamic.dynamicStateCount &&
                !read_guest_bytes(sp,(uint64_t)(uintptr_t)dynamic.pDynamicStates,dynamic_states,
                    (size_t)dynamic.dynamicStateCount*sizeof(dynamic_states[0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            dynamic.pDynamicStates=dynamic.dynamicStateCount?dynamic_states:NULL;
            hi.pDynamicState=&dynamic;
        }
        result = fn((VkDevice)(uintptr_t)dv, VK_NULL_HANDLE, 1u, &hi, NULL, &host_pipeline);
    }
    if (result == VK_SUCCESS && !find_or_add_guest_handle(
            b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE,
            (uint64_t)(uintptr_t)host_pipeline, st->x[0], &guest)) {
        PFN_vkDestroyPipeline destroy_fn = (PFN_vkDestroyPipeline)
            resolve_host_function(b,b->instance,"vkDestroyPipeline");
        if (destroy_fn) destroy_fn((VkDevice)(uintptr_t)dv,host_pipeline,NULL);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if (!write_guest_bytes(sp,st->x[5],&guest,sizeof(guest))) {
        if (result==VK_SUCCESS) {
            PFN_vkDestroyPipeline destroy_fn=(PFN_vkDestroyPipeline)
                resolve_host_function(b,b->instance,"vkDestroyPipeline");
            if (destroy_fn) destroy_fn((VkDevice)(uintptr_t)dv,host_pipeline,NULL);
            remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_PIPELINE,guest);
        }
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    st->x[0]=(uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}


static ApexGuestCpuCalloutAction callout_create_render_pass(
    ApexAndroidVulkanBridge *b, A64CpuState *st, ApexGuestAddressSpace *sp) {
    enum { MAX_RP_ITEMS = 64 };
    VkRenderPassCreateInfo gi, hi;
    VkAttachmentDescription attachments[MAX_RP_ITEMS];
    VkSubpassDescription subpasses[MAX_RP_ITEMS];
    VkSubpassDependency dependencies[MAX_RP_ITEMS];
    VkAttachmentReference inputs[MAX_RP_ITEMS][MAX_RP_ITEMS];
    VkAttachmentReference colors[MAX_RP_ITEMS][MAX_RP_ITEMS];
    VkAttachmentReference resolves[MAX_RP_ITEMS][MAX_RP_ITEMS];
    VkAttachmentReference depths[MAX_RP_ITEMS];
    uint32_t preserves[MAX_RP_ITEMS][MAX_RP_ITEMS];
    VkRenderPass host = VK_NULL_HANDLE;
    uint64_t dv = 0u, guest = 0u;
    uint32_t i;
    VkResult result;
    PFN_vkCreateRenderPass fn = (PFN_vkCreateRenderPass)
        resolve_host_function(b, b->instance, "vkCreateRenderPass");
    if (fn == NULL || st->x[1] == 0u || st->x[2] != 0u || st->x[3] == 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !read_guest_bytes(sp, st->x[1], &gi, sizeof(gi)) ||
        gi.sType != VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO || gi.pNext != NULL ||
        gi.attachmentCount > MAX_RP_ITEMS || gi.subpassCount == 0u ||
        gi.subpassCount > MAX_RP_ITEMS || gi.dependencyCount > MAX_RP_ITEMS ||
        (gi.attachmentCount != 0u && gi.pAttachments == NULL) ||
        gi.pSubpasses == NULL ||
        (gi.dependencyCount != 0u && gi.pDependencies == NULL))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    hi = gi;
    if (gi.attachmentCount != 0u) {
        if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)gi.pAttachments,
                attachments, (size_t)gi.attachmentCount * sizeof(attachments[0])))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        hi.pAttachments = attachments;
    } else hi.pAttachments = NULL;
    if (gi.dependencyCount != 0u) {
        if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)gi.pDependencies,
                dependencies, (size_t)gi.dependencyCount * sizeof(dependencies[0])))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        hi.pDependencies = dependencies;
    } else hi.pDependencies = NULL;
    if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)gi.pSubpasses,
            subpasses, (size_t)gi.subpassCount * sizeof(subpasses[0])))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    for (i = 0u; i < gi.subpassCount; ++i) {
        VkSubpassDescription *sub = &subpasses[i];
        if (sub->inputAttachmentCount > MAX_RP_ITEMS ||
            sub->colorAttachmentCount > MAX_RP_ITEMS ||
            sub->preserveAttachmentCount > MAX_RP_ITEMS ||
            (sub->inputAttachmentCount && sub->pInputAttachments == NULL) ||
            (sub->colorAttachmentCount && sub->pColorAttachments == NULL) ||
            (sub->preserveAttachmentCount && sub->pPreserveAttachments == NULL))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        if (sub->inputAttachmentCount) {
            if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)sub->pInputAttachments,
                    inputs[i], (size_t)sub->inputAttachmentCount * sizeof(inputs[i][0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            sub->pInputAttachments = inputs[i];
        } else sub->pInputAttachments = NULL;
        if (sub->colorAttachmentCount) {
            if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)sub->pColorAttachments,
                    colors[i], (size_t)sub->colorAttachmentCount * sizeof(colors[i][0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            sub->pColorAttachments = colors[i];
            if (sub->pResolveAttachments != NULL) {
                if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)sub->pResolveAttachments,
                        resolves[i], (size_t)sub->colorAttachmentCount * sizeof(resolves[i][0])))
                    return APEX_GUEST_CPU_CALLOUT_ERROR;
                sub->pResolveAttachments = resolves[i];
            }
        } else {
            if (sub->pResolveAttachments != NULL) return APEX_GUEST_CPU_CALLOUT_ERROR;
            sub->pColorAttachments = NULL;
            sub->pResolveAttachments = NULL;
        }
        if (sub->pDepthStencilAttachment != NULL) {
            if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)sub->pDepthStencilAttachment,
                    &depths[i], sizeof(depths[i])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            sub->pDepthStencilAttachment = &depths[i];
        }
        if (sub->preserveAttachmentCount) {
            if (!read_guest_bytes(sp, (uint64_t)(uintptr_t)sub->pPreserveAttachments,
                    preserves[i], (size_t)sub->preserveAttachmentCount * sizeof(preserves[i][0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            sub->pPreserveAttachments = preserves[i];
        } else sub->pPreserveAttachments = NULL;
    }
    hi.pSubpasses = subpasses;
    result = fn((VkDevice)(uintptr_t)dv, &hi, NULL, &host);
    if (result == VK_SUCCESS &&
        !find_or_add_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_RENDER_PASS,
            (uint64_t)(uintptr_t)host, st->x[0], &guest)) {
        PFN_vkDestroyRenderPass destroy_fn = (PFN_vkDestroyRenderPass)
            resolve_host_function(b, b->instance, "vkDestroyRenderPass");
        if (destroy_fn != NULL) destroy_fn((VkDevice)(uintptr_t)dv, host, NULL);
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    if (!write_guest_bytes(sp, st->x[3], &guest, sizeof(guest))) {
        if (result == VK_SUCCESS) {
            PFN_vkDestroyRenderPass destroy_fn = (PFN_vkDestroyRenderPass)
                resolve_host_function(b, b->instance, "vkDestroyRenderPass");
            if (destroy_fn != NULL) destroy_fn((VkDevice)(uintptr_t)dv, host, NULL);
            remove_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_RENDER_PASS, guest);
        }
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    }
    st->x[0] = (uint64_t)(int64_t)result;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_render_pass(
    ApexAndroidVulkanBridge *b, A64CpuState *st) {
    uint64_t dv = 0u, rv = 0u;
    PFN_vkDestroyRenderPass fn = (PFN_vkDestroyRenderPass)
        resolve_host_function(b, b->instance, "vkDestroyRenderPass");
    if (fn == NULL || st->x[2] != 0u ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_DEVICE, st->x[0], &dv) ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_RENDER_PASS, st->x[1], &rv) ||
        find_owned_handle(b, APEX_ANDROID_VULKAN_HANDLE_RENDER_PASS, st->x[1], st->x[0]) == NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkDevice)(uintptr_t)dv, (VkRenderPass)(uintptr_t)rv, NULL);
    remove_guest_handle(b, APEX_ANDROID_VULKAN_HANDLE_RENDER_PASS, st->x[1]);
    st->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_destroy_pipeline(
    ApexAndroidVulkanBridge *b, A64CpuState *st) {
    uint64_t dv=0u,pv=0u;
    PFN_vkDestroyPipeline fn=(PFN_vkDestroyPipeline)
        resolve_host_function(b,b->instance,"vkDestroyPipeline");
    if (!fn || st->x[2]!=0u ||
        !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_DEVICE,st->x[0],&dv) ||
        !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_PIPELINE,st->x[1],&pv) ||
        find_owned_handle(b,APEX_ANDROID_VULKAN_HANDLE_PIPELINE,st->x[1],st->x[0])==NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkDevice)(uintptr_t)dv,(VkPipeline)(uintptr_t)pv,NULL);
    remove_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_PIPELINE,st->x[1]);
    st->x[0]=0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_cmd_bind_pipeline(
    ApexAndroidVulkanBridge *b, A64CpuState *st) {
    uint64_t cb_value = 0u, pipeline_value = 0u;
    ApexAndroidVulkanHandle *command_entry, *pool_entry, *pipeline_entry;
    PFN_vkCmdBindPipeline fn = (PFN_vkCmdBindPipeline)
        resolve_host_function(b, b->instance, "vkCmdBindPipeline");
    if (fn == NULL ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,
                               st->x[0], &cb_value) ||
        !host_handle_for_guest(b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE,
                               st->x[2], &pipeline_value))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    command_entry = find_guest_handle(
        b, APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER, st->x[0]);
    pipeline_entry = find_guest_handle(
        b, APEX_ANDROID_VULKAN_HANDLE_PIPELINE, st->x[2]);
    if (command_entry == NULL || pipeline_entry == NULL)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    pool_entry = find_guest_handle(
        b, APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,
        command_entry->owner_guest_handle);
    if (pool_entry == NULL ||
        pool_entry->owner_guest_handle != pipeline_entry->owner_guest_handle ||
        (st->x[1] != VK_PIPELINE_BIND_POINT_GRAPHICS &&
         st->x[1] != VK_PIPELINE_BIND_POINT_COMPUTE))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    fn((VkCommandBuffer)(uintptr_t)cb_value,
       (VkPipelineBindPoint)st->x[1],
       (VkPipeline)(uintptr_t)pipeline_value);
    st->x[0] = 0u;
    return APEX_GUEST_CPU_CALLOUT_RETURN;
}

static ApexGuestCpuCalloutAction callout_queue_submit(
    ApexAndroidVulkanBridge *b,A64CpuState *st,ApexGuestAddressSpace *sp) {
    enum { MAX_SUBMITS=16u, MAX_COMMANDS_PER_SUBMIT=64u };
    VkSubmitInfo guest_infos[MAX_SUBMITS],host_infos[MAX_SUBMITS];
    VkCommandBuffer host_commands[MAX_SUBMITS][MAX_COMMANDS_PER_SUBMIT];
    uint64_t queue_value=0u;
    uint32_t i,j,count=(uint32_t)st->x[1];
    ApexAndroidVulkanHandle *queue_entry;
    VkResult result;
    PFN_vkQueueSubmit fn=(PFN_vkQueueSubmit)
        resolve_host_function(b,b->instance,"vkQueueSubmit");
    if(!fn || count==0u || count>MAX_SUBMITS || st->x[2]==0u ||
       st->x[3]!=0u ||
       !host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_QUEUE,
                              st->x[0],&queue_value) ||
       !read_guest_bytes(sp,st->x[2],guest_infos,
                         (size_t)count*sizeof(guest_infos[0])))
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    queue_entry=find_guest_handle(b,APEX_ANDROID_VULKAN_HANDLE_QUEUE,st->x[0]);
    if(queue_entry==NULL || queue_entry->owner_guest_handle==0u)
        return APEX_GUEST_CPU_CALLOUT_ERROR;
    memset(host_infos,0,sizeof(host_infos));
    memset(host_commands,0,sizeof(host_commands));
    for(i=0u;i<count;++i){
        VkSubmitInfo *guest=&guest_infos[i],*host=&host_infos[i];
        if(guest->sType!=VK_STRUCTURE_TYPE_SUBMIT_INFO || guest->pNext!=NULL ||
           guest->waitSemaphoreCount!=0u || guest->pWaitSemaphores!=NULL ||
           guest->pWaitDstStageMask!=NULL || guest->signalSemaphoreCount!=0u ||
           guest->pSignalSemaphores!=NULL ||
           guest->commandBufferCount>MAX_COMMANDS_PER_SUBMIT ||
           (guest->commandBufferCount!=0u && guest->pCommandBuffers==NULL))
            return APEX_GUEST_CPU_CALLOUT_ERROR;
        *host=*guest; host->pNext=NULL;
        host->pWaitSemaphores=NULL; host->pWaitDstStageMask=NULL;
        host->pSignalSemaphores=NULL;
        if(guest->commandBufferCount!=0u){
            uint64_t guest_array=(uint64_t)(uintptr_t)guest->pCommandBuffers;
            uint64_t guest_commands[MAX_COMMANDS_PER_SUBMIT];
            if(!read_guest_bytes(sp,guest_array,guest_commands,
                 (size_t)guest->commandBufferCount*sizeof(guest_commands[0])))
                return APEX_GUEST_CPU_CALLOUT_ERROR;
            for(j=0u;j<guest->commandBufferCount;++j){
                uint64_t host_command=0u;
                ApexAndroidVulkanHandle *command_entry;
                ApexAndroidVulkanHandle *pool_entry;
                if(!host_handle_for_guest(b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,
                       guest_commands[j],&host_command))
                    return APEX_GUEST_CPU_CALLOUT_ERROR;
                command_entry=find_guest_handle(
                    b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER,guest_commands[j]);
                if(command_entry==NULL)
                    return APEX_GUEST_CPU_CALLOUT_ERROR;
                pool_entry=find_guest_handle(
                    b,APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL,
                    command_entry->owner_guest_handle);
                if(pool_entry==NULL ||
                   pool_entry->owner_guest_handle!=queue_entry->owner_guest_handle)
                    return APEX_GUEST_CPU_CALLOUT_ERROR;
                host_commands[i][j]=(VkCommandBuffer)(uintptr_t)host_command;
            }
            host->pCommandBuffers=host_commands[i];
        }else host->pCommandBuffers=NULL;
    }
    result=fn((VkQueue)(uintptr_t)queue_value,count,host_infos,VK_NULL_HANDLE);
    st->x[0]=(uint64_t)(int64_t)result;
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
        case APEX_VK_CALLOUT_ALLOCATE_MEMORY:
            return callout_allocate_memory(bridge, state, space);
        case APEX_VK_CALLOUT_FREE_MEMORY:
            return callout_free_memory(bridge, state);
        case APEX_VK_CALLOUT_MAP_MEMORY:
            return callout_map_memory(bridge, state, space);
        case APEX_VK_CALLOUT_UNMAP_MEMORY:
            return callout_unmap_memory(bridge, state);
        case APEX_VK_CALLOUT_FLUSH_MAPPED_MEMORY_RANGES:
            return callout_mapped_memory_ranges(bridge, state, space, 0);
        case APEX_VK_CALLOUT_INVALIDATE_MAPPED_MEMORY_RANGES:
            return callout_mapped_memory_ranges(bridge, state, space, 1);
        case APEX_VK_CALLOUT_CREATE_BUFFER: return callout_create_buffer(bridge,state,space);
        case APEX_VK_CALLOUT_DESTROY_BUFFER: return callout_destroy_buffer(bridge,state);
        case APEX_VK_CALLOUT_GET_BUFFER_MEMORY_REQUIREMENTS: return callout_get_buffer_memory_requirements(bridge,state,space);
        case APEX_VK_CALLOUT_BIND_BUFFER_MEMORY: return callout_bind_buffer_memory(bridge,state);
        case APEX_VK_CALLOUT_CREATE_IMAGE: return callout_create_image(bridge,state,space);
        case APEX_VK_CALLOUT_DESTROY_IMAGE: return callout_destroy_image(bridge,state);
        case APEX_VK_CALLOUT_GET_IMAGE_MEMORY_REQUIREMENTS: return callout_get_image_memory_requirements(bridge,state,space);
        case APEX_VK_CALLOUT_BIND_IMAGE_MEMORY: return callout_bind_image_memory(bridge,state);
        case APEX_VK_CALLOUT_CREATE_COMMAND_POOL: return callout_create_command_pool(bridge,state,space);
        case APEX_VK_CALLOUT_DESTROY_COMMAND_POOL: return callout_destroy_command_pool(bridge,state);
        case APEX_VK_CALLOUT_ALLOCATE_COMMAND_BUFFERS: return callout_allocate_command_buffers(bridge,state,space);
        case APEX_VK_CALLOUT_FREE_COMMAND_BUFFERS: return callout_free_command_buffers(bridge,state,space);
        case APEX_VK_CALLOUT_BEGIN_COMMAND_BUFFER: return callout_begin_command_buffer(bridge,state,space);
        case APEX_VK_CALLOUT_END_COMMAND_BUFFER: return callout_end_command_buffer(bridge,state);
        case APEX_VK_CALLOUT_RESET_COMMAND_BUFFER: return callout_reset_command_buffer(bridge,state);
        case APEX_VK_CALLOUT_CMD_DRAW: return callout_cmd_draw(bridge,state,0);
        case APEX_VK_CALLOUT_CMD_DRAW_INDEXED: return callout_cmd_draw(bridge,state,1);
        case APEX_VK_CALLOUT_CMD_SET_VIEWPORT: return callout_cmd_dynamic_state(bridge,state,space,0);
        case APEX_VK_CALLOUT_CMD_SET_SCISSOR: return callout_cmd_dynamic_state(bridge,state,space,1);
        case APEX_VK_CALLOUT_QUEUE_SUBMIT: return callout_queue_submit(bridge,state,space);
        case APEX_VK_CALLOUT_CREATE_SHADER_MODULE: return callout_create_shader_module(bridge,state,space);
        case APEX_VK_CALLOUT_DESTROY_SHADER_MODULE: return callout_destroy_shader_module(bridge,state);
        case APEX_VK_CALLOUT_CREATE_DESCRIPTOR_SET_LAYOUT: return callout_create_descriptor_set_layout(bridge,state,space);
        case APEX_VK_CALLOUT_DESTROY_DESCRIPTOR_SET_LAYOUT: return callout_destroy_descriptor_set_layout(bridge,state);
        case APEX_VK_CALLOUT_CREATE_PIPELINE_LAYOUT: return callout_create_pipeline_layout(bridge,state,space);
        case APEX_VK_CALLOUT_DESTROY_PIPELINE_LAYOUT: return callout_destroy_pipeline_layout(bridge,state);
        case APEX_VK_CALLOUT_CMD_BIND_PIPELINE: return callout_cmd_bind_pipeline(bridge,state);
        case APEX_VK_CALLOUT_CREATE_GRAPHICS_PIPELINES: return callout_create_graphics_pipelines(bridge,state,space);
        case APEX_VK_CALLOUT_DESTROY_PIPELINE: return callout_destroy_pipeline(bridge,state);
        case APEX_VK_CALLOUT_CREATE_RENDER_PASS: return callout_create_render_pass(bridge,state,space);
        case APEX_VK_CALLOUT_DESTROY_RENDER_PASS: return callout_destroy_render_pass(bridge,state);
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
