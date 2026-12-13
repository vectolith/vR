find_package(ZLIB REQUIRED)

add_library(vr_psp_storage STATIC
    psp_block_source.cpp
    psp_cso_block_source.cpp
    psp_file_block_source.cpp
)

target_link_libraries(vr_psp_storage PUBLIC ZLIB::ZLIB)

target_include_directories(vr_psp_storage PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(vr_psp_storage PUBLIC cxx_std_20)
target_compile_options(vr_psp_storage PRIVATE -Wall -Wextra -Wpedantic)
