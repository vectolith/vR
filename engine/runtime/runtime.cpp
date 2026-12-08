#include "core_api.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

namespace {
struct RegisteredCore {
    vr_core_descriptor descriptor{};
    vr_core_callbacks callbacks{};
};

std::mutex registry_mutex;
std::vector<RegisteredCore> registry;

void clear_error(char* buffer, uint32_t capacity) {
    if (buffer != nullptr && capacity > 0) buffer[0] = '\0';
}

void set_error(char* buffer, uint32_t capacity, const char* message) {
    if (buffer == nullptr || capacity == 0) return;
    const auto length = std::min<std::size_t>(std::strlen(message), capacity - 1u);
    std::memcpy(buffer, message, length);
    buffer[length] = '\0';
}

bool valid_text(const char* value, std::size_t capacity) {
    return value != nullptr && value[0] != '\0' &&
           std::memchr(value, '\0', capacity) != nullptr;
}

const RegisteredCore* find_core_locked(const char* core_id) {
    const auto found = std::find_if(registry.begin(), registry.end(),
        [core_id](const RegisteredCore& item) {
            return std::strncmp(item.descriptor.core_id, core_id, VR_CORE_ID_CAPACITY) == 0;
        });
    return found == registry.end() ? nullptr : &*found;
}
} // namespace

struct vr_session {
    std::mutex mutex;
    vr_core_callbacks callbacks{};
    void* instance{nullptr};
    vr_session_state state{VR_SESSION_CREATED};
};

extern "C" vr_status vr_runtime_get_info(vr_runtime_info* out_info) {
    if (out_info == nullptr || out_info->struct_size < sizeof(vr_runtime_info)) {
        return VR_STATUS_INVALID_ARGUMENT;
    }
    out_info->abi_version = VR_CORE_ABI_VERSION;
    out_info->name = "vR Runtime";
    out_info->version = "0.2.0";
    out_info->registered_core_count = vr_core_count();
    return VR_STATUS_OK;
}

extern "C" vr_status vr_runtime_check_host(const vr_host_info* host_info) {
    if (host_info == nullptr || host_info->struct_size < sizeof(vr_host_info)) {
        return VR_STATUS_INVALID_ARGUMENT;
    }
    return host_info->abi_version == VR_CORE_ABI_VERSION
        ? VR_STATUS_OK : VR_STATUS_UNSUPPORTED;
}

extern "C" vr_status vr_core_register(const vr_core_descriptor* descriptor,
                                        const vr_core_callbacks* callbacks) {
    if (descriptor == nullptr || callbacks == nullptr ||
        descriptor->struct_size < sizeof(vr_core_descriptor) ||
        callbacks->struct_size < sizeof(vr_core_callbacks) ||
        descriptor->abi_version != VR_CORE_ABI_VERSION ||
        callbacks->abi_version != VR_CORE_ABI_VERSION ||
        !valid_text(descriptor->core_id, sizeof(descriptor->core_id)) ||
        !valid_text(descriptor->display_name, sizeof(descriptor->display_name)) ||
        !valid_text(descriptor->system_id, sizeof(descriptor->system_id)) ||
        !valid_text(descriptor->core_version, sizeof(descriptor->core_version)) ||
        callbacks->create == nullptr || callbacks->destroy == nullptr ||
        callbacks->load_content == nullptr || callbacks->start == nullptr ||
        callbacks->pause == nullptr || callbacks->resume == nullptr ||
        callbacks->stop == nullptr) {
        return VR_STATUS_INVALID_ARGUMENT;
    }

    std::lock_guard lock(registry_mutex);
    if (find_core_locked(descriptor->core_id) != nullptr) return VR_STATUS_ALREADY_EXISTS;
    registry.push_back(RegisteredCore{*descriptor, *callbacks});
    return VR_STATUS_OK;
}

extern "C" uint32_t vr_core_count(void) {
    std::lock_guard lock(registry_mutex);
    return static_cast<uint32_t>(registry.size());
}

extern "C" vr_status vr_core_get(uint32_t index, vr_core_descriptor* out_descriptor) {
    if (out_descriptor == nullptr || out_descriptor->struct_size < sizeof(vr_core_descriptor)) {
        return VR_STATUS_INVALID_ARGUMENT;
    }
    std::lock_guard lock(registry_mutex);
    if (index >= registry.size()) return VR_STATUS_NOT_FOUND;
    const auto size = out_descriptor->struct_size;
    *out_descriptor = registry[index].descriptor;
    out_descriptor->struct_size = size;
    return VR_STATUS_OK;
}

extern "C" vr_status vr_session_create(const char* core_id, vr_session** out_session) {
    if (core_id == nullptr || core_id[0] == '\0' || out_session == nullptr) {
        return VR_STATUS_INVALID_ARGUMENT;
    }
    *out_session = nullptr;

    vr_core_callbacks callbacks{};
    {
        std::lock_guard lock(registry_mutex);
        const auto* core = find_core_locked(core_id);
        if (core == nullptr) return VR_STATUS_NOT_FOUND;
        callbacks = core->callbacks;
    }

    auto session = std::unique_ptr<vr_session>(new (std::nothrow) vr_session{});
    if (!session) return VR_STATUS_INTERNAL_ERROR;
    session->callbacks = callbacks;
    session->instance = callbacks.create();
    if (session->instance == nullptr) return VR_STATUS_INTERNAL_ERROR;
    *out_session = session.release();
    return VR_STATUS_OK;
}

extern "C" vr_status vr_session_load_content(vr_session* session, const char* content_uri,
                                               char* error_buffer, uint32_t error_capacity) {
    clear_error(error_buffer, error_capacity);
    if (session == nullptr || content_uri == nullptr || content_uri[0] == '\0') return VR_STATUS_INVALID_ARGUMENT;
    std::lock_guard lock(session->mutex);
    if (session->state != VR_SESSION_CREATED && session->state != VR_SESSION_STOPPED) return VR_STATUS_INVALID_STATE;
    const auto status = session->callbacks.load_content(session->instance, content_uri, error_buffer, error_capacity);
    if (status == VR_STATUS_OK) session->state = VR_SESSION_CONTENT_LOADED;
    else session->state = VR_SESSION_FAULTED;
    return status;
}

extern "C" vr_status vr_session_start(vr_session* session, char* error_buffer, uint32_t error_capacity) {
    clear_error(error_buffer, error_capacity);
    if (session == nullptr) return VR_STATUS_INVALID_ARGUMENT;
    std::lock_guard lock(session->mutex);
    if (session->state != VR_SESSION_CONTENT_LOADED && session->state != VR_SESSION_STOPPED) return VR_STATUS_INVALID_STATE;
    const auto status = session->callbacks.start(session->instance, error_buffer, error_capacity);
    session->state = status == VR_STATUS_OK ? VR_SESSION_RUNNING : VR_SESSION_FAULTED;
    return status;
}

extern "C" vr_status vr_session_pause(vr_session* session, char* error_buffer, uint32_t error_capacity) {
    clear_error(error_buffer, error_capacity);
    if (session == nullptr) return VR_STATUS_INVALID_ARGUMENT;
    std::lock_guard lock(session->mutex);
    if (session->state != VR_SESSION_RUNNING) return VR_STATUS_INVALID_STATE;
    const auto status = session->callbacks.pause(session->instance, error_buffer, error_capacity);
    session->state = status == VR_STATUS_OK ? VR_SESSION_PAUSED : VR_SESSION_FAULTED;
    return status;
}

extern "C" vr_status vr_session_resume(vr_session* session, char* error_buffer, uint32_t error_capacity) {
    clear_error(error_buffer, error_capacity);
    if (session == nullptr) return VR_STATUS_INVALID_ARGUMENT;
    std::lock_guard lock(session->mutex);
    if (session->state != VR_SESSION_PAUSED) return VR_STATUS_INVALID_STATE;
    const auto status = session->callbacks.resume(session->instance, error_buffer, error_capacity);
    session->state = status == VR_STATUS_OK ? VR_SESSION_RUNNING : VR_SESSION_FAULTED;
    return status;
}

extern "C" vr_status vr_session_stop(vr_session* session, char* error_buffer, uint32_t error_capacity) {
    clear_error(error_buffer, error_capacity);
    if (session == nullptr) return VR_STATUS_INVALID_ARGUMENT;
    std::lock_guard lock(session->mutex);
    if (session->state != VR_SESSION_RUNNING && session->state != VR_SESSION_PAUSED &&
        session->state != VR_SESSION_CONTENT_LOADED && session->state != VR_SESSION_FAULTED) {
        return VR_STATUS_INVALID_STATE;
    }
    const auto status = session->callbacks.stop(session->instance, error_buffer, error_capacity);
    session->state = status == VR_STATUS_OK ? VR_SESSION_STOPPED : VR_SESSION_FAULTED;
    return status;
}

extern "C" vr_status vr_session_get_state(vr_session* session, vr_session_state* out_state) {
    if (session == nullptr || out_state == nullptr) return VR_STATUS_INVALID_ARGUMENT;
    std::lock_guard lock(session->mutex);
    *out_state = session->state;
    return VR_STATUS_OK;
}

extern "C" void vr_session_destroy(vr_session* session) {
    if (session == nullptr) return;
    {
        std::lock_guard lock(session->mutex);
        if (session->instance != nullptr) {
            if (session->state == VR_SESSION_RUNNING || session->state == VR_SESSION_PAUSED ||
                session->state == VR_SESSION_CONTENT_LOADED || session->state == VR_SESSION_FAULTED) {
                char error[VR_CORE_ERROR_CAPACITY]{};
                (void)session->callbacks.stop(session->instance, error, sizeof(error));
            }
            session->callbacks.destroy(session->instance);
            session->instance = nullptr;
        }
    }
    delete session;
}
