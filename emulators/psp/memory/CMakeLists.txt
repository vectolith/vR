add_library(vr_psp_memory STATIC
    psp_memory.cpp
)

target_include_directories(vr_psp_memory PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(vr_psp_memory PUBLIC cxx_std_20)
target_compile_options(vr_psp_memory PRIVATE -Wall -Wextra -Wpedantic)
