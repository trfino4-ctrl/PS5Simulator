#ifndef APEX_ANDROID_VULKAN_BRIDGE_H
#define APEX_ANDROID_VULKAN_BRIDGE_H

#include "android_linker.h"
#include "guest_cpu.h"

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APEX_ANDROID_VULKAN_MAX_NAME 256u
#define APEX_ANDROID_VULKAN_MAX_NAME_LIST 64u
#define APEX_ANDROID_VULKAN_CALLOUT_COUNT 54u
#define APEX_ANDROID_VULKAN_MAX_HANDLES 256u
#define APEX_ANDROID_VULKAN_CALLOUT_STRIDE UINT64_C(0x10)

typedef enum {
    APEX_ANDROID_VULKAN_OK = 0,
    APEX_ANDROID_VULKAN_ERR_ARGUMENT = -1700,
    APEX_ANDROID_VULKAN_ERR_LIMIT = -1701,
    APEX_ANDROID_VULKAN_ERR_ADDRESS = -1702,
    APEX_ANDROID_VULKAN_ERR_LINKER = -1703,
    APEX_ANDROID_VULKAN_ERR_GUEST_MEMORY = -1704,
    APEX_ANDROID_VULKAN_ERR_UNSUPPORTED = -1705
} ApexAndroidVulkanStatus;

struct ApexAndroidVulkanBridge;

typedef enum {
    APEX_ANDROID_VULKAN_HANDLE_INSTANCE = 1,
    APEX_ANDROID_VULKAN_HANDLE_PHYSICAL_DEVICE = 2,
    APEX_ANDROID_VULKAN_HANDLE_DEVICE = 3,
    APEX_ANDROID_VULKAN_HANDLE_QUEUE = 4,
    APEX_ANDROID_VULKAN_HANDLE_DEVICE_MEMORY = 5,
    APEX_ANDROID_VULKAN_HANDLE_BUFFER = 6,
    APEX_ANDROID_VULKAN_HANDLE_IMAGE = 7,
    APEX_ANDROID_VULKAN_HANDLE_COMMAND_POOL = 8,
    APEX_ANDROID_VULKAN_HANDLE_COMMAND_BUFFER = 9,
    APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE = 10,
    APEX_ANDROID_VULKAN_HANDLE_DESCRIPTOR_SET_LAYOUT = 11,
    APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT = 12,
    APEX_ANDROID_VULKAN_HANDLE_PIPELINE = 13,
    APEX_ANDROID_VULKAN_HANDLE_RENDER_PASS = 14
} ApexAndroidVulkanHandleKind;

typedef struct {
    uint64_t guest_handle;
    uint64_t host_handle;
    uint64_t owner_guest_handle;
    uint64_t allocation_size;
    uint64_t mapped_guest_base;
    uint64_t mapped_size;
    uint8_t kind;
    uint8_t active;
} ApexAndroidVulkanHandle;

typedef struct {
    struct ApexAndroidVulkanBridge *bridge;
    uint32_t callout_id;
} ApexAndroidVulkanCalloutContext;

/*
 * Initial guest Vulkan bootstrap bridge. Guest function pointers are synthetic
 * AArch64 callout addresses; they are never host pointers. The bridge copies
 * guest structures into host-owned storage and rejects non-null pNext chains
 * and custom allocation callbacks until those ABI paths are implemented.
 *
 * The supported guest surface currently includes instance/device discovery,
 * device memory, buffers/images, command pools/buffers, basic draw and dynamic
 * state commands, queue submission, shader modules, descriptor-set layouts,
 * pipeline layouts, graphics pipelines, and render passes. Unsupported pNext chains and custom allocation
 * callbacks are rejected; this is not yet a complete Vulkan implementation.
 */
typedef struct ApexAndroidVulkanBridge {
    ApexGuestCpuRunner *runner;
    ApexAndroidLinker *linker;
    PFN_vkGetInstanceProcAddr host_get_instance_proc_addr;
    VkInstance instance;
    uint64_t guest_instance_handle;
    uint64_t next_guest_handle;
    uint64_t next_guest_memory_address;
    ApexAndroidVulkanHandle handles[APEX_ANDROID_VULKAN_MAX_HANDLES];
    uint64_t guest_address_base;
    uint64_t guest_addresses[APEX_ANDROID_VULKAN_CALLOUT_COUNT];
    ApexAndroidVulkanCalloutContext contexts[APEX_ANDROID_VULKAN_CALLOUT_COUNT];
    uint8_t initialized;
} ApexAndroidVulkanBridge;

ApexAndroidVulkanStatus apex_android_vulkan_bridge_init(
    ApexAndroidVulkanBridge *bridge,
    ApexGuestCpuRunner *runner,
    ApexAndroidLinker *linker,
    uint64_t guest_address_base,
    PFN_vkGetInstanceProcAddr host_get_instance_proc_addr);

uint64_t apex_android_vulkan_bridge_get_proc_address(
    const ApexAndroidVulkanBridge *bridge, const char *name);

const char *apex_android_vulkan_status_string(ApexAndroidVulkanStatus status);

#ifdef __cplusplus
}
#endif

#endif
