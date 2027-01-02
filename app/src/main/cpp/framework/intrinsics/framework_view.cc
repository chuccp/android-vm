// android.view.View/ViewGroup + TextView + android.util.Log 面。
// 纯移动自 framework/intrinsics/framework_builtins.cc（零行为变更；注册仍在 registrar）。

#include "framework/intrinsics/framework_builtins.h"
#include "runtime_lib/diag_log.h"
#include "hostbridge/host_values.h"

#include <unistd.h>

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#endif

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/builtins.h"
#include "core/builtins_api/builtins.h"
#include "core/builtins_api/common.h"
#include "core/builtins_api/unsafe.h"
#include "core/class_linker.h"
#include "core/event_loop.h"
#include "core/exception.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_api/os.h"
#include "framework/intrinsics/framework_api/view.h"
#include "framework/intrinsics/framework_dialog.h"
#include "framework/intrinsics/framework_view_internal.h"
#include "core/gc.h"
#include "core/interpreter.h"
#include "core/intrinsic.h"
#include "core/lib_object_factory.h"
#include "hostbridge/popup_bridge.h"

// 点击回灌缝契约（framework/input/ui_bridge_input.h）：viewId -> guest listener 注入。
// 实现体在本 TU 尾部（nestvm::bridge 段）；登记表随 VM 会话存活。
#include "framework/input/ui_bridge_input.h"

namespace nestvm::runtime {
using object_access::FindInstanceField;
using object_access::GetArrRef;
using object_access::GetFField;
using object_access::GetIField;
using object_access::GetRefField;
using object_access::SetArrRef;
using object_access::SetFField;
using object_access::SetIField;
using object_access::SetRefField;

// 文本观察者通知（实现见本 TU 的监听登记段）：setText 后派发
// beforeTextChanged/onTextChanged/afterTextChanged（宿主输入回灌与 guest
// 程序化 setText 同口径）。
void NotifyGuestTextWatchers(VMState &state, VObject *view, ObjHeader *text);

// 浮点字段槽读取（8 字节槽；跨 TU 共享面，见 framework_api/common.h）
// ---- android.view.View / TextView ----

Value ViewInit(VMState &state, VObject *self, const Value *args, size_t n,
               bool *ok) {
  (void)state;
  *ok = true;
  // 字段零初始化已在分配点完成（Heap::AllocRaw 每次分配 memset 整块）。
  // 不可在此清整实例区：dex（035）允许 <init> 在 invoke-direct super 之前写
  // 字段（合成 this$0 即此形态），super 构造器整块清零会把它冲成 null
  // （自定义视图子类构造器常见形态）。
  // AOSP 默认面：mAlpha 默认 1.0f（View.mAlpha 同值；0 会把物化出的宿主
  // View 变全透明）。
  VField *alpha_f = FindInstanceField(self->klass, "mAlpha");
  if (alpha_f != nullptr)
    SetFField(self, alpha_f->offset, 1.0f);
  if (n >= 1) {
    VField *f = FindInstanceField(self->klass, "mContext");
    if (f != nullptr)
      SetRefField(self, f->offset, args[0].ref);
  }
  return Value{};
}

namespace {
void MarkLayoutRequestedChain(VMState &state, VObject *v) {
  for (int depth = 0; v != nullptr && depth < 64; ++depth) {
    state.guest.view.layout_requested_views.insert(v);
    // AOSP requestLayout 沿父链置 PFLAG_FORCE_LAYOUT；View.isLayoutRequested()
    // 读 mPrivateFlags。本运行时把该标志投影到 mLayoutRequested 字段，原生
    // addView/removeView 等路径也必须同步写入，否则自定义容器（按
    // isLayoutRequested() 决定是否重排子项）会误判为无需布局而跳过子树。
    if (VField *lf = FindInstanceField(v->klass, "mLayoutRequested")) {
      SetIField(v, lf->offset, 1);
    }
    VField *pf = FindInstanceField(v->klass, "mParent");
    v = pf != nullptr ? reinterpret_cast<VObject *>(GetRefField(v, pf->offset))
                      : nullptr;
  }
}

bool IsLayoutRequestedView(VMState &state, VObject *v) {
  return v != nullptr && state.guest.view.layout_requested_views.count(v) != 0;
}
} // namespace

void ClearGuestLayoutRequested(VMState &state, VObject *v) {
  if (v != nullptr)
    state.guest.view.layout_requested_views.erase(v);
}

bool IsGuestLayoutRequested(VMState &state, VObject *v) {
  return IsLayoutRequestedView(state, v);
}

bool TakeGuestLayoutRequestedView(VMState &state, VObject *v) {
  if (!IsLayoutRequestedView(state, v)) return false;
  state.guest.view.layout_requested_views.erase(v);
  return true;
}

void RequestGuestLayout(VMState &state) {
  state.guest.view.layout_requested.store(true, std::memory_order_release);
  // 置脏可来自任意 guest 线程（网络回调、GL/解码线程、Handler 之外的直接
  // requestLayout）。唤醒会话事件循环，让帧循环立刻回到 tick 出帧，而不是等到
  // 下一条消息或 1s 空闲探测。UI 线程自身在 tick 内调用时不写 eventfd。
  GuestEventLoopWakeForState(&state);
  static std::atomic<uint64_t> diag_req_count{0};
  const uint64_t seq = diag_req_count.fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(__ANDROID__)
  static const bool layoutreq_diag = []() {
    char value[PROP_VALUE_MAX] = {0};
    return __system_property_get("debug.nestvm.layoutreq", value) > 0 && value[0] == '1';
  }();
#else
  static const bool layoutreq_diag = false;
#endif
  const bool want_diag = layoutreq_diag && seq <= 60;
  if (want_diag || seq <= 12 || (seq % 60) == 0) {
    ExecutionContext *ec = CurrentExecutionContext();
    std::string chain;
    if (ec != nullptr) {
      int shown = 0;
      for (auto it = ec->frame_stack.rbegin();
           it != ec->frame_stack.rend() && shown < 8; ++it, ++shown) {
        Frame *f = *it;
        if (f == nullptr || f->method == nullptr) continue;
        if (!chain.empty()) chain += " <- ";
        if (f->method->declaring != nullptr) chain += f->method->declaring->descriptor;
        chain += ".";
        chain += f->method->name;
        chain += "@";
        chain += std::to_string(f->dex_pc);
      }
    }
    if (want_diag) {
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmLayoutReqA", "seq=%llu chain=%s",
                          (unsigned long long)seq, chain.c_str());
#endif
    } else {
      NESTVM_VERBOSE_LOGI("NestVmLayoutReq", "seq=%llu chain=%s",
                          (unsigned long long)seq, chain.c_str());
    }
  }
}

bool TakeGuestLayoutRequest(VMState &state) {
  return state.guest.view.layout_requested.exchange(false, std::memory_order_acq_rel);
}

bool GuestLayoutRequestPending(VMState &state) {
  return state.guest.view.layout_requested.load(std::memory_order_acquire);
}

void RequestGuestDraw(VMState &state) {
  state.guest.view.draw_requested.store(true, std::memory_order_release);
  // 同 RequestGuestLayout：后台线程 invalidate 必须立刻唤醒帧循环。
  GuestEventLoopWakeForState(&state);
}

bool TakeGuestDrawRequest(VMState &state) {
  return state.guest.view.draw_requested.exchange(false, std::memory_order_acq_rel);
}

bool GuestDrawRequestPending(VMState &state) {
  return state.guest.view.draw_requested.load(std::memory_order_acquire);
}

void SetGuestWindowFocused(VMState &state, bool focused) {
  state.guest.view.window_focused = focused;
}

void SetGuestViewAttached(VMState &state, bool attached) {
  state.guest.view.view_attached = attached;
}

bool GuestViewAttached(VMState &state) { return state.guest.view.view_attached; }

// 回调存在性检查：借用类 View 上可能没有这些可选回调，直接调用会抛
// NoSuchMethodError（虽被 ClearException 吞掉，但日志与语义都脏）。缺失即跳过。
static bool HasViewCallback(VObject *view, const char *name,
                            std::vector<std::string> params) {
  if (view == nullptr || view->klass == nullptr)
    return false;
  VMethod probe;
  probe.name = name;
  probe.param_types = std::move(params);
  probe.return_type = "V";
  return view->klass->FindInterfaceImpl(&probe) != nullptr;
}

static bool DispatchViewAttachedInner(VMState &state, VObject *view,
                                      bool attached, int parent_visibility,
                                      int depth = 0);

// AOSP View.dispatchAttachedToWindow/onWindowVisibilityChanged/onVisibilityChanged
// 近似面：父先子后，递归整树；缺省实现（内建 View NoOp）失败不中断。
bool DispatchViewAttached(VMState &state, VObject *view, bool attached) {
#if defined(__ANDROID__)
  if (view != nullptr && view->klass != nullptr) {
    VField *ch = FindInstanceField(view->klass, "mChildren");
    VArray *arr = ch != nullptr
                      ? reinterpret_cast<VArray *>(GetRefField(view, ch->offset))
                      : nullptr;
    __android_log_print(ANDROID_LOG_INFO, "NestVmViewAttach",
                        "root attach=%d view=%p class=%s children=%d", attached ? 1 : 0,
                        static_cast<void *>(view), view->klass->descriptor.c_str(),
                        arr != nullptr ? arr->length : -1);
  }
#endif
  return DispatchViewAttachedInner(state, view, attached, 0, 0);
}

static bool DispatchViewAttachedInner(VMState &state, VObject *view,
                                      bool attached, int parent_visibility, int depth) {
  if (view == nullptr)
    return true;
  // Keep the Java-side View.mAttachedToWindow flag in sync with the native
  // traversal so isAttachedToWindow() and later dynamic addView() calls see
  // the real attach state (AOSP dispatchAttachedToWindow semantics).
  VField *attached_field = FindInstanceField(view->klass, "mAttachedToWindow");
  if (attached_field != nullptr && attached) {
    SetIField(view, attached_field->offset, 1);
  }
#if defined(__ANDROID__)
  if (attached && view->klass != nullptr &&
      (depth <= 4 ||
       view->klass->descriptor.find("Compose") != std::string::npos ||
       view->klass->descriptor.find("ContentFrameLayout") != std::string::npos)) {
    VField *dbf = FindInstanceField(view->klass, "mChildren");
    VArray *dba = dbf != nullptr
                      ? reinterpret_cast<VArray *>(GetRefField(view, dbf->offset))
                      : nullptr;
    __android_log_print(ANDROID_LOG_INFO, "NestVmViewAttach",
                        "d=%d attach=%d view=%p class=%s field=%s kids=%d", depth,
                        attached ? 1 : 0, static_cast<void *>(view),
                        view->klass->descriptor.c_str(),
                        attached_field != nullptr ? "yes" : "no",
                        dba != nullptr ? dba->length : -1);
  }
#endif
  Value out{};
  if (!CallVirtual(state, view,
                   attached ? "onAttachedToWindow" : "onDetachedFromWindow", {},
                   "V", nullptr, 0, &out)) {
    state.ClearException();
  }
  if (attached_field != nullptr && !attached) {
    SetIField(view, attached_field->offset, 0);
  }
  // AOSP combineVisibility：父不可见则整体不可见，否则取自身 visibility。
  // dispatchAttachedToWindow 会向新挂载子树派发初始 onVisibilityChanged，
  // 组件（如自定义 View 记录 mVisible 后驱动业务）依赖这次初始回调。
  int my_visibility = 0;
  if (VField *vis_f = FindInstanceField(view->klass, "mVisibility")) {
    my_visibility = GetIField(view, vis_f->offset);
  }
  const int combined_visibility =
      parent_visibility != 0 ? parent_visibility : my_visibility;
  if (attached && HasViewCallback(view, "onVisibilityChanged",
                                  {"Landroid/view/View;", "I"})) {
    Value va[2] = {};
    va[0].ref = reinterpret_cast<ObjHeader *>(view);
    va[1].i = combined_visibility;
    if (!CallVirtual(state, view, "onVisibilityChanged",
                     {"Landroid/view/View;", "I"}, "V", va, 2, &out)) {
      state.ClearException();
    }
  }
  Value vis[1] = {};
  vis[0].i = attached ? 0 : 8; // VISIBLE / GONE（窗口不可见）
  if (HasViewCallback(view, "onWindowVisibilityChanged", {"I"}) &&
      !CallVirtual(state, view, "onWindowVisibilityChanged", {"I"}, "V", vis, 1,
                   &out)) {
    state.ClearException();
  }
  auto observer = state.guest.view.view_tree_observers.find(view);
  if (observer != state.guest.view.view_tree_observers.end() &&
      observer->second != nullptr) {
    Value attach_arg{};
    attach_arg.i = attached ? 1 : 0;
    if (!CallVirtual(state, observer->second, "dispatchOnWindowAttach", {"Z"},
                     "V", &attach_arg, 1, &out)) {
      state.ClearException();
    }
  }
  VField *f = FindInstanceField(view->klass, "mChildren");
  if (f == nullptr)
    return true;
  VArray *children = reinterpret_cast<VArray *>(GetRefField(view, f->offset));
  if (children == nullptr)
    return true;
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader *ref = nullptr;
    std::memcpy(&ref, children->data() + static_cast<size_t>(i) * 8,
                sizeof(ref));
    if (ref == nullptr)
      continue;
    DispatchViewAttachedInner(state, reinterpret_cast<VObject *>(ref), attached,
                              combined_visibility, depth + 1);
  }
  return true;
}

bool GuestWindowFocused(VMState &state) { return state.guest.view.window_focused; }

Value ViewHasWindowFocus(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = state.guest.view.window_focused ? 1 : 0;
  return r;
}

// 递归分发 onWindowFocusChanged（AOSP View.dispatchWindowFocusChanged 近似面：
// 父视图先收、再子视图）。
bool DispatchWindowFocusChanged(VMState &state, VObject *view, bool focused) {
  if (view == nullptr)
    return true;
  Value args[1] = {};
  args[0].i = focused ? 1 : 0;
  Value out{};
  if (HasViewCallback(view, "onWindowFocusChanged", {"Z"}) &&
      !CallVirtual(state, view, "onWindowFocusChanged", {"Z"}, "V", args, 1,
                   &out)) {
    // 基类缺省实现 = 空转；单个 View 失败不中断整树分发。
    state.ClearException();
  }
  // ViewTreeObserver.OnWindowFocusChangeListener 面（view 级 observer 单例）。
  auto vto_it = state.guest.view.view_tree_observers.find(view);
  if (vto_it != state.guest.view.view_tree_observers.end() &&
      vto_it->second != nullptr) {
    Value obs_out{};
    if (!CallVirtual(state, vto_it->second, "dispatchOnWindowFocusChange",
                     {"Z"}, "V", args, 1, &obs_out)) {
      state.ClearException();
    }
  }
  VField *f = FindInstanceField(view->klass, "mChildren");
  if (f == nullptr)
    return true;
  VArray *children = reinterpret_cast<VArray *>(GetRefField(view, f->offset));
  if (children == nullptr)
    return true;
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader *ref = nullptr;
    std::memcpy(&ref, children->data() + static_cast<size_t>(i) * 8,
                sizeof(ref));
    if (ref == nullptr)
      continue;
    if (!DispatchWindowFocusChanged(state, reinterpret_cast<VObject *>(ref),
                                    focused))
      return false;
  }
  return true;
}

Value ViewDispatchWindowFocusChanged(VMState &state, VObject *self,
                                     const Value *args, size_t n, bool *ok) {
  bool focused = n >= 1 && args[0].i != 0;
  state.guest.view.window_focused = focused;
  *ok = true;
  if (!DispatchWindowFocusChanged(state, self, focused)) {
    *ok = false;
    return Value{};
  }
  return Value{};
}

// View.getViewTreeObserver：每 View 惰性单例（lib ViewTreeObserver；监听器
// 登记面）。自定义 Tab/Pager 常以 OnGlobalLayoutListener 作为内容容器创建
// 闸门（内容容器常见形态），必须返回真实实例并在首帧
// traversal 后派发（见 DispatchViewTreeGlobalLayout）。
Value ViewGetViewTreeObserver(VMState &state, VObject *self, const Value *args,
                              size_t n, bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (self == nullptr || state.linker == nullptr)
    return r;
  auto it = state.guest.view.view_tree_observers.find(self);
  if (it != state.guest.view.view_tree_observers.end()) {
    r.ref = reinterpret_cast<ObjHeader *>(it->second);
    return r;
  }
  VClass *cls = state.linker->FindClass("Landroid/view/ViewTreeObserver;");
  if (cls == nullptr || !state.linker->InitializeClass(cls, &state)) {
    state.ClearException();
    return r;
  }
  VObject *vto = state.linker->AllocObject(cls);
  if (vto == nullptr)
    return r;
  VMethod ctor_probe;
  ctor_probe.name = "<init>";
  ctor_probe.return_type = "V";
  if (VMethod *ctor = cls->FindInterfaceImpl(&ctor_probe)) {
    Value a[1] = {};
    a[0].ref = vto;
    Value tmp{};
    if (!InvokeMethod(state, ctor, a, 1, &tmp))
      state.ClearException();
  }
  state.guest.view.view_tree_observers[self] = vto;
  if (state.heap != nullptr) {
    state.heap->Pin(self);
    state.heap->Pin(vto);
  }
  r.ref = vto;
  return r;
}

// 首帧 traversal 后按 AOSP performTraversals 口径派发 OnGlobalLayout（整树）。
// 每个 View 的 observer 独立登记；遍历全树保证任何子 View 上的监听器都收到
// 回调。监听器异常不失败首帧（ClearException 后继续）。
void DispatchViewTreeGlobalLayout(VMState &state, VObject *root) {
  std::vector<VObject *> stack;
  stack.push_back(root);
  while (!stack.empty()) {
    VObject *cur = stack.back();
    stack.pop_back();
    if (cur == nullptr)
      continue;
    if (state.heap == nullptr || !state.heap->IsHeapStart(cur) ||
        cur->klass == nullptr)
      continue;
    auto it = state.guest.view.view_tree_observers.find(cur);
    if (it != state.guest.view.view_tree_observers.end() && it->second != nullptr) {
      Value out{};
      if (!CallVirtual(state, it->second, "dispatchOnGlobalLayout", {}, "V",
                       nullptr, 0, &out)) {
        state.ClearException();
      }
    }
    // runtime-lib View.getViewTreeObserver() keeps its observer on the Java
    // side (View.mViewTreeObserver) instead of going through the native
    // observer table above. Dispatch it too so listeners installed through the
    // public Java API (e.g. Glide SizeDeterminer) actually receive callbacks.
    if (VField *vto_f = FindInstanceField(cur->klass, "mViewTreeObserver")) {
      ObjHeader *vto_ref = GetRefField(cur, vto_f->offset);
      VObject *java_vto = reinterpret_cast<VObject *>(vto_ref);
      const bool already_dispatched =
          it != state.guest.view.view_tree_observers.end() && it->second == java_vto;
      if (java_vto != nullptr && !already_dispatched) {
        Value out{};
        if (!CallVirtual(state, java_vto, "dispatchOnGlobalLayout", {}, "V",
                         nullptr, 0, &out)) {
          state.ClearException();
        }
      }
    }
    VField *ch_f = FindInstanceField(cur->klass, "mChildren");
    if (ch_f != nullptr) {
      VArray *arr = reinterpret_cast<VArray *>(GetRefField(cur, ch_f->offset));
      if (arr != nullptr) {
        for (int32_t i = 0; i < arr->length; i++) {
          ObjHeader *ref = GetArrRef(arr, i);
          if (ref != nullptr)
            stack.push_back(reinterpret_cast<VObject *>(ref));
        }
      }
    }
  }
}

// OnPreDraw 派发（AOSP performTraversals：预绘制监听器）。返回 false =
// 本帧取消 draw；下一帧仍需重试（置脏）。
bool DispatchViewTreePreDraw(VMState &state, VObject *root) {
  bool proceed = true;
  std::vector<VObject *> stack;
  stack.push_back(root);
  while (!stack.empty()) {
    VObject *cur = stack.back();
    stack.pop_back();
    if (cur == nullptr)
      continue;
    if (state.heap == nullptr || !state.heap->IsHeapStart(cur) ||
        cur->klass == nullptr)
      continue;
    auto it = state.guest.view.view_tree_observers.find(cur);
    if (it != state.guest.view.view_tree_observers.end() && it->second != nullptr) {
      Value out{};
      if (!CallVirtual(state, it->second, "dispatchOnPreDraw", {}, "Z", nullptr,
                       0, &out)) {
        state.ClearException();
      } else if (out.i == 0) {
        proceed = false;
      }
    }
    if (VField *vto_f = FindInstanceField(cur->klass, "mViewTreeObserver")) {
      ObjHeader *vto_ref = GetRefField(cur, vto_f->offset);
      VObject *java_vto = reinterpret_cast<VObject *>(vto_ref);
      const bool already_dispatched =
          it != state.guest.view.view_tree_observers.end() && it->second == java_vto;
      if (java_vto != nullptr && !already_dispatched) {
        Value out{};
        if (!CallVirtual(state, java_vto, "dispatchOnPreDraw", {}, "Z", nullptr,
                         0, &out)) {
          state.ClearException();
        } else if (out.i == 0) {
          proceed = false;
        }
      }
    }
    VField *ch_f = FindInstanceField(cur->klass, "mChildren");
    if (ch_f != nullptr) {
      VArray *arr = reinterpret_cast<VArray *>(GetRefField(cur, ch_f->offset));
      if (arr != nullptr) {
        for (int32_t i = 0; i < arr->length; i++) {
          ObjHeader *ref = GetArrRef(arr, i);
          if (ref != nullptr)
            stack.push_back(reinterpret_cast<VObject *>(ref));
        }
      }
    }
  }
  if (!proceed)
    RequestGuestLayout(state);
  return proceed;
}

Value ViewSetPadding(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  *ok = true;
  static const char *kNames[4] = {"mPaddingLeft", "mPaddingTop",
                                  "mPaddingRight", "mPaddingBottom"};
  for (size_t i = 0; i < 4 && i < n; i++) {
    VField *f = FindInstanceField(self->klass, kNames[i]);
    if (f != nullptr)
      SetIField(self, f->offset, args[i].i);
  }
  return Value{};
}

Value ViewGetContext(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mContext");
  if (f != nullptr)
    r.ref = GetRefField(self, f->offset);
  return r;
}

// ---- android.view.ViewGroup（M4.2：addView 存子 View，mChildren 数组字段）
// ----

// addView(View[, index])：AOSP 语义——index<0 或越界追加，否则插入。
namespace {
// 协变返回覆写查找（同 framework_inflate.cc FindCovariantMethod）：
// generateLayoutParams 子类覆写返回具体 LP 类型，精确签名查找漏配。
VMethod *FindCovariantMethodIn(VClass *klass, const char *name,
                               const std::vector<std::string> &params) {
  for (VClass *k = klass; k != nullptr; k = k->super_class) {
    for (auto &m : k->virtual_methods)
      if (m.name == name && m.param_types == params)
        return &m;
    for (auto &m : k->direct_methods)
      if (!m.IsStatic() && m.name == name && m.param_types == params)
        return &m;
  }
  return nullptr;
}

// AOSP ViewGroup.addView 的 LayoutParams 协商：params==null →
// generateDefaultLayoutParams()；!checkLayoutParams(params) →
// generateLayoutParams(ViewGroup.LayoutParams)。否则子 View 会带着
// inflate 兜底的 LinearLayout.LayoutParams 进入 AppBarLayout/CoordinatorLayout
// 等强类型父容器 → guest (AppBarLayout.LayoutParams) 强转 CCE。
void EnsureLayoutParamsForAdd(VMState &state, VObject *parent, VObject *child) {
  if (parent == nullptr || child == nullptr)
    return;
  VField *lpf = FindInstanceField(child->klass, "mLayoutParams");
  if (lpf == nullptr)
    return;
  ObjHeader *lp = GetRefField(child, lpf->offset);
  auto invoke = [&](const char *name, const std::vector<std::string> &params,
                    ObjHeader *arg, bool *is_bool) -> ObjHeader * {
    VMethod *impl = FindCovariantMethodIn(parent->klass, name, params);
    if (impl == nullptr)
      return nullptr;
    Value av[2] = {};
    av[0].ref = parent;
    if (arg != nullptr)
      av[1].ref = arg;
    Value rv{};
    if (!InvokeMethod(state, impl, av, arg != nullptr ? 2 : 1, &rv)) {
      state.ClearException();
      return nullptr;
    }
    if (is_bool != nullptr) {
      *is_bool = rv.i != 0;
      return nullptr;
    }
    return rv.ref;
  };
  if (lp == nullptr) {
    ObjHeader *next =
        invoke("generateDefaultLayoutParams", {}, nullptr, nullptr);
    if (next != nullptr)
      SetRefField(child, lpf->offset, next);
    return;
  }
  bool fits = true;
  invoke("checkLayoutParams", {"Landroid/view/ViewGroup$LayoutParams;"}, lp,
         &fits);
  if (!fits) {
    ObjHeader *next =
        invoke("generateLayoutParams",
               {"Landroid/view/ViewGroup$LayoutParams;"}, lp, nullptr);
    if (next != nullptr)
      SetRefField(child, lpf->offset, next);
  }
}
} // namespace

// AOSP View.resolveLayoutParams 等价面：把 LP 的 START/END 锚点按已解析的布局
// 方向落成 resolved* 槽（ConstraintLayout.LayoutParams 覆写本方法；缺失时
// ConstraintLayout.applyConstraints 在 SDK>=17 只读 resolved 字段，仅单侧约束
// 的子视图（rightToRight 等）会全部落 0 —— 顶部导航右图标容器压到 tab 行、
// 其它靠右/靠底元素错位的根因）。
void ResolveLayoutParamsDirection(VMState &state, ObjHeader *lp,
                                  int32_t direction) {
  if (lp == nullptr || lp->klass == nullptr)
    return;
  VMethod probe;
  probe.name = "resolveLayoutDirection";
  probe.param_types = {"I"};
  probe.return_type = "V";
  VMethod *m = lp->klass->FindInterfaceImpl(&probe);
  if (m == nullptr)
    return; // 基类 LayoutParams 无此面（VM 内建）——跳过
  Value av[2] = {};
  av[0].ref = lp;
  av[1].i = direction;
  Value out{};
  nestvm::runtime::InvokeMethod(state, m, av, 2, &out);
}

// AOSP ViewGroup 同步不变量：C++ 侧直接改 mChildren 数组时必须同步
// lib ViewGroup 的 mChildrenCount 缓存（Java findViewById/getChildAt/
// addView 都以它计数；只改数组会留下 count>0/length=0 的不一致态）。
static void SyncVGChildrenCount(VObject* self, int32_t count) {
  if (self == nullptr) return;
  if (VField* cf = FindInstanceField(self->klass, "mChildrenCount")) {
    SetIField(self, cf->offset, count);
  }
}

Value VGAddView(VMState &state, VObject *self, const Value *args, size_t n,
                bool *ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "addView child == null");
    *ok = false;
    return Value{};
  }
  EnsureLayoutParamsForAdd(state, self,
                           reinterpret_cast<VObject *>(args[0].ref));
  // AOSP ViewGroup.addView：child.mParent = this（getParent 语义的基本不变量；
  // 缺回填 → ViewPager2 的 FragmentStateAdapter enforcer 沿 getParent 找宿主
  // 失败（"Expected ViewPager2 instance. Got: null"））。
  if (VObject *child = reinterpret_cast<VObject *>(args[0].ref)) {
    if (VField *pf = FindInstanceField(child->klass, "mParent")) {
      SetRefField(child, pf->offset, reinterpret_cast<ObjHeader *>(self));
    }
  }
  VField *f = FindInstanceField(self->klass, "mChildren");
  if (f == nullptr)
    return Value{};
  VArray *old = reinterpret_cast<VArray *>(GetRefField(self, f->offset));
  int32_t count = old != nullptr ? old->length : 0;
  int32_t index = n >= 2 ? args[1].i : -1;
  if (index < 0 || index > count)
    index = count;
  VClass *view_cls = state.linker->FindClass("Landroid/view/View;");
  VClass *arr_cls =
      view_cls != nullptr ? state.linker->FindArrayClass(view_cls) : nullptr;
  VArray *arr = arr_cls != nullptr
                    ? state.linker->AllocArray(arr_cls, count + 1)
                    : nullptr;
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;",
                   "addView children alloc failed");
    *ok = false;
    return Value{};
  }
  for (int32_t i = 0; i < index; i++)
    SetArrRef(arr, i, GetArrRef(old, i));
  SetArrRef(arr, index, args[0].ref);
  for (int32_t i = index; i < count; i++)
    SetArrRef(arr, i + 1, GetArrRef(old, i));
  SetRefField(self, f->offset, reinterpret_cast<ObjHeader *>(arr));
  SyncVGChildrenCount(self, count + 1);
  // ViewPager2.initialize creates RecyclerViewImpl and adds it before the
  // framework callback runs. Real Android has mRecyclerView assigned first;
  // make the same invariant explicit so onViewAdded can distinguish the
  // internal child.
  bool view_pager_internal_child = false;
  if (self->klass != nullptr &&
      self->klass->descriptor == "Landroidx/viewpager2/widget/ViewPager2;") {
    VObject *child = reinterpret_cast<VObject *>(args[0].ref);
    if (child != nullptr && child->klass != nullptr &&
        child->klass->descriptor ==
            "Landroidx/viewpager2/widget/ViewPager2$RecyclerViewImpl;") {
      view_pager_internal_child = true;
      if (VField *internal = FindInstanceField(self->klass, "mRecyclerView")) {
        SetRefField(self, internal->offset,
                    reinterpret_cast<ObjHeader *>(child));
      }
    }
  }
  // AOSP ViewGroup.addViewInner：onViewAdded(child) 钩子（ConstraintLayout
  // 在此维护 mChildrenByIds——缺失会导致约束目标查不到、整棵约束树按
  // MATCH_PARENT 兜底，TopNavigator 等高度吃满）。
  if (!view_pager_internal_child) {
    Value added{};
    added.ref = args[0].ref;
    Value ignored{};
    bool callback_ok =
        CallVirtual(state, self, "onViewAdded", {"Landroid/view/View;"}, "V",
                    &added, 1, &ignored);
    if (!callback_ok) {
      // VM 语义缺口（如 ViewPager2 内部 RecyclerView 识别）不应让 addView
      // 整体失败：钩子异常按诊断面吞掉（异常已由 NestVmThrow 记录）。
      state.ClearException();
    }
  }
  // AOSP addViewInner：新子项与祖先链进入 FORCE_LAYOUT（ConstraintLayout
  // updateHierarchy 依赖子项 isLayoutRequested 才会重建约束）。
  if (VObject *added_child = reinterpret_cast<VObject *>(args[0].ref)) {
    MarkLayoutRequestedChain(state, added_child);
  }
  MarkLayoutRequestedChain(state, self);
  // 已附着树内新增子 View：AOSP 立即分发 attach/窗口可见性（BottomNav 等
  // 自定义导航在 onAttachedToWindow/onWindowVisibilityChanged 里启动控制器）。
  if (GuestViewAttached(state) && args[0].ref != nullptr) {
    DispatchViewAttached(
        state,
        reinterpret_cast<VObject *>(const_cast<ObjHeader *>(args[0].ref)),
        true);
  }
  return Value{};
}

// addView(View, LayoutParams) / addView(View, int,
// LayoutParams)：先登记布局参数 （AOSP addView 的 params 形），再走索引形。
Value VGAddView2(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "addView child == null");
    *ok = false;
    return Value{};
  }
  VObject *child =
      reinterpret_cast<VObject *>(const_cast<ObjHeader *>(args[0].ref));
  int32_t index = -1;
  ObjHeader *params = nullptr;
  for (size_t i = 1; i < n; i++) {
    if (args[i].ref != nullptr) {
      params = const_cast<ObjHeader *>(args[i].ref);
    } else {
      index = args[i].i;
    }
  }
  if (params != nullptr) {
    if (VField *f = FindInstanceField(child->klass, "mLayoutParams")) {
      SetRefField(child, f->offset, params);
      ResolveLayoutParamsDirection(state, params,
                                   0); // LTR（VM getLayoutDirection 恒 0）
    }
  }
  Value av[2] = {};
  av[0].ref = args[0].ref;
  av[1].i = index;
  return VGAddView(state, self, av, index >= 0 ? 2 : 1, ok);
}

// attachViewToParent(View,int,LayoutParams) / detachViewFromParent(View)：
// AOSP ViewGroup 隐藏附着面（ViewPager2/RecyclerView 等 androidx 使用）——
// 附着 = 设 LP + 入子表 + mParent；分离 = 出子表 + mParent 置空。
Value VGAttachViewToParent(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr)
    return Value{};
  VObject *child = reinterpret_cast<VObject *>(args[0].ref);
  if (n >= 3 && args[2].ref != nullptr) {
    if (VField *pf = FindInstanceField(child->klass, "mLayoutParams")) {
      SetRefField(child, pf->offset, const_cast<ObjHeader *>(args[2].ref));
      ResolveLayoutParamsDirection(state, const_cast<ObjHeader *>(args[2].ref),
                                   0);
    }
  }
  Value av[2] = {};
  av[0].ref = args[0].ref;
  av[1].i = n >= 2 ? args[1].i : -1;
  return VGAddView(state, self, av, av[1].i >= 0 ? 2 : 1, ok);
}

Value VGDetachViewFromParent(VMState &state, VObject *self, const Value *args,
                             size_t n, bool *ok) {
  return VGRemoveView(state, self, args, n, ok);
}

Value VGDetachViewFromParentIdx(VMState &state, VObject *self,
                                const Value *args, size_t n, bool *ok) {
  // detachViewFromParent(int index)（AOSP 隐藏面）：按索引移除 1 个。
  if (n < 1) {
    *ok = true;
    return Value{};
  }
  Value av[2] = {};
  av[0].i = args[0].i;
  av[1].i = 1;
  return VGRemoveViewAt(state, self, av, 2, ok);
}

// removeDetachedView(View, boolean)：AOSP ViewGroup 隐藏面。RecyclerView 在
// detachViewFromParent 之后调用它完成子 View 收尾；缺方法会抛
// NoSuchMethodError 中断列表回收/重排（feed 列表空白的一个直接缺口）。
// VM 无窗口动画面，animate 忽略：兜底从 mChildren 移除 + mParent 置空。
Value VGRemoveDetachedView(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr)
    return Value{};
  VObject *child = reinterpret_cast<VObject *>(args[0].ref);
  Value av[1] = {};
  av[0] = args[0];
  VGRemoveView(state, self, av, 1, ok);
  if (VField *pf = FindInstanceField(child->klass, "mParent")) {
    SetRefField(child, pf->offset, nullptr);
  }
  return Value{};
}

// removeViewAt(int) / removeViews(int,int)：AOSP 子序移除（区间形取首参起 1
// 个）
Value VGRemoveViewAt(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  *ok = true;
  if (n < 1)
    return Value{};
  VField *f = FindInstanceField(self->klass, "mChildren");
  if (f == nullptr)
    return Value{};
  VArray *old = reinterpret_cast<VArray *>(GetRefField(self, f->offset));
  int32_t count = old != nullptr ? old->length : 0;
  int32_t start = args[0].i;
  int32_t remove_count = n >= 2 ? args[1].i : 1;
  if (start < 0 || start >= count || remove_count <= 0)
    return Value{};
  if (start + remove_count > count)
    remove_count = count - start;
  VClass *view_cls = state.linker->FindClass("Landroid/view/View;");
  VClass *arr_cls =
      view_cls != nullptr ? state.linker->FindArrayClass(view_cls) : nullptr;
  VArray *arr = arr_cls != nullptr
                    ? state.linker->AllocArray(arr_cls, count - remove_count)
                    : nullptr;
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "removeViewAt");
    *ok = false;
    return Value{};
  }
  int32_t out = 0;
  for (int32_t i = 0; i < count; i++) {
    if (i >= start && i < start + remove_count) {
      // AOSP：被移除子 View 的 mParent 置空。
      if (VObject *rc = reinterpret_cast<VObject *>(
              const_cast<ObjHeader *>(GetArrRef(old, i)))) {
        if (VField *pf = FindInstanceField(rc->klass, "mParent")) {
          SetRefField(rc, pf->offset, nullptr);
        }
      }
      continue;
    }
    SetArrRef(arr, out++, GetArrRef(old, i));
  }
  SetRefField(self, f->offset, reinterpret_cast<ObjHeader *>(arr));
  SyncVGChildrenCount(self, count - remove_count);
  return Value{};
}

Value VGRemoveAllViews(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  VField *f = FindInstanceField(self->klass, "mChildren");
  if (f != nullptr) {
    // AOSP：全部移除时逐子清 mParent。
    if (VArray *children =
            reinterpret_cast<VArray *>(GetRefField(self, f->offset))) {
      for (int32_t i = 0; i < children->length; i++) {
        if (VObject *rc = reinterpret_cast<VObject *>(
                const_cast<ObjHeader *>(GetArrRef(children, i)))) {
          if (VField *pf = FindInstanceField(rc->klass, "mParent")) {
            SetRefField(rc, pf->offset, nullptr);
          }
        }
      }
    }
    SetRefField(self, f->offset, nullptr);
  }
  SyncVGChildrenCount(self, 0);
  return Value{};
}

Value VGGetChildCount(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mChildren");
  VArray *arr = f != nullptr
                    ? reinterpret_cast<VArray *>(GetRefField(self, f->offset))
                    : nullptr;
  r.i = arr != nullptr ? arr->length : 0;
  return r;
}

Value VGGetChildAt(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mChildren");
  VArray *arr = f != nullptr
                    ? reinterpret_cast<VArray *>(GetRefField(self, f->offset))
                    : nullptr;
  if (arr != nullptr && n >= 1 && args[0].i >= 0 && args[0].i < arr->length) {
    r.ref = GetArrRef(arr, args[0].i);
  }
  return r; // 越界返回 null（AOSP ViewGroup.getChildAt）
}

// LinearLayout 方向面（AOSP：HORIZONTAL=0 / VERTICAL=1；越界参数忽略）
Value LLSetOrientation(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    if (args[0].i != 0 && args[0].i != 1)
      return Value{};
    VField *f = FindInstanceField(self->klass, "mOrientation");
    if (f != nullptr)
      SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value LLSetGravity(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField *f = FindInstanceField(self->klass, "mGravity");
    if (f != nullptr)
      SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value LLGetGravity(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mGravity");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value LLGetOrientation(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mOrientation");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value ViewSetAnimation(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)n;
  *ok = true;
  state.guest.view.view_animation[self] = reinterpret_cast<VObject *>(args[0].ref);
  if (args[0].ref != nullptr && state.heap != nullptr) {
    state.heap->Pin(self);
    state.heap->Pin(args[0].ref);
  }
  return Value{};
}

Value ViewGetAnimation(VMState &state, VObject *self, const Value *, size_t,
                       bool *ok) {
  (void)state;
  *ok = true;
  Value r{};
  auto found = state.guest.view.view_animation.find(self);
  if (found != state.guest.view.view_animation.end())
    r.ref = found->second;
  return r;
}

Value ViewStartAnimation(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr)
    return Value{};
  VObject *animation = reinterpret_cast<VObject *>(args[0].ref);
  state.guest.view.view_animation[self] = animation;
  if (animation != nullptr && state.heap != nullptr) {
    state.heap->Pin(self);
    state.heap->Pin(animation);
  }
  Value argv[1] = {};
  argv[0].ref = self;
  CallVirtual(state, animation, "start", {"Landroid/view/View;"}, "V", argv, 1,
              nullptr);
  RequestGuestLayout(state);
  return Value{};
}

Value ViewClearAnimation(VMState &state, VObject *self, const Value *, size_t,
                         bool *ok) {
  *ok = true;
  auto found = state.guest.view.view_animation.find(self);
  if (found != state.guest.view.view_animation.end() && found->second != nullptr) {
    CallVirtual(state, found->second, "cancel", {}, "V", nullptr, 0, nullptr);
  }
  state.guest.view.view_animation.erase(self);
  return Value{};
}

Value ViewGroupSetLayoutAnimation(VMState &state, VObject *self,
                                  const Value *args, size_t n, bool *ok) {
  (void)state;
  (void)n;
  *ok = true;
  state.guest.view.view_layout_animation[self] =
      reinterpret_cast<VObject *>(args[0].ref);
  if (args[0].ref != nullptr && state.heap != nullptr) {
    state.heap->Pin(self);
    state.heap->Pin(args[0].ref);
  }
  return Value{};
}

Value ViewGroupStartLayoutAnimation(VMState &state, VObject *self,
                                    const Value *, size_t, bool *ok) {
  *ok = true;
  auto found = state.guest.view.view_layout_animation.find(self);
  if (found == state.guest.view.view_layout_animation.end() ||
      found->second == nullptr)
    return Value{};
  Value argv[1] = {};
  argv[0].ref = self;
  CallVirtual(state, found->second, "start", {"Landroid/view/ViewGroup;"}, "V",
              argv, 1, nullptr);
  RequestGuestLayout(state);
  return Value{};
}

Value ViewGroupSetLayoutTransition(VMState &state, VObject *self,
                                   const Value *args, size_t n, bool *ok) {
  (void)state;
  (void)n;
  *ok = true;
  state.guest.view.view_layout_transition[self] =
      reinterpret_cast<VObject *>(args[0].ref);
  if (args[0].ref != nullptr && state.heap != nullptr) {
    state.heap->Pin(self);
    state.heap->Pin(args[0].ref);
  }
  return Value{};
}

Value ViewGroupGetLayoutTransition(VMState &state, VObject *self, const Value *,
                                   size_t, bool *ok) {
  (void)state;
  *ok = true;
  Value r{};
  auto found = state.guest.view.view_layout_transition.find(self);
  if (found != state.guest.view.view_layout_transition.end())
    r.ref = found->second;
  return r;
}

Value ViewGroupIndexOfChild(VMState &state, VObject *self, const Value *args,
                            size_t n, bool *ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = -1;
  if (n < 1 || args[0].ref == nullptr)
    return r;
  VField *f = FindInstanceField(self->klass, "mChildren");
  VArray *arr = f != nullptr
                    ? reinterpret_cast<VArray *>(GetRefField(self, f->offset))
                    : nullptr;
  if (arr == nullptr)
    return r;
  for (int32_t i = 0; i < arr->length; i++) {
    if (GetArrRef(arr, i) == args[0].ref) {
      r.i = i;
      break;
    }
  }
  return r;
}

Value ViewSetSelected(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) {
    state.guest.view.view_selected[self] = args[0].i != 0 ? 1 : 0;
    RefreshViewDrawableState(state, self);
    RequestGuestLayout(state);
  }
  return Value{};
}

Value ViewIsSelected(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.view.view_selected.find(self);
  r.i = it != state.guest.view.view_selected.end() ? it->second : 0;
  return r;
}

Value ViewSetActivated(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) {
    state.guest.view.view_activated[self] = args[0].i != 0 ? 1 : 0;
    RefreshViewDrawableState(state, self);
    RequestGuestLayout(state);
  }
  return Value{};
}

Value ViewIsActivated(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.view.view_activated.find(self);
  r.i = it != state.guest.view.view_activated.end() ? it->second : 0;
  return r;
}

Value ViewSetRotation(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1)
    state.guest.view.view_rotation[self] = args[0].f;
  return Value{};
}

Value ViewGetRotation(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.view.view_rotation.find(self);
  r.f = it != state.guest.view.view_rotation.end() ? it->second : 0.0f;
  return r;
}

Value ViewSetContentDescription(VMState &state, VObject *self,
                                const Value *args, size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    state.guest.view.view_content_description[self] = args[0].ref;
    if (args[0].ref != nullptr && state.heap != nullptr) {
      state.heap->Pin(self);
      state.heap->Pin(args[0].ref);
    }
  }
  return Value{};
}

Value ViewGetContentDescription(VMState &state, VObject *self,
                                const Value *args, size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.view.view_content_description.find(self);
  if (it != state.guest.view.view_content_description.end())
    r.ref = it->second;
  return r;
}

// ---- android.view.View 长尾面（需求清单批补充；framework 面批量补充轮）----
// 取值/存值全走字段缝（FindInstanceField by name；布局见 registrar）。

Value ViewGetId(VMState &state, VObject *self, const Value *args, size_t n,
                bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mId");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetLeft(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mLeft");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetTop(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mTop");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetRight(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mRight");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetBottom(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mBottom");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

// AOSP getBackground 非 null 契约：material 组件（SwipeRefreshLayout 的
// CircleImageView）会直接 getBackground().setAlpha(...)；本 VM 的背景
// drawable 尚未做对象字段面，返回一个临时 ColorDrawable 占位，避免 NPE。
Value ViewGetBackground(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (state.linker == nullptr)
    return r;
  if (ObjHeader *stored = GetViewBackgroundDrawable(state, self)) {
    r.ref = stored;
    return r;
  }
  VClass *k =
      state.linker->FindClass("Landroid/graphics/drawable/ColorDrawable;");
  if (k == nullptr)
    return r;
  r.ref = state.linker->AllocObject(k);
  return r;
}

Value ViewOnScrollChanged(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

Value ViewGetVisibility(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mVisibility");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value ViewSetVisibility(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField *f = FindInstanceField(self->klass, "mVisibility");
    if (f != nullptr) {
      int32_t old = GetIField(self, f->offset);
      SetIField(self, f->offset, args[0].i);
      // AOSP setVisibility：值变化 -> requestLayout/invalidate（下一帧
      // traversal）。缺此钩子时 XML 里 GONE、运行期转 VISIBLE 的控件
      // （TopNavigator tab、延迟加载区块）永远保持 0x0。
      if (old != args[0].i) {
        MarkLayoutRequestedChain(state, self);
        RequestGuestLayout(state);
      }
    }
  }
  return Value{};
}

Value ViewGetLayoutParams(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mLayoutParams");
  if (f != nullptr)
    r.ref = GetRefField(self, f->offset);
  return r;
}

Value ViewSetLayoutParams(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  *ok = true;
  if (n >= 1) {
    VField *f = FindInstanceField(self->klass, "mLayoutParams");
    if (f != nullptr)
      SetRefField(self, f->offset, args[0].ref);
    // AOSP View.setLayoutParams -> resolveLayoutParams()（布局方向解析）。
    ResolveLayoutParamsDirection(state, args[0].ref, 0);
  }
  return Value{};
}

Value ViewGetParent(VMState &state, VObject *self, const Value *args, size_t n,
                    bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mParent");
  if (f != nullptr)
    r.ref = GetRefField(self, f->offset);
  return r;
}

Value ViewGetTag0(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mTag");
  if (f != nullptr)
    r.ref = GetRefField(self, f->offset);
  return r;
}

Value ViewSetTag0(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField *f = FindInstanceField(self->klass, "mTag");
    if (f != nullptr)
      SetRefField(self, f->offset, args[0].ref);
  }
  return Value{};
}

// getTag(int)/setTag(int, Object)：AOSP keyed-tag 语义——单槽退化（key 忽略，
// 进程内常用单 tag；keyed map 后置）。
Value ViewGetTagKeyed(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  return ViewGetTag0(state, self, args, n, ok);
}

Value ViewSetTagKeyed(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 2) {
    VField *f = FindInstanceField(self->klass, "mTag");
    if (f != nullptr)
      SetRefField(self, f->offset, args[1].ref);
  }
  return Value{};
}

Value ViewSetAlpha(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField *f = FindInstanceField(self->klass, "mAlpha");
    if (f != nullptr)
      SetFField(self, f->offset, args[0].f);
  }
  return Value{};
}

Value ViewGetAlpha(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mAlpha");
  if (f != nullptr)
    r.f = GetFField(self, f->offset);
  return r;
}

Value ViewSetTranslationX(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField *f = FindInstanceField(self->klass, "mTranslationX");
    if (f != nullptr)
      SetFField(self, f->offset, args[0].f);
  }
  return Value{};
}

Value ViewSetTranslationY(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField *f = FindInstanceField(self->klass, "mTranslationY");
    if (f != nullptr)
      SetFField(self, f->offset, args[0].f);
  }
  return Value{};
}

static int32_t GuestViewInt(VObject *view, const char *name) {
  if (view == nullptr || view->klass == nullptr) return 0;
  VField *f = FindInstanceField(view->klass, name);
  return f != nullptr ? GetIField(view, f->offset) : 0;
}

static bool GuestViewIsA(VObject *view, const char *desc) {
  if (view == nullptr || view->klass == nullptr) return false;
  for (VClass *k = view->klass; k != nullptr; k = k->super_class) {
    if (k->descriptor == desc) return true;
  }
  return false;
}

static int32_t GuestScrollMax(VObject *view, bool horizontal) {
  int32_t left = GuestViewInt(view, "mLeft");
  int32_t top = GuestViewInt(view, "mTop");
  int32_t right = GuestViewInt(view, "mRight");
  int32_t bottom = GuestViewInt(view, "mBottom");
  int32_t viewport = horizontal ? right - left : bottom - top;
  if (viewport <= 0) viewport = GuestViewInt(view, horizontal ? "mMeasuredWidth" : "mMeasuredHeight");
  viewport = std::max(0, viewport);
  int32_t extent = viewport;
  VField *cf = FindInstanceField(view->klass, "mChildren");
  VArray *children = cf ? reinterpret_cast<VArray *>(GetRefField(view, cf->offset)) : nullptr;
  if (children != nullptr) {
    for (int32_t i = 0; i < children->length; ++i) {
      ObjHeader *ref = GetArrRef(children, i);
      if (ref == nullptr) continue;
      VObject *child = reinterpret_cast<VObject *>(ref);
      if (GuestViewInt(child, "mVisibility") == 8) continue;
      extent = std::max(extent, GuestViewInt(child, horizontal ? "mRight" : "mBottom"));
      extent = std::max(extent, GuestViewInt(child, horizontal ? "mMeasuredWidth" : "mMeasuredHeight"));
    }
  }
  extent += std::max(0, GuestViewInt(view, horizontal ? "mPaddingRight" : "mPaddingBottom"));
  return std::max(0, extent - viewport);
}

Value ViewGetScrollX(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mScrollX");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  if (GuestViewIsA(self, "Landroid/widget/HorizontalScrollView;") && r.i < 0) r.i = 0;
  return r;
}

Value ViewGetScrollY(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mScrollY");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  if ((GuestViewIsA(self, "Landroid/widget/ScrollView;") ||
       GuestViewIsA(self, "Landroid/widget/HorizontalScrollView;")) && r.i < 0) r.i = 0;
  return r;
}

Value ViewSetScrollX(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    int32_t value = args[0].i;
    if (GuestViewIsA(self, "Landroid/widget/HorizontalScrollView;")) {
      value = std::clamp(value, 0, GuestScrollMax(self, true));
    }
    VField *f = FindInstanceField(self->klass, "mScrollX");
    if (f != nullptr)
      SetIField(self, f->offset, value);
  }
  return Value{};
}

Value ViewSetScrollY(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    int32_t value = args[0].i;
    if (GuestViewIsA(self, "Landroid/widget/ScrollView;") ||
        GuestViewIsA(self, "Landroid/widget/HorizontalScrollView;")) {
      value = std::clamp(value, 0, GuestScrollMax(self, false));
    }
    VField *f = FindInstanceField(self->klass, "mScrollY");
    if (f != nullptr)
      SetIField(self, f->offset, value);
  }
  return Value{};
}

Value ViewScrollTo(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  *ok = true;
  if (n < 2)
    return Value{};
  int32_t sx = args[0].i;
  int32_t sy = args[1].i;
  // AOSP HorizontalScrollView / ScrollView.scrollTo 会把目标 scroll 夹到
  // [0, content - viewport]；VM guest 的 scrollTo 落到 View 内建路径时若不夹，
  // TabLayout 首帧居中 offset=-192 会污染 mScrollX，导致命中/渲染错位。
  if (GuestViewIsA(self, "Landroid/widget/HorizontalScrollView;")) {
    sx = std::clamp(sx, 0, GuestScrollMax(self, true));
    sy = std::clamp(sy, 0, GuestScrollMax(self, false));
  } else if (GuestViewIsA(self, "Landroid/widget/ScrollView;")) {
    sy = std::clamp(sy, 0, GuestScrollMax(self, false));
  }
  if (VField *x = FindInstanceField(self->klass, "mScrollX")) {
    SetIField(self, x->offset, sx);
  }
  if (VField *y = FindInstanceField(self->klass, "mScrollY")) {
    SetIField(self, y->offset, sy);
  }
  // AOSP scrollTo invalidates the view and requests drawing on the next frame.
  MarkLayoutRequestedChain(state, self);
  RequestGuestLayout(state);
  return Value{};
}

Value ViewScrollBy(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  *ok = true;
  if (n < 2)
    return Value{};
  int32_t x = 0;
  int32_t y = 0;
  if (VField *xf = FindInstanceField(self->klass, "mScrollX")) {
    x = GetIField(self, xf->offset);
  }
  if (VField *yf = FindInstanceField(self->klass, "mScrollY")) {
    y = GetIField(self, yf->offset);
  }
  Value target[2];
  target[0].i = x + args[0].i;
  target[1].i = y + args[1].i;
  return ViewScrollTo(state, self, target, 2, ok);
}

Value ViewOverScrollBy(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  *ok = true;
  if (self == nullptr || n < 9)
    return Value{};
  const int32_t raw_x = args[2].i + args[0].i;
  const int32_t raw_y = args[3].i + args[1].i;
  int32_t next_x = raw_x;
  int32_t next_y = raw_y;
  bool clamped_x = false;
  bool clamped_y = false;
  if (args[4].i > 0) {
    next_x = std::clamp(raw_x, -args[6].i, args[4].i + args[6].i);
    clamped_x = next_x != raw_x;
  }
  if (args[5].i > 0) {
    next_y = std::clamp(raw_y, -args[7].i, args[5].i + args[7].i);
    clamped_y = next_y != raw_y;
  }
  Value over[4] = {};
  over[0].i = next_x;
  over[1].i = next_y;
  over[2].i = clamped_x ? 1 : 0;
  over[3].i = clamped_y ? 1 : 0;
  if (!CallVirtual(state, self, "onOverScrolled", {"I", "I", "Z", "Z"}, "V",
                   over, 4, nullptr) &&
      state.HasPendingException()) {
    state.ClearException();
  }
  if (clamped_x || clamped_y) {
    state.guest.input.view_overscroll[self] = {clamped_x ? next_x : 0,
                                         clamped_y ? next_y : 0};
  } else {
    state.guest.input.view_overscroll.erase(self);
  }
  MarkLayoutRequestedChain(state, self);
  RequestGuestLayout(state);
  Value result{};
  result.i = clamped_x || clamped_y ? 1 : 0;
  return result;
}

Value ViewRequestLayout(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  // AOSP：标记树脏 -> 下一帧 traversal（异步 UI 的驱动面，不能是空实现）。
  // 已挂起时若该视图链已登记则跳过重复集合写入。
  if (!state.guest.view.layout_requested.load(std::memory_order_acquire) ||
      !IsLayoutRequestedView(state, self)) {
    MarkLayoutRequestedChain(state, self);
  }
  RequestGuestLayout(state);
  return Value{};
}

Value ViewIsLayoutRequested(VMState &state, VObject *self, const Value *args,
                            size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = IsLayoutRequestedView(state, self) ? 1 : 0;
  return r;
}

Value ViewInvalidate(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  // AOSP View.invalidate 只调度绘制（performDraw），不触发 measure/layout。
  RequestGuestDraw(state);
  // AOSP View.invalidateInternal：把该 View 的显示列表标脏，下一帧只重录它
  // （而不是整棵视图树的 draw）。
  if (self != nullptr) {
    std::lock_guard<std::mutex> lock(state.guest.render.draw_capture_mu);
    state.guest.render.draw_capture_dirty.insert(self);
  }
  return Value{};
}

// ---- 点击回灌缝（viewId -> guest listener 注入；framework/input/ui_bridge_input.h
// 契约）---- 登记表（view -> listener）随 VM 会话存活；RegisterRenderPipeline
// 每 VM 引导 清表（防跨会话悬挂）。list entry 的 listener 可空（NoteGuestView
// 只登记视图）。

using ClickEntry = nestvm::runtime::ClickEntry;

std::unordered_map<VObject *, ClickEntry> &ClickRegistry(VMState &state) {
  return state.guest.view.click_entries;
}

// 快照 walk 代号：每次 BuildSnapshotFromGuest 递增。登记表条目记录最近一次
// 被 walk 到的代号；派发只接受 seen_gen == 当前代号（从树里移除的旧视图
// 不再派发，避免把点击注入已被回收的监听器）。
uint64_t &ClickGen(VMState &state) { return state.guest.view.click_generation; }

ClickEntry *FindClickEntry(VMState &state, VObject *view) {
  auto &reg = ClickRegistry(state);
  auto it = reg.find(view);
  return it != reg.end() ? &it->second : nullptr;
}

// guest lib View.setOnClickListener 只把监听器写进 Java 字段
// mOnClickListener，从不登记 C++ 登记表。此前这里只查登记表，于是凡是代码里
// setOnClickListener 的控件，宿主语义派发一律判成"无监听器"：实测点弹窗的
// Dismiss 得到 "dispatched objectId=... listener=0"，onClick 从不执行、弹窗
// 永不关闭。字段回落与 AOSP 语义一致（View.performClick 读的就是这个字段）。
static VObject *ListenerFieldOf(VObject *view, const char *name) {
  if (view == nullptr || view->klass == nullptr) return nullptr;
  VField *f = FindInstanceField(view->klass, name);
  return f != nullptr ? reinterpret_cast<VObject *>(GetRefField(view, f->offset))
                      : nullptr;
}

VObject *FindClickListener(VMState &state, VObject *view) {
  ClickEntry *e = FindClickEntry(state, view);
  if (e != nullptr && e->listener != nullptr) return e->listener;
  return ListenerFieldOf(view, "mOnClickListener");
}

VObject *FindLongClickListener(VMState &state, VObject *view) {
  ClickEntry *e = FindClickEntry(state, view);
  if (e != nullptr && e->long_listener != nullptr) return e->long_listener;
  return ListenerFieldOf(view, "mOnLongClickListener");
}

// ---- 窗口类弹层（PopupMenu / PopupWindow）----
//
// guest lib PopupMenu.show() / PopupWindow.show*() 经 VmLayoutHost intrinsic
// 落到这里：
//   - PopupMenu：入宿主弹层队列（hostbridge/popup_bridge.cc），宿主 PopupMenuBridge
//     用真 android.widget.PopupMenu 出画（原生动画/阴影/外点关闭），点击经
//     nativeDispatchPopupEvent(token,0,index) 回灌；
//   - PopupWindow：内容树登记为叠加窗口根（framework/intrinsics/framework_dialog.cc kind=1，
//     (x,y) 锚定、无 dim），快照带 kPropWindowPopupToken，宿主物化浮层卡片，
//     外点关闭经 nativeDispatchPopupEvent(token,1,0) 回灌。
// token -> guest 弹层对象映射在本 TU（宿主只回传 token，不触 guest 堆）。

using PopupRef = nestvm::runtime::PopupRef;

std::vector<PopupRef> &PopupRegistry(VMState &state) {
  return state.guest.view.popup_refs;
}

uint32_t RegisterPopup(VMState &state, VObject *popup, VObject *anchor) {
  if (popup == nullptr)
    return 0;
  auto &reg = PopupRegistry(state);
  for (auto &e : reg) {
    if (e.popup == popup) {
      e.anchor = anchor;
      return e.token;
    }
  }
  PopupRef ref;
  ref.token = state.guest.view.next_popup_token++;
  if (ref.token == 0)
    ref.token = state.guest.view.next_popup_token++;
  ref.popup = popup;
  ref.anchor = anchor;
  reg.push_back(ref);
  return ref.token;
}

uint32_t PopupTokenOf(VMState &state, VObject *popup) {
  if (popup == nullptr)
    return 0;
  for (auto &e : PopupRegistry(state)) {
    if (e.popup == popup)
      return e.token;
  }
  return 0;
}

VObject *FindPopupByToken(VMState &state, uint32_t token) {
  if (token == 0)
    return nullptr;
  for (auto &e : PopupRegistry(state)) {
    if (e.token == token)
      return e.popup;
  }
  return nullptr;
}

void UnregisterPopup(VMState &state, VObject *popup) {
  auto &reg = PopupRegistry(state);
  for (auto it = reg.begin(); it != reg.end(); ++it) {
    if (it->popup == popup) {
      reg.erase(it);
      return;
    }
  }
}

std::string PopupUtf16ToUtf8(const uint16_t *chars, int32_t len) {
  std::string out;
  if (chars == nullptr || len <= 0)
    return out;
  out.reserve(static_cast<size_t>(len));
  for (int32_t i = 0; i < len; i++) {
    uint32_t cp = chars[i];
    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < len && chars[i + 1] >= 0xDC00 &&
        chars[i + 1] <= 0xDFFF) {
      cp = 0x10000u + ((cp - 0xD800u) << 10) + (chars[i + 1] - 0xDC00u);
      i++;
    } else if (cp >= 0xD800 && cp <= 0xDFFF) {
      cp = '?';
    }
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

// String[] -> '\n' 连接（宿主弹层桥的菜单标题线格式）。
std::string PopupJoinTitles(VArray *array) {
  std::string joined;
  if (array == nullptr)
    return joined;
  for (int32_t i = 0; i < array->length; i++) {
    ObjHeader *sref = GetArrRef(array, i);
    if (i > 0)
      joined.push_back('\n');
    if (sref != nullptr && sref->klass != nullptr &&
        sref->klass->descriptor == "Ljava/lang/String;") {
      VString *s = reinterpret_cast<VString *>(sref);
      joined += PopupUtf16ToUtf8(s->chars(), s->length);
    }
  }
  return joined;
}

// VmLayoutHost.showPopupMenu(Object popup, View anchor, String[] titles)
Value VmPopupShowMenu(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)self;
  *ok = true;
  if (n < 3 || args[0].ref == nullptr)
    return Value{};
  VObject *popup = reinterpret_cast<VObject *>(args[0].ref);
  VObject *anchor = args[1].ref != nullptr
                        ? reinterpret_cast<VObject *>(args[1].ref)
                        : nullptr;
  int32_t anchor_id = 0;
  if (anchor != nullptr && anchor->klass != nullptr) {
    VField *f = FindInstanceField(anchor->klass, "mId");
    if (f != nullptr)
      anchor_id = GetIField(anchor, f->offset);
  }
  HostPopupRequest req;
  req.kind = 0;
  req.anchor_view_id = anchor_id;
  req.token = RegisterPopup(state, popup, anchor);
  if (args[2].ref != nullptr) {
    req.titles = PopupJoinTitles(reinterpret_cast<VArray *>(args[2].ref));
  }
  PushHostPopupRequest(std::move(req));
  return Value{};
}

// VmLayoutHost.dismissPopupMenu(Object popup)
Value VmPopupDismissMenu(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr)
    return Value{};
  VObject *popup = reinterpret_cast<VObject *>(args[0].ref);
  uint32_t token = PopupTokenOf(state, popup);
  if (token != 0) {
    HostPopupRequest req;
    req.kind = 1;
    req.token = token;
    PushHostPopupRequest(std::move(req));
  }
  UnregisterPopup(state, popup);
  return Value{};
}

// VmLayoutHost.showPopupWindow(Object popup, View content, int x, int y,
//                              int width, int height)
Value VmPopupShowWindow(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)self;
  *ok = true;
  if (n < 6 || args[0].ref == nullptr || args[1].ref == nullptr)
    return Value{};
  VObject *popup = reinterpret_cast<VObject *>(args[0].ref);
  VObject *content = reinterpret_cast<VObject *>(args[1].ref);
  uint32_t token = RegisterPopup(state, popup, nullptr);
  ShowPopupWindow(state, popup, content, static_cast<int32_t>(args[2].i),
                  static_cast<int32_t>(args[3].i),
                  static_cast<int32_t>(args[4].i),
                  static_cast<int32_t>(args[5].i), token);
  return Value{};
}

// VmLayoutHost.dismissPopupWindow(Object popup)
Value VmPopupDismissWindow(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr)
    return Value{};
  VObject *popup = reinterpret_cast<VObject *>(args[0].ref);
  DismissPopupWindow(state, popup);
  UnregisterPopup(state, popup);
  return Value{};
}

// setOnClickListener(OnClickListener)：桥接缝存储（RegisterRenderPipeline 覆写
// NoOp 登记到此；listener==null 为清除）。
Value ViewSetOnClickListener(VMState &state, VObject *self, const Value *args,
                             size_t n, bool *ok) {
  *ok = true;
  VObject *listener = nullptr;
  if (n >= 1 && args[0].ref != nullptr)
    listener = reinterpret_cast<VObject *>(args[0].ref);
  ClickEntry *e = FindClickEntry(state, self);
  if (e != nullptr) {
    e->listener = listener;
  } else {
    ClickEntry entry;
    entry.view = self;
    entry.listener = listener;
    ClickRegistry(state).emplace(self, entry);
  }
  // AOSP View.setOnClickListener 同步写 Java 字段：View.java 的触摸状态机
  // （dispatchTouchEvent/onTouchEvent -> performClick）直接读 mOnClickListener，
  // 仅写桥接登记表会让 Java 侧 isClickable=false、触摸完全无响应。
  if (self != nullptr && self->klass != nullptr) {
    if (VField *f = FindInstanceField(self->klass, "mOnClickListener")) {
      SetRefField(self, f->offset, reinterpret_cast<ObjHeader *>(listener));
    }
  }
  return Value{};
}

// performClick()：点击语义——桥接层派发登记的 guest listener.onClick(View)
// （docs 设计："监听器派发归桥接层"）；无监听器走 AOSP 常量语义返回 true。
Value ViewPerformClick(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  VObject *listener = FindClickListener(state, self);
  if (listener == nullptr) {
    VField *navigation =
        FindInstanceField(self->klass, "mNavigationClickListener");
    if (navigation != nullptr) {
      listener =
          reinterpret_cast<VObject *>(GetRefField(self, navigation->offset));
    }
  }
  if (listener != nullptr) {
    Value av{};
    av.ref = self;
    if (!CallVirtual(state, listener, "onClick", {"Landroid/view/View;"}, "V",
                     &av, 1, nullptr)) {
      *ok = false;
      return Value{};
    }
  }
  Value r{};
  r.i = 1;
  return r;
}

Value ViewRemoveCallbacks(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 1;
  return r;
}

// setOnLongClickListener(OnLongClickListener)：桥接缝存储（listener==null
// 清除）。
Value ViewSetOnLongClickListener(VMState &state, VObject *self,
                                 const Value *args, size_t n, bool *ok) {
  *ok = true;
  VObject *listener = nullptr;
  if (n >= 1 && args[0].ref != nullptr)
    listener = reinterpret_cast<VObject *>(args[0].ref);
  ClickEntry *e = FindClickEntry(state, self);
  if (e != nullptr) {
    e->long_listener = listener;
  } else {
    ClickEntry entry;
    entry.view = self;
    entry.long_listener = listener;
    ClickRegistry(state).emplace(self, entry);
  }
  if (self != nullptr && self->klass != nullptr) {
    if (VField *f = FindInstanceField(self->klass, "mOnLongClickListener")) {
      SetRefField(self, f->offset, reinterpret_cast<ObjHeader *>(listener));
    }
  }
  return Value{};
}

// performLongClick()：派发登记的 guest OnLongClickListener.onLongClick(View)；
// 无监听器返回 false（AOSP View.performLongClick 常量语义）。
Value ViewPerformLongClick(VMState &state, VObject *self, const Value *args,
                           size_t n, bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  VObject *listener = FindLongClickListener(state, self);
  Value r{};
  if (listener == nullptr)
    return r;
  Value av{};
  av.ref = self;
  if (!CallVirtual(state, listener, "onLongClick", {"Landroid/view/View;"}, "Z",
                   &av, 1, &r)) {
    *ok = false;
    return Value{};
  }
  return r;
}

Value ViewPost(VMState &state, VObject *self, const Value *args, size_t n,
               bool *ok) {
  (void)self;
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;",
                   "post: Runnable == null");
    *ok = false;
    return r;
  }
  // AOSP View.post：未 attach 走 RunQueue（attach 时执行），已 attach 投
  // AttachInfo.mHandler。本 VM 未实现 RunQueue，统一投主线程 Handler——
  // 语义可观察结果一致（UI 线程执行），且不会像旧实现那样静默丢弃。
  bool lok = true;
  Value looper = VmLooperGetMainLooper(state, nullptr, nullptr, 0, &lok);
  if (!lok || looper.ref == nullptr) {
    *ok = false;
    return r;
  }
  bool hok = true;
  Value larg[1] = {};
  larg[0].ref = looper.ref;
  VObject *handler = NewLibObject(state, "Landroid/os/Handler;",
                                  {"Landroid/os/Looper;"}, larg, 1, &hok);
  if (handler == nullptr) {
    *ok = false;
    return r;
  }
  if (n >= 2) {
    if (!CallVirtual(state, handler, "postDelayed",
                     {"Ljava/lang/Runnable;", "J"}, "Z", args, 2, &r)) {
      *ok = false;
    }
  } else if (!CallVirtual(state, handler, "post", {"Ljava/lang/Runnable;"}, "Z",
                          args, 1, &r)) {
    *ok = false;
  }
  return r;
}

// animate()：返回绑定 self 的 lib ViewPropertyAnimator（链式 setter 即时落值；
// VM 无帧泵，动画按"立即到达终态"近似）。
Value ViewAnimate(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  bool tok = true;
  Value self_arg{};
  self_arg.ref = self;
  VObject *anim = NewLibObject(state, "Landroid/view/ViewPropertyAnimator;",
                               {"Landroid/view/View;"}, &self_arg, 1, &tok);
  if (!tok) {
    *ok = false;
    return Value{};
  }
  r.ref = anim;
  return r;
}

// findViewById(int)：本 View 及子树（mChildren 递归）按 mId 匹配。
Value ViewFindViewById(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  *ok = true;
  Value r{};
  if (n < 1)
    return r;
  int32_t target = args[0].i;
#if defined(__ANDROID__)
  if (target == 0x01020002) {
    std::vector<VObject *> st;
    st.push_back(self);
    while (!st.empty()) {
      VObject *cur = st.back();
      st.pop_back();
      if (cur == nullptr)
        continue;
      int32_t idv = 0;
      if (VField *f = FindInstanceField(cur->klass, "mId"))
        idv = GetIField(cur, f->offset);
      NESTVM_VERBOSE_LOGI("NestVmFind", "  node %s id=0x%08x",
                          cur->klass->descriptor.c_str(), idv);
      if (VField *ch = FindInstanceField(cur->klass, "mChildren")) {
        VArray *arr = reinterpret_cast<VArray *>(GetRefField(cur, ch->offset));
        if (arr != nullptr) {
          for (int32_t i = 0; i < arr->length; i++) {
            st.push_back(reinterpret_cast<VObject *>(GetArrRef(arr, i)));
          }
        }
      }
    }
  }
#endif
  std::vector<VObject *> stack;
  stack.push_back(self);
  while (!stack.empty()) {
    VObject *cur = stack.back();
    stack.pop_back();
    if (cur == nullptr)
      continue;
    // 侧表/子树里可能出现已回收对象（裸指针悬空）：解引用 klass 前先验堆起点，
    // 否则 klass 读到复用内存脏值（实证 klass=0x1 → FindInstanceField SEGV）。
    if (state.heap == nullptr || !state.heap->IsHeapStart(cur) ||
        cur->klass == nullptr) {
#if defined(__ANDROID__)
      NESTVM_VERBOSE_LOGI("NestVmFind",
                          "BAD node cur=%p on %s target=0x%08x",
                          static_cast<void *>(cur),
                          self != nullptr && self->klass != nullptr
                              ? self->klass->descriptor.c_str()
                              : "?",
                          target);
#endif
      continue;
    }
    VField *id_f = FindInstanceField(cur->klass, "mId");
    if (id_f != nullptr && target != -1 &&
        GetIField(cur, id_f->offset) == target) {
      r.ref = cur;
#if defined(__ANDROID__)
      if (target == 0x01020002) {
        NESTVM_VERBOSE_LOGI("NestVmFind",
                            "hit 0x01020002 -> %s",
                            cur->klass->descriptor.c_str());
      }
#endif
      return r;
    }
    VField *ch_f = FindInstanceField(cur->klass, "mChildren");
    if (ch_f != nullptr) {
      VArray *arr = reinterpret_cast<VArray *>(GetRefField(cur, ch_f->offset));
      if (arr != nullptr) {
        for (int32_t i = arr->length - 1; i >= 0; i--) {
          ObjHeader *ref = GetArrRef(arr, i);
          if (ref != nullptr)
            stack.push_back(reinterpret_cast<VObject *>(ref));
        }
      }
    }
  }
#if defined(__ANDROID__)
  if (target == 0x01020002) {
    NESTVM_VERBOSE_LOGI("NestVmFind", "miss 0x01020002 on %s",
                        self->klass->descriptor.c_str());
  } else if (target != -1) {
    NESTVM_VERBOSE_LOGI("NestVmFind", "MISS 0x%08x on %s",
                        target, self->klass->descriptor.c_str());
  }
#endif
  return r;
}

// combineMeasuredStates(int,int)：静态合并（AOSP：位或）。
Value ViewCombineMeasuredStates(VMState &state, VObject *self,
                                const Value *args, size_t n, bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  r.i = (n >= 2) ? (args[0].i | args[1].i) : 0;
  return r;
}

// resolveSize(int,int)：静态 MeasureSpec 收敛（AOSP View.resolveSize 同口径）。
Value ViewResolveSize(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2)
    return r;
  int32_t size = args[0].i;
  int32_t spec = args[1].i;
  int32_t spec_mode = spec & ~0x3fffffff;
  int32_t spec_size = spec & 0x3fffffff;
  switch (spec_mode) {
  case 0x40000000: // EXACTLY
    r.i = spec_size;
    break;
  case static_cast<int32_t>(0x80000000u): // AT_MOST
    r.i = size < spec_size ? size : spec_size;
    break;
  default:
    r.i = size;
    break;
  }
  return r;
}

// ---- ViewGroup 长尾面 ----

Value VGSetClipChildren(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1)
    SetViewClipChildren(state, self, args[0].i != 0);
  return Value{};
}

Value VGGetClipChildren(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = GetViewClipChildren(state, self) ? 1 : 0;
  return r;
}

Value VGSetClipToPadding(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1)
    SetViewClipToPadding(state, self, args[0].i != 0);
  return Value{};
}

Value VGGetClipToPadding(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = GetViewClipToPadding(state, self) ? 1 : 0;
  return r;
}

Value VGGetPaddingLeft(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mPaddingLeft");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value VGGetPaddingTop(VMState &state, VObject *self, const Value *args,
                      size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mPaddingTop");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value VGGetPaddingRight(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mPaddingRight");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

Value VGGetPaddingBottom(VMState &state, VObject *self, const Value *args,
                         size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField *f = FindInstanceField(self->klass, "mPaddingBottom");
  if (f != nullptr)
    r.i = GetIField(self, f->offset);
  return r;
}

// removeView(View)：从 mChildren 移除（保留序）。
Value VGRemoveView(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr)
    return Value{};
  VField *f = FindInstanceField(self->klass, "mChildren");
  if (f == nullptr)
    return Value{};
  VArray *old = reinterpret_cast<VArray *>(GetRefField(self, f->offset));
  if (old == nullptr)
    return Value{};
  int32_t count = old->length;
  int32_t idx = -1;
  for (int32_t i = 0; i < count; i++) {
    if (GetArrRef(old, i) == args[0].ref) {
      idx = i;
      break;
    }
  }
  if (idx < 0)
    return Value{};
  // AOSP：移除后 child.mParent = null。
  if (VObject *rc =
          reinterpret_cast<VObject *>(const_cast<ObjHeader *>(args[0].ref))) {
    if (VField *pf = FindInstanceField(rc->klass, "mParent"))
      SetRefField(rc, pf->offset, nullptr);
  }
  VClass *view_cls = state.linker->FindClass("Landroid/view/View;");
  VClass *arr_cls =
      view_cls != nullptr ? state.linker->FindArrayClass(view_cls) : nullptr;
  VArray *arr = arr_cls != nullptr
                    ? state.linker->AllocArray(arr_cls, count - 1)
                    : nullptr;
  if (arr == nullptr)
    return Value{};
  for (int32_t i = 0, j = 0; i < count; i++) {
    if (i != idx)
      SetArrRef(arr, j++, GetArrRef(old, i));
  }
  SetRefField(self, f->offset, reinterpret_cast<ObjHeader *>(arr));
  SyncVGChildrenCount(self, count - 1);
  return Value{};
}

// getChildMeasureSpec(int,int,int)：静态（AOSP 同口径）。
Value VGGetChildMeasureSpec(VMState &state, VObject *self, const Value *args,
                            size_t n, bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 3)
    return r;
  int32_t spec = args[0].i;
  int32_t padding = args[1].i;
  int32_t child_dim = args[2].i;
  int32_t spec_mode = spec & ~0x3fffffff;
  int32_t spec_size = spec & 0x3fffffff;
  int32_t size = spec_size - padding;
  if (size < 0)
    size = 0;
  if (child_dim >= 0) {
    r.i = (child_dim & 0x3fffffff) | 0x40000000; // EXACTLY
    return r;
  }
  if (spec_mode == 0) {
    // AOSP：父 UNSPECIFIED 时子 MATCH_PARENT/WRAP_CONTENT 均为 UNSPECIFIED(0)
    r.i = 0;
    return r;
  }
  if (child_dim == -1) {
    r.i = size | 0x40000000; // MATCH_PARENT -> EXACTLY(剩余)
    return r;
  }
  r.i =
      size | static_cast<int32_t>(0x80000000u); // WRAP_CONTENT -> AT_MOST(剩余)
  return r;
}

// measureChild(View,int,int)：AOSP ViewGroup.measureChild（无 margin 版）。
Value VGMeasureChild(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  *ok = true;
  if (n < 3 || args[0].ref == nullptr)
    return Value{};
  VObject *child = reinterpret_cast<VObject *>(args[0].ref);
  int32_t pad_h = 0;
  int32_t pad_v = 0;
  VField *f = FindInstanceField(self->klass, "mPaddingLeft");
  if (f != nullptr)
    pad_h += GetIField(self, f->offset);
  f = FindInstanceField(self->klass, "mPaddingRight");
  if (f != nullptr)
    pad_h += GetIField(self, f->offset);
  f = FindInstanceField(self->klass, "mPaddingTop");
  if (f != nullptr)
    pad_v += GetIField(self, f->offset);
  f = FindInstanceField(self->klass, "mPaddingBottom");
  if (f != nullptr)
    pad_v += GetIField(self, f->offset);
  int32_t lw = -1;
  int32_t lh = -1;
  VField *lp_f = FindInstanceField(child->klass, "mLayoutParams");
  if (lp_f != nullptr) {
    VObject *lp = reinterpret_cast<VObject *>(GetRefField(child, lp_f->offset));
    if (lp != nullptr) {
      VField *wf = FindInstanceField(lp->klass, "width");
      VField *hf = FindInstanceField(lp->klass, "height");
      if (wf != nullptr)
        lw = GetIField(lp, wf->offset);
      if (hf != nullptr)
        lh = GetIField(lp, hf->offset);
    }
  }
  Value ms_args[3];
  ms_args[0].i = args[1].i;
  ms_args[1].i = pad_h;
  ms_args[2].i = lw;
  Value cw{};
  {
    Value a3[3] = {ms_args[0], ms_args[1], ms_args[2]};
    bool tok = true;
    cw = VGGetChildMeasureSpec(state, nullptr, a3, 3, &tok);
    if (!tok) {
      *ok = false;
      return Value{};
    }
  }
  ms_args[0].i = args[2].i;
  ms_args[1].i = pad_v;
  ms_args[2].i = lh;
  Value ch{};
  {
    Value a3[3] = {ms_args[0], ms_args[1], ms_args[2]};
    bool tok = true;
    ch = VGGetChildMeasureSpec(state, nullptr, a3, 3, &tok);
    if (!tok) {
      *ok = false;
      return Value{};
    }
  }
  Value call[2];
  call[0] = cw;
  call[1] = ch;
  if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", call, 2,
                   nullptr)) {
    *ok = false;
  }
  return Value{};
}

// ---- android.view.View$MeasureSpec（内建内嵌类）----

Value MSMakeMeasureSpec(VMState &state, VObject *self, const Value *args,
                        size_t n, bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n >= 2) {
    r.i = (args[0].i & 0x3fffffff) | args[1].i;
  }
  return r;
}

Value MSGetMode(VMState &state, VObject *self, const Value *args, size_t n,
                bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n >= 1)
    r.i = args[0].i & ~0x3fffffff;
  return r;
}

Value MSGetSize(VMState &state, VObject *self, const Value *args, size_t n,
                bool *ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n >= 1)
    r.i = args[0].i & 0x3fffffff;
  return r;
}

// ---- ViewGroup$LayoutParams / $MarginLayoutParams / LinearLayout$LayoutParams
// ----

Value LPInit(VMState &state, VObject *self, const Value *args, size_t n,
             bool *ok) {
  (void)state;
  *ok = true;
  // 字段零初始化由分配点负责；构造器不得清整实例区（见 ViewInit 注记）。
  if (n >= 2) {
    VField *wf = FindInstanceField(self->klass, "width");
    VField *hf = FindInstanceField(self->klass, "height");
    if (wf != nullptr)
      SetIField(self, wf->offset, args[0].i);
    if (hf != nullptr)
      SetIField(self, hf->offset, args[1].i);
  }
  if (n >= 3) {
    // LinearLayout.LayoutParams(width, height, weight)。漏存 weight 会让
    // 0dp+weight=1 的主内容区永久保持 0 宽/0 高。
    if (VField *wf = FindInstanceField(self->klass, "weight")) {
      SetFField(self, wf->offset, args[2].f);
    }
  }
  return Value{};
}

Value LPInitAttrs(VMState &state, VObject *self, const Value *args, size_t n,
                  bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  // 字段零初始化由分配点负责；构造器不得清整实例区（见 ViewInit 注记）。
  VField *wf = FindInstanceField(self->klass, "width");
  VField *hf = FindInstanceField(self->klass, "height");
  if (wf != nullptr)
    SetIField(self, wf->offset, -2); // WRAP_CONTENT
  if (hf != nullptr)
    SetIField(self, hf->offset, -2);
  return Value{};
}

Value LPSetMargins(VMState &state, VObject *self, const Value *args, size_t n,
                   bool *ok) {
  (void)state;
  *ok = true;
  if (n < 4)
    return Value{};
  static const char *kNames[4] = {"leftMargin", "topMargin", "rightMargin",
                                  "bottomMargin"};
  for (size_t i = 0; i < 4; i++) {
    if (VField *f = FindInstanceField(self->klass, kNames[i])) {
      SetIField(self, f->offset, args[i].i);
    }
  }
  return Value{};
}

Value LPSetMarginStart(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    if (VField *f = FindInstanceField(self->klass, "leftMargin")) {
      SetIField(self, f->offset, args[0].i);
    }
  }
  return Value{};
}

Value LPSetMarginEnd(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    if (VField *f = FindInstanceField(self->klass, "rightMargin")) {
      SetIField(self, f->offset, args[0].i);
    }
  }
  return Value{};
}

Value LPGetMarginStart(VMState &state, VObject *self, const Value *args,
                       size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (VField *f = FindInstanceField(self->klass, "leftMargin")) {
    r.i = GetIField(self, f->offset);
  }
  return r;
}

Value LPGetMarginEnd(VMState &state, VObject *self, const Value *args, size_t n,
                     bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (VField *f = FindInstanceField(self->klass, "rightMargin")) {
    r.i = GetIField(self, f->offset);
  }
  return r;
}

Value ViewSetFitsSystemWindows(VMState &state, VObject *self, const Value *args,
                               size_t n, bool *ok) {
  (void)state;
  *ok = true;
  if (n >= 1)
    SetViewFitsSystemWindows(state, self, args[0].i != 0);
  return Value{};
}

Value ViewGetFitsSystemWindows(VMState &state, VObject *self, const Value *args,
                               size_t n, bool *ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.i = GetViewFitsSystemWindows(state, self) ? 1 : 0;
  return result;
}

Value ViewSetOnApplyWindowInsetsListener(VMState &state, VObject *self,
                                         const Value *args, size_t n,
                                         bool *ok) {
  *ok = true;
  VObject *listener =
      n >= 1 ? reinterpret_cast<VObject *>(args[0].ref) : nullptr;
  SetViewOnApplyWindowInsetsListener(state, self, listener);
  if (listener != nullptr && state.heap != nullptr)
    state.heap->Pin(listener);
  return Value{};
}

Value ViewGetRootWindowInsets(VMState &state, VObject *self, const Value *args,
                              size_t n, bool *ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  VClass *klass = state.linker != nullptr
                      ? state.linker->FindClass("Landroid/view/WindowInsets;")
                      : nullptr;
  if (klass == nullptr || !state.linker->InitializeClass(klass, &state)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmInsets",
                        "WindowInsets class unavailable");
#endif
    state.ClearException();
    return result;
  }
  VObject *insets = state.linker->AllocObject(klass);
  if (insets == nullptr)
    return result;
  VMethod ctor_probe;
  ctor_probe.name = "<init>";
  ctor_probe.return_type = "V";
  VMethod *ctor = klass->FindInterfaceImpl(&ctor_probe);
  if (ctor == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmInsets",
                        "WindowInsets ctor unavailable");
#endif
    return result;
  }
  Value call[1] = {};
  call[0].ref = reinterpret_cast<ObjHeader *>(insets);
  Value ignored{};
  if (!InvokeMethod(state, ctor, call, 1, &ignored)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "NestVmInsets",
                        "WindowInsets ctor failed");
#endif
    state.ClearException();
    return result;
  }
  // 把宿主系统栏 inset 写入 guest WindowInsets 的 left/top/right/bottom 字段
  // （AOSP 紧凑实现字段名；直装 APP 用它计算搜索栏状态栏 padding）。
  const struct {
    const char *field;
    const char *metric;
  } inset_fields[] = {
      {"left", "window.insetsLeft"},
      {"top", "window.insetsTop"},
      {"right", "window.insetsRight"},
      {"bottom", "window.insetsBottom"},
      {"sysGestureLeft", "window.systemGestureLeft"},
      {"sysGestureTop", "window.systemGestureTop"},
      {"sysGestureRight", "window.systemGestureRight"},
      {"sysGestureBottom", "window.systemGestureBottom"},
      {"mandatoryLeft", "window.mandatoryGestureLeft"},
      {"mandatoryTop", "window.mandatoryGestureTop"},
      {"mandatoryRight", "window.mandatoryGestureRight"},
      {"mandatoryBottom", "window.mandatoryGestureBottom"},
      {"tappableLeft", "window.tappableElementLeft"},
      {"tappableTop", "window.tappableElementTop"},
      {"tappableRight", "window.tappableElementRight"},
      {"tappableBottom", "window.tappableElementBottom"},
      {"stableLeft", "window.stableLeft"},
      {"stableTop", "window.stableTop"},
      {"stableRight", "window.stableRight"},
      {"stableBottom", "window.stableBottom"},
      {"statusBarVisible", "window.statusBarVisible"},
      {"navigationBarVisible", "window.navigationBarVisible"},
  };
  for (const auto &entry : inset_fields) {
    if (VField *f = FindInstanceField(klass, entry.field)) {
      std::string raw;
      int32_t value = 0;
      if (nestvm::hostbridge::GetHostValue(entry.metric, &raw) && !raw.empty()) {
        value = static_cast<int32_t>(std::strtol(raw.c_str(), nullptr, 10));
        if (value < 0) value = 0;
      }
      SetIField(insets, f->offset, value);
    }
  }
  result.ref = reinterpret_cast<ObjHeader *>(insets);
  return result;
}

static VObject *ResolveViewInsetsListener(VMState &state, VObject *view) {
  if (view == nullptr) return nullptr;
  if (VField *field = FindInstanceField(view->klass,
                                        "mApplyWindowInsetsListener")) {
    VObject *listener = reinterpret_cast<VObject *>(
        GetRefField(view, field->offset));
    if (listener != nullptr) return listener;
  }
  auto found = state.guest.view.view_insets_listener.find(view);
  if (found != state.guest.view.view_insets_listener.end()) {
    return found->second;
  }
  return nullptr;
}

static void LogInsetsDispatchFailure(VMState &state, const char *prefix) {
#if defined(__ANDROID__)
  std::string exception = "unknown";
  if (state.pending_exception != nullptr &&
      state.pending_exception->klass != nullptr) {
    exception = state.pending_exception->klass->descriptor;
    for (VClass *k = state.pending_exception->klass; k != nullptr;
         k = k->super_class) {
      for (const VField &field : k->instance_fields) {
        if (field.name != "detailMessage") continue;
        VString *message = reinterpret_cast<VString *>(
            GetRefField(reinterpret_cast<VObject *>(state.pending_exception.get()),
                        field.offset));
        if (message != nullptr) {
          exception += ": ";
          exception += message->ToModifiedUtf8();
        }
        break;
      }
    }
  }
  __android_log_print(ANDROID_LOG_WARN, "NestVmInsets", "%s %s", prefix,
                      exception.c_str());
#else
  (void)state;
  (void)prefix;
#endif
}

Value ViewRequestApplyInsets(VMState &state, VObject *self, const Value *args,
                             size_t n, bool *ok) {
  (void)args;
  (void)n;
  *ok = true;
  VObject *listener = ResolveViewInsetsListener(state, self);
  if (listener == nullptr) {
    return Value{};
  }
  Value insets = ViewGetRootWindowInsets(state, self, nullptr, 0, ok);
  if (!*ok || insets.ref == nullptr) {
    state.ClearException();
    *ok = true;
    return Value{};
  }
  Value call[2] = {};
  call[0].ref = reinterpret_cast<ObjHeader *>(self);
  call[1] = insets;
  Value result{};
  if (!CallVirtual(state, listener, "onApplyWindowInsets",
                   {"Landroid/view/View;", "Landroid/view/WindowInsets;"},
                   "Landroid/view/WindowInsets;", call, 2, &result)) {
    LogInsetsDispatchFailure(state, "listener dispatch failed:");
    state.ClearException();
  }
  return result;
}

// AOSP ViewRootImpl dispatchApplyInsets：窗口 attach 后从根 View 向子树派发
// 根窗口 insets。ViewGroup 覆写会继续遍历子节点，根节点 listener 正常收到
// 与直装一致的窗口 inset。
void DispatchViewWindowInsets(VMState &state, VObject *root) {
  if (root == nullptr) return;
  bool ok = true;
  Value insets = ViewGetRootWindowInsets(state, root, nullptr, 0, &ok);
  if (!ok || insets.ref == nullptr) {
    state.ClearException();
    return;
  }
  Value call[1] = {insets};
  Value result{};
  if (!CallVirtual(state, root, "dispatchApplyWindowInsets",
                   {"Landroid/view/WindowInsets;"},
                   "Landroid/view/WindowInsets;", call, 1, &result)) {
    LogInsetsDispatchFailure(state, "root dispatch failed:");
    state.ClearException();
  }
}

// View.getWindowInsetsController()（API 30）：androidx
// WindowInsetsControllerCompat Impl30 直接 .show()——恒非 null（每次新 no-op
// 控制器）。
Value ViewGetWindowInsetsController(VMState &state, VObject *self,
                                    const Value *args, size_t n, bool *ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VClass *k =
      state.linker != nullptr
          ? state.linker->FindClass("Landroid/view/WindowInsetsControllerImpl;")
          : nullptr;
  if (k == nullptr)
    return r;
  r.ref = reinterpret_cast<ObjHeader *>(state.linker->AllocObject(k));
  return r;
}

Value VGGenerateLayoutParams(VMState &state, VObject *self, const Value *args,
                             size_t n, bool *ok) {
  *ok = true;
  Value r{};
  if (self == nullptr || self->klass == nullptr)
    return r;
  // LP 类：沿类链找最近存在的「容器类$LayoutParams」（TabView 等无自有 LP
  // 的子类回落到 LinearLayout$LayoutParams——直落 ViewGroup$LayoutParams 会丢
  // Margin 面，guest (MarginLayoutParams) 强转 CCE（TabLayout$TabView
  // 实证））。
  VClass *lp = nullptr;
  for (VClass *k = self->klass; k != nullptr && lp == nullptr;
       k = k->super_class) {
    const std::string &kd = k->descriptor;
    if (kd.empty() || kd.back() != ';')
      continue;
    lp =
        state.linker->FindClass(kd.substr(0, kd.size() - 1) + "$LayoutParams;");
  }
  if (lp == nullptr)
    lp = state.linker->FindClass("Landroid/view/ViewGroup$LayoutParams;");
  if (lp == nullptr)
    return r;
  VObject *o = state.linker->AllocObject(lp);
  if (o == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "generateLayoutParams");
    *ok = false;
    return r;
  }
  bool copied = false;
  for (size_t i = 0; i < n; i++) {
    if (args[i].ref == nullptr)
      continue;
    VObject *src = reinterpret_cast<VObject *>(args[i].ref);
    static const char *kNames[6] = {"width",     "height",      "leftMargin",
                                    "topMargin", "rightMargin", "bottomMargin"};
    for (const char *name : kNames) {
      VField *mf = FindInstanceField(o->klass, name);
      VField *smf = FindInstanceField(src->klass, name);
      if (mf != nullptr && smf != nullptr) {
        SetIField(o, mf->offset, GetIField(src, smf->offset));
        copied = true;
      }
    }
  }
  if (!copied) {
    // 无参形（generateDefaultLayoutParams）：AOSP 容器默认 WRAP_CONTENT。
    VField *wf = FindInstanceField(o->klass, "width");
    VField *hf = FindInstanceField(o->klass, "height");
    if (wf != nullptr)
      SetIField(o, wf->offset, -2);
    if (hf != nullptr)
      SetIField(o, hf->offset, -2);
  }
  r.ref = o;
  return r;
}

Value VGCheckLayoutParams(VMState &state, VObject *self, const Value *args,
                          size_t n, bool *ok) {
  (void)state;
  *ok = true;
  Value r{};
  if (self == nullptr || self->klass == nullptr || n < 1 ||
      args[0].ref == nullptr) {
    r.i = 0;
    return r;
  }
  // AOSP checkLayoutParams：p 是否为容器的 LP 类型——沿类链找最近的
  // 「容器类$LayoutParams」（与 VGGenerateLayoutParams 同口径），并接受其子类。
  VObject *p = reinterpret_cast<VObject *>(args[0].ref);
  VClass *expected = nullptr;
  for (VClass *k = self->klass; k != nullptr && expected == nullptr;
       k = k->super_class) {
    const std::string &kd = k->descriptor;
    if (kd.empty() || kd.back() != ';')
      continue;
    expected =
        state.linker->FindClass(kd.substr(0, kd.size() - 1) + "$LayoutParams;");
  }
  bool fits = false;
  if (p != nullptr && p->klass != nullptr) {
    if (expected == nullptr) {
      fits = true; // 无约定类型：宽容
    } else {
      for (VClass *c = p->klass; c != nullptr; c = c->super_class) {
        if (c == expected) {
          fits = true;
          break;
        }
      }
    }
  }
  r.i = fits ? 1 : 0;
  return r;
}

Value LPInitCopy(VMState &state, VObject *self, const Value *args, size_t n,
                 bool *ok) {
  (void)state;
  *ok = true;
  // 字段零初始化由分配点负责；构造器不得清整实例区（见 ViewInit 注记）。
  if (n >= 1 && args[0].ref != nullptr) {
    VObject *src = reinterpret_cast<VObject *>(args[0].ref);
    static const char *kNames[6] = {"width",     "height",      "leftMargin",
                                    "topMargin", "rightMargin", "bottomMargin"};
    for (const char *name : kNames) {
      VField *mf = FindInstanceField(self->klass, name);
      VField *smf = FindInstanceField(src->klass, name);
      if (mf != nullptr && smf != nullptr) {
        SetIField(self, mf->offset, GetIField(src, smf->offset));
      }
    }
  }
  return Value{};
}

std::vector<std::string> ProjectGuestSpinnerItems(VMState &state, VObject *view,
                                                  int32_t *selected_position) {
  if (selected_position != nullptr)
    *selected_position = -1;
  if (view == nullptr || selected_position == nullptr)
    return {};
  if (VField *selected = FindInstanceField(view->klass, "mSelectedPosition")) {
    *selected_position = GetIField(view, selected->offset);
  }
  VField *adapter_field = FindInstanceField(view->klass, "mAdapter");
  VObject *adapter = adapter_field != nullptr
                         ? reinterpret_cast<VObject *>(
                               GetRefField(view, adapter_field->offset))
                         : nullptr;
  if (adapter == nullptr)
    return {};

  Value count{};
  if (!CallVirtual(state, adapter, "getCount", {}, "I", nullptr, 0, &count) ||
      state.HasPendingException()) {
    state.ClearException();
    return {};
  }
  int32_t item_count = std::max(0, std::min(count.i, 200));
  std::vector<std::string> labels;
  labels.reserve(static_cast<size_t>(item_count));
  for (int32_t i = 0; i < item_count; i++) {
    Value index{};
    index.i = i;
    Value item{};
    if (!CallVirtual(state, adapter, "getItem", {"I"}, "Ljava/lang/Object;",
                     &index, 1, &item) ||
        state.HasPendingException()) {
      state.ClearException();
      break;
    }
    VObject *value = reinterpret_cast<VObject *>(item.ref);
    VString *text = nullptr;
    if (value != nullptr && value->klass->descriptor != "Ljava/lang/String;") {
      Value rendered{};
      if (CallVirtual(state, value, "toString", {}, "Ljava/lang/String;",
                      nullptr, 0, &rendered) &&
          !state.HasPendingException()) {
        text = reinterpret_cast<VString *>(rendered.ref);
      } else {
        state.ClearException();
      }
    } else {
      text = reinterpret_cast<VString *>(value);
    }
    labels.push_back(text != nullptr ? text->ToModifiedUtf8() : "");
  }
  return labels;
}

} // namespace nestvm::runtime

// ---- 点击回灌通路（framework/input/ui_bridge_input.h 实现体）----
// host 点击 -> viewId -> guest listener 注入 -> onClick(View) 派发。
// 注：登记表在本 TU 的匿名段（nestvm::runtime 之上）；活会话才触 guest 堆。
