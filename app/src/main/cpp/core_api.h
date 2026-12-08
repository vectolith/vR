#ifndef VR_CORE_API_H
#define VR_CORE_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VR_CORE_ABI_VERSION 1u

typedef enum vr_status {
    VR_STATUS_OK = 0,
    VR_STATUS_INVALID_ARGUMENT = 1,
    VR_STATUS_UNSUPPORTED = 2,
    VR_STATUS_INTERNAL_ERROR = 3
} vr_status;

typedef struct vr_host_info {
    uint32_t struct_size;
    uint32_t abi_version;
    uint64_t capability_flags;
} vr_host_info;

typedef struct vr_runtime_info {
    uint32_t struct_size;
    uint32_t abi_version;
    const char* name;
    const char* version;
    uint32_t registered_core_count;
} vr_runtime_info;

/*
 * Runtime bootstrap only. This does not emulate a console or load game content.
 * Future emulator cores must implement the versioned core contract separately.
 */
vr_status vr_runtime_get_info(vr_runtime_info* out_info);
vr_status vr_runtime_check_host(const vr_host_info* host_info);

#ifdef __cplusplus
}
#endif

#endif
