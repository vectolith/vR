add_library(vr_psp_ge STATIC
        psp_ge.cpp
        psp_ge_lighting.cpp
        psp_ge_raster.cpp
    psp_ge_registers.cpp
    psp_ge_target.cpp
    psp_ge_transform.cpp
    psp_ge_texture.cpp
    psp_ge_vertex.cpp
)

target_include_directories(vr_psp_ge PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(vr_psp_ge PUBLIC cxx_std_20)
target_link_libraries(vr_psp_ge PUBLIC vr_psp_memory)
target_compile_options(vr_psp_ge PRIVATE -Wall -Wextra -Wpedantic)
