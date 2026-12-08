cmake_minimum_required(VERSION 3.22.1)
project(vr_runtime LANGUAGES C CXX)

get_filename_component(VR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../" ABSOLUTE)
add_subdirectory("${VR_ROOT}/emulators/psp/memory" "${CMAKE_CURRENT_BINARY_DIR}/psp_memory")
add_subdirectory("${VR_ROOT}/emulators/psp/loader" "${CMAKE_CURRENT_BINARY_DIR}/psp_loader")
add_subdirectory("${VR_ROOT}/emulators/psp/storage" "${CMAKE_CURRENT_BINARY_DIR}/psp_storage")
add_subdirectory("${VR_ROOT}/emulators/psp/container" "${CMAKE_CURRENT_BINARY_DIR}/psp_container")
add_subdirectory("${VR_ROOT}/emulators/psp/cpu" "${CMAKE_CURRENT_BINARY_DIR}/psp_cpu")
add_subdirectory("${VR_ROOT}/engine/runtime" "${CMAKE_CURRENT_BINARY_DIR}/core_runtime")

add_library(vr_runtime SHARED
    jni_bridge.cpp
)

target_include_directories(vr_runtime PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    "${VR_ROOT}/engine/runtime"
)

target_compile_features(vr_runtime PRIVATE cxx_std_20)
target_compile_options(vr_runtime PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(vr_runtime PRIVATE vr_psp_cpu vr_psp_loader vr_psp_container vr_psp_storage vr_core_runtime)
