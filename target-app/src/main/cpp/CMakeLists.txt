cmake_minimum_required(VERSION 3.22.1)

project(hardened_fixture LANGUAGES CXX)

add_library(hardened_payload SHARED hardened_payload.cpp)
add_library(hardened_fixture SHARED hardened_fixture.cpp)
add_library(hardened_advanced SHARED hardened_advanced.cpp)
add_library(hardened_ifunc_provider SHARED hardened_ifunc_provider.cpp)
target_compile_features(
    hardened_payload PRIVATE cxx_std_20
)
target_compile_features(
    hardened_fixture PRIVATE cxx_std_20
)
target_compile_features(
    hardened_advanced PRIVATE cxx_std_20
)
target_compile_features(
    hardened_ifunc_provider PRIVATE cxx_std_20
)
target_compile_options(
    hardened_payload PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_compile_options(
    hardened_fixture PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_compile_options(
    hardened_advanced PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_compile_options(
    hardened_ifunc_provider PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_link_libraries(hardened_payload PRIVATE dl)
target_link_libraries(
    hardened_fixture PRIVATE hardened_payload log dl
)
target_link_libraries(
    hardened_advanced PRIVATE hardened_ifunc_provider dl
)
target_link_options(
    hardened_advanced PRIVATE -Wl,-z,pack-relative-relocs
)
