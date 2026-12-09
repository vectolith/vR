add_library(vr_psp_container STATIC
    psp_pbp.cpp
    psp_iso9660.cpp
    psp_iso_elf_loader.cpp
    psp_sfo.cpp
    psp_pbp_elf_loader.cpp
)

target_include_directories(vr_psp_container PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_features(vr_psp_container PUBLIC cxx_std_20)
target_link_libraries(vr_psp_container PUBLIC vr_psp_loader vr_psp_storage)
target_compile_options(vr_psp_container PRIVATE -Wall -Wextra -Wpedantic)
