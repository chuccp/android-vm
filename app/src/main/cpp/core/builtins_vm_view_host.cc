// Guest Java VmViewHost / VmView binding and VM-side dispatch.

#include "core/builtins.h"

#include <cstring>
#include <string>
#include <vector>

#include "core/framework_api/misc.h"
#include "core/framework_api/view.h"
#include "core/framework_builtins.h"
#include "core/guest_metrics.h"
#include "core/host_view_seams.h"

namespace dexvm::runtime {
namespace {

VObject* ViewArg(const char* method, const Value* args, size_t n, bool* ok) {
  if (args == nullptr || n == 0 || args[0].ref == nullptr) {
    *ok = false;
    return nullptr;
  }
  return reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
}

Value RequireViewAndCall(VMState& state, const Value* args, size_t n, bool* ok,
                         Value (*fn)(VMState&, VObject*, const Value*, size_t, bool*),
                         const char* method) {
  VObject* view = ViewArg(method, args, n, ok);
  if (view == nullptr || !*ok) return Value{};
  return fn(state, view, args + 1, n - 1, ok);
}

Value VmViewHostDispatch(VMState& state, VMethod* method, VObject*,
                         const Value* args, size_t n, bool* ok) {
  *ok = true;
  const std::string& name = method->name;

  if (name == "requestLayout") {
    return RequireViewAndCall(state, args, n, ok, ViewRequestLayout, "requestLayout");
  }
  if (name == "invalidate") {
    return RequireViewAndCall(state, args, n, ok, ViewInvalidate, "invalidate");
  }
  if (name == "measureHost") {
    VObject* view = ViewArg("measureHost", args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    if (n >= 3) SyncHostViewMeasure(view, args[1].i, args[2].i);
    return Value{};
  }
  if (name == "post") {
    VObject* view = ViewArg("post", args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value call[2] = {args[1], args[2]};
    return ViewPost(state, view, call, 2, ok);
  }
  if (name == "removeCallbacks") {
    return RequireViewAndCall(state, args, n, ok, ViewRemoveCallbacks, name.c_str());
  }
  if (name == "requestFocus") {
    VObject* view = ViewArg("requestFocus", args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.i = RequestViewFocus(state, view) ? 1 : 0;
    return result;
  }
  if (name == "clearFocus") {
    VObject* view = ViewArg("clearFocus", args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    if (IsViewFocused(state, view)) ClearViewFocus(state);
    return Value{};
  }
  if (name == "isFocused") {
    VObject* view = ViewArg("isFocused", args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.i = IsViewFocused(state, view) ? 1 : 0;
    return result;
  }
  if (name == "hasWindowFocus") {
    return RequireViewAndCall(state, args, n, ok, ViewHasWindowFocus, name.c_str());
  }
  if (name == "setEnabled") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) SetViewEnabled(state, view, args[1].i != 0);
    return Value{};
  }
  if (name == "setClickableListener") {
    return RequireViewAndCall(state, args, n, ok, ViewSetOnClickListener, name.c_str());
  }
  if (name == "setLongClickableListener") {
    return RequireViewAndCall(state, args, n, ok, ViewSetOnLongClickListener, name.c_str());
  }
  if (name == "performClick") {
    return RequireViewAndCall(state, args, n, ok, ViewPerformClick, name.c_str());
  }
  if (name == "performLongClick") {
    return RequireViewAndCall(state, args, n, ok, ViewPerformLongClick, name.c_str());
  }
  if (name == "setSelected") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) {
      Value value = args[1];
      ViewSetSelected(state, view, &value, 1, ok);
    }
    return Value{};
  }
  if (name == "isSelected") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.i = IsViewSelected(state, view) ? 1 : 0;
    return result;
  }
  if (name == "setActivated") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) {
      Value value = args[1];
      ViewSetActivated(state, view, &value, 1, ok);
    }
    return Value{};
  }
  if (name == "isActivated") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.i = IsViewActivated(state, view) ? 1 : 0;
    return result;
  }
  if (name == "setRotation") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) SetViewRotation(state, view, args[1].f);
    return Value{};
  }
  if (name == "getRotation") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.f = GetViewRotation(state, view);
    return result;
  }
  if (name == "setContentDescription") {
    return RequireViewAndCall(state, args, n, ok, ViewSetContentDescription, name.c_str());
  }
  if (name == "getContentDescription") {
    return RequireViewAndCall(state, args, n, ok, ViewGetContentDescription, name.c_str());
  }
  if (name == "setFitsSystemWindows") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) {
      SetViewFitsSystemWindows(state, view, args[1].i != 0);
    }
    return Value{};
  }
  if (name == "getFitsSystemWindows") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.i = GetViewFitsSystemWindows(state, view) ? 1 : 0;
    return result;
  }
  if (name == "setOnApplyWindowInsetsListener") {
    return RequireViewAndCall(state, args, n, ok, ViewSetOnApplyWindowInsetsListener,
                              name.c_str());
  }
  if (name == "requestApplyInsets") {
    return RequireViewAndCall(state, args, n, ok, ViewRequestApplyInsets, name.c_str());
  }
  if (name == "getRootWindowInsets") {
    return RequireViewAndCall(state, args, n, ok, ViewGetRootWindowInsets, name.c_str());
  }
  if (name == "setImportantForAccessibility") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) {
      SetViewImportantForAccessibility(state, view, args[1].i);
    }
    return Value{};
  }
  if (name == "getImportantForAccessibility") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.i = GetViewImportantForAccessibility(state, view);
    return result;
  }
  if (name == "setAccessibilityLiveRegion") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) {
      SetViewAccessibilityLiveRegion(state, view, args[1].i);
    }
    return Value{};
  }
  if (name == "getAccessibilityLiveRegion") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.i = GetViewAccessibilityLiveRegion(state, view);
    return result;
  }
  if (name == "setBackground") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) {
      SetViewBackgroundDrawable(state, view, args[1].ref);
    }
    return Value{};
  }
  if (name == "getBackground") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view == nullptr || !*ok) return Value{};
    Value result{};
    result.ref = GetViewBackgroundDrawable(state, view);
    return result;
  }
  if (name == "setBackgroundResource") {
    VObject* view = ViewArg(name.c_str(), args, n, ok);
    if (view != nullptr && n >= 2) {
      SetViewBackgroundResource(state, view, args[1].i);
    }
    return Value{};
  }
  if (name == "dispatchTouchEvent") {
    return RequireViewAndCall(state, args, n, ok, VmViewHostDispatchTouchEvent,
                              name.c_str());
  }
  if (name == "dispatchKeyEvent") {
    return RequireViewAndCall(state, args, n, ok, VmViewHostDispatchKeyEvent,
                              name.c_str());
  }
  if (name == "dispatchGenericMotionEvent") {
    return RequireViewAndCall(state, args, n, ok, VmViewHostDispatchGenericMotionEvent,
                              name.c_str());
  }
  if (name == "startAnimation") {
    return RequireViewAndCall(state, args, n, ok, ViewSetAnimation, name.c_str());
  }
  if (name == "getAnimation") {
    return RequireViewAndCall(state, args, n, ok, ViewGetAnimation, name.c_str());
  }
  if (name == "clearAnimation") {
    return RequireViewAndCall(state, args, n, ok, ViewClearAnimation, name.c_str());
  }

  state.ThrowNew("Ljava/lang/UnsupportedOperationException;",
                 "VmViewHost method not implemented: " + name);
  *ok = false;
  return Value{};
}


Value VmContextDispatch(VMState& state, VMethod* method, VObject*,
                            const Value* args, size_t n, bool* ok) {
  *ok = true;
  const std::string& name = method->name;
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
    if (name == "invalidate") {
      return ViewInvalidate(state, target_view, args + 1, n - 1, ok);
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
            candidate.native_fn != nullptr) {
          target = &candidate;
          break;
        }
      }
      if (target != nullptr) {
        return AsIntrinsic(target->native_fn)(state, nullptr, args, n, ok);
      }
    }
    // 无 C++ 实现：按 api_stubs 语义返回 null。
    return Value{};
  }
  // ③ 逐方法桥接：转发到 Landroid/content/Context; 上同签名方法的 intrinsic。
  // 首个参数是 Context 实例，其余参数原样转给目标方法；目标未绑定即显式失败。
  if (!method->param_types.empty()) {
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
            candidate.native_fn != nullptr) {
          target = &candidate;
          break;
        }
      }
      if (target != nullptr) {
        return AsIntrinsic(target->native_fn)(state, bridge_context, args + 1,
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
  state.ThrowNew("Ljava/lang/UnsupportedOperationException;",
                 "VmContext method not implemented: " + name);
  *ok = false;
  return Value{};
}

}  // namespace

void BindVmViewHostMethods(VClass* klass) {
  if (klass == nullptr) return;
  auto bind = [&](VMethod& method) {
    if (!method.IsStatic() || (method.access_flags & 0x100u) == 0) return;
    method.bridge_fn = reinterpret_cast<void*>(VmViewHostDispatch);
  };
  for (VMethod& method : klass->direct_methods) bind(method);
  for (VMethod& method : klass->virtual_methods) bind(method);
}


void BindVmContextMethods(VClass* klass) {
  if (klass == nullptr) return;
  auto bind = [&](VMethod& method) {
    if (!method.IsStatic() || (method.access_flags & 0x100u) == 0) return;
    method.bridge_fn = reinterpret_cast<void*>(VmContextDispatch);
  };
  for (VMethod& method : klass->direct_methods) bind(method);
  for (VMethod& method : klass->virtual_methods) bind(method);
}

}  // namespace dexvm::runtime
