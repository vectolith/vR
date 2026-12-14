add_executable(vr_psp_storage_tests
    psp_storage_tests.cpp
)

target_link_libraries(vr_psp_storage_tests PRIVATE vr_psp_storage)
target_compile_features(vr_psp_storage_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_storage_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_storage_tests COMMAND vr_psp_storage_tests)

add_executable(vr_psp_cpu_tests
    psp_cpu_tests.cpp
)

target_link_libraries(vr_psp_cpu_tests PRIVATE vr_psp_cpu)
target_compile_features(vr_psp_cpu_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_cpu_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_cpu_tests COMMAND vr_psp_cpu_tests)

add_executable(vr_runtime_tests
    runtime_tests.cpp
)

target_link_libraries(vr_runtime_tests PRIVATE vr_core_runtime)
target_compile_features(vr_runtime_tests PRIVATE cxx_std_20)
target_compile_options(vr_runtime_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_runtime_tests COMMAND vr_runtime_tests)

add_executable(vr_psp_memory_tests
    psp_memory_tests.cpp
)

target_link_libraries(vr_psp_memory_tests PRIVATE vr_psp_memory)
target_compile_features(vr_psp_memory_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_memory_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_memory_tests COMMAND vr_psp_memory_tests)

add_executable(vr_psp_elf_loader_tests
    psp_elf_loader_tests.cpp
)

target_link_libraries(vr_psp_elf_loader_tests PRIVATE vr_psp_loader vr_psp_cpu)
target_compile_features(vr_psp_elf_loader_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_elf_loader_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_elf_loader_tests COMMAND vr_psp_elf_loader_tests)

add_executable(vr_psp_elf_imports_tests
    psp_elf_imports_tests.cpp
)
target_link_libraries(vr_psp_elf_imports_tests PRIVATE vr_psp_loader)
target_compile_features(vr_psp_elf_imports_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_elf_imports_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_elf_imports_tests COMMAND vr_psp_elf_imports_tests)

add_executable(vr_psp_pbp_tests
    psp_pbp_tests.cpp
)

target_link_libraries(vr_psp_pbp_tests PRIVATE vr_psp_container)
target_compile_features(vr_psp_pbp_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_pbp_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_pbp_tests COMMAND vr_psp_pbp_tests)

add_executable(vr_psp_sfo_tests
    psp_sfo_tests.cpp
)

target_link_libraries(vr_psp_sfo_tests PRIVATE vr_psp_container)
target_compile_features(vr_psp_sfo_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_sfo_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_sfo_tests COMMAND vr_psp_sfo_tests)

add_executable(vr_psp_pbp_elf_loader_tests
    psp_pbp_elf_loader_tests.cpp
)

target_link_libraries(vr_psp_pbp_elf_loader_tests PRIVATE vr_psp_container vr_psp_cpu)
target_compile_features(vr_psp_pbp_elf_loader_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_pbp_elf_loader_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_pbp_elf_loader_tests COMMAND vr_psp_pbp_elf_loader_tests)

add_executable(vr_psp_iso9660_tests
    psp_iso9660_tests.cpp
)

target_link_libraries(vr_psp_iso9660_tests PRIVATE vr_psp_container)
target_compile_features(vr_psp_iso9660_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_iso9660_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_iso9660_tests COMMAND vr_psp_iso9660_tests)

add_executable(vr_psp_iso_elf_loader_tests
    psp_iso_elf_loader_tests.cpp
)

target_link_libraries(vr_psp_iso_elf_loader_tests PRIVATE vr_psp_container)
target_compile_features(vr_psp_iso_elf_loader_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_iso_elf_loader_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_iso_elf_loader_tests COMMAND vr_psp_iso_elf_loader_tests)

add_executable(vr_psp_ge_tests
    psp_ge_tests.cpp
)

target_link_libraries(vr_psp_ge_tests PRIVATE vr_psp_ge)
target_compile_features(vr_psp_ge_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_ge_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_ge_tests COMMAND vr_psp_ge_tests)

add_executable(vr_psp_kernel_tests
    psp_kernel_tests.cpp
)

target_link_libraries(vr_psp_kernel_tests PRIVATE vr_psp_cpu)
target_compile_features(vr_psp_kernel_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_kernel_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_kernel_tests COMMAND vr_psp_kernel_tests)

add_executable(vr_psp_io_dir_tests psp_io_dir_tests.cpp)
target_link_libraries(vr_psp_io_dir_tests PRIVATE vr_psp_cpu vr_psp_memory)
target_compile_options(vr_psp_io_dir_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_io_dir_tests COMMAND vr_psp_io_dir_tests)

add_executable(vr_psp_nid_tests psp_nid_tests.cpp)
target_link_libraries(vr_psp_nid_tests PRIVATE vr_psp_loader)
target_compile_options(vr_psp_nid_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_nid_tests COMMAND vr_psp_nid_tests)

add_executable(vr_psp_vfpu_tests psp_vfpu_tests.cpp)
target_link_libraries(vr_psp_vfpu_tests PRIVATE vr_psp_cpu vr_psp_memory)
target_compile_options(vr_psp_vfpu_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_vfpu_tests COMMAND vr_psp_vfpu_tests)

add_executable(vr_psp_vfpu_thread_tests psp_vfpu_thread_tests.cpp)
target_link_libraries(vr_psp_vfpu_thread_tests PRIVATE vr_psp_cpu vr_psp_memory)
target_compile_options(vr_psp_vfpu_thread_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_vfpu_thread_tests COMMAND vr_psp_vfpu_thread_tests)

add_executable(vr_psp_cso_tests
    psp_cso_tests.cpp
)

target_link_libraries(vr_psp_cso_tests PRIVATE vr_psp_storage)
target_compile_features(vr_psp_cso_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_cso_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_cso_tests COMMAND vr_psp_cso_tests)

add_executable(vr_psp_vfs_tests
    psp_vfs_tests.cpp
)
target_link_libraries(vr_psp_vfs_tests PRIVATE vr_psp_cpu)
target_compile_features(vr_psp_vfs_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_vfs_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME vr_psp_vfs_tests COMMAND vr_psp_vfs_tests)

add_executable(vr_psp_kernel_sync_tests
    psp_kernel_sync_tests.cpp
)
target_link_libraries(vr_psp_kernel_sync_tests PRIVATE vr_psp_cpu)
target_compile_features(vr_psp_kernel_sync_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_kernel_sync_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME vr_psp_kernel_sync_tests COMMAND vr_psp_kernel_sync_tests)

add_executable(vr_psp_kernel_pipe_callback_tests
    psp_kernel_pipe_callback_tests.cpp
)
target_link_libraries(vr_psp_kernel_pipe_callback_tests PRIVATE vr_psp_cpu)
target_compile_features(vr_psp_kernel_pipe_callback_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_kernel_pipe_callback_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME vr_psp_kernel_pipe_callback_tests COMMAND vr_psp_kernel_pipe_callback_tests)

add_executable(vr_psp_acceptance_tests
    psp_acceptance_tests.cpp
)
target_link_libraries(vr_psp_acceptance_tests PRIVATE vr_psp_cpu)
target_compile_features(vr_psp_acceptance_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_acceptance_tests PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME vr_psp_acceptance_tests COMMAND vr_psp_acceptance_tests)

add_executable(vr_psp_boot
    psp_boot_harness.cpp
)

target_link_libraries(vr_psp_boot PRIVATE vr_psp_cpu vr_psp_ge)
target_compile_features(vr_psp_boot PRIVATE cxx_std_20)
target_compile_options(vr_psp_boot PRIVATE -Wall -Wextra -Wpedantic)

add_executable(vr_psp_dmac_tests
    psp_dmac_tests.cpp
)

target_link_libraries(vr_psp_dmac_tests PRIVATE vr_psp_cpu)
target_compile_features(vr_psp_dmac_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_dmac_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_dmac_tests COMMAND vr_psp_dmac_tests)

add_executable(vr_psp_stage3_tests
    psp_stage3_tests.cpp
)

target_link_libraries(vr_psp_stage3_tests PRIVATE vr_psp_cpu vr_psp_loader)
target_compile_features(vr_psp_stage3_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_stage3_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_stage3_tests COMMAND vr_psp_stage3_tests)

add_executable(vr_psp_kirk_tests
    psp_kirk_tests.cpp
)

target_link_libraries(vr_psp_kirk_tests PRIVATE vr_psp_loader)
target_compile_features(vr_psp_kirk_tests PRIVATE cxx_std_20)
target_compile_options(vr_psp_kirk_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME vr_psp_kirk_tests COMMAND vr_psp_kirk_tests)
