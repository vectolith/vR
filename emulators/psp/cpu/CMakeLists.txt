add_library(vr_psp_cpu STATIC
        mips_cpu.cpp
        psp_vfpu_decode.cpp
        psp_vfpu_exec.cpp
    psp_cop0.cpp
    psp_kernel.cpp
    psp_timer.cpp
    psp_vfpu.cpp
    ../hw/psp_dmac.cpp
    ../io/psp_vfs.cpp
)

target_include_directories(vr_psp_cpu PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${CMAKE_CURRENT_SOURCE_DIR}/../io
)

target_link_libraries(vr_psp_cpu PUBLIC vr_psp_memory)
target_compile_features(vr_psp_cpu PUBLIC cxx_std_20)
target_compile_options(vr_psp_cpu PRIVATE -Wall -Wextra -Wpedantic)
