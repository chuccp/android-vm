// framework_builtins_view.cc —— android.view 域内建类与事件派发注册
// （View 事件分发 + View/ViewGroup/布局参数等骨架；从 framework_builtins.cc 拆出）。

#include "framework/intrinsics/framework_builtins_shared.h"

namespace nestvm::runtime {

Value ViewDispatchTouchEvent(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  auto delegate = state.guest.input.touch_delegates.find(self);
  if (delegate != state.guest.input.touch_delegates.end() &&
      delegate->second != nullptr) {
    Value handled{};
    if (CallVirtual(state, reinterpret_cast<VObject*>(delegate->second), "onTouchEvent",
                    {"Landroid/view/MotionEvent;"}, "Z", args, 1, &handled) &&
        handled.i != 0) {
      return handled;
    }
    if (state.HasPendingException()) state.ClearException();
  }
  auto listener = state.guest.input.touch_listeners.find(self);
  if (listener != state.guest.input.touch_listeners.end() &&
      listener->second != nullptr) {
    Value listener_args[2] = {};
    listener_args[0].ref = reinterpret_cast<ObjHeader*>(self);
    listener_args[1] = args[0];
    Value handled{};
    if (CallVirtual(state, reinterpret_cast<VObject*>(listener->second), "onTouch",
                    {"Landroid/view/View;", "Landroid/view/MotionEvent;"}, "Z",
                    listener_args, 2, &handled) &&
        handled.i != 0) {
      return handled;
    }
    if (state.HasPendingException()) state.ClearException();
  }
  Value handled{};
  if (!CallVirtual(state, self, "onTouchEvent", {"Landroid/view/MotionEvent;"}, "Z",
                   args, 1, &handled)) {
    state.ClearException();
    handled.i = 0;
  }

  Value action_value{};
  if (!CallVirtual(state, args[0].ref ? reinterpret_cast<VObject*>(args[0].ref) : nullptr,
                   "getActionMasked", {}, "I", nullptr, 0, &action_value)) {
    state.ClearException();
    return handled;
  }
  const int32_t action = action_value.i;
  const bool clickable = nestvm::bridge::HasGuestClickListener(state, self);
  const bool long_clickable = nestvm::bridge::HasGuestLongClickListener(state, self);
  bool editable = false;
  for (VClass* klass = self->klass; klass != nullptr; klass = klass->super_class) {
    if (klass->descriptor == "Landroid/widget/EditText;" ||
        klass->descriptor == "Landroid/widget/AutoCompleteTextView;") {
      editable = true;
      break;
    }
  }
  if (action == 0) {
    if (editable || IsViewFocusable(state, self)) {
      Value focused{};
      if (!CallVirtual(state, self, "requestFocus", {}, "Z", nullptr, 0, &focused)) {
        state.ClearException();
      }
    }
    state.guest.input.touch_pressed[self] = clickable || long_clickable;
    RefreshViewDrawableState(state, self);
    RequestGuestLayout(state);
    state.guest.input.touch_long_dispatched[self] = false;
    Value time{};
    if (clickable || long_clickable) {
      if (CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getEventTime",
                      {}, "J", nullptr, 0, &time)) {
        state.guest.input.touch_down_time[self] = time.l;
      } else {
        state.ClearException();
      }
      Value x{};
      Value y{};
      if (CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getX",
                      {}, "F", nullptr, 0, &x) &&
          CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getY",
                      {}, "F", nullptr, 0, &y)) {
        state.guest.input.touch_down_x[self] = x.f;
        state.guest.input.touch_down_y[self] = y.f;
      } else {
        state.ClearException();
      }
    }
    handled.i = (clickable || long_clickable || editable) ? 1 : 0;
    return handled;
  }
  auto pressed = state.guest.input.touch_pressed.find(self);
  const bool is_pressed =
      pressed != state.guest.input.touch_pressed.end() && pressed->second;
  if (!is_pressed) return handled;
  if (action == 2) {
    Value x{};
    Value y{};
    if (CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getX",
                    {}, "F", nullptr, 0, &x) &&
        CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getY",
                    {}, "F", nullptr, 0, &y)) {
      float dx = x.f - state.guest.input.touch_down_x[self];
      float dy = y.f - state.guest.input.touch_down_y[self];
      if (dx * dx + dy * dy > 16.0f * 16.0f) {
        state.guest.input.touch_pressed[self] = false;
        RefreshViewDrawableState(state, self);
        RequestGuestLayout(state);
        return handled;
      }
    } else if (state.HasPendingException()) {
      state.ClearException();
    }
    if (long_clickable && !state.guest.input.touch_long_dispatched[self]) {
      Value time{};
      if (CallVirtual(state, reinterpret_cast<VObject*>(args[0].ref), "getEventTime",
                      {}, "J", nullptr, 0, &time) &&
          time.l - state.guest.input.touch_down_time[self] >= 500) {
        Value long_result{};
        if (CallVirtual(state, self, "performLongClick", {}, "Z", nullptr, 0,
                        &long_result)) {
          state.guest.input.touch_long_dispatched[self] = long_result.i != 0;
        } else {
          state.ClearException();
        }
      } else if (state.HasPendingException()) {
        state.ClearException();
      }
    }
    handled.i = 1;
    return handled;
  }
  if (action == 1) {
    // Some host-backed widgets (notably Toolbar) consume ACTION_DOWN in
    // onTouchEvent but do not consume ACTION_UP. Their guest listener still
    // needs AOSP performClick semantics. If onTouchEvent already consumed UP it
    // has already performed the click, so only fill the missing path here.
    if (clickable && handled.i == 0 &&
        !state.guest.input.touch_long_dispatched[self]) {
      Value click_result{};
      if (!CallVirtual(state, self, "performClick", {}, "Z", nullptr, 0, &click_result)) {
        state.ClearException();
      }
    }
    state.guest.input.touch_pressed[self] = false;
    RefreshViewDrawableState(state, self);
    RequestGuestLayout(state);
    state.guest.input.touch_long_dispatched[self] = false;
    handled.i = 1;
    return handled;
  }
  if (action == 3) {
    state.guest.input.touch_pressed[self] = false;
    RefreshViewDrawableState(state, self);
    RequestGuestLayout(state);
    state.guest.input.touch_long_dispatched[self] = false;
    handled.i = 1;
  }
  return handled;
}

Value ViewDispatchKeyEvent(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  VObject* event = reinterpret_cast<VObject*>(args[0].ref);
  Value action{};
  if (!CallVirtual(state, event, "getAction", {}, "I", nullptr, 0, &action)) {
    state.ClearException();
    return Value{};
  }
  const char* method = action.i == 0 ? "onKeyDown"
                       : action.i == 1 ? "onKeyUp"
                                       : "onKeyMultiple";
  Value key_code{};
  if (!CallVirtual(state, event, "getKeyCode", {}, "I", nullptr, 0, &key_code)) {
    state.ClearException();
    return Value{};
  }
  Value method_args[2] = {};
  method_args[0].i = key_code.i;
  method_args[1] = args[0];
  Value handled{};
  if (!CallVirtual(state, self, method, {"I", "Landroid/view/KeyEvent;"}, "Z",
                   method_args, 2, &handled)) {
    if (state.HasPendingException()) state.ClearException();
    handled.i = 0;
  }
  // AOSP View treats ENTER, DPAD_CENTER and SPACE as activation keys for a
  // clickable focused View. Custom onKeyDown overrides still win because this
  // fallback only runs after the virtual dispatch returned false.
  if (handled.i == 0 && nestvm::bridge::HasGuestClickListener(state, self) &&
      (key_code.i == 23 /* DPAD_CENTER */ || key_code.i == 62 /* SPACE */ ||
       key_code.i == 66 /* ENTER */)) {
    if (action.i == 0) {
      Value click{};
      if (!CallVirtual(state, self, "performClick", {}, "Z", nullptr, 0, &click)) {
        state.ClearException();
      }
      handled.i = 1;
    } else if (action.i == 1) {
      handled.i = 1;
    }
  }
  return handled;
}

Value ViewDispatchGenericMotionEvent(VMState& state, VObject* self,
                                     const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  Value handled{};
  if (!CallVirtual(state, self, "onGenericMotionEvent",
                   {"Landroid/view/MotionEvent;"}, "Z", args, 1, &handled)) {
    if (state.HasPendingException()) state.ClearException();
    handled.i = 0;
  }
  return handled;
}

VClass* RegisterViewDomainBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                                  VClass* object, uint32_t ctor, uint32_t prot,
                                  uint32_t pub, uint32_t stat) {

  VClass* view_group = nullptr;
  {
    struct IfaceSig {
      const char* desc;
      const char* method;
      const char* ret;
      std::vector<std::string> params;
    };
    static const IfaceSig kInterfaces[] = {
        {"Landroid/view/Choreographer$FrameCallback;", "doFrame", "V", {"J"}},
        {"Landroid/text/InputFilter;", "filter", "Ljava/lang/CharSequence;",
         {"Ljava/lang/CharSequence;", "I", "I", "Landroid/text/Spanned;", "I", "I"}},
        {"Landroid/graphics/drawable/Animatable;", "start", "V", {}},
        {"Landroid/graphics/drawable/Animatable;", "stop", "V", {}},
        {"Landroid/graphics/drawable/Animatable;", "isRunning", "Z", {}},
        {"Landroid/view/SurfaceHolder$Callback;", "surfaceCreated", "V",
         {"Landroid/view/SurfaceHolder;"}},
        {"Landroid/view/SurfaceHolder$Callback;", "surfaceChanged", "V",
         {"Landroid/view/SurfaceHolder;", "I", "I", "I"}},
        {"Landroid/view/SurfaceHolder$Callback;", "surfaceDestroyed", "V",
         {"Landroid/view/SurfaceHolder;"}},
        {"Landroid/util/Printer;", "println", "V", {"Ljava/lang/String;"}},
        {"Landroid/media/ImageReader$OnImageAvailableListener;", "onImageAvailable", "V",
         {"Landroid/media/ImageReader;"}},
        {"Landroid/media/MediaPlayer$OnInfoListener;", "onInfo", "Z",
         {"Landroid/media/MediaPlayer;", "I", "I"}},
        {"Landroid/widget/Checkable;", "setChecked", "V", {"Z"}},
        {"Landroid/widget/Checkable;", "isChecked", "Z", {}},
        {"Landroid/widget/Checkable;", "toggle", "V", {}},
    };
    std::vector<VClass*> created;
    for (const auto& sig : kInterfaces) {
      VClass* klass = nullptr;
      for (VClass* candidate : created) {
        if (candidate->descriptor == sig.desc) {
          klass = candidate;
          break;
        }
      }
      if (klass == nullptr) {
        klass = MakeClass(linker, &all, sig.desc, object, 0,
                          kAccPublic | kAccInterface | kAccAbstract);
        if (klass != nullptr) created.push_back(klass);
      }
      if (klass != nullptr) {
        AddMethodSkeleton(klass, sig.method, sig.params, sig.ret, pub | kAccAbstract);
      }
    }
  }
  // VmViewHost is owned by runtime-lib Java and bound by
  // BindVmViewHostMethods after LinkClass. C++ must not create this class.
  VClass* view_host = nullptr;
  if (view_host != nullptr) {
    AddIntrinsicMethod(
        view_host, "requestLayout", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) return Value{};
          return ViewRequestLayout(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "invalidate", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) return Value{};
          return ViewInvalidate(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "measureHost", {"Landroid/view/View;", "I", "I"}, "V",
        stat,
        [](VMState&, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 3) {
            SyncHostViewMeasure(
                IntrinsicViewArg(args, n), args[1].i, args[2].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "post",
        {"Landroid/view/View;", "Ljava/lang/Runnable;", "J", "Z"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          Value call[2] = {args[1], args[2]};
          return ViewPost(state, view, call, 2, ok);
        });
    AddIntrinsicMethod(
        view_host, "removeCallbacks",
        {"Landroid/view/View;", "Ljava/lang/Runnable;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewRemoveCallbacks(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "requestFocus",
        {"Landroid/view/View;", "I", "Landroid/graphics/Rect;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          *ok = true;
          Value result{};
          result.i = RequestViewFocus(state, view) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "clearFocus", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) return Value{};
          *ok = true;
          if (IsViewFocused(state, view)) ClearViewFocus(state);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "isFocused", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = IsViewFocused(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "hasWindowFocus", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewHasWindowFocus(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setEnabled", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) SetViewEnabled(state, IntrinsicViewArg(args, n), args[1].i != 0);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "setClickableListener",
        {"Landroid/view/View;", "Landroid/view/View$OnClickListener;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnClickListener(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setLongClickableListener",
        {"Landroid/view/View;", "Landroid/view/View$OnLongClickListener;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnLongClickListener(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setSelected", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            Value value = args[1];
            ViewSetSelected(state, IntrinsicViewArg(args, n), &value, 1, ok);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "isSelected", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = IsViewSelected(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setActivated", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            Value value = args[1];
            ViewSetActivated(state, IntrinsicViewArg(args, n), &value, 1, ok);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "isActivated", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = IsViewActivated(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setRotation", {"Landroid/view/View;", "F"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) SetViewRotation(state, IntrinsicViewArg(args, n), args[1].f);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getRotation", {"Landroid/view/View;"}, "F", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.f = GetViewRotation(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setContentDescription",
        {"Landroid/view/View;", "Ljava/lang/CharSequence;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetContentDescription(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "getContentDescription", {"Landroid/view/View;"},
        "Ljava/lang/CharSequence;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewGetContentDescription(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setFitsSystemWindows", {"Landroid/view/View;", "Z"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) SetViewFitsSystemWindows(state, IntrinsicViewArg(args, n), args[1].i != 0);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getFitsSystemWindows", {"Landroid/view/View;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewFitsSystemWindows(state, IntrinsicViewArg(args, n)) ? 1 : 0;
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setOnApplyWindowInsetsListener",
        {"Landroid/view/View;", "Landroid/view/View$OnApplyWindowInsetsListener;"},
        "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetOnApplyWindowInsetsListener(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "requestApplyInsets", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewRequestApplyInsets(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "getRootWindowInsets", {"Landroid/view/View;"},
        "Landroid/view/WindowInsets;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewGetRootWindowInsets(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "setImportantForAccessibility", {"Landroid/view/View;", "I"},
        "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewImportantForAccessibility(state, IntrinsicViewArg(args, n), args[1].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getImportantForAccessibility", {"Landroid/view/View;"}, "I",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewImportantForAccessibility(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setAccessibilityLiveRegion", {"Landroid/view/View;", "I"}, "V",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewAccessibilityLiveRegion(state, IntrinsicViewArg(args, n), args[1].i);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getAccessibilityLiveRegion", {"Landroid/view/View;"}, "I",
        stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.i = GetViewAccessibilityLiveRegion(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setBackground",
        {"Landroid/view/View;", "Landroid/graphics/drawable/Drawable;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) {
            SetViewBackgroundDrawable(state, IntrinsicViewArg(args, n), args[1].ref);
          }
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "getBackground", {"Landroid/view/View;"},
        "Landroid/graphics/drawable/Drawable;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          Value result{};
          result.ref = GetViewBackgroundDrawable(state, IntrinsicViewArg(args, n));
          return result;
        });
    AddIntrinsicMethod(
        view_host, "setBackgroundResource", {"Landroid/view/View;", "I"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          *ok = true;
          if (n >= 2) SetViewBackgroundResource(state, IntrinsicViewArg(args, n), args[1].i);
          return Value{};
        });
    AddIntrinsicMethod(
        view_host, "dispatchTouchEvent",
        {"Landroid/view/View;", "Landroid/view/MotionEvent;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewDispatchTouchEvent(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "dispatchKeyEvent",
        {"Landroid/view/View;", "Landroid/view/KeyEvent;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewDispatchKeyEvent(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "dispatchGenericMotionEvent",
        {"Landroid/view/View;", "Landroid/view/MotionEvent;"}, "Z", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewDispatchGenericMotionEvent(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "startAnimation",
        {"Landroid/view/View;", "Landroid/view/animation/Animation;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewSetAnimation(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "getAnimation", {"Landroid/view/View;"},
        "Landroid/view/animation/Animation;", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewGetAnimation(state, view, args + 1, n - 1, ok);
        });
    AddIntrinsicMethod(
        view_host, "clearAnimation", {"Landroid/view/View;"}, "V", stat,
        [](VMState& state, VObject*, const Value* args, size_t n, bool* ok) {
          VObject* view = IntrinsicViewArg(args, n);
          if (view == nullptr) {
            *ok = true;
            return Value{};
          }
          return ViewClearAnimation(state, view, args + 1, n - 1, ok);
        });
  }
  VClass* vm_toast =
      MakeClass(linker, &all, "Landroid/widget/VmHostToast;", object, 0, pub | kAccFinal);
  if (vm_toast != nullptr) {
    AddIntrinsicMethod(vm_toast, "show", {"Landroid/widget/Toast;"}, "V", stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return ToastShow(s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref)
                                                  : nullptr,
                                          nullptr, 0, ok);
                       });
  }
  VClass* vm_video_view =
      MakeClass(linker, &all, "Landroid/widget/VmVideoView;", object, 0, pub | kAccFinal);
  if (vm_video_view != nullptr) {
    AddIntrinsicMethod(vm_video_view, "start", {"Landroid/widget/VideoView;"}, "V", stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return VideoViewStart(s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref)
                                                        : nullptr,
                                               nullptr, 0, ok);
                       });
    AddIntrinsicMethod(vm_video_view, "stop", {"Landroid/widget/VideoView;"}, "V", stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return VideoViewStop(s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref)
                                                       : nullptr,
                                              nullptr, 0, ok);
                       });
    AddIntrinsicMethod(vm_video_view, "pause", {"Landroid/widget/VideoView;"}, "V", stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return VideoViewStop(s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref)
                                                       : nullptr,
                                              nullptr, 0, ok);
                       });
    AddIntrinsicMethod(vm_video_view, "seekTo", {"Landroid/widget/VideoView;", "I"}, "V",
                       stat,
                       [](VMState& s, VObject*, const Value* a, size_t n, bool* ok) {
                         return VideoViewSeekTo(
                             s, n > 0 ? reinterpret_cast<VObject*>(a[0].ref) : nullptr,
                             n > 1 ? a + 1 : nullptr, n > 1 ? 1 : 0, ok);
                       });
  }
  return view_group;
}

}  // namespace nestvm::runtime
