// Guest Java VmViewHost / VmHostView binding and VM-side dispatch.

#include "core/builtins.h"

#include <cstring>
#include <string>
#include <vector>

#include "core/framework_api/view.h"
#include "core/framework_builtins.h"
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

VmHostViewOps g_vm_host_view_ops;

Value HostOpsUnavailable(VMState& state, VObject*, const Value*, size_t, bool* ok) {
  state.ThrowNew("Ljava/lang/IllegalStateException;",
                 "VmHostView host bridge is not installed");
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

void SetVmHostViewOps(const VmHostViewOps& ops) {
  g_vm_host_view_ops = ops;
}

void BindVmHostViewMethods(VClass* klass) {
  if (klass == nullptr) return;
  struct Binding {
    const char* name;
    std::vector<std::string> params;
    const char* ret;
    IntrinsicFn* slot;
  };
  const Binding bindings[] = {
      {"bind", {"Landroid/view/View;"}, "V", &g_vm_host_view_ops.bind},
      {"setText",
       {"Landroid/view/View;", "Ljava/lang/CharSequence;"},
       "V", &g_vm_host_view_ops.set_text},
      {"getText", {"Landroid/view/View;"}, "Ljava/lang/CharSequence;",
       &g_vm_host_view_ops.get_text},
      {"release", {"Landroid/view/View;"}, "V", &g_vm_host_view_ops.release},
  };
  auto bind = [&](VMethod& method) {
    if (!method.IsStatic() || (method.access_flags & 0x100u) == 0) return;
    for (const Binding& binding : bindings) {
      if (method.name != binding.name || method.param_types != binding.params ||
          method.return_type != binding.ret) {
        continue;
      }
      method.native_fn = ToIntrinsicSlot(
          *binding.slot != nullptr ? *binding.slot : HostOpsUnavailable);
      return;
    }
  };
  for (VMethod& method : klass->direct_methods) bind(method);
  for (VMethod& method : klass->virtual_methods) bind(method);
}

}  // namespace dexvm::runtime
