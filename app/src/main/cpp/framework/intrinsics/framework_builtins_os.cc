// framework_builtins_os.cc —— android.os/android.util 平台面内建类注册
// （Log/Build/SystemProperties/Process/SystemClock/EGL/Service 等；从
// framework_builtins.cc 拆出，注册顺序与行为不变）。

#include "framework/intrinsics/framework_builtins_shared.h"

namespace nestvm::runtime {

void RegisterOsPlatformBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                                VClass* object, uint32_t ctor, uint32_t pub,
                                uint32_t stat, uint32_t pub_final,
                                VClass* view_group) {
  {
    void MaybeStartAllThreadDumpDiag();
    MaybeStartAllThreadDumpDiag();
  }
  // ---- android.util.Log（stderr 落点） ----
  VClass* log = MakeClass(linker, &all, "Landroid/util/Log;", object, 0, kAccPublic | kAccFinal);
  if (log != nullptr) {
    const std::vector<std::string> str2 = {"Ljava/lang/String;", "Ljava/lang/String;"};
    const std::vector<std::string> str3 = {"Ljava/lang/String;", "Ljava/lang/String;",
                                           "Ljava/lang/Throwable;"};
    AddIntrinsicMethod(log, "d", str2, "I", stat, LogD);
    AddIntrinsicMethod(log, "d", str3, "I", stat, LogD);
    AddIntrinsicMethod(log, "i", str2, "I", stat, LogI);
    AddIntrinsicMethod(log, "i", str3, "I", stat, LogI);
    AddIntrinsicMethod(log, "w", str2, "I", stat, LogW);
    AddIntrinsicMethod(log, "w", str3, "I", stat, LogW);
    AddIntrinsicMethod(log, "w", {"Ljava/lang/String;", "Ljava/lang/Throwable;"}, "I",
                       stat, LogWThrowable);
    AddIntrinsicMethod(log, "e", str2, "I", stat, LogE);
    AddIntrinsicMethod(log, "e", str3, "I", stat, LogE);
    AddIntrinsicMethod(log, "v", str2, "I", stat, LogV);
    AddIntrinsicMethod(log, "v", str3, "I", stat, LogV);
    AddIntrinsicMethod(log, "wtf", str2, "I", stat, LogE);
    AddIntrinsicMethod(log, "wtf", str3, "I", stat, LogE);
    AddIntrinsicMethod(log, "wtf", {"Ljava/lang/String;", "Ljava/lang/Throwable;"}, "I",
                       stat, LogWThrowable);
    AddIntrinsicMethod(log, "isLoggable", {"Ljava/lang/String;", "I"}, "Z", stat,
                       LogIsLoggable);
    AddIntrinsicMethod(log, "println", {"I", "Ljava/lang/String;", "Ljava/lang/String;"}, "I",
                       stat, LogPrintln);
    AddIntrinsicMethod(log, "getStackTraceString", {"Ljava/lang/Throwable;"},
                       "Ljava/lang/String;", stat, LogGetStackTraceString);
    AddIntrinsicMethod(log, "formatThrowable", {"Ljava/lang/Throwable;"},
                       "Ljava/lang/String;", stat, LogGetStackTraceString);
  }

  // ---- android.os.Build / Build$VERSION（平台身份面；业务码 <clinit> 常读 SDK_INT）----
  // 值 = 当前 Android 构建目标对应的设备/ABI 身份；不伪造推断值。
  VClass* build = MakeClass(linker, &all, "Landroid/os/Build;", object, 0, kAccPublic);
  VClass* build_ver = MakeClass(linker, &all, "Landroid/os/Build$VERSION;", object, 0, kAccPublic);
  VClass* sdk_ext = MakeClass(linker, &all, "Landroid/os/ext/VmSdkExtensions;", object, 0,
                              kAccPublic);
  if (sdk_ext != nullptr) {
    // AndroidX BuildCompat 在 API 30+ 读取扩展版本；完整平台 API 的扩展按 0 投影。
    AddIntrinsicMethod(sdk_ext, "getExtensionVersion", {"I"}, "I", stat, ReturnZeroInt);
  }
  if (build != nullptr && build_ver != nullptr) {
    auto set_str = [&](VClass* k, const char* name, const char16_t* v) {
      for (auto& f : k->static_fields) {
        if (f.name == name) {
          Value slot;
          std::memset(&slot, 0, sizeof(slot));
          slot.ref = reinterpret_cast<ObjHeader*>(linker->AllocString(v));
          k->static_storage[f.offset] = slot;
          return;
        }
      }
    };
    auto set_int = [&](VClass* k, const char* name, int32_t v) {
      for (auto& f : k->static_fields) {
        if (f.name == name) {
          Value slot;
          std::memset(&slot, 0, sizeof(slot));
          slot.i = v;
          k->static_storage[f.offset] = slot;
          return;
        }
      }
    };
    auto set_long = [&](VClass* k, const char* name, int64_t v) {
      for (auto& f : k->static_fields) {
        if (f.name == name) {
          Value slot;
          std::memset(&slot, 0, sizeof(slot));
          slot.l = v;
          k->static_storage[f.offset] = slot;
          return;
        }
      }
    };
    auto set_prop = [&](VClass* k, const char* name, const char* key,
                        const char* fallback) {
      std::string value = ReadSystemProperty(key);
      if (value.empty()) value = fallback;
      std::u16string text(value.begin(), value.end());
      set_str(k, name, text.c_str());
    };
    const char* kBuildStrs[] = {"MANUFACTURER", "MODEL",     "BRAND",      "DEVICE",
                                "PRODUCT",      "HARDWARE",  "FINGERPRINT", "ID",
                                "DISPLAY",      "TYPE",      "TAGS",       "BOARD",
                                "BOOTLOADER",   "HOST",      "USER",       "SERIAL",
                                "CPU_ABI",      "CPU_ABI2",  "SOC_MODEL",  "SOC_MANUFACTURER"};
    for (const char* n : kBuildStrs) AddStaticField(build, n, "Ljava/lang/String;");
    // ABI 数组面（Baidu Map/SoLoader 等 <clinit> 直接读 SUPPORTED_ABIS；
    // 缺失即 NoSuchFieldError → clinit 失败 → messagePump 中止）
    AddStaticField(build, "SUPPORTED_ABIS", "[Ljava/lang/String;");
    AddStaticField(build, "SUPPORTED_32_BIT_ABIS", "[Ljava/lang/String;");
    AddStaticField(build, "SUPPORTED_64_BIT_ABIS", "[Ljava/lang/String;");
    AddStaticField(build, "TIME", "J");
    const char* kVerStrs[] = {"SDK", "RELEASE", "CODENAME", "INCREMENTAL", "SECURITY_PATCH",
                              "BASE_OS"};
    for (const char* n : kVerStrs) AddStaticField(build_ver, n, "Ljava/lang/String;");
    AddStaticField(build_ver, "SDK_INT", "I");
    AddStaticField(build_ver, "PREVIEW_SDK_INT", "I");
#if defined(__x86_64__)
#if NESTVM_ALLOW_HOST_ABI_GUEST
    const char* kDefaultModel = "sdk_gphone64_x86_64";
    const char* kDefaultDevice = "emu64xa";
    const char* kDefaultProduct = "sdk_gphone64_x86_64";
    const char* kDefaultFingerprint =
        "google/sdk_gphone64_x86_64/emu64xa:15/AE3A.240806.043/12960925:userdebug/dev-keys";
    const char* kDefaultBoard = "goldfish_x86_64";
    const char* kDefaultAbi = "x86_64";
#else
    const char* kDefaultModel = "sdk_gphone64_arm64";
    const char* kDefaultDevice = "emu64a";
    const char* kDefaultProduct = "sdk_gphone64_arm64";
    const char* kDefaultFingerprint =
        "google/sdk_gphone64_arm64/emu64a:15/AE3A.240806.043/12960925:userdebug/dev-keys";
    const char* kDefaultBoard = "goldfish_arm64";
    const char* kDefaultAbi = "arm64-v8a";
#endif
#elif defined(__aarch64__)
    const char* kDefaultModel = "sdk_gphone64_arm64";
    const char* kDefaultDevice = "emu64a";
    const char* kDefaultProduct = "sdk_gphone64_arm64";
    const char* kDefaultFingerprint =
        "google/sdk_gphone64_arm64/emu64a:15/AE3A.240806.043/12960925:userdebug/dev-keys";
    const char* kDefaultBoard = "goldfish_arm64";
    const char* kDefaultAbi = "arm64-v8a";
#else
    const char* kDefaultModel = "android";
    const char* kDefaultDevice = "unknown";
    const char* kDefaultProduct = "unknown";
    const char* kDefaultFingerprint = "unknown";
    const char* kDefaultBoard = "unknown";
    const char* kDefaultAbi = "unknown";
#endif
    // Build.* 语义：与宿主设备真实系统属性保持一致（不是写死的模拟器常量）。
    // 设备指纹/风控会交叉校验这些字段，写死值会与宿主真实设备语义不一致。
    set_prop(build, "MANUFACTURER", "ro.product.manufacturer", "Google");
    set_prop(build, "MODEL", "ro.product.model", kDefaultModel);
    set_prop(build, "BRAND", "ro.product.brand", "google");
    set_prop(build, "DEVICE", "ro.product.device", kDefaultDevice);
    set_prop(build, "PRODUCT", "ro.product.name", kDefaultProduct);
    set_prop(build, "HARDWARE", "ro.hardware", "ranchu");
    set_prop(build, "FINGERPRINT", "ro.build.fingerprint", kDefaultFingerprint);
    set_prop(build, "ID", "ro.build.id", "AE3A.240806.043");
    set_prop(build, "DISPLAY", "ro.build.display.id", "AE3A.240806.043");
    set_prop(build, "TYPE", "ro.build.type", "userdebug");
    set_prop(build, "TAGS", "ro.build.tags", "dev-keys");
    set_prop(build, "BOARD", "ro.product.board", kDefaultBoard);
    set_prop(build, "BOOTLOADER", "ro.bootloader", "unknown");
    set_prop(build, "HOST", "ro.build.host", "aacf82aa7fb9");
    set_prop(build, "USER", "ro.build.user", "android-build");
    set_str(build, "SERIAL", u"unknown");
    set_prop(build, "CPU_ABI", "ro.product.cpu.abi", kDefaultAbi);
    set_prop(build, "CPU_ABI2", "ro.product.cpu.abi2", "unknown");
    set_prop(build, "SOC_MODEL", "ro.soc.model", kDefaultModel);
    set_prop(build, "SOC_MANUFACTURER", "ro.soc.manufacturer", "Google");
    set_prop(build_ver, "SDK", "ro.build.version.sdk", "35");
    set_prop(build_ver, "RELEASE", "ro.build.version.release", "15");
    set_prop(build_ver, "CODENAME", "ro.build.version.codename", "REL");
    set_prop(build_ver, "INCREMENTAL", "ro.build.version.incremental", "12960925");
    set_prop(build_ver, "SECURITY_PATCH", "ro.build.version.security_patch",
             "2024-09-05");
    set_prop(build_ver, "BASE_OS", "ro.build.version.base_os", "");
    int sdk_int = 35;
    {
      std::string sdk = ReadSystemProperty("ro.build.version.sdk");
      if (!sdk.empty()) {
        int parsed = std::atoi(sdk.c_str());
        if (parsed > 0) sdk_int = parsed;
      }
    }
    int preview_sdk = 0;
    {
      std::string preview = ReadSystemProperty("ro.build.version.preview_sdk");
      if (!preview.empty()) preview_sdk = std::atoi(preview.c_str());
    }
    int64_t build_time_ms = 0;
    {
      std::string secs = ReadSystemProperty("ro.build.date.utc");
      if (!secs.empty()) {
        build_time_ms = static_cast<int64_t>(std::atoll(secs.c_str())) * 1000LL;
      }
    }
    set_int(build_ver, "SDK_INT", sdk_int);
    set_int(build_ver, "PREVIEW_SDK_INT", preview_sdk);
    set_long(build, "TIME", build_time_ms);
    auto set_strs = [&](VClass* k, const char* name,
                        std::initializer_list<const char16_t*> vals) {
      VClass* str_cls = linker->FindClass("Ljava/lang/String;");
      VClass* arr_cls = str_cls != nullptr ? linker->FindArrayClass(str_cls) : nullptr;
      if (arr_cls == nullptr) return;
      VArray* arr = linker->AllocArray(arr_cls, static_cast<int32_t>(vals.size()));
      if (arr == nullptr) return;
      int32_t i = 0;
      for (const char16_t* v : vals) {
        SetArrRef(arr, i, reinterpret_cast<ObjHeader*>(linker->AllocString(v)));
        i++;
      }
      for (auto& f : k->static_fields) {
        if (f.name == name) {
          Value slot;
          std::memset(&slot, 0, sizeof(slot));
          slot.ref = reinterpret_cast<ObjHeader*>(arr);
          k->static_storage[f.offset] = slot;
          return;
        }
      }
    };
#if defined(__x86_64__)
#if NESTVM_ALLOW_HOST_ABI_GUEST
    set_strs(build, "SUPPORTED_ABIS", {u"x86_64", u"arm64-v8a"});
    set_strs(build, "SUPPORTED_64_BIT_ABIS", {u"x86_64", u"arm64-v8a"});
#else
    set_strs(build, "SUPPORTED_ABIS", {u"arm64-v8a"});
    set_strs(build, "SUPPORTED_64_BIT_ABIS", {u"arm64-v8a"});
#endif
    set_strs(build, "SUPPORTED_32_BIT_ABIS", {});
#elif defined(__aarch64__)
    set_strs(build, "SUPPORTED_ABIS", {u"arm64-v8a"});
    set_strs(build, "SUPPORTED_32_BIT_ABIS", {});
    set_strs(build, "SUPPORTED_64_BIT_ABIS", {u"arm64-v8a"});
#endif
  }

  VClass* system_properties =
      MakeClass(linker, &all, "Landroid/os/VmSystemProperties;", object, 0,
                kAccPublic | kAccFinal);
  if (system_properties != nullptr) {
    AddIntrinsicMethod(system_properties, "get", {"Ljava/lang/String;"},
                       "Ljava/lang/String;", stat, SystemPropertiesGet);
    AddIntrinsicMethod(system_properties, "get",
                       {"Ljava/lang/String;", "Ljava/lang/String;"},
                       "Ljava/lang/String;", stat, SystemPropertiesGet);
    AddIntrinsicMethod(system_properties, "getInt",
                       {"Ljava/lang/String;", "I"}, "I", stat,
                       SystemPropertiesGetInt);
    AddIntrinsicMethod(system_properties, "getLong",
                       {"Ljava/lang/String;", "J"}, "J", stat,
                       SystemPropertiesGetLong);
    AddIntrinsicMethod(system_properties, "getBoolean",
                       {"Ljava/lang/String;", "Z"}, "Z", stat,
                       SystemPropertiesGetBoolean);
    AddIntrinsicMethod(system_properties, "set",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "V", stat,
                       SystemPropertiesSet);
  }

  VClass* process = MakeClass(linker, &all, "Landroid/os/VmProcess;", object, 0,
                              pub | kAccFinal);
  if (process != nullptr) {
    AddIntrinsicMethod(process, "myPid", {}, "I", stat, ProcessMyPid);
    AddIntrinsicMethod(process, "myTid", {}, "I", stat, ProcessMyTid);
    AddIntrinsicMethod(process, "killProcess", {"I"}, "V", stat, ProcessKillProcess);
    AddIntrinsicMethod(process, "myUid", {}, "I", stat, ProcessMyUid);
    AddIntrinsicMethod(process, "myProcessName", {}, "Ljava/lang/String;", stat,
                       AppGetProcessName);
    AddIntrinsicMethod(process, "currentProcessName", {}, "Ljava/lang/String;", stat,
                       [](VMState& state, VObject*, const Value*, size_t, bool* ok) {
                         *ok = true;
                         Value result{};
                         const std::string& name = state.guest.services.current_process_name;
                         if (!name.empty()) {
                           std::u16string text(name.begin(), name.end());
                           result.ref =
                               reinterpret_cast<ObjHeader*>(state.linker->AllocString(text));
                         }
                         return result;
                       });
    AddIntrinsicMethod(process, "myUserHandle", {}, "Landroid/os/UserHandle;", stat,
                       ProcessMyUserHandle);
    AddIntrinsicMethod(process, "setThreadPriority", {"I"}, "V", stat,
                       ProcessSetThreadPriority);
    AddIntrinsicMethod(process, "setThreadPriority", {"I", "I"}, "V", stat,
                       ProcessSetThreadPriorityForTid);
    AddIntrinsicMethod(process, "getThreadPriority", {"I"}, "I", stat,
                       ProcessGetThreadPriority);
    (void)process;
  }
  VClass* debug = MakeClass(linker, &all, "Landroid/os/VmDebug;", object, 0,
                            pub | kAccFinal);
  if (debug != nullptr) {
    AddIntrinsicMethod(debug, "isDebuggerConnected", {}, "Z", stat, ReturnZeroInt);
    AddIntrinsicMethod(debug, "waitingForDebugger", {}, "Z", stat, ReturnZeroInt);
  }
  VClass* egl_display =
      MakeClass(linker, &all, "Landroid/opengl/EGLDisplay;", object, 8, pub);
  VClass* egl_surface =
      MakeClass(linker, &all, "Landroid/opengl/EGLSurface;", object, 8, pub);
  VClass* egl_context =
      MakeClass(linker, &all, "Landroid/opengl/EGLContext;", object, 8, pub);
  VClass* egl_config =
      MakeClass(linker, &all, "Landroid/opengl/EGLConfig;", object, 8, pub);
  VClass* egl14 = MakeClass(linker, &all, "Landroid/opengl/EGL14;", object, 0, pub);
  if (egl14 != nullptr && egl_display != nullptr && egl_surface != nullptr &&
      egl_context != nullptr && egl_config != nullptr) {
    AddInstanceField(egl_display, kEglNativeField, "J", 0);
    AddInstanceField(egl_surface, kEglNativeField, "J", 0);
    AddInstanceField(egl_context, kEglNativeField, "J", 0);
    AddInstanceField(egl_config, kEglNativeField, "J", 0);
    for (VClass *egl_cls : {egl_display, egl_surface, egl_context, egl_config}) {
      AddIntrinsicMethod(egl_cls, "getNativeHandle", {}, "I", stat,
                         EglHandleGetNativeHandle);
      AddIntrinsicMethod(egl_cls, "toString", {}, "Ljava/lang/String;", pub,
                         EglHandleToString);
    }
    const struct {
      const char* name;
      int32_t value;
    } constants[] = {
        {"EGL_DEFAULT_DISPLAY", 0},
        {"EGL_RENDERABLE_TYPE", 0x3040},
        {"EGL_OPENGL_ES2_BIT", 4},
        {"EGL_SURFACE_TYPE", 0x3033},
        {"EGL_PBUFFER_BIT", 1},
        {"EGL_WINDOW_BIT", 4},
        {"EGL_PIXMAP_BIT", 2},
        {"EGL_BUFFER_SIZE", 0x3020},
        {"EGL_ALPHA_SIZE", 0x3021},
        {"EGL_BLUE_SIZE", 0x3022},
        {"EGL_GREEN_SIZE", 0x3023},
        {"EGL_RED_SIZE", 0x3024},
        {"EGL_DEPTH_SIZE", 0x3025},
        {"EGL_STENCIL_SIZE", 0x3026},
        {"EGL_CONFIG_CAVEAT", 0x3027},
        {"EGL_CONFIG_ID", 0x3028},
        {"EGL_LEVEL", 0x3029},
        {"EGL_MAX_PBUFFER_HEIGHT", 0x302A},
        {"EGL_MAX_PBUFFER_WIDTH", 0x302B},
        {"EGL_MAX_PBUFFER_PIXELS", 0x302C},
        {"EGL_NATIVE_RENDERABLE", 0x302D},
        {"EGL_NATIVE_VISUAL_ID", 0x302E},
        {"EGL_NATIVE_VISUAL_TYPE", 0x302F},
        {"EGL_PRESERVED_RESOURCES", 0x3030},
        {"EGL_SAMPLES", 0x3031},
        {"EGL_SAMPLE_BUFFERS", 0x3032},
        {"EGL_TRANSPARENT_TYPE", 0x3034},
        {"EGL_TRANSPARENT_BLUE_VALUE", 0x3035},
        {"EGL_TRANSPARENT_GREEN_VALUE", 0x3036},
        {"EGL_TRANSPARENT_RED_VALUE", 0x3037},
        {"EGL_BIND_TO_TEXTURE_RGB", 0x3039},
        {"EGL_BIND_TO_TEXTURE_RGBA", 0x303A},
        {"EGL_MIN_SWAP_INTERVAL", 0x303B},
        {"EGL_MAX_SWAP_INTERVAL", 0x303C},
        {"EGL_LUMINANCE_SIZE", 0x303D},
        {"EGL_COLOR_BUFFER_TYPE", 0x303F},
        {"EGL_RGB_BUFFER", 0x308E},
        {"EGL_LUMINANCE_BUFFER", 0x308F},
        {"EGL_OPENGL_ES3_BIT", 0x0040},
        {"EGL_OPENGL_ES_API", 0x30A0},
        {"EGL_OPENGL_API", 0x30A2},
        {"EGL_SWAP_BEHAVIOR", 0x3093},
        {"EGL_BUFFER_PRESERVED", 0x3094},
        {"EGL_BUFFER_DESTROYED", 0x3095},
        {"EGL_CONFORMANT", 0x3042},
        {"EGL_NO_TEXTURE", 0},
        {"EGL_TEXTURE_2D", 0x305F},
        {"EGL_TEXTURE", 0x305C},
        {"EGL_TEXTURE_RGB", 0x305D},
        {"EGL_TEXTURE_RGBA", 0x305E},
        {"EGL_NONE", 0x3038},
        {"EGL_WIDTH", 0x3057},
        {"EGL_HEIGHT", 0x3056},
        {"EGL_CONTEXT_CLIENT_VERSION", 0x3098},
        {"EGL_SUCCESS", 0x3000},
        {"EGL_NOT_INITIALIZED", 0x3001},
        {"EGL_BAD_ACCESS", 0x3002},
        {"EGL_BAD_ALLOC", 0x3003},
        {"EGL_BAD_ATTRIBUTE", 0x3004},
        {"EGL_BAD_CONFIG", 0x3005},
        {"EGL_BAD_CONTEXT", 0x3006},
        {"EGL_BAD_CURRENT_SURFACE", 0x3007},
        {"EGL_BAD_DISPLAY", 0x3008},
        {"EGL_BAD_MATCH", 0x3009},
        {"EGL_BAD_NATIVE_PIXMAP", 0x300A},
        {"EGL_BAD_NATIVE_WINDOW", 0x300B},
        {"EGL_BAD_PARAMETER", 0x300C},
        {"EGL_BAD_SURFACE", 0x300D},
    };
    for (const auto& item : constants) {
      AddStaticField(egl14, item.name, "I");
      egl14->static_storage.back().i = item.value;
    }
    AddStaticField(egl14, "EGL_NO_DISPLAY", "Landroid/opengl/EGLDisplay;");
    AddStaticField(egl14, "EGL_NO_SURFACE", "Landroid/opengl/EGLSurface;");
    AddStaticField(egl14, "EGL_NO_CONTEXT", "Landroid/opengl/EGLContext;");
    AddIntrinsicMethod(egl14, "eglGetDisplay", {"I"},
                       "Landroid/opengl/EGLDisplay;", stat, EglGetDisplay);
    AddIntrinsicMethod(egl14, "eglInitialize",
                       {"Landroid/opengl/EGLDisplay;", "[I", "I", "[I", "I"},
                       "Z", stat, EglInitialize);
    AddIntrinsicMethod(egl14, "eglChooseConfig",
                       {"Landroid/opengl/EGLDisplay;", "[I", "I",
                        "[Landroid/opengl/EGLConfig;", "I", "I", "[I", "I"},
                       "Z", stat, EglChooseConfig);
    AddIntrinsicMethod(egl14, "eglCreatePbufferSurface",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLConfig;",
                        "[I", "I"},
                       "Landroid/opengl/EGLSurface;", stat, EglCreatePbufferSurface);
    AddIntrinsicMethod(egl14, "eglCreateWindowSurface",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLConfig;",
                        "Ljava/lang/Object;", "[I", "I"},
                       "Landroid/opengl/EGLSurface;", stat, EglCreateWindowSurface);
    AddIntrinsicMethod(egl14, "eglCreateContext",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLConfig;",
                        "Landroid/opengl/EGLContext;", "[I", "I"},
                       "Landroid/opengl/EGLContext;", stat, EglCreateContext);
    AddIntrinsicMethod(egl14, "eglMakeCurrent",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLSurface;",
                        "Landroid/opengl/EGLSurface;", "Landroid/opengl/EGLContext;"},
                       "Z", stat, EglMakeCurrent);
    AddIntrinsicMethod(egl14, "eglDestroyContext",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLContext;"},
                       "Z", stat, EglDestroyContext);
    AddIntrinsicMethod(egl14, "eglDestroySurface",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLSurface;"},
                       "Z", stat, EglDestroySurface);
    AddIntrinsicMethod(egl14, "eglTerminate", {"Landroid/opengl/EGLDisplay;"},
                       "Z", stat, EglTerminate);
    AddIntrinsicMethod(egl14, "eglGetError", {}, "I", stat, EglGetError);
    AddIntrinsicMethod(egl14, "eglReleaseThread", {}, "Z", stat, EglReleaseThread);
    AddIntrinsicMethod(egl14, "eglSwapBuffers",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLSurface;"},
                       "Z", stat, EglSwapBuffers);
    AddIntrinsicMethod(egl14, "eglQueryString",
                       {"Landroid/opengl/EGLDisplay;", "I"}, "Ljava/lang/String;",
                       stat, EglQueryString);
    AddIntrinsicMethod(egl14, "eglGetConfigAttrib",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLConfig;",
                        "I", "[I", "I"}, "Z", stat, EglGetConfigAttrib);
    AddIntrinsicMethod(egl14, "eglGetConfigs",
                       {"Landroid/opengl/EGLDisplay;",
                        "[Landroid/opengl/EGLConfig;", "I", "I", "[I", "I"},
                       "Z", stat, EglGetConfigs);
    AddIntrinsicMethod(egl14, "eglQuerySurface",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLSurface;",
                        "I", "[I", "I"}, "Z", stat, EglQuerySurface);
    AddIntrinsicMethod(egl14, "eglQueryContext",
                       {"Landroid/opengl/EGLDisplay;", "Landroid/opengl/EGLContext;",
                        "I", "[I", "I"}, "Z", stat, EglQueryContext);
    AddIntrinsicMethod(egl14, "eglGetCurrentContext", {},
                       "Landroid/opengl/EGLContext;", stat, EglGetCurrentContext);
    AddIntrinsicMethod(egl14, "eglGetCurrentDisplay", {},
                       "Landroid/opengl/EGLDisplay;", stat, EglGetCurrentDisplay);
    AddIntrinsicMethod(egl14, "eglGetCurrentSurface", {"I"},
                       "Landroid/opengl/EGLSurface;", stat, EglGetCurrentSurface);
  }
  VClass* gles20 = MakeClass(linker, &all, "Landroid/opengl/GLES20;", object, 0, pub);
  VClass* gles30 = gles20 != nullptr
                       ? MakeClass(linker, &all, "Landroid/opengl/GLES30;", gles20, 0, pub)
                       : nullptr;
  if (gles20 != nullptr) {
    const struct {
      const char* name;
      int32_t value;
    } gl_constants[] = {
        {"GL_VENDOR", 0x1F00},
        {"GL_RENDERER", 0x1F01},
        {"GL_VERSION", 0x1F02},
        {"GL_NO_ERROR", 0},
        {"GL_INVALID_ENUM", 0x0500},
        {"GL_INVALID_VALUE", 0x0501},
        {"GL_INVALID_OPERATION", 0x0502},
        {"GL_OUT_OF_MEMORY", 0x0505},
        {"GL_COLOR_BUFFER_BIT", 0x4000},
        {"GL_RGBA", 0x1908},
        {"GL_UNSIGNED_BYTE", 0x1401},
        {"GL_VERTEX_SHADER", 0x8B31},
        {"GL_FRAGMENT_SHADER", 0x8B30},
        {"GL_COMPILE_STATUS", 0x8B81},
        {"GL_LINK_STATUS", 0x8B82},
        {"GL_TRUE", 1},
        {"GL_FALSE", 0},
        {"GL_TEXTURE_2D", 0x0DE1},
        {"GL_TEXTURE0", 0x84C0},
        {"GL_TEXTURE_MIN_FILTER", 0x2801},
        {"GL_TEXTURE_MAG_FILTER", 0x2800},
        {"GL_TEXTURE_WRAP_S", 0x2802},
        {"GL_TEXTURE_WRAP_T", 0x2803},
        {"GL_LINEAR", 0x2601},
        {"GL_NEAREST", 0x2600},
        {"GL_CLAMP_TO_EDGE", 0x812F},
        {"GL_FRAMEBUFFER", 0x8D40},
        {"GL_COLOR_ATTACHMENT0", 0x8CE0},
        {"GL_ARRAY_BUFFER", 0x8892},
        {"GL_STATIC_DRAW", 0x88E4},
        {"GL_DYNAMIC_DRAW", 0x88E8},
        {"GL_STREAM_DRAW", 0x88E0},
        {"GL_TRIANGLES", 0x0004},
        {"GL_TRIANGLE_STRIP", 0x0005},
        {"GL_TRIANGLE_FAN", 0x0006},
        {"GL_FLOAT", 0x1406},
        {"GL_SHORT", 0x1402},
        {"GL_UNSIGNED_SHORT", 0x1403},
        {"GL_UNSIGNED_INT", 0x1405},
        {"GL_RGB", 0x1907},
        {"GL_R8", 0x8229},
        {"GL_RED", 0x1903},
        {"GL_DEPTH_COMPONENT16", 0x81A5},
        {"GL_DEPTH_TEST", 0x0B71},
        {"GL_BLEND", 0x0BE2},
        {"GL_SRC_ALPHA", 0x0302},
        {"GL_ONE_MINUS_SRC_ALPHA", 0x0303},
        {"GL_ONE", 1},
        {"GL_TEXTURE_EXTERNAL_OES", 0x8D65},
        {"GL_TEXTURE_WRAP_S", 0x2802},
        {"GL_UNPACK_ALIGNMENT", 0x0CF5},
        {"GL_PACK_ALIGNMENT", 0x0D05},
        {"GL_MAX_TEXTURE_SIZE", 0x0D33},
        {"GL_VIEWPORT", 0x0BA2},
        {"GL_CURRENT_PROGRAM", 0x8B8D},
    };
    for (const auto& item : gl_constants) {
      AddStaticField(gles20, item.name, "I");
      gles20->static_storage.back().i = item.value;
    }
    AddIntrinsicMethod(gles20, "glGetString", {"I"}, "Ljava/lang/String;", stat,
                       GlesGetString);
    AddIntrinsicMethod(gles20, "glGetError", {}, "I", stat, GlesGetError);
    AddIntrinsicMethod(gles20, "glFinish", {}, "V", stat, GlesFinish);
    AddIntrinsicMethod(gles20, "glFlush", {}, "V", stat, GlesFlush);
    AddIntrinsicMethod(gles20, "glUniform1fv", {"I", "[F", "I"}, "V", stat, GlesUniform1fv);
    AddIntrinsicMethod(gles20, "glUniform2fv", {"I", "[F", "I"}, "V", stat, GlesUniform2fv);
    AddIntrinsicMethod(gles20, "glUniform3fv", {"I", "[F", "I"}, "V", stat, GlesUniform3fv);
    AddIntrinsicMethod(gles20, "glGenerateMipmap", {"I"}, "V", stat, GlesGenerateMipmap);
    AddIntrinsicMethod(gles20, "glBindRenderbuffer", {"I", "I"}, "V", stat, GlesBindRenderbuffer);
    AddIntrinsicMethod(gles20, "glRenderbufferStorage", {"I", "I", "I", "I"}, "V", stat, GlesRenderbufferStorage);
    AddIntrinsicMethod(gles20, "glGenRenderbuffers", {"I", "[I", "I"}, "V", stat, GlesGenRenderbuffers);
    AddIntrinsicMethod(gles20, "glDeleteRenderbuffers", {"I", "[I", "I"}, "V", stat, GlesDeleteRenderbuffers);
    AddIntrinsicMethod(gles20, "glFramebufferRenderbuffer", {"I", "I", "I", "I"}, "V", stat, GlesFramebufferRenderbuffer);
    AddIntrinsicMethod(gles20, "glDrawElements", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", stat, GlesDrawElements);
    AddIntrinsicMethod(gles20, "glDrawElements", {"I", "I", "I", "I"}, "V", stat, GlesDrawElementsOffset);
    AddIntrinsicMethod(gles20, "glBufferSubData", {"I", "J", "J", "Ljava/nio/Buffer;"}, "V", stat, GlesBufferSubData);
    AddIntrinsicMethod(gles20, "glBufferSubData", {"I", "I", "I", "Ljava/nio/Buffer;"}, "V", stat, GlesBufferSubDataInt);
    AddIntrinsicMethod(gles20, "glValidateProgram", {"I"}, "V", stat, GlesValidateProgram);
    AddIntrinsicMethod(gles20, "glClearColor", {"F", "F", "F", "F"}, "V", stat,
                       GlesClearColor);
    AddIntrinsicMethod(gles20, "glClear", {"I"}, "V", stat, GlesClear);
    AddIntrinsicMethod(gles20, "glViewport", {"I", "I", "I", "I"}, "V", stat,
                       GlesViewport);
    AddIntrinsicMethod(gles20, "glCreateShader", {"I"}, "I", stat, GlesCreateShader);
    AddIntrinsicMethod(gles20, "glShaderSource", {"I", "Ljava/lang/String;"}, "V", stat,
                       GlesShaderSource);
    AddIntrinsicMethod(gles20, "glCompileShader", {"I"}, "V", stat, GlesCompileShader);
    AddIntrinsicMethod(gles20, "glGetShaderiv", {"I", "I", "[I", "I"}, "V", stat,
                       GlesGetShaderiv);
    AddIntrinsicMethod(gles20, "glCreateProgram", {}, "I", stat, GlesCreateProgram);
    AddIntrinsicMethod(gles20, "glAttachShader", {"I", "I"}, "V", stat, GlesAttachShader);
    AddIntrinsicMethod(gles20, "glLinkProgram", {"I"}, "V", stat, GlesLinkProgram);
    AddIntrinsicMethod(gles20, "glGetProgramiv", {"I", "I", "[I", "I"}, "V", stat,
                       GlesGetProgramiv);
    AddIntrinsicMethod(gles20, "glUseProgram", {"I"}, "V", stat, GlesUseProgram);
    AddIntrinsicMethod(gles20, "glReadPixels",
                       {"I", "I", "I", "I", "I", "I", "Ljava/nio/Buffer;"}, "V", stat,
                       GlesReadPixels);
    AddIntrinsicMethod(gles20, "glGenTextures", {"I", "[I", "I"}, "V", stat,
                       GlesGenTextures);
    AddIntrinsicMethod(gles20, "glDeleteTextures", {"I", "[I", "I"}, "V", stat,
                       GlesDeleteTextures);
    AddIntrinsicMethod(gles20, "glBindTexture", {"I", "I"}, "V", stat,
                       GlesBindTexture);
    AddIntrinsicMethod(gles20, "glActiveTexture", {"I"}, "V", stat,
                       GlesActiveTexture);
    AddIntrinsicMethod(gles20, "glTexParameteri", {"I", "I", "I"}, "V", stat,
                       GlesTexParameteri);
    AddIntrinsicMethod(gles20, "glTexImage2D",
                       {"I", "I", "I", "I", "I", "I", "I", "I",
                        "Ljava/nio/Buffer;"},
                       "V", stat, GlesTexImage2D);
    AddIntrinsicMethod(gles20, "glTexSubImage2D",
                       {"I", "I", "I", "I", "I", "I", "I", "I",
                        "Ljava/nio/Buffer;"},
                       "V", stat, GlesTexSubImage2D);
    AddIntrinsicMethod(gles20, "glGetIntegerv", {"I", "[I", "I"}, "V", stat,
                       GlesGetIntegerv);
    AddIntrinsicMethod(gles20, "glGetFloatv", {"I", "[F", "I"}, "V", stat,
                       GlesGetFloatv);
    AddIntrinsicMethod(gles20, "glGetBooleanv", {"I", "[Z", "I"}, "V", stat,
                       GlesGetBooleanv);
    AddIntrinsicMethod(gles20, "glBindFramebuffer", {"I", "I"}, "V", stat,
                       GlesBindFramebuffer);
    AddIntrinsicMethod(gles20, "glFramebufferTexture2D", {"I", "I", "I", "I", "I"},
                       "V", stat, GlesFramebufferTexture2D);
    AddIntrinsicMethod(gles20, "glGetShaderInfoLog", {"I"}, "Ljava/lang/String;",
                       stat, GlesGetShaderInfoLog);
    AddIntrinsicMethod(gles20, "glGetProgramInfoLog", {"I"}, "Ljava/lang/String;",
                       stat, GlesGetProgramInfoLog);
    AddIntrinsicMethod(gles20, "glDeleteShader", {"I"}, "V", stat,
                       GlesDeleteShader);
    AddIntrinsicMethod(gles20, "glDeleteProgram", {"I"}, "V", stat,
                       GlesDeleteProgram);
    AddIntrinsicMethod(gles20, "glGetAttribLocation", {"I", "Ljava/lang/String;"}, "I",
                       stat, GlesGetAttribLocation);
    AddIntrinsicMethod(gles20, "glGetUniformLocation", {"I", "Ljava/lang/String;"}, "I",
                       stat, GlesGetUniformLocation);
    AddIntrinsicMethod(gles20, "glUniform1i", {"I", "I"}, "V", stat, GlesUniform1i);
    AddIntrinsicMethod(gles20, "glUniform1f", {"I", "F"}, "V", stat, GlesUniform1f);
    AddIntrinsicMethod(gles20, "glUniform2f", {"I", "F", "F"}, "V", stat, GlesUniform2f);
    AddIntrinsicMethod(gles20, "glUniform3f", {"I", "F", "F", "F"}, "V", stat, GlesUniform3f);
    AddIntrinsicMethod(gles20, "glUniform4f", {"I", "F", "F", "F", "F"}, "V", stat, GlesUniform4f);
    AddIntrinsicMethod(gles20, "glUniform4fv", {"I", "[F", "I"}, "V", stat, GlesUniform4fv);
    AddIntrinsicMethod(gles20, "glUniformMatrix4fv", {"I", "I", "Z", "[F", "I"}, "V",
                       stat, GlesUniformMatrix4fv);
    AddIntrinsicMethod(gles20, "glUniformMatrix3fv", {"I", "I", "Z", "[F", "I"}, "V",
                       stat, GlesUniformMatrix3fv);
    AddIntrinsicMethod(gles20, "glEnable", {"I"}, "V", stat, GlesEnable);
    AddIntrinsicMethod(gles20, "glDisable", {"I"}, "V", stat, GlesDisable);
    AddIntrinsicMethod(gles20, "glBlendFunc", {"I", "I"}, "V", stat, GlesBlendFunc);
    AddIntrinsicMethod(gles20, "glPixelStorei", {"I", "I"}, "V", stat, GlesPixelStorei);
    AddIntrinsicMethod(gles20, "glVertexAttribPointer",
                       {"I", "I", "I", "Z", "I", "Ljava/nio/Buffer;"}, "V", stat,
                       GlesVertexAttribPointer);
    AddIntrinsicMethod(gles20, "glVertexAttribPointer",
                       {"I", "I", "I", "Z", "I", "I"}, "V", stat,
                       GlesVertexAttribPointerOffset);
    AddIntrinsicMethod(gles20, "glEnableVertexAttribArray", {"I"}, "V", stat,
                       GlesEnableVertexAttribArray);
    AddIntrinsicMethod(gles20, "glDisableVertexAttribArray", {"I"}, "V", stat,
                       GlesDisableVertexAttribArray);
    AddIntrinsicMethod(gles20, "glGenBuffers", {"I", "[I", "I"}, "V", stat, GlesGenBuffers);
    AddIntrinsicMethod(gles20, "glDeleteBuffers", {"I", "[I", "I"}, "V", stat,
                       GlesDeleteBuffers);
    AddIntrinsicMethod(gles20, "glBindBuffer", {"I", "I"}, "V", stat, GlesBindBuffer);
    AddIntrinsicMethod(gles20, "glBufferData",
                       {"I", "J", "Ljava/nio/Buffer;", "I"}, "V", stat, GlesBufferData);
    AddIntrinsicMethod(gles20, "glBufferData",
                       {"I", "I", "Ljava/nio/Buffer;", "I"}, "V", stat, GlesBufferDataInt);
    AddIntrinsicMethod(gles20, "glDrawArrays", {"I", "I", "I"}, "V", stat, GlesDrawArrays);
    AddIntrinsicMethod(gles20, "glGenFramebuffers", {"I", "[I", "I"}, "V", stat,
                       GlesGenFramebuffers);
    AddIntrinsicMethod(gles20, "glDeleteFramebuffers", {"I", "[I", "I"}, "V", stat,
                       GlesDeleteFramebuffers);
    AddIntrinsicMethod(gles20, "glCheckFramebufferStatus", {"I"}, "I", stat,
                       GlesCheckFramebufferStatus);
  }
  // android.system.StructStat / Os / ErrnoException（真实 syscall 投影面）。
  if (gles30 != nullptr) {
    const struct {
      const char* name;
      int32_t value;
    } gl30_constants[] = {
        {"GL_READ_BUFFER", 0x0C02},
        {"GL_PIXEL_PACK_BUFFER", 0x88EB},
        {"GL_PIXEL_UNPACK_BUFFER", 0x88EC},
        {"GL_PIXEL_PACK_BUFFER_BINDING", 0x88ED},
        {"GL_PIXEL_UNPACK_BUFFER_BINDING", 0x88EF},
        {"GL_MAP_READ_BIT", 1},
        {"GL_MAP_WRITE_BIT", 2},
        {"GL_MAP_INVALIDATE_RANGE_BIT", 4},
        {"GL_MAP_INVALIDATE_BUFFER_BIT", 8},
        {"GL_MAP_FLUSH_EXPLICIT_BIT", 16},
        {"GL_MAP_UNSYNCHRONIZED_BIT", 32},
        {"GL_SYNC_GPU_COMMANDS_COMPLETE", 0x9117},
        {"GL_SYNC_FLUSH_COMMANDS_BIT", 1},
        {"GL_ALREADY_SIGNALED", 0x911A},
        {"GL_TIMEOUT_EXPIRED", 0x911B},
        {"GL_CONDITION_SATISFIED", 0x911C},
        {"GL_WAIT_FAILED", 0x911D},
        {"GL_RGBA8", 0x8058},
        {"GL_RGB8", 0x8051},
        {"GL_MAJOR_VERSION", 0x821B},
        {"GL_MINOR_VERSION", 0x821C},
        {"GL_NUM_EXTENSIONS", 0x821D},
        {"GL_TEXTURE_2D_MULTISAMPLE", 0x9100},
        {"GL_MAX_SAMPLES", 0x8D57},
        {"GL_SAMPLES", 0x80A9},
        {"GL_FRAMEBUFFER_SRGB", 0x8DB9},
    };
    for (const auto& item : gl30_constants) {
      AddStaticField(gles30, item.name, "I");
      gles30->static_storage.back().i = item.value;
    }
    AddIntrinsicMethod(gles30, "glReadBuffer", {"I"}, "V", stat, GlesReadBuffer);
    AddIntrinsicMethod(gles30, "glFenceSync", {"I", "I"}, "J", stat, GlesFenceSync);
    AddIntrinsicMethod(gles30, "glWaitSync", {"J", "I", "J"}, "V", stat, GlesWaitSync);
    AddIntrinsicMethod(gles30, "glDeleteSync", {"J"}, "V", stat, GlesDeleteSync);
    AddIntrinsicMethod(gles30, "glGenBuffers", {"I", "[I", "I"}, "V", stat, GlesGenBuffers);
    AddIntrinsicMethod(gles30, "glDeleteBuffers", {"I", "[I", "I"}, "V", stat,
                       GlesDeleteBuffers);
    AddIntrinsicMethod(gles30, "glBindBuffer", {"I", "I"}, "V", stat, GlesBindBuffer);
    AddIntrinsicMethod(gles30, "glBufferData",
                       {"I", "I", "Ljava/nio/Buffer;", "I"}, "V", stat,
                       GlesBufferDataInt);
    AddIntrinsicMethod(gles30, "glReadPixels", {"I", "I", "I", "I", "I", "I", "I"},
                       "V", stat, GlesReadPixelsOffset);
    AddIntrinsicMethod(gles30, "glMapBufferRange", {"I", "I", "I", "I"},
                       "Ljava/nio/Buffer;", stat, GlesMapBufferRange);
    AddIntrinsicMethod(gles30, "glUnmapBuffer", {"I"}, "Z", stat, GlesUnmapBuffer);
    AddIntrinsicMethod(gles30, "glGetString", {"I"}, "Ljava/lang/String;", stat,
                       GlesGetString);
  }
  VClass* struct_stat =
      MakeClass(linker, &all, "Landroid/system/StructStat;", object, 112,
                pub | kAccFinal);
  if (struct_stat != nullptr) {
    AddInstanceField(struct_stat, "st_dev", "J", 0);
    AddInstanceField(struct_stat, "st_ino", "J", 8);
    AddInstanceField(struct_stat, "st_mode", "I", 16);
    AddInstanceField(struct_stat, "st_nlink", "J", 24);
    AddInstanceField(struct_stat, "st_uid", "I", 32);
    AddInstanceField(struct_stat, "st_gid", "I", 40);
    AddInstanceField(struct_stat, "st_rdev", "J", 48);
    AddInstanceField(struct_stat, "st_size", "J", 56);
    AddInstanceField(struct_stat, "st_blksize", "J", 64);
    AddInstanceField(struct_stat, "st_blocks", "J", 72);
    AddInstanceField(struct_stat, "st_atime", "J", 80);
    AddInstanceField(struct_stat, "st_mtime", "J", 88);
    AddInstanceField(struct_stat, "st_ctime", "J", 96);
    AddMethodSkeleton(struct_stat, "<init>", {}, "V", ctor);
  }
  VClass* struct_utsname =
      MakeClass(linker, &all, "Landroid/system/StructUtsname;", object, 40,
                pub | kAccFinal);
  if (struct_utsname != nullptr) {
    AddInstanceField(struct_utsname, "sysname", "Ljava/lang/String;", 0);
    AddInstanceField(struct_utsname, "nodename", "Ljava/lang/String;", 8);
    AddInstanceField(struct_utsname, "release", "Ljava/lang/String;", 16);
    AddInstanceField(struct_utsname, "version", "Ljava/lang/String;", 24);
    AddInstanceField(struct_utsname, "machine", "Ljava/lang/String;", 32);
    AddMethodSkeleton(struct_utsname, "<init>", {}, "V", ctor);
  }
  VClass* struct_statvfs =
      MakeClass(linker, &all, "Landroid/system/StructStatVfs;", object, 112,
                pub | kAccFinal);
  if (struct_statvfs != nullptr) {
    AddInstanceField(struct_statvfs, "f_bsize", "J", 0);
    AddInstanceField(struct_statvfs, "f_frsize", "J", 8);
    AddInstanceField(struct_statvfs, "f_blocks", "J", 16);
    AddInstanceField(struct_statvfs, "f_bfree", "J", 24);
    AddInstanceField(struct_statvfs, "f_bavail", "J", 32);
    AddInstanceField(struct_statvfs, "f_files", "J", 40);
    AddInstanceField(struct_statvfs, "f_ffree", "J", 48);
    AddInstanceField(struct_statvfs, "f_favail", "J", 56);
    AddInstanceField(struct_statvfs, "f_fsid", "J", 64);
    AddInstanceField(struct_statvfs, "f_flag", "J", 72);
    AddInstanceField(struct_statvfs, "f_namemax", "J", 80);
    AddMethodSkeleton(struct_statvfs, "<init>", {}, "V", ctor);
  }
  VClass* os_constants =
      MakeClass(linker, &all, "Landroid/system/OsConstants;", object, 0,
                pub | kAccFinal);
  if (os_constants != nullptr) {
    struct OsConstDef { const char* name; int32_t value; };
    static const OsConstDef kOsConsts[] = {
        {"_SC_NPROCESSORS_CONF", 96}, {"_SC_NPROCESSORS_ONLN", 97},
        {"_SC_PAGESIZE", 39}, {"_SC_PAGE_SIZE", 40}, {"_SC_CLK_TCK", 6},
        {"R_OK", 4}, {"W_OK", 2}, {"X_OK", 1},
        {"F_OK", 0}, {"SEEK_SET", 0}, {"SEEK_CUR", 1}, {"SEEK_END", 2},
        {"SIGHUP", 1}, {"SIGINT", 2}, {"SIGQUIT", 3}, {"SIGILL", 4},
        {"SIGTRAP", 5}, {"SIGABRT", 6}, {"SIGBUS", 7}, {"SIGFPE", 8},
        {"SIGKILL", 9}, {"SIGUSR1", 10}, {"SIGSEGV", 11}, {"SIGUSR2", 12},
        {"SIGPIPE", 13}, {"SIGALRM", 14}, {"SIGTERM", 15}, {"SIGSTKFLT", 16}, {"SIGCHLD", 17},
        {"SIGCONT", 18}, {"SIGSTOP", 19}, {"SIGTSTP", 20}, {"SIGTTIN", 21},
        {"SIGTTOU", 22}, {"SIGURG", 23}, {"SIGXCPU", 24}, {"SIGXFSZ", 25},
        {"SIGVTALRM", 26}, {"SIGPROF", 27}, {"SIGWINCH", 28}, {"SIGIO", 29},
        {"SIGPWR", 30}, {"SIGSYS", 31},
        {"EPERM", 1}, {"ENOENT", 2}, {"ESRCH", 3}, {"EINTR", 4}, {"EIO", 5},
        {"ENXIO", 6}, {"E2BIG", 7}, {"ENOEXEC", 8}, {"EBADF", 9},
        {"ECHILD", 10}, {"EAGAIN", 11}, {"ENOMEM", 12}, {"EACCES", 13},
        {"EFAULT", 14}, {"EBUSY", 16}, {"EEXIST", 17}, {"EXDEV", 18},
        {"ENODEV", 19}, {"ENOTDIR", 20}, {"EISDIR", 21}, {"EINVAL", 22},
        {"ENFILE", 23}, {"EMFILE", 24}, {"ENOTTY", 25}, {"ENOSPC", 28},
        {"ESPIPE", 29}, {"EROFS", 30}, {"EPIPE", 32}, {"EDOM", 33},
        {"ERANGE", 34}, {"ENAMETOOLONG", 36}, {"ENOSYS", 38},
        {"ENOTEMPTY", 39}, {"ELOOP", 40}, {"ECONNRESET", 104},
        {"ETIMEDOUT", 110}, {"ECONNREFUSED", 111},
        {"O_RDONLY", 0}, {"O_WRONLY", 1}, {"O_RDWR", 2}, {"O_CREAT", 0100},
        {"O_EXCL", 0200}, {"O_TRUNC", 01000}, {"O_APPEND", 02000},
        {"O_NONBLOCK", 04000}, {"O_CLOEXEC", 02000000},
        {"STDIN_FILENO", 0}, {"STDOUT_FILENO", 1}, {"STDERR_FILENO", 2},
        {"AF_UNSPEC", 0}, {"AF_UNIX", 1}, {"AF_INET", 2}, {"AF_INET6", 10},
        {"SOCK_STREAM", 1}, {"SOCK_DGRAM", 2}, {"SOCK_RAW", 3},
        {"IPPROTO_IP", 0}, {"IPPROTO_ICMP", 1}, {"IPPROTO_TCP", 6},
        {"IPPROTO_UDP", 17}, {"IPPROTO_IPV6", 41}, {"SOL_SOCKET", 1},
        {"SO_REUSEADDR", 2}, {"SO_RCVBUF", 8}, {"SO_SNDBUF", 7},
        {"SO_KEEPALIVE", 9}, {"SO_LINGER", 13}, {"SO_RCVTIMEO", 20},
        {"SO_SNDTIMEO", 21}, {"SHUT_RD", 0}, {"SHUT_WR", 1},
        {"SHUT_RDWR", 2}, {"PROT_NONE", 0}, {"PROT_READ", 1},
        {"PROT_WRITE", 2}, {"PROT_EXEC", 4}, {"MAP_SHARED", 1},
        {"MAP_PRIVATE", 2}, {"MAP_FIXED", 0x10}, {"MAP_ANONYMOUS", 0x20},
        {"WNOHANG", 1}, {"WUNTRACED", 2},
    };
    size_t idx = 0;
    for (const OsConstDef& def : kOsConsts) {
      AddStaticField(os_constants, def.name, "I");
      os_constants->static_storage[idx++].i = def.value;
    }
  }
  VClass* os_cls = MakeClass(linker, &all, "Landroid/system/Os;", object, 0, pub | kAccFinal);
  if (os_cls != nullptr) {
    AddIntrinsicMethod(os_cls, "readlink", {"Ljava/lang/String;"}, "Ljava/lang/String;", stat,
                       OsReadlink);
    AddIntrinsicMethod(os_cls, "lstat", {"Ljava/lang/String;"},
                       "Landroid/system/StructStat;", stat, OsLstat);
    AddIntrinsicMethod(os_cls, "stat", {"Ljava/lang/String;"},
                       "Landroid/system/StructStat;", stat, OsLstat);
    AddIntrinsicMethod(os_cls, "getxattr",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "[B", stat,
                       OsGetxattr);
    AddIntrinsicMethod(os_cls, "access", {"Ljava/lang/String;", "I"}, "Z", stat,
                       OsAccess);
    AddIntrinsicMethod(os_cls, "symlink",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "V", stat,
                       OsSymlink);
    AddIntrinsicMethod(os_cls, "statvfs", {"Ljava/lang/String;"},
                       "Landroid/system/StructStatVfs;", stat, OsStatvfs);
    AddIntrinsicMethod(os_cls, "uname", {}, "Landroid/system/StructUtsname;", stat,
                       OsUname);
    AddIntrinsicMethod(os_cls, "sysconf", {"I"}, "J", stat, OsSysconf);
    AddIntrinsicMethod(os_cls, "getpid", {}, "I", stat, OsMyPid);
    AddIntrinsicMethod(os_cls, "getuid", {}, "I", stat, OsMyUid);
    AddIntrinsicMethod(os_cls, "geteuid", {}, "I", stat, OsMyUid);
    AddIntrinsicMethod(os_cls, "getgid", {}, "I", stat, OsMyGid);
    AddIntrinsicMethod(os_cls, "getegid", {}, "I", stat, OsMyGid);
    AddIntrinsicMethod(os_cls, "gettid", {}, "I", stat, OsMyPid);
    AddIntrinsicMethod(os_cls, "getppid", {}, "I", stat, OsGetPpid);
    AddIntrinsicMethod(os_cls, "lseek",
                       {"Ljava/io/FileDescriptor;", "J", "I"}, "J", stat, OsLseek);
    AddIntrinsicMethod(os_cls, "posix_fallocate",
                       {"Ljava/io/FileDescriptor;", "J", "J"}, "V", stat,
                       OsPosixFallocate);
    AddIntrinsicMethod(os_cls, "mmap",
                       {"J", "J", "I", "I", "Ljava/io/FileDescriptor;", "J"}, "J",
                       stat, OsMmap);
    AddIntrinsicMethod(os_cls, "munmap", {"J", "J"}, "V", stat, OsMunmap);
    AddIntrinsicMethod(os_cls, "mprotect", {"J", "J", "I"}, "V", stat, OsMprotect);
    AddIntrinsicMethod(os_cls, "msync", {"J", "J", "I"}, "V", stat, OsMsync);
    AddIntrinsicMethod(os_cls, "madvise", {"J", "J", "I"}, "V", stat, OsMadvise);
    AddIntrinsicMethod(os_cls, "mlock", {"J", "J"}, "V", stat, OsMlock);
    AddIntrinsicMethod(os_cls, "munlock", {"J", "J"}, "V", stat, OsMunlock);
    AddIntrinsicMethod(os_cls, "ftruncate", {"Ljava/io/FileDescriptor;", "J"}, "V",
                       stat, OsFtruncate);
    AddIntrinsicMethod(os_cls, "fsync", {"Ljava/io/FileDescriptor;"}, "V", stat,
                       OsFsync);
    AddIntrinsicMethod(os_cls, "fdatasync", {"Ljava/io/FileDescriptor;"}, "V", stat,
                       OsFdatasync);
    AddIntrinsicMethod(os_cls, "socket", {"I", "I", "I"},
                       "Ljava/io/FileDescriptor;", stat, OsSocket);
    AddIntrinsicMethod(os_cls, "connect",
                       {"Ljava/io/FileDescriptor;", "Ljava/net/SocketAddress;"},
                       "V", stat, OsConnect);
    AddIntrinsicMethod(os_cls, "close", {"Ljava/io/FileDescriptor;"}, "V", stat,
                       OsClose);
    AddIntrinsicMethod(os_cls, "dup", {"Ljava/io/FileDescriptor;"},
                       "Ljava/io/FileDescriptor;", stat, OsDup);
    AddIntrinsicMethod(os_cls, "chmod", {"Ljava/lang/String;", "I"}, "V", stat,
                       OsChmod);
    AddIntrinsicMethod(os_cls, "setenv",
                       {"Ljava/lang/String;", "Ljava/lang/String;", "Z"}, "V", stat,
                       OsSetenv);
  }
  VClass* errno_ex = MakeClass(linker, &all, "Landroid/system/ErrnoException;",
                               linker->FindClass("Ljava/lang/Exception;"), 48, pub);
  if (errno_ex != nullptr) {
    // Throwable 布局：detailMessage@0 + cause@8 + stackTrace@16 +
    // suppressedExceptions@24（共 32 字节）→ 本类字段从 @32 续排，不能复用
    // 16/24 槽位，否则会覆盖 Throwable.stackTrace/suppressed、printStackTrace 崩溃。
    AddInstanceField(errno_ex, "functionName", "Ljava/lang/String;", 32);
    AddInstanceField(errno_ex, "errno", "I", 40);
    AddIntrinsicMethod(errno_ex, "<init>", {"Ljava/lang/String;", "I"}, "V", ctor,
                       ErrnoExceptionInit);
  }
  RegisterVmGl10Builtins(linker, all, object, pub, stat);
}

}  // namespace nestvm::runtime
