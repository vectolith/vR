add_library(vr_core_runtime STATIC
    runtime.cpp
)

target_include_directories(vr_core_runtime PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(vr_core_runtime PUBLIC cxx_std_20)
target_compile_options(vr_core_runtime PRIVATE -Wall -Wextra -Wpedantic)
