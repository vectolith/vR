#include "core_api.h"

#include <cstdlib>
#include <cstring>
#include <iostream>

namespace {
int failures = 0;
struct MockCore { bool loaded{false}; bool running{false}; };

void* mock_create() { return new MockCore{}; }
void mock_destroy(void* value) { delete static_cast<MockCore*>(value); }
vr_status mock_load(void* value, const char* uri, char*, uint32_t) {
    if (uri == nullptr || std::strstr(uri, "://") == nullptr) return VR_STATUS_INVALID_ARGUMENT;
    static_cast<MockCore*>(value)->loaded = true;
    return VR_STATUS_OK;
}
vr_status mock_start(void* value, char*, uint32_t) {
    auto* core = static_cast<MockCore*>(value);
    if (!core->loaded) return VR_STATUS_INVALID_STATE;
    core->running = true;
    return VR_STATUS_OK;
}
vr_status mock_pause(void* value, char*, uint32_t) {
    static_cast<MockCore*>(value)->running = false;
    return VR_STATUS_OK;
}
vr_status mock_resume(void* value, char*, uint32_t) {
    static_cast<MockCore*>(value)->running = true;
    return VR_STATUS_OK;
}
vr_status mock_stop(void* value, char*, uint32_t) {
    static_cast<MockCore*>(value)->running = false;
    return VR_STATUS_OK;
}
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
}

int main() {
    vr_core_descriptor descriptor{};
    descriptor.struct_size = sizeof(descriptor);
    descriptor.abi_version = VR_CORE_ABI_VERSION;
    std::strncpy(descriptor.core_id, "org.vectolith.vr.mock-psp", sizeof(descriptor.core_id) - 1);
    std::strncpy(descriptor.display_name, "Mock PSP Core", sizeof(descriptor.display_name) - 1);
    std::strncpy(descriptor.system_id, "psp", sizeof(descriptor.system_id) - 1);
    std::strncpy(descriptor.core_version, "test", sizeof(descriptor.core_version) - 1);

    vr_core_callbacks callbacks{};
    callbacks.struct_size = sizeof(callbacks);
    callbacks.abi_version = VR_CORE_ABI_VERSION;
    callbacks.create = mock_create;
    callbacks.destroy = mock_destroy;
    callbacks.load_content = mock_load;
    callbacks.start = mock_start;
    callbacks.pause = mock_pause;
    callbacks.resume = mock_resume;
    callbacks.stop = mock_stop;

    expect(vr_core_register(&descriptor, &callbacks) == VR_STATUS_OK, "register mock core");
    expect(vr_core_register(&descriptor, &callbacks) == VR_STATUS_ALREADY_EXISTS, "reject duplicate core id");
    expect(vr_core_count() == 1, "core registry count");

    vr_core_descriptor listed{};
    listed.struct_size = sizeof(listed);
    expect(vr_core_get(0, &listed) == VR_STATUS_OK, "enumerate core");
    expect(std::strcmp(listed.system_id, "psp") == 0, "enumerated system id");

    vr_session* session = nullptr;
    expect(vr_session_create("org.vectolith.vr.missing", &session) == VR_STATUS_NOT_FOUND, "unknown core rejected");
    expect(vr_session_create("org.vectolith.vr.mock-psp", &session) == VR_STATUS_OK && session != nullptr, "create mock session");

    vr_session_state state = VR_SESSION_FAULTED;
    char error[VR_CORE_ERROR_CAPACITY]{};
    expect(vr_session_get_state(session, &state) == VR_STATUS_OK && state == VR_SESSION_CREATED, "initial session state");
    expect(vr_session_start(session, error, sizeof(error)) == VR_STATUS_INVALID_STATE, "cannot start before content load");
    expect(vr_session_load_content(session, "file:///home/test.iso", error, sizeof(error)) == VR_STATUS_OK, "load content");
    expect(vr_session_get_state(session, &state) == VR_STATUS_OK && state == VR_SESSION_CONTENT_LOADED, "content loaded state");
    expect(vr_session_start(session, error, sizeof(error)) == VR_STATUS_OK, "start session");
    expect(vr_session_pause(session, error, sizeof(error)) == VR_STATUS_OK, "pause session");
    expect(vr_session_get_state(session, &state) == VR_STATUS_OK && state == VR_SESSION_PAUSED, "paused state");
    expect(vr_session_resume(session, error, sizeof(error)) == VR_STATUS_OK, "resume session");
    expect(vr_session_stop(session, error, sizeof(error)) == VR_STATUS_OK, "stop session");
    expect(vr_session_get_state(session, &state) == VR_STATUS_OK && state == VR_SESSION_STOPPED, "stopped state");
    expect(vr_session_load_content(session, "file:///home/test.iso", error, sizeof(error)) == VR_STATUS_OK, "reload content after stop");
    vr_session_destroy(session);

    if (failures != 0) {
        std::cerr << failures << " runtime test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All runtime lifecycle tests passed\n";
    return EXIT_SUCCESS;
}
