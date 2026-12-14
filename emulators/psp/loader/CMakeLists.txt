add_library(vr_psp_loader STATIC
                psp_elf_imports.cpp
                psp_nid.cpp
                psp_elf_loader.cpp
                    psp_prx.cpp
                    psp_kirk.cpp
        psp_elf_relocations.cpp
)

target_include_directories(vr_psp_loader PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../cpu
)

target_link_libraries(vr_psp_loader PUBLIC vr_psp_memory)
target_compile_features(vr_psp_loader PUBLIC cxx_std_20)
target_compile_options(vr_psp_loader PRIVATE -Wall -Wextra -Wpedantic)
