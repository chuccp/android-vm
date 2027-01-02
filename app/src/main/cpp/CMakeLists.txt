# libnestvm.so —— DEX 运行时（无 ART/AOSP 编译依赖）
# Targets follow dependency direction; directories are source organization.
cmake_minimum_required(VERSION 3.22.1)
project(nestvm C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -Wno-unused-parameter -fno-rtti -fno-exceptions
                    -fvisibility=hidden)

option(NESTVM_VIEW_DIAG "Enable bounded view seam diagnostics" OFF)
if(NESTVM_VIEW_DIAG)
  add_compile_definitions(NESTVM_VIEW_DIAG=1)
endif()

option(NESTVM_CALL_DIAGNOSTICS "Enable bounded guest JNI call diagnostics" OFF)
if(NESTVM_CALL_DIAGNOSTICS)
  add_compile_definitions(NESTVM_CALL_DIAGNOSTICS=1)
endif()

option(NESTVM_BIG_ALLOC_LOG "Log heap allocations >= 2MB with call sites (memory attribution)" OFF)
if(NESTVM_BIG_ALLOC_LOG)
  add_compile_definitions(NESTVM_BIG_ALLOC_LOG=1)
endif()

option(NESTVM_ALLOW_HOST_ABI_GUEST "Allow x86_64 Guest ELF to use the host-ABI compatibility backend outside Guest Native isolation" OFF)
if(NESTVM_ALLOW_HOST_ABI_GUEST)
  add_compile_definitions(NESTVM_ALLOW_HOST_ABI_GUEST=1)
else()
  add_compile_definitions(NESTVM_ALLOW_HOST_ABI_GUEST=0)
endif()

# ART 对齐：设备侧运行时是优化构建（官方 ART 解释器/运行时以 -O2 编译）。
# Android Gradle 的 Debug 变体默认不给 -O 标志（clang 默认 -O0），switch 解释器
# 的启动链会被放大数倍；Debug 也强制 -O2（保留 -g 便于栈归因）。
add_compile_options($<$<CONFIG:Debug>:-O2>)

# Android 构建带完整 session IO（apk/jar zip 解析，classpath/loader_registry.cc）
add_compile_definitions(NESTVM_SESSION_IO)

# fork 子进程静默 VM 日志，避免继承 ART logging 互斥锁后死锁。
add_compile_definitions(__android_log_print=nestvm_android_log_print)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})
find_package(Threads REQUIRED)

add_library(nestvm_model INTERFACE)
target_include_directories(nestvm_model INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nestvm_render_contract INTERFACE)
target_include_directories(nestvm_render_contract INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

add_library(nestvm_runtime_session STATIC
  runtime_session/app_process_manager.cc
  runtime_session/session.cc
  runtime_session/window_runtime.cc
  runtime_session/presentation_state.cc
  runtime_session/session_state.cc
)
target_link_libraries(nestvm_runtime_session PUBLIC nestvm_model nestvm_apk_resources nestvm_runtime PRIVATE nestvm_dex)

add_library(nestvm_session_controller STATIC
  runtime_session/session_controller.cc
)
target_link_libraries(nestvm_session_controller
  PUBLIC
    nestvm_runtime_session
    nestvm_framework
    nestvm_diagnostics
    nestvm_bridge
    nestvm_runtime
    nestvm_hostbridge
    nestvm_apk_resources
    nestvm_classpath
    nestvm_memory
    nestvm_dex
    nestvm_nativevm
    z
)

add_library(nestvm_dex STATIC
  dex/dex_file.cc
  dex/dex_verify.cc
  dex/leb128.cc
  dex/mutf8.cc
  dex/opcodes.cc
)

add_library(nestvm_memory STATIC
  memory/heap.cc
  memory/clean_page_reclaimer.cc
)
target_link_libraries(nestvm_memory PUBLIC nestvm_model)

add_library(nestvm_runtime_primitives STATIC
  runtime_lib/timer_queue.cc
)
target_link_libraries(nestvm_runtime_primitives PUBLIC Threads::Threads nestvm_model)

add_library(nestvm_hostbridge STATIC
  hostbridge/host_vm.cc
  hostbridge/host_regex.cc
  hostbridge/notification_bridge.cc
  hostbridge/toast_bridge.cc
  hostbridge/popup_bridge.cc
  hostbridge/sensor_bridge.cc
  hostbridge/ui_host_bridge.cc
)
target_link_libraries(nestvm_hostbridge PRIVATE nestvm_model)

# mbedTLS：静态内置，供 guest 进程内原生 TLS 传输使用。
file(GLOB NESTVM_MBEDTLS_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mbedtls/library/*.c)
add_library(nestvm_mbedtls STATIC ${NESTVM_MBEDTLS_SOURCES})
target_include_directories(nestvm_mbedtls PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/mbedtls/include)
target_compile_options(nestvm_mbedtls PRIVATE -w -O2)

add_library(nestvm_runtime STATIC
  core/object_model.cc
  core/process_context.cc
  core/session_hooks.cc
  core/event_loop.cc
  core/lib_object_factory.cc
  core/class_linker.cc
  core/vm_string.cc
  core/interpreter.cc
  core/java_jit.cc
  core/interpreter_diagnostics.cc
  core/execution_context.cc
  core/session_data.cc
  core/exception.cc
  core/builtins.cc
  core/builtins_string.cc
  core/builtins_hot.cc
  core/builtins_invoke.cc
  core/builtins_crypto.cc
  core/builtins_character.cc
  core/builtins_buffers.cc
  core/builtins_stream.cc
  core/builtins_collections.cc
  core/builtins_string_utf16.cc
  core/builtins_runtime_numbers.cc
  core/builtins_runtime_thread.cc
  core/builtins_runtime_prefs.cc
  core/builtins_runtime_json.cc
  core/builtins_arrays.cc
  core/builtins_codec.cc
  core/builtins_system.cc
  core/builtins_thread.cc
  core/builtins_runtime_primitives.cc
  core/builtins_unsafe.cc
  core/builtins_class_metadata.cc
  core/builtins_reflect.cc
  core/builtins_proxy.cc
  core/builtins_io.cc
  core/builtins_io_support.cc
  core/builtins_inflater.cc
  core/builtins_bitmapfactory.cc
  core/builtins_bitmap.cc
  core/builtins_glutils.cc
  core/builtins_surface_texture.cc
  core/surface_texture_bridge.cc
  core/bitmap_pixels.cc
  core/builtins_network_interface.cc
  core/builtins_nio_channels.cc
  core/builtins_print_stream.cc
  core/builtins_random_access.cc
  core/builtins_ref.cc
  core/builtins_exceptions.cc
  core/builtins_classloader.cc
  core/tls_bridge.cc
  core/native_tls.cc
  core/skia_path_worker.cc
  core/sqlite_worker.cc
  core/intern_table.cc
  core/gc.cc
)

target_link_libraries(nestvm_runtime PUBLIC nestvm_model nestvm_classpath PRIVATE nestvm_hostbridge nestvm_runtime_primitives nestvm_mbedtls z)

add_library(nestvm_jni STATIC
  native_binding/native_jni_runtime.cc
  native_binding/native_search.cc
  vm_jni/handle_table.cc
  vm_jni/jni_env.cc
  native_binding/native_manager.cc
  vm_jni/native_shield.S
  vm_jni/reflection.cc
)

add_library(nestvm_nativevm STATIC
  nativevm/vm_address_space.cc
  nativevm/vm_heap_allocator.cc
  nativevm/elf_image.cc
  nativevm/a64_cpu.cc
  nativevm/a64_cpu_fp.cc
  nativevm/a64_cpu_fp_simd.cc
  nativevm/a64_cpu_fp_simd_wide.cc
  nativevm/a64_cpu_fp_byelem.cc
  nativevm/a64_cpu_fp_simd_fp.cc
  nativevm/a64_cpu_ctrl.cc
  nativevm/a64_cpu_alu.cc
  nativevm/a64_cpu_atomic.cc
  nativevm/a64_cpu_jit.cc
  nativevm/a64_cpu_jit_insn.cc
  nativevm/a64_cpu_jit_fault.cc
  nativevm/a64_cpu_jit_compile.cc
  nativevm/a64_cpu_jit_shared.cc
  nativevm/a64_cpu_jit_run.cc
  nativevm/a64_cpu_state.cc
  nativevm/a64_cpu_vector.cc
  nativevm/a64_cpu_memory.cc
  nativevm/a64_crypto.cc
  nativevm/external_call_io.cc
  nativevm/external_call_memory_io.cc
  nativevm/external_call_platform.cc
  nativevm/external_call_process.cc
  nativevm/external_call_pthread.cc
  nativevm/external_call_system.cc
  nativevm/external_call_time.cc
  nativevm/vm_futex.cc
  nativevm/vm_format.cc
  nativevm/vm_math.cc
  nativevm/vm_string.cc
  nativevm/module_loader.cc
  nativevm/direct_guest_auto.cc
  nativevm/native_runtime.cc
  nativevm/process_fs.cc
  nativevm/syscall_dispatch.cc
  nativevm/syscall_event.cc
  nativevm/syscall_fd.cc
  nativevm/syscall_io.cc
  nativevm/syscall_net.cc
  nativevm/syscall_vfs.cc
  nativevm/vm_signal.cc
  nativevm/vm_thread.cc
  nativevm/thread_attributes.cc
  nativevm/thread_barrier.cc
  nativevm/thread_cancel.cc
  nativevm/thread_condition.cc
  nativevm/thread_mutex.cc
  nativevm/thread_rwlock.cc
)

target_link_libraries(nestvm_jni PRIVATE nestvm_nativevm nestvm_model nestvm_runtime)
target_link_libraries(nestvm_nativevm PUBLIC nestvm_model PRIVATE Threads::Threads z nestvm_memory)

add_library(nestvm_apk_resources STATIC
  apk_resources/session.cc
)
target_link_libraries(nestvm_apk_resources PUBLIC nestvm_model nestvm_hostbridge PRIVATE z nestvm_memory)

add_library(nestvm_classpath STATIC
  classpath/loader_registry.cc
)
target_link_libraries(nestvm_classpath PUBLIC nestvm_model nestvm_apk_resources PRIVATE z)

add_library(nestvm_framework STATIC
  framework/framework_canvas.cc
  framework/view_snapshot.cc
  framework/lifecycle_driver.cc
  framework/render.cc
  framework/ui_dispatcher.cc
  framework/intrinsics/builtins_view_seams.cc
  framework/intrinsics/framework_sensor.cc
  framework/intrinsics/framework_audio_host.cc
  framework/intrinsics/framework_notification.cc
  framework/intrinsics/framework_builtins.cc
  framework/intrinsics/framework_builtins_intrinsics.cc
  framework/intrinsics/framework_builtins_os.cc
  framework/intrinsics/framework_builtins_view.cc
  framework/intrinsics/framework_builtins_content.cc
  framework/intrinsics/framework_builtins_app.cc
  framework/intrinsics/framework_gles.cc
  framework/intrinsics/framework_vmgl10.cc
  framework/intrinsics/framework_dialog.cc
  framework/intrinsics/framework_digest.cc
  framework/intrinsics/framework_collections.cc
  framework/intrinsics/framework_font.cc
  framework/intrinsics/framework_sqlite.cc
  framework/intrinsics/framework_fragment.cc
  framework/intrinsics/framework_inflate.cc
  framework/intrinsics/framework_resource_args.cc
  framework/intrinsics/framework_media.cc
  framework/intrinsics/framework_media_codec.cc
  framework/intrinsics/framework_net.cc
  framework/intrinsics/framework_os.cc
  framework/intrinsics/framework_session.cc
  framework/intrinsics/framework_native_bindings.cc
  framework/intrinsics/framework_activity_window.cc
  framework/intrinsics/framework_intent_identity.cc
  framework/intrinsics/framework_uri.cc
  framework/intrinsics/framework_content_storage.cc
  framework/intrinsics/framework_json.cc
  framework/intrinsics/framework_regex.cc
  framework/intrinsics/framework_resources_theme.cc
  framework/intrinsics/framework_view.cc
  framework/intrinsics/framework_view_bridge.cc
  framework/intrinsics/framework_log.cc
  framework/intrinsics/framework_view_state.cc
  framework/intrinsics/framework_view_touch.cc
  framework/intrinsics/framework_view_ime.cc
  framework/intrinsics/framework_window_host.cc
)
target_link_libraries(nestvm_framework PUBLIC nestvm_model nestvm_render_contract nestvm_runtime nestvm_bridge)

add_library(nestvm_bridge STATIC
  bridge/bridge.cc
  bridge/scene_protocol.cc
  bridge/ui_bridge_protocol.cc
)
target_link_libraries(nestvm_bridge PUBLIC nestvm_model nestvm_render_contract)

add_library(nestvm_diagnostics STATIC
  diagnostics/progress_log.cc
  diagnostics/fork_child_log.cc
  diagnostics/device_exam/device_exam.cc
)
target_link_libraries(nestvm_diagnostics
  PRIVATE
    nestvm_runtime_session
    nestvm_runtime
    nestvm_hostbridge
    nestvm_jni
    nestvm_nativevm
    nestvm_apk_resources
    nestvm_classpath
    nestvm_framework
    nestvm_bridge
    z
)

add_library(nestvm SHARED
  contract/host_jni/runtime_contract.cpp
  contract/host_jni/runtime_backend_jni.cc
  contract/host_jni/runtime_control_jni.cc
  contract/host_jni/host_event_bridge_jni.cc
  contract/host_jni/ui_bridge_jni.cc
)

target_link_libraries(nestvm
  PRIVATE
    nestvm_session_controller
    nestvm_runtime_session
    nestvm_diagnostics
    nestvm_runtime
    nestvm_hostbridge
    nestvm_jni
    nestvm_nativevm
    nestvm_apk_resources
    nestvm_classpath
    nestvm_framework
    nestvm_bridge
    nestvm_memory
    nestvm_dex
    z
    android
    EGL
    GLESv2
    GLESv3
    GLESv1_CM
    jnigraphics
    log
    m
)

# 对 App 只导出 JNI contract symbol（JNIEXPORT 已带 default visibility）
target_link_options(nestvm PRIVATE -Wl,--exclude-libs,ALL)

if(NESTVM_BIG_ALLOC_LOG)
  target_sources(nestvm PRIVATE diagnostics/big_alloc_log.cc)
  # 诊断用 operator new/delete 只允许在本库内部生效：全局插桩会连带接管
  # libart/libc++_shared 的分配，破坏宿主运行时的分配配对。
  target_link_options(nestvm PRIVATE -Wl,-Bsymbolic-functions)
  target_link_options(nestvm PRIVATE
    -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc
    -Wl,--wrap=memalign,--wrap=posix_memalign,--wrap=aligned_alloc)
endif()

option(NESTVM_BUILD_DEVICE_TESTS "Build adb-pushable VM conformance executables" OFF)
if(NESTVM_BUILD_DEVICE_TESTS)
  add_executable(nestvm_thread_wait_smoke
    tests/core/thread_wait_smoke.cc
    contract/host_jni/runtime_contract.cpp
    contract/host_jni/runtime_backend_jni.cc
    contract/host_jni/runtime_control_jni.cc
    contract/host_jni/host_event_bridge_jni.cc
    contract/host_jni/ui_bridge_jni.cc
  )
  target_link_libraries(nestvm_thread_wait_smoke
    PRIVATE
      nestvm_runtime
      nestvm_runtime_session
      nestvm_diagnostics
      nestvm_framework
      nestvm_bridge
      nestvm_hostbridge
      nestvm_jni
      nestvm_nativevm
      nestvm_apk_resources
      nestvm_classpath
        nestvm_memory
      nestvm_dex
      z
      EGL
      GLESv2
      GLESv3
      android
      log
      m
  )
endif()
