#include "graphics_gnm.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include <orbis/libkernel.h>

#include <compat/freegnm.h>
#include <compat/pssl.h>
#include <gnm.h>

#define APEX_GNM_DIRECT_MEMORY_BYTES (8u * 1024u * 1024u)
#define APEX_GNM_DIRECT_MEMORY_ALIGNMENT (2u * 1024u * 1024u)
#define APEX_GNM_COMMAND_BYTES (64u * 1024u)
#define APEX_GNM_MEMORY_TYPE_WC_GARLIC 3
#define APEX_GNM_PROT_CPU_READ 0x01
#define APEX_GNM_PROT_CPU_RW 0x02
#define APEX_GNM_PROT_GPU_READ 0x10
#define APEX_GNM_PROT_GPU_WRITE 0x20
#define APEX_GNM_EOP_VALUE UINT64_C(0x41504558474e4d31)
#define APEX_GNM_WAIT_SPINS 100000000u

typedef struct {
    void *base;
    off_t direct_memory;
    size_t size;
    size_t cursor;
    int allocated;
    void *command_memory;
    volatile uint64_t *eop_label;
    GnmRenderTarget targets[2];
    GnmVsShader *vertex_shader;
    GnmPsShader *pixel_shader;
    void *vertex_metadata;
    void *pixel_metadata;
    uint32_t width;
    uint32_t height;
    int initialized;
} ApexGnmRenderer;

static ApexGnmRenderer g_renderer;

static void release_direct_memory(void) {
    if (g_renderer.base) {
        (void)sceKernelMunmap(g_renderer.base, (off_t)g_renderer.size);
        g_renderer.base = NULL;
    }
    if (g_renderer.allocated) {
        (void)sceKernelReleaseDirectMemory(
            g_renderer.direct_memory, (off_t)g_renderer.size
        );
        g_renderer.allocated = 0;
    }
}

void apex_gnm_renderer_shutdown(void) {
    free(g_renderer.vertex_metadata);
    free(g_renderer.pixel_metadata);
    g_renderer.vertex_metadata = NULL;
    g_renderer.pixel_metadata = NULL;
    g_renderer.vertex_shader = NULL;
    g_renderer.pixel_shader = NULL;
    release_direct_memory();
    memset(&g_renderer, 0, sizeof(g_renderer));
}

static void *gpu_alloc(size_t bytes, size_t alignment) {
    uintptr_t base;
    uintptr_t current;
    uintptr_t aligned;
    size_t offset;

    if (!g_renderer.base || bytes == 0 || alignment == 0 ||
        (alignment & (alignment - 1)) != 0) {
        return NULL;
    }
    base = (uintptr_t)g_renderer.base;
    current = base + g_renderer.cursor;
    aligned = (current + alignment - 1) & ~(uintptr_t)(alignment - 1);
    if (aligned < base) return NULL;
    offset = (size_t)(aligned - base);
    if (offset > g_renderer.size || bytes > g_renderer.size - offset) {
        return NULL;
    }
    g_renderer.cursor = offset + bytes;
    return (void *)aligned;
}

static int read_shader_file(const char *path, uint8_t **out_data, size_t *out_size) {
    FILE *file;
    long length;
    uint8_t *data;

    if (!path || !out_data || !out_size) return -1;
    *out_data = NULL;
    *out_size = 0;
    file = fopen(path, "rb");
    if (!file) return -1;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return -1;
    }
    length = ftell(file);
    if (length <= 0 || length > (16 * 1024 * 1024)) {
        fclose(file);
        return -1;
    }
    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return -1;
    }
    data = (uint8_t *)malloc((size_t)length);
    if (!data) {
        fclose(file);
        return -1;
    }
    if (fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        fclose(file);
        return -1;
    }
    fclose(file);
    *out_data = data;
    *out_size = (size_t)length;
    return 0;
}

static int shader_parts(
    const uint8_t *file_data, size_t file_size, uint8_t expected_pssl_stage,
    uint8_t expected_gnm_stage, const GnmShaderCommonData **out_common,
    const uint32_t **out_code, uint32_t *out_code_size
) {
    const size_t gnm_offset = sizeof(PsslBinaryHeader);
    const size_t common_offset = sizeof(PsslBinaryHeader) + sizeof(GnmShaderFileHeader);
    const PsslBinaryHeader *pssl;
    const GnmShaderFileHeader *gnm;
    const GnmShaderCommonData *common;
    const uint32_t *offset_table;
    uint32_t metadata_size;
    uint32_t code_offset;
    uint32_t code_size;

    if (!file_data || !out_common || !out_code || !out_code_size ||
        file_size < common_offset + sizeof(GnmShaderCommonData) + 8) {
        return 0;
    }

    pssl = (const PsslBinaryHeader *)file_data;
    gnm = (const GnmShaderFileHeader *)(file_data + gnm_offset);
    common = (const GnmShaderCommonData *)(file_data + common_offset);
    if (pssl->codetype != PSSL_CODE_ISA ||
        pssl->shadertype != expected_pssl_stage ||
        gnm->magic != GNM_SHADER_FILE_HEADER_ID ||
        gnm->type != expected_gnm_stage) {
        return 0;
    }

    offset_table = (const uint32_t *)(
        (const uint8_t *)common + sizeof(GnmShaderCommonData)
    );
    code_offset = offset_table[0];
    if ((code_offset & 3u) != 0 || offset_table[1] != UINT32_MAX) {
        return 0;
    }

    if (expected_gnm_stage == GNM_SHADER_VERTEX) {
        metadata_size = gnmVsShaderCalcSize((const GnmVsShader *)common);
    } else {
        metadata_size = gnmPsShaderCalcSize((const GnmPsShader *)common);
    }
    code_size = gnmShaderCommonCodeSize(common);
    if (metadata_size < sizeof(GnmShaderCommonData) + 8 ||
        code_offset < metadata_size ||
        code_offset > file_size - common_offset ||
        code_size > file_size - common_offset - code_offset) {
        return 0;
    }

    *out_common = common;
    *out_code = (const uint32_t *)((const uint8_t *)common + code_offset);
    *out_code_size = code_size;
    return 1;
}

static ApexGnmStatus load_vertex_shader(void) {
    uint8_t *file_data = NULL;
    size_t file_size = 0;
    const GnmShaderCommonData *common = NULL;
    const uint32_t *code = NULL;
    uint32_t code_size = 0;
    uint32_t metadata_size;
    void *gpu_code;

    if (read_shader_file("/app0/assets/shaders/triangle.vert.sb",
                         &file_data, &file_size) != 0) {
        return APEX_GNM_ERR_SHADER_FILE;
    }
    if (!shader_parts(file_data, file_size, PSSL_SHADER_VS, GNM_SHADER_VERTEX,
                      &common, &code, &code_size)) {
        free(file_data);
        return APEX_GNM_ERR_SHADER_FORMAT;
    }
    metadata_size = gnmVsShaderCalcSize((const GnmVsShader *)common);
    g_renderer.vertex_metadata = malloc(metadata_size);
    gpu_code = gpu_alloc(code_size, GNM_ALIGNMENT_SHADER_BYTES);
    if (!g_renderer.vertex_metadata || !gpu_code) {
        free(file_data);
        return APEX_GNM_ERR_GPU_MEMORY;
    }
    memcpy(g_renderer.vertex_metadata, common, metadata_size);
    memcpy(gpu_code, code, code_size);
    g_renderer.vertex_shader = (GnmVsShader *)g_renderer.vertex_metadata;
    gnmVsRegsSetAddress(&g_renderer.vertex_shader->registers, gpu_code);
    free(file_data);
    return APEX_GNM_OK;
}

static ApexGnmStatus load_pixel_shader(void) {
    uint8_t *file_data = NULL;
    size_t file_size = 0;
    const GnmShaderCommonData *common = NULL;
    const uint32_t *code = NULL;
    uint32_t code_size = 0;
    uint32_t metadata_size;
    void *gpu_code;

    if (read_shader_file("/app0/assets/shaders/triangle.frag.sb",
                         &file_data, &file_size) != 0) {
        return APEX_GNM_ERR_SHADER_FILE;
    }
    if (!shader_parts(file_data, file_size, PSSL_SHADER_FS, GNM_SHADER_PIXEL,
                      &common, &code, &code_size)) {
        free(file_data);
        return APEX_GNM_ERR_SHADER_FORMAT;
    }
    metadata_size = gnmPsShaderCalcSize((const GnmPsShader *)common);
    g_renderer.pixel_metadata = malloc(metadata_size);
    gpu_code = gpu_alloc(code_size, GNM_ALIGNMENT_SHADER_BYTES);
    if (!g_renderer.pixel_metadata || !gpu_code) {
        free(file_data);
        return APEX_GNM_ERR_GPU_MEMORY;
    }
    memcpy(g_renderer.pixel_metadata, common, metadata_size);
    memcpy(gpu_code, code, code_size);
    g_renderer.pixel_shader = (GnmPsShader *)g_renderer.pixel_metadata;
    gnmPsRegsSetAddress(&g_renderer.pixel_shader->registers, gpu_code);
    /* Match the upstream FreeGNM pixel-shader setup default. */
    g_renderer.pixel_shader->registers.spibaryccntl = 0;
    free(file_data);
    return APEX_GNM_OK;
}

static ApexGnmStatus init_render_targets(
    uint32_t width, uint32_t height, void *framebuffer0, void *framebuffer1
) {
    void *framebuffers[2];
    GnmRenderTargetCreateInfo create_info;
    GnmError error;

    framebuffers[0] = framebuffer0;
    framebuffers[1] = framebuffer1;
    memset(&create_info, 0, sizeof(create_info));
    create_info.width = width;
    create_info.height = height;
    create_info.pitch = width;
    create_info.numslices = 1;
    /* Match VideoOut A8B8G8R8_SRGB: framebuffer memory is RGBA byte order. */
    create_info.colorfmt = GNM_FMT_R8G8B8A8_SRGB;
    create_info.colortilemodehint = GNM_TM_DISPLAY_LINEAR_ALIGNED;
    create_info.mingpumode = gnmGpuMode();
    create_info.numsamples = 1;
    create_info.numfragments = 1;

    for (uint32_t i = 0; i < 2; ++i) {
        uint64_t target_size = 0;
        uint32_t target_alignment = 0;
        error = gnmCreateRenderTarget(&g_renderer.targets[i], &create_info);
        if (error != GNM_ERROR_OK) return APEX_GNM_ERR_RENDER_TARGET;
        if (gnmRtGetPitch(&g_renderer.targets[i]) != width) {
            return APEX_GNM_ERR_RENDER_TARGET;
        }
        error = gnmRtCalcByteSize(
            &target_size, &target_alignment, &g_renderer.targets[i]
        );
        if (error != GNM_ERROR_OK || target_alignment == 0 ||
            target_size > (uint64_t)width * height * 4u) {
            return APEX_GNM_ERR_RENDER_TARGET;
        }
        if (((uintptr_t)framebuffers[i] & (target_alignment - 1u)) != 0) {
            return APEX_GNM_ERR_RENDER_TARGET;
        }
        gnmRtSetBaseAddr(&g_renderer.targets[i], framebuffers[i]);
    }
    return APEX_GNM_OK;
}

ApexGnmStatus apex_gnm_renderer_init(
    uint32_t width, uint32_t height, void *framebuffer0, void *framebuffer1
) {
    int result;
    ApexGnmStatus status;

    if (g_renderer.initialized) return APEX_GNM_OK;
    if (!width || !height || !framebuffer0 || !framebuffer1) {
        return APEX_GNM_ERR_ARGUMENT;
    }

    memset(&g_renderer, 0, sizeof(g_renderer));
    g_renderer.width = width;
    g_renderer.height = height;
    g_renderer.size = APEX_GNM_DIRECT_MEMORY_BYTES;

    result = sceKernelAllocateDirectMemory(
        0, (off_t)sceKernelGetDirectMemorySize(),
        (off_t)g_renderer.size, APEX_GNM_DIRECT_MEMORY_ALIGNMENT,
        APEX_GNM_MEMORY_TYPE_WC_GARLIC, &g_renderer.direct_memory
    );
    if (result < 0) {
        apex_gnm_renderer_shutdown();
        return APEX_GNM_ERR_ALLOCATE;
    }
    g_renderer.allocated = 1;

    result = sceKernelMapDirectMemory(
        &g_renderer.base, (off_t)g_renderer.size,
        APEX_GNM_PROT_CPU_READ | APEX_GNM_PROT_CPU_RW |
            APEX_GNM_PROT_GPU_READ | APEX_GNM_PROT_GPU_WRITE,
        0, g_renderer.direct_memory, APEX_GNM_DIRECT_MEMORY_ALIGNMENT
    );
    if (result < 0 || !g_renderer.base) {
        apex_gnm_renderer_shutdown();
        return APEX_GNM_ERR_MAP;
    }

    g_renderer.command_memory = gpu_alloc(
        APEX_GNM_COMMAND_BYTES, GNM_ALIGNMENT_BUFFER_BYTES
    );
    g_renderer.eop_label = (volatile uint64_t *)gpu_alloc(
        sizeof(uint64_t), sizeof(uint64_t)
    );
    if (!g_renderer.command_memory || !g_renderer.eop_label) {
        apex_gnm_renderer_shutdown();
        return APEX_GNM_ERR_GPU_MEMORY;
    }

    status = init_render_targets(width, height, framebuffer0, framebuffer1);
    if (status != APEX_GNM_OK) {
        apex_gnm_renderer_shutdown();
        return status;
    }
    status = load_vertex_shader();
    if (status != APEX_GNM_OK) {
        apex_gnm_renderer_shutdown();
        return status;
    }
    status = load_pixel_shader();
    if (status != APEX_GNM_OK) {
        apex_gnm_renderer_shutdown();
        return status;
    }

    g_renderer.initialized = 1;
    return APEX_GNM_OK;
}

static int min_int(int a, int b) {
    return a < b ? a : b;
}

static float min_float(float a, float b) {
    return a < b ? a : b;
}

static void set_gnm_viewport(
    GnmCommandBuffer *command, uint32_t left, uint32_t top,
    uint32_t right, uint32_t bottom
) {
    const int32_t width = (int32_t)(right - left);
    const int32_t height = (int32_t)(bottom - top);
    const GnmSetViewportInfo viewport = {
        .dmin = 0.0f,
        .dmax = 1.0f,
        .scale = {
            (float)width * 0.5f,
            (float)height * -0.5f,
            0.5f
        },
        .offset = {
            (float)left + (float)width * 0.5f,
            (float)top + (float)height * 0.5f,
            0.5f
        }
    };
    const GnmViewportTransformControl transform = {
        .scalex = 1,
        .offsetx = 1,
        .scaley = 1,
        .offsety = 1,
        .scalez = 1,
        .offsetz = 1,
        .perspectivedividexy = 0,
        .perspectivedividez = 0,
        .invertw = 1
    };

    gnmDrawCmdSetViewport(command, 0, &viewport);
    gnmDrawCmdSetViewportTransformControl(command, &transform);
    gnmDrawCmdSetScreenScissor(
        command, (int32_t)left, (int32_t)top,
        (int32_t)right, (int32_t)bottom
    );

    const int offset_x =
        min_int(508, (int)floorf(viewport.offset[0] / 16.0f + 0.5f)) & ~0x3;
    const int offset_y =
        min_int(508, (int)floorf(viewport.offset[1] / 16.0f + 0.5f)) & ~0x3;
    const float hw_min = -(float)((1 << 23) - 0) / (float)(1 << 8);
    const float hw_max = (float)((1 << 23) - 1) / (float)(1 << 8);
    const float guard_max_x = min_float(
        hw_max - fabsf(viewport.scale[0]) - viewport.offset[0] + offset_x * 16.0f,
        -fabsf(viewport.scale[0]) + viewport.offset[0] - offset_x * 16.0f - hw_min
    );
    const float guard_max_y = min_float(
        hw_max - fabsf(viewport.scale[1]) - viewport.offset[1] + offset_y * 16.0f,
        -fabsf(viewport.scale[1]) + viewport.offset[1] - offset_y * 16.0f - hw_min
    );

    gnmDrawCmdSetHwScreenOffset(command, offset_x, offset_y);
    gnmDrawCmdSetGuardBands(
        command,
        guard_max_x / fabsf(viewport.scale[0]),
        guard_max_y / fabsf(viewport.scale[1]),
        1.0f, 1.0f
    );
}

ApexGnmStatus apex_gnm_renderer_draw_triangle(
    uint32_t buffer_index, uint32_t left, uint32_t top,
    uint32_t width, uint32_t height, uint32_t *out_command_bytes
) {
    GnmCommandBuffer command;
    GnmPrimitiveSetup primitive_setup;
    void *dcb_addresses[1];
    uint32_t dcb_sizes[1];
    uint32_t command_bytes;
    uint32_t right;
    uint32_t bottom;
    int result;

    if (out_command_bytes) *out_command_bytes = 0;
    if (!g_renderer.initialized || buffer_index > 1 || !width || !height) {
        return APEX_GNM_ERR_ARGUMENT;
    }
    if (left > g_renderer.width || top > g_renderer.height ||
        width > g_renderer.width - left || height > g_renderer.height - top) {
        return APEX_GNM_ERR_VIEWPORT;
    }
    right = left + width;
    bottom = top + height;

    *g_renderer.eop_label = 0;
    command = gnmCmdInit(
        g_renderer.command_memory, APEX_GNM_COMMAND_BYTES, NULL, NULL
    );
    if (!command.beginptr || !command.endptr || !command.cmdptr) {
        return APEX_GNM_ERR_COMMAND_BUFFER;
    }

    gnmDrawCmdInitDefaultHardwareState(&command);
    memset(&primitive_setup, 0, sizeof(primitive_setup));
    primitive_setup.cullmode = GNM_CULL_NONE;
    primitive_setup.frontface = GNM_FACE_CCW;
    primitive_setup.frontmode = GNM_FILL_SOLID;
    primitive_setup.backmode = GNM_FILL_SOLID;
    gnmDrawCmdSetPrimitiveSetup(&command, &primitive_setup);
    gnmDrawCmdSetRenderTarget(&command, 0, &g_renderer.targets[buffer_index]);
    gnmDrawCmdSetRenderTargetMask(&command, 0x0f);
    set_gnm_viewport(&command, left, top, right, bottom);

    gnmDrawCmdSetVsShader(
        &command, &g_renderer.vertex_shader->registers, 0
    );
    gnmDrawCmdSetPsShader(&command, &g_renderer.pixel_shader->registers);
    gnmDrawCmdSetPsInputUsage(
        &command,
        gnmVsShaderExportSemanticTable(g_renderer.vertex_shader),
        g_renderer.vertex_shader->numexportsemantics,
        gnmPsShaderInputSemanticTable(g_renderer.pixel_shader),
        g_renderer.pixel_shader->numinputsemantics
    );
    gnmDrawCmdSetPrimitiveType(&command, GNM_PT_TRILIST);
    gnmDrawCmdDrawIndexAuto(&command, 3);
    gnmDrawCmdEventWriteEop(
        &command, GNM_CACHE_FLUSH_AND_INV_TS_EVENT,
        (uint64_t)(uintptr_t)g_renderer.eop_label,
        GNM_DATA_SEL_SEND_DATA64, APEX_GNM_EOP_VALUE
    );

    if ((uintptr_t)command.cmdptr < (uintptr_t)command.beginptr ||
        (uintptr_t)command.cmdptr > (uintptr_t)command.endptr) {
        return APEX_GNM_ERR_COMMAND_BUFFER;
    }
    command_bytes = (uint32_t)(
        (uintptr_t)command.cmdptr - (uintptr_t)command.beginptr
    );
    if (!command_bytes || command_bytes > APEX_GNM_COMMAND_BYTES) {
        return APEX_GNM_ERR_COMMAND_BUFFER;
    }

    dcb_addresses[0] = command.beginptr;
    dcb_sizes[0] = command_bytes;
    result = sceGnmSubmitCommandBuffers(
        1, dcb_addresses, dcb_sizes, NULL, NULL
    );
    if (result < 0) return APEX_GNM_ERR_SUBMIT;
    result = sceGnmSubmitDone();
    if (result < 0) return APEX_GNM_ERR_SUBMIT_DONE;

    for (uint32_t spin = 0; spin < APEX_GNM_WAIT_SPINS; ++spin) {
        if (*g_renderer.eop_label == APEX_GNM_EOP_VALUE) {
            if (out_command_bytes) *out_command_bytes = command_bytes;
            return APEX_GNM_OK;
        }
    }
    return APEX_GNM_ERR_GPU_TIMEOUT;
}

const char *apex_gnm_status_string(ApexGnmStatus status) {
    switch (status) {
        case APEX_GNM_OK: return "GNM TRIANGLE RENDERED AND GPU IDLE";
        case APEX_GNM_ERR_ARGUMENT: return "INVALID RENDERER ARGUMENT";
        case APEX_GNM_ERR_ALLOCATE: return "GARLIC MEMORY ALLOCATION FAILED";
        case APEX_GNM_ERR_MAP: return "GARLIC MEMORY MAP FAILED";
        case APEX_GNM_ERR_COMMAND_BUFFER: return "GNM DRAW COMMAND BUFFER INVALID";
        case APEX_GNM_ERR_SUBMIT: return "GNM COMMAND SUBMISSION FAILED";
        case APEX_GNM_ERR_SUBMIT_DONE: return "GNM SUBMIT DONE FAILED";
        case APEX_GNM_ERR_GPU_TIMEOUT: return "GPU END-OF-PIPE TIMEOUT";
        case APEX_GNM_ERR_RENDER_TARGET: return "LINEAR VIDEOOUT RENDER TARGET UNSUPPORTED";
        case APEX_GNM_ERR_SHADER_FILE: return "PS4 SHADER BINARY MISSING";
        case APEX_GNM_ERR_SHADER_FORMAT: return "PS4 SHADER BINARY INVALID";
        case APEX_GNM_ERR_GPU_MEMORY: return "GPU DIRECT MEMORY EXHAUSTED";
        case APEX_GNM_ERR_VIEWPORT: return "TRIANGLE VIEWPORT OUTSIDE FRAMEBUFFER";
        default: return "UNKNOWN GNM STATUS";
    }
}
