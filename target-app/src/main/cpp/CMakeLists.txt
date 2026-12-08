cmake_minimum_required(VERSION 3.22.1)

project(hardened_fixture LANGUAGES CXX ASM)

add_library(hardened_payload SHARED hardened_payload.cpp)
add_library(hardened_fixture SHARED hardened_fixture.cpp)
add_library(hardened_advanced SHARED hardened_advanced.cpp)
add_library(hardened_ifunc_provider SHARED hardened_ifunc_provider.cpp)
add_library(hardened_android_packed SHARED hardened_android_packed.cpp)
add_library(hardened_tls SHARED hardened_tls.cpp)
add_library(hardened_smc SHARED hardened_smc.cpp)
add_library(hardened_signal SHARED hardened_signal.cpp)
add_library(runtime_a64_probe SHARED runtime_a64_probe.cpp)
add_library(hardened_dependency_leaf SHARED hardened_dependency_leaf.cpp)
add_library(hardened_dependency_entry SHARED hardened_dependency_entry.cpp)
add_library(hardened_cxx_shared SHARED hardened_cxx_shared.cpp)
set(hardened_block_cache_sources a64_block_cache.cpp)
if(ANDROID_ABI STREQUAL "arm64-v8a")
    list(APPEND hardened_block_cache_sources a64_block_cache.S)
else()
    list(APPEND hardened_block_cache_sources a64_block_cache_fallback.cpp)
endif()
add_library(hardened_block_cache SHARED ${hardened_block_cache_sources})
set_target_properties(
    hardened_cxx_shared PROPERTIES
    ANDROID_STL c++_shared
)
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
target_compile_features(
    runtime_a64_probe PRIVATE cxx_std_20
)
target_compile_features(
    hardened_dependency_leaf PRIVATE cxx_std_20
)
target_compile_features(
    hardened_dependency_entry PRIVATE cxx_std_20
)
target_compile_features(
    hardened_cxx_shared PRIVATE cxx_std_20
)
target_compile_features(
    hardened_block_cache PRIVATE cxx_std_20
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
target_compile_options(
    runtime_a64_probe PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_compile_options(
    hardened_dependency_leaf PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_compile_options(
    hardened_dependency_entry PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_compile_options(
    hardened_cxx_shared PRIVATE -O2 -Wall -Wextra -Wpedantic -nostdlib++
)
target_compile_options(
    hardened_block_cache PRIVATE -O2 -Wall -Wextra -Wpedantic
)
target_link_options(
    hardened_cxx_shared PRIVATE -nostdlib++
)
target_link_libraries(hardened_payload PRIVATE dl)
target_link_libraries(
    hardened_fixture PRIVATE hardened_payload log dl
)
target_link_libraries(
    hardened_advanced PRIVATE hardened_ifunc_provider dl
)
target_link_libraries(runtime_a64_probe PRIVATE jnigraphics)
target_link_libraries(
    hardened_android_packed PRIVATE hardened_ifunc_provider
)
target_link_libraries(
    hardened_dependency_entry PRIVATE hardened_dependency_leaf
)
target_link_libraries(
    hardened_cxx_shared PRIVATE c++_shared
)
target_link_options(
    hardened_advanced PRIVATE -Wl,-z,pack-relative-relocs
)
target_link_options(
    hardened_android_packed PRIVATE -Wl,--pack-dyn-relocs=android
)
