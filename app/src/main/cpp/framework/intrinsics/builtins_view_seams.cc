// Guest Java VmContext / VmHostView binding and VM-side dispatch.
// （原 builtins_vm_view_host.cc：VmViewHost 类与绑定入口已下线，本文件现只承载
//   VmContext 与 VmHostView 两条 seam。）

#include "core/builtins.h"
#include "apk_resources/session.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include "framework/intrinsics/framework_api/app.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_api/resources.h"
#include "framework/intrinsics/framework_api/view.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_dialog.h"
#include "framework/input/ui_bridge_input.h"
#include "framework/view_snapshot.h"
#include "hostbridge/display_metrics.h"
#include "core/host_view_seams.h"
#include "hostbridge/host_values.h"

namespace nestvm::runtime {
namespace {

VObject* ViewArg(const char* method, const Value* args, size_t n, bool* ok) {
  if (args == nullptr || n == 0 || args[0].ref == nullptr) {
    *ok = false;
    return nullptr;
  }
  return reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
}

Value VmContextDispatch(VMState& state, VMethod* method, VObject*,
                            const Value* args, size_t n, bool* ok) {
  *ok = true;
  const std::string& name = method->name;
  if (name == "hostSnapshotString" || name == "hostSnapshotInt") {
    std::string raw;
    bool found = false;
    if (n >= 1 && args[0].ref != nullptr) {
      std::string key = reinterpret_cast<VString*>(const_cast<ObjHeader*>(args[0].ref))->ToModifiedUtf8();
      found = nestvm::hostbridge::GetHostValue(key, &raw);
    }
    if (name == "hostSnapshotInt") {
      Value value{};
      if (found && !raw.empty()) {
        value.i = static_cast<int32_t>(std::strtol(raw.c_str(), nullptr, 10));
      } else {
        value.i = n >= 2 ? args[1].i : 0;
      }
      return value;
    }
    if (!found) return Value{};
    std::u16string wide(raw.begin(), raw.end());
    Value value{};
    value.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(wide));
    return value;
  }
  if (name == "hostTelephonyString" || name == "hostTelephonyInt") {
    std::string raw;
    bool found = false;
    if (n >= 1 && args[0].ref != nullptr) {
      std::string key = reinterpret_cast<VString*>(const_cast<ObjHeader*>(args[0].ref))->ToModifiedUtf8();
      found = nestvm::hostbridge::GetHostValue("telephony." + key, &raw);
    }
    if (name == "hostTelephonyInt") {
      Value value{};
      if (found && !raw.empty()) {
        value.i = static_cast<int32_t>(std::strtol(raw.c_str(), nullptr, 10));
      } else {
        value.i = n >= 2 ? args[1].i : 0;
      }
      return value;
    }
    if (!found) return Value{};
    std::u16string wide(raw.begin(), raw.end());
    Value value{};
    value.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(wide));
    return value;
  }
  if (name == "density") {
    Value value{};
    value.f = GuestDensity();
    return value;
  }
  if (name == "scaledDensity") {
    Value value{};
    value.f = GuestScaledDensity();
    return value;
  }
  if (name == "densityDpi") {
    Value value{};
    value.i = GuestDensityDpi();
    return value;
  }
  if (name == "xdpi") {
    Value value{};
    value.f = GuestXdpi();
    return value;
  }
  if (name == "ydpi") {
    Value value{};
    value.f = GuestYdpi();
    return value;
  }
  // 画布尺寸同属 Context 度量面（内容根逻辑窗口；AOSP 就是
  // DisplayMetrics.widthPixels/heightPixels 的来源）。
  if (name == "widthPixels") {
    Value value{};
    value.i = GuestWindowWidth();
    return value;
  }
  if (name == "heightPixels") {
    Value value{};
    value.i = GuestWindowHeight();
    return value;
  }
  // 宿主 Configuration 公开字段面（screenLayout/uiMode/touchscreen/...）：
  // 宿主系统算好的值经 HostServiceSnapshot 下发，guest 与直装同口径。
  if (name == "hostScreenLayout" || name == "hostUiMode" ||
      name == "hostTouchscreen" || name == "hostKeyboard" ||
      name == "hostKeyboardHidden" || name == "hostNavigation" ||
      name == "hostNavigationHidden") {
    const char* key = "config.screenLayout";
    if (name == "hostUiMode") key = "config.uiMode";
    else if (name == "hostTouchscreen") key = "config.touchscreen";
    else if (name == "hostKeyboard") key = "config.keyboard";
    else if (name == "hostKeyboardHidden") key = "config.keyboardHidden";
    else if (name == "hostNavigation") key = "config.navigation";
    else if (name == "hostNavigationHidden") key = "config.navigationHidden";
    Value value{};
    value.i = HostMetricInt(key, 0);
    return value;
  }
  if (name == "localeLanguage" || name == "localeCountry" ||
      name == "localeScript") {
    std::string raw;
    const char* key = name == "localeLanguage"
                          ? "locale.language"
                          : (name == "localeCountry" ? "locale.country"
                                                     : "locale.script");
    nestvm::hostbridge::GetHostValue(key, &raw);
    if (raw.empty()) return Value{};
    std::u16string wide(raw.begin(), raw.end());
    Value value{};
    value.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(wide));
    return value;
  }
  if (name == "setAppLocale") {
    // guest Locale.setDefault(locale)：记住应用自选 locale（资源解析时若某
    // Resources 配置仍是设备 locale 而非应用 locale，则用它参与 config 匹配）。
    auto read_arg = [&](size_t i) -> std::string {
      if (args == nullptr || i >= n || args[i].ref == nullptr) return "";
      return reinterpret_cast<VString*>(const_cast<ObjHeader*>(args[i].ref))
          ->ToModifiedUtf8();
    };
    nestvm::apk::SetPreferredResLocale(read_arg(0), read_arg(1), read_arg(2));
    return Value{};
  }
  if (name == "timeZoneOffset") {
    int64_t millis = (n >= 1) ? args[0].l : 0;
    time_t secs = static_cast<time_t>(millis / 1000);
    struct tm tmv {};
    int32_t offset_ms = 0;
    if (localtime_r(&secs, &tmv) != nullptr) {
#if defined(__ANDROID__) || defined(__linux__) || defined(__APPLE__)
      offset_ms = static_cast<int32_t>(tmv.tm_gmtoff * 1000);
#endif
    }
    Value value{};
    value.i = offset_ms;
    return value;
  }
  if (name == "getSystemProperty") {
    auto read_arg = [&](size_t i) -> std::string {
      if (args == nullptr || i >= n || args[i].ref == nullptr) return "";
      return reinterpret_cast<VString*>(const_cast<ObjHeader*>(args[i].ref))
          ->ToModifiedUtf8();
    };
    const std::string key = read_arg(0);
    const std::string fallback = read_arg(1);
    std::string value = fallback;
#if defined(__ANDROID__)
    char buffer[PROP_VALUE_MAX] = {};
    if (!key.empty() && __system_property_get(key.c_str(), buffer) > 0) {
      value = buffer;
    }
#endif
    std::u16string wide(value.begin(), value.end());
    Value result{};
    result.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(wide));
    return result;
  }
  if (name == "networkSsid" || name == "networkBssid" ||
      name == "networkMacAddress") {
    const char* key = name == "networkSsid"
                          ? "network.ssid"
                          : (name == "networkBssid" ? "network.bssid" : "network.mac");
    std::string raw;
    nestvm::hostbridge::GetHostValue(key, &raw);
    if (raw.empty()) {
      if (name == "networkSsid") {
        raw = "NestVmWifi";
      } else {
        raw = "02:00:00:00:00:00";
      }
    }
    if (name == "networkSsid" &&
        (raw.size() < 2 || raw.front() != '"' || raw.back() != '"')) {
      raw = "\"" + raw + "\"";
    }
    std::u16string wide(raw.begin(), raw.end());
    Value value{};
    value.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(wide));
    return value;
  }
  if (name == "locationEnabled" || name == "locationHasFix") {
    std::string raw;
    nestvm::hostbridge::GetHostValue(
        name == "locationEnabled" ? "location.enabled" : "location.has", &raw);
    Value value{};
    value.i = (!raw.empty() && raw[0] != '0') ? 1 : 0;
#if defined(__ANDROID__)
    // 临时诊断：确认 guest 侧定位查询真的到达宿主快照（限流 40 条）。
    if (name == "locationHasFix") {
      static std::atomic<int> loc_diag_budget{40};
      if (loc_diag_budget.fetch_sub(1, std::memory_order_relaxed) > 0) {
        std::string en, has, lat, lon, acc, tm;
        nestvm::hostbridge::GetHostValue("location.enabled", &en);
        nestvm::hostbridge::GetHostValue("location.has", &has);
        nestvm::hostbridge::GetHostValue("location.latitude", &lat);
        nestvm::hostbridge::GetHostValue("location.longitude", &lon);
        nestvm::hostbridge::GetHostValue("location.accuracy", &acc);
        nestvm::hostbridge::GetHostValue("location.time", &tm);
        __android_log_print(ANDROID_LOG_INFO, "NestVmLoc",
                            "has=%s enabled=%s lat=%s lon=%s acc=%s time=%s",
                            has.c_str(), en.c_str(), lat.c_str(), lon.c_str(),
                            acc.c_str(), tm.c_str());
      }
    }
#endif
    return value;
  }
  if (name == "locationProvider") {
    std::string raw;
    nestvm::hostbridge::GetHostValue("location.provider", &raw);
    if (raw.empty()) raw = "gps";
    std::u16string wide(raw.begin(), raw.end());
    Value value{};
    value.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(wide));
    return value;
  }
  if (name == "locationLatitude" || name == "locationLongitude" ||
      name == "locationAltitude" || name == "locationAccuracy" ||
      name == "locationTime") {
    const char* key = "location.latitude";
    if (name == "locationLongitude") key = "location.longitude";
    else if (name == "locationAltitude") key = "location.altitude";
    else if (name == "locationAccuracy") key = "location.accuracy";
    else if (name == "locationTime") key = "location.time";
    std::string raw;
    nestvm::hostbridge::GetHostValue(key, &raw);
    Value value{};
    if (name == "locationTime") {
      long long parsed = raw.empty() ? 0 : std::strtoll(raw.c_str(), nullptr, 10);
      value.l = static_cast<int64_t>(parsed);
    } else {
      double fallback = name == "locationAccuracy" ? 10.0 : 0.0;
      double parsed = raw.empty() ? fallback : std::strtod(raw.c_str(), nullptr);
      if (name == "locationAccuracy") value.f = static_cast<float>(parsed);
      else value.d = parsed;
    }
    return value;
  }
  // ②b 窗口 / 遍历能力（自 View.java 迁入）：首参是 View。
  if (!method->param_types.empty() &&
      method->param_types[0] == "Landroid/view/View;") {
    VObject* target_view =
        (n >= 1 && args[0].ref != nullptr)
            ? reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref))
            : nullptr;
    if (target_view == nullptr) {
      state.ThrowNew("Ljava/lang/NullPointerException;",
                     "VmContext." + name + " view == null");
      *ok = false;
      return Value{};
    }
    if (name == "requestLayout") {
      return ViewRequestLayout(state, target_view, args + 1, n - 1, ok);
    }
    if (name == "takeLayoutRequested") {
      Value r{};
      r.i = TakeGuestLayoutRequestedView(state, target_view) ? 1 : 0;
      return r;
    }
    if (name == "invalidate") {
      return ViewInvalidate(state, target_view, args + 1, n - 1, ok);
    }
    if (name == "invalidateViewProperty") {
      // AOSP View.invalidateViewProperty：纯位置/属性变化只重合成，不重录显示列表。
      RequestGuestDraw(state);
      return Value{};
    }
    if (name == "invalidateDisplayList") {
      // AOSP View.invalidateDisplayList：只把该 View 的显示列表（自绘命令流）标脏。
      std::lock_guard<std::mutex> lock(state.guest.render.draw_capture_mu);
      state.guest.render.draw_capture_dirty.insert(target_view);
      return Value{};
    }
    if (name == "measure") {
      if (n >= 3) SyncHostViewMeasure(target_view, args[1].i, args[2].i);
      return Value{};
    }
    if (name == "post") {
      Value call[2] = {args[1], args[2]};
      return ViewPost(state, target_view, call, 2, ok);
    }
    if (name == "removeCallbacks") {
      return ViewRemoveCallbacks(state, target_view, args + 1, n - 1, ok);
    }
    if (name == "requestFocus") {
      Value result{};
      result.i = RequestViewFocus(state, target_view) ? 1 : 0;
      return result;
    }
    if (name == "isFocused") {
      Value result{};
      result.i = IsViewFocused(state, target_view) ? 1 : 0;
      return result;
    }
    if (name == "hasWindowFocus") {
      return ViewHasWindowFocus(state, target_view, args + 1, n - 1, ok);
    }
    if (name == "requestApplyInsets") {
      return ViewRequestApplyInsets(state, target_view, args + 1, n - 1, ok);
    }
    if (name == "getRootWindowInsets") {
      return ViewGetRootWindowInsets(state, target_view, args + 1, n - 1, ok);
    }
  }
  if (name == "clearFocus") {
    ClearViewFocus(state);
    return Value{};
  }

  // ③a 嵌套类 static factory：Context$BindServiceFlags.of(long)（无 Context 首参）。
  if (name == "bindServiceFlagsOf") {
    VClass* flags_class =
        state.linker != nullptr
            ? state.linker->FindClass("Landroid/content/Context$BindServiceFlags;")
            : nullptr;
    if (flags_class != nullptr) {
      // 同一描述符可能同时存在 DEX 方法与 C++ 追加的合成方法：只认带
      // native_fn 的那一份，否则会命中无实现的 Java 版本。
      const std::vector<std::string> want = {"J"};
      VMethod* target = nullptr;
      for (VMethod& candidate : flags_class->direct_methods) {
        if (candidate.name == "of" && candidate.param_types == want &&
            candidate.NativeFn() != nullptr) {
          target = &candidate;
          break;
        }
      }
      if (target != nullptr) {
        return AsIntrinsic(target->NativeFn())(state, nullptr, args, n, ok);
      }
    }
    // 无 C++ 实现：按 api_stubs 语义返回 null。
    return Value{};
  }
  // ③ 逐方法桥接：转发到 Landroid/content/Context; 上同签名方法的 intrinsic。
  // 首个参数是 Context 实例，其余参数原样转给目标方法；目标未绑定即显式失败。
  const bool direct_vm_context =
      name == "resolveString" || name == "resolveDimension" ||
      name == "themeColorAttribute" || name == "themeBoolAttribute" ||
      name == "themeStyleBoolAttribute" ||
      name == "themeStyleColorAttribute" ||
      name == "themeStyleResourceAttribute" || name == "openXml" ||
      name == "drawablePadding";
  if (!method->param_types.empty() && !direct_vm_context) {
    VObject* bridge_context =
        (n >= 1 && args[0].ref != nullptr)
            ? reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref))
            : nullptr;
    VClass* ctx_class =
        state.linker != nullptr
            ? state.linker->FindClass("Landroid/content/Context;")
            : nullptr;
    if (ctx_class != nullptr) {
      // 同 ③a：按名 + 参数扫描，优先取带 native_fn 的合成方法；DEX 侧只有
      // Java 实现时跳过，避免误判成“已实现但无绑定”。
      const std::vector<std::string> want(method->param_types.begin() + 1,
                                          method->param_types.end());
      VMethod* target = nullptr;
      for (VMethod& candidate : ctx_class->direct_methods) {
        if (candidate.name == method->name && candidate.param_types == want &&
            candidate.NativeFn() != nullptr) {
          target = &candidate;
          break;
        }
      }
      if (target != nullptr) {        return AsIntrinsic(target->NativeFn())(state, bridge_context, args + 1,
                                              n > 0 ? n - 1 : 0, ok);
      }
    }
    // 目标无 C++ 实现：沿用 api_stubs 的 no-op 语义（零值/null），不伪造副作用。
    return Value{};
  }
  VObject* context =
      (n >= 1 && args[0].ref != nullptr)
          ? reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref))
          : nullptr;
  if (context == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;",
                   "VmContext." + name + " context == null");
    *ok = false;
    return Value{};
  }
  if (name == "resolveString" || name == "resolveDimension" ||
      name == "themeColorAttribute") {
    if (n < 2) {
      state.ThrowNew("Ljava/lang/IllegalArgumentException;",
                     "VmContext." + name + " requires a resource id");
      *ok = false;
      return Value{};
    }
  }
  if (name == "resolveString") {
    std::string text;
    if (!ResolveGuestStringResource(state, context, args[1].i, &text)) {
      return Value{};
    }
    Value value{};
    value.ref = state.linker->AllocString(
        std::u16string(text.begin(), text.end()));
    *ok = value.ref != nullptr;
    return value;
  }
  if (name == "drawablePadding") {
    int32_t padding[4] = {0, 0, 0, 0};
    if (n < 2 || !ResolveGuestDrawablePadding(state, context, args[1].i, padding)) {
      return Value{};
    }
    VClass* int_arr = state.linker->FindClass("[I");
    if (int_arr == nullptr) return Value{};
    VArray* arr = state.linker->AllocArray(int_arr, 4);
    if (arr == nullptr) return Value{};
    for (int i = 0; i < 4; i++) arr->store_raw(i, padding[i]);
    Value value{};
    value.ref = arr;
    return value;
  }
  if (name == "openXml") {
    if (n < 2 || args[0].ref == nullptr) {
      state.ThrowNew("Ljava/lang/NullPointerException;",
                     "VmContext.openXml resources == null");
      *ok = false;
      return Value{};
    }
    VObject* resources =
        reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
    return ResOpenXmlParser(state, resources, args + 1, 1, ok);
  }
  if (name == "resolveDimension") {
    float px = 0.0f;
    if (!ResolveGuestDimensionResource(state, context, args[1].i, &px)) {
      return Value{};
    }
    Value value{};
    value.f = px;
    return value;
  }
  if (name == "themeColorAttribute") {
    int32_t color = 0;
    if (!ResolveGuestThemeColorAttribute(
            state, context, static_cast<uint32_t>(args[1].i), &color)) {
      return Value{};
    }
    Value value{};
    value.i = color;
    return value;
  }
  if (name == "themeBoolAttribute") {
    bool result = false;
    bool fallback = n >= 3 ? args[2].i != 0 : false;
    if (n >= 2 &&
        ResolveGuestThemeBoolAttribute(
            state, context, static_cast<uint32_t>(args[1].i), &result)) {
      Value value{};
      value.i = result ? 1 : 0;
      return value;
    }
    Value value{};
    value.i = fallback ? 1 : 0;
    return value;
  }
  if (name == "themeStyleResourceAttribute") {
    int32_t res_id = 0;
    int32_t fallback = n >= 4 ? static_cast<int32_t>(args[3].i) : 0;
    if (n >= 4 &&
        ResolveGuestThemeStyleResourceAttribute(
            state, context, static_cast<uint32_t>(args[1].i),
            static_cast<uint32_t>(args[2].i), &res_id)) {
      Value value{};
      value.i = res_id;
      return value;
    }
    Value value{};
    value.i = fallback;
    return value;
  }
  if (name == "themeStyleColorAttribute") {
    int32_t color = 0;
    int32_t fallback = n >= 5 ? static_cast<int32_t>(args[4].i) : 0;
    if (n >= 5 &&
        ResolveGuestThemeStyleColorAttribute(
            state, context, static_cast<uint32_t>(args[1].i),
            static_cast<uint32_t>(args[2].i), static_cast<uint32_t>(args[3].i), &color)) {
      Value value{};
      value.i = color;
      return value;
    }
    Value value{};
    value.i = fallback;
    return value;
  }
  if (name == "themeStyleBoolAttribute") {
    bool result = false;
    bool fallback = n >= 5 ? args[4].i != 0 : false;
    if (n >= 5 &&
        ResolveGuestThemeStyleBoolAttribute(
            state, context, static_cast<uint32_t>(args[1].i),
            static_cast<uint32_t>(args[2].i), static_cast<uint32_t>(args[3].i), &result)) {
      Value value{};
      value.i = result ? 1 : 0;
      return value;
    }
    Value value{};
    value.i = fallback ? 1 : 0;
    return value;
  }
  // AOSP Context.startActivity：Application/ContextImpl 等非 Activity Context
  // 同样经 AMS 拉起目标 Activity；VmContext seam 作为统一落点。
  if (name == "startActivity") {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_INFO, "NestVmCtxStart", "VmContext.startActivity n=%zu ctx=%p intent=%p",
                        n, n > 0 ? (void*)context : nullptr,
                        n > 1 ? (void*)args[1].ref : nullptr);
#endif
    if (n >= 2 && args[1].ref != nullptr) {
      Value call[1] = {args[1]};
      return ActStartActivityImpl(state, context, call, 1, ok);
    }
    return Value{};
  }
  if (name == "startActivities") {
    if (n >= 2 && args[1].ref != nullptr) {
      ObjHeader* arr_h = args[1].ref;
      VArray* arr = reinterpret_cast<VArray*>(arr_h);
      for (int32_t i = 0; i < arr->length; ++i) {
        Value elem{};
        ObjHeader* item = nullptr;
        std::memcpy(&item, arr->element(i), sizeof(item));
        elem.ref = item;
        if (elem.ref != nullptr) {
          Value call[1] = {elem};
          Value ret = ActStartActivityImpl(state, context, call, 1, ok);
          if (!*ok) return ret;
        }
      }
    }
    return Value{};
  }
  state.ThrowNew("Ljava/lang/UnsupportedOperationException;",
                 "VmContext method not implemented: " + name);
  *ok = false;
  return Value{};
}

}  // namespace

// VmHostView：lib View -> 宿主真 View（bind/setText/getText/release）。
// 句柄存在 state.guest.view.host_view_handles（guest View 实例 -> HostUiBridge 句柄），
// 由 ui_bridge_protocol 导出成节点的 kPropHostViewHandle。
Value VmHostViewDispatch(VMState& state, VMethod* method, VObject*,
                         const Value* args, size_t n, bool* ok) {
  *ok = true;
  const std::string& name = method->name;
  if (name == "isExternalSurfaceReady") {
    Value value{};
    if (args != nullptr && n >= 1 && args[0].ref != nullptr) {
      VObject* texture =
          reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
      const uint32_t id = nestvm::framework::GuestStableObjectId(state, texture);
      value.i = nestvm::bridge::FindExternalNativeWindow(id) != nullptr ? 1 : 0;
    }
    return value;
  }
  VObject* view = ViewArg(name.c_str(), args, n, ok);
  if (view == nullptr) {
    *ok = false;
    return Value{};
  }
  if (name == "bind") {
    if (state.guest.view.host_view_handles.find(view) !=
        state.guest.view.host_view_handles.end()) {
      return Value{};
    }
    const std::string& descriptor = view->klass->descriptor;
    if (descriptor.size() < 3 || descriptor.front() != 'L' ||
        descriptor.back() != ';') {
      return Value{};  // 数组/基元没有宿主控件形态
    }
    std::string class_name = descriptor.substr(1, descriptor.size() - 2);
    for (char& ch : class_name) {
      if (ch == '/') ch = '.';
    }
    int64_t handle = 0;
    std::string error;
    const bool created = HostBridgeCreateView(class_name, &handle, &error);
#if defined(__ANDROID__)
    static int s_bind_logs = 0;
    if (s_bind_logs < 24) {
      s_bind_logs++;
      __android_log_print(ANDROID_LOG_INFO, "NestVmHostView",
                          "bind %s created=%d handle=%lld error=%s",
                          class_name.c_str(), created ? 1 : 0,
                          static_cast<long long>(handle), error.c_str());
    }
#endif
    if (created && handle != 0) {
      state.guest.view.host_view_handles[view] = handle;
    }
    return Value{};
  }
  auto it = state.guest.view.host_view_handles.find(view);
  if (it == state.guest.view.host_view_handles.end()) return Value{};
  if (name == "setText") {
    std::string text;
    if (n >= 2 && args[1].ref != nullptr) {
      text = reinterpret_cast<VString*>(const_cast<ObjHeader*>(args[1].ref))
                 ->ToModifiedUtf8();
    }
    std::string error;
    HostBridgeSetText(it->second, text, &error);
    return Value{};
  }
  if (name == "getText") {
    std::string value;
    std::string error;
    if (!HostBridgeGetText(it->second, &value, &error)) return Value{};
    std::u16string wide(value.begin(), value.end());
    Value result{};
    result.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocString(wide));
    return result;
  }
  if (name == "release") {
    HostBridgeReleaseView(it->second);
    state.guest.view.host_view_handles.erase(it);
    return Value{};
  }
  *ok = false;
  return Value{};
}

void BindVmHostViewMethods(VClass* klass) {
  if (klass == nullptr) return;
  auto bind = [&](VMethod& method) {
    if (!method.IsStatic() || (method.access_flags & 0x100u) == 0) return;
    method.SetBridgeFn(reinterpret_cast<void*>(VmHostViewDispatch));
  };
  for (VMethod& method : klass->direct_methods) bind(method);
  for (VMethod& method : klass->virtual_methods) bind(method);
}

// BindVmViewHostMethods 已删除：UI 全量桥接后 lib 不再有 android/view/VmViewHost
// 类，也没有任何调用点，该类与其 JNI 注册项一并下线。


void BindVmContextMethods(VClass* klass) {
  if (klass == nullptr) return;
  auto bind = [&](VMethod& method) {
    if (!method.IsStatic() || (method.access_flags & 0x100u) == 0) return;
    method.SetBridgeFn(reinterpret_cast<void*>(VmContextDispatch));
  };
  for (VMethod& method : klass->direct_methods) bind(method);
  for (VMethod& method : klass->virtual_methods) bind(method);
}

}  // namespace nestvm::runtime
