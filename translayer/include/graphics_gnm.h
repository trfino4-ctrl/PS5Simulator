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
    APEX_GNM_ERR_GPU_TIMEOUT = -1606
} ApexGnmStatus;

/*
 * Submit a bounded GNM command buffer to the PS4 GPU and wait for an
 * end-of-pipe marker. The command buffer contains a zero-count draw:
 * this validates allocation, command encoding, submission and completion,
 * but it does not render pixels or create a graphics pipeline.
 */
ApexGnmStatus apex_gnm_run_submission_smoke(uint32_t *out_command_bytes);
const char *apex_gnm_status_string(ApexGnmStatus status);

#ifdef __cplusplus
}
#endif

#endif
