#include "android_vulkan_bridge.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEST_GUEST_BASE UINT64_C(0x10000)
#define TEST_CALLOUT_BASE UINT64_C(0x700000000000)
#define TEST_STOP_PC UINT64_C(0x20000)

static int g_create_called;
static int g_device_create_called;
static int g_allocate_memory_called;
static uint8_t g_vk_memory_bytes[1024];
static const VkDeviceMemory TEST_DEVICE_MEMORY =
    (VkDeviceMemory)(uintptr_t)UINT64_C(0x7777);
static const VkPhysicalDevice TEST_PHYSICAL_DEVICE = (VkPhysicalDevice)(uintptr_t)UINT64_C(0x4444);
static const VkDevice TEST_DEVICE = (VkDevice)(uintptr_t)UINT64_C(0x5555);
static const VkQueue TEST_QUEUE = (VkQueue)(uintptr_t)UINT64_C(0x6666);

static VkResult VKAPI_CALL fake_enumerate_instance_version(uint32_t *version) {
    if (version == NULL) return VK_ERROR_INITIALIZATION_FAILED;
    *version = VK_API_VERSION_1_3;
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL fake_create_instance(
    const VkInstanceCreateInfo *create_info,
    const VkAllocationCallbacks *allocator,
    VkInstance *instance) {
    if (create_info == NULL || instance == NULL || allocator != NULL ||
        create_info->sType != VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO ||
        create_info->pApplicationInfo == NULL ||
        strcmp(create_info->pApplicationInfo->pApplicationName,
               "APEX Vulkan Bridge Test") != 0 ||
        strcmp(create_info->pApplicationInfo->pEngineName,
               "APEX TransLayer") != 0)
        return VK_ERROR_INITIALIZATION_FAILED;
    g_create_called = 1;
    *instance = (VkInstance)(uintptr_t)UINT64_C(0x12345678);
    return VK_SUCCESS;
}

static void VKAPI_CALL fake_destroy_instance(
    VkInstance instance, const VkAllocationCallbacks *allocator) {
    assert(instance == (VkInstance)(uintptr_t)UINT64_C(0x12345678));
    assert(allocator == NULL);
}


static VkResult VKAPI_CALL fake_enumerate_physical_devices(
    VkInstance instance, uint32_t *count, VkPhysicalDevice *devices) {
    assert(instance == (VkInstance)(uintptr_t)UINT64_C(0x12345678));
    if (devices == NULL) { *count = 1u; return VK_SUCCESS; }
    if (*count == 0u) return VK_INCOMPLETE;
    devices[0] = TEST_PHYSICAL_DEVICE;
    *count = 1u;
    return VK_SUCCESS;
}

static void VKAPI_CALL fake_get_physical_device_properties(
    VkPhysicalDevice physical, VkPhysicalDeviceProperties *properties) {
    assert(physical == TEST_PHYSICAL_DEVICE);
    memset(properties, 0, sizeof(*properties));
    properties->apiVersion = VK_API_VERSION_1_3;
    properties->deviceName[0] = 'A';
}

static VkResult VKAPI_CALL fake_create_device(
    VkPhysicalDevice physical, const VkDeviceCreateInfo *info,
    const VkAllocationCallbacks *allocator, VkDevice *device) {
    assert(physical == TEST_PHYSICAL_DEVICE);
    assert(info != NULL && allocator == NULL);
    assert(info->sType == VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO);
    assert(info->queueCreateInfoCount == 1u);
    assert(info->pQueueCreateInfos[0].sType == VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO);
    assert(info->pQueueCreateInfos[0].queueFamilyIndex == 0u);
    assert(info->pQueueCreateInfos[0].queueCount == 1u);
    assert(info->pQueueCreateInfos[0].pQueuePriorities[0] == 1.0f);
    ++g_device_create_called;
    *device = TEST_DEVICE;
    return VK_SUCCESS;
}

static void VKAPI_CALL fake_destroy_device(
    VkDevice device, const VkAllocationCallbacks *allocator) {
    assert(device == TEST_DEVICE);
    assert(allocator == NULL);
}

static void VKAPI_CALL fake_get_device_queue(
    VkDevice device, uint32_t family, uint32_t index, VkQueue *queue) {
    assert(device == TEST_DEVICE && family == 0u && index == 0u);
    *queue = TEST_QUEUE;
}

static VkResult VKAPI_CALL fake_device_wait_idle(VkDevice device) {
    assert(device == TEST_DEVICE);
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL fake_queue_wait_idle(VkQueue queue) {
    assert(queue == TEST_QUEUE);
    return VK_SUCCESS;
}


static VkResult VKAPI_CALL fake_allocate_memory(
    VkDevice device, const VkMemoryAllocateInfo *info,
    const VkAllocationCallbacks *allocator, VkDeviceMemory *memory) {
    assert(device == TEST_DEVICE && allocator == NULL);
    assert(info != NULL && info->sType == VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    assert(info->allocationSize == sizeof(g_vk_memory_bytes));
    assert(info->memoryTypeIndex == 0u);
    ++g_allocate_memory_called;
    *memory = TEST_DEVICE_MEMORY;
    return VK_SUCCESS;
}

static void VKAPI_CALL fake_free_memory(
    VkDevice device, VkDeviceMemory memory,
    const VkAllocationCallbacks *allocator) {
    assert(device == TEST_DEVICE && memory == TEST_DEVICE_MEMORY);
    assert(allocator == NULL);
}

static VkResult VKAPI_CALL fake_map_memory(
    VkDevice device, VkDeviceMemory memory, VkDeviceSize offset,
    VkDeviceSize size, VkMemoryMapFlags flags, void **data) {
    assert(device == TEST_DEVICE && memory == TEST_DEVICE_MEMORY);
    assert(offset == 16u && size == 32u && flags == 0u);
    assert(data != NULL);
    *data = g_vk_memory_bytes + offset;
    return VK_SUCCESS;
}

static void VKAPI_CALL fake_unmap_memory(
    VkDevice device, VkDeviceMemory memory) {
    assert(device == TEST_DEVICE && memory == TEST_DEVICE_MEMORY);
}

static VkResult VKAPI_CALL fake_flush_mapped_memory_ranges(
    VkDevice device, uint32_t count, const VkMappedMemoryRange *ranges) {
    assert(device == TEST_DEVICE && count == 1u && ranges != NULL);
    assert(ranges[0].memory == TEST_DEVICE_MEMORY);
    assert(ranges[0].offset == 16u && ranges[0].size == 32u);
    return VK_SUCCESS;
}

static VkResult VKAPI_CALL fake_invalidate_mapped_memory_ranges(
    VkDevice device, uint32_t count, const VkMappedMemoryRange *ranges) {
    assert(device == TEST_DEVICE && count == 1u && ranges != NULL);
    assert(ranges[0].memory == TEST_DEVICE_MEMORY);
    assert(ranges[0].offset == 16u && ranges[0].size == 32u);
    return VK_SUCCESS;
}

static void run_callout6(
    ApexGuestCpuRunner *runner, uint64_t address, uint64_t x0,
    uint64_t x1, uint64_t x2, uint64_t x3, uint64_t x4, uint64_t x5) {
    ApexGuestCpuStatus status;
    runner->state.pc = address;
    runner->state.x[0] = x0;
    runner->state.x[1] = x1;
    runner->state.x[2] = x2;
    runner->state.x[3] = x3;
    runner->state.x[4] = x4;
    runner->state.x[5] = x5;
    runner->state.x[30] = TEST_STOP_PC;
    status = apex_guest_cpu_run(runner, 1u, NULL);
    assert(status == APEX_GUEST_CPU_HALTED);
}

static void run_callout4(
    ApexGuestCpuRunner *runner, uint64_t address, uint64_t x0,
    uint64_t x1, uint64_t x2, uint64_t x3) {
    ApexGuestCpuStatus status;
    runner->state.pc = address;
    runner->state.x[0] = x0;
    runner->state.x[1] = x1;
    runner->state.x[2] = x2;
    runner->state.x[3] = x3;
    runner->state.x[30] = TEST_STOP_PC;
    status = apex_guest_cpu_run(runner, 1u, NULL);
    assert(status == APEX_GUEST_CPU_HALTED);
}

static PFN_vkVoidFunction VKAPI_CALL fake_get_instance_proc_addr(
    VkInstance instance, const char *name) {
    (void)instance;
    if (strcmp(name, "vkEnumerateInstanceVersion") == 0)
        return (PFN_vkVoidFunction)fake_enumerate_instance_version;
    if (strcmp(name, "vkCreateInstance") == 0)
        return (PFN_vkVoidFunction)fake_create_instance;
    if (strcmp(name, "vkDestroyInstance") == 0)
        return (PFN_vkVoidFunction)fake_destroy_instance;
    if (strcmp(name, "vkEnumeratePhysicalDevices") == 0)
        return (PFN_vkVoidFunction)fake_enumerate_physical_devices;
    if (strcmp(name, "vkGetPhysicalDeviceProperties") == 0)
        return (PFN_vkVoidFunction)fake_get_physical_device_properties;
    if (strcmp(name, "vkCreateDevice") == 0)
        return (PFN_vkVoidFunction)fake_create_device;
    if (strcmp(name, "vkDestroyDevice") == 0)
        return (PFN_vkVoidFunction)fake_destroy_device;
    if (strcmp(name, "vkGetDeviceQueue") == 0)
        return (PFN_vkVoidFunction)fake_get_device_queue;
    if (strcmp(name, "vkDeviceWaitIdle") == 0)
        return (PFN_vkVoidFunction)fake_device_wait_idle;
    if (strcmp(name, "vkQueueWaitIdle") == 0)
        return (PFN_vkVoidFunction)fake_queue_wait_idle;
    if (strcmp(name, "vkAllocateMemory") == 0)
        return (PFN_vkVoidFunction)fake_allocate_memory;
    if (strcmp(name, "vkFreeMemory") == 0)
        return (PFN_vkVoidFunction)fake_free_memory;
    if (strcmp(name, "vkMapMemory") == 0)
        return (PFN_vkVoidFunction)fake_map_memory;
    if (strcmp(name, "vkUnmapMemory") == 0)
        return (PFN_vkVoidFunction)fake_unmap_memory;
    if (strcmp(name, "vkFlushMappedMemoryRanges") == 0)
        return (PFN_vkVoidFunction)fake_flush_mapped_memory_ranges;
    if (strcmp(name, "vkInvalidateMappedMemoryRanges") == 0)
        return (PFN_vkVoidFunction)fake_invalidate_mapped_memory_ranges;
    return NULL;
}

static void run_callout(
    ApexGuestCpuRunner *runner, uint64_t address, uint64_t x0,
    uint64_t x1, uint64_t x2) {
    ApexGuestCpuStatus status;
    runner->state.pc = address;
    runner->state.x[0] = x0;
    runner->state.x[1] = x1;
    runner->state.x[2] = x2;
    runner->state.x[30] = TEST_STOP_PC;
    status = apex_guest_cpu_run(runner, 1u, NULL);
    assert(status == APEX_GUEST_CPU_HALTED);
}

int main(void) {
    uint8_t guest_memory[4096];
    ApexGuestAddressSpace space;
    ApexGuestCpuRunner runner;
    ApexAndroidLinker linker;
    ApexAndroidVulkanBridge bridge;
    A64CpuState initial_state;
    const uint64_t app_info_address = TEST_GUEST_BASE + 0x100u;
    const uint64_t create_info_address = TEST_GUEST_BASE + 0x200u;
    const uint64_t app_name_address = TEST_GUEST_BASE + 0x300u;
    const uint64_t engine_name_address = TEST_GUEST_BASE + 0x340u;
    const uint64_t output_handle_address = TEST_GUEST_BASE + 0x400u;
    const uint64_t version_address = TEST_GUEST_BASE + 0x500u;
    const char function_name[] = "vkCreateInstance";
    VkApplicationInfo app_info;
    VkInstanceCreateInfo create_info;
    VkInstance instance = VK_NULL_HANDLE;
    uint32_t version = 0u;
    uint32_t physical_count = 1u;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties physical_properties;
    const uint64_t physical_count_address = TEST_GUEST_BASE + 0x600u;
    const uint64_t physical_array_address = TEST_GUEST_BASE + 0x620u;
    const uint64_t physical_properties_address = TEST_GUEST_BASE + 0x700u;
    const uint64_t queue_priority_address = TEST_GUEST_BASE + 0x800u;
    const uint64_t queue_info_address = TEST_GUEST_BASE + 0x820u;
    const uint64_t device_info_address = TEST_GUEST_BASE + 0x900u;
    const uint64_t device_output_address = TEST_GUEST_BASE + 0xA00u;
    const uint64_t queue_output_address = TEST_GUEST_BASE + 0xA20u;
    const uint64_t device_wait_name_address = TEST_GUEST_BASE + 0xA40u;
    const char device_wait_name[] = "vkDeviceWaitIdle";
    float queue_priority = 1.0f;
    VkDeviceQueueCreateInfo queue_info;
    VkDeviceCreateInfo device_info;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    const uint64_t memory_info_address = TEST_GUEST_BASE + 0xB00u;
    const uint64_t memory_output_address = TEST_GUEST_BASE + 0xB20u;
    const uint64_t map_output_address = TEST_GUEST_BASE + 0xB40u;
    const uint64_t range_array_address = TEST_GUEST_BASE + 0xB80u;
    VkMemoryAllocateInfo memory_info;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkMappedMemoryRange mapped_range;
    uint64_t mapped_guest_pointer = 0u;
    const uint8_t changed_bytes[4] = {0xA1u, 0xB2u, 0xC3u, 0xD4u};

    memset(guest_memory, 0, sizeof(guest_memory));
    memset(&initial_state, 0, sizeof(initial_state));
    memset(&bridge, 0, sizeof(bridge));
    apex_guest_address_space_init(&space);
    assert(apex_guest_address_space_map(
        &space, TEST_GUEST_BASE, sizeof(guest_memory), guest_memory,
        APEX_GUEST_MEM_READ | APEX_GUEST_MEM_WRITE |
        APEX_GUEST_MEM_EXEC) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_cpu_runner_init(
        &runner, &space, &initial_state, TEST_STOP_PC) == APEX_GUEST_CPU_OK);
    apex_android_linker_reset(&linker);

    assert(apex_android_vulkan_bridge_init(
        &bridge, &runner, &linker, TEST_CALLOUT_BASE,
        fake_get_instance_proc_addr) == APEX_ANDROID_VULKAN_OK);
    assert(runner.callout_count == APEX_ANDROID_VULKAN_CALLOUT_COUNT);
    assert(linker.callout_count == APEX_ANDROID_VULKAN_CALLOUT_COUNT);

    assert(apex_guest_address_space_write(
        &space, TEST_GUEST_BASE + 0x40u, function_name,
        sizeof(function_name)) == APEX_GUEST_MEMORY_OK);
    run_callout(&runner, bridge.guest_addresses[0], 0u,
                TEST_GUEST_BASE + 0x40u, 0u);
    assert(runner.state.x[0] == bridge.guest_addresses[3]);

    run_callout(&runner, bridge.guest_addresses[1], version_address, 0u, 0u);
    assert(apex_guest_address_space_read(
        &space, version_address, &version, sizeof(version)) ==
        APEX_GUEST_MEMORY_OK);
    assert(version == VK_API_VERSION_1_3);

    memset(&app_info, 0, sizeof(app_info));
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName =
        (const char *)(uintptr_t)app_name_address;
    app_info.applicationVersion = 1u;
    app_info.pEngineName =
        (const char *)(uintptr_t)engine_name_address;
    app_info.engineVersion = 1u;
    app_info.apiVersion = VK_API_VERSION_1_0;

    memset(&create_info, 0, sizeof(create_info));
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create_info.pApplicationInfo =
        (const VkApplicationInfo *)(uintptr_t)app_info_address;

    assert(apex_guest_address_space_write(
        &space, app_info_address, &app_info, sizeof(app_info)) ==
        APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_write(
        &space, create_info_address, &create_info, sizeof(create_info)) ==
        APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_write(
        &space, app_name_address, "APEX Vulkan Bridge Test",
        sizeof("APEX Vulkan Bridge Test")) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_write(
        &space, engine_name_address, "APEX TransLayer",
        sizeof("APEX TransLayer")) == APEX_GUEST_MEMORY_OK);

    g_create_called = 0;
    run_callout(&runner, bridge.guest_addresses[3], create_info_address,
                0u, output_handle_address);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(g_create_called == 1);
    assert(apex_guest_address_space_read(
        &space, output_handle_address, &instance, sizeof(instance)) ==
        APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)instance != UINT64_C(0x12345678));


    /* Physical-device discovery writes handles through bounded guest memory. */
    assert(apex_guest_address_space_write(
        &space, physical_count_address, &physical_count,
        sizeof(physical_count)) == APEX_GUEST_MEMORY_OK);
    run_callout4(&runner, bridge.guest_addresses[5],
        (uint64_t)(uintptr_t)instance, physical_count_address,
        physical_array_address, 0u);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(apex_guest_address_space_read(
        &space, physical_array_address, &physical, sizeof(physical)) ==
        APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)physical !=
           (uint64_t)(uintptr_t)TEST_PHYSICAL_DEVICE);

    memset(&physical_properties, 0, sizeof(physical_properties));
    run_callout4(&runner, bridge.guest_addresses[6],
        (uint64_t)(uintptr_t)physical, physical_properties_address, 0u, 0u);
    assert(apex_guest_address_space_read(
        &space, physical_properties_address, &physical_properties,
        sizeof(physical_properties)) == APEX_GUEST_MEMORY_OK);
    assert(physical_properties.apiVersion == VK_API_VERSION_1_3);
    assert(physical_properties.deviceName[0] == 'A');

    /* Device creation deep-copies queue structures and their priorities. */
    memset(&queue_info, 0, sizeof(queue_info));
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = 0u;
    queue_info.queueCount = 1u;
    queue_info.pQueuePriorities =
        (const float *)(uintptr_t)queue_priority_address;
    memset(&device_info, 0, sizeof(device_info));
    device_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    device_info.queueCreateInfoCount = 1u;
    device_info.pQueueCreateInfos =
        (const VkDeviceQueueCreateInfo *)(uintptr_t)queue_info_address;
    assert(apex_guest_address_space_write(
        &space, queue_priority_address, &queue_priority,
        sizeof(queue_priority)) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_write(
        &space, queue_info_address, &queue_info, sizeof(queue_info)) ==
        APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_write(
        &space, device_info_address, &device_info, sizeof(device_info)) ==
        APEX_GUEST_MEMORY_OK);
    g_device_create_called = 0;
    run_callout4(&runner, bridge.guest_addresses[11],
        (uint64_t)(uintptr_t)physical, device_info_address,
        0u, device_output_address);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(g_device_create_called == 1);
    assert(apex_guest_address_space_read(
        &space, device_output_address, &device, sizeof(device)) ==
        APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)device != (uint64_t)(uintptr_t)TEST_DEVICE);

    run_callout4(&runner, bridge.guest_addresses[13],
        (uint64_t)(uintptr_t)device, 0u, 0u, queue_output_address);
    assert(apex_guest_address_space_read(
        &space, queue_output_address, &queue, sizeof(queue)) ==
        APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)queue != (uint64_t)(uintptr_t)TEST_QUEUE);
    run_callout(&runner, bridge.guest_addresses[14],
        (uint64_t)(uintptr_t)device, 0u, 0u);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    run_callout(&runner, bridge.guest_addresses[15],
        (uint64_t)(uintptr_t)queue, 0u, 0u);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);

    /* A mapped host allocation appears as a safe synthetic guest address. */
    memset(&memory_info, 0, sizeof(memory_info));
    memory_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    memory_info.allocationSize = sizeof(g_vk_memory_bytes);
    memory_info.memoryTypeIndex = 0u;
    assert(apex_guest_address_space_write(
        &space, memory_info_address, &memory_info, sizeof(memory_info)) ==
        APEX_GUEST_MEMORY_OK);
    g_allocate_memory_called = 0;
    run_callout4(&runner, bridge.guest_addresses[17],
        (uint64_t)(uintptr_t)device, memory_info_address,
        0u, memory_output_address);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(g_allocate_memory_called == 1);
    assert(apex_guest_address_space_read(
        &space, memory_output_address, &memory, sizeof(memory)) ==
        APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)memory !=
           (uint64_t)(uintptr_t)TEST_DEVICE_MEMORY);

    run_callout6(&runner, bridge.guest_addresses[19],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)memory,
        16u, 32u, 0u, map_output_address);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(apex_guest_address_space_read(
        &space, map_output_address, &mapped_guest_pointer,
        sizeof(mapped_guest_pointer)) == APEX_GUEST_MEMORY_OK);
    assert(mapped_guest_pointer != 0u);
    assert(apex_guest_address_space_write(
        &space, mapped_guest_pointer + 3u, changed_bytes,
        sizeof(changed_bytes)) == APEX_GUEST_MEMORY_OK);
    assert(memcmp(g_vk_memory_bytes + 19u, changed_bytes,
                  sizeof(changed_bytes)) == 0);

    memset(&mapped_range, 0, sizeof(mapped_range));
    mapped_range.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
    mapped_range.memory = memory;
    mapped_range.offset = 16u;
    mapped_range.size = 32u;
    assert(apex_guest_address_space_write(
        &space, range_array_address, &mapped_range,
        sizeof(mapped_range)) == APEX_GUEST_MEMORY_OK);
    run_callout4(&runner, bridge.guest_addresses[21],
        (uint64_t)(uintptr_t)device, 1u, range_array_address, 0u);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    run_callout4(&runner, bridge.guest_addresses[22],
        (uint64_t)(uintptr_t)device, 1u, range_array_address, 0u);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);

    run_callout4(&runner, bridge.guest_addresses[20],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)memory,
        0u, 0u);
    assert(apex_guest_address_space_check(
        &space, mapped_guest_pointer, 1u, APEX_GUEST_MEM_READ) ==
        APEX_GUEST_MEMORY_ERR_NOT_FOUND);
    run_callout4(&runner, bridge.guest_addresses[18],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)memory,
        0u, 0u);

    assert(apex_guest_address_space_write(
        &space, device_wait_name_address, device_wait_name,
        sizeof(device_wait_name)) == APEX_GUEST_MEMORY_OK);
    run_callout(&runner, bridge.guest_addresses[16],
        (uint64_t)(uintptr_t)device, device_wait_name_address, 0u);
    assert(runner.state.x[0] == bridge.guest_addresses[14]);

    run_callout(&runner, bridge.guest_addresses[12],
        (uint64_t)(uintptr_t)device, 0u, 0u);

    run_callout(&runner, bridge.guest_addresses[4],
                (uint64_t)(uintptr_t)instance, 0u, 0u);

    apex_guest_cpu_runner_destroy(&runner);
    puts("Android Vulkan guest bootstrap bridge: all tests passed");
    return 0;
}
