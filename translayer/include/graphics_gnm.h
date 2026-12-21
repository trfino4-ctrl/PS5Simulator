#ifndef APEX_GRAPHICS_GNM_H
#define APEX_GRAPHICS_GNM_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    APEX_GNM_OK = 0,
    APEX_GNM_ERR_ARGUMENT = -1600,
    APEX_GNM_ERR_ALLOCATE = -1601,
    APEX_GNM_ERR_MAP = -1602,
    APEX_GNM_ERR_COMMAND_BUFFER = -1603,
    APEX_GNM_ERR_SUBMIT = -1604,
    APEX_GNM_ERR_SUBMIT_DONE = -1605,
    APEX_GNM_ERR_GPU_TIMEOUT = -1606,
    APEX_GNM_ERR_RENDER_TARGET = -1607,
    APEX_GNM_ERR_SHADER_FILE = -1608,
    APEX_GNM_ERR_SHADER_FORMAT = -1609,
    APEX_GNM_ERR_GPU_MEMORY = -1610,
    APEX_GNM_ERR_VIEWPORT = -1611
} ApexGnmStatus;

/* Build GNM render-target views over both existing linear VideoOut buffers
 * and load a PS4-base vertex/pixel shader pair from /app0/assets/shaders. */
ApexGnmStatus apex_gnm_renderer_init(
    uint32_t width, uint32_t height, void *framebuffer0, void *framebuffer1
);

/* Draw a three-vertex GNM triangle into the selected VideoOut buffer.
 * VideoOut flip must be submitted only after this function returns. */
ApexGnmStatus apex_gnm_renderer_draw_triangle(
    uint32_t buffer_index, uint32_t left, uint32_t top,
    uint32_t width, uint32_t height, uint32_t *out_command_bytes
);

/* Safe to call whether initialization succeeded or failed part-way through. */
void apex_gnm_renderer_shutdown(void);
const char *apex_gnm_status_string(ApexGnmStatus status);

#ifdef __cplusplus
}
#endif
#endif
