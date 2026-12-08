cmake_minimum_required(VERSION 3.22)
project(vr_native_tests LANGUAGES C CXX)

enable_testing()
add_subdirectory(engine/runtime)
add_subdirectory(emulators/psp/memory)
add_subdirectory(emulators/psp/loader)
add_subdirectory(emulators/psp/cpu)
add_subdirectory(tests/native)
