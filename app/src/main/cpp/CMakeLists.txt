cmake_minimum_required(VERSION 3.22.1)
project(vr_runtime LANGUAGES C CXX)

add_library(vr_runtime SHARED
    runtime.cpp
    jni_bridge.cpp
)

target_include_directories(vr_runtime PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(vr_runtime PRIVATE cxx_std_20)
target_compile_options(vr_runtime PRIVATE -Wall -Wextra -Wpedantic)
