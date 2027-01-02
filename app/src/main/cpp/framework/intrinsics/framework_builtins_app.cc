// framework_builtins_app.cc —— Application/Activity/Context 等 app 域内建类
// 注册（从 framework_builtins.cc 拆出）。

#include "framework/intrinsics/framework_builtins_shared.h"

namespace nestvm::runtime {

VClass* RegisterApplicationBuiltins(ClassLinker* linker,
                                    std::vector<VClass*>& all, VClass* object,
                                    uint32_t ctor, uint32_t prot, uint32_t pub,
                                    uint32_t stat) {
  // ---- android.content.Context（骨架；mPackageName/mApplicationContext） ----
  VClass* ctx = MakeClass(linker, &all, "Landroid/content/Context;", object, 16,
                          kAccPublic | kAccAbstract);
  if (ctx != nullptr) {
    // 平台 API 常量面：runtime-lib 的 android.content.Context 被 C++ 内建骨架子类
    // 覆盖，但常量字段由 Java 类提供；JNI/反射按字段名查找（如 WIFI_SERVICE）时必须
    // 在内建类上同样存在。与 runtime-lib Context.java 常量表保持一致。
    {
      static const struct { const char* name; const char* value; } kCtxStrings[] = {
          {"ACCESSIBILITY_SERVICE", "accessibility"},
          {"ACCOUNT_SERVICE", "account"},
          {"ACTIVITY_SERVICE", "activity"},
          {"ADVANCED_PROTECTION_SERVICE", "advanced_protection"},
          {"ALARM_SERVICE", "alarm"},
          {"APPWIDGET_SERVICE", "appwidget"},
          {"APP_FUNCTION_SERVICE", "app_function"},
          {"APP_OPS_SERVICE", "appops"},
          {"APP_SEARCH_SERVICE", "app_search"},
          {"AUDIO_SERVICE", "audio"},
          {"AUTOFILL_SERVICE", "autofill"},
          {"BATTERY_SERVICE", "batterymanager"},
          {"BIOMETRIC_SERVICE", "biometric"},
          {"BLOB_STORE_SERVICE", "blob_store"},
          {"BLUETOOTH_SERVICE", "bluetooth"},
          {"BUGREPORT_SERVICE", "bugreport"},
          {"CAMERA_SERVICE", "camera"},
          {"CAPTIONING_SERVICE", "captioning"},
          {"CARRIER_CONFIG_SERVICE", "carrier_config"},
          {"CHOOSER_SERVICE", "chooser"},
          {"CLIPBOARD_SERVICE", "clipboard"},
          {"COMPANION_DEVICE_SERVICE", "companiondevice"},
          {"CONNECTIVITY_DIAGNOSTICS_SERVICE", "connectivity_diagnostics"},
          {"CONNECTIVITY_SERVICE", "connectivity"},
          {"CONSUMER_IR_SERVICE", "consumer_ir"},
          {"CONTACT_KEYS_SERVICE", "contact_keys"},
          {"CREDENTIAL_SERVICE", "credential"},
          {"CROSS_PROFILE_APPS_SERVICE", "crossprofileapps"},
          {"DEVICE_LOCK_SERVICE", "device_lock"},
          {"DEVICE_POLICY_SERVICE", "device_policy"},
          {"DISPLAY_HASH_SERVICE", "display_hash"},
          {"DISPLAY_SERVICE", "display"},
          {"DOMAIN_VERIFICATION_SERVICE", "domain_verification"},
          {"DOWNLOAD_SERVICE", "download"},
          {"DROPBOX_SERVICE", "dropbox"},
          {"EUICC_SERVICE", "euicc"},
          {"FILE_INTEGRITY_SERVICE", "file_integrity"},
          {"FILE_SERVICE", "file"},
          {"FINGERPRINT_SERVICE", "fingerprint"},
          {"GAME_SERVICE", "game"},
          {"GRAMMATICAL_INFLECTION_SERVICE", "grammatical_inflection"},
          {"HARDWARE_PROPERTIES_SERVICE", "hardware_properties"},
          {"HEALTHCONNECT_SERVICE", "healthconnect"},
          {"INPUT_METHOD_SERVICE", "input_method"},
          {"INPUT_SERVICE", "input"},
          {"IPSEC_SERVICE", "ipsec"},
          {"JOB_SCHEDULER_SERVICE", "jobscheduler"},
          {"KEYGUARD_SERVICE", "keyguard"},
          {"KEYSTORE_SERVICE", "keystore"},
          {"LAUNCHER_APPS_SERVICE", "launcherapps"},
          {"LAYOUT_INFLATER_SERVICE", "layout_inflater"},
          {"LOCALE_SERVICE", "locale"},
          {"LOCATION_SERVICE", "location"},
          {"MEDIA_COMMUNICATION_SERVICE", "media_communication"},
          {"MEDIA_METRICS_SERVICE", "media_metrics"},
          {"MEDIA_PROJECTION_SERVICE", "media_projection"},
          {"MEDIA_QUALITY_SERVICE", "media_quality"},
          {"MEDIA_ROUTER_SERVICE", "media_router"},
          {"MEDIA_SESSION_SERVICE", "media_session"},
          {"MIDI_SERVICE", "midi"},
          {"NETWORK_STATS_SERVICE", "netstats"},
          {"NFC_SERVICE", "nfc"},
          {"NOTIFICATION_SERVICE", "notification"},
          {"NPU_SERVICE", "npu"},
          {"NSD_SERVICE", "servicediscovery"},
          {"OVERLAY_SERVICE", "overlay"},
          {"PCC_SANDBOX_SERVICE", "pcc_sandbox"},
          {"PEOPLE_SERVICE", "people"},
          {"PERFORMANCE_HINT_SERVICE", "performance_hint"},
          {"PERSISTENT_DATA_BLOCK_SERVICE", "persistent_data_block"},
          {"POWER_SERVICE", "power"},
          {"PRINT_SERVICE", "print"},
          {"PROFILING_SERVICE", "profiling"},
          {"RESTRICTIONS_SERVICE", "restrictions"},
          {"ROLE_SERVICE", "role"},
          {"SATELLITE_SERVICE", "satellite"},
          {"SEARCH_SERVICE", "search"},
          {"SECURITY_STATE_SERVICE", "security_state"},
          {"SENSOR_SERVICE", "sensor"},
          {"SERIAL_SERVICE", "serial"},
          {"SHORTCUT_SERVICE", "shortcut"},
          {"STATUS_BAR_SERVICE", "statusbar"},
          {"STORAGE_SERVICE", "storage"},
          {"STORAGE_STATS_SERVICE", "storagestats"},
          {"SYSTEM_HEALTH_SERVICE", "systemhealth"},
          {"TELECOM_SERVICE", "telecom"},
          {"TELEPHONY_IMS_SERVICE", "telephony_ims"},
          {"TELEPHONY_PHONE_NUMBER_SERVICE", "telephony_phone_number"},
          {"TELEPHONY_SERVICE", "phone"},
          {"TELEPHONY_SUBSCRIPTION_SERVICE", "telephony_subscription_service"},
          {"TETHERING_SERVICE", "tethering"},
          {"TEXT_CLASSIFICATION_SERVICE", "textclassification"},
          {"TEXT_SERVICES_MANAGER_SERVICE", "textservices"},
          {"TV_AD_SERVICE", "tv_ad"},
          {"TV_INPUT_SERVICE", "tv_input"},
          {"TV_INTERACTIVE_APP_SERVICE", "tv_interactive_app"},
          {"UI_MODE_SERVICE", "uimode"},
          {"USAGE_STATS_SERVICE", "usagestats"},
          {"USB_SERVICE", "usb"},
          {"USER_SERVICE", "user"},
          {"VIBRATOR_MANAGER_SERVICE", "vibrator_manager"},
          {"VIBRATOR_SERVICE", "vibrator"},
          {"VIRTUAL_DEVICE_SERVICE", "virtualdevice"},
          {"VPN_MANAGEMENT_SERVICE", "vpn_management"},
          {"WALLPAPER_SERVICE", "wallpaper"},
          {"WEB_APP_SERVICE", "web_app"},
          {"WIFI_AWARE_SERVICE", "wifiaware"},
          {"WIFI_P2P_SERVICE", "wifip2p"},
          {"WIFI_RTT_RANGING_SERVICE", "wifirtt"},
          {"WIFI_SERVICE", "wifi"},
          {"WINDOW_SERVICE", "window"},
      };
      static const struct { const char* name; int32_t value; } kCtxInts[] = {
          {"BIND_AUTO_CREATE", static_cast<int32_t>(1u)},
          {"BIND_DEBUG_UNBIND", static_cast<int32_t>(2u)},
          {"BIND_NOT_FOREGROUND", static_cast<int32_t>(4u)},
          {"BIND_ABOVE_CLIENT", static_cast<int32_t>(8u)},
          {"BIND_ALLOW_OOM_MANAGEMENT", static_cast<int32_t>(16u)},
          {"BIND_WAIVE_PRIORITY", static_cast<int32_t>(32u)},
          {"BIND_IMPORTANT", static_cast<int32_t>(64u)},
          {"BIND_ADJUST_WITH_ACTIVITY", static_cast<int32_t>(128u)},
          {"BIND_NOT_PERCEPTIBLE", static_cast<int32_t>(256u)},
          {"BIND_ALLOW_ACTIVITY_STARTS", static_cast<int32_t>(512u)},
          {"BIND_INCLUDE_CAPABILITIES", static_cast<int32_t>(4096u)},
          {"BIND_SHARED_ISOLATED_PROCESS", static_cast<int32_t>(8192u)},
          {"BIND_PACKAGE_ISOLATED_PROCESS", static_cast<int32_t>(16384u)},
          {"BIND_EXTERNAL_SERVICE", static_cast<int32_t>(2147483648u)},
          {"CONTEXT_INCLUDE_CODE", static_cast<int32_t>(1u)},
          {"CONTEXT_IGNORE_SECURITY", static_cast<int32_t>(2u)},
          {"CONTEXT_RESTRICTED", static_cast<int32_t>(4u)},
          {"MODE_PRIVATE", static_cast<int32_t>(0u)},
          {"MODE_WORLD_READABLE", static_cast<int32_t>(1u)},
          {"MODE_WORLD_WRITEABLE", static_cast<int32_t>(2u)},
          {"MODE_MULTI_PROCESS", static_cast<int32_t>(4u)},
          {"MODE_ENABLE_WRITE_AHEAD_LOGGING", static_cast<int32_t>(8u)},
          {"MODE_NO_LOCALIZED_COLLATORS", static_cast<int32_t>(16u)},
          {"MODE_APPEND", static_cast<int32_t>(32768u)},
          {"RECEIVER_VISIBLE_TO_INSTANT_APPS", static_cast<int32_t>(1u)},
          {"RECEIVER_EXPORTED", static_cast<int32_t>(2u)},
          {"RECEIVER_NOT_EXPORTED", static_cast<int32_t>(4u)},
          {"DEVICE_ID_DEFAULT", static_cast<int32_t>(0u)},
          {"DEVICE_ID_INVALID", static_cast<int32_t>(4294967295u)},
      };
      for (const auto& c : kCtxStrings) {
        AddStaticField(ctx, c.name, "Ljava/lang/String;");
        for (auto& f : ctx->static_fields) {
          if (f.name == c.name) {
            Value slot;
            std::memset(&slot, 0, sizeof(slot));
            std::u16string utf16;
            for (const char* ch = c.value; *ch != 0; ++ch)
              utf16.push_back(static_cast<char16_t>(static_cast<unsigned char>(*ch)));
            slot.ref = reinterpret_cast<ObjHeader*>(linker->AllocString(utf16));
            ctx->static_storage[f.offset] = slot;
            break;
          }
        }
      }
      for (const auto& c : kCtxInts) {
        AddStaticField(ctx, c.name, "I");
        for (auto& f : ctx->static_fields) {
          if (f.name == c.name) {
            Value slot;
            std::memset(&slot, 0, sizeof(slot));
            slot.i = c.value;
            ctx->static_storage[f.offset] = slot;
            break;
          }
        }
      }
    }
    AddInstanceField(ctx, "mPackageName", "Ljava/lang/String;", 0);
    AddInstanceField(ctx, "mApplicationContext", "Landroid/content/Context;", 8);
    AddIntrinsicMethod(ctx, "getPackageName", {}, "Ljava/lang/String;", pub, CtxGetPackageName);
    AddIntrinsicMethod(ctx, "getOpPackageName", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageName);
    AddIntrinsicMethod(ctx, "getApplicationContext", {}, "Landroid/content/Context;", pub,
                       CtxGetApplicationContext);
    AddIntrinsicMethod(ctx, "getBaseContext", {}, "Landroid/content/Context;", pub,
                       CtxGetBaseContext);
    AddIntrinsicMethod(ctx, "getClassLoader", {}, "Ljava/lang/ClassLoader;", pub,
                       CtxGetClassLoaderIntrinsic);
    // 系统服务面：audio -> AudioManager 单例（AOSP ActivityThread 服务缓存同形）
    AddIntrinsicMethod(ctx, "getSystemService", {"Ljava/lang/String;"}, "Ljava/lang/Object;", pub,
                       CtxGetSystemService);
    AddIntrinsicMethod(ctx, "getSystemService", {"Ljava/lang/Class;"}, "Ljava/lang/Object;", pub,
                       CtxGetSystemServiceClass);
    AddIntrinsicMethod(ctx, "getDisplay", {}, "Landroid/view/Display;", pub, CtxGetDisplay);
    // 主 Looper/执行器与权限面（AOSP Context 常用组；权限为已授权投影）
    AddIntrinsicMethod(ctx, "getMainLooper", {}, "Landroid/os/Looper;", pub, CtxGetMainLooper);
    AddIntrinsicMethod(ctx, "getMainExecutor", {}, "Ljava/util/concurrent/Executor;", pub,
                       ReturnNull);
    AddIntrinsicMethod(ctx, "checkSelfPermission", {"Ljava/lang/String;"}, "I", pub,
                       CtxCheckSelfPermission);
    AddIntrinsicMethod(ctx, "checkCallingOrSelfPermission", {"Ljava/lang/String;"}, "I", pub,
                       CtxCheckCallingOrSelfPermission);
    AddIntrinsicMethod(ctx, "checkCallingPermission", {"Ljava/lang/String;"}, "I", pub,
                       CtxCheckCallingPermission);
    AddIntrinsicMethod(ctx, "checkPermission",
                       {"Ljava/lang/String;", "I", "I"}, "I", pub,
                       CtxCheckPermission);
    AddIntrinsicMethod(ctx, "enforceCallingOrSelfPermission",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "V", pub,
                       CtxEnforceCallingOrSelfPermission);
    AddIntrinsicMethod(ctx, "enforcePermission",
                       {"Ljava/lang/String;", "I", "I", "Ljava/lang/String;"}, "V",
                       pub, CtxEnforcePermission);
    AddIntrinsicMethod(ctx, "revokeSelfPermissionOnKill",
                       {"Ljava/lang/String;"}, "V", pub,
                       CtxRevokeSelfPermissionOnKill);
    AddIntrinsicMethod(ctx, "revokeSelfPermissionsOnKill",
                       {"Ljava/util/Collection;"}, "V", pub,
                       CtxRevokeSelfPermissionsOnKill);
    AddIntrinsicMethod(ctx, "getObbDir", {}, "Ljava/io/File;", pub, CtxGetCacheDir);
    AddIntrinsicMethod(ctx, "getExternalMediaDirs", {}, "[Ljava/io/File;", pub,
                       CtxGetExternalMediaDirs);
    // String 资源带参形态（Context.getString(id, args...) = getResources().getString 委派）
    AddIntrinsicMethod(ctx, "getString", {"I", "[Ljava/lang/Object;"}, "Ljava/lang/String;", pub,
                       CtxGetStringArgs);
    AddIntrinsicMethod(ctx, "getText", {"I", "[Ljava/lang/CharSequence;"},
                       "Ljava/lang/CharSequence;", pub, CtxGetStringArgs);
    // 广播注册面（无广播派发源：注册成功语义 = 返回 null sticky Intent；
    // unregister 安全空转——壳/SDK 启动链消费）
    AddIntrinsicMethod(ctx, "registerReceiver",
                       {"Landroid/content/BroadcastReceiver;", "Landroid/content/IntentFilter;"},
                       "Landroid/content/Intent;", pub, ReturnNull);
    AddIntrinsicMethod(ctx, "registerReceiver",
                       {"Landroid/content/BroadcastReceiver;", "Landroid/content/IntentFilter;",
                        "I"},
                       "Landroid/content/Intent;", pub, ReturnNull);
    AddIntrinsicMethod(ctx, "registerReceiver",
                       {"Landroid/content/BroadcastReceiver;", "Landroid/content/IntentFilter;",
                        "Ljava/lang/String;", "Landroid/os/Handler;"},
                       "Landroid/content/Intent;", pub, ReturnNull);
    AddIntrinsicMethod(ctx, "registerReceiver",
                       {"Landroid/content/BroadcastReceiver;", "Landroid/content/IntentFilter;",
                        "Ljava/lang/String;", "Landroid/os/Handler;", "I"},
                       "Landroid/content/Intent;", pub, ReturnNull);
    AddIntrinsicMethod(ctx, "unregisterReceiver", {"Landroid/content/BroadcastReceiver;"}, "V",
                       pub, NoOp);
    // Service 启动面：VM 不承载系统 Service 管理（宿主 AMS 归桥接）；AOSP
    // startService 返回待启动 ComponentName，未解析到组件 = null（不伪造）。
    AddIntrinsicMethod(ctx, "startService", {"Landroid/content/Intent;"},
                       "Landroid/content/ComponentName;", pub, CtxStartService);
    AddIntrinsicMethod(ctx, "startForegroundService", {"Landroid/content/Intent;"},
                       "Landroid/content/ComponentName;", pub, CtxStartForegroundService);
    // Service 绑定面（同进程本地服务；FileDownloader 等 SDK 下载链依赖）：
    // 实例化 + attach 上下文 + onCreate/onBind + onServiceConnected 回调。
    // binder 缝走 lib Binder.queryLocalInterface 本地短路（AIDL Stub.asInterface
    // 同进程直调，不经 Parcel.transact）。
    AddIntrinsicMethod(ctx, "bindService",
                       {"Landroid/content/Intent;", "Landroid/content/ServiceConnection;", "I"},
                       "Z", pub, CtxBindService);
    AddIntrinsicMethod(ctx, "unbindService", {"Landroid/content/ServiceConnection;"}, "V", pub,
                       CtxUnbindService);
    AddIntrinsicMethod(ctx, "stopService", {"Landroid/content/Intent;"}, "Z", pub,
                       CtxStopService);
    AddIntrinsicMethod(ctx, "createPackageContext", {"Ljava/lang/String;", "I"},
                       "Landroid/content/Context;", pub, CtxCreatePackageContext);
    AddIntrinsicMethod(ctx, "getAssets", {}, "Landroid/content/res/AssetManager;", pub,
                       ResGetAssets);
    // Resources 面（docs 20 章）：app 资源表单例（SetContextResources 装配）
    AddIntrinsicMethod(ctx, "getResources", {}, "Landroid/content/res/Resources;", pub,
                       CtxGetResources);
    // 主题面（AOSP ContextThemeWrapper/Activity.getTheme；侧表懒建）
    AddIntrinsicMethod(ctx, "getTheme", {}, "Landroid/content/res/Resources$Theme;", pub,
                       CtxGetTheme);
    AddIntrinsicMethod(ctx, "setTheme", {"I"}, "V", pub, ActSetTheme);
    AddIntrinsicMethod(ctx, "getThemeResId", {}, "I", pub,
                       [](VMState& s, VObject*, const Value*, size_t, bool* ok) {
                         (void)s;
                         *ok = true;
                         Value r{};
                         r.i = GetAppThemeResId();
                         return r;
                       });
    // 资源值面（AOSP ContextImpl：getResources().get* 委派；arsc 值缝）
    AddIntrinsicMethod(ctx, "getString", {"I"}, "Ljava/lang/String;", pub, CtxGetString);
    AddIntrinsicMethod(ctx, "getText", {"I"}, "Ljava/lang/CharSequence;", pub, CtxGetText);
    AddIntrinsicMethod(ctx, "getStringArray", {"I"}, "[Ljava/lang/String;", pub, CtxGetStringArray);
    AddIntrinsicMethod(ctx, "getTextArray", {"I"}, "[Ljava/lang/CharSequence;", pub,
                       CtxGetTextArray);
    // SharedPreferences 面（§31.7 B 档 lib 缝：转调 lib SharedPreferencesImpl.getInstance(name)）
    AddIntrinsicMethod(ctx, "getSharedPreferences", {"Ljava/lang/String;", "I"},
                       "Landroid/content/SharedPreferences;", pub, CtxGetSharedPreferences);
    // 设备保护存储面（VM 单存储面等价语义）
    AddIntrinsicMethod(ctx, "createDeviceProtectedStorageContext", {},
                       "Landroid/content/Context;", pub, CtxDeviceProtectedContext);
    AddIntrinsicMethod(ctx, "isDeviceProtectedStorage", {}, "Z", pub, CtxIsDeviceProtected);
    AddIntrinsicMethod(ctx, "moveSharedPreferencesFrom",
                       {"Landroid/content/Context;", "Ljava/lang/String;"}, "Z", pub,
                       CtxMoveSharedPreferencesFrom);
    // 文件/存储面（AOSP ContextImpl 语义；数据根 = SetContextDataDir 落点）
    AddIntrinsicMethod(ctx, "getDataDir", {}, "Ljava/io/File;", pub, CtxGetDataDir);
    AddIntrinsicMethod(ctx, "getFilesDir", {}, "Ljava/io/File;", pub, CtxGetFilesDir);
    AddIntrinsicMethod(ctx, "openFileOutput", {"Ljava/lang/String;", "I"},
                       "Ljava/io/FileOutputStream;", pub, CtxOpenFileOutput);
    AddIntrinsicMethod(ctx, "openFileInput", {"Ljava/lang/String;"},
                       "Ljava/io/FileInputStream;", pub, CtxOpenFileInput);
    AddIntrinsicMethod(ctx, "getColor", {"I"}, "I", pub, CtxGetColor);
    // createConfigurationContext：返回独立配置上下文（资源表 = 全局资源表副本
    // + 覆盖配置）。AOSP 返回新 ContextImpl；AppCompat ContextThemeWrapper 的
    // getResources() 会 createConfigurationContext(cfg).getResources()——返回
    // self 会让其进入 getResources <-> b() 无限递归（实测 activity.attach
    // StackOverflowError）。VM 资源表单一，副本仅覆盖 Configuration 字段。
    AddIntrinsicMethod(ctx, "createConfigurationContext",
                       {"Landroid/content/res/Configuration;"},
                       "Landroid/content/Context;", pub, CtxCreateConfigurationContext);
    AddIntrinsicMethod(ctx, "createDisplayContext", {"Landroid/view/Display;"},
                       "Landroid/content/Context;", pub, CtxReturnSelf);
    // 独立配置上下文（createConfigurationContext 落点；资源表字段态）
    // 继承 Context 的 mPackageName@0 / mApplicationContext@8，自有资源字段必须
    // 从 16 起排，不能与 mPackageName 重叠（否则 getPackageName 返回 Resources）。
    VClass* vm_config_ctx =
        MakeClass(linker, &all, "Landroid/content/VmConfigurationContext;", ctx, 48, pub);
    if (vm_config_ctx != nullptr) {
      AddInstanceField(vm_config_ctx, "mResources", "Landroid/content/res/Resources;", 16);
      // AOSP createConfigurationContext 返回 ContextImpl：保留
      // ContextImpl.mPackageInfo(LoadedApk)/mLoadedApk/mOuterContext 语义，
      // 供反射读取 ClassLoader 等框架字段（与普通 ContextImpl 一致）。
      AddInstanceField(vm_config_ctx, "mPackageInfo", "Landroid/app/LoadedApk;", 24);
      AddInstanceField(vm_config_ctx, "mLoadedApk", "Landroid/app/LoadedApk;", 32);
      AddInstanceField(vm_config_ctx, "mOuterContext", "Landroid/content/Context;", 40);
      AddIntrinsicMethod(vm_config_ctx, "getResources", {},
                         "Landroid/content/res/Resources;", pub, VmConfigCtxGetResources);
      AddIntrinsicMethod(vm_config_ctx, "getClassLoader", {},
                         "Ljava/lang/ClassLoader;", pub, CtxGetClassLoaderIntrinsic);
    }
    // android.content.VmPrefsStore：lib SharedPreferencesImpl 落盘钩子
    VClass* vm_prefs =
        MakeClass(linker, &all, "Landroid/content/VmPrefsStore;", object, 0, pub);
    if (vm_prefs != nullptr) {
      AddIntrinsicMethod(vm_prefs, "read", {"Ljava/lang/String;"}, "Ljava/lang/String;", stat,
                         VmPrefsRead);
      AddIntrinsicMethod(vm_prefs, "write", {"Ljava/lang/String;", "Ljava/lang/String;"}, "V",
                         stat, VmPrefsWrite);
      AddIntrinsicMethod(vm_prefs, "decodeV2", {"Ljava/lang/String;"}, "Ljava/lang/String;",
                         stat, VmPrefsDecodeV2);
      AddIntrinsicMethod(vm_prefs, "encodeV2", {"Ljava/lang/String;"}, "Ljava/lang/String;",
                         stat, VmPrefsEncodeV2);
      AddIntrinsicMethod(vm_prefs, "decodeV1", {"Ljava/lang/String;"}, "Ljava/lang/String;",
                         stat, VmPrefsDecodeV1);
    }
    // org.json.VmJson：JSONTokener 字符扫描/转义快路径（纯 native，避免逐字符解释执行）。
    VClass* vm_json =
        MakeClass(linker, &all, "Lorg/json/VmJson;", object, 0, pub);
    if (vm_json != nullptr) {
      AddIntrinsicMethod(vm_json, "scanClean", {"Ljava/lang/String;", "I"}, "J", stat,
                         VmJsonScanClean);
      AddIntrinsicMethod(vm_json, "scanString", {"Ljava/lang/String;", "I", "I"}, "J", stat,
                         VmJsonScanString);
      AddIntrinsicMethod(vm_json, "scanTo", {"Ljava/lang/String;", "I", "Ljava/lang/String;"},
                         "I", stat, VmJsonScanTo);
      AddIntrinsicMethod(vm_json, "unescapeString", {"Ljava/lang/String;", "I", "I"},
                         "Ljava/lang/String;", stat, VmJsonUnescapeString);
    }
    // java.util.regex.VmRegex：宿主正则桥（匹配/分组委托宿主 ART Pattern）。
    VClass* vm_regex =
        MakeClass(linker, &all, "Ljava/util/regex/VmRegex;", object, 0, pub);
    if (vm_regex != nullptr) {
      AddIntrinsicMethod(vm_regex, "match",
                         {"Ljava/lang/String;", "I", "Ljava/lang/String;", "I", "I", "I"},
                         "[Ljava/lang/Object;", stat, VmRegexMatch);
      AddIntrinsicMethod(vm_regex, "replace",
                         {"Ljava/lang/String;", "I", "Ljava/lang/String;",
                          "Ljava/lang/String;", "Z"},
                         "Ljava/lang/String;", stat, VmRegexReplace);
    }
    // Context.getDrawable(int) = getResources().getDrawable(id)（AOSP ContextImpl）
    AddIntrinsicMethod(ctx, "getDrawable", {"I"}, "Landroid/graphics/drawable/Drawable;", pub,
                       [](VMState& s, VObject* self, const Value* a, size_t n, bool* ok) {
                         (void)self;
                         *ok = true;
                         Value r{};
                         VObject* res = nullptr;
                         {
                           std::lock_guard<std::mutex> lock(g_ctx_state_mutex);
                           res = g_context_resources;
                         }
                         if (res != nullptr) return ResGetDrawable(s, res, a, n, ok);
                         return r;
                       });
    // obtainStyledAttributes 三形态（主题值面后置；空值 TypedArray，getter 走默认）
    AddIntrinsicMethod(ctx, "obtainStyledAttributes",
                       {"Landroid/util/AttributeSet;", "[I"},
                       "Landroid/content/res/TypedArray;", pub, CtxObtainStyledAttributes);
    AddIntrinsicMethod(ctx, "obtainStyledAttributes",
                       {"Landroid/util/AttributeSet;", "[I", "I", "I"},
                       "Landroid/content/res/TypedArray;", pub, CtxObtainStyledAttributes);
    AddIntrinsicMethod(ctx, "obtainStyledAttributes", {"[I"},
                       "Landroid/content/res/TypedArray;", pub, CtxObtainStyledAttributes);
    AddIntrinsicMethod(ctx, "obtainStyledAttributes", {"I", "[I"},
                       "Landroid/content/res/TypedArray;", pub, CtxObtainStyledAttrsRes);
    AddIntrinsicMethod(ctx, "getCacheDir", {}, "Ljava/io/File;", pub, CtxGetCacheDir);
    // 外部存储面（AOSP ContextImpl.getExternal*Dirs；FileProvider paths 的
    // external-files-path/external-cache-path/external-media-path 消费面）
    AddIntrinsicMethod(ctx, "getExternalFilesDir", {"Ljava/lang/String;"}, "Ljava/io/File;", pub,
                       CtxGetExternalFilesDir);
    AddIntrinsicMethod(ctx, "getExternalFilesDirs", {"Ljava/lang/String;"},
                       "[Ljava/io/File;", pub, CtxGetExternalFilesDirs);
    AddIntrinsicMethod(ctx, "getExternalCacheDir", {}, "Ljava/io/File;", pub,
                       CtxGetExternalCacheDir);
    AddIntrinsicMethod(ctx, "getExternalCacheDirs", {}, "[Ljava/io/File;", pub,
                       CtxGetExternalCacheDirs);
    AddIntrinsicMethod(ctx, "getExternalMediaDirs", {}, "[Ljava/io/File;", pub,
                       CtxGetExternalMediaDirs);
    AddIntrinsicMethod(ctx, "getCodeCacheDir", {}, "Ljava/io/File;", pub, CtxGetCodeCacheDir);
    AddIntrinsicMethod(ctx, "getNoBackupFilesDir", {}, "Ljava/io/File;", pub,
                       CtxGetNoBackupFilesDir);
    AddIntrinsicMethod(ctx, "getDir", {"Ljava/lang/String;", "I"}, "Ljava/io/File;", pub,
                       CtxGetDir);
    AddIntrinsicMethod(ctx, "getDatabasePath", {"Ljava/lang/String;"}, "Ljava/io/File;", pub,
                       CtxGetDatabasePath);
    AddIntrinsicMethod(
        ctx, "openOrCreateDatabase",
        {"Ljava/lang/String;", "I",
         "Landroid/database/sqlite/SQLiteDatabase$CursorFactory;"},
        "Landroid/database/sqlite/SQLiteDatabase;", pub, CtxOpenOrCreateDatabase);
    AddIntrinsicMethod(
        ctx, "openOrCreateDatabase",
        {"Ljava/lang/String;", "I",
         "Landroid/database/sqlite/SQLiteDatabase$CursorFactory;",
         "Landroid/database/DatabaseErrorHandler;"},
        "Landroid/database/sqlite/SQLiteDatabase;", pub, CtxOpenOrCreateDatabase);
    AddIntrinsicMethod(ctx, "getDatabaseNames", {}, "[Ljava/lang/String;", pub,
                       CtxGetDatabaseNames);
    AddIntrinsicMethod(ctx, "deleteDatabase", {"Ljava/lang/String;"}, "Z", pub,
                       CtxDeleteDatabase);
    AddIntrinsicMethod(ctx, "getSharedPreferencesPath", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetSharedPreferencesPath);
    // AOSP 隐藏公共 API（@UnsupportedAppUsage）：Context.getSharedPrefsFile(String)
    // 与 getSharedPreferencesPath 同实现（ContextImpl 中前者直接转发后者），
    // app 通过反射 getMethod("getSharedPrefsFile", String.class) 访问。
    AddIntrinsicMethod(ctx, "getSharedPrefsFile", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetSharedPreferencesPath);
    AddIntrinsicMethod(ctx, "moveDatabaseFrom",
                       {"Landroid/content/Context;", "Ljava/lang/String;"}, "Z", pub,
                       CtxMoveDatabaseFrom);
    // 服务桥（系统服务单例；AOSP 同 PM 全 Context 可得）
    AddIntrinsicMethod(ctx, "getPackageManager", {}, "Landroid/content/pm/PackageManager;", pub,
                       CtxGetPackageManager);
    AddIntrinsicMethod(ctx, "getApplicationInfo", {}, "Landroid/content/pm/ApplicationInfo;", pub,
                       CtxGetApplicationInfo);
    AddIntrinsicMethod(ctx, "getPackageCodePath", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageCodePath);
    AddIntrinsicMethod(ctx, "getPackageResourcePath", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageCodePath);
    // ContentResolver 面（§31.7 B 档：CRUD 路由钩子单例，AOSP ContextImpl.mResolver）
    AddIntrinsicMethod(ctx, "getContentResolver", {}, "Landroid/content/ContentResolver;", pub,
                       CtxGetContentResolver);
    // startActivity/startActivities：AOSP 经 AMS 拉起目标 Activity 的 Context 面；
    // 非 Activity Context 同样必须真实入队，不能退化为 NoOp API 桩。
    AddIntrinsicMethod(ctx, "startActivity", {"Landroid/content/Intent;"}, "V", pub,
                       CtxStartActivity);
    AddIntrinsicMethod(ctx, "startActivity", {"Landroid/content/Intent;", "Landroid/os/Bundle;"},
                       "V", pub, CtxStartActivity);
    AddIntrinsicMethod(ctx, "startActivities", {"[Landroid/content/Intent;"}, "V", pub,
                       CtxStartActivities);
    AddIntrinsicMethod(ctx, "startActivities",
                       {"[Landroid/content/Intent;", "Landroid/os/Bundle;"}, "V", pub,
                       CtxStartActivities);
  }

  // ---- android.content.ContextWrapper（mBase；attachBaseContext 语义落点） ----
  VClass* ctx_wrapper = nullptr;
  if (ctx != nullptr) {
    ctx_wrapper = MakeClass(linker, &all, "Landroid/content/ContextWrapper;", ctx, 24, kAccPublic);
    AddInstanceField(ctx_wrapper, "mBase", "Landroid/content/Context;", 16);
    AddMethodSkeleton(ctx_wrapper, "<init>", {}, "V", ctor);
    AddIntrinsicMethod(ctx_wrapper, "<init>", {"Landroid/content/Context;"}, "V", ctor, CWInitBase);
    AddIntrinsicMethod(ctx_wrapper, "attachBaseContext", {"Landroid/content/Context;"}, "V",
                       kAccProtected, CWAttachBaseContext);
    // AOSP ContextWrapper 将包路径查询委派给 mBase；此处统一投影当前 app
    // 的 guest APK 路径，避免落回 api_stubs 的 ReturnNull 桩。
    AddIntrinsicMethod(ctx_wrapper, "getPackageName", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageName);
    AddIntrinsicMethod(ctx_wrapper, "getApplicationContext", {}, "Landroid/content/Context;",
                       pub, CtxGetApplicationContext);
    AddIntrinsicMethod(ctx_wrapper, "getBaseContext", {}, "Landroid/content/Context;", pub,
                       CtxGetBaseContext);
    AddIntrinsicMethod(ctx_wrapper, "getResources", {}, "Landroid/content/res/Resources;", pub,
                       CtxGetResources);
    AddIntrinsicMethod(ctx_wrapper, "getTheme", {}, "Landroid/content/res/Resources$Theme;",
                       pub, CtxGetTheme);
    AddIntrinsicMethod(ctx_wrapper, "getSystemService", {"Ljava/lang/String;"},
                       "Ljava/lang/Object;", pub, CtxGetSystemService);
    AddIntrinsicMethod(ctx_wrapper, "getSystemService", {"Ljava/lang/Class;"},
                       "Ljava/lang/Object;", pub, CtxGetSystemServiceClass);
    AddIntrinsicMethod(ctx_wrapper, "getDisplay", {}, "Landroid/view/Display;", pub,
                       CtxGetDisplay);
    AddIntrinsicMethod(ctx_wrapper, "checkSelfPermission", {"Ljava/lang/String;"}, "I", pub,
                       CtxCheckSelfPermission);
    AddIntrinsicMethod(ctx_wrapper, "enforceCallingOrSelfPermission",
                       {"Ljava/lang/String;", "Ljava/lang/String;"}, "V", pub,
                       CtxEnforceCallingOrSelfPermission);
    AddIntrinsicMethod(ctx_wrapper, "getPackageCodePath", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageCodePath);
    AddIntrinsicMethod(ctx_wrapper, "getPackageResourcePath", {}, "Ljava/lang/String;", pub,
                       CtxGetPackageCodePath);
    // ContextWrapper.startActivity(s)：AOSP 委派 mBase；VM 统一落到 AMS 启动语义，
    // 避免 Application/ContextThemeWrapper 命中 NoOp 桩（如 LarkContext.getApplication()
    // 作为非 Activity Context 调 startActivity 静默丢弃登录 Intent）。
    AddIntrinsicMethod(ctx_wrapper, "startActivity", {"Landroid/content/Intent;"}, "V", pub,
                       CtxStartActivity);
    AddIntrinsicMethod(ctx_wrapper, "startActivity",
                       {"Landroid/content/Intent;", "Landroid/os/Bundle;"}, "V", pub,
                       CtxStartActivity);
    AddIntrinsicMethod(ctx_wrapper, "startActivities", {"[Landroid/content/Intent;"}, "V", pub,
                       CtxStartActivities);
    AddIntrinsicMethod(ctx_wrapper, "startActivities",
                       {"[Landroid/content/Intent;", "Landroid/os/Bundle;"}, "V", pub,
                       CtxStartActivities);
    // AOSP ContextWrapper 的存储/包信息 API 与 Context 同语义（单应用上下文
    // 面；Application / ContextThemeWrapper 等 wrapper 调用必须落到真实目录，
    // 不能落回 api_stubs 的 ReturnNull 桩）。
    AddIntrinsicMethod(ctx_wrapper, "getDataDir", {}, "Ljava/io/File;", pub, CtxGetDataDir);
    AddIntrinsicMethod(ctx_wrapper, "getFilesDir", {}, "Ljava/io/File;", pub, CtxGetFilesDir);
    AddIntrinsicMethod(ctx_wrapper, "getCacheDir", {}, "Ljava/io/File;", pub, CtxGetCacheDir);
    AddIntrinsicMethod(ctx_wrapper, "getCodeCacheDir", {}, "Ljava/io/File;", pub,
                       CtxGetCodeCacheDir);
    AddIntrinsicMethod(ctx_wrapper, "getNoBackupFilesDir", {}, "Ljava/io/File;", pub,
                       CtxGetNoBackupFilesDir);
    AddIntrinsicMethod(ctx_wrapper, "getFileStreamPath", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetFileStreamPath);
    AddIntrinsicMethod(ctx_wrapper, "getDir", {"Ljava/lang/String;", "I"}, "Ljava/io/File;",
                       pub, CtxGetDir);
    AddIntrinsicMethod(ctx_wrapper, "getDatabasePath", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetDatabasePath);
    AddIntrinsicMethod(ctx_wrapper, "getExternalFilesDir", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetExternalFilesDir);
    AddIntrinsicMethod(ctx_wrapper, "getExternalFilesDirs", {"Ljava/lang/String;"},
                       "[Ljava/io/File;", pub, CtxGetExternalFilesDirs);
    AddIntrinsicMethod(ctx_wrapper, "getExternalCacheDir", {}, "Ljava/io/File;", pub,
                       CtxGetExternalCacheDir);
    AddIntrinsicMethod(ctx_wrapper, "getExternalCacheDirs", {}, "[Ljava/io/File;", pub,
                       CtxGetExternalCacheDirs);
    AddIntrinsicMethod(ctx_wrapper, "getExternalMediaDirs", {}, "[Ljava/io/File;", pub,
                       CtxGetExternalMediaDirs);
    AddIntrinsicMethod(ctx_wrapper, "getObbDir", {}, "Ljava/io/File;", pub, CtxGetCacheDir);
    AddIntrinsicMethod(ctx_wrapper, "getObbDirs", {}, "[Ljava/io/File;", pub, CtxGetCacheDir);
    AddIntrinsicMethod(ctx_wrapper, "openFileOutput", {"Ljava/lang/String;", "I"},
                       "Ljava/io/FileOutputStream;", pub, CtxOpenFileOutput);
    AddIntrinsicMethod(ctx_wrapper, "openFileInput", {"Ljava/lang/String;"},
                       "Ljava/io/FileInputStream;", pub, CtxOpenFileInput);
    AddIntrinsicMethod(ctx_wrapper, "deleteDatabase", {"Ljava/lang/String;"}, "Z", pub,
                       CtxDeleteDatabase);
    AddIntrinsicMethod(ctx_wrapper, "databaseList", {}, "[Ljava/lang/String;", pub,
                       CtxGetDatabaseNames);
    AddIntrinsicMethod(ctx_wrapper, "getSharedPreferencesPath", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetSharedPreferencesPath);
    AddIntrinsicMethod(ctx_wrapper, "getSharedPrefsFile", {"Ljava/lang/String;"},
                       "Ljava/io/File;", pub, CtxGetSharedPreferencesPath);
    AddIntrinsicMethod(ctx_wrapper, "getSharedPreferences",
                       {"Ljava/lang/String;", "I"}, "Landroid/content/SharedPreferences;", pub,
                       CtxGetSharedPreferences);
    AddIntrinsicMethod(ctx_wrapper, "getApplicationInfo", {},
                       "Landroid/content/pm/ApplicationInfo;", pub, CtxGetApplicationInfo);
    AddIntrinsicMethod(ctx_wrapper, "getContentResolver", {},
                       "Landroid/content/ContentResolver;", pub, CtxGetContentResolver);
    AddIntrinsicMethod(ctx_wrapper, "getMainLooper", {}, "Landroid/os/Looper;", pub,
                       CtxGetMainLooper);
    AddIntrinsicMethod(ctx_wrapper, "getClassLoader", {}, "Ljava/lang/ClassLoader;", pub,
                       CtxGetClassLoaderIntrinsic);
    AddIntrinsicMethod(ctx_wrapper, "getPackageManager", {},
                       "Landroid/content/pm/PackageManager;", pub, CtxGetPackageManager);
    AddIntrinsicMethod(ctx_wrapper, "checkCallingOrSelfPermission", {"Ljava/lang/String;"}, "I",
                       pub, CtxCheckCallingOrSelfPermission);
    AddIntrinsicMethod(ctx_wrapper, "checkPermission",
                       {"Ljava/lang/String;", "I", "I"}, "I", pub, CtxCheckPermission);
  }

  VClass* ctx_theme = nullptr;
  if (ctx_wrapper != nullptr) {
    ctx_theme =
        MakeClass(linker, &all, "Landroid/content/ContextThemeWrapper;", ctx_wrapper, 32, kAccPublic);
    // ContextWrapper.mBase@16 之后（勿与 mBase 重叠：0x..90 指针被读成 int 事故）
    AddInstanceField(ctx_theme, "mThemeResId", "I", 24);
    AddMethodSkeleton(ctx_theme, "<init>", {}, "V", ctor);
    AddMethodSkeleton(ctx_theme, "<init>", {"Landroid/content/Context;"}, "V", ctor);
    // AOSP android.view.ContextThemeWrapper（平台侧同名类，AppCompat wrapContext
    // 构造面）：extends content.ContextThemeWrapper。(Context,int)/(Context,Theme)
    VClass* view_ctx_theme =
        MakeClass(linker, &all, "Landroid/view/ContextThemeWrapper;", ctx_theme, 32, kAccPublic);
    if (view_ctx_theme != nullptr) {
      AddIntrinsicMethod(view_ctx_theme, "<init>", {"Landroid/content/Context;"}, "V", ctor,
                         CWInitBase);
      AddIntrinsicMethod(view_ctx_theme, "<init>", {"Landroid/content/Context;", "I"}, "V",
                         ctor, ContextThemeWrapperInitRes);
      AddIntrinsicMethod(view_ctx_theme, "<init>",
                         {"Landroid/content/Context;", "Landroid/content/res/Resources$Theme;"},
                         "V", ctor, ContextThemeWrapperInitTheme);
      AddIntrinsicMethod(view_ctx_theme, "getTheme", {},
                         "Landroid/content/res/Resources$Theme;", pub, CtxGetTheme);
      AddIntrinsicMethod(view_ctx_theme, "setTheme", {"I"}, "V", pub, ContextThemeWrapperSetTheme);
      AddIntrinsicMethod(view_ctx_theme, "applyOverrideConfiguration",
                         {"Landroid/content/res/Configuration;"}, "V", pub, NoOp);
      AddIntrinsicMethod(view_ctx_theme, "getResources", {},
                         "Landroid/content/res/Resources;", pub, CtxGetResources);
      AddIntrinsicMethod(view_ctx_theme, "getAssets", {},
                         "Landroid/content/res/AssetManager;", pub, ResGetAssets);
    }
  }

  // android.app.Service is a runtime-lib class. These statics are the narrow
  // seam to the VM-owned GuestServiceRuntime record.
  VClass* vm_service =
      MakeClass(linker, &all, "Landroid/app/VmService;", object, 0, pub | kAccFinal);
  if (vm_service != nullptr) {
    AddIntrinsicMethod(vm_service, "stopSelf", {"Landroid/app/Service;"}, "V", stat,
                       VmServiceStopSelf);
    AddIntrinsicMethod(vm_service, "stopSelf", {"Landroid/app/Service;", "I"}, "V", stat,
                       VmServiceStopSelfWithId);
    AddIntrinsicMethod(vm_service, "stopSelfResult",
                       {"Landroid/app/Service;", "I"}, "Z", stat, VmServiceStopSelfResult);
    AddIntrinsicMethod(vm_service, "startForeground",
                       {"Landroid/app/Service;", "I", "Landroid/app/Notification;"}, "V", stat,
                       VmServiceStartForeground);
    AddIntrinsicMethod(vm_service, "stopForeground", {"Landroid/app/Service;", "I"}, "V", stat,
                       VmServiceStopForeground);
    AddIntrinsicMethod(vm_service, "isForeground", {"Landroid/app/Service;"}, "Z", stat,
                       VmServiceIsForeground);
  }

  // ---- android.content.Intent：lib 归位（§31.7 B 档 POJO→lib——Intent 数据面
  // putExtra/getXxxExtra 族随 runtime.dex android/content/Intent.java 承接），
  // 不再内建 ----

  // ---- android.os.Bundle：lib 归位（§31.7 B 档 POJO→lib），不再内建 ----

  VClass* vm_instrumentation =
      MakeClass(linker, &all, "Landroid/app/VmInstrumentation;", object, 0, pub | kAccFinal);
  if (vm_instrumentation != nullptr) {
    AddIntrinsicMethod(vm_instrumentation, "newApplication",
                       {"Ljava/lang/Class;", "Landroid/content/Context;"}, "Landroid/app/Application;",
                       stat, InstrNewApplication);
    AddIntrinsicMethod(vm_instrumentation, "callApplicationOnCreate",
                       {"Landroid/app/Application;"}, "V", stat, InstrCallApplicationOnCreate);
    AddIntrinsicMethod(vm_instrumentation, "callActivityOnCreate",
                       {"Landroid/app/Activity;", "Landroid/os/Bundle;"}, "V", stat,
                       InstrCallActivityOnCreate);
  }

  VClass* vm_activity =
      MakeClass(linker, &all, "Landroid/app/VmHostActivity;",
                object, 0, pub | kAccFinal);
  if (vm_activity != nullptr) {
    AddIntrinsicMethod(vm_activity, "getWindow", {"Landroid/app/Activity;"},
                       "Landroid/view/Window;", stat, VmHostActivityGetWindow);
    AddIntrinsicMethod(vm_activity, "getApplication", {"Landroid/app/Activity;"},
                       "Landroid/app/Application;", stat, VmHostActivityGetApplication);
    AddIntrinsicMethod(vm_activity, "setContentView", {"Landroid/app/Activity;", "I"}, "V", stat,
                       VmHostActivitySetContentView);
    AddIntrinsicMethod(vm_activity, "addContentView",
                       {"Landroid/app/Activity;", "Landroid/view/View;",
                        "Landroid/view/ViewGroup$LayoutParams;"},
                       "V", stat, VmHostActivityAddContentView);
    AddIntrinsicMethod(vm_activity, "startActivity",
                       {"Landroid/app/Activity;", "Landroid/content/Intent;"}, "V", stat,
                       VmHostActivityStartActivity);
    AddIntrinsicMethod(vm_activity, "startActivityForResult",
                       {"Landroid/app/Activity;", "Landroid/content/Intent;", "I"}, "V", stat,
                       VmHostActivityStartActivityForResult);
    AddIntrinsicMethod(vm_activity, "finish", {"Landroid/app/Activity;"}, "V", stat,
                       VmHostActivityFinish);
    AddIntrinsicMethod(vm_activity, "getProcessName", {}, "Ljava/lang/String;", stat,
                       VmHostActivityGetProcessName);
  }

  VClass* vm_fragment =
      MakeClass(linker, &all, "Landroid/app/VmFragment;", object, 0, pub | kAccFinal);
  if (vm_fragment != nullptr) {
    AddIntrinsicMethod(vm_fragment, "managerFor", {"Landroid/app/Activity;"},
                       "Landroid/app/FragmentManager;", stat, VmFragmentManagerForActivity);
  }

  return nullptr;
}

}  // namespace nestvm::runtime
