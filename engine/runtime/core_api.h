#ifndef VR_CORE_API_H
#define VR_CORE_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define VR_CORE_ABI_VERSION 1u
#define VR_CORE_ID_CAPACITY 64u
#define VR_CORE_NAME_CAPACITY 128u
#define VR_CORE_SYSTEM_CAPACITY 16u
#define VR_CORE_VERSION_CAPACITY 32u
#define VR_CORE_ERROR_CAPACITY 256u

typedef enum vr_status {
    VR_STATUS_OK = 0,
    VR_STATUS_INVALID_ARGUMENT = 1,
    VR_STATUS_UNSUPPORTED = 2,
    VR_STATUS_INTERNAL_ERROR = 3,
    VR_STATUS_NOT_FOUND = 4,
    VR_STATUS_ALREADY_EXISTS = 5,
    VR_STATUS_INVALID_STATE = 6,
    VR_STATUS_BUFFER_TOO_SMALL = 7
} vr_status;

typedef enum vr_session_state {
    VR_SESSION_CREATED = 0,
    VR_SESSION_CONTENT_LOADED = 1,
    VR_SESSION_RUNNING = 2,
    VR_SESSION_PAUSED = 3,
    VR_SESSION_STOPPED = 4,
    VR_SESSION_FAULTED = 5
} vr_session_state;

typedef struct vr_core_descriptor {
    uint32_t struct_size;
    uint32_t abi_version;
    char core_id[VR_CORE_ID_CAPACITY];
    char display_name[VR_CORE_NAME_CAPACITY];
    char system_id[VR_CORE_SYSTEM_CAPACITY];
    char core_version[VR_CORE_VERSION_CAPACITY];
} vr_core_descriptor;

typedef struct vr_core_callbacks {
    uint32_t struct_size;
    uint32_t abi_version;
    void* (*create)(void);
    void (*destroy)(void* instance);
    vr_status (*load_content)(void* instance, const char* content_uri,
                              char* error_buffer, uint32_t error_capacity);
    vr_status (*start)(void* instance, char* error_buffer, uint32_t error_capacity);
    vr_status (*pause)(void* instance, char* error_buffer, uint32_t error_capacity);
    vr_status (*resume)(void* instance, char* error_buffer, uint32_t error_capacity);
    vr_status (*stop)(void* instance, char* error_buffer, uint32_t error_capacity);
} vr_core_callbacks;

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

typedef struct vr_session vr_session;

vr_status vr_runtime_get_info(vr_runtime_info* out_info);
vr_status vr_runtime_check_host(const vr_host_info* host_info);

vr_status vr_core_register(const vr_core_descriptor* descriptor,
                           const vr_core_callbacks* callbacks);
uint32_t vr_core_count(void);
vr_status vr_core_get(uint32_t index, vr_core_descriptor* out_descriptor);

vr_status vr_session_create(const char* core_id, vr_session** out_session);
vr_status vr_session_load_content(vr_session* session, const char* content_uri,
                                  char* error_buffer, uint32_t error_capacity);
vr_status vr_session_start(vr_session* session, char* error_buffer, uint32_t error_capacity);
vr_status vr_session_pause(vr_session* session, char* error_buffer, uint32_t error_capacity);
vr_status vr_session_resume(vr_session* session, char* error_buffer, uint32_t error_capacity);
vr_status vr_session_stop(vr_session* session, char* error_buffer, uint32_t error_capacity);
vr_status vr_session_get_state(vr_session* session, vr_session_state* out_state);
void vr_session_destroy(vr_session* session);

#ifdef __cplusplus
}
#endif

#endif
