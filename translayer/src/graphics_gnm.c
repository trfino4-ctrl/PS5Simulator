#include "graphics_gnm.h"

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include <orbis/libkernel.h>

#include "gnm_commandbuffer.h"
#include "gnm_drawcommandbuffer.h"
#include "gnmdriver.h"
#include "gnm_types.h"

#define APEX_GNM_DIRECT_MEMORY_BYTES (2u * 1024u * 1024u)
#define APEX_GNM_DIRECT_MEMORY_ALIGNMENT (2u * 1024u * 1024u)
#define APEX_GNM_COMMAND_DWORDS 4096u
#define APEX_GNM_MEMORY_TYPE_WC_GARLIC 3
#define APEX_GNM_PROT_CPU_READ 0x01
#define APEX_GNM_PROT_CPU_RW 0x02
#define APEX_GNM_PROT_GPU_READ 0x10
#define APEX_GNM_PROT_GPU_WRITE 0x20
#define APEX_GNM_EOP_VALUE UINT64_C(0x4f50474e534d4b45)
#define APEX_GNM_WAIT_SPINS 100000000u

static void release_gpu_memory(void *mapped, off_t direct_memory, int allocated) {
    if (mapped) {
        (void)sceKernelMunmap(mapped, APEX_GNM_DIRECT_MEMORY_BYTES);
    }
    if (allocated) {
        (void)sceKernelReleaseDirectMemory(direct_memory, APEX_GNM_DIRECT_MEMORY_BYTES);
    }
}

ApexGnmStatus apex_gnm_run_submission_smoke(uint32_t *out_command_bytes) {
    void *mapped = NULL;
    off_t direct_memory = 0;
    int allocated = 0;
    int result;
    volatile uint64_t *eop_label;
    GnmCommandBuffer command;
    void *dcb_addresses[1];
    uint32_t dcb_sizes[1];
    uint32_t command_bytes;
    ApexGnmStatus status = APEX_GNM_ERR_ARGUMENT;

    if (out_command_bytes) {
        *out_command_bytes = 0;
    }

    result = sceKernelAllocateDirectMemory(
        0, (off_t)sceKernelGetDirectMemorySize(),
        APEX_GNM_DIRECT_MEMORY_BYTES, APEX_GNM_DIRECT_MEMORY_ALIGNMENT,
        APEX_GNM_MEMORY_TYPE_WC_GARLIC, &direct_memory
    );
    if (result < 0) {
        return APEX_GNM_ERR_ALLOCATE;
    }
    allocated = 1;

    result = sceKernelMapDirectMemory(
        &mapped, APEX_GNM_DIRECT_MEMORY_BYTES,
        APEX_GNM_PROT_CPU_READ | APEX_GNM_PROT_CPU_RW |
            APEX_GNM_PROT_GPU_READ | APEX_GNM_PROT_GPU_WRITE,
        0, direct_memory, APEX_GNM_DIRECT_MEMORY_ALIGNMENT
    );
    if (result < 0 || !mapped) {
        release_gpu_memory(mapped, direct_memory, allocated);
        return APEX_GNM_ERR_MAP;
    }

    eop_label = (volatile uint64_t *)(
        (uint8_t *)mapped + APEX_GNM_DIRECT_MEMORY_BYTES - sizeof(uint64_t)
    );
    *eop_label = 0;

    command = sceGnmCmdInit(
        mapped, APEX_GNM_COMMAND_DWORDS * (uint32_t)sizeof(uint32_t),
        NULL, NULL
    );
    if (!command.beginptr || !command.endptr || !command.cmdptr ||
        command.sizedwords != APEX_GNM_COMMAND_DWORDS) {
        status = APEX_GNM_ERR_COMMAND_BUFFER;
        goto cleanup;
    }

    sceGnmDrawCmdInitDefaultHardwareState(&command);
    sceGnmDrawCmdDrawIndexAuto(&command, 0);
    sceGnmDrawCmdEventWriteEop(
        &command, GNM_CACHE_FLUSH_AND_INV_TS_EVENT,
        (uint64_t)(uintptr_t)eop_label,
        GNM_DATA_SEL_SEND_DATA64, APEX_GNM_EOP_VALUE
    );

    if ((uintptr_t)command.cmdptr < (uintptr_t)command.beginptr ||
        (uintptr_t)command.cmdptr > (uintptr_t)command.endptr) {
        status = APEX_GNM_ERR_COMMAND_BUFFER;
        goto cleanup;
    }

    command_bytes = (uint32_t)(
        (uintptr_t)command.cmdptr - (uintptr_t)command.beginptr
    );
    if (command_bytes == 0 ||
        command_bytes > APEX_GNM_COMMAND_DWORDS * sizeof(uint32_t)) {
        status = APEX_GNM_ERR_COMMAND_BUFFER;
        goto cleanup;
    }

    dcb_addresses[0] = command.beginptr;
    dcb_sizes[0] = command_bytes;
    result = sceGnmSubmitCommandBuffers(
        1, dcb_addresses, dcb_sizes, NULL, NULL
    );
    if (result < 0) {
        status = APEX_GNM_ERR_SUBMIT;
        goto cleanup;
    }

    result = sceGnmSubmitDone();
    if (result < 0) {
        status = APEX_GNM_ERR_SUBMIT_DONE;
        goto cleanup;
    }

    for (uint32_t spin = 0; spin < APEX_GNM_WAIT_SPINS; ++spin) {
        if (*eop_label == APEX_GNM_EOP_VALUE) {
            if (out_command_bytes) {
                *out_command_bytes = command_bytes;
            }
            status = APEX_GNM_OK;
            goto cleanup;
        }
    }

    status = APEX_GNM_ERR_GPU_TIMEOUT;

cleanup:
    release_gpu_memory(mapped, direct_memory, allocated);
    return status;
}

const char *apex_gnm_status_string(ApexGnmStatus status) {
    switch (status) {
        case APEX_GNM_OK: return "GPU COMMAND COMPLETED";
        case APEX_GNM_ERR_ARGUMENT: return "INVALID TEST ARGUMENT";
        case APEX_GNM_ERR_ALLOCATE: return "GARLIC MEMORY ALLOCATION FAILED";
        case APEX_GNM_ERR_MAP: return "GARLIC MEMORY MAP FAILED";
        case APEX_GNM_ERR_COMMAND_BUFFER: return "GNM COMMAND BUFFER INVALID";
        case APEX_GNM_ERR_SUBMIT: return "GNM COMMAND SUBMISSION FAILED";
        case APEX_GNM_ERR_SUBMIT_DONE: return "GNM SUBMIT DONE FAILED";
        case APEX_GNM_ERR_GPU_TIMEOUT: return "GPU END-OF-PIPE TIMEOUT";
        default: return "UNKNOWN GNM STATUS";
    }
}
