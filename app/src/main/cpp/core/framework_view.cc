// android.view.View/ViewGroup + TextView + android.util.Log 面。
// 纯移动自 core/framework_builtins.cc（零行为变更；注册仍在 registrar）。

#include "core/framework_builtins.h"

#include <unistd.h>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <dirent.h>
#include <sys/stat.h>

#if defined(__ANDROID__)
#include <android/log.h>
#endif

#include <atomic>
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/class_linker.h"
#include "core/builtins.h"
#include "core/exception.h"
#include "core/gc.h"
#include "core/intrinsic.h"
#include "core/interpreter.h"
#include "core/framework_builtins_internal.h"
#include "core/builtins_internal.h"
#include "core/framework_dialog.h"
#include "core/popup_bridge.h"

// 点击回灌缝契约（bridge/ui_bridge_input.h）：viewId -> guest listener 注入。
// 实现体在本 TU 尾部（dexvm::bridge 段）；登记表随 VM 会话存活。
#include "bridge/ui_bridge_input.h"

namespace dexvm::runtime {

// 文本观察者通知（实现见本 TU 的监听登记段）：setText 后派发
// beforeTextChanged/onTextChanged/afterTextChanged（宿主输入回灌与 guest
// 程序化 setText 同口径）。
void NotifyGuestTextWatchers(VMState& state, VObject* view, ObjHeader* text);

// 浮点字段槽读取（8 字节槽；跨 TU 共享面，见 framework_builtins_internal.h）
float GetFField(VObject* o, uint32_t off) {
  uint64_t slot = 0;
  std::memcpy(&slot, o->field_data() + off, sizeof(slot));
  float v = 0;
  std::memcpy(&v, &slot, sizeof(v));
  return v;
}

// ---- android.view.View / TextView ----

Value ViewInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  // 字段零初始化已在分配点完成（Heap::AllocRaw 每次分配 memset 整块）。
  // 不可在此清整实例区：dex（035）允许 <init> 在 invoke-direct super 之前写
  // 字段（合成 this$0 即此形态），super 构造器整块清零会把它冲成 null
  // （知乎 TabLayout$SlidingTabIndicator.<init> 实锤）。
  // AOSP 默认面：mAlpha 默认 1.0f（View.mAlpha 同值；0 会把物化出的宿主
  // View 变全透明）。
  VField* alpha_f = FindInstanceField(self->klass, "mAlpha");
  if (alpha_f != nullptr) SetFField(self, alpha_f->offset, 1.0f);
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mContext");
    if (f != nullptr) SetRefField(self, f->offset, args[0].ref);
  }
  return Value{};
}

namespace {
bool g_window_focused = false;
bool g_view_attached = false;
// View -> lib ViewTreeObserver（监听器登记面；Pin 保活。声明提前：窗口焦点
// 派发也走 observer 面）。
std::map<VObject*, VObject*> g_vto_by_view;
// AOSP View.requestLayout/invalidate：标记树脏，下一次 choreographer 帧
// 重新 measure/layout/draw。会话帧循环按此脏位触发 traversal（异步 UI
// ——ViewPager/RecyclerView adapter 绑定、延迟 addView——全靠它）。
std::atomic<bool> g_layout_requested{false};
// AOSP View.mPrivateFlags & PFLAG_FORCE_LAYOUT 投影：requestLayout/addView 置位、
// layout 清除。ConstraintLayout.updateHierarchy 用子 View.isLayoutRequested()
// 判定是否重建约束（缺此状态位 -> 首测不建 widget -> 子项永不测量，整树按
// empty container 回落到 AT_MOST 满高）。
std::set<VObject*> g_layout_requested_views;

void MarkLayoutRequestedChain(VObject* v) {
  for (int depth = 0; v != nullptr && depth < 64; ++depth) {
    g_layout_requested_views.insert(v);
    VField* pf = FindInstanceField(v->klass, "mParent");
    v = pf != nullptr ? reinterpret_cast<VObject*>(GetRefField(v, pf->offset)) : nullptr;
  }
}

bool IsLayoutRequestedView(VObject* v) {
  return v != nullptr && g_layout_requested_views.count(v) != 0;
}
}  // namespace

void ClearGuestLayoutRequested(VObject* v) {
  if (v != nullptr) g_layout_requested_views.erase(v);
}

void RequestGuestLayout() {
  g_layout_requested.store(true, std::memory_order_relaxed);
}

bool TakeGuestLayoutRequest() {
  return g_layout_requested.exchange(false, std::memory_order_relaxed);
}

void SetGuestWindowFocused(bool focused) {
  g_window_focused = focused;
}

void SetGuestViewAttached(bool attached) {
  g_view_attached = attached;
}

bool GuestViewAttached() {
  return g_view_attached;
}

// AOSP View.dispatchAttachedToWindow/onWindowVisibilityChanged 近似面：
// 父先子后，递归整树；缺省实现（内建 View NoOp）失败不中断。
bool DispatchViewAttached(VMState& state, VObject* view, bool attached) {
  if (view == nullptr) return true;
  Value out{};
  if (!CallVirtual(state, view, attached ? "onAttachedToWindow" : "onDetachedFromWindow", {}, "V",
                   nullptr, 0, &out)) {
    state.ClearException();
  }
  Value vis[1] = {};
  vis[0].i = attached ? 0 : 8;  // VISIBLE / GONE（窗口不可见）
  if (!CallVirtual(state, view, "onWindowVisibilityChanged", {"I"}, "V", vis, 1, &out)) {
    state.ClearException();
  }
  auto observer = g_vto_by_view.find(view);
  if (observer != g_vto_by_view.end() && observer->second != nullptr) {
    Value attach_arg{};
    attach_arg.i = attached ? 1 : 0;
    if (!CallVirtual(state, observer->second, "dispatchOnWindowAttach", {"Z"}, "V",
                     &attach_arg, 1, &out)) {
      state.ClearException();
    }
  }
  VField* f = FindInstanceField(view->klass, "mChildren");
  if (f == nullptr) return true;
  VArray* children = reinterpret_cast<VArray*>(GetRefField(view, f->offset));
  if (children == nullptr) return true;
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader* ref = nullptr;
    std::memcpy(&ref, children->data() + static_cast<size_t>(i) * 8, sizeof(ref));
    if (ref == nullptr) continue;
    DispatchViewAttached(state, reinterpret_cast<VObject*>(ref), attached);
  }
  return true;
}

bool GuestWindowFocused() {
  return g_window_focused;
}

Value ViewHasWindowFocus(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = g_window_focused ? 1 : 0;
  return r;
}

// 递归分发 onWindowFocusChanged（AOSP View.dispatchWindowFocusChanged 近似面：
// 父视图先收、再子视图）。
bool DispatchWindowFocusChanged(VMState& state, VObject* view, bool focused) {
  if (view == nullptr) return true;
  Value args[1] = {};
  args[0].i = focused ? 1 : 0;
  Value out{};
  if (!CallVirtual(state, view, "onWindowFocusChanged", {"Z"}, "V", args, 1, &out)) {
    // 基类缺省实现 = 空转；单个 View 失败不中断整树分发。
    state.ClearException();
  }
  // ViewTreeObserver.OnWindowFocusChangeListener 面（view 级 observer 单例）。
  auto vto_it = g_vto_by_view.find(view);
  if (vto_it != g_vto_by_view.end() && vto_it->second != nullptr) {
    Value obs_out{};
    if (!CallVirtual(state, vto_it->second, "dispatchOnWindowFocusChange", {"Z"}, "V", args, 1,
                     &obs_out)) {
      state.ClearException();
    }
  }
  VField* f = FindInstanceField(view->klass, "mChildren");
  if (f == nullptr) return true;
  VArray* children = reinterpret_cast<VArray*>(GetRefField(view, f->offset));
  if (children == nullptr) return true;
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader* ref = nullptr;
    std::memcpy(&ref, children->data() + static_cast<size_t>(i) * 8, sizeof(ref));
    if (ref == nullptr) continue;
    if (!DispatchWindowFocusChanged(state, reinterpret_cast<VObject*>(ref), focused)) return false;
  }
  return true;
}

Value ViewDispatchWindowFocusChanged(VMState& state, VObject* self, const Value* args, size_t n,
                                     bool* ok) {
  bool focused = n >= 1 && args[0].i != 0;
  g_window_focused = focused;
  *ok = true;
  if (!DispatchWindowFocusChanged(state, self, focused)) {
    *ok = false;
    return Value{};
  }
  return Value{};
}

// View.getViewTreeObserver：每 View 惰性单例（lib ViewTreeObserver；监听器
// 登记面）。自定义 Tab/Pager 常以 OnGlobalLayoutListener 作为内容容器创建
// 闸门（知乎首页 tab container 即此形态），必须返回真实实例并在首帧
// traversal 后派发（见 DispatchViewTreeGlobalLayout）。
Value ViewGetViewTreeObserver(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (self == nullptr || state.linker == nullptr) return r;
  auto it = g_vto_by_view.find(self);
  if (it != g_vto_by_view.end()) {
    r.ref = reinterpret_cast<ObjHeader*>(it->second);
    return r;
  }
  VClass* cls = state.linker->FindClass("Landroid/view/ViewTreeObserver;");
  if (cls == nullptr || !state.linker->InitializeClass(cls, &state)) {
    state.ClearException();
    return r;
  }
  VObject* vto = state.linker->AllocObject(cls);
  if (vto == nullptr) return r;
  VMethod ctor_probe;
  ctor_probe.name = "<init>";
  ctor_probe.return_type = "V";
  if (VMethod* ctor = cls->FindInterfaceImpl(&ctor_probe)) {
    Value a[1] = {};
    a[0].ref = vto;
    Value tmp{};
    if (!InvokeMethod(state, ctor, a, 1, &tmp)) state.ClearException();
  }
  g_vto_by_view[self] = vto;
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
void DispatchViewTreeGlobalLayout(VMState& state, VObject* root) {
  std::vector<VObject*> stack;
  stack.push_back(root);
  while (!stack.empty()) {
    VObject* cur = stack.back();
    stack.pop_back();
    if (cur == nullptr) continue;
    if (state.heap == nullptr || !state.heap->IsHeapStart(cur) || cur->klass == nullptr) continue;
    auto it = g_vto_by_view.find(cur);
    if (it != g_vto_by_view.end() && it->second != nullptr) {
      Value out{};
      if (!CallVirtual(state, it->second, "dispatchOnGlobalLayout", {}, "V", nullptr, 0, &out)) {
        state.ClearException();
      }
    }
    VField* ch_f = FindInstanceField(cur->klass, "mChildren");
    if (ch_f != nullptr) {
      VArray* arr = reinterpret_cast<VArray*>(GetRefField(cur, ch_f->offset));
      if (arr != nullptr) {
        for (int32_t i = 0; i < arr->length; i++) {
          ObjHeader* ref = GetArrRef(arr, i);
          if (ref != nullptr) stack.push_back(reinterpret_cast<VObject*>(ref));
        }
      }
    }
  }
}

// OnPreDraw 派发（AOSP performTraversals：预绘制监听器）。返回 false =
// 本帧取消 draw；下一帧仍需重试（置脏）。
bool DispatchViewTreePreDraw(VMState& state, VObject* root) {
  bool proceed = true;
  std::vector<VObject*> stack;
  stack.push_back(root);
  while (!stack.empty()) {
    VObject* cur = stack.back();
    stack.pop_back();
    if (cur == nullptr) continue;
    if (state.heap == nullptr || !state.heap->IsHeapStart(cur) || cur->klass == nullptr) continue;
    auto it = g_vto_by_view.find(cur);
    if (it != g_vto_by_view.end() && it->second != nullptr) {
      Value out{};
      if (!CallVirtual(state, it->second, "dispatchOnPreDraw", {}, "Z", nullptr, 0, &out)) {
        state.ClearException();
      } else if (out.i == 0) {
        proceed = false;
      }
    }
    VField* ch_f = FindInstanceField(cur->klass, "mChildren");
    if (ch_f != nullptr) {
      VArray* arr = reinterpret_cast<VArray*>(GetRefField(cur, ch_f->offset));
      if (arr != nullptr) {
        for (int32_t i = 0; i < arr->length; i++) {
          ObjHeader* ref = GetArrRef(arr, i);
          if (ref != nullptr) stack.push_back(reinterpret_cast<VObject*>(ref));
        }
      }
    }
  }
  if (!proceed) RequestGuestLayout();
  return proceed;
}

Value ViewSetPadding(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  static const char* kNames[4] = {"mPaddingLeft", "mPaddingTop", "mPaddingRight", "mPaddingBottom"};
  for (size_t i = 0; i < 4 && i < n; i++) {
    VField* f = FindInstanceField(self->klass, kNames[i]);
    if (f != nullptr) SetIField(self, f->offset, args[i].i);
  }
  return Value{};
}

Value ViewGetContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mContext");
  if (f != nullptr) r.ref = GetRefField(self, f->offset);
  return r;
}

// ---- android.view.ViewGroup（M4.2：addView 存子 View，mChildren 数组字段） ----

// addView(View[, index])：AOSP 语义——index<0 或越界追加，否则插入。
namespace {
// 协变返回覆写查找（同 framework_inflate.cc FindCovariantMethod）：
// generateLayoutParams 子类覆写返回具体 LP 类型，精确签名查找漏配。
VMethod* FindCovariantMethodIn(VClass* klass, const char* name,
                               const std::vector<std::string>& params) {
  for (VClass* k = klass; k != nullptr; k = k->super_class) {
    for (auto& m : k->virtual_methods)
      if (m.name == name && m.param_types == params) return &m;
    for (auto& m : k->direct_methods)
      if (!m.IsStatic() && m.name == name && m.param_types == params) return &m;
  }
  return nullptr;
}

// AOSP ViewGroup.addView 的 LayoutParams 协商：params==null →
// generateDefaultLayoutParams()；!checkLayoutParams(params) →
// generateLayoutParams(ViewGroup.LayoutParams)。否则子 View 会带着
// inflate 兜底的 LinearLayout.LayoutParams 进入 AppBarLayout/CoordinatorLayout
// 等强类型父容器 → guest (AppBarLayout.LayoutParams) 强转 CCE。
void EnsureLayoutParamsForAdd(VMState& state, VObject* parent, VObject* child) {
  if (parent == nullptr || child == nullptr) return;
  VField* lpf = FindInstanceField(child->klass, "mLayoutParams");
  if (lpf == nullptr) return;
  ObjHeader* lp = GetRefField(child, lpf->offset);
  auto invoke = [&](const char* name, const std::vector<std::string>& params,
                    ObjHeader* arg, bool* is_bool) -> ObjHeader* {
    VMethod* impl = FindCovariantMethodIn(parent->klass, name, params);
    if (impl == nullptr) return nullptr;
    Value av[2] = {};
    av[0].ref = parent;
    if (arg != nullptr) av[1].ref = arg;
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
    ObjHeader* next = invoke("generateDefaultLayoutParams", {}, nullptr, nullptr);
    if (next != nullptr) SetRefField(child, lpf->offset, next);
    return;
  }
  bool fits = true;
  invoke("checkLayoutParams", {"Landroid/view/ViewGroup$LayoutParams;"}, lp, &fits);
  if (!fits) {
    ObjHeader* next = invoke("generateLayoutParams",
                             {"Landroid/view/ViewGroup$LayoutParams;"}, lp, nullptr);
    if (next != nullptr) SetRefField(child, lpf->offset, next);
  }
}
}  // namespace

// AOSP View.resolveLayoutParams 等价面：把 LP 的 START/END 锚点按已解析的布局
// 方向落成 resolved* 槽（ConstraintLayout.LayoutParams 覆写本方法；缺失时
// ConstraintLayout.applyConstraints 在 SDK>=17 只读 resolved 字段，仅单侧约束
// 的子视图（rightToRight 等）会全部落 0 —— 顶部导航右图标容器压到 tab 行、
// 其它靠右/靠底元素错位的根因）。
void ResolveLayoutParamsDirection(VMState& state, ObjHeader* lp, int32_t direction) {
  if (lp == nullptr || lp->klass == nullptr) return;
  VMethod probe;
  probe.name = "resolveLayoutDirection";
  probe.param_types = {"I"};
  probe.return_type = "V";
  VMethod* m = lp->klass->FindInterfaceImpl(&probe);
  if (m == nullptr) return;  // 基类 LayoutParams 无此面（VM 内建）——跳过
  Value av[2] = {};
  av[0].ref = lp;
  av[1].i = direction;
  Value out{};
  dexvm::runtime::InvokeMethod(state, m, av, 2, &out);
}

Value VGAddView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "addView child == null");
    *ok = false;
    return Value{};
  }
  EnsureLayoutParamsForAdd(state, self,
                           reinterpret_cast<VObject*>(args[0].ref));
  // AOSP ViewGroup.addView：child.mParent = this（getParent 语义的基本不变量；
  // 缺回填 → ViewPager2 的 FragmentStateAdapter enforcer 沿 getParent 找宿主
  // 失败（"Expected ViewPager2 instance. Got: null"））。
  if (VObject* child = reinterpret_cast<VObject*>(args[0].ref)) {
    if (VField* pf = FindInstanceField(child->klass, "mParent")) {
      SetRefField(child, pf->offset, reinterpret_cast<ObjHeader*>(self));
    }
  }
  VField* f = FindInstanceField(self->klass, "mChildren");
  if (f == nullptr) return Value{};
  VArray* old = reinterpret_cast<VArray*>(GetRefField(self, f->offset));
  int32_t count = old != nullptr ? old->length : 0;
  int32_t index = n >= 2 ? args[1].i : -1;
  if (index < 0 || index > count) index = count;
  VClass* view_cls = state.linker->FindClass("Landroid/view/View;");
  VClass* arr_cls = view_cls != nullptr ? state.linker->FindArrayClass(view_cls) : nullptr;
  VArray* arr = arr_cls != nullptr ? state.linker->AllocArray(arr_cls, count + 1) : nullptr;
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "addView children alloc failed");
    *ok = false;
    return Value{};
  }
  for (int32_t i = 0; i < index; i++) SetArrRef(arr, i, GetArrRef(old, i));
  SetArrRef(arr, index, args[0].ref);
  for (int32_t i = index; i < count; i++) SetArrRef(arr, i + 1, GetArrRef(old, i));
  SetRefField(self, f->offset, reinterpret_cast<ObjHeader*>(arr));
  // ViewPager2.initialize creates RecyclerViewImpl and adds it before the
  // framework callback runs. Real Android has mRecyclerView assigned first; make the
  // same invariant explicit so onViewAdded can distinguish the internal child.
  bool view_pager_internal_child = false;
  if (self->klass != nullptr &&
      self->klass->descriptor == "Landroidx/viewpager2/widget/ViewPager2;") {
    VObject* child = reinterpret_cast<VObject*>(args[0].ref);
    if (child != nullptr && child->klass != nullptr &&
        child->klass->descriptor ==
            "Landroidx/viewpager2/widget/ViewPager2$RecyclerViewImpl;") {
      view_pager_internal_child = true;
      if (VField* internal = FindInstanceField(self->klass, "mRecyclerView")) {
        SetRefField(self, internal->offset, reinterpret_cast<ObjHeader*>(child));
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
    bool callback_ok = CallVirtual(state, self, "onViewAdded", {"Landroid/view/View;"}, "V", &added, 1,
                               &ignored);
    if (!callback_ok) {
      // VM 语义缺口（如 ViewPager2 内部 RecyclerView 识别）不应让 addView
      // 整体失败：钩子异常按诊断面吞掉（异常已由 DexVmThrow 记录）。
      state.ClearException();
    }
  }
  // AOSP addViewInner：新子项与祖先链进入 FORCE_LAYOUT（ConstraintLayout
  // updateHierarchy 依赖子项 isLayoutRequested 才会重建约束）。
  if (VObject* added_child = reinterpret_cast<VObject*>(args[0].ref)) {
    MarkLayoutRequestedChain(added_child);
  }
  MarkLayoutRequestedChain(self);
  // 已附着树内新增子 View：AOSP 立即分发 attach/窗口可见性（BottomNav 等
  // 自定义导航在 onAttachedToWindow/onWindowVisibilityChanged 里启动控制器）。
  if (GuestViewAttached() && args[0].ref != nullptr) {
    DispatchViewAttached(state, reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref)),
                         true);
  }
  return Value{};
}

// addView(View, LayoutParams) / addView(View, int, LayoutParams)：先登记布局参数
// （AOSP addView 的 params 形），再走索引形。
Value VGAddView2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "addView child == null");
    *ok = false;
    return Value{};
  }
  VObject* child = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  int32_t index = -1;
  ObjHeader* params = nullptr;
  for (size_t i = 1; i < n; i++) {
    if (args[i].ref != nullptr) {
      params = const_cast<ObjHeader*>(args[i].ref);
    } else {
      index = args[i].i;
    }
  }
  if (params != nullptr) {
    if (VField* f = FindInstanceField(child->klass, "mLayoutParams")) {
      SetRefField(child, f->offset, params);
      ResolveLayoutParamsDirection(state, params, 0);  // LTR（VM getLayoutDirection 恒 0）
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
Value VGAttachViewToParent(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VObject* child = reinterpret_cast<VObject*>(args[0].ref);
  if (n >= 3 && args[2].ref != nullptr) {
    if (VField* pf = FindInstanceField(child->klass, "mLayoutParams")) {
      SetRefField(child, pf->offset, const_cast<ObjHeader*>(args[2].ref));
      ResolveLayoutParamsDirection(state, const_cast<ObjHeader*>(args[2].ref), 0);
    }
  }
  Value av[2] = {};
  av[0].ref = args[0].ref;
  av[1].i = n >= 2 ? args[1].i : -1;
  return VGAddView(state, self, av, av[1].i >= 0 ? 2 : 1, ok);
}

Value VGDetachViewFromParent(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  return VGRemoveView(state, self, args, n, ok);
}

Value VGDetachViewFromParentIdx(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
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
Value VGRemoveDetachedView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VObject* child = reinterpret_cast<VObject*>(args[0].ref);
  Value av[1] = {};
  av[0] = args[0];
  VGRemoveView(state, self, av, 1, ok);
  if (VField* pf = FindInstanceField(child->klass, "mParent")) {
    SetRefField(child, pf->offset, nullptr);
  }
  return Value{};
}

// removeViewAt(int) / removeViews(int,int)：AOSP 子序移除（区间形取首参起 1 个）
Value VGRemoveViewAt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 1) return Value{};
  VField* f = FindInstanceField(self->klass, "mChildren");
  if (f == nullptr) return Value{};
  VArray* old = reinterpret_cast<VArray*>(GetRefField(self, f->offset));
  int32_t count = old != nullptr ? old->length : 0;
  int32_t start = args[0].i;
  int32_t remove_count = n >= 2 ? args[1].i : 1;
  if (start < 0 || start >= count || remove_count <= 0) return Value{};
  if (start + remove_count > count) remove_count = count - start;
  VClass* view_cls = state.linker->FindClass("Landroid/view/View;");
  VClass* arr_cls = view_cls != nullptr ? state.linker->FindArrayClass(view_cls) : nullptr;
  VArray* arr =
      arr_cls != nullptr ? state.linker->AllocArray(arr_cls, count - remove_count) : nullptr;
  if (arr == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "removeViewAt");
    *ok = false;
    return Value{};
  }
  int32_t out = 0;
  for (int32_t i = 0; i < count; i++) {
    if (i >= start && i < start + remove_count) {
      // AOSP：被移除子 View 的 mParent 置空。
      if (VObject* rc = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(GetArrRef(old, i)))) {
        if (VField* pf = FindInstanceField(rc->klass, "mParent")) {
          SetRefField(rc, pf->offset, nullptr);
        }
      }
      continue;
    }
    SetArrRef(arr, out++, GetArrRef(old, i));
  }
  SetRefField(self, f->offset, reinterpret_cast<ObjHeader*>(arr));
  return Value{};
}

Value VGRemoveAllViews(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  VField* f = FindInstanceField(self->klass, "mChildren");
  if (f != nullptr) {
    // AOSP：全部移除时逐子清 mParent。
    if (VArray* children = reinterpret_cast<VArray*>(GetRefField(self, f->offset))) {
      for (int32_t i = 0; i < children->length; i++) {
        if (VObject* rc = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(GetArrRef(children, i)))) {
          if (VField* pf = FindInstanceField(rc->klass, "mParent")) {
            SetRefField(rc, pf->offset, nullptr);
          }
        }
      }
    }
    SetRefField(self, f->offset, nullptr);
  }
  return Value{};
}

Value VGGetChildCount(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mChildren");
  VArray* arr = f != nullptr ? reinterpret_cast<VArray*>(GetRefField(self, f->offset)) : nullptr;
  r.i = arr != nullptr ? arr->length : 0;
  return r;
}

Value VGGetChildAt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mChildren");
  VArray* arr = f != nullptr ? reinterpret_cast<VArray*>(GetRefField(self, f->offset)) : nullptr;
  if (arr != nullptr && n >= 1 && args[0].i >= 0 && args[0].i < arr->length) {
    r.ref = GetArrRef(arr, args[0].i);
  }
  return r;  // 越界返回 null（AOSP ViewGroup.getChildAt）
}

// ---- android.widget.TextView ----

// TextView.<init>(Context)：View 构造语义 + AOSP 默认文字面（15sp / 不透明黑）。
// mTextSize 的存储单位是 guest 像素（DisplayMetrics.scaledDensity=2）。
Value TVInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  ViewInit(state, self, args, n, ok);
  if (!*ok) return Value{};
  VField* size_f = FindInstanceField(self->klass, "mTextSize");
  if (size_f != nullptr) SetFField(self, size_f->offset, 30.0f);
  VField* color_f = FindInstanceField(self->klass, "mTextColor");
  if (color_f != nullptr) SetIField(self, color_f->offset, static_cast<int32_t>(0xFF000000));
  return Value{};
}

// Button 构造面：AOSP Theme.Material Button 默认样式的最小等价——内边距
// 16/12（控件高度 = 文字高 + 24，近似 48dp minHeight 观感）。XML padding
// 属性随后覆写（inflate 在 ctor 之后应用属性）。
Value ButtonInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  TVInit(state, self, args, n, ok);
  if (!*ok) return Value{};
  VField* size_f = FindInstanceField(self->klass, "mTextSize");
  if (size_f != nullptr) SetFField(self, size_f->offset, 28.0f);  // 14sp
  VField* l = FindInstanceField(self->klass, "mPaddingLeft");
  VField* t = FindInstanceField(self->klass, "mPaddingTop");
  VField* r = FindInstanceField(self->klass, "mPaddingRight");
  VField* b = FindInstanceField(self->klass, "mPaddingBottom");
  if (l != nullptr) SetIField(self, l->offset, 16);
  if (t != nullptr) SetIField(self, t->offset, 12);
  if (r != nullptr) SetIField(self, r->offset, 16);
  if (b != nullptr) SetIField(self, b->offset, 12);
  return Value{};
}

// EditText 构造面：AOSP EditText 默认内边距 8/8（下划线由宿主控件自绘）。
Value EditTextInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  TVInit(state, self, args, n, ok);
  if (!*ok) return Value{};
  VField* size_f = FindInstanceField(self->klass, "mTextSize");
  if (size_f != nullptr) SetFField(self, size_f->offset, 32.0f);  // 16sp
  VField* l = FindInstanceField(self->klass, "mPaddingLeft");
  VField* t = FindInstanceField(self->klass, "mPaddingTop");
  VField* r = FindInstanceField(self->klass, "mPaddingRight");
  VField* b = FindInstanceField(self->klass, "mPaddingBottom");
  if (l != nullptr) SetIField(self, l->offset, 8);
  if (t != nullptr) SetIField(self, t->offset, 8);
  if (r != nullptr) SetIField(self, r->offset, 8);
  if (b != nullptr) SetIField(self, b->offset, 8);
  return Value{};
}

// Switch 默认样式：单行文本 14sp；thumb/track 由宿主主题绘制，不套 Button 内边距。
Value SwitchInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  TVInit(state, self, args, n, ok);
  if (!*ok) return Value{};
  VField* size_f = FindInstanceField(self->klass, "mTextSize");
  if (size_f != nullptr) SetFField(self, size_f->offset, 28.0f);
  return Value{};
}

Value TVSetText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mText");
    ObjHeader* old = f != nullptr ? GetRefField(self, f->offset) : nullptr;
    if (f != nullptr) SetRefField(self, f->offset, args[0].ref);
    // AOSP setText 走 sendOnTextChanged：同引用不重复通知（宿主回灌/程序化
    // 设置都会到 TextWatcher）。
    if (args[0].ref != old) {
      NotifyGuestTextWatchers(state, self, args[0].ref);
    }
  }
  return Value{};
}

// LinearLayout 方向面（AOSP：HORIZONTAL=0 / VERTICAL=1；越界参数忽略）
Value LLSetOrientation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    if (args[0].i != 0 && args[0].i != 1) return Value{};
    VField* f = FindInstanceField(self->klass, "mOrientation");
    if (f != nullptr) SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value LLSetGravity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mGravity");
    if (f != nullptr) SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value LLGetGravity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mGravity");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value LLGetOrientation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mOrientation");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

// ---- 属性侧表（selected/activated/rotation/contentDescription）----
// View 实例布局已满（无空闲槽），这些展示态属性走侧表（VM 会话生命周期，
// 引导时由 ResetViewStateRegistries 清空）。

namespace {
std::map<VObject*, int> g_view_selected;
std::map<VObject*, int> g_view_activated;
std::map<VObject*, float> g_view_rotation;
std::map<VObject*, ObjHeader*> g_view_content_desc;
std::map<VObject*, int32_t> g_view_background_resource;
std::map<VObject*, ObjHeader*> g_view_background_drawable;
std::map<VObject*, int32_t> g_view_background_tint;
std::map<VObject*, int32_t> g_view_text_style;
std::map<VObject*, std::string> g_view_font_family;
std::map<VObject*, bool> g_view_focusable;
std::map<VObject*, bool> g_view_focused;
std::map<VObject*, std::array<int32_t, 4>> g_view_next_focus;
std::map<VObject*, ObjHeader*> g_view_focus_listener;
std::map<VObject*, float> g_view_scale_x;
std::map<VObject*, float> g_view_scale_y;
std::map<VObject*, float> g_view_elevation;
std::map<VObject*, float> g_view_translation_z;
std::map<VObject*, bool> g_view_include_font_padding;
std::map<VObject*, float> g_view_line_spacing_extra;
std::map<VObject*, float> g_view_line_spacing_multiplier;
std::map<VObject*, float> g_view_letter_spacing;
std::map<VObject*, bool> g_view_clip_children;
std::map<VObject*, bool> g_view_clip_to_padding;
std::map<VObject*, bool> g_view_enabled;
std::map<VObject*, bool> g_view_fits_system_windows;
std::map<VObject*, int> g_view_important_for_accessibility;
std::map<VObject*, int> g_view_accessibility_live_region;
std::map<VObject*, VObject*> g_view_insets_listener;
std::map<VObject*, VObject*> g_view_animation;
std::map<VObject*, VObject*> g_view_layout_animation;
std::map<VObject*, VObject*> g_view_layout_transition;
VObject* g_focused_view = nullptr;
}  // namespace

void SetViewBackgroundResource(VObject* view, int32_t res_id) {
  if (view == nullptr || res_id == 0) return;
  g_view_background_resource[view] = res_id;
}

int32_t GetViewBackgroundResource(VObject* view) {
  auto found = g_view_background_resource.find(view);
  return found == g_view_background_resource.end() ? 0 : found->second;
}

void SetViewBackgroundDrawable(VObject* view, ObjHeader* drawable) {
  if (view == nullptr) return;
  if (drawable == nullptr) {
    g_view_background_drawable.erase(view);
  } else {
    g_view_background_drawable[view] = drawable;
  }
}

ObjHeader* GetViewBackgroundDrawable(VObject* view) {
  auto found = g_view_background_drawable.find(view);
  return found == g_view_background_drawable.end() ? nullptr : found->second;
}

void SetViewBackgroundTint(VObject* view, int32_t color) {
  if (view == nullptr || color == 0) return;
  g_view_background_tint[view] = color;
}

int32_t GetViewBackgroundTint(VObject* view) {
  auto found = g_view_background_tint.find(view);
  return found == g_view_background_tint.end() ? 0 : found->second;
}

void SetViewTextStyle(VObject* view, int32_t style) {
  if (view == nullptr || style == 0) return;
  g_view_text_style[view] = style;
}

int32_t GetViewTextStyle(VObject* view) {
  auto found = g_view_text_style.find(view);
  return found == g_view_text_style.end() ? 0 : found->second;
}

void SetViewFontFamily(VObject* view, const std::string& family) {
  if (view == nullptr || family.empty()) return;
  g_view_font_family[view] = family;
}

std::string GetViewFontFamily(VObject* view) {
  auto found = g_view_font_family.find(view);
  return found == g_view_font_family.end() ? std::string() : found->second;
}

void SetViewFocusable(VObject* view, bool focusable) {
  if (view != nullptr) g_view_focusable[view] = focusable;
}

void SetViewNextFocusId(VObject* view, int direction, int32_t id) {
  if (view == nullptr || direction < 0 || direction > 3) return;
  g_view_next_focus[view][static_cast<size_t>(direction)] = id;
}

int32_t GetViewNextFocusId(VObject* view, int direction) {
  if (view == nullptr || direction < 0 || direction > 3) return 0;
  auto it = g_view_next_focus.find(view);
  return it == g_view_next_focus.end() ? 0 : it->second[static_cast<size_t>(direction)];
}

bool IsViewFocusable(VObject* view) {
  auto found = g_view_focusable.find(view);
  return found != g_view_focusable.end() && found->second;
}

bool IsViewFocused(VObject* view) {
  auto found = g_view_focused.find(view);
  return found != g_view_focused.end() && found->second;
}

void SetViewFocusListener(VObject* view, ObjHeader* listener) {
  if (view == nullptr) return;
  if (listener == nullptr) {
    g_view_focus_listener.erase(view);
  } else {
    g_view_focus_listener[view] = listener;
  }
}

ObjHeader* GetViewFocusListener(VObject* view) {
  auto found = g_view_focus_listener.find(view);
  return found == g_view_focus_listener.end() ? nullptr : found->second;
}

static void NotifyViewFocus(VMState& state, VObject* view, bool focused) {
  ObjHeader* listener = GetViewFocusListener(view);
  if (listener == nullptr) return;
  Value args[2] = {};
  args[0].ref = view;
  args[1].i = focused ? 1 : 0;
  CallVirtual(state, reinterpret_cast<VObject*>(listener), "onFocusChange",
              {"Landroid/view/View;", "Z"}, "V", args, 2, nullptr);
}

bool RequestViewFocus(VMState& state, VObject* view) {
  if (view == nullptr || !IsViewFocusable(view)) return false;
  // AOSP 全窗口只有一个 focused View。焦点身份可能在重建/布局切换期间留下
  // 多条 true，必须按侧表真实状态逐项清理，否则旧焦点皮肤会永久亮着。
  std::vector<VObject*> stale;
  for (auto& [candidate, focused] : g_view_focused) {
    if (focused && candidate != view) stale.push_back(candidate);
  }
  for (VObject* candidate : stale) {
    g_view_focused[candidate] = false;
    NotifyViewFocus(state, candidate, false);
  }
  if (g_focused_view == view) return true;
  g_focused_view = view;
  g_view_focused[view] = true;
  NotifyViewFocus(state, view, true);
  return true;
}

void ClearViewFocus(VMState& state) {
  std::vector<VObject*> stale;
  for (auto& [candidate, focused] : g_view_focused) {
    if (focused) stale.push_back(candidate);
  }
  g_focused_view = nullptr;
  for (VObject* candidate : stale) {
    g_view_focused[candidate] = false;
    NotifyViewFocus(state, candidate, false);
  }
}

void SetViewScale(VObject* view, float x, float y) {
  if (view == nullptr) return;
  g_view_scale_x[view] = x;
  g_view_scale_y[view] = y;
}

void SetViewScaleX(VObject* view, float x) {
  if (view != nullptr) g_view_scale_x[view] = x;
}

void SetViewScaleY(VObject* view, float y) {
  if (view != nullptr) g_view_scale_y[view] = y;
}

float GetViewScaleX(VObject* view) {
  auto found = g_view_scale_x.find(view);
  return found == g_view_scale_x.end() ? 1.0f : found->second;
}

float GetViewScaleY(VObject* view) {
  auto found = g_view_scale_y.find(view);
  return found == g_view_scale_y.end() ? 1.0f : found->second;
}

void SetViewRotation(VObject* view, float degrees) {
  if (view != nullptr) g_view_rotation[view] = degrees;
}

float GetViewRotation(VObject* view) {
  auto found = g_view_rotation.find(view);
  return found == g_view_rotation.end() ? 0.0f : found->second;
}

void SetViewElevation(VObject* view, float elevation) {
  if (view != nullptr) g_view_elevation[view] = elevation;
}

float GetViewElevation(VObject* view) {
  auto found = g_view_elevation.find(view);
  return found == g_view_elevation.end() ? 0.0f : found->second;
}

void SetViewTranslationZ(VObject* view, float translationZ) {
  if (view != nullptr) g_view_translation_z[view] = translationZ;
}

float GetViewTranslationZ(VObject* view) {
  auto found = g_view_translation_z.find(view);
  return found == g_view_translation_z.end() ? 0.0f : found->second;
}

bool IsViewSelected(VObject* view) {
  auto found = g_view_selected.find(view);
  return found != g_view_selected.end() && found->second != 0;
}

bool IsViewActivated(VObject* view) {
  auto found = g_view_activated.find(view);
  return found != g_view_activated.end() && found->second != 0;
}

bool IsViewEnabled(VObject* view) {
  auto found = g_view_enabled.find(view);
  return found == g_view_enabled.end() || found->second;
}

void SetViewEnabled(VObject* view, bool enabled) {
  if (view != nullptr) g_view_enabled[view] = enabled;
}

bool GetViewFitsSystemWindows(VObject* view) {
  auto found = g_view_fits_system_windows.find(view);
  return found != g_view_fits_system_windows.end() && found->second;
}

void SetViewFitsSystemWindows(VObject* view, bool fits) {
  if (view != nullptr) g_view_fits_system_windows[view] = fits;
}

void SetViewOnApplyWindowInsetsListener(VObject* view, VObject* listener) {
  if (view != nullptr) g_view_insets_listener[view] = listener;
}

bool HasViewOnApplyWindowInsetsListener(VObject* view) {
  auto found = g_view_insets_listener.find(view);
  return found != g_view_insets_listener.end() && found->second != nullptr;
}

void SetViewImportantForAccessibility(VObject* view, int value) {
  if (view != nullptr) g_view_important_for_accessibility[view] = value;
}

int GetViewImportantForAccessibility(VObject* view) {
  auto found = g_view_important_for_accessibility.find(view);
  return found == g_view_important_for_accessibility.end() ? 0 : found->second;
}

void SetViewAccessibilityLiveRegion(VObject* view, int value) {
  if (view != nullptr) g_view_accessibility_live_region[view] = value;
}

int GetViewAccessibilityLiveRegion(VObject* view) {
  auto found = g_view_accessibility_live_region.find(view);
  return found == g_view_accessibility_live_region.end() ? 0 : found->second;
}

std::string GetViewContentDescriptionText(VObject* view) {
  auto found = g_view_content_desc.find(view);
  if (found == g_view_content_desc.end() || found->second == nullptr) return "";
  return static_cast<VString*>(found->second)->ToModifiedUtf8();
}

void SetViewIncludeFontPadding(VObject* view, bool include) {
  if (view != nullptr) g_view_include_font_padding[view] = include;
}

bool GetViewIncludeFontPadding(VObject* view) {
  auto found = g_view_include_font_padding.find(view);
  return found == g_view_include_font_padding.end() || found->second;
}

void SetViewLineSpacing(VObject* view, float extra, float multiplier) {
  if (view == nullptr) return;
  g_view_line_spacing_extra[view] = extra;
  g_view_line_spacing_multiplier[view] = multiplier;
}

float GetViewLineSpacingExtra(VObject* view) {
  auto found = g_view_line_spacing_extra.find(view);
  return found == g_view_line_spacing_extra.end() ? 0.0f : found->second;
}

float GetViewLineSpacingMultiplier(VObject* view) {
  auto found = g_view_line_spacing_multiplier.find(view);
  return found == g_view_line_spacing_multiplier.end() ? 1.0f : found->second;
}

void SetViewLetterSpacing(VObject* view, float spacing) {
  if (view != nullptr) g_view_letter_spacing[view] = spacing;
}

float GetViewLetterSpacing(VObject* view) {
  auto found = g_view_letter_spacing.find(view);
  return found == g_view_letter_spacing.end() ? 0.0f : found->second;
}

void SetViewClipChildren(VObject* view, bool clip) {
  if (view != nullptr) g_view_clip_children[view] = clip;
}

bool GetViewClipChildren(VObject* view) {
  auto found = g_view_clip_children.find(view);
  return found == g_view_clip_children.end() || found->second;
}

void SetViewClipToPadding(VObject* view, bool clip) {
  if (view != nullptr) g_view_clip_to_padding[view] = clip;
}

bool GetViewClipToPadding(VObject* view) {
  auto found = g_view_clip_to_padding.find(view);
  return found == g_view_clip_to_padding.end() || found->second;
}

void ResetViewStateRegistries() {
  g_view_selected.clear();
  g_view_activated.clear();
  g_view_rotation.clear();
  g_view_content_desc.clear();
  g_view_background_resource.clear();
  g_view_background_drawable.clear();
  g_view_background_tint.clear();
  g_view_text_style.clear();
  g_view_font_family.clear();
  g_view_focusable.clear();
  g_view_focused.clear();
  g_view_next_focus.clear();
  g_view_focus_listener.clear();
  g_view_scale_x.clear();
  g_view_scale_y.clear();
  g_view_elevation.clear();
  g_view_translation_z.clear();
  g_view_include_font_padding.clear();
  g_view_line_spacing_extra.clear();
  g_view_line_spacing_multiplier.clear();
  g_view_letter_spacing.clear();
  g_view_clip_children.clear();
  g_view_clip_to_padding.clear();
  g_view_enabled.clear();
  g_view_fits_system_windows.clear();
  g_view_important_for_accessibility.clear();
  g_view_accessibility_live_region.clear();
  g_view_insets_listener.clear();
  g_view_animation.clear();
  g_view_layout_animation.clear();
  g_view_layout_transition.clear();
  g_focused_view = nullptr;
}

Value ViewSetAnimation(VMState& state, VObject* self, const Value* args, size_t n,
                       bool* ok) {
  (void)state;
  (void)n;
  *ok = true;
  g_view_animation[self] = reinterpret_cast<VObject*>(args[0].ref);
  return Value{};
}

Value ViewGetAnimation(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  auto found = g_view_animation.find(self);
  if (found != g_view_animation.end()) r.ref = found->second;
  return r;
}

Value ViewStartAnimation(VMState& state, VObject* self, const Value* args, size_t n,
                         bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VObject* animation = reinterpret_cast<VObject*>(args[0].ref);
  g_view_animation[self] = animation;
  Value argv[1] = {};
  argv[0].ref = self;
  CallVirtual(state, animation, "start", {"Landroid/view/View;"}, "V", argv, 1, nullptr);
  RequestGuestLayout();
  return Value{};
}

Value ViewClearAnimation(VMState& state, VObject* self, const Value*, size_t, bool* ok) {
  *ok = true;
  auto found = g_view_animation.find(self);
  if (found != g_view_animation.end() && found->second != nullptr) {
    CallVirtual(state, found->second, "cancel", {}, "V", nullptr, 0, nullptr);
  }
  g_view_animation.erase(self);
  return Value{};
}

Value ViewGroupSetLayoutAnimation(VMState& state, VObject* self, const Value* args,
                                  size_t n, bool* ok) {
  (void)state;
  (void)n;
  *ok = true;
  g_view_layout_animation[self] = reinterpret_cast<VObject*>(args[0].ref);
  return Value{};
}

Value ViewGroupStartLayoutAnimation(VMState& state, VObject* self, const Value*,
                                    size_t, bool* ok) {
  *ok = true;
  auto found = g_view_layout_animation.find(self);
  if (found == g_view_layout_animation.end() || found->second == nullptr) return Value{};
  Value argv[1] = {};
  argv[0].ref = self;
  CallVirtual(state, found->second, "start", {"Landroid/view/ViewGroup;"}, "V", argv, 1,
              nullptr);
  RequestGuestLayout();
  return Value{};
}

Value ViewGroupSetLayoutTransition(VMState& state, VObject* self, const Value* args,
                                   size_t n, bool* ok) {
  (void)state;
  (void)n;
  *ok = true;
  g_view_layout_transition[self] = reinterpret_cast<VObject*>(args[0].ref);
  return Value{};
}

Value ViewGroupGetLayoutTransition(VMState& state, VObject* self, const Value*, size_t,
                                   bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  auto found = g_view_layout_transition.find(self);
  if (found != g_view_layout_transition.end()) r.ref = found->second;
  return r;
}

Value ViewGroupIndexOfChild(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  r.i = -1;
  if (n < 1 || args[0].ref == nullptr) return r;
  VField* f = FindInstanceField(self->klass, "mChildren");
  VArray* arr = f != nullptr ? reinterpret_cast<VArray*>(GetRefField(self, f->offset)) : nullptr;
  if (arr == nullptr) return r;
  for (int32_t i = 0; i < arr->length; i++) {
    if (GetArrRef(arr, i) == args[0].ref) {
      r.i = i;
      break;
    }
  }
  return r;
}

Value ViewSetSelected(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) g_view_selected[self] = args[0].i != 0 ? 1 : 0;
  return Value{};
}

Value ViewIsSelected(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = g_view_selected.find(self);
  r.i = it != g_view_selected.end() ? it->second : 0;
  return r;
}

Value ViewSetActivated(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) g_view_activated[self] = args[0].i != 0 ? 1 : 0;
  return Value{};
}

Value ViewIsActivated(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = g_view_activated.find(self);
  r.i = it != g_view_activated.end() ? it->second : 0;
  return r;
}

Value ViewSetRotation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) g_view_rotation[self] = args[0].f;
  return Value{};
}

Value ViewGetRotation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = g_view_rotation.find(self);
  r.f = it != g_view_rotation.end() ? it->second : 0.0f;
  return r;
}

Value ViewSetContentDescription(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) g_view_content_desc[self] = args[0].ref;
  return Value{};
}

Value ViewGetContentDescription(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = g_view_content_desc.find(self);
  if (it != g_view_content_desc.end()) r.ref = it->second;
  return r;
}

// ---- widget 字段缝（资源布局面：Switch/ProgressBar/ImageView）----

Value SwitchSetChecked(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mChecked");
    if (f != nullptr) SetIField(self, f->offset, args[0].i != 0 ? 1 : 0);
  }
  return Value{};
}

Value SwitchIsChecked(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mChecked");
  if (f != nullptr) r.i = GetIField(self, f->offset) != 0 ? 1 : 0;
  return r;
}

Value ProgressBarSetProgress(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mProgress");
    if (f != nullptr) SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value ProgressBarGetProgress(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mProgress");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value ImageViewSetImageResource(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mImageResource");
    if (f != nullptr) SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value TVGetText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mText");
  if (f != nullptr) r.ref = GetRefField(self, f->offset);
  return r;
}

Value TVSetTextSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mTextSize");
    // TextView.setTextSize(float) uses COMPLEX_UNIT_SP. Guest DisplayMetrics
    // uses density/scaledDensity 2.0 (framework_resources_theme.cc).
    if (f != nullptr) SetFField(self, f->offset, args[0].f * 2.0f);
  }
  return Value{};
}

Value TVSetTextSizeUnit(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok) {
  (void)state;
  *ok = true;
  if (n < 2) return Value{};
  float scale = 2.0f;
  switch (args[0].i) {
    case 0: scale = 1.0f; break;                    // COMPLEX_UNIT_PX
    case 1: scale = 2.0f; break;                    // COMPLEX_UNIT_DIP
    case 2: scale = 2.0f; break;                    // COMPLEX_UNIT_SP
    case 3: scale = 2.0f * 72.0f / 160.0f; break;  // PT
    case 4: scale = 2.0f * 72.0f; break;           // IN
    case 5: scale = 2.0f * 72.0f / 25.4f; break;   // MM
    default: break;
  }
  VField* f = FindInstanceField(self->klass, "mTextSize");
  if (f != nullptr) SetFField(self, f->offset, args[1].f * scale);
  return Value{};
}

// ---- android.view.View 长尾面（需求清单批补充；framework 面批量补充轮）----
// 取值/存值全走字段缝（FindInstanceField by name；布局见 registrar）。

Value ViewGetId(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mId");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetLeft(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mLeft");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetTop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mTop");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetRight(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mRight");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetBottom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mBottom");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

// AOSP getBackground 非 null 契约：material 组件（SwipeRefreshLayout 的
// CircleImageView）会直接 getBackground().setAlpha(...)；本 VM 的背景
// drawable 尚未做对象字段面，返回一个临时 ColorDrawable 占位，避免 NPE。
Value ViewGetBackground(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (state.linker == nullptr) return r;
  if (ObjHeader* stored = GetViewBackgroundDrawable(self)) {
    r.ref = stored;
    return r;
  }
  VClass* k = state.linker->FindClass("Landroid/graphics/drawable/ColorDrawable;");
  if (k == nullptr) return r;
  r.ref = state.linker->AllocObject(k);
  return r;
}

Value ViewOnScrollChanged(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

Value ViewGetVisibility(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mVisibility");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value ViewSetVisibility(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mVisibility");
    if (f != nullptr) {
      int32_t old = GetIField(self, f->offset);
      SetIField(self, f->offset, args[0].i);
      // AOSP setVisibility：值变化 -> requestLayout/invalidate（下一帧
      // traversal）。缺此钩子时 XML 里 GONE、运行期转 VISIBLE 的控件
      // （TopNavigator tab、延迟加载区块）永远保持 0x0。
      if (old != args[0].i) {
        MarkLayoutRequestedChain(self);
        RequestGuestLayout();
      }
    }
  }
  return Value{};
}

Value ViewGetLayoutParams(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mLayoutParams");
  if (f != nullptr) r.ref = GetRefField(self, f->offset);
  return r;
}

Value ViewSetLayoutParams(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mLayoutParams");
    if (f != nullptr) SetRefField(self, f->offset, args[0].ref);
    // AOSP View.setLayoutParams -> resolveLayoutParams()（布局方向解析）。
    ResolveLayoutParamsDirection(state, args[0].ref, 0);
  }
  return Value{};
}

Value ViewGetParent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mParent");
  if (f != nullptr) r.ref = GetRefField(self, f->offset);
  return r;
}

Value ViewGetTag0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mTag");
  if (f != nullptr) r.ref = GetRefField(self, f->offset);
  return r;
}

Value ViewSetTag0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mTag");
    if (f != nullptr) SetRefField(self, f->offset, args[0].ref);
  }
  return Value{};
}

// getTag(int)/setTag(int, Object)：AOSP keyed-tag 语义——单槽退化（key 忽略，
// 进程内常用单 tag；keyed map 后置）。
Value ViewGetTagKeyed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return ViewGetTag0(state, self, args, n, ok);
}

Value ViewSetTagKeyed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 2) {
    VField* f = FindInstanceField(self->klass, "mTag");
    if (f != nullptr) SetRefField(self, f->offset, args[1].ref);
  }
  return Value{};
}

Value ViewSetAlpha(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mAlpha");
    if (f != nullptr) SetFField(self, f->offset, args[0].f);
  }
  return Value{};
}

Value ViewGetAlpha(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mAlpha");
  if (f != nullptr) r.f = GetFField(self, f->offset);
  return r;
}

Value ViewSetTranslationX(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mTranslationX");
    if (f != nullptr) SetFField(self, f->offset, args[0].f);
  }
  return Value{};
}

Value ViewSetTranslationY(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mTranslationY");
    if (f != nullptr) SetFField(self, f->offset, args[0].f);
  }
  return Value{};
}

Value ViewGetScrollX(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mScrollX");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value ViewGetScrollY(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mScrollY");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value ViewSetScrollX(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mScrollX");
    if (f != nullptr) SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value ViewSetScrollY(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    VField* f = FindInstanceField(self->klass, "mScrollY");
    if (f != nullptr) SetIField(self, f->offset, args[0].i);
  }
  return Value{};
}

Value ViewScrollTo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 2) return Value{};
  if (VField* x = FindInstanceField(self->klass, "mScrollX")) {
    SetIField(self, x->offset, args[0].i);
  }
  if (VField* y = FindInstanceField(self->klass, "mScrollY")) {
    SetIField(self, y->offset, args[1].i);
  }
  // AOSP scrollTo invalidates the view and requests drawing on the next frame.
  MarkLayoutRequestedChain(self);
  RequestGuestLayout();
  return Value{};
}

Value ViewScrollBy(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) return Value{};
  int32_t x = 0;
  int32_t y = 0;
  if (VField* xf = FindInstanceField(self->klass, "mScrollX")) {
    x = GetIField(self, xf->offset);
  }
  if (VField* yf = FindInstanceField(self->klass, "mScrollY")) {
    y = GetIField(self, yf->offset);
  }
  Value target[2];
  target[0].i = x + args[0].i;
  target[1].i = y + args[1].i;
  return ViewScrollTo(state, self, target, 2, ok);
}

Value ViewRequestLayout(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  // AOSP：标记树脏 -> 下一帧 traversal（异步 UI 的驱动面，不能是空实现）。
  MarkLayoutRequestedChain(self);
  RequestGuestLayout();
  return Value{};
}

Value ViewIsLayoutRequested(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = IsLayoutRequestedView(self) ? 1 : 0;
  return r;
}

Value ViewInvalidate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  // invalidate 只要求重绘；本 VM 重绘 = 一次完整 traversal（draw 命令流记录）。
  RequestGuestLayout();
  return Value{};
}

// ---- 点击回灌缝（viewId -> guest listener 注入；bridge/ui_bridge_input.h 契约）----
// 登记表（view -> listener）随 VM 会话存活；RegisterRenderPipeline 每 VM 引导
// 清表（防跨会话悬挂）。list entry 的 listener 可空（NoteGuestView 只登记视图）。

namespace {

struct ClickEntry {
  VObject* view = nullptr;
  VObject* listener = nullptr;
  // 长按监听器（setOnLongClickListener；快照 kPropHasLongClickListener）。
  VObject* long_listener = nullptr;
  // 文本观察者（addTextChangedListener；setText 后按 AOSP 三回调派发）。
  std::vector<ObjHeader*> text_watchers;
  // 快照 handle.object_id（guest View 身份；mId==0 的视图只能靠它寻址）。
  uint32_t object_id = 0;
  // 最近一次快照 walk 的代号（派发前校验：只派发当前树内的活视图）。
  uint64_t seen_gen = 0;
};

std::unordered_map<VObject*, ClickEntry>& ClickRegistry() {
  static std::unordered_map<VObject*, ClickEntry> registry;
  return registry;
}

// 快照 walk 代号：每次 BuildSnapshotFromGuest 递增。登记表条目记录最近一次
// 被 walk 到的代号；派发只接受 seen_gen == 当前代号（从树里移除的旧视图
// 不再派发，避免把点击注入已被回收的监听器）。
uint64_t& ClickGen() {
  static uint64_t gen = 0;
  return gen;
}

ClickEntry* FindClickEntry(VObject* view) {
  auto& reg = ClickRegistry();
  auto it = reg.find(view);
  return it != reg.end() ? &it->second : nullptr;
}

VObject* FindClickListener(VObject* view) {
  ClickEntry* e = FindClickEntry(view);
  return e != nullptr ? e->listener : nullptr;
}

VObject* FindLongClickListener(VObject* view) {
  ClickEntry* e = FindClickEntry(view);
  return e != nullptr ? e->long_listener : nullptr;
}

// GC 外部根：listener 在 AOSP 由 View.mListenerInfo 持有；本 VM 的桥接表
// 是它唯一的强引用（C++ 堆上的 std::unordered_map 不在保守静态根扫描面内），
// 不登记就会被 GC 回收——这正是 tab 点击 "dirty reference ... onClick" 的根因。
void MarkClickListenerRoots(void* ctx, dexvm::gc::ExternalMarkFn mark, void* mark_ctx) {
  (void)ctx;
  for (auto& kv : ClickRegistry()) {
    if (kv.second.listener != nullptr) mark(mark_ctx, kv.second.listener);
    if (kv.second.long_listener != nullptr) mark(mark_ctx, kv.second.long_listener);
    for (ObjHeader* watcher : kv.second.text_watchers) {
      if (watcher != nullptr) mark(mark_ctx, watcher);
    }
  }
}

void EnsureClickRootsRegistered() {
  static bool registered = false;
  if (!registered) {
    registered = true;
    dexvm::gc::SetExternalRootVisitor(&MarkClickListenerRoots, nullptr);
  }
}

}  // namespace

// ---- 窗口类弹层（PopupMenu / PopupWindow）----
//
// guest lib PopupMenu.show() / PopupWindow.show*() 经 VmLayoutHost intrinsic
// 落到这里：
//   - PopupMenu：入宿主弹层队列（core/popup_bridge.cc），宿主 PopupMenuBridge
//     用真 android.widget.PopupMenu 出画（原生动画/阴影/外点关闭），点击经
//     nativeDispatchPopupEvent(token,0,index) 回灌；
//   - PopupWindow：内容树登记为叠加窗口根（core/framework_dialog.cc kind=1，
//     (x,y) 锚定、无 dim），快照带 kPropWindowPopupToken，宿主物化浮层卡片，
//     外点关闭经 nativeDispatchPopupEvent(token,1,0) 回灌。
// token -> guest 弹层对象映射在本 TU（宿主只回传 token，不触 guest 堆）。

namespace {

struct PopupRef {
  uint32_t token = 0;
  VObject* popup = nullptr;
  VObject* anchor = nullptr;
};

std::vector<PopupRef>& PopupRegistry() {
  static std::vector<PopupRef> registry;
  return registry;
}

uint32_t g_next_popup_token = 1;

void MarkPopupRoots(void* ctx, dexvm::gc::ExternalMarkFn mark, void* mark_ctx) {
  (void)ctx;
  for (auto& e : PopupRegistry()) {
    if (e.popup != nullptr) mark(mark_ctx, e.popup);
    if (e.anchor != nullptr) mark(mark_ctx, e.anchor);
  }
}

void EnsurePopupRootsRegistered() {
  static bool registered = false;
  if (!registered) {
    registered = true;
    dexvm::gc::AddExternalRootVisitor(&MarkPopupRoots, nullptr);
  }
}

uint32_t RegisterPopup(VObject* popup, VObject* anchor) {
  if (popup == nullptr) return 0;
  EnsurePopupRootsRegistered();
  auto& reg = PopupRegistry();
  for (auto& e : reg) {
    if (e.popup == popup) {
      e.anchor = anchor;
      return e.token;
    }
  }
  PopupRef ref;
  ref.token = g_next_popup_token++;
  if (ref.token == 0) ref.token = g_next_popup_token++;
  ref.popup = popup;
  ref.anchor = anchor;
  reg.push_back(ref);
  return ref.token;
}

uint32_t PopupTokenOf(VObject* popup) {
  if (popup == nullptr) return 0;
  for (auto& e : PopupRegistry()) {
    if (e.popup == popup) return e.token;
  }
  return 0;
}

VObject* FindPopupByToken(uint32_t token) {
  if (token == 0) return nullptr;
  for (auto& e : PopupRegistry()) {
    if (e.token == token) return e.popup;
  }
  return nullptr;
}

void UnregisterPopup(VObject* popup) {
  auto& reg = PopupRegistry();
  for (auto it = reg.begin(); it != reg.end(); ++it) {
    if (it->popup == popup) {
      reg.erase(it);
      return;
    }
  }
}

std::string PopupUtf16ToUtf8(const uint16_t* chars, int32_t len) {
  std::string out;
  if (chars == nullptr || len <= 0) return out;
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
std::string PopupJoinTitles(VArray* array) {
  std::string joined;
  if (array == nullptr) return joined;
  for (int32_t i = 0; i < array->length; i++) {
    ObjHeader* sref = GetArrRef(array, i);
    if (i > 0) joined.push_back('\n');
    if (sref != nullptr && sref->klass != nullptr &&
        sref->klass->descriptor == "Ljava/lang/String;") {
      VString* s = reinterpret_cast<VString*>(sref);
      joined += PopupUtf16ToUtf8(s->chars(), s->length);
    }
  }
  return joined;
}

}  // namespace

// VmLayoutHost.showPopupMenu(Object popup, View anchor, String[] titles)
Value VmPopupShowMenu(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  if (n < 3 || args[0].ref == nullptr) return Value{};
  VObject* popup = reinterpret_cast<VObject*>(args[0].ref);
  VObject* anchor = args[1].ref != nullptr ? reinterpret_cast<VObject*>(args[1].ref) : nullptr;
  int32_t anchor_id = 0;
  if (anchor != nullptr && anchor->klass != nullptr) {
    VField* f = FindInstanceField(anchor->klass, "mId");
    if (f != nullptr) anchor_id = GetIField(anchor, f->offset);
  }
  HostPopupRequest req;
  req.kind = 0;
  req.anchor_view_id = anchor_id;
  req.token = RegisterPopup(popup, anchor);
  if (args[2].ref != nullptr) {
    req.titles = PopupJoinTitles(reinterpret_cast<VArray*>(args[2].ref));
  }
  PushHostPopupRequest(std::move(req));
  return Value{};
}

// VmLayoutHost.dismissPopupMenu(Object popup)
Value VmPopupDismissMenu(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VObject* popup = reinterpret_cast<VObject*>(args[0].ref);
  uint32_t token = PopupTokenOf(popup);
  if (token != 0) {
    HostPopupRequest req;
    req.kind = 1;
    req.token = token;
    PushHostPopupRequest(std::move(req));
  }
  UnregisterPopup(popup);
  return Value{};
}

// VmLayoutHost.showPopupWindow(Object popup, View content, int x, int y,
//                              int width, int height)
Value VmPopupShowWindow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  if (n < 6 || args[0].ref == nullptr || args[1].ref == nullptr) return Value{};
  VObject* popup = reinterpret_cast<VObject*>(args[0].ref);
  VObject* content = reinterpret_cast<VObject*>(args[1].ref);
  uint32_t token = RegisterPopup(popup, nullptr);
  ShowPopupWindow(state, popup, content, static_cast<int32_t>(args[2].i),
                  static_cast<int32_t>(args[3].i), static_cast<int32_t>(args[4].i),
                  static_cast<int32_t>(args[5].i), token);
  return Value{};
}

// VmLayoutHost.dismissPopupWindow(Object popup)
Value VmPopupDismissWindow(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)self;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VObject* popup = reinterpret_cast<VObject*>(args[0].ref);
  DismissPopupWindow(state, popup);
  UnregisterPopup(popup);
  return Value{};
}

// setOnClickListener(OnClickListener)：桥接缝存储（RegisterRenderPipeline 覆写
// NoOp 登记到此；listener==null 为清除）。
Value ViewSetOnClickListener(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  *ok = true;
  VObject* listener = nullptr;
  if (n >= 1 && args[0].ref != nullptr) listener = reinterpret_cast<VObject*>(args[0].ref);
  EnsureClickRootsRegistered();
  ClickEntry* e = FindClickEntry(self);
  if (e != nullptr) {
    e->listener = listener;
  } else {
    ClickEntry entry;
    entry.view = self;
    entry.listener = listener;
    ClickRegistry().emplace(self, entry);
  }
  return Value{};
}

// performClick()：点击语义——桥接层派发登记的 guest listener.onClick(View)
// （docs 设计："监听器派发归桥接层"）；无监听器走 AOSP 常量语义返回 true。
Value ViewPerformClick(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  VObject* listener = FindClickListener(self);
  if (listener != nullptr) {
    Value av{};
    av.ref = self;
    if (!CallVirtual(state, listener, "onClick", {"Landroid/view/View;"}, "V", &av, 1, nullptr)) {
      *ok = false;
      return Value{};
    }
  }
  Value r{};
  r.i = 1;
  return r;
}

Value ViewRemoveCallbacks(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = 1;
  return r;
}

// setOnLongClickListener(OnLongClickListener)：桥接缝存储（listener==null 清除）。
Value ViewSetOnLongClickListener(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok) {
  (void)state;
  *ok = true;
  VObject* listener = nullptr;
  if (n >= 1 && args[0].ref != nullptr) listener = reinterpret_cast<VObject*>(args[0].ref);
  EnsureClickRootsRegistered();
  ClickEntry* e = FindClickEntry(self);
  if (e != nullptr) {
    e->long_listener = listener;
  } else {
    ClickEntry entry;
    entry.view = self;
    entry.long_listener = listener;
    ClickRegistry().emplace(self, entry);
  }
  return Value{};
}

// performLongClick()：派发登记的 guest OnLongClickListener.onLongClick(View)；
// 无监听器返回 false（AOSP View.performLongClick 常量语义）。
Value ViewPerformLongClick(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  VObject* listener = FindLongClickListener(self);
  Value r{};
  if (listener == nullptr) return r;
  Value av{};
  av.ref = self;
  if (!CallVirtual(state, listener, "onLongClick", {"Landroid/view/View;"}, "Z", &av, 1, &r)) {
    *ok = false;
    return Value{};
  }
  return r;
}

// addTextChangedListener(TextWatcher)：桥接缝存储（GC 外部根见 MarkClickListenerRoots）。
Value TextViewAddTextWatcher(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  EnsureClickRootsRegistered();
  ClickEntry* e = FindClickEntry(self);
  if (e == nullptr) {
    ClickEntry entry;
    entry.view = self;
    entry.text_watchers.push_back(args[0].ref);
    ClickRegistry().emplace(self, entry);
    return Value{};
  }
  auto& watchers = e->text_watchers;
  if (std::find(watchers.begin(), watchers.end(), args[0].ref) == watchers.end()) {
    watchers.push_back(args[0].ref);
  }
  return Value{};
}

Value TextViewRemoveTextWatcher(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)state;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  ClickEntry* e = FindClickEntry(self);
  if (e == nullptr) return Value{};
  auto& watchers = e->text_watchers;
  watchers.erase(std::remove(watchers.begin(), watchers.end(), args[0].ref), watchers.end());
  return Value{};
}

// setText 后的 TextWatcher 三回调（AOSP sendOnTextChanged 口径；start/before/
// count 以整串替换近似）。回调异常按诊断面吞掉，不打断后续 setText 语义。
void NotifyGuestTextWatchers(VMState& state, VObject* view, ObjHeader* text) {
  ClickEntry* e = FindClickEntry(view);
  if (e == nullptr || e->text_watchers.empty()) return;
  std::vector<ObjHeader*> watchers = e->text_watchers;  // 回调中可能改表
  int32_t len = 0;
  if (text != nullptr && text->klass != nullptr &&
      text->klass->descriptor == "Ljava/lang/String;") {
    len = static_cast<VString*>(text)->length;
  }
  for (ObjHeader* w : watchers) {
    if (w == nullptr) continue;
    VObject* watcher = reinterpret_cast<VObject*>(w);
    Value before[4] = {};
    before[0].ref = text;
    before[1].i = 0;
    before[2].i = 0;
    before[3].i = len;
    CallVirtual(state, watcher, "beforeTextChanged",
                {"Ljava/lang/CharSequence;", "I", "I", "I"}, "V", before, 4, nullptr);
    if (state.HasPendingException()) state.ClearException();
    Value changed[4] = {};
    changed[0].ref = text;
    changed[1].i = 0;
    changed[2].i = 0;
    changed[3].i = len;
    CallVirtual(state, watcher, "onTextChanged",
                {"Ljava/lang/CharSequence;", "I", "I", "I"}, "V", changed, 4, nullptr);
    if (state.HasPendingException()) state.ClearException();
    Value after[1] = {};
    after[0].ref = text;
    // Editable 面以 String 承载（VM 文本实现为 String；应用侧按 CharSequence
    // 使用，实测 androidx/自定义 TextWatcher 均只读 toString）。
    CallVirtual(state, watcher, "afterTextChanged", {"Landroid/text/Editable;"}, "V", after, 1,
                nullptr);
    if (state.HasPendingException()) state.ClearException();
  }
}

Value ViewPost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  *ok = true;
  Value r{};
  r.i = 0;
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "post: Runnable == null");
    *ok = false;
    return r;
  }
  // AOSP View.post：未 attach 走 RunQueue（attach 时执行），已 attach 投
  // AttachInfo.mHandler。本 VM 未实现 RunQueue，统一投主线程 Handler——
  // 语义可观察结果一致（UI 线程执行），且不会像旧实现那样静默丢弃。
  VClass* handler_cls =
      state.linker != nullptr ? state.linker->FindClass("Landroid/os/Handler;") : nullptr;
  if (handler_cls == nullptr) {
    *ok = false;
    return r;
  }
  VObject* handler = state.linker->AllocObject(handler_cls);
  if (handler == nullptr) {
    ThrowOOM(state, "View.post handler");
    *ok = false;
    return r;
  }
  bool lok = true;
  Value looper = LooperGetMainLooper(state, nullptr, nullptr, 0, &lok);
  if (!lok || looper.ref == nullptr) {
    *ok = false;
    return r;
  }
  bool hok = true;
  Value larg[1] = {};
  larg[0].ref = looper.ref;
  HandlerInitLooper(state, handler, larg, 1, &hok);
  if (!hok) {
    *ok = false;
    return r;
  }
  if (n >= 2) {
    Value pr = HandlerPostDelayed(state, handler, args, n, ok);
    return pr;
  }
  return HandlerPost(state, handler, args, n, ok);
}

// animate()：返回绑定 self 的 lib ViewPropertyAnimator（链式 setter 即时落值；
// VM 无帧泵，动画按"立即到达终态"近似）。
Value ViewAnimate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  bool tok = true;
  Value self_arg{};
  self_arg.ref = self;
  VObject* anim = NewLibObject(state, "Landroid/view/ViewPropertyAnimator;",
                               {"Landroid/view/View;"}, &self_arg, 1, &tok);
  if (!tok) {
    *ok = false;
    return Value{};
  }
  r.ref = anim;
  return r;
}

// findViewById(int)：本 View 及子树（mChildren 递归）按 mId 匹配。
Value ViewFindViewById(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  if (n < 1) return r;
  int32_t target = args[0].i;
#if defined(__ANDROID__)
  if (target == 0x01020002) {
    std::vector<VObject*> st;
    st.push_back(self);
    while (!st.empty()) {
      VObject* cur = st.back();
      st.pop_back();
      if (cur == nullptr) continue;
      int32_t idv = 0;
      if (VField* f = FindInstanceField(cur->klass, "mId")) idv = GetIField(cur, f->offset);
      __android_log_print(ANDROID_LOG_INFO, "DexVmFind", "  node %s id=0x%08x",
                          cur->klass->descriptor.c_str(), idv);
      if (VField* ch = FindInstanceField(cur->klass, "mChildren")) {
        VArray* arr = reinterpret_cast<VArray*>(GetRefField(cur, ch->offset));
        if (arr != nullptr) {
          for (int32_t i = 0; i < arr->length; i++) {
            st.push_back(reinterpret_cast<VObject*>(GetArrRef(arr, i)));
          }
        }
      }
    }
  }
#endif
  std::vector<VObject*> stack;
  stack.push_back(self);
  while (!stack.empty()) {
    VObject* cur = stack.back();
    stack.pop_back();
    if (cur == nullptr) continue;
    // 侧表/子树里可能出现已回收对象（裸指针悬空）：解引用 klass 前先验堆起点，
    // 否则 klass 读到复用内存脏值（实证 klass=0x1 → FindInstanceField SEGV）。
    if (state.heap == nullptr || !state.heap->IsHeapStart(cur) || cur->klass == nullptr) {
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "DexVmFind",
                          "BAD node cur=%p on %s target=0x%08x", static_cast<void*>(cur),
                          self != nullptr && self->klass != nullptr
                              ? self->klass->descriptor.c_str()
                              : "?",
                          target);
#endif
      continue;
    }
    VField* id_f = FindInstanceField(cur->klass, "mId");
    if (id_f != nullptr && target != -1 && GetIField(cur, id_f->offset) == target) {
      r.ref = cur;
#if defined(__ANDROID__)
      if (target == 0x01020002) {
        __android_log_print(ANDROID_LOG_INFO, "DexVmFind", "hit 0x01020002 -> %s",
                            cur->klass->descriptor.c_str());
      }
#endif
      return r;
    }
    VField* ch_f = FindInstanceField(cur->klass, "mChildren");
    if (ch_f != nullptr) {
      VArray* arr = reinterpret_cast<VArray*>(GetRefField(cur, ch_f->offset));
      if (arr != nullptr) {
        for (int32_t i = arr->length - 1; i >= 0; i--) {
          ObjHeader* ref = GetArrRef(arr, i);
          if (ref != nullptr) stack.push_back(reinterpret_cast<VObject*>(ref));
        }
      }
    }
  }
#if defined(__ANDROID__)
  if (target == 0x01020002) {
    __android_log_print(ANDROID_LOG_INFO, "DexVmFind", "miss 0x01020002 on %s",
                        self->klass->descriptor.c_str());
  } else if (target != -1) {
    __android_log_print(ANDROID_LOG_INFO, "DexVmFind", "MISS 0x%08x on %s", target,
                        self->klass->descriptor.c_str());
  }
#endif
  return r;
}

// combineMeasuredStates(int,int)：静态合并（AOSP：位或）。
Value ViewCombineMeasuredStates(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  r.i = (n >= 2) ? (args[0].i | args[1].i) : 0;
  return r;
}

// resolveSize(int,int)：静态 MeasureSpec 收敛（AOSP View.resolveSize 同口径）。
Value ViewResolveSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 2) return r;
  int32_t size = args[0].i;
  int32_t spec = args[1].i;
  int32_t spec_mode = spec & ~0x3fffffff;
  int32_t spec_size = spec & 0x3fffffff;
  switch (spec_mode) {
    case 0x40000000:  // EXACTLY
      r.i = spec_size;
      break;
    case static_cast<int32_t>(0x80000000u):  // AT_MOST
      r.i = size < spec_size ? size : spec_size;
      break;
    default:
      r.i = size;
      break;
  }
  return r;
}

// ---- ViewGroup 长尾面 ----

Value VGSetClipChildren(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) SetViewClipChildren(self, args[0].i != 0);
  return Value{};
}

Value VGGetClipChildren(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = GetViewClipChildren(self) ? 1 : 0;
  return r;
}

Value VGSetClipToPadding(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) SetViewClipToPadding(self, args[0].i != 0);
  return Value{};
}

Value VGGetClipToPadding(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = GetViewClipToPadding(self) ? 1 : 0;
  return r;
}

Value VGGetPaddingLeft(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mPaddingLeft");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value VGGetPaddingTop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mPaddingTop");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value VGGetPaddingRight(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mPaddingRight");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

Value VGGetPaddingBottom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VField* f = FindInstanceField(self->klass, "mPaddingBottom");
  if (f != nullptr) r.i = GetIField(self, f->offset);
  return r;
}

// removeView(View)：从 mChildren 移除（保留序）。
Value VGRemoveView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VField* f = FindInstanceField(self->klass, "mChildren");
  if (f == nullptr) return Value{};
  VArray* old = reinterpret_cast<VArray*>(GetRefField(self, f->offset));
  if (old == nullptr) return Value{};
  int32_t count = old->length;
  int32_t idx = -1;
  for (int32_t i = 0; i < count; i++) {
    if (GetArrRef(old, i) == args[0].ref) {
      idx = i;
      break;
    }
  }
  if (idx < 0) return Value{};
  // AOSP：移除后 child.mParent = null。
  if (VObject* rc = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref))) {
    if (VField* pf = FindInstanceField(rc->klass, "mParent")) SetRefField(rc, pf->offset, nullptr);
  }
  VClass* view_cls = state.linker->FindClass("Landroid/view/View;");
  VClass* arr_cls = view_cls != nullptr ? state.linker->FindArrayClass(view_cls) : nullptr;
  VArray* arr = arr_cls != nullptr ? state.linker->AllocArray(arr_cls, count - 1) : nullptr;
  if (arr == nullptr) return Value{};
  for (int32_t i = 0, j = 0; i < count; i++) {
    if (i != idx) SetArrRef(arr, j++, GetArrRef(old, i));
  }
  SetRefField(self, f->offset, reinterpret_cast<ObjHeader*>(arr));
  return Value{};
}

// getChildMeasureSpec(int,int,int)：静态（AOSP 同口径）。
Value VGGetChildMeasureSpec(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n < 3) return r;
  int32_t spec = args[0].i;
  int32_t padding = args[1].i;
  int32_t child_dim = args[2].i;
  int32_t spec_mode = spec & ~0x3fffffff;
  int32_t spec_size = spec & 0x3fffffff;
  int32_t size = spec_size - padding;
  if (size < 0) size = 0;
  if (child_dim >= 0) {
    r.i = (child_dim & 0x3fffffff) | 0x40000000;  // EXACTLY
    return r;
  }
  if (spec_mode == 0) {
    // AOSP：父 UNSPECIFIED 时子 MATCH_PARENT/WRAP_CONTENT 均为 UNSPECIFIED(0)
    r.i = 0;
    return r;
  }
  if (child_dim == -1) {
    r.i = size | 0x40000000;  // MATCH_PARENT -> EXACTLY(剩余)
    return r;
  }
  r.i = size | static_cast<int32_t>(0x80000000u);  // WRAP_CONTENT -> AT_MOST(剩余)
  return r;
}

// measureChild(View,int,int)：AOSP ViewGroup.measureChild（无 margin 版）。
Value VGMeasureChild(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 3 || args[0].ref == nullptr) return Value{};
  VObject* child = reinterpret_cast<VObject*>(args[0].ref);
  int32_t pad_h = 0;
  int32_t pad_v = 0;
  VField* f = FindInstanceField(self->klass, "mPaddingLeft");
  if (f != nullptr) pad_h += GetIField(self, f->offset);
  f = FindInstanceField(self->klass, "mPaddingRight");
  if (f != nullptr) pad_h += GetIField(self, f->offset);
  f = FindInstanceField(self->klass, "mPaddingTop");
  if (f != nullptr) pad_v += GetIField(self, f->offset);
  f = FindInstanceField(self->klass, "mPaddingBottom");
  if (f != nullptr) pad_v += GetIField(self, f->offset);
  int32_t lw = -1;
  int32_t lh = -1;
  VField* lp_f = FindInstanceField(child->klass, "mLayoutParams");
  if (lp_f != nullptr) {
    VObject* lp = reinterpret_cast<VObject*>(GetRefField(child, lp_f->offset));
    if (lp != nullptr) {
      VField* wf = FindInstanceField(lp->klass, "width");
      VField* hf = FindInstanceField(lp->klass, "height");
      if (wf != nullptr) lw = GetIField(lp, wf->offset);
      if (hf != nullptr) lh = GetIField(lp, hf->offset);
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
  if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", call, 2, nullptr)) {
    *ok = false;
  }
  return Value{};
}

// ---- android.view.View$MeasureSpec（内建内嵌类）----

Value MSMakeMeasureSpec(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n >= 2) {
    r.i = (args[0].i & 0x3fffffff) | args[1].i;
  }
  return r;
}

Value MSGetMode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n >= 1) r.i = args[0].i & ~0x3fffffff;
  return r;
}

Value MSGetSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  *ok = true;
  Value r{};
  if (n >= 1) r.i = args[0].i & 0x3fffffff;
  return r;
}

// ---- ViewGroup$LayoutParams / $MarginLayoutParams / LinearLayout$LayoutParams ----

Value LPInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  // 字段零初始化由分配点负责；构造器不得清整实例区（见 ViewInit 注记）。
  if (n >= 2) {
    VField* wf = FindInstanceField(self->klass, "width");
    VField* hf = FindInstanceField(self->klass, "height");
    if (wf != nullptr) SetIField(self, wf->offset, args[0].i);
    if (hf != nullptr) SetIField(self, hf->offset, args[1].i);
  }
  if (n >= 3) {
    // LinearLayout.LayoutParams(width, height, weight)。漏存 weight 会让
    // 0dp+weight=1 的主内容区永久保持 0 宽/0 高。
    if (VField* wf = FindInstanceField(self->klass, "weight")) {
      SetFField(self, wf->offset, args[2].f);
    }
  }
  return Value{};
}

Value LPInitAttrs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  // 字段零初始化由分配点负责；构造器不得清整实例区（见 ViewInit 注记）。
  VField* wf = FindInstanceField(self->klass, "width");
  VField* hf = FindInstanceField(self->klass, "height");
  if (wf != nullptr) SetIField(self, wf->offset, -2);  // WRAP_CONTENT
  if (hf != nullptr) SetIField(self, hf->offset, -2);
  return Value{};
}

Value LPSetMargins(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 4) return Value{};
  static const char* kNames[4] = {"leftMargin", "topMargin", "rightMargin", "bottomMargin"};
  for (size_t i = 0; i < 4; i++) {
    if (VField* f = FindInstanceField(self->klass, kNames[i])) {
      SetIField(self, f->offset, args[i].i);
    }
  }
  return Value{};
}

Value LPSetMarginStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    if (VField* f = FindInstanceField(self->klass, "leftMargin")) {
      SetIField(self, f->offset, args[0].i);
    }
  }
  return Value{};
}

Value LPSetMarginEnd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    if (VField* f = FindInstanceField(self->klass, "rightMargin")) {
      SetIField(self, f->offset, args[0].i);
    }
  }
  return Value{};
}

Value LPGetMarginStart(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (VField* f = FindInstanceField(self->klass, "leftMargin")) {
    r.i = GetIField(self, f->offset);
  }
  return r;
}

Value LPGetMarginEnd(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  if (VField* f = FindInstanceField(self->klass, "rightMargin")) {
    r.i = GetIField(self, f->offset);
  }
  return r;
}

Value ViewSetFitsSystemWindows(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) SetViewFitsSystemWindows(self, args[0].i != 0);
  return Value{};
}

Value ViewGetFitsSystemWindows(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  result.i = GetViewFitsSystemWindows(self) ? 1 : 0;
  return result;
}

Value ViewSetOnApplyWindowInsetsListener(VMState& state, VObject* self, const Value* args,
                                         size_t n, bool* ok) {
  *ok = true;
  VObject* listener = n >= 1 ? reinterpret_cast<VObject*>(args[0].ref) : nullptr;
  SetViewOnApplyWindowInsetsListener(self, listener);
  if (listener != nullptr && state.heap != nullptr) state.heap->Pin(listener);
  return Value{};
}

Value ViewGetRootWindowInsets(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value result{};
  VClass* klass = state.linker != nullptr
                      ? state.linker->FindClass("Landroid/view/WindowInsets;")
                      : nullptr;
  if (klass == nullptr || !state.linker->InitializeClass(klass, &state)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "DexVmInsets", "WindowInsets class unavailable");
#endif
    state.ClearException();
    return result;
  }
  VObject* insets = state.linker->AllocObject(klass);
  if (insets == nullptr) return result;
  VMethod ctor_probe;
  ctor_probe.name = "<init>";
  ctor_probe.return_type = "V";
  VMethod* ctor = klass->FindInterfaceImpl(&ctor_probe);
  if (ctor == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "DexVmInsets", "WindowInsets ctor unavailable");
#endif
    return result;
  }
  Value call[1] = {};
  call[0].ref = reinterpret_cast<ObjHeader*>(insets);
  Value ignored{};
  if (!InvokeMethod(state, ctor, call, 1, &ignored)) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "DexVmInsets", "WindowInsets ctor failed");
#endif
    state.ClearException();
    return result;
  }
  result.ref = reinterpret_cast<ObjHeader*>(insets);
  return result;
}

Value ViewRequestApplyInsets(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  auto found = g_view_insets_listener.find(self);
  if (found == g_view_insets_listener.end() || found->second == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "DexVmInsets", "request without listener self=%p",
                        static_cast<void*>(self));
#endif
    return Value{};
  }
  VObject* listener = found->second;
  Value insets = ViewGetRootWindowInsets(state, self, nullptr, 0, ok);
  if (!*ok || insets.ref == nullptr) {
#if defined(__ANDROID__)
    __android_log_print(ANDROID_LOG_WARN, "DexVmInsets", "request got null insets");
#endif
    return Value{};
  }
  Value call[2] = {};
  call[0].ref = reinterpret_cast<ObjHeader*>(self);
  call[1] = insets;
  Value result{};
  if (!CallVirtual(state, listener, "onApplyWindowInsets",
                   {"Landroid/view/View;", "Landroid/view/WindowInsets;"},
                   "Landroid/view/WindowInsets;", call, 2, &result)) {
#if defined(__ANDROID__)
    std::string exception = "unknown";
    if (state.pending_exception != nullptr &&
        state.pending_exception->klass != nullptr) {
      exception = state.pending_exception->klass->descriptor;
      for (VClass* k = state.pending_exception->klass; k != nullptr; k = k->super_class) {
        for (const VField& field : k->instance_fields) {
          if (field.name != "detailMessage") continue;
          VString* message = reinterpret_cast<VString*>(
              GetRefField(reinterpret_cast<VObject*>(state.pending_exception),
                          field.offset));
          if (message != nullptr) {
            exception += ": ";
            exception += message->ToModifiedUtf8();
          }
          break;
        }
      }
    }
    __android_log_print(ANDROID_LOG_WARN, "DexVmInsets", "listener dispatch failed %s",
                        exception.c_str());
#endif
    state.ClearException();
  }
  return result;
}

// View.getWindowInsetsController()（API 30）：androidx WindowInsetsControllerCompat
// Impl30 直接 .show()——恒非 null（每次新 no-op 控制器）。
Value ViewGetWindowInsetsController(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VClass* k = state.linker != nullptr
                  ? state.linker->FindClass("Landroid/view/WindowInsetsControllerImpl;")
                  : nullptr;
  if (k == nullptr) return r;
  r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocObject(k));
  return r;
}

// TextView.getFilters()：AOSP 恒非 null（EMPTY_FILTERS）——androidx
// AppCompatTextView 合并过滤器时直接 .length，null 即 NPE（工厂创建失败实证）。
Value TVGetFilters(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  VClass* iface = state.linker != nullptr ? state.linker->FindClass("Landroid/text/InputFilter;")
                                          : nullptr;
  if (iface == nullptr) return r;
  VClass* arr_cls = state.linker->FindArrayClass(iface);
  if (arr_cls == nullptr) return r;
  r.ref = reinterpret_cast<ObjHeader*>(state.linker->AllocArray(arr_cls, 0));
  return r;
}

Value VGGenerateLayoutParams(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  *ok = true;
  Value r{};
  if (self == nullptr || self->klass == nullptr) return r;
  // LP 类：沿类链找最近存在的「容器类$LayoutParams」（TabView 等无自有 LP
  // 的子类回落到 LinearLayout$LayoutParams——直落 ViewGroup$LayoutParams 会丢
  // Margin 面，guest (MarginLayoutParams) 强转 CCE（TabLayout$TabView 实证））。
  VClass* lp = nullptr;
  for (VClass* k = self->klass; k != nullptr && lp == nullptr; k = k->super_class) {
    const std::string& kd = k->descriptor;
    if (kd.empty() || kd.back() != ';') continue;
    lp = state.linker->FindClass(kd.substr(0, kd.size() - 1) + "$LayoutParams;");
  }
  if (lp == nullptr) lp = state.linker->FindClass("Landroid/view/ViewGroup$LayoutParams;");
  if (lp == nullptr) return r;
  VObject* o = state.linker->AllocObject(lp);
  if (o == nullptr) {
    state.ThrowNew("Ljava/lang/OutOfMemoryError;", "generateLayoutParams");
    *ok = false;
    return r;
  }
  bool copied = false;
  for (size_t i = 0; i < n; i++) {
    if (args[i].ref == nullptr) continue;
    VObject* src = reinterpret_cast<VObject*>(args[i].ref);
    static const char* kNames[6] = {"width", "height", "leftMargin", "topMargin",
                                    "rightMargin", "bottomMargin"};
    for (const char* name : kNames) {
      VField* mf = FindInstanceField(o->klass, name);
      VField* smf = FindInstanceField(src->klass, name);
      if (mf != nullptr && smf != nullptr) {
        SetIField(o, mf->offset, GetIField(src, smf->offset));
        copied = true;
      }
    }
  }
  if (!copied) {
    // 无参形（generateDefaultLayoutParams）：AOSP 容器默认 WRAP_CONTENT。
    VField* wf = FindInstanceField(o->klass, "width");
    VField* hf = FindInstanceField(o->klass, "height");
    if (wf != nullptr) SetIField(o, wf->offset, -2);
    if (hf != nullptr) SetIField(o, hf->offset, -2);
  }
  r.ref = o;
  return r;
}

Value VGCheckLayoutParams(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  Value r{};
  if (self == nullptr || self->klass == nullptr || n < 1 || args[0].ref == nullptr) {
    r.i = 0;
    return r;
  }
  // AOSP checkLayoutParams：p 是否为容器的 LP 类型——沿类链找最近的
  // 「容器类$LayoutParams」（与 VGGenerateLayoutParams 同口径），并接受其子类。
  VObject* p = reinterpret_cast<VObject*>(args[0].ref);
  VClass* expected = nullptr;
  for (VClass* k = self->klass; k != nullptr && expected == nullptr; k = k->super_class) {
    const std::string& kd = k->descriptor;
    if (kd.empty() || kd.back() != ';') continue;
    expected = state.linker->FindClass(kd.substr(0, kd.size() - 1) + "$LayoutParams;");
  }
  bool fits = false;
  if (p != nullptr && p->klass != nullptr) {
    if (expected == nullptr) {
      fits = true;  // 无约定类型：宽容
    } else {
      for (VClass* c = p->klass; c != nullptr; c = c->super_class) {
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

Value LPInitCopy(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  // 字段零初始化由分配点负责；构造器不得清整实例区（见 ViewInit 注记）。
  if (n >= 1 && args[0].ref != nullptr) {
    VObject* src = reinterpret_cast<VObject*>(args[0].ref);
    static const char* kNames[6] = {"width", "height", "leftMargin", "topMargin",
                                    "rightMargin", "bottomMargin"};
    for (const char* name : kNames) {
      VField* mf = FindInstanceField(self->klass, name);
      VField* smf = FindInstanceField(src->klass, name);
      if (mf != nullptr && smf != nullptr) {
        SetIField(self, mf->offset, GetIField(src, smf->offset));
      }
    }
  }
  return Value{};
}

// ---- android.util.Log ----

// View.postOnAnimation：主线程帧回调（AOSP Choreographer 面）。VM 单协程泵下
// 等价 post 到主 Looper（view.post 语义；帧边界由泵点推进）。
Value ViewPostOnAnimation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return ViewPost(state, self, args, n, ok);
}

namespace {
Value LogPrint(VMState& state, VObject* self, const Value* args, size_t n, bool* ok, char level) {
  (void)state;
  (void)self;
  *ok = true;
  std::string tag = n >= 1 ? Mutf8Arg(args[0]) : "";
  std::string msg = n >= 2 ? Mutf8Arg(args[1]) : "";
  std::fprintf(stderr, "%c/%s: %s\n", level, tag.c_str(), msg.c_str());
  std::fflush(stderr);
#if defined(__ANDROID__)
  // 设备诊断面：guest Log.* 同步落 logcat（stderr 在 Android app 进程被丢弃，
  // 缺口归因需要 guest 侧日志可见）。
  int prio = level == 'V' ? ANDROID_LOG_VERBOSE
             : level == 'D' ? ANDROID_LOG_DEBUG
             : level == 'I' ? ANDROID_LOG_INFO
             : level == 'W' ? ANDROID_LOG_WARN
                            : ANDROID_LOG_ERROR;
  __android_log_print(prio, tag.c_str(), "%s", msg.c_str());
#endif
  Value r{};
  r.i = 0;
  return r;
}

}  // namespace
Value LogD(VMState& s, VObject* o, const Value* a, size_t n, bool* ok) {
  return LogPrint(s, o, a, n, ok, 'D');
}
Value LogI(VMState& s, VObject* o, const Value* a, size_t n, bool* ok) {
  return LogPrint(s, o, a, n, ok, 'I');
}
Value LogW(VMState& s, VObject* o, const Value* a, size_t n, bool* ok) {
  return LogPrint(s, o, a, n, ok, 'W');
}
Value LogE(VMState& s, VObject* o, const Value* a, size_t n, bool* ok) {
  return LogPrint(s, o, a, n, ok, 'E');
}
Value LogV(VMState& s, VObject* o, const Value* a, size_t n, bool* ok) {
  return LogPrint(s, o, a, n, ok, 'V');
}

// AOSP Log.getStackTraceString(Throwable)：printStackTrace 输出收集为字符串
// （StringWriter + PrintWriter lib 缝，AOSP 实现形状）；null -> ""。
Value LogGetStackTraceString(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)self;
  Value r{};
  if (n < 1 || args[0].ref == nullptr) {
    r.ref = state.linker->AllocString(u"");
    *ok = true;
    return r;
  }
  VObject* tr = reinterpret_cast<VObject*>(args[0].ref);
  bool tok = true;
  Value cap{};
  cap.i = 256;
  VObject* sw = NewLibObject(state, "Ljava/io/StringWriter;", {"I"}, &cap, 1, &tok);
  if (!tok || sw == nullptr) {
    *ok = false;
    return Value{};
  }
  Value w_arg{};
  w_arg.ref = sw;
  VObject* pw =
      NewLibObject(state, "Ljava/io/PrintWriter;", {"Ljava/io/Writer;"}, &w_arg, 1, &tok);
  if (!tok || pw == nullptr) {
    *ok = false;
    return Value{};
  }
  Value pw_arg{};
  pw_arg.ref = pw;
  if (!CallVirtual(state, tr, "printStackTrace", {"Ljava/io/PrintWriter;"}, "V", &pw_arg, 1,
                   nullptr)) {
    *ok = false;
    return Value{};
  }
  if (!CallVirtual(state, pw, "flush", {}, "V", nullptr, 0, nullptr)) {
    *ok = false;
    return Value{};
  }
  Value out{};
  if (!CallVirtual(state, sw, "toString", {}, "Ljava/lang/String;", nullptr, 0, &out)) {
    *ok = false;
    return Value{};
  }
  *ok = true;
  return out;
}

std::vector<std::string> ProjectGuestSpinnerItems(VMState& state, VObject* view,
                                                 int32_t* selected_position) {
  if (selected_position != nullptr) *selected_position = -1;
  if (view == nullptr || selected_position == nullptr) return {};
  if (VField* selected = FindInstanceField(view->klass, "mSelectedPosition")) {
    *selected_position = GetIField(view, selected->offset);
  }
  VField* adapter_field = FindInstanceField(view->klass, "mAdapter");
  VObject* adapter = adapter_field != nullptr
                         ? reinterpret_cast<VObject*>(GetRefField(view, adapter_field->offset))
                         : nullptr;
  if (adapter == nullptr) return {};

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
    if (!CallVirtual(state, adapter, "getItem", {"I"}, "Ljava/lang/Object;", &index, 1,
                     &item) ||
        state.HasPendingException()) {
      state.ClearException();
      break;
    }
    VObject* value = reinterpret_cast<VObject*>(item.ref);
    VString* text = nullptr;
    if (value != nullptr &&
        value->klass->descriptor != "Ljava/lang/String;") {
      Value rendered{};
      if (CallVirtual(state, value, "toString", {}, "Ljava/lang/String;", nullptr, 0,
                      &rendered) &&
          !state.HasPendingException()) {
        text = reinterpret_cast<VString*>(rendered.ref);
      } else {
        state.ClearException();
      }
    } else {
      text = reinterpret_cast<VString*>(value);
    }
    labels.push_back(text != nullptr ? text->ToModifiedUtf8() : "");
  }
  return labels;
}


}  // namespace dexvm::runtime

// ---- 点击回灌通路（bridge/ui_bridge_input.h 实现体）----
// host 点击 -> viewId -> guest listener 注入 -> onClick(View) 派发。
// 注：登记表在本 TU 的匿名段（dexvm::runtime 之上）；活会话才触 guest 堆。
namespace dexvm::bridge {

using dexvm::runtime::CallVirtual;
using dexvm::runtime::ClickEntry;
using dexvm::runtime::ClickRegistry;
using dexvm::runtime::FindClickEntry;
using dexvm::runtime::FindClickListener;
using dexvm::runtime::FindLongClickListener;
using dexvm::runtime::FindInstanceField;
using dexvm::runtime::GetIField;
using dexvm::runtime::ObjHeader;
using dexvm::runtime::Value;
using dexvm::runtime::VField;
using dexvm::runtime::VMState;
using dexvm::runtime::VObject;
using dexvm::runtime::VString;

void NoteGuestView(VObject* view, uint32_t object_id) {
  if (view == nullptr) return;
  dexvm::runtime::EnsureClickRootsRegistered();
  auto& reg = ClickRegistry();
  auto it = reg.find(view);
  if (it == reg.end()) {
    ClickEntry entry;
    entry.view = view;
    it = reg.emplace(view, entry).first;
  }
  it->second.object_id = object_id;  // 快照复算同一指针身份，刷新 handle id
  it->second.seen_gen = dexvm::runtime::ClickGen();
}

// 快照 walk 边界：walk 内 NoteGuestView 刷新 seen_gen；walk 结束后只保留
// 最近 kKeepGens 个代号内见过的条目（RecyclerView 复用视图在回收/再绑定期
// 间不会丢 listener；彻底离树的旧视图随条目删除一起解除 GC 根）。
void BeginGuestSnapshotWalk() {
  ++dexvm::runtime::ClickGen();
  dexvm::runtime::EnsureClickRootsRegistered();
}

void EndGuestSnapshotWalk() {
  constexpr uint64_t kKeepGens = 600;
  auto& reg = ClickRegistry();
  const uint64_t gen = dexvm::runtime::ClickGen();
  for (auto it = reg.begin(); it != reg.end();) {
    if (gen > it->second.seen_gen && gen - it->second.seen_gen > kKeepGens) {
      it = reg.erase(it);
    } else {
      ++it;
    }
  }
}

bool HasGuestClickListener(VObject* view) {
  if (view == nullptr) return false;
  if (FindClickListener(view) != nullptr) return true;
  // CompoundButton 族（CheckBox/RadioButton/ToggleButton 等）：点击语义由
  // performClick 覆写承载（toggle + OnCheckedChangeListener），没有
  // OnClickListener 也必须是宿主可点击节点（AOSP isClickable 语义投影）。
  // 仅限真正带 checked 状态的复合按钮（RadioGroup 也有同名 listener 字段，
  // 但它是容器不是可勾选控件）。
  if (FindInstanceField(view->klass, "mChecked") != nullptr) {
    if (VField* f = FindInstanceField(view->klass, "mOnCheckedChangeListener")) {
      return GetRefField(view, f->offset) != nullptr;
    }
  }
  return false;
}

size_t GuestClickListenerCount() {
  size_t count = 0;
  for (const auto& kv : ClickRegistry()) {
    if (kv.second.listener != nullptr) count++;
  }
  return count;
}

void ClearGuestClickListeners() {
  ClickRegistry().clear();
  dexvm::runtime::ResetViewStateRegistries();  // selected/activated/rotation/desc 侧表
}

namespace {
// 只派发当前快照树内的活视图（见 ClickEntry::seen_gen 注释）。
bool IsLiveClickEntry(const ClickEntry& e) {
  return e.view != nullptr && e.seen_gen == dexvm::runtime::ClickGen();
}
}  // namespace

namespace {

// 可派发点击语义 = 点击监听器 或 工具栏导航监听器（Toolbar.performClick 覆写
// 会把导航点击派发到 setNavigationOnClickListener 的 listener）。
bool HasGuestDispatchListener(VObject* view) {
  if (HasGuestClickListener(view)) return true;
  VField* nav = FindInstanceField(view->klass, "mNavigationClickListener");
  return nav != nullptr && GetRefField(view, nav->offset) != nullptr;
}

// 命中 guest view 后按 AOSP 触摸语义派发：落到不可点击子 View 的触摸会被
// 父链上可点击的祖先消费（子 View 不消费 DOWN）。宿主快照节点可能只是行内
// 文本（如“重新加载”），监听器挂在容器行上；命中节点无监听时沿 mParent
// 上溯到最近的可点击祖先，onClick 收到该祖先（performClick(this)）。
std::string DispatchGuestClick(VMState* vm_state, VObject* target, const std::string& key) {
  VObject* click_target = target;
  for (int depth = 0; click_target != nullptr && depth < 64 &&
                      !HasGuestDispatchListener(click_target);
       depth++) {
    VField* pf = FindInstanceField(click_target->klass, "mParent");
    click_target =
        pf != nullptr ? reinterpret_cast<VObject*>(GetRefField(click_target, pf->offset)) : nullptr;
  }
  if (click_target == nullptr || !HasGuestDispatchListener(click_target)) {
    return "dispatched " + key + " listener=0";
  }
  // AOSP 触摸口径：performClick()——CompoundButton 族在覆写里 toggle 并通知
  // OnCheckedChangeListener，普通 View 的 View.performClick 再派发
  // setOnClickListener 登记的 guest listener。直接调 listener.onClick 会跳过
  // CheckBox/RadioButton 的选中态语义。
  if (!CallVirtual(*vm_state, click_target, "performClick", {}, "Z", nullptr, 0, nullptr)) {
    std::string diag = "dispatch-error " + key;
    if (vm_state->HasPendingException() && vm_state->pending_exception != nullptr) {
      dexvm::runtime::ObjHeader* ex = vm_state->pending_exception;
      if (ex->klass != nullptr) {
        diag += " " + ex->klass->descriptor;
        for (dexvm::runtime::VClass* k = ex->klass; k != nullptr; k = k->super_class) {
          bool found = false;
          for (auto& f : k->instance_fields) {
            if (f.name != "detailMessage") continue;
            dexvm::runtime::ObjHeader* msg = nullptr;
            std::memcpy(&msg, reinterpret_cast<dexvm::runtime::VObject*>(ex)->field_data() +
                                 f.offset,
                        sizeof(msg));
            if (msg != nullptr) {
              diag += ": " + static_cast<dexvm::runtime::VString*>(msg)->ToModifiedUtf8();
            }
            found = true;
            break;
          }
          if (found) break;
        }
      }
      vm_state->ClearException();
    }
    return diag;
  }
  return "dispatched " + key + " listener=1";
}

}  // namespace

std::string InjectGuestClick(VMState* vm_state, int32_t view_id) {
  // 会话外（设备侧宿主点击时 guest VM 通常已收场）：只回通路状态，不触 guest 堆。
  if (vm_state == nullptr) {
    return "channel-ok viewId=" + std::to_string(view_id) + " guest-session=absent";
  }
  // viewId -> 登记的 guest view（mId 实时匹配；只认当前快照树内活视图）
  VObject* target = nullptr;
  for (auto& kv : ClickRegistry()) {
    const ClickEntry& e = kv.second;
    if (!IsLiveClickEntry(e)) continue;
    VField* f = FindInstanceField(e.view->klass, "mId");
    if (f != nullptr && GetIField(e.view, f->offset) == view_id) {
      target = e.view;
      break;
    }
  }
  if (target == nullptr) {
    return "no-view viewId=" + std::to_string(view_id);
  }
  return DispatchGuestClick(vm_state, target, "viewId=" + std::to_string(view_id));
}

std::string InjectGuestObjectClick(VMState* vm_state, uint32_t object_id) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) + " guest-session=absent";
  }
  // object_id 是快照 handle 的 guest View 身份（mId 为 0 的视图无法按 id 寻址：
  // 多个无 id View 都会命中同一条 mId==0 记录，派发到已被回收的监听器）。
  VObject* target = nullptr;
  for (auto& kv : ClickRegistry()) {
    const ClickEntry& e = kv.second;
    if (IsLiveClickEntry(e) && e.object_id == object_id) {
      target = e.view;
      break;
    }
  }
  if (target == nullptr) {
    return "no-view objectId=" + std::to_string(object_id);
  }
  return DispatchGuestClick(vm_state, target, "objectId=" + std::to_string(object_id));
}

namespace {

VObject* FindLiveViewByObjectId(uint32_t object_id) {
  for (auto& kv : ClickRegistry()) {
    const ClickEntry& e = kv.second;
    if (IsLiveClickEntry(e) && e.object_id == object_id) return e.view;
  }
  return nullptr;
}

}  // namespace

std::string InjectGuestObjectFocus(VMState* vm_state, uint32_t object_id, bool focused) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) {
    return "no-view objectId=" + std::to_string(object_id);
  }
  if (focused) {
    bool ok = RequestViewFocus(*vm_state, target);
    return std::string("dispatched objectId=") + std::to_string(object_id) +
           " focus=1 accepted=" + (ok ? "1" : "0");
  }
  ClearViewFocus(*vm_state);
  return "dispatched objectId=" + std::to_string(object_id) + " focus=0";
}

namespace {

std::u16string Utf8ToUtf16Local(const std::string& s) {
  std::u16string out;
  out.reserve(s.size());
  size_t i = 0;
  while (i < s.size()) {
    uint32_t cp = static_cast<unsigned char>(s[i]);
    if (cp < 0x80) {
      out.push_back(static_cast<char16_t>(cp));
      i += 1;
    } else if ((cp & 0xE0) == 0xC0 && i + 1 < s.size()) {
      cp = ((cp & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
      out.push_back(static_cast<char16_t>(cp));
      i += 2;
    } else if ((cp & 0xF0) == 0xE0 && i + 2 < s.size()) {
      cp = ((cp & 0x0F) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
           (static_cast<unsigned char>(s[i + 2]) & 0x3F);
      out.push_back(static_cast<char16_t>(cp));
      i += 3;
    } else if ((cp & 0xF8) == 0xF0 && i + 3 < s.size()) {
      cp = ((cp & 0x07) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
           ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
           (static_cast<unsigned char>(s[i + 3]) & 0x3F);
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
      i += 4;
    } else {
      i += 1;  // 非法字节跳过（宿主输入为合法 UTF-8）
    }
  }
  return out;
}

}  // namespace

std::string InjectGuestObjectAdapterClick(VMState* vm_state, uint32_t object_id,
                                         int32_t position, int64_t row_id) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " adapter-position=" + std::to_string(position) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) {
    return "no-view objectId=" + std::to_string(object_id);
  }
  Value args[2] = {};
  args[0].i = position;
  args[1].l = row_id;
  Value handled{};
  if (CallVirtual(*vm_state, target, "onHostItemClick", {"I", "J"}, "Z", args, 2,
                  &handled) &&
      handled.i != 0) {
    return "dispatched objectId=" + std::to_string(object_id) +
           " item-position=" + std::to_string(position);
  }
  if (vm_state->HasPendingException()) vm_state->ClearException();
  return DispatchGuestClick(vm_state, target,
                            "objectId=" + std::to_string(object_id) +
                                " adapter-position=" + std::to_string(position));
}

std::string InjectGuestObjectAdapterSelection(VMState* vm_state, uint32_t object_id,
                                             int32_t position) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) +
           " selection-position=" + std::to_string(position) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.i = position;
  Value handled{};
  if (!CallVirtual(*vm_state, target, "onHostItemSelected", {"I"}, "Z", &arg, 1,
                   &handled)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) +
         " item-selected=" + std::to_string(position) +
         " handled=" + (handled.i != 0 ? "1" : "0");
}

std::string InjectGuestObjectLongClick(VMState* vm_state, uint32_t object_id) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  Value r{};
  if (!CallVirtual(*vm_state, target, "performLongClick", {}, "Z", nullptr, 0, &r)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) + " long=" + (r.i != 0 ? "1" : "0");
}

std::string InjectGuestObjectText(VMState* vm_state, uint32_t object_id,
                                  const std::string& text) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  VString* s = vm_state->linker->AllocString(Utf8ToUtf16Local(text));
  if (s == nullptr) return "alloc-error objectId=" + std::to_string(object_id);
  Value arg{};
  arg.ref = reinterpret_cast<ObjHeader*>(s);
  // setText 内建 intrinsic 会同步通知 TextWatcher（before/on/after 三回调）。
  if (!CallVirtual(*vm_state, target, "setText", {"Ljava/lang/CharSequence;"}, "V", &arg, 1,
                   nullptr)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) + " text-len=" +
         std::to_string(text.size());
}

std::string InjectGuestObjectSeek(VMState* vm_state, uint32_t object_id, int32_t progress,
                                  int32_t phase) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  bool ok = false;
  if (phase == 1) {
    ok = CallVirtual(*vm_state, target, "onHostStartTrackingTouch", {}, "V", nullptr, 0, nullptr);
  } else if (phase == 2) {
    ok = CallVirtual(*vm_state, target, "onHostStopTrackingTouch", {}, "V", nullptr, 0, nullptr);
  } else {
    Value arg{};
    arg.i = progress;
    ok = CallVirtual(*vm_state, target, "onHostProgressChanged", {"I"}, "V", &arg, 1, nullptr);
    if (!ok) {
      if (vm_state->HasPendingException()) vm_state->ClearException();
      // 非 SeekBar 目标（无 lib 回灌方法）退化为程序化 setProgress。
      ok = CallVirtual(*vm_state, target, "setProgress", {"I"}, "V", &arg, 1, nullptr);
    }
  }
  if (!ok) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id) + " phase=" +
           std::to_string(phase);
  }
  return "dispatched objectId=" + std::to_string(object_id) + " seek-phase=" +
         std::to_string(phase) + " value=" + std::to_string(progress);
}

bool HasGuestLongClickListener(VObject* view) {
  if (view == nullptr) return false;
  return FindLongClickListener(view) != nullptr;
}

std::string InjectGuestObjectRating(VMState* vm_state, uint32_t object_id,
                                    int32_t milli_rating) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.f = static_cast<float>(milli_rating) / 1000.0f;
  if (!CallVirtual(*vm_state, target, "onHostRatingChanged", {"F"}, "V", &arg, 1, nullptr)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) + " rating-milli=" +
         std::to_string(milli_rating);
}

std::string InjectGuestObjectDrawer(VMState* vm_state, uint32_t object_id, bool open) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.i = open ? 1 : 0;
  if (!CallVirtual(*vm_state, target, "onHostDrawerStateChanged", {"Z"}, "V", &arg, 1,
                   nullptr)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) + " drawer-open=" +
         (open ? "1" : "0");
}

std::string InjectGuestObjectMenuClick(VMState* vm_state, uint32_t object_id, int32_t index) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  Value arg{};
  arg.i = index;
  if (!CallVirtual(*vm_state, target, "onHostMenuItemClick", {"I"}, "V", &arg, 1, nullptr)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id) + " index=" +
           std::to_string(index);
  }
  return "dispatched objectId=" + std::to_string(object_id) + " menu-index=" +
         std::to_string(index);
}

std::string InjectGuestObjectFields(VMState* vm_state, uint32_t object_id, int32_t a,
                                    int32_t b, int32_t c) {
  if (vm_state == nullptr) {
    return "channel-ok objectId=" + std::to_string(object_id) + " guest-session=absent";
  }
  VObject* target = FindLiveViewByObjectId(object_id);
  if (target == nullptr) return "no-view objectId=" + std::to_string(object_id);
  Value args[3] = {};
  args[0].i = a;
  args[1].i = b;
  args[2].i = c;
  if (!CallVirtual(*vm_state, target, "onHostFieldsChanged", {"I", "I", "I"}, "V", args, 3,
                   nullptr)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
    return "dispatch-error objectId=" + std::to_string(object_id);
  }
  return "dispatched objectId=" + std::to_string(object_id) + " fields=" + std::to_string(a) +
         "," + std::to_string(b) + "," + std::to_string(c);
}

std::string InjectGuestObjectPopup(VMState* vm_state, uint32_t token, int32_t kind,
                                   int32_t index) {
  if (vm_state == nullptr) {
    return "channel-ok token=" + std::to_string(token) + " guest-session=absent";
  }
  VObject* target = dexvm::runtime::FindPopupByToken(token);
  if (target == nullptr) return "no-popup token=" + std::to_string(token);
  if (kind == 0) {
    Value arg{};
    arg.i = index;
    if (!CallVirtual(*vm_state, target, "onHostMenuItemClick", {"I"}, "V", &arg, 1, nullptr)) {
      if (vm_state->HasPendingException()) vm_state->ClearException();
      return "dispatch-error token=" + std::to_string(token) + " index=" +
             std::to_string(index);
    }
    return "dispatched token=" + std::to_string(token) + " menu-index=" +
           std::to_string(index);
  }
  // kind=1：宿主外点关闭 —— 通知 guest（OnDismissListener）并摘掉叠加窗口。
  if (!CallVirtual(*vm_state, target, "onHostDismissed", {}, "V", nullptr, 0, nullptr)) {
    if (vm_state->HasPendingException()) vm_state->ClearException();
  }
  dexvm::runtime::DismissPopupWindow(*vm_state, target);
  dexvm::runtime::UnregisterPopup(target);
  return "dispatched token=" + std::to_string(token) + " dismissed";
}

}  // namespace dexvm::bridge
