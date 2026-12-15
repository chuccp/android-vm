# libdexvm.so —— 全自研 DEX VM（无 ART/AOSP 编译依赖）
# Targets follow dependency direction; directories are source organization.
cmake_minimum_required(VERSION 3.22.1)
project(dexvm CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_compile_options(-Wall -Wextra -Wno-unused-parameter -fno-rtti -fno-exceptions
                    -fvisibility=hidden)

option(DEXVM_VIEW_DIAG "Enable bounded view seam diagnostics" OFF)
if(DEXVM_VIEW_DIAG)
  add_compile_definitions(DEXVM_VIEW_DIAG=1)
endif()

option(DEXVM_CALL_DIAGNOSTICS "Enable bounded guest JNI call diagnostics" OFF)
if(DEXVM_CALL_DIAGNOSTICS)
  add_compile_definitions(DEXVM_CALL_DIAGNOSTICS=1)
endif()

option(DEXVM_ALLOW_HOST_ABI_GUEST "Allow x86_64 Guest ELF to use the host-ABI compatibility backend outside Guest Native isolation" OFF)
if(DEXVM_ALLOW_HOST_ABI_GUEST)
  add_compile_definitions(DEXVM_ALLOW_HOST_ABI_GUEST=1)
else()
  add_compile_definitions(DEXVM_ALLOW_HOST_ABI_GUEST=0)
endif()

# ART 对齐：设备侧运行时是优化构建（官方 ART 解释器/运行时以 -O2 编译）。
# Android Gradle 的 Debug 变体默认不给 -O 标志（clang 默认 -O0），switch 解释器
# 的启动链会被放大数倍；Debug 也强制 -O2（保留 -g 便于栈归因）。
add_compile_options($<$<CONFIG:Debug>:-O2>)

# Android 构建带完整 session IO（apk/jar zip 解析，classpath/loader_registry.cc）
add_compile_definitions(DEXVM_SESSION_IO)

include_directories(${CMAKE_CURRENT_SOURCE_DIR})
find_package(Threads REQUIRED)

add_library(dexvm_model INTERFACE)
target_include_directories(dexvm_model INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

add_library(dexvm_render_contract INTERFACE)
target_include_directories(dexvm_render_contract INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

add_library(dexvm_runtime_session STATIC
  runtime_session/app_process_manager.cc
  runtime_session/guest_session.cc
  runtime_session/guest_window.cc
  runtime_session/presentation_state.cc
  runtime_session/session_state.cc
)
target_link_libraries(dexvm_runtime_session PRIVATE dexvm_model)

add_library(dexvm_dex STATIC
  dex/dex_file.cc
  dex/dex_verify.cc
  dex/leb128.cc
  dex/mutf8.cc
  dex/opcodes.cc
)

add_library(dexvm_memory STATIC
  memory/heap.cc
  memory/handle_table.cc
)

add_library(dexvm_runtime_primitives STATIC
  runtime_lib/timer_queue.cc
)
target_link_libraries(dexvm_runtime_primitives PUBLIC Threads::Threads)

add_library(dexvm_coroutine STATIC
  coroutine/scheduler.cc
  coroutine/guest_task.cc
  coroutine/fiber_switch.S
)
target_link_libraries(dexvm_coroutine PUBLIC dexvm_runtime_primitives)

add_library(dexvm_hostbridge STATIC
  core/notification_bridge.cc
  core/toast_bridge.cc
  core/popup_bridge.cc
  core/sensor_bridge.cc
  core/ui_host_bridge.cc
)

add_library(dexvm_runtime STATIC
  core/object_model.cc
  core/lib_object_factory.cc
  core/class_linker.cc
  core/interpreter.cc
  core/interpreter_diagnostics.cc
  core/execution_context.cc
  core/exception.cc
  core/builtins.cc
  core/builtins_string.cc
  core/builtins_system.cc
  core/builtins_thread.cc
  core/builtins_runtime_primitives.cc
  core/builtins_view_seams.cc
  core/builtins_unsafe.cc
  core/builtins_class_metadata.cc
  core/builtins_reflect.cc
  core/builtins_proxy.cc
  core/builtins_io.cc
  core/builtins_io_support.cc
  core/builtins_inflater.cc
  core/builtins_bitmapfactory.cc
  core/builtins_network_interface.cc
  core/builtins_nio_channels.cc
  core/builtins_print_stream.cc
  core/builtins_random_access.cc
  core/builtins_ref.cc
  core/builtins_exceptions.cc
  core/builtins_classloader.cc
  core/tls_bridge.cc
  core/framework_sensor.cc
  core/framework_notification.cc
  core/framework_builtins.cc
  core/framework_gles.cc
  core/framework_dialog.cc
  core/framework_digest.cc
  core/framework_collections.cc
  core/framework_font.cc
  core/skia_path_worker.cc
  core/framework_fragment.cc
  core/framework_inflate.cc
  core/framework_resource_args.cc
  core/framework_media.cc
  core/framework_net.cc
  core/framework_os.cc
  core/framework_activity_window.cc
  core/framework_intent_identity.cc
  core/framework_uri.cc
  core/framework_content_storage.cc
  core/framework_resources_theme.cc
  core/framework_view.cc
  core/framework_view_bridge.cc
  core/framework_log.cc
  core/framework_view_state.cc
  core/framework_view_touch.cc
  core/framework_view_ime.cc
  core/framework_window_host.cc
  core/intern_table.cc
  core/gc.cc
)

target_link_libraries(dexvm_runtime PRIVATE dexvm_hostbridge)
target_link_libraries(dexvm_runtime PRIVATE dexvm_model)
target_link_libraries(dexvm_runtime PRIVATE dexvm_runtime_primitives)

add_library(dexvm_jni STATIC
  native_binding/guest_native_jni_runtime.cc
  native_binding/guest_native_search.cc
  guest_jni/handle_table.cc
  guest_jni/jni_env.cc
  native_binding/native_manager.cc
  guest_jni/native_shield.S
  guest_jni/reflection.cc
)

add_library(dexvm_nativevm STATIC
  nativevm/guest_address_space.cc
  nativevm/elf_image.cc
  nativevm/a64_cpu.cc
  nativevm/a64_cpu_fp.cc
  nativevm/a64_cpu_jit.cc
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
  nativevm/guest_futex.cc
  nativevm/guest_format.cc
  nativevm/guest_math.cc
  nativevm/guest_string.cc
  nativevm/module_loader.cc
  nativevm/native_runtime.cc
  nativevm/process_fs.cc
  nativevm/syscall_dispatch.cc
  nativevm/syscall_event.cc
  nativevm/syscall_fd.cc
  nativevm/syscall_io.cc
  nativevm/syscall_net.cc
  nativevm/syscall_vfs.cc
  nativevm/guest_signal.cc
  nativevm/guest_thread.cc
  nativevm/thread_attributes.cc
  nativevm/thread_barrier.cc
  nativevm/thread_cancel.cc
  nativevm/thread_condition.cc
  nativevm/thread_mutex.cc
  nativevm/thread_rwlock.cc
)

target_link_libraries(dexvm_jni PRIVATE dexvm_nativevm)
target_link_libraries(dexvm_jni PRIVATE dexvm_model)

add_library(dexvm_apk_resources STATIC
  apk_resources/session.cc
)
target_link_libraries(dexvm_apk_resources PRIVATE dexvm_model)

add_library(dexvm_classpath STATIC
  classpath/loader_registry.cc
)
target_link_libraries(dexvm_classpath PRIVATE dexvm_model dexvm_apk_resources)

add_library(dexvm_binder STATIC
  binder/binder_domain.cc
)

add_library(dexvm_framework STATIC
  framework/framework.cc
  framework/framework_canvas.cc
  framework/lifecycle_driver.cc
  framework/render.cc
  framework/ui_dispatcher.cc
)
target_link_libraries(dexvm_framework PRIVATE dexvm_model dexvm_render_contract)

add_library(dexvm_bridge STATIC
  bridge/bridge.cc
  bridge/scene_protocol.cc
  bridge/ui_bridge_protocol.cc
)
target_link_libraries(dexvm_bridge PRIVATE dexvm_model dexvm_render_contract)

add_library(dexvm_diagnostics STATIC
  diagnostics/progress_log.cc
  diagnostics/device_exam/device_exam.cc
)
target_link_libraries(dexvm_diagnostics
  PRIVATE
    dexvm_runtime_session
    dexvm_runtime
    dexvm_jni
    dexvm_nativevm
    dexvm_apk_resources
    dexvm_classpath
    dexvm_framework
    dexvm_bridge
    z
)

add_library(dexvm SHARED
  contract/host_jni/runtime_contract.cpp
  contract/host_jni/runtime_backend_jni.cc
  contract/host_jni/runtime_control_jni.cc
  contract/host_jni/host_event_bridge_jni.cc
  contract/host_jni/ui_bridge_jni.cc
)

target_link_libraries(dexvm
  PRIVATE
    dexvm_runtime_session
    dexvm_diagnostics
    dexvm_runtime
    dexvm_hostbridge
    dexvm_jni
    dexvm_nativevm
    dexvm_apk_resources
    dexvm_classpath
    dexvm_framework
    dexvm_bridge
    dexvm_binder
    dexvm_coroutine
    dexvm_memory
    dexvm_dex
    z
    android
    EGL
    GLESv2
    jnigraphics
    log
    m
)

# 对 App 只导出 JNI contract symbol（JNIEXPORT 已带 default visibility）
target_link_options(dexvm PRIVATE -Wl,--exclude-libs,ALL)

option(DEXVM_BUILD_DEVICE_TESTS "Build adb-pushable VM conformance executables" OFF)
if(DEXVM_BUILD_DEVICE_TESTS)
  add_executable(dexvm_thread_wait_smoke
    tests/core/thread_wait_smoke.cc
    contract/host_jni/runtime_contract.cpp
    contract/host_jni/runtime_backend_jni.cc
    contract/host_jni/runtime_control_jni.cc
    contract/host_jni/host_event_bridge_jni.cc
    contract/host_jni/ui_bridge_jni.cc
  )
  target_link_libraries(dexvm_thread_wait_smoke
    PRIVATE
      dexvm_runtime
      dexvm_runtime_session
      dexvm_diagnostics
      dexvm_framework
      dexvm_bridge
      dexvm_hostbridge
      dexvm_jni
      dexvm_nativevm
      dexvm_binder
      dexvm_apk_resources
      dexvm_classpath
      dexvm_coroutine
      dexvm_memory
      dexvm_dex
      z
      EGL
      GLESv2
      android
      log
      m
  )
endif()
