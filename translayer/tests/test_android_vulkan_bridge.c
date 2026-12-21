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
static int g_create_buffer_called;
static int g_create_image_called;
static int g_create_command_pool_called;
static int g_allocate_command_buffers_called;
static int g_begin_command_buffer_called;
static int g_cmd_draw_called;
static int g_cmd_draw_indexed_called;
static int g_cmd_viewport_called;
static int g_cmd_scissor_called;
static int g_cmd_bind_pipeline_called;
static const VkPipeline TEST_PIPELINE = (VkPipeline)(uintptr_t)UINT64_C(0xDADA);
static const VkRenderPass TEST_RENDER_PASS = (VkRenderPass)(uintptr_t)UINT64_C(0xE0E0);
static int g_queue_submit_called;
static int g_shader_module_created;
static int g_descriptor_layout_created;
static int g_pipeline_layout_created;
static int g_render_pass_created;
static int g_render_pass_destroyed;
static uint64_t g_test_render_guest_handle;
static const VkShaderModule TEST_SHADER_MODULE = (VkShaderModule)(uintptr_t)UINT64_C(0xABCD);
static const VkDescriptorSetLayout TEST_DESCRIPTOR_LAYOUT = (VkDescriptorSetLayout)(uintptr_t)UINT64_C(0xBCDE);
static const VkPipelineLayout TEST_PIPELINE_LAYOUT = (VkPipelineLayout)(uintptr_t)UINT64_C(0xCDEF);
static const VkCommandPool TEST_COMMAND_POOL =
    (VkCommandPool)(uintptr_t)UINT64_C(0xAAAA);
static const VkCommandBuffer TEST_COMMAND_BUFFER =
    (VkCommandBuffer)(uintptr_t)UINT64_C(0xBBBB);
static const VkBuffer TEST_BUFFER = (VkBuffer)(uintptr_t)UINT64_C(0x8888);
static const VkImage TEST_IMAGE = (VkImage)(uintptr_t)UINT64_C(0x9999);
static int g_allocate_memory_called;
static uint8_t g_vk_memory_bytes[32768];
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



static VkResult VKAPI_CALL fake_create_graphics_pipelines(
    VkDevice d, VkPipelineCache cache, uint32_t count,
    const VkGraphicsPipelineCreateInfo *infos,
    const VkAllocationCallbacks *allocator, VkPipeline *out) {
    assert(d==TEST_DEVICE && cache==VK_NULL_HANDLE && count==1u && allocator==NULL);
    assert(infos && infos[0].sType==VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    assert(infos[0].stageCount==1u && infos[0].pStages);
    assert(infos[0].pStages[0].stage==VK_SHADER_STAGE_VERTEX_BIT);
    assert(infos[0].pStages[0].module==TEST_SHADER_MODULE);
    assert(strcmp(infos[0].pStages[0].pName,"main")==0);
    assert(infos[0].pStages[0].pSpecializationInfo != NULL);
    assert(infos[0].pStages[0].pSpecializationInfo->mapEntryCount == 1u);
    assert(infos[0].pStages[0].pSpecializationInfo->pMapEntries[0].constantID == 3u);
    { uint32_t value=0u; memcpy(&value,infos[0].pStages[0].pSpecializationInfo->pData,sizeof(value)); assert(value==42u); }
    assert(infos[0].layout==TEST_PIPELINE_LAYOUT);
    assert(infos[0].renderPass==TEST_RENDER_PASS);
    assert(infos[0].pVertexInputState && infos[0].pVertexInputState->vertexBindingDescriptionCount==1u);
    assert(infos[0].pVertexInputState->pVertexBindingDescriptions[0].stride==16u);
    assert(infos[0].pVertexInputState->vertexAttributeDescriptionCount==1u);
    assert(infos[0].pViewportState && infos[0].pViewportState->viewportCount==1u);
    assert(infos[0].pViewportState->pViewports[0].width==640.0f);
    assert(infos[0].pViewportState->scissorCount==1u);
    assert(infos[0].pMultisampleState && infos[0].pMultisampleState->pSampleMask[0]==1u);
    assert(infos[0].pColorBlendState && infos[0].pColorBlendState->attachmentCount==1u);
    assert(infos[0].pColorBlendState->pAttachments[0].blendEnable==VK_TRUE);
    assert(infos[0].pDynamicState && infos[0].pDynamicState->dynamicStateCount==1u);
    assert(infos[0].pDynamicState->pDynamicStates[0]==VK_DYNAMIC_STATE_VIEWPORT);
    *out=TEST_PIPELINE; return VK_SUCCESS;
}
static void VKAPI_CALL fake_destroy_pipeline(
    VkDevice d,VkPipeline p,const VkAllocationCallbacks *a) {
    assert(d==TEST_DEVICE && p==TEST_PIPELINE && a==NULL);
}

static VkResult VKAPI_CALL fake_create_render_pass(
    VkDevice d, const VkRenderPassCreateInfo *i,
    const VkAllocationCallbacks *a, VkRenderPass *out) {
    assert(d == TEST_DEVICE && a == NULL && i != NULL);
    assert(i->sType == VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO);
    assert(i->attachmentCount == 5u && i->pAttachments != NULL);
    assert(i->pAttachments[0].format == VK_FORMAT_R8G8B8A8_UNORM);
    assert(i->subpassCount == 1u && i->pSubpasses != NULL);
    assert(i->pSubpasses[0].pipelineBindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS);
    assert(i->pSubpasses[0].inputAttachmentCount == 1u);
    assert(i->pSubpasses[0].pInputAttachments[0].attachment == 1u);
    assert(i->pSubpasses[0].colorAttachmentCount == 1u);
    assert(i->pSubpasses[0].pColorAttachments[0].attachment == 0u);
    assert(i->pSubpasses[0].pResolveAttachments[0].attachment == 2u);
    assert(i->pSubpasses[0].pDepthStencilAttachment->attachment == 3u);
    assert(i->pSubpasses[0].preserveAttachmentCount == 1u);
    assert(i->pSubpasses[0].pPreserveAttachments[0] == 4u);
    assert(i->dependencyCount == 1u && i->pDependencies != NULL);
    ++g_render_pass_created; *out = TEST_RENDER_PASS; return VK_SUCCESS;
}
static void VKAPI_CALL fake_destroy_render_pass(
    VkDevice d, VkRenderPass p, const VkAllocationCallbacks *a) {
    assert(d == TEST_DEVICE && p == TEST_RENDER_PASS && a == NULL);
    ++g_render_pass_destroyed;
}

static VkResult VKAPI_CALL fake_create_shader_module(
    VkDevice d, const VkShaderModuleCreateInfo *i,
    const VkAllocationCallbacks *a, VkShaderModule *out) {
    assert(d == TEST_DEVICE && a == NULL && i != NULL);
    assert(i->sType == VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    assert(i->codeSize == 4u && i->pCode != NULL);
    assert(((const uint32_t *)i->pCode)[0] == UINT32_C(0x07230203));
    ++g_shader_module_created; *out = TEST_SHADER_MODULE; return VK_SUCCESS;
}
static void VKAPI_CALL fake_destroy_shader_module(
    VkDevice d, VkShaderModule m, const VkAllocationCallbacks *a) {
    assert(d == TEST_DEVICE && m == TEST_SHADER_MODULE && a == NULL);
}
static VkResult VKAPI_CALL fake_create_descriptor_set_layout(
    VkDevice d, const VkDescriptorSetLayoutCreateInfo *i,
    const VkAllocationCallbacks *a, VkDescriptorSetLayout *out) {
    assert(d == TEST_DEVICE && a == NULL && i != NULL);
    assert(i->sType == VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    assert(i->bindingCount == 1u && i->pBindings != NULL);
    assert(i->pBindings[0].binding == 0u &&
           i->pBindings[0].descriptorType == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER &&
           i->pBindings[0].descriptorCount == 1u &&
           i->pBindings[0].pImmutableSamplers == NULL);
    ++g_descriptor_layout_created; *out = TEST_DESCRIPTOR_LAYOUT; return VK_SUCCESS;
}
static void VKAPI_CALL fake_destroy_descriptor_set_layout(
    VkDevice d, VkDescriptorSetLayout l, const VkAllocationCallbacks *a) {
    assert(d == TEST_DEVICE && l == TEST_DESCRIPTOR_LAYOUT && a == NULL);
}
static VkResult VKAPI_CALL fake_create_pipeline_layout(
    VkDevice d, const VkPipelineLayoutCreateInfo *i,
    const VkAllocationCallbacks *a, VkPipelineLayout *out) {
    assert(d == TEST_DEVICE && a == NULL && i != NULL);
    assert(i->sType == VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    assert(i->setLayoutCount == 1u && i->pSetLayouts != NULL);
    assert(i->pSetLayouts[0] == TEST_DESCRIPTOR_LAYOUT);
    assert(i->pushConstantRangeCount == 0u);
    ++g_pipeline_layout_created; *out = TEST_PIPELINE_LAYOUT; return VK_SUCCESS;
}
static void VKAPI_CALL fake_destroy_pipeline_layout(
    VkDevice d, VkPipelineLayout l, const VkAllocationCallbacks *a) {
    assert(d == TEST_DEVICE && l == TEST_PIPELINE_LAYOUT && a == NULL);
}

static VkResult VKAPI_CALL fake_create_buffer(VkDevice d,const VkBufferCreateInfo *i,
 const VkAllocationCallbacks *a,VkBuffer *b){
 assert(d==TEST_DEVICE&&a==NULL&&i&&i->sType==VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
 assert(i->size==4096u&&i->usage==VK_BUFFER_USAGE_VERTEX_BUFFER_BIT&&i->queueFamilyIndexCount==0u);
 ++g_create_buffer_called;*b=TEST_BUFFER;return VK_SUCCESS;}
static void VKAPI_CALL fake_destroy_buffer(VkDevice d,VkBuffer b,const VkAllocationCallbacks *a){
 assert(d==TEST_DEVICE&&b==TEST_BUFFER&&a==NULL);}
static void VKAPI_CALL fake_get_buffer_memory_requirements(VkDevice d,VkBuffer b,VkMemoryRequirements *r){
 assert(d==TEST_DEVICE&&b==TEST_BUFFER);r->size=4096u;r->alignment=256u;r->memoryTypeBits=1u;}
static VkResult VKAPI_CALL fake_bind_buffer_memory(VkDevice d,VkBuffer b,VkDeviceMemory m,VkDeviceSize o){
 assert(d==TEST_DEVICE&&b==TEST_BUFFER&&m==TEST_DEVICE_MEMORY&&o==256u);return VK_SUCCESS;}
static VkResult VKAPI_CALL fake_create_image(VkDevice d,const VkImageCreateInfo *i,
 const VkAllocationCallbacks *a,VkImage *out){
 assert(d==TEST_DEVICE&&a==NULL&&i&&i->sType==VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
 assert(i->imageType==VK_IMAGE_TYPE_2D&&i->extent.width==64u&&i->extent.height==64u&&i->queueFamilyIndexCount==0u);
 ++g_create_image_called;*out=TEST_IMAGE;return VK_SUCCESS;}
static void VKAPI_CALL fake_destroy_image(VkDevice d,VkImage i,const VkAllocationCallbacks *a){
 assert(d==TEST_DEVICE&&i==TEST_IMAGE&&a==NULL);}
static void VKAPI_CALL fake_get_image_memory_requirements(VkDevice d,VkImage i,VkMemoryRequirements *r){
 assert(d==TEST_DEVICE&&i==TEST_IMAGE);r->size=16384u;r->alignment=4096u;r->memoryTypeBits=1u;}
static VkResult VKAPI_CALL fake_bind_image_memory(VkDevice d,VkImage i,VkDeviceMemory m,VkDeviceSize o){
 assert(d==TEST_DEVICE&&i==TEST_IMAGE&&m==TEST_DEVICE_MEMORY&&o==0u);return VK_SUCCESS;}


static VkResult VKAPI_CALL fake_create_command_pool(
    VkDevice d,const VkCommandPoolCreateInfo *i,const VkAllocationCallbacks *a,
    VkCommandPool *p){
    assert(d==TEST_DEVICE&&a==NULL&&i&&i->sType==VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    assert(i->queueFamilyIndex==0u&&(i->flags&VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT)!=0u);
    ++g_create_command_pool_called;*p=TEST_COMMAND_POOL;return VK_SUCCESS;}
static void VKAPI_CALL fake_destroy_command_pool(
    VkDevice d,VkCommandPool p,const VkAllocationCallbacks *a){
    assert(d==TEST_DEVICE&&p==TEST_COMMAND_POOL&&a==NULL);}
static VkResult VKAPI_CALL fake_allocate_command_buffers(
    VkDevice d,const VkCommandBufferAllocateInfo *i,VkCommandBuffer *out){
    assert(d==TEST_DEVICE&&i&&i->sType==VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    assert(i->commandPool==TEST_COMMAND_POOL&&i->commandBufferCount==1u&&i->level==VK_COMMAND_BUFFER_LEVEL_PRIMARY);
    ++g_allocate_command_buffers_called;out[0]=TEST_COMMAND_BUFFER;return VK_SUCCESS;}
static void VKAPI_CALL fake_free_command_buffers(
    VkDevice d,VkCommandPool p,uint32_t n,const VkCommandBuffer *b){
    assert(d==TEST_DEVICE&&p==TEST_COMMAND_POOL&&n==1u&&b[0]==TEST_COMMAND_BUFFER);}
static VkResult VKAPI_CALL fake_begin_command_buffer(
    VkCommandBuffer b,const VkCommandBufferBeginInfo *i){
    assert(b==TEST_COMMAND_BUFFER&&i&&i->sType==VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    assert(i->pNext==NULL&&i->pInheritanceInfo==NULL);++g_begin_command_buffer_called;return VK_SUCCESS;}
static VkResult VKAPI_CALL fake_end_command_buffer(VkCommandBuffer b){
    assert(b==TEST_COMMAND_BUFFER);return VK_SUCCESS;}
static VkResult VKAPI_CALL fake_reset_command_buffer(VkCommandBuffer b,VkCommandBufferResetFlags f){
    assert(b==TEST_COMMAND_BUFFER&&f==0u);return VK_SUCCESS;}


static void VKAPI_CALL fake_cmd_draw(
    VkCommandBuffer command,uint32_t vertex_count,uint32_t instance_count,
    uint32_t first_vertex,uint32_t first_instance){
    assert(command==TEST_COMMAND_BUFFER&&vertex_count==3u&&instance_count==1u);
    assert(first_vertex==0u&&first_instance==0u);++g_cmd_draw_called;}
static void VKAPI_CALL fake_cmd_draw_indexed(
    VkCommandBuffer command,uint32_t index_count,uint32_t instance_count,
    uint32_t first_index,int32_t vertex_offset,uint32_t first_instance){
    assert(command==TEST_COMMAND_BUFFER&&index_count==6u&&instance_count==1u);
    assert(first_index==0u&&vertex_offset==-2&&first_instance==0u);
    ++g_cmd_draw_indexed_called;}
static void VKAPI_CALL fake_cmd_set_viewport(
    VkCommandBuffer command,uint32_t first,uint32_t count,const VkViewport *viewports){
    assert(command==TEST_COMMAND_BUFFER&&first==0u&&count==1u&&viewports);
    assert(viewports[0].width==64.0f&&viewports[0].height==64.0f);
    ++g_cmd_viewport_called;}
static void VKAPI_CALL fake_cmd_set_scissor(
    VkCommandBuffer command,uint32_t first,uint32_t count,const VkRect2D *rects){
    assert(command==TEST_COMMAND_BUFFER&&first==0u&&count==1u&&rects);
    assert(rects[0].extent.width==64u&&rects[0].extent.height==64u);
    ++g_cmd_scissor_called;}
static void VKAPI_CALL fake_cmd_bind_pipeline(
    VkCommandBuffer command, VkPipelineBindPoint bind_point, VkPipeline pipeline) {
    assert(command == TEST_COMMAND_BUFFER);
    assert(bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS);
    assert(pipeline == TEST_PIPELINE);
    ++g_cmd_bind_pipeline_called;
}

static VkResult VKAPI_CALL fake_queue_submit(
    VkQueue queue,uint32_t count,const VkSubmitInfo *submits,VkFence fence){
    assert(queue==TEST_QUEUE&&count==1u&&submits&&fence==VK_NULL_HANDLE);
    assert(submits[0].sType==VK_STRUCTURE_TYPE_SUBMIT_INFO);
    assert(submits[0].waitSemaphoreCount==0u&&submits[0].signalSemaphoreCount==0u);
    assert(submits[0].commandBufferCount==1u);
    assert(submits[0].pCommandBuffers[0]==TEST_COMMAND_BUFFER);
    ++g_queue_submit_called;return VK_SUCCESS;}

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
    if (strcmp(name, "vkCreateBuffer") == 0) return (PFN_vkVoidFunction)fake_create_buffer;
    if (strcmp(name, "vkDestroyBuffer") == 0) return (PFN_vkVoidFunction)fake_destroy_buffer;
    if (strcmp(name, "vkGetBufferMemoryRequirements") == 0) return (PFN_vkVoidFunction)fake_get_buffer_memory_requirements;
    if (strcmp(name, "vkBindBufferMemory") == 0) return (PFN_vkVoidFunction)fake_bind_buffer_memory;
    if (strcmp(name, "vkCreateImage") == 0) return (PFN_vkVoidFunction)fake_create_image;
    if (strcmp(name, "vkDestroyImage") == 0) return (PFN_vkVoidFunction)fake_destroy_image;
    if (strcmp(name, "vkGetImageMemoryRequirements") == 0) return (PFN_vkVoidFunction)fake_get_image_memory_requirements;
    if (strcmp(name, "vkBindImageMemory") == 0) return (PFN_vkVoidFunction)fake_bind_image_memory;
    if (strcmp(name, "vkCreateCommandPool") == 0) return (PFN_vkVoidFunction)fake_create_command_pool;
    if (strcmp(name, "vkDestroyCommandPool") == 0) return (PFN_vkVoidFunction)fake_destroy_command_pool;
    if (strcmp(name, "vkAllocateCommandBuffers") == 0) return (PFN_vkVoidFunction)fake_allocate_command_buffers;
    if (strcmp(name, "vkFreeCommandBuffers") == 0) return (PFN_vkVoidFunction)fake_free_command_buffers;
    if (strcmp(name, "vkBeginCommandBuffer") == 0) return (PFN_vkVoidFunction)fake_begin_command_buffer;
    if (strcmp(name, "vkEndCommandBuffer") == 0) return (PFN_vkVoidFunction)fake_end_command_buffer;
    if (strcmp(name, "vkResetCommandBuffer") == 0) return (PFN_vkVoidFunction)fake_reset_command_buffer;
    if (strcmp(name, "vkCmdDraw") == 0) return (PFN_vkVoidFunction)fake_cmd_draw;
    if (strcmp(name, "vkCmdDrawIndexed") == 0) return (PFN_vkVoidFunction)fake_cmd_draw_indexed;
    if (strcmp(name, "vkCmdSetViewport") == 0) return (PFN_vkVoidFunction)fake_cmd_set_viewport;
    if (strcmp(name, "vkCmdSetScissor") == 0) return (PFN_vkVoidFunction)fake_cmd_set_scissor;
    if (strcmp(name, "vkQueueSubmit") == 0) return (PFN_vkVoidFunction)fake_queue_submit;
    if (strcmp(name, "vkCmdBindPipeline") == 0) return (PFN_vkVoidFunction)fake_cmd_bind_pipeline;
    if (strcmp(name, "vkCreateGraphicsPipelines") == 0) return (PFN_vkVoidFunction)fake_create_graphics_pipelines;
    if (strcmp(name, "vkDestroyPipeline") == 0) return (PFN_vkVoidFunction)fake_destroy_pipeline;
    if (strcmp(name, "vkCreateRenderPass") == 0) return (PFN_vkVoidFunction)fake_create_render_pass;
    if (strcmp(name, "vkDestroyRenderPass") == 0) return (PFN_vkVoidFunction)fake_destroy_render_pass;
    if (strcmp(name, "vkCreateShaderModule") == 0) return (PFN_vkVoidFunction)fake_create_shader_module;
    if (strcmp(name, "vkDestroyShaderModule") == 0) return (PFN_vkVoidFunction)fake_destroy_shader_module;
    if (strcmp(name, "vkCreateDescriptorSetLayout") == 0) return (PFN_vkVoidFunction)fake_create_descriptor_set_layout;
    if (strcmp(name, "vkDestroyDescriptorSetLayout") == 0) return (PFN_vkVoidFunction)fake_destroy_descriptor_set_layout;
    if (strcmp(name, "vkCreatePipelineLayout") == 0) return (PFN_vkVoidFunction)fake_create_pipeline_layout;
    if (strcmp(name, "vkDestroyPipelineLayout") == 0) return (PFN_vkVoidFunction)fake_destroy_pipeline_layout;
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
    uint8_t guest_memory[32768];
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
    const uint64_t command_pool_info_address = TEST_GUEST_BASE + 0xE00u;
    const uint64_t command_pool_output_address = TEST_GUEST_BASE + 0xE40u;
    const uint64_t command_allocate_info_address = TEST_GUEST_BASE + 0xE60u;
    const uint64_t command_buffer_output_address = TEST_GUEST_BASE + 0xE80u;
    const uint64_t command_begin_info_address = TEST_GUEST_BASE + 0xEA0u;
    VkCommandPoolCreateInfo command_pool_info;
    VkCommandPool command_pool = VK_NULL_HANDLE;
    VkCommandBufferAllocateInfo command_allocate_info;
    VkCommandBuffer command_buffer = VK_NULL_HANDLE;
    VkCommandBufferBeginInfo command_begin_info;
    const uint64_t viewport_address = TEST_GUEST_BASE + 0xF00u;
    const uint64_t scissor_address = TEST_GUEST_BASE + 0xF20u;
    const uint64_t command_tokens_address = TEST_GUEST_BASE + 0xF40u;
    const uint64_t submit_info_address = TEST_GUEST_BASE + 0xF60u;
    VkViewport viewport;
    VkRect2D scissor;
    uint64_t command_token_for_submit;
    VkSubmitInfo submit_info;
    const uint64_t buffer_info_address = TEST_GUEST_BASE + 0xC00u;
    const uint64_t buffer_output_address = TEST_GUEST_BASE + 0xC40u;
    const uint64_t buffer_requirements_address = TEST_GUEST_BASE + 0xC60u;
    const uint64_t image_info_address = TEST_GUEST_BASE + 0xD00u;
    const uint64_t image_output_address = TEST_GUEST_BASE + 0xD80u;
    const uint64_t image_requirements_address = TEST_GUEST_BASE + 0xDA0u;
    VkBufferCreateInfo buffer_info; VkBuffer buffer=VK_NULL_HANDLE;
    VkMemoryRequirements buffer_requirements;
    VkImageCreateInfo image_info; VkImage image=VK_NULL_HANDLE;
    VkMemoryRequirements image_requirements;
    const uint64_t memory_info_address = TEST_GUEST_BASE + 0xB00u;
    const uint64_t memory_output_address = TEST_GUEST_BASE + 0xB20u;
    const uint64_t map_output_address = TEST_GUEST_BASE + 0xB40u;
    const uint64_t range_array_address = TEST_GUEST_BASE + 0xB80u;
    VkMemoryAllocateInfo memory_info;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkMappedMemoryRange mapped_range;
    uint64_t mapped_guest_pointer = 0u;
    const uint8_t changed_bytes[4] = {0xA1u, 0xB2u, 0xC3u, 0xD4u};
    const uint64_t shader_info_addr = TEST_GUEST_BASE + 0x1100u;
    const uint64_t shader_code_addr = TEST_GUEST_BASE + 0x1140u;
    const uint64_t shader_out_addr = TEST_GUEST_BASE + 0x1180u;
    const uint64_t descriptor_info_addr = TEST_GUEST_BASE + 0x1200u;
    const uint64_t descriptor_binding_addr = TEST_GUEST_BASE + 0x1240u;
    const uint64_t descriptor_out_addr = TEST_GUEST_BASE + 0x1280u;
    const uint64_t pipeline_info_addr = TEST_GUEST_BASE + 0x1300u;
    const uint64_t pipeline_layout_array_addr = TEST_GUEST_BASE + 0x1340u;
    const uint64_t pipeline_out_addr = TEST_GUEST_BASE + 0x1380u;
    const uint32_t shader_magic = UINT32_C(0x07230203);
    VkShaderModuleCreateInfo shader_info;
    VkShaderModule shader_module = VK_NULL_HANDLE;
    VkDescriptorSetLayoutCreateInfo descriptor_info;
    VkDescriptorSetLayoutBinding descriptor_binding;
    VkDescriptorSetLayout descriptor_layout = VK_NULL_HANDLE;
    VkPipelineLayoutCreateInfo pipeline_info;
    VkDescriptorSetLayout guest_layout_array[1];
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;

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

    /* Buffer and image handles are opaque and can bind to the allocated memory. */
    memset(&buffer_info, 0, sizeof(buffer_info));
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = 4096u;
    buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    assert(apex_guest_address_space_write(
        &space, buffer_info_address, &buffer_info, sizeof(buffer_info)) ==
        APEX_GUEST_MEMORY_OK);
    g_create_buffer_called = 0;
    run_callout4(&runner, bridge.guest_addresses[23],
        (uint64_t)(uintptr_t)device, buffer_info_address,
        0u, buffer_output_address);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(g_create_buffer_called == 1);
    assert(apex_guest_address_space_read(
        &space, buffer_output_address, &buffer, sizeof(buffer)) ==
        APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)buffer != (uint64_t)(uintptr_t)TEST_BUFFER);
    run_callout4(&runner, bridge.guest_addresses[25],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)buffer,
        buffer_requirements_address, 0u);
    assert(apex_guest_address_space_read(
        &space, buffer_requirements_address, &buffer_requirements,
        sizeof(buffer_requirements)) == APEX_GUEST_MEMORY_OK);
    assert(buffer_requirements.size == 4096u);
    assert(buffer_requirements.alignment == 256u);
    run_callout4(&runner, bridge.guest_addresses[26],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)buffer,
        (uint64_t)(uintptr_t)memory, 256u);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    run_callout4(&runner, bridge.guest_addresses[24],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)buffer, 0u, 0u);

    memset(&image_info, 0, sizeof(image_info));
    image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image_info.imageType = VK_IMAGE_TYPE_2D;
    image_info.format = VK_FORMAT_R8G8B8A8_UNORM;
    image_info.extent.width = 64u;
    image_info.extent.height = 64u;
    image_info.extent.depth = 1u;
    image_info.mipLevels = 1u;
    image_info.arrayLayers = 1u;
    image_info.samples = VK_SAMPLE_COUNT_1_BIT;
    image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
    image_info.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    assert(apex_guest_address_space_write(
        &space, image_info_address, &image_info, sizeof(image_info)) ==
        APEX_GUEST_MEMORY_OK);
    g_create_image_called = 0;
    run_callout4(&runner, bridge.guest_addresses[27],
        (uint64_t)(uintptr_t)device, image_info_address,
        0u, image_output_address);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(g_create_image_called == 1);
    assert(apex_guest_address_space_read(
        &space, image_output_address, &image, sizeof(image)) ==
        APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)image != (uint64_t)(uintptr_t)TEST_IMAGE);
    run_callout4(&runner, bridge.guest_addresses[29],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)image,
        image_requirements_address, 0u);
    assert(apex_guest_address_space_read(
        &space, image_requirements_address, &image_requirements,
        sizeof(image_requirements)) == APEX_GUEST_MEMORY_OK);
    assert(image_requirements.size == 16384u);
    assert(image_requirements.alignment == 4096u);
    run_callout4(&runner, bridge.guest_addresses[30],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)image,
        (uint64_t)(uintptr_t)memory, 0u);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    run_callout4(&runner, bridge.guest_addresses[28],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)image, 0u, 0u);


    memset(&command_pool_info,0,sizeof(command_pool_info));
    command_pool_info.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    command_pool_info.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    command_pool_info.queueFamilyIndex=0u;
    assert(apex_guest_address_space_write(&space,command_pool_info_address,&command_pool_info,sizeof(command_pool_info))==APEX_GUEST_MEMORY_OK);
    g_create_command_pool_called=0;
    run_callout4(&runner,bridge.guest_addresses[31],(uint64_t)(uintptr_t)device,command_pool_info_address,0u,command_pool_output_address);
    assert((VkResult)(int64_t)runner.state.x[0]==VK_SUCCESS&&g_create_command_pool_called==1);
    assert(apex_guest_address_space_read(&space,command_pool_output_address,&command_pool,sizeof(command_pool))==APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)command_pool!=(uint64_t)(uintptr_t)TEST_COMMAND_POOL);

    memset(&command_allocate_info,0,sizeof(command_allocate_info));
    command_allocate_info.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    command_allocate_info.commandPool=command_pool;
    command_allocate_info.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    command_allocate_info.commandBufferCount=1u;
    assert(apex_guest_address_space_write(&space,command_allocate_info_address,&command_allocate_info,sizeof(command_allocate_info))==APEX_GUEST_MEMORY_OK);
    g_allocate_command_buffers_called=0;
    run_callout4(&runner,bridge.guest_addresses[33],(uint64_t)(uintptr_t)device,command_allocate_info_address,command_buffer_output_address,0u);
    assert((VkResult)(int64_t)runner.state.x[0]==VK_SUCCESS&&g_allocate_command_buffers_called==1);
    assert(apex_guest_address_space_read(&space,command_buffer_output_address,&command_buffer,sizeof(command_buffer))==APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)command_buffer!=(uint64_t)(uintptr_t)TEST_COMMAND_BUFFER);

    memset(&command_begin_info,0,sizeof(command_begin_info));
    command_begin_info.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    assert(apex_guest_address_space_write(&space,command_begin_info_address,&command_begin_info,sizeof(command_begin_info))==APEX_GUEST_MEMORY_OK);
    g_begin_command_buffer_called=0;
    run_callout4(&runner,bridge.guest_addresses[35],(uint64_t)(uintptr_t)command_buffer,command_begin_info_address,0u,0u);
    assert((VkResult)(int64_t)runner.state.x[0]==VK_SUCCESS&&g_begin_command_buffer_called==1);

    memset(&viewport,0,sizeof(viewport));
    viewport.width=64.0f; viewport.height=64.0f; viewport.maxDepth=1.0f;
    memset(&scissor,0,sizeof(scissor));
    scissor.extent.width=64u; scissor.extent.height=64u;
    assert(apex_guest_address_space_write(&space,viewport_address,&viewport,sizeof(viewport))==APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_write(&space,scissor_address,&scissor,sizeof(scissor))==APEX_GUEST_MEMORY_OK);
    g_cmd_viewport_called=0;
    run_callout4(&runner,bridge.guest_addresses[40],(uint64_t)(uintptr_t)command_buffer,0u,1u,viewport_address);
    assert(runner.state.x[0]==0u&&g_cmd_viewport_called==1);
    g_cmd_scissor_called=0;
    run_callout4(&runner,bridge.guest_addresses[41],(uint64_t)(uintptr_t)command_buffer,0u,1u,scissor_address);
    assert(runner.state.x[0]==0u&&g_cmd_scissor_called==1);
    /* Pipeline binding resolves both opaque handles and enforces device ownership. */
    {
        uint32_t slot;
        uint64_t pipeline_guest = UINT64_C(0xA000000000001234);
        for (slot = 0u; slot < APEX_ANDROID_VULKAN_MAX_HANDLES; ++slot)
            if (!bridge.handles[slot].active) break;
        assert(slot < APEX_ANDROID_VULKAN_MAX_HANDLES);
        bridge.handles[slot].guest_handle = pipeline_guest;
        bridge.handles[slot].host_handle = (uint64_t)(uintptr_t)TEST_PIPELINE;
        bridge.handles[slot].owner_guest_handle = (uint64_t)(uintptr_t)device;
        bridge.handles[slot].kind = APEX_ANDROID_VULKAN_HANDLE_PIPELINE;
        bridge.handles[slot].active = 1u;
        g_cmd_bind_pipeline_called = 0;
        run_callout4(&runner, bridge.guest_addresses[49],
            (uint64_t)(uintptr_t)command_buffer,
            VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_guest, 0u);
        assert(runner.state.x[0] == 0u && g_cmd_bind_pipeline_called == 1);
        memset(&bridge.handles[slot], 0, sizeof(bridge.handles[slot]));
    }

    g_cmd_draw_called=0;
    run_callout6(&runner,bridge.guest_addresses[38],(uint64_t)(uintptr_t)command_buffer,3u,1u,0u,0u,0u);
    assert(runner.state.x[0]==0u&&g_cmd_draw_called==1);
    g_cmd_draw_indexed_called=0;
    run_callout6(&runner,bridge.guest_addresses[39],(uint64_t)(uintptr_t)command_buffer,6u,1u,0u,(uint64_t)(int64_t)-2,0u);
    assert(runner.state.x[0]==0u&&g_cmd_draw_indexed_called==1);

    run_callout4(&runner,bridge.guest_addresses[36],(uint64_t)(uintptr_t)command_buffer,0u,0u,0u);
    assert((VkResult)(int64_t)runner.state.x[0]==VK_SUCCESS);
    command_token_for_submit=(uint64_t)(uintptr_t)command_buffer;
    assert(apex_guest_address_space_write(&space,command_tokens_address,
        &command_token_for_submit,sizeof(command_token_for_submit))==APEX_GUEST_MEMORY_OK);
    memset(&submit_info,0,sizeof(submit_info));
    submit_info.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit_info.commandBufferCount=1u;
    submit_info.pCommandBuffers=(const VkCommandBuffer *)(uintptr_t)command_tokens_address;
    assert(apex_guest_address_space_write(&space,submit_info_address,
        &submit_info,sizeof(submit_info))==APEX_GUEST_MEMORY_OK);
    g_queue_submit_called=0;
    run_callout4(&runner,bridge.guest_addresses[42],(uint64_t)(uintptr_t)queue,
        1u,submit_info_address,0u);
    assert((VkResult)(int64_t)runner.state.x[0]==VK_SUCCESS&&g_queue_submit_called==1);
    run_callout(&runner,bridge.guest_addresses[15],(uint64_t)(uintptr_t)queue,0u,0u);
    assert((VkResult)(int64_t)runner.state.x[0]==VK_SUCCESS);
    run_callout4(&runner,bridge.guest_addresses[37],(uint64_t)(uintptr_t)command_buffer,0u,0u,0u);
    assert((VkResult)(int64_t)runner.state.x[0]==VK_SUCCESS);

    {
        uint64_t command_token=(uint64_t)(uintptr_t)command_buffer;
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0xEC0u,
            &command_token,sizeof(command_token))==APEX_GUEST_MEMORY_OK);
        run_callout4(&runner,bridge.guest_addresses[34],(uint64_t)(uintptr_t)device,
            (uint64_t)(uintptr_t)command_pool,1u,TEST_GUEST_BASE+0xEC0u);
        assert(runner.state.x[0]==0u);
    }
    run_callout4(&runner,bridge.guest_addresses[32],(uint64_t)(uintptr_t)device,
        (uint64_t)(uintptr_t)command_pool,0u,0u);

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

    /* Shader code and nested descriptor/pipeline layout arrays are marshalled
       from guest memory; returned handles remain opaque and device-owned. */
    memset(&shader_info, 0, sizeof(shader_info));
    shader_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    shader_info.codeSize = sizeof(shader_magic);
    shader_info.pCode = (const uint32_t *)(uintptr_t)shader_code_addr;
    assert(apex_guest_address_space_write(&space, shader_code_addr,
        &shader_magic, sizeof(shader_magic)) == APEX_GUEST_MEMORY_OK);
    assert(apex_guest_address_space_write(&space, shader_info_addr,
        &shader_info, sizeof(shader_info)) == APEX_GUEST_MEMORY_OK);
    g_shader_module_created = 0;
    run_callout4(&runner, bridge.guest_addresses[43],
        (uint64_t)(uintptr_t)device, shader_info_addr, 0u, shader_out_addr);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(g_shader_module_created == 1);
    assert(apex_guest_address_space_read(&space, shader_out_addr,
        &shader_module, sizeof(shader_module)) == APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)shader_module !=
           (uint64_t)(uintptr_t)TEST_SHADER_MODULE);
    run_callout4(&runner, bridge.guest_addresses[44],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)shader_module, 0u, 0u);
    assert(runner.state.x[0] == 0u);

    memset(&descriptor_binding, 0, sizeof(descriptor_binding));
    descriptor_binding.binding = 0u;
    descriptor_binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    descriptor_binding.descriptorCount = 1u;
    descriptor_binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    assert(apex_guest_address_space_write(&space, descriptor_binding_addr,
        &descriptor_binding, sizeof(descriptor_binding)) == APEX_GUEST_MEMORY_OK);
    memset(&descriptor_info, 0, sizeof(descriptor_info));
    descriptor_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    descriptor_info.bindingCount = 1u;
    descriptor_info.pBindings = (const VkDescriptorSetLayoutBinding *)(uintptr_t)descriptor_binding_addr;
    assert(apex_guest_address_space_write(&space, descriptor_info_addr,
        &descriptor_info, sizeof(descriptor_info)) == APEX_GUEST_MEMORY_OK);
    g_descriptor_layout_created = 0;
    run_callout4(&runner, bridge.guest_addresses[45],
        (uint64_t)(uintptr_t)device, descriptor_info_addr, 0u, descriptor_out_addr);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(g_descriptor_layout_created == 1);
    assert(apex_guest_address_space_read(&space, descriptor_out_addr,
        &descriptor_layout, sizeof(descriptor_layout)) == APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)descriptor_layout !=
           (uint64_t)(uintptr_t)TEST_DESCRIPTOR_LAYOUT);

    guest_layout_array[0] = descriptor_layout;
    assert(apex_guest_address_space_write(&space, pipeline_layout_array_addr,
        guest_layout_array, sizeof(guest_layout_array)) == APEX_GUEST_MEMORY_OK);
    memset(&pipeline_info, 0, sizeof(pipeline_info));
    pipeline_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipeline_info.setLayoutCount = 1u;
    pipeline_info.pSetLayouts = (const VkDescriptorSetLayout *)(uintptr_t)pipeline_layout_array_addr;
    assert(apex_guest_address_space_write(&space, pipeline_info_addr,
        &pipeline_info, sizeof(pipeline_info)) == APEX_GUEST_MEMORY_OK);
    g_pipeline_layout_created = 0;
    run_callout4(&runner, bridge.guest_addresses[47],
        (uint64_t)(uintptr_t)device, pipeline_info_addr, 0u, pipeline_out_addr);
    assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
    assert(g_pipeline_layout_created == 1);
    assert(apex_guest_address_space_read(&space, pipeline_out_addr,
        &pipeline_layout, sizeof(pipeline_layout)) == APEX_GUEST_MEMORY_OK);
    assert((uint64_t)(uintptr_t)pipeline_layout !=
           (uint64_t)(uintptr_t)TEST_PIPELINE_LAYOUT);
    run_callout4(&runner, bridge.guest_addresses[48],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)pipeline_layout, 0u, 0u);
    assert(runner.state.x[0] == 0u);
    run_callout4(&runner, bridge.guest_addresses[46],
        (uint64_t)(uintptr_t)device, (uint64_t)(uintptr_t)descriptor_layout, 0u, 0u);
    assert(runner.state.x[0] == 0u);


    /* Render-pass arrays are copied from guest memory and handles stay opaque. */
    {
        VkAttachmentDescription attachments[5];
        VkAttachmentReference color_ref, input_ref, resolve_ref, depth_ref;
        uint32_t preserve_ref = 4u;
        VkSubpassDescription subpass;
        VkSubpassDependency dependency;
        VkRenderPassCreateInfo render_info;
        uint64_t info_addr = TEST_GUEST_BASE + 0x2100u;
        uint64_t attachment_addr = TEST_GUEST_BASE + 0x2200u;
        uint64_t color_addr = TEST_GUEST_BASE + 0x2300u;
        uint64_t subpass_addr = TEST_GUEST_BASE + 0x2400u;
        uint64_t dependency_addr = TEST_GUEST_BASE + 0x2500u;
        uint64_t input_addr = TEST_GUEST_BASE + 0x2640u;
        uint64_t resolve_addr = TEST_GUEST_BASE + 0x2680u;
        uint64_t depth_addr = TEST_GUEST_BASE + 0x26C0u;
        uint64_t preserve_addr = TEST_GUEST_BASE + 0x2700u;
        uint64_t output_addr = TEST_GUEST_BASE + 0x2600u;
        uint64_t render_guest = 0u;
        memset(attachments, 0, sizeof(attachments));
        for (uint32_t ai=0u; ai<5u; ++ai) {
            attachments[ai].format = VK_FORMAT_R8G8B8A8_UNORM;
            attachments[ai].samples = VK_SAMPLE_COUNT_4_BIT;
            attachments[ai].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            attachments[ai].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            attachments[ai].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            attachments[ai].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            attachments[ai].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            attachments[ai].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
        memset(&color_ref, 0, sizeof(color_ref));
        color_ref.attachment = 0u;
        color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        input_ref = color_ref; input_ref.attachment = 1u; input_ref.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        resolve_ref = color_ref; resolve_ref.attachment = 2u;
        depth_ref = color_ref; depth_ref.attachment = 3u; depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        attachments[2].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[3].format = VK_FORMAT_D32_SFLOAT;
        attachments[3].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        memset(&subpass, 0, sizeof(subpass));
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.inputAttachmentCount = 1u;
        subpass.pInputAttachments = (const VkAttachmentReference *)(uintptr_t)input_addr;
        subpass.colorAttachmentCount = 1u;
        subpass.pColorAttachments = (const VkAttachmentReference *)(uintptr_t)color_addr;
        subpass.pResolveAttachments = (const VkAttachmentReference *)(uintptr_t)resolve_addr;
        subpass.pDepthStencilAttachment = (const VkAttachmentReference *)(uintptr_t)depth_addr;
        subpass.preserveAttachmentCount = 1u;
        subpass.pPreserveAttachments = (const uint32_t *)(uintptr_t)preserve_addr;
        memset(&dependency, 0, sizeof(dependency));
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.dstSubpass = 0u;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        memset(&render_info, 0, sizeof(render_info));
        render_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        render_info.attachmentCount = 5u;
        render_info.pAttachments = (const VkAttachmentDescription *)(uintptr_t)attachment_addr;
        render_info.subpassCount = 1u;
        render_info.pSubpasses = (const VkSubpassDescription *)(uintptr_t)subpass_addr;
        render_info.dependencyCount = 1u;
        render_info.pDependencies = (const VkSubpassDependency *)(uintptr_t)dependency_addr;
        assert(apex_guest_address_space_write(&space, attachment_addr, attachments, sizeof(attachments)) == APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space, color_addr, &color_ref, sizeof(color_ref)) == APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space, input_addr, &input_ref, sizeof(input_ref)) == APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space, resolve_addr, &resolve_ref, sizeof(resolve_ref)) == APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space, depth_addr, &depth_ref, sizeof(depth_ref)) == APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space, preserve_addr, &preserve_ref, sizeof(preserve_ref)) == APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space, subpass_addr, &subpass, sizeof(subpass)) == APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space, dependency_addr, &dependency, sizeof(dependency)) == APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space, info_addr, &render_info, sizeof(render_info)) == APEX_GUEST_MEMORY_OK);
        run_callout4(&runner, bridge.guest_addresses[52], (uint64_t)(uintptr_t)device,
            info_addr, 0u, output_addr);
        assert((VkResult)(int64_t)runner.state.x[0] == VK_SUCCESS);
        assert(apex_guest_address_space_read(&space, output_addr, &render_guest, sizeof(render_guest)) == APEX_GUEST_MEMORY_OK);
        assert(render_guest != (uint64_t)(uintptr_t)TEST_RENDER_PASS);
        assert(g_render_pass_created == 1);
        g_test_render_guest_handle = render_guest;
    }

    /* Create a graphics pipeline from guest stage/layout/render-pass handles. */
    {
        VkGraphicsPipelineCreateInfo graphics_info;
        VkPipelineShaderStageCreateInfo stage_info;
        VkSpecializationInfo specialization_info;
        VkSpecializationMapEntry specialization_entry;
        uint32_t specialization_value = 42u;
        VkPipelineVertexInputStateCreateInfo vertex_state;
        VkVertexInputBindingDescription vertex_binding;
        VkVertexInputAttributeDescription vertex_attribute;
        VkPipelineViewportStateCreateInfo viewport_state;
        VkViewport pipeline_viewport;
        VkRect2D pipeline_scissor;
        VkPipelineMultisampleStateCreateInfo multisample_state;
        VkSampleMask pipeline_sample_mask = 1u;
        VkPipelineColorBlendStateCreateInfo blend_state;
        VkPipelineColorBlendAttachmentState blend_attachment;
        VkPipelineDynamicStateCreateInfo dynamic_state;
        VkDynamicState pipeline_dynamic = VK_DYNAMIC_STATE_VIEWPORT;
        VkPipeline graphics_pipeline = VK_NULL_HANDLE;
        uint64_t graphics_info_addr=TEST_GUEST_BASE+0x1C00u;
        uint64_t stage_info_addr=TEST_GUEST_BASE+0x1D00u;
        uint64_t stage_name_addr=TEST_GUEST_BASE+0x1E00u;
        uint64_t graphics_out_addr=TEST_GUEST_BASE+0x1F00u;
        uint64_t shader_guest=0u, layout_guest=0u, render_guest=g_test_render_guest_handle;
        uint32_t slot;
        assert(render_guest != 0u);
        /* Recreate minimal shader and layout handles for the pipeline test. */
        for(slot=0u;slot<APEX_ANDROID_VULKAN_MAX_HANDLES;++slot)
            if(!bridge.handles[slot].active)break;
        bridge.handles[slot].guest_handle=UINT64_C(0xA000000000001111);
        bridge.handles[slot].host_handle=(uint64_t)(uintptr_t)TEST_SHADER_MODULE;
        bridge.handles[slot].owner_guest_handle=(uint64_t)(uintptr_t)device;
        bridge.handles[slot].kind=APEX_ANDROID_VULKAN_HANDLE_SHADER_MODULE;
        bridge.handles[slot].active=1u; shader_guest=bridge.handles[slot].guest_handle;
        for(slot=0u;slot<APEX_ANDROID_VULKAN_MAX_HANDLES;++slot)
            if(!bridge.handles[slot].active)break;
        bridge.handles[slot].guest_handle=UINT64_C(0xA000000000002222);
        bridge.handles[slot].host_handle=(uint64_t)(uintptr_t)TEST_PIPELINE_LAYOUT;
        bridge.handles[slot].owner_guest_handle=(uint64_t)(uintptr_t)device;
        bridge.handles[slot].kind=APEX_ANDROID_VULKAN_HANDLE_PIPELINE_LAYOUT;
        bridge.handles[slot].active=1u; layout_guest=bridge.handles[slot].guest_handle;
        memset(&stage_info,0,sizeof(stage_info));
        stage_info.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stage_info.stage=VK_SHADER_STAGE_VERTEX_BIT;
        stage_info.module=(VkShaderModule)(uintptr_t)shader_guest;
        stage_info.pName=(const char *)(uintptr_t)stage_name_addr;
        memset(&specialization_info,0,sizeof(specialization_info));
        specialization_entry.constantID=3u; specialization_entry.offset=0u; specialization_entry.size=sizeof(specialization_value);
        specialization_info.mapEntryCount=1u;
        specialization_info.pMapEntries=(const VkSpecializationMapEntry *)(uintptr_t)(TEST_GUEST_BASE+0x2A00u);
        specialization_info.dataSize=sizeof(specialization_value);
        specialization_info.pData=(const void *)(uintptr_t)(TEST_GUEST_BASE+0x2A40u);
        stage_info.pSpecializationInfo=(const VkSpecializationInfo *)(uintptr_t)(TEST_GUEST_BASE+0x2A80u);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2A00u,&specialization_entry,sizeof(specialization_entry))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2A40u,&specialization_value,sizeof(specialization_value))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2A80u,&specialization_info,sizeof(specialization_info))==APEX_GUEST_MEMORY_OK);
        memset(&graphics_info,0,sizeof(graphics_info));
        graphics_info.sType=VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        graphics_info.stageCount=1u;
        graphics_info.pStages=(const VkPipelineShaderStageCreateInfo *)(uintptr_t)stage_info_addr;
        graphics_info.layout=(VkPipelineLayout)(uintptr_t)layout_guest;
        graphics_info.renderPass=(VkRenderPass)(uintptr_t)render_guest;
        graphics_info.basePipelineIndex=-1;
        memset(&vertex_state,0,sizeof(vertex_state));
        memset(&vertex_binding,0,sizeof(vertex_binding));
        memset(&vertex_attribute,0,sizeof(vertex_attribute));
        vertex_state.sType=VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertex_state.vertexBindingDescriptionCount=1u;
        vertex_state.pVertexBindingDescriptions=(const VkVertexInputBindingDescription *)(uintptr_t)(TEST_GUEST_BASE+0x2700u);
        vertex_state.vertexAttributeDescriptionCount=1u;
        vertex_state.pVertexAttributeDescriptions=(const VkVertexInputAttributeDescription *)(uintptr_t)(TEST_GUEST_BASE+0x2720u);
        vertex_binding.binding=0u; vertex_binding.stride=16u; vertex_binding.inputRate=VK_VERTEX_INPUT_RATE_VERTEX;
        vertex_attribute.location=0u; vertex_attribute.binding=0u; vertex_attribute.format=VK_FORMAT_R32G32_SFLOAT; vertex_attribute.offset=0u;
        memset(&viewport_state,0,sizeof(viewport_state));
        viewport_state.sType=VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        viewport_state.viewportCount=1u; viewport_state.pViewports=(const VkViewport *)(uintptr_t)(TEST_GUEST_BASE+0x2740u);
        viewport_state.scissorCount=1u; viewport_state.pScissors=(const VkRect2D *)(uintptr_t)(TEST_GUEST_BASE+0x2780u);
        memset(&pipeline_viewport,0,sizeof(pipeline_viewport)); pipeline_viewport.width=640.0f; pipeline_viewport.height=480.0f; pipeline_viewport.maxDepth=1.0f;
        memset(&pipeline_scissor,0,sizeof(pipeline_scissor)); pipeline_scissor.extent.width=640u; pipeline_scissor.extent.height=480u;
        memset(&multisample_state,0,sizeof(multisample_state));
        multisample_state.sType=VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        multisample_state.rasterizationSamples=VK_SAMPLE_COUNT_4_BIT;
        multisample_state.pSampleMask=(const VkSampleMask *)(uintptr_t)(TEST_GUEST_BASE+0x27C0u);
        memset(&blend_state,0,sizeof(blend_state));
        memset(&blend_attachment,0,sizeof(blend_attachment));
        blend_state.sType=VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        blend_state.attachmentCount=1u;
        blend_state.pAttachments=(const VkPipelineColorBlendAttachmentState *)(uintptr_t)(TEST_GUEST_BASE+0x2800u);
        blend_attachment.blendEnable=VK_TRUE;
        memset(&dynamic_state,0,sizeof(dynamic_state));
        dynamic_state.sType=VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dynamic_state.dynamicStateCount=1u;
        dynamic_state.pDynamicStates=(const VkDynamicState *)(uintptr_t)(TEST_GUEST_BASE+0x2840u);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2700u,&vertex_binding,sizeof(vertex_binding))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2720u,&vertex_attribute,sizeof(vertex_attribute))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2740u,&pipeline_viewport,sizeof(pipeline_viewport))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2780u,&pipeline_scissor,sizeof(pipeline_scissor))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x27C0u,&pipeline_sample_mask,sizeof(pipeline_sample_mask))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2800u,&blend_attachment,sizeof(blend_attachment))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2840u,&pipeline_dynamic,sizeof(pipeline_dynamic))==APEX_GUEST_MEMORY_OK);
        graphics_info.pVertexInputState=(const VkPipelineVertexInputStateCreateInfo *)(uintptr_t)(TEST_GUEST_BASE+0x2880u);
        graphics_info.pViewportState=(const VkPipelineViewportStateCreateInfo *)(uintptr_t)(TEST_GUEST_BASE+0x28C0u);
        graphics_info.pMultisampleState=(const VkPipelineMultisampleStateCreateInfo *)(uintptr_t)(TEST_GUEST_BASE+0x2900u);
        graphics_info.pColorBlendState=(const VkPipelineColorBlendStateCreateInfo *)(uintptr_t)(TEST_GUEST_BASE+0x2940u);
        graphics_info.pDynamicState=(const VkPipelineDynamicStateCreateInfo *)(uintptr_t)(TEST_GUEST_BASE+0x2980u);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2880u,&vertex_state,sizeof(vertex_state))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x28C0u,&viewport_state,sizeof(viewport_state))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2900u,&multisample_state,sizeof(multisample_state))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2940u,&blend_state,sizeof(blend_state))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,TEST_GUEST_BASE+0x2980u,&dynamic_state,sizeof(dynamic_state))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,stage_name_addr,"main",5u)==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,stage_info_addr,&stage_info,sizeof(stage_info))==APEX_GUEST_MEMORY_OK);
        assert(apex_guest_address_space_write(&space,graphics_info_addr,&graphics_info,sizeof(graphics_info))==APEX_GUEST_MEMORY_OK);
        run_callout6(&runner,bridge.guest_addresses[50],(uint64_t)(uintptr_t)device,0u,1u,
            graphics_info_addr,0u,graphics_out_addr);
        assert((VkResult)(int64_t)runner.state.x[0]==VK_SUCCESS);
        assert(apex_guest_address_space_read(&space,graphics_out_addr,&graphics_pipeline,sizeof(graphics_pipeline))==APEX_GUEST_MEMORY_OK);
        assert((uint64_t)(uintptr_t)graphics_pipeline!=(uint64_t)(uintptr_t)TEST_PIPELINE);
        run_callout4(&runner,bridge.guest_addresses[51],(uint64_t)(uintptr_t)device,
            (uint64_t)(uintptr_t)graphics_pipeline,0u,0u);
        assert(runner.state.x[0]==0u);
        run_callout4(&runner, bridge.guest_addresses[53], (uint64_t)(uintptr_t)device,
            render_guest, 0u, 0u);
        assert(runner.state.x[0] == 0u && g_render_pass_destroyed == 1);
    }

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
