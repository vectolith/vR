add_library(vr_psp_container STATIC
    psp_pbp.cpp
    psp_sfo.cpp
)

target_include_directories(vr_psp_container PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(vr_psp_container PUBLIC cxx_std_20)
target_compile_options(vr_psp_container PRIVATE -Wall -Wextra -Wpedantic)
