// android.media 最小内建面（AudioManager/AudioDeviceInfo/MediaPlayer）——
// framework 桥接档：设备播放面归宿主（后续桥接），本层保证 Java 语义形状
// （对象可构造、方法不缺失、返回值类型正确）。首个消费方 = target-app
// MainActivity.initializeMedia（音频管理器身份断言 + MediaPlayer 准备/播放链）。
//
// 语义口径：
//   - Context.getSystemService(AUDIO_SERVICE/"audio") = AudioManager 单例
//     （AOSP ActivityThread 系统服务缓存同形；类/字符串两形同实例）。
//   - AudioManager.getDevices：本 VM 无音频设备桥，返回空 AudioDeviceInfo[]
//     （不伪造设备身份；app 侧 speaker=null 分支自然成立）。
//   - MediaPlayer：数据源/播放状态机为宿主桥接前的最小可执行形态（不产声）。
#include <string>

#include "core/builtins_api/common.h"
#include "core/builtins_api/builtins.h"
#include "core/class_linker.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/app.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/vm_types.h"
#include "hostbridge/host_values.h"

namespace nestvm::runtime {
using namespace object_access;
// AudioManager 单例（AOSP getSystemService(AUDIO_SERVICE) 缓存面同形）
VObject* AllocAudioManager(VMState& state) {
  if (state.guest.services.audio_manager != nullptr) return state.guest.services.audio_manager;
  // AudioManager 已归位 lib（android/media/AudioManager.java）：经 lib 构造器
  // 建实例（字段态初始化 mVolumes 等），lib 不可得时回落裸分配。
  bool lib_ok = true;
  VObject* obj = NewLibObject(state, "Landroid/media/AudioManager;", {}, nullptr, 0, &lib_ok);
  if (obj == nullptr) {
    state.ClearException();
    VClass* klass = state.linker->FindClass("Landroid/media/AudioManager;");
    if (klass == nullptr) return nullptr;
    obj = state.linker->AllocObject(klass);
  }
  if (obj == nullptr) return nullptr;
  state.guest.services.audio_manager = obj;
  if (state.heap != nullptr) state.heap->Pin(obj);  // 系统服务缓存即 GC 根
  return obj;
}

// com.nestvm.runtime.Host.get(String)：宿主快照读取（无键 = null）
Value HostGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  const std::string key = Mutf8Arg(args[0]);
  if (key == "vm.app.process_id" || key == "vm.app.child_process_id") {
    std::string id = std::to_string(state.guest.services.vm_process_id);
    std::u16string value16(id.begin(), id.end());
    r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(value16));
    return r;
  }
  if (key == "vm.app.parent_process_id") {
    std::string id = std::to_string(state.guest.services.vm_parent_process_id);
    std::u16string value16(id.begin(), id.end());
    r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(value16));
    return r;
  }
  if (key == "vm.app.uid") {
    std::string id = std::to_string(state.guest.services.vm_uid);
    std::u16string value16(id.begin(), id.end());
    r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(value16));
    return r;
  }
  if (key == "vm.host.pid") {
    // Host process identity is not part of the Guest VM namespace.
    return r;
  }
  std::string value;
  if (!hostbridge::GetHostValue(key, &value)) return r;
  std::u16string v(value.begin(), value.end());
  r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(v));
  return r;
}

// android.content.pm.VmHostFeatures.has(String)：宿主 PackageManager 特性真值
// （HostServiceSnapshot 以 '|' 分隔下发 pm.features）。
Value VmHostFeaturesHas(VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 1 || args[0].ref == nullptr) return r;
  const std::string feature = Mutf8Arg(args[0]);
  if (feature.empty()) return r;
  std::string features;
  if (!hostbridge::GetHostValue("pm.features", &features) || features.empty()) return r;
  size_t start = 0;
  while (start <= features.size()) {
    size_t end = features.find('|', start);
    if (end == std::string::npos) end = features.size();
    if (features.compare(start, end - start, feature) == 0) {
      r.i = 1;
      return r;
    }
    if (end == features.size()) break;
    start = end + 1;
  }
  return r;
}

// LocationManager 单例（AOSP getSystemService(LOCATION_SERVICE) 缓存面同形）。
VObject* AllocLocationManager(VMState& state) {
  if (state.guest.services.location_manager != nullptr) return state.guest.services.location_manager;
  bool lib_ok = true;
  VObject* obj =
      NewLibObject(state, "Landroid/location/LocationManager;", {}, nullptr, 0, &lib_ok);
  if (obj == nullptr) {
    state.ClearException();
    VClass* klass = state.linker->FindClass("Landroid/location/LocationManager;");
    if (klass == nullptr) return nullptr;
    obj = state.linker->AllocObject(klass);
  }
  if (obj == nullptr) return nullptr;
  state.guest.services.location_manager = obj;
  if (state.heap != nullptr) state.heap->Pin(obj);  // 系统服务缓存即 GC 根
  return obj;
}

// DisplayManager 单例（AOSP getSystemService(DISPLAY_SERVICE) 缓存面同形）。
VObject* AllocDisplayManager(VMState& state) {
  if (state.guest.services.display_manager != nullptr) {
    return state.guest.services.display_manager;
  }
  bool lib_ok = true;
  VObject* obj = NewLibObject(state, "Landroid/hardware/display/DisplayManager;", {},
                              nullptr, 0, &lib_ok);
  if (obj == nullptr) {
    state.ClearException();
    VClass* klass =
        state.linker->FindClass("Landroid/hardware/display/DisplayManager;");
    if (klass == nullptr) return nullptr;
    obj = state.linker->AllocObject(klass);
  }
  if (obj == nullptr) return nullptr;
  state.guest.services.display_manager = obj;
  if (state.heap != nullptr) state.heap->Pin(obj);
  return obj;
}

// Vibrator 单例（AOSP getSystemService(VIBRATOR_SERVICE) 缓存面同形）。
// Compose AndroidCompositionLocals 在构造期通过 getSystemService(Vibrator.class)
// 获取并查询 primitive 支持情况，null 会直接 NPE 打断遍历提交。
VObject* AllocVibrator(VMState& state) {
  if (state.guest.services.vibrator != nullptr) {
    return state.guest.services.vibrator;
  }
  bool lib_ok = true;
  VObject* obj = NewLibObject(state, "Landroid/os/Vibrator;", {}, nullptr, 0, &lib_ok);
  if (obj == nullptr) {
    state.ClearException();
    VClass* klass = state.linker->FindClass("Landroid/os/Vibrator;");
    if (klass == nullptr) return nullptr;
    obj = state.linker->AllocObject(klass);
  }
  if (obj == nullptr) return nullptr;
  state.guest.services.vibrator = obj;
  if (state.heap != nullptr) state.heap->Pin(obj);
  return obj;
}

VObject* AllocTelephonyManager(VMState& state) {
  if (state.guest.services.telephony_manager != nullptr) {
    return state.guest.services.telephony_manager;
  }
  bool lib_ok = true;
  VObject* obj = NewLibObject(state, "Landroid/telephony/TelephonyManager;", {}, nullptr, 0,
                              &lib_ok);
  if (obj == nullptr) {
    state.ClearException();
    VClass* klass = state.linker->FindClass("Landroid/telephony/TelephonyManager;");
    if (klass == nullptr) return nullptr;
    obj = state.linker->AllocObject(klass);
  }
  if (obj == nullptr) return nullptr;
  state.guest.services.telephony_manager = obj;
  if (state.heap != nullptr) state.heap->Pin(obj);
  return obj;
}

// Context.getSystemService(String)：audio -> AudioManager 单例；phone -> 桥接
// TelephonyManager（宿主真值快照）；其余 null（未桥接服务不伪造身份）。

namespace {
VObject* AllocShortcutManager(VMState& state, VObject* context) {
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader*>(context);
  bool sm_ok = true;
  VObject* sm = NewLibObject(state, "Landroid/content/pm/ShortcutManager;",
                             {"Landroid/content/Context;"}, &arg, 1, &sm_ok);
  if (sm == nullptr) state.ClearException();
  return sm;
}
}  // namespace

Value CtxGetSystemService(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1) return r;
  const std::string name = Mutf8Arg(args[0]);
  if (name == "audio") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocAudioManager(state));
  } else if (name == "phone") {
    // AOSP Context.TELEPHONY_SERVICE = "phone"
    r.ref = reinterpret_cast<ObjHeader*>(AllocTelephonyManager(state));
  } else if (name == "activity") {
    // AOSP Context.ACTIVITY_SERVICE：Glide/Room 等会读取内存类别。
    bool am_ok = true;
    VObject* am = NewLibObject(state, "Landroid/app/ActivityManager;", {}, nullptr, 0,
                               &am_ok);
    if (am == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(am);
  } else if (name == "connectivity") {
    // AOSP Context.CONNECTIVITY_SERVICE = "connectivity"（宿主在线投影）
    r.ref = reinterpret_cast<ObjHeader*>(AllocConnectivityManager(state));
  } else if (name == "wifi") {
    // AOSP Context.WIFI_SERVICE = "wifi"
    r.ref = reinterpret_cast<ObjHeader*>(AllocWifiManager(state));
  } else if (name == "layout_inflater") {
    // AOSP ContextImpl 缓存 per-context LayoutInflater（VM 版 = lib VmLayoutInflater）
    r.ref = reinterpret_cast<ObjHeader*>(AllocPlatformLayoutInflater(state, self));
  } else if (name == "sensor") {
    // AOSP Context.SENSOR_SERVICE = "sensor"（宿主 SensorManager 桥接单例）
    r.ref = reinterpret_cast<ObjHeader*>(AllocSensorManager(state));
  } else if (name == "location") {
    // AOSP Context.LOCATION_SERVICE = "location"（lib LocationManager 单例；
    // VM 无定位后端：provider 查询恒空，注册/更新为 no-op）
    r.ref = reinterpret_cast<ObjHeader*>(AllocLocationManager(state));
  } else if (name == "notification") {
    // AOSP Context.NOTIFICATION_SERVICE = "notification"（宿主通知桥单例）
    r.ref = reinterpret_cast<ObjHeader*>(AllocNotificationManager(state));
  } else if (name == "shortcut") {
    // AOSP Context.SHORTCUT_SERVICE = "shortcut"（guest ShortcutManager：
    // 记录应用动态快捷方式，供宿主桌面长按菜单展示）
    r.ref = reinterpret_cast<ObjHeader*>(AllocShortcutManager(state, self));
  } else if (name == "appops") {
    bool app_ops_ok = true;
    VObject* manager =
        NewLibObject(state, "Landroid/app/AppOpsManager;", {}, nullptr, 0,
                     &app_ops_ok);
    if (manager == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(manager);
  } else if (name == "account") {
    bool account_ok = true;
    VObject* manager =
        NewLibObject(state, "Landroid/accounts/AccountManager;", {}, nullptr, 0,
                     &account_ok);
    if (manager == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(manager);
  } else if (name == "usagestats") {
    bool usage_ok = true;
    VObject* manager =
        NewLibObject(state, "Landroid/app/usage/UsageStatsManager;", {},
                     nullptr, 0, &usage_ok);
    if (manager == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(manager);
  } else if (name == "bluetooth") {
    // AOSP Context.BLUETOOTH_SERVICE = "bluetooth"（lib BluetoothManager；
    // 适配器身份/状态由宿主 bluetooth.* 快照投影）
    bool bt_ok = true;
    VObject* bt = NewLibObject(state, "Landroid/bluetooth/BluetoothManager;", {}, nullptr, 0,
                               &bt_ok);
    if (bt == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(bt);
  } else if (name == "uimode") {
    // AOSP Context.UI_MODE_SERVICE = "uimode"（lib UiModeManager；宿主
    // uimode.* 快照投影）
    bool um_ok = true;
    VObject* um = NewLibObject(state, "Landroid/app/UiModeManager;", {}, nullptr, 0, &um_ok);
    if (um == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(um);
  } else if (name == "display") {
    // AOSP Context.DISPLAY_SERVICE = "display"
    r.ref = reinterpret_cast<ObjHeader*>(AllocDisplayManager(state));
  } else if (name == "vibrator") {
    // AOSP Context.VIBRATOR_SERVICE = "vibrator"
    r.ref = reinterpret_cast<ObjHeader*>(AllocVibrator(state));
  } else if (name == "window") {
    // AOSP Context.WINDOW_SERVICE = "window"：lib WindowManagerImpl（恒非空
    // Display 度量面）。缺此返回 null → 悬浮广告等视图构造 getDefaultDisplay NPE，
    // 进而 ZHFloatAdFloatView 构造失败、BaseTabChildFragment.mRecyclerView 为空。
    bool wm_ok = true;
    VObject* wm = NewLibObject(state, "Landroid/view/WindowManagerImpl;", {}, nullptr, 0,
                               &wm_ok);
    if (wm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(wm);
  } else if (name == "accessibility") {
    // AOSP Context.ACCESSIBILITY_SERVICE = "accessibility"：lib AccessibilityManager
    // 单例（状态恒关闭）。缺此返回 null → ViewCompat/AccessibilityDelegate 调用点
    // NPE（ViewPager2 构造链实证）。
    bool am_ok = true;
    VObject* am = NewLibObject(state, "Landroid/view/accessibility/AccessibilityManager;", {},
                               nullptr, 0, &am_ok);
    if (am == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(am);
  } else if (name == "input_method") {
    if (state.guest.services.input_method_manager == nullptr) {
      bool imm_ok = true;
      state.guest.services.input_method_manager =
          NewLibObject(state, "Landroid/view/inputmethod/InputMethodManager;", {},
                       nullptr, 0, &imm_ok);
      if (state.guest.services.input_method_manager == nullptr) state.ClearException();
    }
    r.ref = reinterpret_cast<ObjHeader*>(state.guest.services.input_method_manager);
  } else if (name == "jobscheduler") {
    // AOSP Context.JOB_SCHEDULER_SERVICE = "jobscheduler"（lib JobScheduler；
    // VM 无作业调度服务：调度调用本地 no-op，但不返回 null——AOSP 恒非空，
    // 实测调用方直接 cancel() 会 NPE）
    bool js_ok = true;
    VObject* js = NewLibObject(state, "Landroid/app/job/JobScheduler;", {}, nullptr, 0, &js_ok);
    if (js == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(js);
  } else if (name == "user") {
    // AOSP Context.USER_SERVICE = "user"：lib UserManager（单用户、已解锁投影）。
    // 缺此返回 null → UserManagerCompat/FirebaseApp.initializeApp NPE。
    bool um_ok = true;
    VObject* um = NewLibObject(state, "Landroid/os/UserManager;", {}, nullptr, 0, &um_ok);
    if (um == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(um);
  } else if (name == "clipboard") {
    // AOSP Context.CLIPBOARD_SERVICE = "clipboard"：lib ClipboardManager（空剪贴板）。
    bool cb_ok = true;
    VObject* cb = NewLibObject(state, "Landroid/content/ClipboardManager;", {}, nullptr, 0,
                               &cb_ok);
    if (cb == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(cb);
  } else if (name == "autofill") {
    // AOSP Context.AUTOFILL_SERVICE = "autofill"：lib AutofillManager（无系统
    // 自动填充服务：isEnabled=false，回调/通知 no-op；Compose 以 null 判定服务缺失）。
    bool af_ok = true;
    VObject* af = NewLibObject(state, "Landroid/view/autofill/AutofillManager;", {}, nullptr, 0,
                               &af_ok);
    if (af == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(af);
  } else if (name == "locale") {
    // AOSP Context.LOCALE_SERVICE = "locale"（API 33+）：lib LocaleManager。
    bool lm_ok = true;
    VObject* lm = NewLibObject(state, "Landroid/app/LocaleManager;", {}, nullptr, 0, &lm_ok);
    if (lm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(lm);
  } else if (name == "power") {
    // AOSP Context.POWER_SERVICE = "power"：lib PowerManager（交互态/亮屏投影；
    // RN 原生模块构造时按非空 PowerManager 解包，缺此 NPE 导致 createReactContext 中断）。
    bool pm_ok = true;
    VObject* pm = NewLibObject(state, "Landroid/os/PowerManager;", {}, nullptr, 0, &pm_ok);
    if (pm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(pm);
  } else if (name == "alarm") {
    // AOSP Context.ALARM_SERVICE = "alarm"：lib AlarmManager（本地调度 no-op）。
    bool al_ok = true;
    VObject* al = NewLibObject(state, "Landroid/app/AlarmManager;", {}, nullptr, 0, &al_ok);
    if (al == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(al);
  } else if (name == "keyguard") {
    // AOSP Context.KEYGUARD_SERVICE = "keyguard"：lib KeyguardManager（无锁屏投影）。
    bool kg_ok = true;
    VObject* kg = NewLibObject(state, "Landroid/app/KeyguardManager;", {}, nullptr, 0, &kg_ok);
    if (kg == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(kg);
  } else if (name == "camera") {
    // AOSP Context.CAMERA_SERVICE = "camera"：lib CameraManager（无摄像头设备）。
    bool cm_ok = true;
    VObject* cm = NewLibObject(state, "Landroid/hardware/camera2/CameraManager;", {},
                               nullptr, 0, &cm_ok);
    if (cm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(cm);
  } else if (name == "batterymanager") {
    // AOSP Context.BATTERY_SERVICE = "batterymanager"：lib BatteryManager（电量
    // 属性由框架默认值投影；缺此返回 null → 性能采样调用 getIntProperty NPE）。
    bool bm_ok = true;
    VObject* bm = NewLibObject(state, "Landroid/os/BatteryManager;", {}, nullptr, 0,
                               &bm_ok);
    if (bm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(bm);
  } else if (name == "device_policy") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/app/admin/DevicePolicyManager;", {}, nullptr, 0, ok));
  } else if (name == "statusbar") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/app/StatusBarManager;", {}, nullptr, 0, ok));
  } else if (name == "content_capture") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/view/contentcapture/ContentCaptureManager;", {},
                     nullptr, 0, ok));
  } else if (name == "crossprofileapps") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/content/pm/CrossProfileApps;", {}, nullptr, 0, ok));
  } else if (name == "game") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/app/GameManager;", {}, nullptr, 0, ok));
  } else if (name == "companiondevice") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/companion/CompanionDeviceManager;", {}, nullptr, 0, ok));
  }
  if (r.ref == nullptr) state.ClearException();
  return r;
}

// Context.getSystemService(Class)：泛型擦除签名 (Ljava/lang/Class;)Ljava/lang/Object;。
// Class 镜像对象即 VClass*（VM 类元数据同形）。
Value CtxGetSystemServiceClass(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) return r;
  VClass* klass = reinterpret_cast<VClass*>(args[0].ref);
  if (klass->descriptor == "Landroid/view/WindowManager;" ||
      klass->descriptor == "Landroid/view/WindowManagerImpl;") {
    bool wm_ok = true;
    VObject* wm = NewLibObject(state, "Landroid/view/WindowManagerImpl;", {}, nullptr, 0,
                               &wm_ok);
    if (wm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(wm);
  } else if (klass->descriptor == "Landroid/media/AudioManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocAudioManager(state));
  } else if (klass->descriptor == "Landroid/hardware/display/DisplayManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocDisplayManager(state));
  } else if (klass->descriptor == "Landroid/os/Vibrator;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocVibrator(state));
  } else if (klass->descriptor == "Landroid/telephony/TelephonyManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocTelephonyManager(state));
  } else if (klass->descriptor == "Landroid/app/ActivityManager;") {
    bool am_ok = true;
    VObject* am = NewLibObject(state, "Landroid/app/ActivityManager;", {}, nullptr, 0,
                               &am_ok);
    if (am == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(am);
  } else if (klass->descriptor == "Landroid/net/ConnectivityManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocConnectivityManager(state));
  } else if (klass->descriptor == "Landroid/net/wifi/WifiManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocWifiManager(state));
  } else if (klass->descriptor == "Landroid/view/LayoutInflater;" ||
             klass->descriptor == "Landroid/view/VmLayoutInflater;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocPlatformLayoutInflater(state, self));
  } else if (klass->descriptor == "Landroid/hardware/SensorManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocSensorManager(state));
  } else if (klass->descriptor == "Landroid/location/LocationManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocLocationManager(state));
  } else if (klass->descriptor == "Landroid/app/NotificationManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocNotificationManager(state));
  } else if (klass->descriptor == "Landroid/content/pm/ShortcutManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(AllocShortcutManager(state, self));
  } else if (klass->descriptor == "Landroid/content/ClipboardManager;") {
    bool cb_ok = true;
    VObject* cb = NewLibObject(state, "Landroid/content/ClipboardManager;", {}, nullptr, 0,
                               &cb_ok);
    if (cb == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(cb);
  } else if (klass->descriptor == "Landroid/view/autofill/AutofillManager;") {
    bool af_ok = true;
    VObject* af = NewLibObject(state, "Landroid/view/autofill/AutofillManager;", {}, nullptr, 0,
                               &af_ok);
    if (af == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(af);
  } else if (klass->descriptor == "Landroid/app/AppOpsManager;") {
    bool app_ops_ok = true;
    VObject* manager =
        NewLibObject(state, "Landroid/app/AppOpsManager;", {}, nullptr, 0,
                     &app_ops_ok);
    if (manager == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(manager);
  } else if (klass->descriptor == "Landroid/accounts/AccountManager;") {
    bool account_ok = true;
    VObject* manager =
        NewLibObject(state, "Landroid/accounts/AccountManager;", {}, nullptr, 0,
                     &account_ok);
    if (manager == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(manager);
  } else if (klass->descriptor == "Landroid/app/usage/UsageStatsManager;") {
    bool usage_ok = true;
    VObject* manager =
        NewLibObject(state, "Landroid/app/usage/UsageStatsManager;", {},
                     nullptr, 0, &usage_ok);
    if (manager == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(manager);
  } else if (klass->descriptor == "Landroid/bluetooth/BluetoothManager;") {
    bool bt_ok = true;
    VObject* bt = NewLibObject(state, "Landroid/bluetooth/BluetoothManager;", {}, nullptr, 0,
                               &bt_ok);
    if (bt == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(bt);
  } else if (klass->descriptor == "Landroid/app/UiModeManager;") {
    bool um_ok = true;
    VObject* um = NewLibObject(state, "Landroid/app/UiModeManager;", {}, nullptr, 0, &um_ok);
    if (um == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(um);
  } else if (klass->descriptor == "Landroid/app/job/JobScheduler;") {
    bool js_ok = true;
    VObject* js = NewLibObject(state, "Landroid/app/job/JobScheduler;", {}, nullptr, 0, &js_ok);
    if (js == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(js);
  } else if (klass->descriptor == "Landroid/view/accessibility/AccessibilityManager;") {
    bool am_ok = true;
    VObject* am = NewLibObject(state, "Landroid/view/accessibility/AccessibilityManager;", {},
                               nullptr, 0, &am_ok);
    if (am == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(am);
  } else if (klass->descriptor == "Landroid/view/inputmethod/InputMethodManager;") {
    if (state.guest.services.input_method_manager == nullptr) {
      bool imm_ok = true;
      state.guest.services.input_method_manager =
          NewLibObject(state, "Landroid/view/inputmethod/InputMethodManager;", {},
                       nullptr, 0, &imm_ok);
      if (state.guest.services.input_method_manager == nullptr) state.ClearException();
    }
    r.ref = reinterpret_cast<ObjHeader*>(state.guest.services.input_method_manager);
  } else if (klass->descriptor == "Landroid/os/UserManager;") {
    bool um_ok = true;
    VObject* um = NewLibObject(state, "Landroid/os/UserManager;", {}, nullptr, 0, &um_ok);
    if (um == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(um);
  } else if (klass->descriptor == "Landroid/app/LocaleManager;") {
    bool lm_ok = true;
    VObject* lm = NewLibObject(state, "Landroid/app/LocaleManager;", {}, nullptr, 0, &lm_ok);
    if (lm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(lm);
  } else if (klass->descriptor == "Landroid/os/PowerManager;") {
    bool pm_ok = true;
    VObject* pm = NewLibObject(state, "Landroid/os/PowerManager;", {}, nullptr, 0, &pm_ok);
    if (pm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(pm);
  } else if (klass->descriptor == "Landroid/app/AlarmManager;") {
    bool al_ok = true;
    VObject* al = NewLibObject(state, "Landroid/app/AlarmManager;", {}, nullptr, 0, &al_ok);
    if (al == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(al);
  } else if (klass->descriptor == "Landroid/app/KeyguardManager;") {
    bool kg_ok = true;
    VObject* kg = NewLibObject(state, "Landroid/app/KeyguardManager;", {}, nullptr, 0, &kg_ok);
    if (kg == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(kg);
  } else if (klass->descriptor == "Landroid/hardware/camera2/CameraManager;") {
    bool cm_ok = true;
    VObject* cm = NewLibObject(state, "Landroid/hardware/camera2/CameraManager;", {},
                               nullptr, 0, &cm_ok);
    if (cm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(cm);
  } else if (klass->descriptor == "Landroid/os/BatteryManager;") {
    bool bm_ok = true;
    VObject* bm = NewLibObject(state, "Landroid/os/BatteryManager;", {}, nullptr, 0,
                               &bm_ok);
    if (bm == nullptr) state.ClearException();
    r.ref = reinterpret_cast<ObjHeader*>(bm);
  } else if (klass->descriptor == "Landroid/app/admin/DevicePolicyManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/app/admin/DevicePolicyManager;", {}, nullptr, 0, ok));
  } else if (klass->descriptor == "Landroid/app/StatusBarManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/app/StatusBarManager;", {}, nullptr, 0, ok));
  } else if (klass->descriptor == "Landroid/view/contentcapture/ContentCaptureManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/view/contentcapture/ContentCaptureManager;", {},
                     nullptr, 0, ok));
  } else if (klass->descriptor == "Landroid/content/pm/CrossProfileApps;") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/content/pm/CrossProfileApps;", {}, nullptr, 0, ok));
  } else if (klass->descriptor == "Landroid/app/GameManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/app/GameManager;", {}, nullptr, 0, ok));
  } else if (klass->descriptor == "Landroid/companion/CompanionDeviceManager;") {
    r.ref = reinterpret_cast<ObjHeader*>(
        NewLibObject(state, "Landroid/companion/CompanionDeviceManager;", {}, nullptr, 0, ok));
  }
  if (r.ref == nullptr) state.ClearException();
  return r;
}

Value CtxGetDisplay(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  Value cargs[2] = {};
  cargs[0].i = 1080;
  cargs[1].i = 1920;
  VObject* display =
      NewLibObject(state, "Landroid/view/Display;", {"I", "I"}, cargs, 2, ok);
  if (display == nullptr) {
    state.ClearException();
    *ok = true;
    return r;
  }
  r.ref = reinterpret_cast<ObjHeader*>(display);
  return r;
}

// AudioManager.getDevices(int)：空设备表（无音频设备桥）
Value AudioManagerGetDevices(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VClass* cls = state.linker->FindClass("Landroid/media/AudioDeviceInfo;");
  if (cls == nullptr) return r;
  VClass* arr_cls = state.linker->FindArrayClass(cls);
  if (arr_cls == nullptr) return r;
  r.ref = state.linker->AllocArray(arr_cls, 0);
  return r;
}

// AudioDeviceInfo.getType()：无设备实例时不可达；骨架返回 0（AOSP TYPE_UNKNOWN）
Value AudioDeviceGetType(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 0;
  return r;
}

// ---- MediaPlayer 骨架（宿主桥接前的可执行形状；不产声）----
Value MediaPlayerInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}
Value MediaPlayerNoOp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}
Value MediaPlayerSetPreferredDevice(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 1;  // true：设备优先路由请求接受（AOSP setPreferredDevice 返回请求受理）
  return r;
}
Value MediaPlayerGetDuration(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 1000;  // 时长探针面（宿主桥接后由真实数据源填值）
  return r;
}
Value MediaPlayerIsPlaying(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 0;
  return r;
}

// ---- VideoView 播放状态面（宿主桥接出画：字段 -> bridge props）----

Value VideoViewSetVideoPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mVideoPath");
    if (f != nullptr) SetRefField(self, f->offset, args[0].ref);
  }
  return Value{};
}

Value VideoViewSeekTo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mVideoSeek");
    if (f != nullptr) SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value VideoViewStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  if (VField* f = FindInstanceField(self->klass, "mVideoPlaying")) SetIField(self, f->offset, 1);
  return Value{};
}

Value VideoViewStop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  if (VField* f = FindInstanceField(self->klass, "mVideoPlaying")) SetIField(self, f->offset, 0);
  return Value{};
}

Value VideoViewIsPlaying(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mVideoPlaying");
  if (f != nullptr) r.i = GetIField(self, f->offset) != 0 ? 1 : 0;
  return r;
}

}  // namespace nestvm::runtime
