cmake_minimum_required(VERSION 3.22.1)

project(hardened_fixture LANGUAGES CXX)

add_library(hardened_payload SHARED hardened_payload.cpp)
add_library(hardened_fixture SHARED hardened_fixture.cpp)
add_library(hardened_advanced SHARED hardened_advanced.cpp)
add_library(hardened_ifunc_provider SHARED hardened_ifunc_provider.cpp)
add_library(hardened_android_packed SHARED hardened_android_packed.cpp)
add_library(hardened_tls SHARED hardened_tls.cpp)
add_library(hardened_smc SHARED hardened_smc.cpp)
add_library(hardened_signal SHARED hardened_signal.cpp)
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
target_compile_features(
    hardened_android_packed PRIVATE cxx_std_20
)
target_compile_features(
    hardened_tls PRIVATE cxx_std_20
)
target_compile_features(
    hardened_smc PRIVATE cxx_std_20
)
target_compile_features(
    hardened_signal PRIVATE cxx_std_20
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
target_compile_options(
    hardened_android_packed PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_compile_options(
    hardened_tls PRIVATE -O2 -Wall -Wextra -Wpedantic
    -fno-emulated-tls -ftls-model=initial-exec
)
target_compile_options(
    hardened_smc PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_compile_options(
    hardened_signal PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_link_libraries(hardened_payload PRIVATE dl)
target_link_libraries(
    hardened_fixture PRIVATE hardened_payload log dl
)
target_link_libraries(
    hardened_advanced PRIVATE hardened_ifunc_provider dl
)
target_link_libraries(
    hardened_android_packed PRIVATE hardened_ifunc_provider
)
target_link_options(
    hardened_advanced PRIVATE -Wl,-z,pack-relative-relocs
)
target_link_options(
    hardened_android_packed PRIVATE -Wl,--pack-dyn-relocs=android
)
