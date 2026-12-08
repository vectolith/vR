#include "core_api.h"

#include <cstddef>

namespace {
constexpr uint64_t kKnownHostCapabilities = 0;
}

extern "C" vr_status vr_runtime_get_info(vr_runtime_info* out_info) {
    if (out_info == nullptr || out_info->struct_size < sizeof(vr_runtime_info)) {
        return VR_STATUS_INVALID_ARGUMENT;
    }

    out_info->abi_version = VR_CORE_ABI_VERSION;
    out_info->name = "vR Runtime";
    out_info->version = "0.1.0";
    out_info->registered_core_count = 0;
    return VR_STATUS_OK;
}

extern "C" vr_status vr_runtime_check_host(const vr_host_info* host_info) {
    if (host_info == nullptr || host_info->struct_size < sizeof(vr_host_info)) {
        return VR_STATUS_INVALID_ARGUMENT;
    }
    if (host_info->abi_version != VR_CORE_ABI_VERSION) {
        return VR_STATUS_UNSUPPORTED;
    }
    (void)kKnownHostCapabilities;
    return VR_STATUS_OK;
}
