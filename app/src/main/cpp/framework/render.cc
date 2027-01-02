// 【GMP 多 Carrier】本文件的会话/运行期全局量已随 framework 族一并改为进程级
// 共享（假定同一进程同一时刻只有一个活跃 VM 会话，AppProcessManager 只有单个
// active_id_）；但本文件内的 tl_buf 仍保留 thread_local——它是纯粹的每线程
// 暂存缓冲（字符展开用），不承载会话态，改为共享反而引入不必要的争用。
// guest 渲染管线实现（M4.2，docs 10 章 19.4/19.6；自绘渲染轨已退役）：
//   measure -> layout -> draw -> 缝A draw 命令流（bridge::DrawSink 协议记录，
//   display list 的收敛形态；不再产出像素 FrameBuffer，8x8 字体光栅化下线）。
// View/TextView/ViewGroup/LinearLayout 的公开语义主体在 runtime-libs；这里给
// Canvas、Paint 宿主字体和少量尚缺的容器测量面提供 intrinsic。已有 guest code
// 的同签名方法不会被 intrinsic 覆盖，登记见 RegisterRenderPipeline。
#include "framework/render.h"

#include <chrono>
#include <cstdint>
#include "runtime_lib/diag_log.h"
#include "framework/view_root_runtime.h"

#include <algorithm>
#include <functional>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <new>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(__ANDROID__)
#include <android/bitmap.h>
#include <android/imagedecoder.h>
#include <android/log.h>
#endif

#include "framework/input/ui_bridge_input.h"
#include "core/class_linker.h"
#include "core/bitmap_pixels.h"
#include "framework/intrinsics/framework_api/misc.h"
#include "framework/intrinsics/framework_builtins.h"
#include "framework/intrinsics/framework_api/view.h"
#include "framework/intrinsics/framework_dialog.h"
#include "hostbridge/display_metrics.h"
#include "core/execution_context.h"
#include "core/intrinsic.h"
#include "model/view_diag.h"
#include "core/skia_path_worker.h"
#include "core/object_access.h"
#include "render_contract/draw_model.h"
#include "core/virtual_invoke.h"

// 桥接缝（framework/intrinsics/framework_view.cc 实现体）：setOnClickListener NoOp -> 监听器
// 登记（viewId -> guest listener 注入面，framework/input/ui_bridge_input.h 契约）。
namespace nestvm::runtime {
void ClearGuestLayoutRequested(VMState& state, VObject* v);
bool IsGuestLayoutRequested(VMState& state, VObject* v);
// Drawable 资源侧表（framework/intrinsics/framework_resources_theme.cc）：每 VM 引导清表。
void ResetGuestDrawableResources();
Value ViewSetOnClickListener
(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
ObjHeader* GetViewOverlayObject(VMState& state, VObject* view);
// Activity.addContentView 覆盖层登记（framework/intrinsics/framework_inflate.cc 实现体）
std::vector<VObject*> AddedContentViews(VMState& state, VObject* activity);
// 窗口焦点语义（framework/intrinsics/framework_view.cc 实现体）
void SetGuestWindowFocused(VMState& state, bool focused);
bool DispatchWindowFocusChanged(VMState& state, VObject* view, bool focused);
// 视图 attach / 窗口可见性语义（AOSP dispatchAttachedToWindow）
void SetGuestViewAttached(VMState& state, bool attached);
bool DispatchViewAttached(VMState& state, VObject* view, bool attached);
// ViewTreeObserver 派发（framework/intrinsics/framework_view.cc 实现体）：AOSP performTraversals
// 布局后 dispatchOnGlobalLayout——app 常以此作为内容容器创建闸门。
void DispatchViewTreeGlobalLayout(VMState& state, VObject* root);
bool DispatchViewTreePreDraw(VMState& state, VObject* root);
}  // namespace nestvm::runtime

namespace nestvm::framework {

namespace {

using nestvm::runtime::ClassLinker;
using nestvm::runtime::IntrinsicFn;
using nestvm::runtime::ObjHeader;
using nestvm::runtime::ToIntrinsicSlot;
using nestvm::runtime::Value;
using nestvm::runtime::VArray;
using nestvm::runtime::VClass;
using nestvm::runtime::VField;
using nestvm::runtime::VMethod;
using nestvm::runtime::VObject;
using nestvm::runtime::VMState;
using nestvm::runtime::VString;
using nestvm::runtime::object_access::FindInstanceField;
using nestvm::runtime::object_access::GetArrRef;
using nestvm::runtime::object_access::GetFField;
using nestvm::runtime::object_access::GetIField;
using nestvm::runtime::object_access::GetLField;
using nestvm::runtime::object_access::GetRefField;
using nestvm::runtime::object_access::SetArrRef;
using nestvm::runtime::object_access::SetIField;
using nestvm::runtime::object_access::SetLField;

constexpr uint32_t kAccPublic = 0x1;
constexpr uint32_t kAccPrivate = 0x2;

// View.setMinimumWidth/Height 侧表。不能扩 View 实例区：ViewGroup 的
// mChildren 从 176 开始，扩字段会覆盖真实布局槽并导致 addView 崩溃。
// 虚分发一次（对照 framework/intrinsics/framework_builtins.cc CallVirtual）。
bool CallVirtual(VMState& state, VObject* obj, const char* name, std::vector<std::string> params,
                 const char* ret, const Value* args, size_t n, Value* out) {
  return InvokeVirtualByName(state, obj, name, std::move(params), ret, args, n, out);
}

// ---- View 字段读写（读不到按 0/空，字段面见 framework_builtins） ----

int32_t ViewI(VObject* v, const char* name) {
  VField* f = FindInstanceField(v->klass, name);
  return f != nullptr ? GetIField(v, f->offset) : 0;
}

float ViewF(VObject* v, const char* name) {
  VField* f = FindInstanceField(v->klass, name);
  return f != nullptr ? GetFField(v, f->offset) : 0.0f;
}

ObjHeader* ViewRef(VObject* v, const char* name) {
  VField* f = FindInstanceField(v->klass, name);
  return f != nullptr ? GetRefField(v, f->offset) : nullptr;
}

void SetMeasured(VMState& state, VObject* v, int32_t w, int32_t h) {
  int32_t req_w = w, req_h = h;
  auto min_it = state.guest.view.view_min_sizes.find(v);
  if (min_it != state.guest.view.view_min_sizes.end()) {
    w = std::max(w, min_it->second.first);
    h = std::max(h, min_it->second.second);
  }
  VField* wf = FindInstanceField(v->klass, "mMeasuredWidth");
  VField* hf = FindInstanceField(v->klass, "mMeasuredHeight");
  if (wf != nullptr) SetIField(v, wf->offset, w);
  if (hf != nullptr) SetIField(v, hf->offset, h);
}

// mText（CharSequence 骨架即 VString）-> UTF-16 chars。
VString* ViewText(VObject* v) {
  ObjHeader* s = ViewRef(v, "mText");
  return reinterpret_cast<VString*>(s);
}

VArray* ViewChildren(VObject* v) {
  return reinterpret_cast<VArray*>(ViewRef(v, "mChildren"));
}

// ---- MeasureSpec ----

int32_t ResolveSize(int32_t desired, int32_t spec) {
  int32_t size = GetSpecSize(spec);
  switch (GetSpecMode(spec)) {
    case kExactly:
      return size;
    case kAtMost:
      return desired < size ? desired : size;
    default:
      return desired;
  }
}

// AOSP getDefaultSize(0, spec)：UNSPECIFIED -> 0，否则 specSize。
int32_t DefaultSize(int32_t spec) {
  return GetSpecMode(spec) == kUnspecified ? 0 : GetSpecSize(spec);
}

// ---- guest 方法 intrinsic ----

Value NoOp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  return Value{};
}

// 写 guest View 整型/布尔实例字段（缺失字段时忽略）。
void SetViewI(VObject* v, const char* name, int32_t value) {
  if (v == nullptr || v->klass == nullptr) return;
  if (VField* f = FindInstanceField(v->klass, name)) SetIField(v, f->offset, value);
}

// AOSP View.measure：forceLayout（mLayoutRequested）或 spec 变化且非
// EXACTLY 命中当前尺寸时才进入 onMeasure；无 forceLayout 命中 measure
// cache 时复用上次尺寸；真正执行过 measure 才置 mLayoutRequired。
// 旧实现无条件 onMeasure，宿主每帧 traversal 都会整树重测，
// RecyclerView 布局期绑定触发子 View requestLayout 后会无穷重排。
Value ViewMeasure(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "measure needs 2 specs");
    *ok = false;
    return Value{};
  }
  const int32_t width_spec = args[0].i;
  const int32_t height_spec = args[1].i;
  const bool force_layout =
      ViewI(self, "mLayoutRequested") != 0 || IsGuestLayoutRequested(state, self);
  const bool spec_changed = width_spec != ViewI(self, "mOldWidthMeasureSpec") ||
                            height_spec != ViewI(self, "mOldHeightMeasureSpec");
  const bool spec_exactly = GetSpecMode(width_spec) == kExactly &&
                            GetSpecMode(height_spec) == kExactly;
  const bool matches_spec_size = ViewI(self, "mMeasuredWidth") == GetSpecSize(width_spec) &&
                                 ViewI(self, "mMeasuredHeight") == GetSpecSize(height_spec);
  const bool needs_layout = spec_changed && (!spec_exactly || !matches_spec_size);
  if (force_layout || needs_layout) {
    const bool cache_hit = !force_layout &&
                           width_spec == ViewI(self, "mCacheWidthSpec") &&
                           height_spec == ViewI(self, "mCacheHeightSpec");
    if (cache_hit) {
      SetViewI(self, "mMeasuredWidth", ViewI(self, "mCachedMeasureWidth"));
      SetViewI(self, "mMeasuredHeight", ViewI(self, "mCachedMeasureHeight"));
    } else {
      if (!CallVirtual(state, self, "onMeasure", {"I", "I"}, "V", args, 2, nullptr)) {
        *ok = false;
        return Value{};
      }
      SetViewI(self, "mCacheWidthSpec", width_spec);
      SetViewI(self, "mCacheHeightSpec", height_spec);
      SetViewI(self, "mCachedMeasureWidth", ViewI(self, "mMeasuredWidth"));
      SetViewI(self, "mCachedMeasureHeight", ViewI(self, "mMeasuredHeight"));
    }
    SetViewI(self, "mLayoutRequired", 1);
  }
  SetViewI(self, "mOldWidthMeasureSpec", width_spec);
  SetViewI(self, "mOldHeightMeasureSpec", height_spec);
  SetViewI(self, "mLayoutRequested", 0);
  return Value{};
}

// View.onMeasure 默认（AOSP View.onMeasure = getDefaultSize）。
Value ViewOnMeasure(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 2) {
    *ok = false;
    return Value{};
  }
  SetMeasured(state, self, DefaultSize(args[0].i), DefaultSize(args[1].i));
  return Value{};
}

Value SetMeasuredDimension(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 2) SetMeasured(state, self, args[0].i, args[1].i);
  return Value{};
}

Value GetMeasuredWidth(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = ViewI(self, "mMeasuredWidth");
  return r;
}

Value GetMeasuredHeight(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = ViewI(self, "mMeasuredHeight");
  return r;
}

// View.getMeasuredState()：AOSP 打包态位（高字节 = width state；height state 左移）
Value GetMeasuredState(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  int32_t w = ViewI(self, "mMeasuredWidth");
  int32_t h = ViewI(self, "mMeasuredHeight");
  r.i = (w & static_cast<int32_t>(0xFF000000u)) |
        ((h >> 16) & static_cast<int32_t>(0x0000FF00u));
  return r;
}

Value GetMeasuredWidthAndState(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = ViewI(self, "mMeasuredWidth");
  return r;
}

Value GetMeasuredHeightAndState(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = ViewI(self, "mMeasuredHeight");
  return r;
}

Value ViewSetMinimumWidth(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  *ok = true;
  if (n >= 1) {
    state.guest.view.view_min_sizes[self].first = std::max(args[0].i, 0);
  }
  return Value{};
}

Value ViewSetMinimumHeight(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  if (n >= 1) {
    state.guest.view.view_min_sizes[self].second = std::max(args[0].i, 0);
  }
  return Value{};
}

Value ViewGetMinimumWidth(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.view.view_min_sizes.find(self);
  if (it != state.guest.view.view_min_sizes.end()) r.i = std::max(it->second.first, 0);
  return r;
}

Value ViewGetMinimumHeight(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  auto it = state.guest.view.view_min_sizes.find(self);
  if (it != state.guest.view.view_min_sizes.end()) r.i = std::max(it->second.second, 0);
  return r;
}

Value GetWidth(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = ViewI(self, "mRight") - ViewI(self, "mLeft");
  return r;
}

Value GetHeight(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = ViewI(self, "mBottom") - ViewI(self, "mTop");
  return r;
}

// View.layout(l, t, r, b) -> 存 bounds -> onLayout(changed, l, t, r, b)。
Value ViewLayout(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 4) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "layout needs l,t,r,b");
    *ok = false;
    return Value{};
  }
  int32_t l = args[0].i, t = args[1].i, r = args[2].i, b = args[3].i;
  bool changed = ViewI(self, "mLeft") != l || ViewI(self, "mTop") != t ||
                 ViewI(self, "mRight") != r || ViewI(self, "mBottom") != b;
  VField* names[4] = {FindInstanceField(self->klass, "mLeft"),
                      FindInstanceField(self->klass, "mTop"),
                      FindInstanceField(self->klass, "mRight"),
                      FindInstanceField(self->klass, "mBottom")};
  int32_t vals[4] = {l, t, r, b};
  for (int i = 0; i < 4; i++) {
    if (names[i] != nullptr) SetIField(self, names[i]->offset, vals[i]);
  }
  Value oa[5] = {};
  oa[0].i = changed ? 1 : 0;
  oa[1].i = l;
  oa[2].i = t;
  oa[3].i = r;
  oa[4].i = b;
  // AOSP View.layout：仅 bounds 变化或存在 PFLAG_LAYOUT_REQUIRED
  // （measure 实际执行过）才触发 onLayout，随后清除两个脏标记。
  // 旧实现无条件 onLayout，宿主每次 traversal 都会让 RecyclerView
  // 重新走完整 dispatchLayout/绑定循环。
  if (changed || ViewI(self, "mLayoutRequired") != 0) {
    if (!CallVirtual(state, self, "onLayout", {"Z", "I", "I", "I", "I"}, "V", oa, 5, nullptr)) {
      *ok = false;
    }
    SetViewI(self, "mLayoutRequired", 0);
  }
  // AOSP layout：清除 FORCE_LAYOUT（isLayoutRequested 状态位投影）。
  SetViewI(self, "mLayoutRequested", 0);
  ClearGuestLayoutRequested(state, self);
  return Value{};
}

Value SetBackgroundColor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  VField* f = FindInstanceField(self->klass, "mBackgroundColor");
  if (f != nullptr && n >= 1) SetIField(self, f->offset, args[0].i);
  return Value{};
}

Value ViewSetFocusable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) nestvm::runtime::SetViewFocusable(state, self, args[0].i != 0);
  return Value{};
}

Value ViewGetFocusable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = nestvm::runtime::IsViewFocusable(state, self) ? 1 : 0;
  return r;
}

Value ViewSetFocusListener(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  if (n < 1) return Value{};
  nestvm::runtime::SetViewFocusListener(state, self, args[0].ref);
  if (args[0].ref != nullptr && state.heap != nullptr) state.heap->Pin(args[0].ref);
  return Value{};
}

Value ViewGetFocusListener(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.ref = nestvm::runtime::GetViewFocusListener(state, self);
  return r;
}

Value ViewIsFocused(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = nestvm::runtime::IsViewFocused(state, self) ? 1 : 0;
  return r;
}

Value ViewRequestFocus(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  int direction = 130;
  ObjHeader* previously_focused_rect = nullptr;
  if (n >= 1) direction = args[0].i;
  if (n >= 2) previously_focused_rect = args[1].ref;
  Value r{};
  r.i = nestvm::runtime::RequestViewFocus(state, self, direction,
                                          previously_focused_rect)
            ? 1
            : 0;
  return r;
}

Value ViewClearFocus(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  nestvm::runtime::ClearViewFocus(state);
  return Value{};
}

Value ViewSetScaleX(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    nestvm::runtime::SetViewScale(state, self, args[0].f, nestvm::runtime::GetViewScaleY(state, self));
  }
  return Value{};
}

Value ViewSetScaleY(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) {
    nestvm::runtime::SetViewScale(state, self, nestvm::runtime::GetViewScaleX(state, self), args[0].f);
  }
  return Value{};
}

Value ViewGetScaleX(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.f = nestvm::runtime::GetViewScaleX(state, self);
  return r;
}

Value ViewGetScaleY(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.f = nestvm::runtime::GetViewScaleY(state, self);
  return r;
}

Value ViewGroupSetClipChildren(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  *ok = true;
  if (n >= 1) nestvm::runtime::SetViewClipChildren(state, self, args[0].i != 0);
  return Value{};
}

Value ViewGroupGetClipChildren(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  Value r{};
  r.i = nestvm::runtime::GetViewClipChildren(state, self) ? 1 : 0;
  return r;
}

// 原生 Canvas 解包（android.graphics.Canvas.mNativePtr）。
Canvas* UnwrapCanvas(VMState& state, ObjHeader* ref) {
  if (ref == nullptr) return nullptr;
  VObject* o = reinterpret_cast<VObject*>(ref);
  VField* f = FindInstanceField(o->klass, "mNativePtr");
  if (f == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalStateException;", "canvas without mNativePtr");
    return nullptr;
  }
  return reinterpret_cast<Canvas*>(GetLField(o, f->offset));
}

namespace {

class ViewDrawTeeSink final : public nestvm::render::DrawSink {
 public:
  ViewDrawTeeSink(nestvm::render::DrawSink* outer, nestvm::render::DrawSink* local)
      : outer_(outer), local_(local) {}

  // 捕获子树遮挡：父 ViewGroup 的 dispatchDraw 捕获在进行子 View.draw 期间
  // 必须静音，否则子视图的绘制会重复进父的 overlay 流。
  void SetMuted(bool muted) { muted_ = muted; }
  bool muted() const { return muted_; }

  void OnFrameBegin() override {
    if (outer_ != nullptr) outer_->OnFrameBegin();
    if (local_ != nullptr && !muted_) local_->OnFrameBegin();
  }
  void OnSave() override {
    if (outer_ != nullptr) outer_->OnSave();
    if (local_ != nullptr && !muted_) local_->OnSave();
  }
  void OnRestore() override {
    if (outer_ != nullptr) outer_->OnRestore();
    if (local_ != nullptr && !muted_) local_->OnRestore();
  }
  void OnRestoreToCount(int32_t count) override {
    if (outer_ != nullptr) outer_->OnRestoreToCount(count);
    if (local_ != nullptr && !muted_) local_->OnRestoreToCount(count);
  }
  void OnTranslate(float dx, float dy) override {
    if (outer_ != nullptr) outer_->OnTranslate(dx, dy);
    if (local_ != nullptr && !muted_) local_->OnTranslate(dx, dy);
  }
  void OnConcatMatrix(const float m[6]) override {
    if (outer_ != nullptr) outer_->OnConcatMatrix(m);
    if (local_ != nullptr && !muted_) local_->OnConcatMatrix(m);
  }
  void OnSetMatrix(const float m[6]) override {
    if (outer_ != nullptr) outer_->OnSetMatrix(m);
    if (local_ != nullptr && !muted_) local_->OnSetMatrix(m);
  }
  void OnClipRect(float l, float t, float r, float b) override {
    if (outer_ != nullptr) outer_->OnClipRect(l, t, r, b);
    if (local_ != nullptr && !muted_) local_->OnClipRect(l, t, r, b);
  }
  void OnClipPath(const float* commands, int32_t count,
                  int32_t fill_type) override {
    if (outer_ != nullptr) outer_->OnClipPath(commands, count, fill_type);
    if (local_ != nullptr && !muted_) local_->OnClipPath(commands, count, fill_type);
  }
  void OnSaveLayerAlpha(float l, float t, float r, float b,
                        int32_t alpha) override {
    if (outer_ != nullptr) outer_->OnSaveLayerAlpha(l, t, r, b, alpha);
    if (local_ != nullptr && !muted_) local_->OnSaveLayerAlpha(l, t, r, b, alpha);
  }
  void OnFillRect(float l, float t, float r, float b, uint32_t argb) override {
    if (outer_ != nullptr) outer_->OnFillRect(l, t, r, b, argb);
    if (local_ != nullptr && !muted_) local_->OnFillRect(l, t, r, b, argb);
  }
  void OnFillRectGradient(float l, float t, float r, float b,
                          int32_t gradient_type, const float shader_params[4],
                          const int32_t* colors, const float* positions,
                          int32_t stop_count, int32_t tile_mode,
                          const float local_matrix[6], bool has_local_matrix,
                          int32_t blend_mode) override {
    if (outer_ != nullptr) {
      outer_->OnFillRectGradient(l, t, r, b, gradient_type, shader_params,
                                 colors, positions, stop_count, tile_mode,
                                 local_matrix, has_local_matrix, blend_mode);
    }
    if (local_ != nullptr && !muted_) {
      local_->OnFillRectGradient(l, t, r, b, gradient_type, shader_params,
                                 colors, positions, stop_count, tile_mode,
                                 local_matrix, has_local_matrix, blend_mode);
    }
  }
  void OnDrawText(const uint16_t* chars, int32_t len, int32_t x, int32_t y, float text_size,
                  uint32_t argb) override {
    if (outer_ != nullptr) outer_->OnDrawText(chars, len, x, y, text_size, argb);
    if (local_ != nullptr && !muted_) local_->OnDrawText(chars, len, x, y, text_size, argb);
  }
  void OnDrawTextStyled(const uint16_t* chars, int32_t len, int32_t x,
                        int32_t y, float text_size, uint32_t argb,
                        int32_t align, float letter_spacing,
                        int64_t font_handle, float scale_x) override {
    if (outer_ != nullptr) {
      outer_->OnDrawTextStyled(chars, len, x, y, text_size, argb, align,
                               letter_spacing, font_handle, scale_x);
    }
    if (local_ != nullptr && !muted_) {
      local_->OnDrawTextStyled(chars, len, x, y, text_size, argb, align,
                               letter_spacing, font_handle, scale_x);
    }
  }
  void OnDrawBitmap(int32_t sw, int32_t sh, int32_t sl, int32_t st, int32_t sr, int32_t sb,
                    float dl, float dt, float dr, float db, const int32_t* pixels) override {
    if (outer_ != nullptr) {
      outer_->OnDrawBitmap(sw, sh, sl, st, sr, sb, dl, dt, dr, db, pixels);
    }
    if (local_ != nullptr && !muted_) {
      local_->OnDrawBitmap(sw, sh, sl, st, sr, sb, dl, dt, dr, db, pixels);
    }
  }
  void OnDrawBitmapShared(
      int32_t sw, int32_t sh, int32_t sl, int32_t st, int32_t sr, int32_t sb,
      float dl, float dt, float dr, float db,
      const std::shared_ptr<const nestvm::render::BitmapPayload>& pixels,
      int32_t paint_alpha, uint32_t color_filter, int32_t filter_mode,
      int32_t blend_mode) override {
    if (outer_ != nullptr) {
      outer_->OnDrawBitmapShared(sw, sh, sl, st, sr, sb, dl, dt, dr, db, pixels,
                                 paint_alpha, color_filter, filter_mode, blend_mode);
    }
    if (local_ != nullptr && !muted_) {
      local_->OnDrawBitmapShared(sw, sh, sl, st, sr, sb, dl, dt, dr, db, pixels,
                                 paint_alpha, color_filter, filter_mode, blend_mode);
    }
  }
  void OnDrawLine(float x0, float y0, float x1, float y1, float stroke, uint32_t argb,
                  int32_t cap) override {
    if (outer_ != nullptr) outer_->OnDrawLine(x0, y0, x1, y1, stroke, argb, cap);
    if (local_ != nullptr && !muted_) local_->OnDrawLine(x0, y0, x1, y1, stroke, argb, cap);
  }
  void OnDrawCircle(float cx, float cy, float r, bool fill, float stroke, uint32_t argb,
                    int32_t style) override {
    if (outer_ != nullptr) outer_->OnDrawCircle(cx, cy, r, fill, stroke, argb, style);
    if (local_ != nullptr && !muted_) local_->OnDrawCircle(cx, cy, r, fill, stroke, argb, style);
  }
  void OnDrawRoundRect(float l, float t, float r, float b, float rx, float ry, bool fill,
                       float stroke, uint32_t argb, int32_t style) override {
    if (outer_ != nullptr) outer_->OnDrawRoundRect(l, t, r, b, rx, ry, fill, stroke, argb, style);
    if (local_ != nullptr && !muted_) local_->OnDrawRoundRect(l, t, r, b, rx, ry, fill, stroke, argb, style);
  }
  void OnDrawArc(float l, float t, float r, float b, float start_angle,
                 float sweep_angle, bool use_center, bool fill, float stroke,
                 uint32_t argb, int32_t style, int32_t cap) override {
    if (outer_ != nullptr) {
      outer_->OnDrawArc(l, t, r, b, start_angle, sweep_angle, use_center, fill,
                        stroke, argb, style, cap);
    }
    if (local_ != nullptr && !muted_) {
      local_->OnDrawArc(l, t, r, b, start_angle, sweep_angle, use_center, fill,
                        stroke, argb, style, cap);
    }
  }
  void OnDrawPath(const float* commands, int32_t count, int32_t fill_type,
                  int32_t style, float stroke, uint32_t argb, int32_t cap,
                  int32_t join, bool antialias) override {
    OnDrawPathStyled(commands, count, fill_type, style, stroke, argb, cap, join,
                     antialias, 0.0f, 0, -1);
  }
  void OnDrawPathStyled(const float* commands, int32_t count,
                        int32_t fill_type, int32_t style, float stroke,
                        uint32_t argb, int32_t cap, int32_t join,
                        bool antialias, float blur_radius,
                        int32_t blur_style, int32_t blend_mode) override {
    if (outer_ != nullptr) {
      outer_->OnDrawPathStyled(commands, count, fill_type, style, stroke, argb,
                               cap, join, antialias, blur_radius, blur_style,
                               blend_mode);
    }
    if (local_ != nullptr && !muted_) {
      local_->OnDrawPathStyled(commands, count, fill_type, style, stroke, argb,
                               cap, join, antialias, blur_radius, blur_style,
                               blend_mode);
    }
  }
  void OnDrawPathShader(
      const float* commands, int32_t count, int32_t fill_type, int32_t style,
      float stroke, uint32_t argb, int32_t cap, int32_t join, bool antialias,
      const float shader_matrix[6], int32_t tile_mode_x, int32_t tile_mode_y,
      const std::shared_ptr<const nestvm::render::BitmapPayload>& bitmap,
      int32_t bitmap_width, int32_t bitmap_height) override {
    if (outer_ != nullptr) {
      outer_->OnDrawPathShader(commands, count, fill_type, style, stroke, argb,
                               cap, join, antialias, shader_matrix, tile_mode_x,
                               tile_mode_y, bitmap, bitmap_width, bitmap_height);
    }
    if (local_ != nullptr && !muted_) {
      local_->OnDrawPathShader(commands, count, fill_type, style, stroke, argb,
                               cap, join, antialias, shader_matrix, tile_mode_x,
                               tile_mode_y, bitmap, bitmap_width, bitmap_height);
    }
  }

 private:
  nestvm::render::DrawSink* outer_;
  nestvm::render::DrawSink* local_;
  bool muted_ = false;
};

// 平台/AndroidX 标准控件由宿主按属性与资源物化（文本/图片/进度等），
// 其覆写的 onDraw/dispatchDraw 不再进入 guest 显示列表，避免双重绘制。
// 注意这里不是“跳过所有 androidx”：Compose 之类的自绘容器没有可物化的
// 宿主语义，必须走 guest Canvas 显示列表，否则整块内容不可见。
bool PlatformClassHostMaterialized(const std::string& desc) {
  if (desc.rfind("Landroid/", 0) != 0 && desc.rfind("Landroidx/", 0) != 0 &&
      desc.rfind("Landroid/support/", 0) != 0) {
    return false;  // app-owned class：始终由 guest 自绘
  }
  static const char* const kWidgetSuffixes[] = {
      "TextView;", "ImageView;", "Button;", "EditText;",
      "AutoCompleteTextView;", "SearchView;", "Toolbar;", "CheckBox;",
      "RadioButton;", "Switch;", "SwitchCompat;", "ToggleButton;",
      "CheckedTextView;", "SeekBar;", "ProgressBar;", "RatingBar;",
      "NumberPicker;", "DatePicker;", "TimePicker;", "CalendarView;",
      "RecyclerView;", "ListView;", "GridView;", "ExpandableListView;",
      "ViewPager;", "ViewPager2;", "Spinner;", "StackView;",
      "WebView;", "SurfaceView;", "TextureView;", "VideoView;",
  };
  for (const char* suffix : kWidgetSuffixes) {
    const size_t n = std::strlen(suffix);
    if (desc.size() >= n &&
        desc.compare(desc.size() - n, n, suffix) == 0) {
      return true;
    }
  }
  return false;
}

// app-owned ViewGroup 覆写 dispatchDraw：其自绘（在 super.dispatchDraw 子树
// 之后/之前）属于该 View 的绘制内容，AOSP 语义下与子树一起构成 View 输出。
bool GuestViewOwnsCanvasDispatchDrawUncached(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  const std::vector<std::string> params = {"Landroid/graphics/Canvas;"};
  for (VClass* k = view->klass; k != nullptr; k = k->super_class) {
    const std::string& desc = k->descriptor;
    if (desc == "Landroid/view/ViewGroup;" || desc == "Landroid/view/View;") {
      return false;
    }
    for (const VMethod& method : k->virtual_methods) {
      if (method.name == "dispatchDraw" && method.param_types == params) {
        return !PlatformClassHostMaterialized(desc);
      }
    }
    for (const VMethod& method : k->direct_methods) {
      if (!method.IsStatic() && method.name == "dispatchDraw" &&
          method.param_types == params) {
        return !PlatformClassHostMaterialized(desc);
      }
    }
  }
  return false;
}

bool GuestViewOwnsCanvasDrawUncached(VObject* view);
bool GuestViewOwnsCanvasDrawOverride(VObject* view);

// 类级缓存：视图是否拥有 app 自绘（onDraw / dispatchDraw 覆写）。类元数据
// 不可变，按 VClass* 缓存位掩码，避免每帧对整棵树反复扫描方法表。
constexpr uint8_t kOwnsCanvasDraw = 1;
constexpr uint8_t kOwnsCanvasDispatchDraw = 2;
constexpr uint8_t kOwnsCanvasDrawOverride = 4;

uint8_t GuestViewDrawOwnership(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return 0;
  static std::unordered_map<VClass*, uint8_t> cache;
  auto it = cache.find(view->klass);
  if (it != cache.end()) return it->second;
  uint8_t flags = 0;
  if (GuestViewOwnsCanvasDrawUncached(view)) flags |= kOwnsCanvasDraw;
  if (GuestViewOwnsCanvasDispatchDrawUncached(view)) flags |= kOwnsCanvasDispatchDraw;
  if (GuestViewOwnsCanvasDrawOverride(view)) flags |= kOwnsCanvasDrawOverride;
  cache.emplace(view->klass, flags);
  return flags;
}

// 应用/库自定义 View 覆写 draw(Canvas)（例如在 super.draw 之后绘制额外的
// foreground/dim 层）：AOSP 中 draw 是虚方法，覆写体同样属于显示列表内容。
bool GuestViewOwnsCanvasDrawOverride(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  const std::vector<std::string> params = {"Landroid/graphics/Canvas;"};
  for (VClass* k = view->klass; k != nullptr; k = k->super_class) {
    const std::string& desc = k->descriptor;
    if (desc == "Landroid/view/ViewGroup;" || desc == "Landroid/view/View;") {
      return false;
    }
    for (const VMethod& method : k->virtual_methods) {
      if (method.name == "draw" && method.param_types == params) {
        return !PlatformClassHostMaterialized(desc);
      }
    }
    for (const VMethod& method : k->direct_methods) {
      if (!method.IsStatic() && method.name == "draw" && method.param_types == params) {
        return !PlatformClassHostMaterialized(desc);
      }
    }
  }
  return false;
}

bool GuestViewOwnsCanvasDraw(VObject* view) {
  return (GuestViewDrawOwnership(view) & kOwnsCanvasDraw) != 0;
}

bool GuestViewOwnsCanvasDrawOverrideCached(VObject* view) {
  return (GuestViewDrawOwnership(view) & kOwnsCanvasDrawOverride) != 0;
}

bool GuestViewOwnsCanvasDispatchDraw(VObject* view) {
  return (GuestViewDrawOwnership(view) & kOwnsCanvasDispatchDraw) != 0;
}

// 叶子自定义 View 按 Android 类型关系识别，不依赖应用类名。ViewGroup 的自绘
// 会连同子树一起进入 onDraw，当前宿主由子容器物化承接，故不重复投影。
bool GuestViewOwnsCanvasDrawUncached(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  const std::vector<std::string> on_draw_params = {"Landroid/graphics/Canvas;"};
  for (VClass* k = view->klass; k != nullptr; k = k->super_class) {
    const std::string& desc = k->descriptor;
    if (desc == "Landroid/view/View;") return false;
    for (const VMethod& method : k->virtual_methods) {
      if (method.name == "onDraw" && method.param_types == on_draw_params) {
        // AOSP ImageView.onDraw 绘制 mDrawable（Fresco DraweeView 等
        // 继承 ImageView 的控件依赖它），有 drawable 时必须捕获画布流。
        if (desc == "Landroid/widget/ImageView;") {
          return FindInstanceField(view->klass, "mDrawable") != nullptr &&
                 GetRefField(view, FindInstanceField(view->klass, "mDrawable")->offset) != nullptr;
        }
        return !PlatformClassHostMaterialized(desc);
      }
    }
    for (const VMethod& method : k->direct_methods) {
      if (!method.IsStatic() && method.name == "onDraw" &&
          method.param_types == on_draw_params) {
        if (desc == "Landroid/widget/ImageView;") {
          VField* df = FindInstanceField(view->klass, "mDrawable");
          return df != nullptr && GetRefField(view, df->offset) != nullptr;
        }
        return !PlatformClassHostMaterialized(desc);
      }
    }
  }
  return false;
}

}  // namespace

// View.draw(Canvas)：背景铺底 + onDraw（可覆写）。
// 约定：draw 被调时 Canvas 原点对齐该 View 左上角。
Value ViewDraw(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
#if NESTVM_VIEW_DIAG
  if (nestvm::runtime::ViewDiagBump("viewdraw") <= 10) {
    NESTVM_VIEW_LOG("viewDraw tid=%d self=%s", static_cast<int>(gettid()),
                   (self != nullptr && self->klass != nullptr) ? self->klass->descriptor.c_str()
                                                              : "?");
  }
#endif
  if (n < 1 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/NullPointerException;", "draw canvas == null");
    *ok = false;
    return Value{};
  }
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  int32_t w = ViewI(self, "mRight") - ViewI(self, "mLeft");
  int32_t h = ViewI(self, "mBottom") - ViewI(self, "mTop");
  cx->PushViewport(w, h);
  uint32_t bg = static_cast<uint32_t>(ViewI(self, "mBackgroundColor"));
  if (bg != 0 && w > 0 && h > 0) cx->FillRect(0, 0, w, h, bg);
  const bool capture_draw = GuestViewOwnsCanvasDraw(self);
  nestvm::render::DrawCommandRecorder custom_draw;
  nestvm::render::DrawSink* previous_sink = cx->draw_sink();
  ViewDrawTeeSink tee(previous_sink, &custom_draw);
  if (capture_draw) cx->SetDrawSink(&tee);
  bool draw_ok =
      CallVirtual(state, self, "onDraw", {"Landroid/graphics/Canvas;"}, "V", args, 1, nullptr);
  if (draw_ok) {
    ObjHeader* overlay = GetViewOverlayObject(state, self);
    if (overlay != nullptr) {
      if (!CallVirtual(state, reinterpret_cast<VObject*>(overlay), "draw",
                       {"Landroid/graphics/Canvas;"}, "V", args, 1, nullptr)) {
        state.ClearException();
      }
    }
  }
  if (capture_draw) {
    cx->SetDrawSink(previous_sink);
    if (draw_ok) {
      state.guest.render.view_draws[self] = custom_draw.stream();
    } else {
      state.guest.render.view_draws.erase(self);
    }
  }
  cx->PopViewport();
  if (!draw_ok) {
    *ok = false;
  }
  return Value{};
}

Value ViewPushViewport(VMState& state, VObject* self, const Value* args, size_t n,
                       bool* ok) {
  *ok = true;
  if (n < 3 || args[0].ref == nullptr) return Value{};
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  if (cx == nullptr) return Value{};
  cx->PushViewport(args[1].i, args[2].i);
  return Value{};
}

Value ViewPopViewport(VMState& state, VObject* self, const Value* args, size_t n,
                      bool* ok) {
  *ok = true;
  if (n < 1 || args[0].ref == nullptr) return Value{};
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  if (cx == nullptr) return Value{};
  cx->PopViewport();
  return Value{};
}

bool GuestViewHasForegroundDrawable(VObject* view) {
  if (view == nullptr || view->klass == nullptr) return false;
  VField* field = FindInstanceField(view->klass, "mForeground");
  return field != nullptr && GetRefField(view, field->offset) != nullptr;
}

// ProgressBar.onMeasure：横向进度条固有高度 16dp（AOSP 主题样式近似面；
// 宿主物化 ProgressBar 用真实控件自绘）。
// Guest View.draw (Java path) calls these two entry points around onDraw.
// The C++ ViewDraw intrinsic above is only installed when a class has no
// Java draw body; runtime-lib View.draw therefore needs this explicit seam
// to keep the custom-draw stream captured for the Scene exporter.
struct ViewDrawCapture {
  VMState& state;
  VObject* view;
  Canvas* canvas;
  nestvm::render::DrawSink* previous;
  nestvm::render::DrawCommandRecorder recorder;
  ViewDrawTeeSink tee;

  ViewDrawCapture(VMState& s, VObject* v, Canvas* c)
      : state(s), view(v), canvas(c), previous(c->draw_sink()),
        tee(previous, &recorder) {}
};

// 每线程绘制采集状态：原先三个各自 thread_local 的向量在每次 Begin/End/
// Push/Pop 调用里被反复访问，libnestvm 以 dlopen DSO 形态加载时每次
// thread_local 访问都要过一次动态 TLS resolver；合并为单一 TLS 结构体，
// 每个函数入口取一次引用后所有访问走普通字段寻址。
struct ViewDrawTlsState;

struct ViewOverlayDrawCapture {
  VMState& state;
  VObject* view;
  Canvas* canvas;
  nestvm::render::DrawSink* previous;
  nestvm::render::DrawCommandRecorder recorder;
  ViewDrawTeeSink tee;

  ViewOverlayDrawCapture(VMState& s, VObject* v, Canvas* c)
      : state(s), view(v), canvas(c), previous(c->draw_sink()),
        tee(previous, &recorder) {}
};

struct ViewForegroundDrawCapture {
  VMState& state;
  VObject* view;
  Canvas* canvas;
  nestvm::render::DrawSink* previous;
  nestvm::render::DrawCommandRecorder recorder;
  ViewDrawTeeSink tee;

  ViewForegroundDrawCapture(VMState& s, VObject* v, Canvas* c)
      : state(s), view(v), canvas(c), previous(c->draw_sink()),
        tee(previous, &recorder) {}
};

struct ViewDrawTlsState {
  std::vector<ViewDrawCapture*> draw_captures;
  std::vector<ViewOverlayDrawCapture*> overlay_captures;
  std::vector<ViewForegroundDrawCapture*> foreground_captures;
  std::vector<bool> overlay_suppress_pushed;
};
thread_local ViewDrawTlsState g_view_draw_tls;
inline ViewDrawTlsState& ViewDrawTls() { return g_view_draw_tls; }

void ResetViewDrawCaptures() {
  ViewDrawTlsState& tls = ViewDrawTls();
  for (ViewDrawCapture* frame : tls.draw_captures) {
    if (frame->canvas != nullptr) frame->canvas->SetDrawSink(frame->previous);
    delete frame;
  }
  tls.draw_captures.clear();
  for (ViewOverlayDrawCapture* frame : tls.overlay_captures) {
    if (frame->canvas != nullptr) frame->canvas->SetDrawSink(frame->previous);
    delete frame;
  }
  tls.overlay_captures.clear();
  for (ViewForegroundDrawCapture* frame : tls.foreground_captures) {
    if (frame->canvas != nullptr) frame->canvas->SetDrawSink(frame->previous);
    delete frame;
  }
  tls.foreground_captures.clear();
  tls.overlay_suppress_pushed.clear();
}

Value ViewBeginViewDraw(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  if (!GuestViewOwnsCanvasDraw(self)) return Value{};
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  if (cx == nullptr || cx->has_external_pixels()) return Value{};
  // The Java draw path calls this for every view, including framework views
  // and groups; only app-owned onDraw implementations are captured.
  ViewDrawCapture* frame = new ViewDrawCapture(state, self, cx);
  frame->canvas->SetDrawSink(&frame->tee);
  ViewDrawTls().draw_captures.push_back(frame);
  Value result{};
  result.i = 1;
  return result;
}

Value ViewEndViewDraw(VMState& state, VObject* self, const Value* args, size_t n,
                      bool* ok) {
  *ok = true;
  if (self == nullptr || n < 3) return Value{};
  if (args[1].i == 0) return Value{};
  if (args[0].ref == nullptr) return Value{};
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  ViewDrawTlsState& tls = ViewDrawTls();
  if (cx == nullptr || tls.draw_captures.empty()) return Value{};
  ViewDrawCapture* frame = tls.draw_captures.back();
  if (frame->view != self || frame->canvas != cx) return Value{};
  tls.draw_captures.pop_back();
  frame->canvas->SetDrawSink(frame->previous);
  if (args[2].i != 0) {
    state.guest.render.view_draws[self] = frame->recorder.stream();
  } else {
    state.guest.render.view_draws.erase(self);
  }
  delete frame;
  return Value{};
}

Value ViewBeginViewOverlayDraw(VMState& state, VObject* self, const Value* args,
                               size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  if (!GuestViewOwnsCanvasDispatchDraw(self)) return Value{};
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  if (cx == nullptr || cx->has_external_pixels()) return Value{};
  ViewOverlayDrawCapture* frame = new ViewOverlayDrawCapture(state, self, cx);
  frame->canvas->SetDrawSink(&frame->tee);
  ViewDrawTls().overlay_captures.push_back(frame);
  Value result{};
  result.i = 1;
  return result;
}

Value ViewEndViewOverlayDraw(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 3) return Value{};
  if (args[1].i == 0) return Value{};
  if (args[0].ref == nullptr) return Value{};
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  ViewDrawTlsState& tls = ViewDrawTls();
  if (cx == nullptr || tls.overlay_captures.empty()) return Value{};
  ViewOverlayDrawCapture* frame = tls.overlay_captures.back();
  if (frame->view != self || frame->canvas != cx) return Value{};
  tls.overlay_captures.pop_back();
  frame->canvas->SetDrawSink(frame->previous);
  if (args[2].i != 0) {
    state.guest.render.view_overlay_draws[self] = frame->recorder.stream();
  } else {
    state.guest.render.view_overlay_draws.erase(self);
  }
  delete frame;
  return Value{};
}

Value ViewBeginViewForegroundDraw(VMState& state, VObject* self,
                                   const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 1 || args[0].ref == nullptr) return Value{};
  if (!GuestViewHasForegroundDrawable(self)) return Value{};
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  if (cx == nullptr || cx->has_external_pixels()) return Value{};
  ViewForegroundDrawCapture* frame =
      new ViewForegroundDrawCapture(state, self, cx);
  frame->canvas->SetDrawSink(&frame->tee);
  ViewDrawTls().foreground_captures.push_back(frame);
  Value result{};
  result.i = 1;
  return result;
}

Value ViewEndViewForegroundDraw(VMState& state, VObject* self,
                                 const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (self == nullptr || n < 3) return Value{};
  if (args[1].i == 0) return Value{};
  if (args[0].ref == nullptr) return Value{};
  Canvas* cx = UnwrapCanvas(state, args[0].ref);
  ViewDrawTlsState& tls = ViewDrawTls();
  if (cx == nullptr || tls.foreground_captures.empty()) return Value{};
  ViewForegroundDrawCapture* frame = tls.foreground_captures.back();
  if (frame->view != self || frame->canvas != cx) return Value{};
  tls.foreground_captures.pop_back();
  frame->canvas->SetDrawSink(frame->previous);
  if (args[2].i != 0) {
    state.guest.render.view_foreground_draws[self] = frame->recorder.stream();
  } else {
    state.guest.render.view_foreground_draws.erase(self);
  }
  delete frame;
  return Value{};
}

// ViewGroup.drawChild 包裹 child.draw：子视图绘制期间静音当前顶层 overlay
// 捕获（父 ViewGroup.dispatchDraw 的捕获不应包含子视图输出）。
Value ViewPushOverlaySuppress(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  bool changed = false;
  ViewDrawTlsState& tls = ViewDrawTls();
  if (!tls.overlay_captures.empty()) {
    ViewOverlayDrawCapture* top = tls.overlay_captures.back();
    if (!top->tee.muted()) {
      top->tee.SetMuted(true);
      changed = true;
    }
  }
  tls.overlay_suppress_pushed.push_back(changed);
  return Value{};
}

Value ViewPopOverlaySuppress(VMState& state, VObject* self, const Value* args,
                             size_t n, bool* ok) {
  (void)state;
  (void)self;
  (void)args;
  (void)n;
  *ok = true;
  bool changed = false;
  ViewDrawTlsState& tls = ViewDrawTls();
  if (!tls.overlay_suppress_pushed.empty()) {
    changed = tls.overlay_suppress_pushed.back();
    tls.overlay_suppress_pushed.pop_back();
  }
  if (changed && !tls.overlay_captures.empty()) {
    tls.overlay_captures.back()->tee.SetMuted(false);
  }
  return Value{};
}

Value PBOnMeasure(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 2) {
    *ok = false;
    return Value{};
  }
  int32_t w = GetSpecMode(args[0].i) == kUnspecified ? 0 : GetSpecSize(args[0].i);
  int32_t h = ResolveSize(
      static_cast<int32_t>(std::lround(16.0f * nestvm::runtime::GuestDensity())), args[1].i);
  SetMeasured(state, self, w, h);
  return Value{};
}

// SeekBar.onMeasure：AOSP AbsSeekBar 视觉高度 48dp（按 guest 密度折算 px）；
// 轨道/thumb 由宿主真 SeekBar 物化绘制。
Value SBOnMeasure(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  *ok = true;
  if (n < 2) {
    *ok = false;
    return Value{};
  }
  int32_t w = GetSpecMode(args[0].i) == kUnspecified ? 0 : GetSpecSize(args[0].i);
  int32_t h = ResolveSize(
      static_cast<int32_t>(std::lround(48.0f * nestvm::runtime::GuestDensity())), args[1].i);
  SetMeasured(state, self, w, h);
  return Value{};
}

// ViewGroup.onDraw：递归 draw 子 View（按 mLeft/mTop 平移；docs 19.4 draw 递归）。
// 子 View 布局参数（资源布局面：LinearLayout$LayoutParams/MarginLayoutParams）。
// width/height：-1 match_parent / -2 wrap_content / 像素；margin 四向。
struct ChildLp {
  int32_t width = -2;
  int32_t height = -2;
  int32_t ml = 0;
  int32_t mt = 0;
  int32_t mr = 0;
  int32_t mb = 0;
  float weight = 0.0f;
};

ChildLp ReadChildLp(VObject* child) {
  ChildLp lp;
  ObjHeader* lp_ref = ViewRef(child, "mLayoutParams");
  VObject* o = reinterpret_cast<VObject*>(lp_ref);
  if (o == nullptr) return lp;
  auto rd = [&](const char* name, int32_t def) {
    VField* f = FindInstanceField(o->klass, name);
    return f != nullptr ? GetIField(o, f->offset) : def;
  };
  lp.width = rd("width", -2);
  lp.height = rd("height", -2);
  lp.ml = rd("leftMargin", 0);
  lp.mt = rd("topMargin", 0);
  lp.mr = rd("rightMargin", 0);
  lp.mb = rd("bottomMargin", 0);
  if (VField* wf = FindInstanceField(o->klass, "weight")) {
    lp.weight = GetFField(o, wf->offset);
  }
  return lp;
}

// AOSP getChildMeasureSpec：父 spec + padding/margins/used + 子尺寸语义
int32_t ChildMeasureSpecFull(int32_t parent_spec, int32_t padding, int32_t margin_start,
                             int32_t margin_end, int32_t used, int32_t child_dimension) {
  int32_t parent_mode = GetSpecMode(parent_spec);
  int32_t parent_size = GetSpecSize(parent_spec);
  int32_t size = parent_size - padding - margin_start - margin_end - used;
  if (size < 0) size = 0;
  if (child_dimension >= 0) return MakeMeasureSpec(child_dimension, kExactly);
  if (child_dimension == -1) {  // MATCH_PARENT
    // AOSP getChildMeasureSpec：父 AT_MOST 时 match_parent 子项也是 AT_MOST
    // （可选范围而非强制相等）；只有父 EXACTLY 才下传 EXACTLY。
    if (parent_mode == kUnspecified) return MakeMeasureSpec(0, kUnspecified);
    return MakeMeasureSpec(size, parent_mode == kExactly ? kExactly : kAtMost);
  }
  // WRAP_CONTENT
  return parent_mode == kUnspecified ? MakeMeasureSpec(0, kUnspecified)
                                     : MakeMeasureSpec(size, kAtMost);
}

// ViewGroup.measureChildWithMargins(View, wUsed, wSpec, hUsed, hSpec)：AOSP 公开
// 方法面（DrawerLayout/FrameLayout/RelativeLayout 等 onMeasure 直接调用）。
Value VGMeasureChildWithMargins(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok) {
  *ok = true;
  if (n < 5 || args[0].ref == nullptr) {
    state.ThrowNew("Ljava/lang/IllegalArgumentException;", "measureChildWithMargins args");
    *ok = false;
    return Value{};
  }
  VObject* child = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  ChildLp lp = ReadChildLp(child);
  // AOSP ViewGroup.measureChildWithMargins(child, parentWidthSpec, widthUsed,
  // parentHeightSpec, heightUsed)：参数位是 (1=wSpec, 2=wUsed, 3=hSpec, 4=hUsed)。
  // 之前把 args[2]/args[4]（used）当父 spec → 子项收到 UNSPECIFIED(0)，
  // LinearLayoutCompat/DrawerLayout 等整棵子树高度塌成 0（BottomNav 覆盖层
  // 反被绝对布局撑成全屏的根因）。
  int32_t wspec = ChildMeasureSpecFull(args[1].i,
                                       ViewI(self, "mPaddingLeft") + ViewI(self, "mPaddingRight"),
                                       lp.ml, lp.mr, args[2].i, lp.width);
  int32_t hspec = ChildMeasureSpecFull(args[3].i,
                                       ViewI(self, "mPaddingTop") + ViewI(self, "mPaddingBottom"),
                                       lp.mt, lp.mb, args[4].i, lp.height);
  Value cargs[2] = {};
  cargs[0].i = wspec;
  cargs[1].i = hspec;
  if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", cargs, 2, nullptr)) {
    *ok = false;
  }
  if (lp.ml != 0 || lp.mr != 0) {
  }
  return Value{};
}

// ViewGroup.measureChild(View, wSpec, hSpec)
Value VGMeasureChild(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 3 || args[0].ref == nullptr) {
    *ok = false;
    return Value{};
  }
  VObject* child = reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
  ChildLp lp = ReadChildLp(child);
  Value cargs[2] = {};
  cargs[0].i = ChildMeasureSpecFull(args[1].i,
                                    ViewI(self, "mPaddingLeft") + ViewI(self, "mPaddingRight"),
                                    0, 0, 0, lp.width);
  cargs[1].i = ChildMeasureSpecFull(args[2].i,
                                    ViewI(self, "mPaddingTop") + ViewI(self, "mPaddingBottom"),
                                    0, 0, 0, lp.height);
  if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", cargs, 2, nullptr)) *ok = false;
  return Value{};
}


// LinearLayout.onMeasure：AOSP 主轴口径——VERTICAL 累加高度、HORIZONTAL 累加
// 宽度（此前不分方向一律纵向累加：AppBar 搜索行等水平容器第二个子项收到
// AT_MOST(0) 高度，整行塌成 0 高）。权重按主轴分配剩余空间。
Value LLOnMeasure(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) {
    *ok = false;
    return Value{};
  }
  int32_t wspec = args[0].i;
  int32_t hspec = args[1].i;
  int32_t pad_l = ViewI(self, "mPaddingLeft");
  int32_t pad_t = ViewI(self, "mPaddingTop");
  int32_t pad_r = ViewI(self, "mPaddingRight");
  int32_t pad_b = ViewI(self, "mPaddingBottom");
  int32_t content_w = GetSpecSize(wspec) - pad_l - pad_r;
  int32_t content_h = GetSpecSize(hspec) - pad_t - pad_b;
  auto min_it = state.guest.view.view_min_sizes.find(self);
  if (min_it != state.guest.view.view_min_sizes.end()) {
    // weight 分配发生在 onMeasure 内；父布局先以 UNSPECIFIED 探查时，
    // 必须把 setMinimumWidth/Height 作为可用主轴空间，否则 spacer 和
    // 底部按钮会在后续 resolveSize 抬高容器前被锁死在 0 高。
    content_w = std::max(content_w, min_it->second.first - pad_l - pad_r);
    content_h = std::max(content_h, min_it->second.second - pad_t - pad_b);
  }
  if (content_w < 0) content_w = 0;
  if (content_h < 0) content_h = 0;
  int32_t orientation = ViewI(self, "mOrientation");
  bool horizontal = orientation != 1;  // AOSP HORIZONTAL=0 / VERTICAL=1
  int32_t max_child_w = 0;
  int32_t max_child_h = 0;
  int32_t sum_child_w = 0;
  int32_t sum_child_h = 0;
  float total_weight = 0.0f;
  VArray* children = ViewChildren(self);
  if (children != nullptr) {
    // 第一遍：非权重子 View 常规测量（0dp + weight 主轴占位子跳过）
    for (int32_t i = 0; i < children->length; i++) {
      ObjHeader* ref = GetArrRef(children, i);
      if (ref == nullptr) continue;
      VObject* child = reinterpret_cast<VObject*>(ref);
      if (ViewI(child, "mVisibility") == 8) continue;  // GONE：不参与 measure（AOSP）
      ChildLp lp = ReadChildLp(child);
      int32_t main_dimension = horizontal ? lp.width : lp.height;
      if (lp.weight > 0.0f && main_dimension == 0) {
        total_weight += lp.weight;  // 0dp + weight：主轴剩余空间分配
        continue;
      }
      Value cargs[2] = {};
      // AOSP getChildMeasureSpec：主轴已用空间逐子扣减；交叉轴不做累加。
      cargs[0].i = ChildMeasureSpecFull(wspec, pad_l + pad_r, lp.ml, lp.mr,
                                        horizontal ? sum_child_w : 0, lp.width);
      cargs[1].i = ChildMeasureSpecFull(hspec, pad_t + pad_b, lp.mt, lp.mb,
                                        horizontal ? 0 : sum_child_h, lp.height);
      if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", cargs, 2, nullptr)) {
        *ok = false;
        return Value{};
      }
      max_child_w = std::max(max_child_w, ViewI(child, "mMeasuredWidth") + lp.ml + lp.mr);
      max_child_h = std::max(max_child_h, ViewI(child, "mMeasuredHeight") + lp.mt + lp.mb);
      sum_child_w += lp.ml + ViewI(child, "mMeasuredWidth") + lp.mr;
      sum_child_h += lp.mt + ViewI(child, "mMeasuredHeight") + lp.mb;
      if (lp.weight > 0.0f) total_weight += lp.weight;
    }
    // 第二遍：权重子 View 分主轴剩余空间（AOSP：剩余 = 父内容 - 已用）。
    // weight 不只适用于 0dp：wrap_content + weight 也应在固有尺寸上追加剩余空间。
    if (total_weight > 0.0f) {
      int32_t remaining = (horizontal ? content_w - sum_child_w : content_h - sum_child_h);
      if (remaining < 0) remaining = 0;

      for (int32_t i = 0; i < children->length; i++) {
        ObjHeader* ref = GetArrRef(children, i);
        if (ref == nullptr) continue;
        VObject* child = reinterpret_cast<VObject*>(ref);
        if (ViewI(child, "mVisibility") == 8) continue;
        ChildLp lp = ReadChildLp(child);
        if (!(lp.weight > 0.0f)) continue;
        int32_t main_dimension = horizontal ? lp.width : lp.height;
        int32_t base = main_dimension == 0
                           ? 0
                           : (horizontal ? ViewI(child, "mMeasuredWidth")
                                         : ViewI(child, "mMeasuredHeight"));
        int32_t share = static_cast<int32_t>(
            static_cast<float>(remaining) * (lp.weight / total_weight));
        int32_t target = main_dimension == 0
                             ? std::max(share - (horizontal ? lp.ml + lp.mr
                                                            : lp.mt + lp.mb),
                                        0)
                             : std::max(base + share, 0);

        Value cargs[2] = {};
        cargs[0].i =
            horizontal
                ? MakeMeasureSpec(std::max(target, 0), kExactly)
                : ChildMeasureSpecFull(wspec, pad_l + pad_r, lp.ml, lp.mr, 0, lp.width);
        cargs[1].i =
            horizontal
                ? ChildMeasureSpecFull(hspec, pad_t + pad_b, lp.mt, lp.mb, 0, lp.height)
                : MakeMeasureSpec(std::max(target, 0), kExactly);
        if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", cargs, 2, nullptr)) {
          *ok = false;
          return Value{};
        }
        if (main_dimension == 0) {
          // 主轴 0dp + weight 是精确规格；部分无内容 View 的 onMeasure 仍会
          // 保留旧的 0 测量值，这里按 AOSP exact spec 的语义回填主轴尺寸。
          VField* measured = FindInstanceField(
              child->klass, horizontal ? "mMeasuredWidth" : "mMeasuredHeight");
          if (measured != nullptr) SetIField(child, measured->offset, target);
        }
        max_child_w = std::max(max_child_w, ViewI(child, "mMeasuredWidth") + lp.ml + lp.mr);
        max_child_h = std::max(max_child_h, ViewI(child, "mMeasuredHeight") + lp.mt + lp.mb);
        if (horizontal) sum_child_w += lp.ml + ViewI(child, "mMeasuredWidth") + lp.mr;
        else sum_child_h += lp.mt + ViewI(child, "mMeasuredHeight") + lp.mb;
      }
    }
  }
  int32_t desired_w = (horizontal ? sum_child_w : max_child_w) + pad_l + pad_r;
  int32_t desired_h = (horizontal ? max_child_h : sum_child_h) + pad_t + pad_b;
  SetMeasured(state, self, ResolveSize(desired_w, wspec), ResolveSize(desired_h, hspec));
  return Value{};
}

// LinearLayout.onLayout：自 padding 左上起纵向摆放子 View（边距/水平 gravity）。
Value LLOnLayout(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  *ok = true;
  int32_t l = n >= 4 ? args[1].i : 0;
  int32_t t = n >= 4 ? args[2].i : 0;
  int32_t r = n >= 4 ? args[3].i : 0;
  (void)t;  // 子项已按父容器相对坐标摆放（AOSP onLayout 口径）
  if (n < 4) {
    // 直接调用（非 super.onLayout）时按自身 bounds 推算
    r = ViewI(self, "mRight");
    t = ViewI(self, "mTop");
  }
  int32_t pad_l = ViewI(self, "mPaddingLeft");
  int32_t pad_t = ViewI(self, "mPaddingTop");
  int32_t pad_r = ViewI(self, "mPaddingRight");
  int32_t content_w = r - l - pad_l - pad_r;
  if (content_w < 0) content_w = 0;
  int32_t gravity = ViewI(self, "mGravity");
  int32_t content_h = ViewI(self, "mBottom") - ViewI(self, "mTop") - pad_t -
                      ViewI(self, "mPaddingBottom");
  if (content_h < 0) content_h = 0;
  bool horizontal = ViewI(self, "mOrientation") != 1;
  // 相对父容器坐标口径（同 ContainerOnLayout）：paddings 起算，不加 l/t。
  int32_t y = pad_t;
  int32_t x = pad_l;
  VArray* children = ViewChildren(self);
  if (children == nullptr) return Value{};
  int32_t used_main = 0;
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader* ref = GetArrRef(children, i);
    if (ref == nullptr) continue;
    VObject* child = reinterpret_cast<VObject*>(ref);
    if (ViewI(child, "mVisibility") == 8) continue;
    ChildLp lp = ReadChildLp(child);
    if (horizontal) {
      used_main += ViewI(child, "mMeasuredWidth") + lp.ml + lp.mr;
    } else {
      used_main += ViewI(child, "mMeasuredHeight") + lp.mt + lp.mb;
    }
  }
  if (horizontal) {
    if ((gravity & 0x07) == 0x01) {
      x += std::max(0, (content_w - used_main) / 2);
    } else if ((gravity & 0x07) == 0x05) {
      x += std::max(0, content_w - used_main);
    }
  } else {
    if ((gravity & 0x70) == 0x10) {
      y += std::max(0, (content_h - used_main) / 2);
    } else if ((gravity & 0x70) == 0x50) {
      y += std::max(0, content_h - used_main);
    }
  }
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader* ref = GetArrRef(children, i);
    if (ref == nullptr) continue;
    VObject* child = reinterpret_cast<VObject*>(ref);
    if (ViewI(child, "mVisibility") == 8) continue;  // GONE：不参与 layout
    ChildLp lp = ReadChildLp(child);
    int32_t cw = ViewI(child, "mMeasuredWidth");
    int32_t ch = ViewI(child, "mMeasuredHeight");
    int32_t cx;
    int32_t cy;
    if (horizontal) {
      // 主轴横向顺序摆放；交叉轴按子项 gravity 垂直居中/置底（AOSP 近似）。
      cx = x + lp.ml;
      cy = pad_t + lp.mt;
      int32_t child_gravity = 0;
      if (VObject* lpobj = reinterpret_cast<VObject*>(ViewRef(child, "mLayoutParams"))) {
        child_gravity = ViewI(lpobj, "gravity");
      }
      int32_t child_vgrav = child_gravity & 0x70;
      int32_t parent_vgrav = gravity & 0x70;
      if (child_vgrav == 0x10) {  // CENTER_VERTICAL
        cy = pad_t + std::max(0, (content_h - ch) / 2);
      } else if (child_vgrav == 0x50) {
        cy = pad_t + std::max(0, content_h - ch);
      } else if (parent_vgrav == 0x10) {
        cy = pad_t + std::max(0, (content_h - ch) / 2);
      } else if (parent_vgrav == 0x50) {
        cy = pad_t + std::max(0, content_h - ch);
      }
      x = cx + cw + lp.mr;
    } else {
      int32_t cxx = pad_l + lp.ml;
      if ((gravity & 0x07) == 0x01 && lp.width != -1) {  // Gravity.CENTER_HORIZONTAL
        cxx = pad_l + std::max(0, (content_w - cw) / 2);
      }
      cx = cxx;
      cy = y + lp.mt;
      y = cy + ch + lp.mb;
    }
    Value largs[4] = {};
    largs[0].i = cx;
    largs[1].i = cy;
    largs[2].i = cx + cw;
    largs[3].i = cy + ch;
    if (!CallVirtual(state, child, "layout", {"I", "I", "I", "I"}, "V", largs, 4, nullptr)) {
      state.ClearException();  // 单子项失败不中止同容器其余子项
      continue;
    }
  }
  return Value{};
}


// 通用容器（FrameLayout/RelativeLayout/ScrollView 近似面）：AOSP FrameLayout
// 口径——所有子项都以父内容区完整约束测量（used=0，重叠而非纵向累加），
// 容器自身取子项包围盒最大值。此前把已用高度（sum_h）逐子扣减，第二个
// 子项起收到 EXACTLY/AT_MOST(0) → 底部 Tab 容器/骨架/搜索栏整树塌成 0 高。
// RelativeLayout 相对规则仍属近似面（默认左上重叠），资源布局靠桥接出画。
Value ContainerOnMeasure(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) {
    *ok = false;
    return Value{};
  }
  int32_t wspec = args[0].i;
  int32_t hspec = args[1].i;
  int32_t max_w = 0;
  int32_t max_h = 0;
  const bool relative_layout =
      self->klass != nullptr &&
      self->klass->descriptor == "Landroid/widget/RelativeLayout;";
  VArray* children = ViewChildren(self);
  if (children != nullptr) {
    for (int32_t i = 0; i < children->length; i++) {
      ObjHeader* ref = GetArrRef(children, i);
      if (ref == nullptr) continue;
      VObject* child = reinterpret_cast<VObject*>(ref);
      if (ViewI(child, "mVisibility") == 8) continue;  // GONE：不参与 measure
      ChildLp lp = ReadChildLp(child);
      // AOSP FrameLayout.onMeasure 走 ViewGroup.measureChildWithMargins 虚调用，
      // 子类（NestedScrollView 等）可覆写测量规格（如把唯一子项高度改为
      // UNSPECIFIED 让内容自量）。直接 child.measure 会绕过覆写，导致
      // NestedScrollView 内 LinearLayout 被 AT_MOST(视口) 限高、其中
      // wrap_content RecyclerView 因 auto-measure 拿到 0 高而塌成 padding。
      Value margs[5] = {};
      margs[0].ref = ref;
      margs[1].i = wspec;
      margs[2].i = 0;
      margs[3].i = hspec;
      margs[4].i = 0;
      if (!CallVirtual(state, self, "measureChildWithMargins",
                       {"Landroid/view/View;", "I", "I", "I", "I"}, "V", margs, 5,
                       nullptr)) {
        *ok = false;
        return Value{};
      }
      max_w = std::max(max_w, ViewI(child, "mMeasuredWidth") + lp.ml + lp.mr);
      const int32_t child_h = ViewI(child, "mMeasuredHeight") + lp.mt + lp.mb;
      if (relative_layout) {
        // Relative rules are not yet represented in Guest LayoutParams.
        // Preserve declaration order rather than collapsing every child onto
        // the same origin.
        max_h += child_h;
      } else {
        max_h = std::max(max_h, child_h);
      }
    }
  }
  int32_t measured_w =
      ResolveSize(max_w + ViewI(self, "mPaddingLeft") + ViewI(self, "mPaddingRight"), wspec);
  int32_t measured_h =
      ResolveSize(max_h + ViewI(self, "mPaddingTop") + ViewI(self, "mPaddingBottom"), hspec);
  SetMeasured(state, self, measured_w, measured_h);


  // 子类若覆写了 measureChildWithMargins（如 NestedScrollView 会把唯一子项
  // 高度改为 UNSPECIFIED 让内容自量），它已按自身语义完成首轮测量；
  // 这里按父 LP 规格直接 child.measure 的第二轮会绕过该覆写，把内容重新
  // 压回 AT_MOST(视口高度)，导致内部 wrap_content RecyclerView 再次塌陷。
  bool overrides_measure_child = false;
  if (self->klass != nullptr) {
    for (const auto& vm : self->klass->virtual_methods) {
      if (vm.name == "measureChildWithMargins") {
        overrides_measure_child = true;
        break;
      }
    }
  }
  // AOSP FrameLayout 第二轮：父规格不是 EXACTLY 时，MATCH_PARENT 子项要等
  // 容器自身尺寸确定后再按该尺寸重测。否则 wrap_content 容器内的 match_parent
  // 自绘 View 会保留首轮的 0 高（焦点环/光晕是直接受影响面）。
  if (!overrides_measure_child && children != nullptr &&
      (GetSpecMode(wspec) != kExactly || GetSpecMode(hspec) != kExactly)) {
    for (int32_t i = 0; i < children->length; i++) {
      ObjHeader* ref = GetArrRef(children, i);
      if (ref == nullptr) continue;
      VObject* child = reinterpret_cast<VObject*>(ref);
      if (ViewI(child, "mVisibility") == 8) continue;
      ChildLp lp = ReadChildLp(child);
      if (lp.width != -1 && lp.height != -1) continue;
      int32_t exact_w = std::max(measured_w - ViewI(self, "mPaddingLeft") -
                                     ViewI(self, "mPaddingRight") - lp.ml - lp.mr,
                                 0);
      int32_t exact_h = std::max(measured_h - ViewI(self, "mPaddingTop") -
                                     ViewI(self, "mPaddingBottom") - lp.mt - lp.mb,
                                 0);
      // 只对 MATCH_PARENT 维度改用 EXACTLY；另一维度必须保留首轮 spec。
      // 旧实现把非 MATCH_PARENT 维度也写成 EXACTLY(容器尺寸)：wrap_content
      // 子项被强行撑满容器，容器自身却仍按首轮包围盒取值——两者不一致时
      // 子项内容会溢出窗口（Dialog 按钮行落在窗口底边之外、点不到）。
      const int32_t first_w = ChildMeasureSpecFull(
          wspec, ViewI(self, "mPaddingLeft") + ViewI(self, "mPaddingRight"),
          lp.ml, lp.mr, 0, lp.width);
      const int32_t first_h = ChildMeasureSpecFull(
          hspec, ViewI(self, "mPaddingTop") + ViewI(self, "mPaddingBottom"),
          lp.mt, lp.mb, 0, lp.height);
      Value remeasure[2] = {};
      remeasure[0].i =
          lp.width == -1 ? MakeMeasureSpec(exact_w, kExactly) : first_w;
      remeasure[1].i =
          lp.height == -1 ? MakeMeasureSpec(exact_h, kExactly) : first_h;

      if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", remeasure, 2, nullptr)) {
        *ok = false;
        return Value{};
      }
    }
  }
  return Value{};
}

// ScrollView：AOSP 口径——单子项高度按 UNSPECIFIED 测量（内容可高于视口），
// 容器自身取视口尺寸；滚动由宿主真 ScrollView 承担（guest 侧只负责子项几何）。
// 旧路径走 ContainerOnMeasure（FrameLayout 近似）：子项被 AT_MOST(视口) 限高，
// 高于视口的内容塌陷/错位。
Value SVOnMeasure(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) {
    *ok = false;
    return Value{};
  }
  int32_t wspec = args[0].i;
  int32_t hspec = args[1].i;
  int32_t pad_w = ViewI(self, "mPaddingLeft") + ViewI(self, "mPaddingRight");
  int32_t pad_h = ViewI(self, "mPaddingTop") + ViewI(self, "mPaddingBottom");
  int32_t max_w = 0;
  int32_t max_h = 0;
  VArray* children = ViewChildren(self);
  if (children != nullptr) {
    for (int32_t i = 0; i < children->length; i++) {
      ObjHeader* ref = GetArrRef(children, i);
      if (ref == nullptr) continue;
      VObject* child = reinterpret_cast<VObject*>(ref);
      if (ViewI(child, "mVisibility") == 8) continue;
      ChildLp lp = ReadChildLp(child);
      Value cargs[2] = {};
      cargs[0].i = ChildMeasureSpecFull(wspec, pad_w, lp.ml, lp.mr, 0, lp.width);
      // AOSP ScrollView：子项高度无界，由内容自量。
      cargs[1].i = ChildMeasureSpecFull(
          MakeMeasureSpec(0, kUnspecified), pad_h, lp.mt, lp.mb, 0, lp.height);
      if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", cargs, 2, nullptr)) {
        *ok = false;
        return Value{};
      }
      max_w = std::max(max_w, ViewI(child, "mMeasuredWidth") + lp.ml + lp.mr);
      max_h = std::max(max_h, ViewI(child, "mMeasuredHeight") + lp.mt + lp.mb);
    }
  }
  const int32_t measured_w = ResolveSize(max_w + pad_w, wspec);
  const int32_t measured_h = ResolveSize(max_h + pad_h, hspec);
  SetMeasured(state, self, measured_w, measured_h);
  // AOSP ScrollView.onMeasure 的 fillViewport 第二遍：内容矮于视口时，把唯一
  // 子项高度按「视口高度 - padding - 子项 margin」EXACTLY 重测。子项里的
  // layout_weight / 底部对齐区域据此拿到整屏剩余空间（淘宝登录页底部
  // 「数字身份登录」区域高度为 0 即缺这一步）。
  if (ViewI(self, "mFillViewport") != 0 &&
      GetSpecMode(hspec) != kUnspecified && children != nullptr) {
    for (int32_t i = 0; i < children->length; i++) {
      ObjHeader* ref = GetArrRef(children, i);
      if (ref == nullptr) continue;
      VObject* child = reinterpret_cast<VObject*>(ref);
      if (ViewI(child, "mVisibility") == 8) continue;
      ChildLp lp = ReadChildLp(child);
      const int32_t desired_h = measured_h - pad_h - lp.mt - lp.mb;
      if (desired_h > 0 && ViewI(child, "mMeasuredHeight") < desired_h) {
        Value remeasure[2] = {};
        remeasure[0].i = ChildMeasureSpecFull(wspec, pad_w, lp.ml, lp.mr, 0, lp.width);
        remeasure[1].i = MakeMeasureSpec(desired_h, kExactly);
        if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", remeasure, 2, nullptr)) {
          *ok = false;
          return Value{};
        }
      }
      break;  // AOSP ScrollView 只处理 getChildAt(0)
    }
  }
  return Value{};
}

Value SVOnLayout(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 4) {
    *ok = false;
    return Value{};
  }
  int32_t pad_l = ViewI(self, "mPaddingLeft");
  int32_t pad_t = ViewI(self, "mPaddingTop");
  VArray* children = ViewChildren(self);
  if (children == nullptr) return Value{};
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader* ref = GetArrRef(children, i);
    if (ref == nullptr) continue;
    VObject* child = reinterpret_cast<VObject*>(ref);
    if (ViewI(child, "mVisibility") == 8) continue;
    int32_t w = ViewI(child, "mMeasuredWidth");
    int32_t h = ViewI(child, "mMeasuredHeight");
    // AOSP ScrollView 单子项：layout 在 padding 起点（滚动偏移由 scrollX/Y 承载）。
    Value larg[4] = {};
    larg[0].i = pad_l;
    larg[1].i = pad_t;
    larg[2].i = pad_l + w;
    larg[3].i = pad_t + h;
    CallVirtual(state, child, "layout", {"I", "I", "I", "I"}, "V", larg, 4, nullptr);
  }
  return Value{};
}

// HorizontalScrollView：AOSP 口径——单子项宽度按 UNSPECIFIED 测量（内容可宽于
// 视口，横向 TabLayout 的 SlidingTabIndicator 才能保留 647px 内容宽度），
// 容器自身取视口尺寸；滚动由宿主真 ScrollView 承担。
Value HSOnMeasure(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 2) {
    *ok = false;
    return Value{};
  }
  int32_t wspec = args[0].i;
  int32_t hspec = args[1].i;
  int32_t pad_w = ViewI(self, "mPaddingLeft") + ViewI(self, "mPaddingRight");
  int32_t pad_h = ViewI(self, "mPaddingTop") + ViewI(self, "mPaddingBottom");
  int32_t max_w = 0;
  int32_t max_h = 0;
  VArray* children = ViewChildren(self);
  if (children != nullptr) {
    for (int32_t i = 0; i < children->length; i++) {
      ObjHeader* ref = GetArrRef(children, i);
      if (ref == nullptr) continue;
      VObject* child = reinterpret_cast<VObject*>(ref);
      if (ViewI(child, "mVisibility") == 8) continue;
      ChildLp lp = ReadChildLp(child);
      Value cargs[2] = {};
      // AOSP HorizontalScrollView：子项宽度无界，由内容自量。
      cargs[0].i = ChildMeasureSpecFull(
          MakeMeasureSpec(0, kUnspecified), pad_w, lp.ml, lp.mr, 0, lp.width);
      cargs[1].i = ChildMeasureSpecFull(hspec, pad_h, lp.mt, lp.mb, 0, lp.height);
      if (!CallVirtual(state, child, "measure", {"I", "I"}, "V", cargs, 2, nullptr)) {
        *ok = false;
        return Value{};
      }
      max_w = std::max(max_w, ViewI(child, "mMeasuredWidth") + lp.ml + lp.mr);
      max_h = std::max(max_h, ViewI(child, "mMeasuredHeight") + lp.mt + lp.mb);
    }
  }
  SetMeasured(state, self, ResolveSize(max_w + pad_w, wspec), ResolveSize(max_h + pad_h, hspec));
  return Value{};
}

Value HSOnLayout(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  if (n < 4) {
    *ok = false;
    return Value{};
  }
  int32_t pad_l = ViewI(self, "mPaddingLeft");
  int32_t pad_t = ViewI(self, "mPaddingTop");
  VArray* children = ViewChildren(self);
  if (children == nullptr) return Value{};
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader* ref = GetArrRef(children, i);
    if (ref == nullptr) continue;
    VObject* child = reinterpret_cast<VObject*>(ref);
    if (ViewI(child, "mVisibility") == 8) continue;
    int32_t w = ViewI(child, "mMeasuredWidth");
    int32_t h = ViewI(child, "mMeasuredHeight");
    Value larg[4] = {};
    larg[0].i = pad_l;
    larg[1].i = pad_t;
    larg[2].i = pad_l + w;
    larg[3].i = pad_t + h;
    CallVirtual(state, child, "layout", {"I", "I", "I", "I"}, "V", larg, 4, nullptr);
  }
  return Value{};
}

Value ContainerOnLayout(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)n;
  *ok = true;
  // AOSP FrameLayout.layoutChildren：子项默认左上重叠（不纵向累加），
  // 按 lp.gravity 的 center/right/bottom 位修正（RelativeLayout 规则近似）。
  int32_t self_w = ViewI(self, "mRight") - ViewI(self, "mLeft");
  int32_t self_h = ViewI(self, "mBottom") - ViewI(self, "mTop");
  int32_t pad_l = ViewI(self, "mPaddingLeft");
  int32_t pad_t = ViewI(self, "mPaddingTop");
  int32_t pad_r = ViewI(self, "mPaddingRight");
  int32_t pad_b = ViewI(self, "mPaddingBottom");
  int32_t customer_w = std::max(self_w - pad_l - pad_r, 0);
  int32_t customer_h = std::max(self_h - pad_t - pad_b, 0);
  const bool relative_layout =
      self->klass != nullptr &&
      self->klass->descriptor == "Landroid/widget/RelativeLayout;";
  int32_t stack_y = pad_t;
  VArray* children = ViewChildren(self);
  if (children == nullptr) return Value{};
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader* ref = GetArrRef(children, i);
    if (ref == nullptr) continue;
    VObject* child = reinterpret_cast<VObject*>(ref);
    if (ViewI(child, "mVisibility") == 8) continue;  // GONE：不参与 layout
    ChildLp lp = ReadChildLp(child);
    int32_t cw = ViewI(child, "mMeasuredWidth");
    int32_t ch = ViewI(child, "mMeasuredHeight");
    int32_t gravity = 0;
    if (VObject* lpobj = reinterpret_cast<VObject*>(ViewRef(child, "mLayoutParams"))) {
      gravity = ViewI(lpobj, "gravity");
    }
    // AOSP 坐标口径：子 View 的 layout(l,t) 是相对父容器的位置，
    // onLayout 内的 l/t 本身不参与子项累加（父位置在 draw/location 时叠加）。
    int32_t x = pad_l + lp.ml;
    int32_t cy = pad_t + lp.mt;
    if (relative_layout) cy = stack_y + lp.mt;
    // Gravity 是位域组合：必须先按轴掩码再比较（BOTTOM=0x50 含 0x10 位，
    // RIGHT=0x05 含 0x01 位；直接测位会把 BOTTOM|RIGHT 误判成 CENTER）。
    const int32_t hgrav = gravity & 0x07;   // Gravity.HORIZONTAL_GRAVITY_MASK
    const int32_t vgrav = gravity & 0x70;  // Gravity.VERTICAL_GRAVITY_MASK
    if (hgrav == 0x01) {  // CENTER_HORIZONTAL
      // measured width 已扣除左右 margin；居中点即内容区中心。
      x = pad_l + std::max(0, (customer_w - cw) / 2);
    } else if (hgrav == 0x05) {  // RIGHT
      x = self_w - pad_r - lp.mr - cw;
    }
    if (vgrav == 0x10) {  // CENTER_VERTICAL
      cy = pad_t + std::max(0, (customer_h - ch) / 2);
    } else if (vgrav == 0x50) {  // BOTTOM
      cy = self_h - pad_b - lp.mb - ch;
    }
    Value largs[4] = {};
    largs[0].i = x;
    largs[1].i = cy;
    largs[2].i = x + cw;
    largs[3].i = cy + ch;
    if (!CallVirtual(state, child, "layout", {"I", "I", "I", "I"}, "V", largs, 4, nullptr)) {
#if defined(__ANDROID__)
      // 单子项 layout 失败（如 RecyclerView adapter 类型未注册）不中止兄弟
      // 节点布局：AOSP 会抛到主线程，这里记录后继续，保证后续兄弟有 bounds。
      static int child_layout_fail_logs = 0;
      if (child_layout_fail_logs++ < 24) {
        std::string ex_text =
            state.pending_exception != nullptr &&
                    state.pending_exception->klass != nullptr
                ? state.pending_exception->klass->descriptor.c_str()
                : "?";
        if (state.pending_exception != nullptr) {
          for (VClass* c = state.pending_exception->klass; c != nullptr; c = c->super_class) {
            for (auto& f : c->instance_fields) {
              if (f.name != "detailMessage") continue;
              ObjHeader* msg = nullptr;
              std::memcpy(&msg,
                          reinterpret_cast<VObject*>(state.pending_exception.get())->field_data() + f.offset,
                          sizeof(msg));
              if (msg != nullptr) ex_text += ": " + static_cast<VString*>(msg)->ToModifiedUtf8();
              break;
            }
          }
        }
        __android_log_print(ANDROID_LOG_INFO, "NestVmRender", "child layout failed %s: %s",
                            child->klass != nullptr ? child->klass->descriptor.c_str() : "?",
                            ex_text.c_str());
        const auto& bt = state.last_throw_backtrace.get();
        for (size_t bi = 0; bi < bt.size() && bi < 12; ++bi) {
          __android_log_print(ANDROID_LOG_INFO, "NestVmRender", "  layout ex at %s", bt[bi].c_str());
        }
      }
#endif
      state.ClearException();
      continue;
    }
    if (relative_layout) stack_y = cy + ch + lp.mb;
  }
  return Value{};
}

// AOSP View.draw 会在每帧绘制前调用 computeScroll()。Guest 的
// DrawerLayout/ViewDragHelper 等滚动动画依赖该回调推进；只遍历根节点
// 不够，必须覆盖整棵 View 树。
void DispatchViewComputeScrollInternal(VMState& state, VObject* root) {
  // 每帧对整棵 View 树调用 computeScroll。FindInterfaceImpl 沿类链线性比
  // 字符串，此前每帧每个 View 都解析一次，主线程长跑时占 20% CPU。这里按
  // (会话代次, 接收者类) 缓存解析结果（含"仅继承 View 空实现"的负缓存），
  // 命中后直接 InvokeMethod，避免每帧的 VMethod 构造与字符串比较。
  struct ScrollMethodCacheEntry {
    VMethod* method = nullptr;
  };
  static thread_local uint64_t cache_epoch = 0;
  static thread_local std::unordered_map<VClass*, ScrollMethodCacheEntry>
      method_cache;
  if (cache_epoch != state.session_generation) {
    method_cache.clear();
    cache_epoch = state.session_generation;
  }
  std::vector<VObject*> stack;
  stack.push_back(root);
  Value self{};
  while (!stack.empty()) {
    VObject* view = stack.back();
    stack.pop_back();
    if (view == nullptr) continue;
    if (view->klass != nullptr) {
      auto it = method_cache.find(view->klass);
      VMethod* scroll_method = nullptr;
      if (it == method_cache.end()) {
        VMethod scroll_probe;
        scroll_probe.name = "computeScroll";
        scroll_probe.return_type = "V";
        scroll_method = view->klass->FindInterfaceImpl(&scroll_probe);
        // AOSP View.computeScroll 是空默认实现：未覆写的类全部跳过，避免
        // 每帧产生的空调用进入解释器/JIT。
        if (scroll_method != nullptr && scroll_method->declaring != nullptr &&
            scroll_method->declaring->descriptor == "Landroid/view/View;") {
          scroll_method = nullptr;
        }
        method_cache.emplace(view->klass,
                             ScrollMethodCacheEntry{scroll_method});
      } else {
        scroll_method = it->second.method;
      }
      if (scroll_method != nullptr) {
        self.ref = view;
        if (!InvokeMethod(state, scroll_method, &self, 1, nullptr)) {
          state.ClearException();
        }
      }
    }
    VArray* children = ViewChildren(view);
    if (children == nullptr) continue;
    for (int32_t i = children->length - 1; i >= 0; --i) {
      ObjHeader* child = GetArrRef(children, i);
      if (child != nullptr) {
        stack.push_back(reinterpret_cast<VObject*>(child));
      }
    }
  }
}

// android.graphics.Canvas.translate(float, float)：原点平移（取整累积）。
Value CanvasTranslate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 2) {
    // AOSP translate(float,float) 保留浮点平移（Compose 等按亚像素坐标布局）。
    cx->TranslateF(args[0].f, args[1].f);
  }
  return Value{};
}

// ---- Paint/Matrix/Bitmap lib 字段读取（render 缝布局契约；见 lib 源注释）----

uint32_t PaintColor(VObject* paint) {
  if (paint == nullptr) return 0xFF000000u;
  VField* f = FindInstanceField(paint->klass, "mColor");
  return f != nullptr ? static_cast<uint32_t>(GetIField(paint, f->offset)) : 0xFF000000u;
}

int32_t PaintAlpha(VObject* paint) {
  if (paint == nullptr) return 255;
  VField* f = FindInstanceField(paint->klass, "mAlpha");
  return f != nullptr ? std::max(0, std::min(255, GetIField(paint, f->offset)))
                      : 255;
}

float PaintTextSize(VObject* paint) {
  if (paint == nullptr) return 15.0f;
  VField* f = FindInstanceField(paint->klass, "mTextSize");
  return f != nullptr ? GetFField(paint, f->offset) : 15.0f;
}

int32_t PaintTextAlignOrdinal(VObject* paint) {
  if (paint == nullptr) return 0;
  VField* field = FindInstanceField(paint->klass, "mTextAlign");
  if (field == nullptr) return 0;
  VObject* value = reinterpret_cast<VObject*>(GetRefField(paint, field->offset));
  if (value == nullptr) return 0;
  VField* ordinal = FindInstanceField(value->klass, "ordinal");
  return ordinal == nullptr ? 0 : GetIField(value, ordinal->offset);
}

float PaintLetterSpacing(VObject* paint) {
  if (paint == nullptr) return 0.0f;
  VField* field = FindInstanceField(paint->klass, "mLetterSpacing");
  return field == nullptr ? 0.0f : GetFField(paint, field->offset);
}

int64_t PaintFontHandle(VObject* paint) {
  if (paint == nullptr) return 0;
  VField* field = FindInstanceField(paint->klass, "mTypeface");
  if (field == nullptr) return 0;
  ObjHeader* ref = GetRefField(paint, field->offset);
  if (ref == nullptr) return 0;
  VObject* typeface = reinterpret_cast<VObject*>(ref);
  VField* handle_field = FindInstanceField(typeface->klass, "mNativeHandle");
  return handle_field != nullptr ? GetLField(typeface, handle_field->offset) : 0;
}

float PaintTextScaleX(VObject* paint) {
  if (paint == nullptr) return 1.0f;
  VField* field = FindInstanceField(paint->klass, "mTextScaleX");
  return field == nullptr ? 1.0f : GetFField(paint, field->offset);
}

float PaintStrokeWidth(VObject* paint) {
  if (paint == nullptr) return 0.0f;
  VField* f = FindInstanceField(paint->klass, "mStrokeWidth");
  return f != nullptr ? GetFField(paint, f->offset) : 0.0f;
}

// Paint$Style 枚举 ordinal（0=FILL, 1=STROKE, 2=FILL_AND_STROKE）。
int PaintStyleOrdinal(VObject* paint) {
  if (paint == nullptr) return 0;
  VField* f = FindInstanceField(paint->klass, "mStyle");
  if (f == nullptr) return 0;
  ObjHeader* ref = GetRefField(paint, f->offset);
  if (ref == nullptr) return 0;
  VObject* style = reinterpret_cast<VObject*>(ref);
  VField* of = FindInstanceField(style->klass, "ordinal");
  return of != nullptr ? GetIField(style, of->offset) : 0;
}

// Paint$Cap 枚举 ordinal（0=BUTT, 1=ROUND, 2=SQUARE）。
int PaintStrokeCapOrdinal(VObject* paint) {
  if (paint == nullptr) return 0;
  VField* f = FindInstanceField(paint->klass, "mStrokeCap");
  if (f == nullptr) return 0;
  ObjHeader* ref = GetRefField(paint, f->offset);
  if (ref == nullptr) return 0;
  VObject* cap = reinterpret_cast<VObject*>(ref);
  VField* of = FindInstanceField(cap->klass, "ordinal");
  return of != nullptr ? GetIField(cap, of->offset) : 0;
}

int PaintStrokeJoinOrdinal(VObject* paint) {
  if (paint == nullptr) return 0;
  VField* f = FindInstanceField(paint->klass, "mStrokeJoin");
  if (f == nullptr) return 0;
  ObjHeader* ref = GetRefField(paint, f->offset);
  if (ref == nullptr) return 0;
  VObject* join = reinterpret_cast<VObject*>(ref);
  VField* of = FindInstanceField(join->klass, "ordinal");
  return of != nullptr ? GetIField(join, of->offset) : 0;
}

bool ReadFloatArrayField(VObject* object, const char* name,
                         std::vector<float>* values) {
  if (object == nullptr || values == nullptr) return false;
  VField* field = FindInstanceField(object->klass, name);
  if (field == nullptr) return false;
  VArray* array = reinterpret_cast<VArray*>(GetRefField(object, field->offset));
  if (array == nullptr) return false;
  values->resize(static_cast<size_t>(std::max(0, array->length)));
  for (int32_t i = 0; i < array->length; ++i) {
    uint32_t bits = static_cast<uint32_t>(array->load_raw(i));
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    (*values)[static_cast<size_t>(i)] = value;
  }
  return true;
}

bool ReadIntArrayField(VObject* object, const char* name,
                       std::vector<int32_t>* values) {
  if (object == nullptr || values == nullptr) return false;
  VField* field = FindInstanceField(object->klass, name);
  if (field == nullptr) return false;
  VArray* array = reinterpret_cast<VArray*>(GetRefField(object, field->offset));
  if (array == nullptr) return false;
  values->resize(static_cast<size_t>(std::max(0, array->length)));
  for (int32_t i = 0; i < array->length; ++i) {
    (*values)[static_cast<size_t>(i)] = static_cast<int32_t>(array->load_raw(i));
  }
  return true;
}

bool BitmapRead(VObject* bmp, int32_t* w, int32_t* h, const int32_t** buf);
bool MatrixRead6(VObject* mo, float out[6]);

bool ReadPaintShader(VObject* paint, nestvm::runtime::SkiaShaderSpec* shader) {
  if (paint == nullptr || shader == nullptr) return false;
  auto enum_ordinal = [](VObject* value) {
    if (value == nullptr || value->klass == nullptr) return -1;
    VField* field = FindInstanceField(value->klass, "ordinal");
    return field == nullptr ? -1 : GetIField(value, field->offset);
  };
  auto object_field = [&](const char* name) -> VObject* {
    VField* part = FindInstanceField(paint->klass, name);
    return part == nullptr
               ? nullptr
               : reinterpret_cast<VObject*>(GetRefField(paint, part->offset));
  };
  VObject* xfermode = object_field("mXfermode");
  if (xfermode != nullptr && xfermode->klass != nullptr &&
      xfermode->klass->descriptor == "Landroid/graphics/PorterDuffXfermode;") {
    VField* mode_field = FindInstanceField(xfermode->klass, "mode");
    if (mode_field != nullptr) {
      shader->blend_mode = enum_ordinal(
          reinterpret_cast<VObject*>(GetRefField(xfermode, mode_field->offset)));
    }
  } else {
    shader->blend_mode = enum_ordinal(object_field("mBlendMode"));
  }
  VObject* filter = object_field("mColorFilter");
  if (filter != nullptr && filter->klass != nullptr &&
      filter->klass->descriptor ==
          "Landroid/graphics/PorterDuffColorFilter;") {
    VField* color_field = FindInstanceField(filter->klass, "color");
    VField* mode_field = FindInstanceField(filter->klass, "mode");
    if (color_field != nullptr) {
      shader->filter_color = GetIField(filter, color_field->offset);
    }
    if (mode_field != nullptr) {
      shader->filter_mode = enum_ordinal(
          reinterpret_cast<VObject*>(GetRefField(filter, mode_field->offset)));
    }
  }
  VObject* mask = object_field("mMaskFilter");
  if (mask != nullptr && mask->klass != nullptr &&
      mask->klass->descriptor == "Landroid/graphics/BlurMaskFilter;") {
    VField* radius = FindInstanceField(mask->klass, "mRadius");
    if (radius != nullptr) {
      shader->mask_blur_radius = std::max(0.0f, GetFField(mask, radius->offset));
    }
    VField* blur = FindInstanceField(mask->klass, "mBlur");
    if (blur != nullptr) {
      shader->mask_blur_style = enum_ordinal(
          reinterpret_cast<VObject*>(GetRefField(mask, blur->offset)));
    }
  }
  auto has_extra = [&]() {
    return shader->blend_mode >= 0 || shader->filter_mode >= 0 ||
           shader->mask_blur_radius > 0.0f;
  };
  VField* field = FindInstanceField(paint->klass, "mShader");
  if (field == nullptr) {
    return has_extra();
  }
  VObject* value = reinterpret_cast<VObject*>(GetRefField(paint, field->offset));
  if (value == nullptr || value->klass == nullptr) {
    return has_extra();
  }
  const std::string& descriptor = value->klass->descriptor;
  std::vector<float> positions;
  auto read_float = [&](const char* name) {
    VField* part = FindInstanceField(value->klass, name);
    return part == nullptr ? 0.0f : GetFField(value, part->offset);
  };
  auto read_shader_local_matrix = [&]() {
    VField* lm = FindInstanceField(value->klass, "mLocalMatrix");
    if (lm == nullptr) return;
    VObject* matrix = reinterpret_cast<VObject*>(GetRefField(value, lm->offset));
    if (matrix == nullptr) return;
    if (MatrixRead6(matrix, shader->local_matrix)) {
      shader->has_local_matrix = true;
    }
  };
  if (descriptor == "Landroid/graphics/LinearGradient;") {
    shader->type = nestvm::runtime::SkiaShaderSpec::Type::kLinear;
    shader->params[0] = read_float("x0");
    shader->params[1] = read_float("y0");
    shader->params[2] = read_float("x1");
    shader->params[3] = read_float("y1");
    ReadIntArrayField(value, "colors", &shader->colors);
    if (ReadFloatArrayField(value, "positions", &positions)) {
      shader->positions = std::move(positions);
    }
    read_shader_local_matrix();
  } else if (descriptor == "Landroid/graphics/RadialGradient;") {
    shader->type = nestvm::runtime::SkiaShaderSpec::Type::kRadial;
    shader->params[0] = read_float("centerX");
    shader->params[1] = read_float("centerY");
    shader->params[2] = read_float("radius");
    ReadIntArrayField(value, "colors", &shader->colors);
    if (ReadFloatArrayField(value, "stops", &positions)) {
      shader->positions = std::move(positions);
    }
    read_shader_local_matrix();
  } else if (descriptor == "Landroid/graphics/BitmapShader;") {
    shader->type = nestvm::runtime::SkiaShaderSpec::Type::kBitmap;
    VField* bitmap_field = FindInstanceField(value->klass, "mBitmap");
    VObject* bitmap =
        bitmap_field == nullptr
            ? nullptr
            : reinterpret_cast<VObject*>(GetRefField(value, bitmap_field->offset));
    int32_t bw = 0;
    int32_t bh = 0;
    const int32_t* buffer = nullptr;
    if (BitmapRead(bitmap, &bw, &bh, &buffer) && buffer != nullptr && bw > 0 &&
        bh > 0 && static_cast<int64_t>(bw) * bh <= 16 * 1024 * 1024) {
      shader->bitmap_width = bw;
      shader->bitmap_height = bh;
      shader->bitmap_pixels.resize(static_cast<size_t>(bw) * bh);
      std::memcpy(shader->bitmap_pixels.data(), buffer,
                  shader->bitmap_pixels.size() * sizeof(int32_t));
    }
    VField* tx = FindInstanceField(value->klass, "tileModeX");
    VField* ty = FindInstanceField(value->klass, "tileModeY");
    shader->tile_mode_x = tx == nullptr ? 0 : GetIField(value, tx->offset);
    shader->tile_mode_y = ty == nullptr ? 0 : GetIField(value, ty->offset);
    VField* lm = FindInstanceField(value->klass, "mLocalMatrix");
    if (lm != nullptr) {
      VObject* matrix = reinterpret_cast<VObject*>(GetRefField(value, lm->offset));
      if (matrix != nullptr) MatrixRead6(matrix, shader->bitmap_matrix);
    }
    return !shader->bitmap_pixels.empty() || has_extra();
  } else {
    return has_extra();
  }
  VField* tile = FindInstanceField(value->klass, "tileMode");
  shader->tile_mode = tile == nullptr ? 0 : GetIField(value, tile->offset);
  return !shader->colors.empty() || has_extra();
}

bool PaintAntiAlias(VObject* paint) {
  if (paint == nullptr) return false;
  VField* flags = FindInstanceField(paint->klass, "mFlags");
  return flags != nullptr && (GetIField(paint, flags->offset) & 1) != 0;
}

std::vector<float> RectPathCommands(float left, float top, float right,
                                    float bottom) {
  return {0, left, top, 1, right, top, 1, right, bottom, 1, left,
          bottom, 4};
}

std::vector<float> RoundedRectPathCommands(float left, float top, float right,
                                           float bottom, float rx, float ry) {
  constexpr float kappa = 0.55228475f;
  rx = std::max(0.0f, std::min(rx, (right - left) * 0.5f));
  ry = std::max(0.0f, std::min(ry, (bottom - top) * 0.5f));
  if (rx <= 0.0f || ry <= 0.0f) return RectPathCommands(left, top, right, bottom);
  const float kx = rx * kappa;
  const float ky = ry * kappa;
  return {
      0, left + rx, top,
      1, right - rx, top,
      3, right - rx + kx, top, right, top + ry - ky, right, top + ry,
      1, right, bottom - ry,
      3, right, bottom - ry + ky, right - rx + kx, bottom, right - rx, bottom,
      1, left + rx, bottom,
      3, left + rx - kx, bottom, left, bottom - ry + ky, left, bottom - ry,
      1, left, top + ry,
      3, left, top + ry - ky, left + rx - kx, top, left + rx, top,
      4};
}

std::vector<float> CirclePathCommands(float cx, float cy, float radius) {
  return RoundedRectPathCommands(cx - radius, cy - radius, cx + radius,
                                 cy + radius, radius, radius);
}

// AOSP Canvas.drawArc 几何近似：每段 <= 90° 的三次 Bezier，误差与平台
// Path.addArc 同量级。0° 在 3 点钟方向，正 sweep 顺时针（屏幕坐标 y 向下）。
std::vector<float> ArcPathCommands(float l, float t, float r, float b,
                                   float start_angle, float sweep_angle,
                                   bool use_center) {
  std::vector<float> commands;
  const float left = std::min(l, r);
  const float right = std::max(l, r);
  const float top = std::min(t, b);
  const float bottom = std::max(t, b);
  const float cx = (left + right) * 0.5f;
  const float cy = (top + bottom) * 0.5f;
  const float rx = (right - left) * 0.5f;
  const float ry = (bottom - top) * 0.5f;
  if (rx <= 0.0f || ry <= 0.0f || sweep_angle == 0.0f) return commands;
  if (sweep_angle > 360.0f) sweep_angle = 360.0f;
  if (sweep_angle < -360.0f) sweep_angle = -360.0f;
  constexpr float kPi = 3.14159265358979323846f;
  auto point = [&](float rad, float* x, float* y) {
    *x = cx + rx * std::cos(rad);
    *y = cy + ry * std::sin(rad);
  };
  const float start_rad = start_angle * kPi / 180.0f;
  const float sweep_rad = sweep_angle * kPi / 180.0f;
  const int32_t segments = std::max(
      1, static_cast<int32_t>(std::ceil(std::fabs(sweep_angle) / 90.0f)));
  const float delta = sweep_rad / static_cast<float>(segments);
  const float k = 4.0f / 3.0f * std::tan(delta * 0.25f);
  float start_x = 0.0f;
  float start_y = 0.0f;
  point(start_rad, &start_x, &start_y);
  if (use_center) {
    commands.push_back(0);
    commands.push_back(cx);
    commands.push_back(cy);
    commands.push_back(1);
    commands.push_back(start_x);
    commands.push_back(start_y);
  } else {
    commands.push_back(0);
    commands.push_back(start_x);
    commands.push_back(start_y);
  }
  for (int32_t i = 0; i < segments; ++i) {
    const float a0 = start_rad + delta * static_cast<float>(i);
    const float a1 = a0 + delta;
    float x0, y0, x1, y1;
    point(a0, &x0, &y0);
    point(a1, &x1, &y1);
    const float dx0 = -rx * std::sin(a0);
    const float dy0 = ry * std::cos(a0);
    const float dx1 = -rx * std::sin(a1);
    const float dy1 = ry * std::cos(a1);
    commands.push_back(3);
    commands.push_back(x0 + k * dx0);
    commands.push_back(y0 + k * dy0);
    commands.push_back(x1 - k * dx1);
    commands.push_back(y1 - k * dy1);
    commands.push_back(x1);
    commands.push_back(y1);
  }
  if (use_center || std::fabs(sweep_angle) >= 360.0f) commands.push_back(4);
  return commands;
}

bool RasterizePathCommands(Canvas* canvas, const std::vector<float>& commands,
                           int32_t fill_type, VObject* paint,
                           const nestvm::runtime::SkiaShaderSpec& shader) {
  if (canvas == nullptr || commands.empty()) return false;
  // Canvas(Bitmap) 光栅化没有 Skia 的 CTM 栈：先把路径点按当前 canvas 矩阵
  // 变换到设备空间，再把同一 CTM 合成进 shader 局部矩阵（AOSP 语义：
  // shader 坐标同样受 canvas 变换影响）。否则 scale/translate 后画圆角图会
  // 出现位图只覆盖左上角、其余按 CLAMP 拉伸的花屏。
  float ctm[6];
  canvas->GetMatrix6(ctm);
  const bool identity_ctm =
      ctm[0] == 1.0f && ctm[1] == 0.0f && ctm[2] == 0.0f &&
      ctm[3] == 1.0f && ctm[4] == 0.0f && ctm[5] == 0.0f;
  std::vector<float> device_commands;
  const std::vector<float>* raster_commands = &commands;
  if (!identity_ctm) {
    device_commands = commands;
    size_t c = 0;
    while (c < device_commands.size()) {
      int32_t verb = static_cast<int32_t>(device_commands[c++]);
      int32_t points = verb == 0 || verb == 1 ? 1 : verb == 2 ? 2 : verb == 3 ? 3 : 0;
      if (c + static_cast<size_t>(points) * 2 > device_commands.size()) break;
      for (int32_t i = 0; i < points; ++i) {
        const float x = device_commands[c];
        const float y = device_commands[c + 1];
        device_commands[c] = ctm[0] * x + ctm[2] * y + ctm[4];
        device_commands[c + 1] = ctm[1] * x + ctm[3] * y + ctm[5];
        c += 2;
      }
    }
    raster_commands = &device_commands;
  }
  float min_x = std::numeric_limits<float>::max();
  float min_y = std::numeric_limits<float>::max();
  float max_x = std::numeric_limits<float>::lowest();
  float max_y = std::numeric_limits<float>::lowest();
  size_t cursor = 0;
  auto include = [&](float x, float y) {
    min_x = std::min(min_x, x);
    min_y = std::min(min_y, y);
    max_x = std::max(max_x, x);
    max_y = std::max(max_y, y);
  };
  while (cursor < raster_commands->size()) {
    int32_t verb = static_cast<int32_t>((*raster_commands)[cursor++]);
    int32_t points = verb == 0 || verb == 1 ? 1 : verb == 2 ? 2 : verb == 3 ? 3 : 0;
    if (cursor + static_cast<size_t>(points) * 2 > raster_commands->size()) break;
    for (int32_t i = 0; i < points; ++i) {
      const float x = (*raster_commands)[cursor++];
      const float y = (*raster_commands)[cursor++];
      include(x, y);
    }
  }
  if (min_x > max_x || min_y > max_y) return false;
  const int32_t style = PaintStyleOrdinal(paint);
  const float stroke = std::max(0.0f, PaintStrokeWidth(paint));
  const float padding =
      std::max(2.0f, stroke + 2.0f) + shader.mask_blur_radius * 3.0f;
  const int32_t left = static_cast<int32_t>(std::floor(min_x - padding));
  const int32_t top = static_cast<int32_t>(std::floor(min_y - padding));
  const int32_t width =
      static_cast<int32_t>(std::ceil(max_x + padding)) - left;
  const int32_t height =
      static_cast<int32_t>(std::ceil(max_y + padding)) - top;
  if (width <= 0 || height <= 0 ||
      static_cast<int64_t>(width) * height > 16 * 1024 * 1024) {
    return false;
  }
  nestvm::runtime::SkiaShaderSpec host_shader = shader;
  if (!identity_ctm && host_shader.type == nestvm::runtime::SkiaShaderSpec::Type::kBitmap) {
    const float* bm = shader.bitmap_matrix;
    float out[6];
    out[0] = ctm[0] * bm[0] + ctm[2] * bm[1];
    out[1] = ctm[1] * bm[0] + ctm[3] * bm[1];
    out[2] = ctm[0] * bm[2] + ctm[2] * bm[3];
    out[3] = ctm[1] * bm[2] + ctm[3] * bm[3];
    out[4] = ctm[0] * bm[4] + ctm[2] * bm[5] + ctm[4];
    out[5] = ctm[1] * bm[4] + ctm[3] * bm[5] + ctm[5];
    std::memcpy(host_shader.bitmap_matrix, out, sizeof(out));
  }
  int32_t blend_mode = -1;
  if (canvas->has_external_pixels()) {
    blend_mode = shader.blend_mode;
    host_shader.blend_mode = -1;
  }
  std::vector<int32_t> pixels;
  const bool skia_ok = nestvm::runtime::RequestSkiaPathRaster(
      *raster_commands, fill_type, left, top, width, height, PaintColor(paint),
      stroke, style, PaintStrokeCapOrdinal(paint),
      PaintStrokeJoinOrdinal(paint), PaintAntiAlias(paint), &pixels,
      &host_shader);
  if (!skia_ok) return false;
  canvas->DrawBitmapBlock(pixels.data(), width, height, 0, 0, width,
                          height, static_cast<float>(left),
                          static_cast<float>(top),
                          static_cast<float>(left + width),
                          static_cast<float>(top + height), {}, blend_mode);
  return true;
}

// Matrix.mValues float[9] -> 3x2（Android 平面序 {MSCALE_X,MSKEW_X,MTRANS_X,
// MSKEW_Y,SCALE_Y,MTRANS_Y,...} -> {a,b,c,d,e,f}）。
bool MatrixRead6(VObject* mo, float out[6]) {
  out[0] = 1;
  out[1] = 0;
  out[2] = 0;
  out[3] = 1;
  out[4] = 0;
  out[5] = 0;
  if (mo == nullptr) return false;
  VField* f = FindInstanceField(mo->klass, "mValues");
  if (f == nullptr) return false;
  ObjHeader* ref = GetRefField(mo, f->offset);
  if (ref == nullptr) return false;
  VArray* arr = reinterpret_cast<VArray*>(ref);
  if (arr->length < 6) return false;
  auto slot_f = [&](int i) {
    uint32_t bits = static_cast<uint32_t>(arr->load_raw(i));
    float v = 0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
  };
  out[0] = slot_f(0);  // a = MSCALE_X
  out[1] = slot_f(3);  // b = MSKEW_Y
  out[2] = slot_f(1);  // c = MSKEW_X
  out[3] = slot_f(4);  // d = MSCALE_Y
  out[4] = slot_f(2);  // e = MTRANS_X
  out[5] = slot_f(5);  // f = MTRANS_Y
  return true;
}

void MatrixWrite6(VObject* mo, const float in[6]) {
  if (mo == nullptr) return;
  VField* f = FindInstanceField(mo->klass, "mValues");
  if (f == nullptr) return;
  ObjHeader* ref = GetRefField(mo, f->offset);
  if (ref == nullptr) return;
  VArray* arr = reinterpret_cast<VArray*>(ref);
  if (arr->length < 6) return;
  auto set_f = [&](int i, float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    arr->store_raw(i, bits);
  };
  set_f(0, in[0]);
  set_f(3, in[1]);
  set_f(1, in[2]);
  set_f(4, in[3]);
  set_f(2, in[4]);
  set_f(5, in[5]);
}

// ---- AOSP 位图引用语义：DisplayList 共享只读像素缓冲 ----
// 同一个 guest Bitmap（对象 + mBuffer 数组 + 尺寸 + mGeneration）跨帧复用同一
// 只读像素副本；Canvas(Bitmap) 作为宿主可变位图绘制时标记 volatile，不跨帧浅拷贝。
namespace {
struct DrawCacheBitmapKey {
  const void* bitmap;
  const void* buffer;
  int32_t width;
  int32_t height;
  int32_t generation;
  bool operator==(const DrawCacheBitmapKey& o) const {
    return bitmap == o.bitmap && buffer == o.buffer && width == o.width &&
           height == o.height && generation == o.generation;
  }
};
struct DrawCacheBitmapKeyHash {
  size_t operator()(const DrawCacheBitmapKey& k) const {
    size_t h = std::hash<const void*>{}(k.bitmap);
    h ^= std::hash<const void*>{}(k.buffer) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    h ^= static_cast<size_t>(k.width) * 73856093u ^ static_cast<size_t>(k.height) * 19349663u ^
         static_cast<size_t>(k.generation) * 83492791u;
    return h;
  }
};
std::mutex g_draw_bitmap_cache_mu;
std::unordered_map<DrawCacheBitmapKey,
                   std::weak_ptr<const nestvm::render::BitmapPayload>,
                   DrawCacheBitmapKeyHash> g_draw_bitmap_cache;
std::unordered_set<const void*> g_draw_bitmap_volatile;
}  // namespace

void MarkGuestBitmapVolatile(runtime::VObject* bitmap) {
  if (bitmap == nullptr) return;
  std::lock_guard<std::mutex> lock(g_draw_bitmap_cache_mu);
  if (g_draw_bitmap_volatile.size() < 4096) {
    g_draw_bitmap_volatile.insert(bitmap);
  }
}

namespace {
bool DrawCacheIsBitmapVolatile(VObject* bitmap) {
  if (bitmap == nullptr) return false;
  std::lock_guard<std::mutex> lock(g_draw_bitmap_cache_mu);
  return g_draw_bitmap_volatile.count(bitmap) != 0;
}
int32_t DrawCacheBitmapGeneration(VObject* bitmap) {
  VField* gf = FindInstanceField(bitmap->klass, "mGeneration");
  return gf != nullptr ? GetIField(bitmap, gf->offset) : 0;
}
bool DrawCacheBitmapHasEncoded(VObject* bitmap) {
  VField* ef = FindInstanceField(bitmap->klass, "mEncodedBytes");
  return ef != nullptr && GetRefField(bitmap, ef->offset) != nullptr;
}
std::shared_ptr<const nestvm::render::BitmapPayload> EncodeGuestBitmapPayloadImpl(
    VObject* bitmap, bool allow_cache) {
  if (bitmap == nullptr || bitmap->klass == nullptr) return nullptr;
  const int32_t width = ViewI(bitmap, "mWidth");
  const int32_t height = ViewI(bitmap, "mHeight");
  const void* pixel_buffer = runtime::bitmap_pixels::Data(bitmap);
  const int64_t pixel_capacity = runtime::bitmap_pixels::Capacity(bitmap);
  if (width <= 0 || height <= 0 || pixel_buffer == nullptr ||
      static_cast<int64_t>(width) * height > 16777216 ||
      pixel_capacity < static_cast<int64_t>(width) * height) {
    return nullptr;
  }
  const bool volatile_bitmap = DrawCacheIsBitmapVolatile(bitmap);
  const bool use_cache = allow_cache && !volatile_bitmap;
  const DrawCacheBitmapKey key{bitmap, pixel_buffer, width, height,
                               DrawCacheBitmapGeneration(bitmap)};
  if (use_cache) {
    std::lock_guard<std::mutex> lock(g_draw_bitmap_cache_mu);
    auto it = g_draw_bitmap_cache.find(key);
    if (it != g_draw_bitmap_cache.end()) {
      if (auto existing = it->second.lock()) return existing;
    }
  }
  const size_t pixel_bytes =
      static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
  auto bytes = std::make_shared<std::vector<uint8_t>>(8 + pixel_bytes);
  std::memcpy(bytes->data(), &width, sizeof(width));
  std::memcpy(bytes->data() + 4, &height, sizeof(height));
  std::memcpy(bytes->data() + 8, pixel_buffer, pixel_bytes);
  auto payload = std::make_shared<nestvm::render::BitmapPayload>();
  payload->bytes = std::move(bytes);
  payload->width = width;
  payload->height = height;
  if (use_cache) {
    std::lock_guard<std::mutex> lock(g_draw_bitmap_cache_mu);
    if (g_draw_bitmap_cache.size() > 512) {
      for (auto cur = g_draw_bitmap_cache.begin();
           cur != g_draw_bitmap_cache.end();) {
        if (cur->second.expired()) cur = g_draw_bitmap_cache.erase(cur);
        else ++cur;
      }
    }
    g_draw_bitmap_cache[key] = payload;
  }
  return payload;
}

std::shared_ptr<const nestvm::render::BitmapPayload> ShareGuestBitmapPixels(
    VObject* bitmap, const int32_t* buf, int32_t w, int32_t h) {
  if (bitmap == nullptr || buf == nullptr || w <= 0 || h <= 0) return nullptr;
  const size_t count = static_cast<size_t>(w) * static_cast<size_t>(h);
  if (count == 0 || count > (16u << 20)) return nullptr;
  // 与 ViewSnapshot 的 imagePixels 共用同一份 [w][h][ARGB] 缓冲；
  // 带 mEncodedBytes 的位图保持原有语义（不进共享缓存，按需现编码）。
  return EncodeGuestBitmapPayloadImpl(bitmap, !DrawCacheBitmapHasEncoded(bitmap));
}
}  // namespace

// Bitmap：mWidth/mHeight/mPixels（堆外 ARGB 像素指针，见 core/bitmap_pixels）。
bool BitmapRead(VObject* bmp, int32_t* w, int32_t* h, const int32_t** buf) {
  if (bmp == nullptr) return false;
  VField* wf = FindInstanceField(bmp->klass, "mWidth");
  VField* hf = FindInstanceField(bmp->klass, "mHeight");
  if (wf == nullptr || hf == nullptr) return false;
  *w = GetIField(bmp, wf->offset);
  *h = GetIField(bmp, hf->offset);
  *buf = static_cast<const int32_t*>(runtime::bitmap_pixels::Data(bmp));
  return true;
}

VArray* BitmapEncodedBytes(VObject* bmp) {
  if (bmp == nullptr) return nullptr;
  VField* f = FindInstanceField(bmp->klass, "mEncodedBytes");
  if (f == nullptr) return nullptr;
  return reinterpret_cast<VArray*>(GetRefField(bmp, f->offset));
}

void CopyBitmapEncodedBytes(VObject* target, VObject* source) {
  if (target == nullptr || source == nullptr || target == source) return;
  VArray* bytes = BitmapEncodedBytes(source);
  if (bytes == nullptr || bytes->length <= 0) return;
  VField* f = FindInstanceField(target->klass, "mEncodedBytes");
  if (f != nullptr) {
    ObjHeader* ref = reinterpret_cast<ObjHeader*>(bytes);
    std::memcpy(target->field_data() + f->offset, &ref, sizeof(ref));
  }
}

// 资源侧位图（Resources.getDrawable / 头解）在 VM 内只挂 mEncodedBytes，
// 一旦被 Canvas 像素级消费（drawBitmap / Canvas(Bitmap) / setBitmap），按 AOSP
// 语义此刻位图必须可绘制：惰性解码到堆外像素缓冲区并回填 mPixels/mWidth/mHeight。
bool EnsureBitmapPixels(VMState& state, VObject* bmp) {
  if (bmp == nullptr || bmp->klass == nullptr) return false;
  if (runtime::bitmap_pixels::Data(bmp) != nullptr) return true;
  VArray* enc = BitmapEncodedBytes(bmp);
  if (enc == nullptr || enc->length <= 0 || enc->length > (64 << 20)) return false;
  if (state.linker == nullptr) return false;
  void* pixels = nullptr;
  int32_t decoded_w = 0;
  int32_t decoded_h = 0;
  const uint8_t* data = reinterpret_cast<const uint8_t*>(enc->data());
  const size_t size = static_cast<size_t>(enc->length);
#if defined(__ANDROID__)
  AImageDecoder* decoder = nullptr;
  if (AImageDecoder_createFromBuffer(data, size, &decoder) == 0 && decoder != nullptr) {
    AImageDecoder_setUnpremultipliedRequired(decoder, true);
    const AImageDecoderHeaderInfo* header = AImageDecoder_getHeaderInfo(decoder);
    const int32_t width = header != nullptr ? AImageDecoderHeaderInfo_getWidth(header) : 0;
    const int32_t height = header != nullptr ? AImageDecoderHeaderInfo_getHeight(header) : 0;
    if (width > 0 && height > 0 &&
        static_cast<int64_t>(width) * height <= 16'777'216 &&
        AImageDecoder_setAndroidBitmapFormat(decoder, ANDROID_BITMAP_FORMAT_RGBA_8888) == 0) {
      const size_t stride = AImageDecoder_getMinimumStride(decoder);
      const size_t pixel_count = static_cast<size_t>(width) * height;
      if (stride == static_cast<size_t>(width) * 4) {
        void* direct = std::malloc(pixel_count * sizeof(uint32_t));
        if (direct != nullptr &&
            AImageDecoder_decodeImage(decoder, direct, stride,
                                      stride * static_cast<size_t>(height)) == 0) {
          uint8_t* raw = static_cast<uint8_t*>(direct);
          for (size_t i = 0; i < pixel_count; ++i) {
            const uint8_t r = raw[i * 4];
            raw[i * 4] = raw[i * 4 + 2];
            raw[i * 4 + 2] = r;
          }
          pixels = direct;
          decoded_w = width;
          decoded_h = height;
        } else if (direct != nullptr) {
          std::free(direct);
        }
      } else if (stride >= static_cast<size_t>(width) * 4) {
        std::vector<uint8_t> rgba(stride * static_cast<size_t>(height));
        if (AImageDecoder_decodeImage(decoder, rgba.data(), stride, rgba.size()) == 0) {
          int32_t* argb = static_cast<int32_t*>(std::malloc(pixel_count * sizeof(int32_t)));
          if (argb != nullptr) {
            for (int32_t y = 0; y < height; ++y) {
              const uint8_t* row = rgba.data() + static_cast<size_t>(y) * stride;
              for (int32_t x = 0; x < width; ++x) {
                const uint8_t* px = row + static_cast<size_t>(x) * 4;
                argb[static_cast<size_t>(y) * width + x] =
                    (static_cast<int32_t>(px[3]) << 24) |
                    (static_cast<int32_t>(px[0]) << 16) |
                    (static_cast<int32_t>(px[1]) << 8) |
                    static_cast<int32_t>(px[2]);
              }
            }
            pixels = argb;
            decoded_w = width;
            decoded_h = height;
          }
        }
      }
    }
    AImageDecoder_delete(decoder);
  }
#endif
  if (pixels == nullptr) {
    int hw = 0;
    int hh = 0;
    std::vector<int32_t> host;
    if (!nestvm::runtime::RequestHostImageDecode(std::vector<uint8_t>(data, data + size), 1,
                                                 false, &hw, &hh, &host) ||
        host.empty() || hw <= 0 || hh <= 0) {
      return false;
    }
    const size_t count = host.size();
    void* copy = std::malloc(count * sizeof(int32_t));
    if (copy == nullptr) return false;
    std::memcpy(copy, host.data(), count * sizeof(int32_t));
    pixels = copy;
    decoded_w = hw;
    decoded_h = hh;
  }
  if (pixels == nullptr || decoded_w <= 0 || decoded_h <= 0) {
    std::free(pixels);
    return false;
  }
  runtime::bitmap_pixels::Adopt(state, bmp, pixels,
                                static_cast<size_t>(decoded_w) *
                                    static_cast<size_t>(decoded_h));
  if (VField* wf = FindInstanceField(bmp->klass, "mWidth")) {
    SetIField(bmp, wf->offset, decoded_w);
  }
  if (VField* hf = FindInstanceField(bmp->klass, "mHeight")) {
    SetIField(bmp, hf->offset, decoded_h);
  }
  return true;
}

// Rect/RectF 字段读取
bool RectReadI(VObject* ro, int32_t out[4]) {
  static const char* kNames[4] = {"left", "top", "right", "bottom"};
  if (ro == nullptr) return false;
  for (int i = 0; i < 4; i++) {
    VField* f = FindInstanceField(ro->klass, kNames[i]);
    if (f == nullptr) return false;
    out[i] = GetIField(ro, f->offset);
  }
  return true;
}

bool RectReadF(VObject* ro, float out[4]) {
  static const char* kNames[4] = {"left", "top", "right", "bottom"};
  if (ro == nullptr) return false;
  for (int i = 0; i < 4; i++) {
    VField* f = FindInstanceField(ro->klass, kNames[i]);
    if (f == nullptr) return false;
    out[i] = GetFField(ro, f->offset);
  }
  return true;
}

// ---- Canvas intrinsics（android.graphics.Canvas 全面；docs 10 章 19.4 缝）----

Value CanvasCtor(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  VField* f = FindInstanceField(self->klass, "mNativePtr");
  if (f != nullptr) SetLField(self, f->offset, reinterpret_cast<int64_t>(new Canvas()));
  return Value{};
}

Value CanvasCtorBitmap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = new Canvas();
  if (n >= 1 && args[0].ref != nullptr) {
    int32_t w = 0;
    int32_t h = 0;
    const int32_t* buf = nullptr;
    VObject* bmp = reinterpret_cast<VObject*>(args[0].ref);
    EnsureBitmapPixels(state, bmp);
    if (BitmapRead(bmp, &w, &h, &buf) && buf != nullptr) {
      static std::atomic<int> cb_n{0};
      if (cb_n.fetch_add(1) < 40) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmGlyph",
                            "Canvas(Bitmap) %dx%d buf=%p", w, h,
                            static_cast<const void*>(buf));
      }
      cx->SetExternalPixels(reinterpret_cast<uint32_t*>(const_cast<int32_t*>(buf)), w, h);
      cx->SetBitmapOwner(bmp);
      MarkGuestBitmapVolatile(bmp);
    }
  }
  VField* f = FindInstanceField(self->klass, "mNativePtr");
  if (f != nullptr) SetLField(self, f->offset, reinterpret_cast<int64_t>(cx));
  return Value{};
}

Value CanvasIsBitmap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  Value result{};
  result.i = (cx != nullptr && cx->has_external_pixels()) ? 1 : 0;
  return result;
}

Value CanvasSetBitmap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 1 && args[0].ref != nullptr) {
    int32_t w = 0;
    int32_t h = 0;
    const int32_t* buf = nullptr;
    VObject* bmp = reinterpret_cast<VObject*>(args[0].ref);
    EnsureBitmapPixels(state, bmp);
    if (BitmapRead(bmp, &w, &h, &buf) && buf != nullptr) {
      cx->SetExternalPixels(reinterpret_cast<uint32_t*>(const_cast<int32_t*>(buf)), w, h);
      cx->SetBitmapOwner(bmp);
      MarkGuestBitmapVolatile(bmp);
    }
  }
  return Value{};
}

// ---- RenderNode / RecordingCanvas（AOSP 显示列表语义）----
struct GuestRenderNode {
  nestvm::render::DrawCommandRecorder recorder;
  Canvas* recording_canvas = nullptr;
  int32_t rec_w = -1;
  int32_t rec_h = -1;
  bool has_display_list = false;
  // Java 侧属性快照：由 RenderNode 的 nativeSyncState() 在 setter 后同步。
  // 嵌套显示列表只保存 GuestRenderNode*，回放时读取这里的最新值，
  // 保证父层未重录时子层 alpha/transform/clip 仍实时生效。
  int32_t left = 0;
  int32_t top = 0;
  int32_t right = 0;
  int32_t bottom = 0;
  float alpha = 1.0f;
  float tx = 0.0f;
  float ty = 0.0f;
  float sx = 1.0f;
  float sy = 1.0f;
  float rz = 0.0f;
  float px = 0.0f;
  float py = 0.0f;
  bool pivot_set = false;
  bool clip_to_bounds = false;
  bool clip_set = false;
  int32_t clip_l = 0;
  int32_t clip_t = 0;
  int32_t clip_r = 0;
  int32_t clip_b = 0;
};

static std::atomic<int> g_cd_rect{0}, g_cd_rr{0}, g_cd_text{0}, g_cd_bmp{0}, g_cd_total{0};
GuestRenderNode* UnwrapRenderNode(VObject* obj) {
  if (obj == nullptr || obj->klass == nullptr) return nullptr;
  VField* f = FindInstanceField(obj->klass, "mNativePtr");
  if (f == nullptr) return nullptr;
  return reinterpret_cast<GuestRenderNode*>(GetLField(obj, f->offset));
}

VObject* WrapCanvasWithDesc(VMState& state, const char* desc, Canvas* native) {
  if (native == nullptr) return nullptr;
  VClass* k = state.linker->FindClass(desc);
  if (k == nullptr) return nullptr;
  VField* slot = FindInstanceField(k, "mNativePtr");
  if (slot == nullptr) return nullptr;
  VObject* o = state.linker->AllocObject(k);
  if (o == nullptr) return nullptr;
  SetLField(o, slot->offset, reinterpret_cast<int64_t>(native));
  return o;
}

int32_t RenderNodeFieldI(VObject* obj, const char* name, int32_t def) {
  VField* f = FindInstanceField(obj->klass, name);
  return f != nullptr ? GetIField(obj, f->offset) : def;
}

float RenderNodeFieldF(VObject* obj, const char* name, float def) {
  VField* f = FindInstanceField(obj->klass, name);
  return f != nullptr ? GetFField(obj, f->offset) : def;
}

bool RenderNodeFieldZ(VObject* obj, const char* name, bool def) {
  VField* f = FindInstanceField(obj->klass, name);
  return f != nullptr ? GetIField(obj, f->offset) != 0 : def;
}

// Java RenderNode 属性 -> GuestRenderNode 原生快照（setter 后由 nativeSyncState 调用）。
void SyncRenderNodeFields(VObject* node, GuestRenderNode* rn) {
  if (node == nullptr || rn == nullptr || node->klass == nullptr) return;
  rn->left = RenderNodeFieldI(node, "mLeft", 0);
  rn->top = RenderNodeFieldI(node, "mTop", 0);
  rn->right = RenderNodeFieldI(node, "mRight", 0);
  rn->bottom = RenderNodeFieldI(node, "mBottom", 0);
  rn->alpha = RenderNodeFieldF(node, "mAlpha", 1.0f);
  rn->tx = RenderNodeFieldF(node, "mTranslationX", 0.0f);
  rn->ty = RenderNodeFieldF(node, "mTranslationY", 0.0f);
  rn->sx = RenderNodeFieldF(node, "mScaleX", 1.0f);
  rn->sy = RenderNodeFieldF(node, "mScaleY", 1.0f);
  rn->rz = RenderNodeFieldF(node, "mRotationZ", 0.0f);
  rn->px = RenderNodeFieldF(node, "mPivotX", 0.0f);
  rn->py = RenderNodeFieldF(node, "mPivotY", 0.0f);
  rn->pivot_set = RenderNodeFieldZ(node, "mPivotSet", false);
  rn->clip_to_bounds = RenderNodeFieldZ(node, "mClipToBounds", false);
  rn->clip_set = RenderNodeFieldZ(node, "mClipSet", false);
  rn->clip_l = RenderNodeFieldI(node, "mClipLeft", 0);
  rn->clip_t = RenderNodeFieldI(node, "mClipTop", 0);
  rn->clip_r = RenderNodeFieldI(node, "mClipRight", 0);
  rn->clip_b = RenderNodeFieldI(node, "mClipBottom", 0);
}

// 将录制的显示列表命令回放到上层画布 sink（绘制命令流协议）。
void DrawGuestRenderNodeToSink(GuestRenderNode* rn,
                               nestvm::render::DrawSink* sink,
                               int32_t fallback_w, int32_t fallback_h);
void ReplayRenderNodeCommands(const std::vector<nestvm::render::DrawCommand>& stream,
                              nestvm::render::DrawSink* sink) {
  using nestvm::render::DrawOp;
  for (const auto& cmd : stream) {
    switch (cmd.op) {
      case DrawOp::kFrameBegin:
        break;
      case DrawOp::kSave:
        sink->OnSave();
        break;
      case DrawOp::kRestore:
        sink->OnRestore();
        break;
      case DrawOp::kRestoreToCount:
        sink->OnRestoreToCount(cmd.i[0]);
        break;
      case DrawOp::kTranslate:
        sink->OnTranslate(cmd.f[0], cmd.f[1]);
        break;
      case DrawOp::kConcatMatrix: {
        float m[6] = {cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3],
                      static_cast<float>(cmd.i[0]) / 4096.0f,
                      static_cast<float>(cmd.i[1]) / 4096.0f};
        sink->OnConcatMatrix(m);
        break;
      }
      case DrawOp::kSetMatrix: {
        float m[6] = {cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3],
                      static_cast<float>(cmd.i[0]) / 4096.0f,
                      static_cast<float>(cmd.i[1]) / 4096.0f};
        sink->OnSetMatrix(m);
        break;
      }
      case DrawOp::kClipRect:
        sink->OnClipRect(cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3]);
        break;
      case DrawOp::kClipPath: {
        if (cmd.bits.empty()) break;
        std::vector<float> floats(cmd.bits.size());
        std::memcpy(floats.data(), cmd.bits.data(),
                    cmd.bits.size() * sizeof(uint32_t));
        sink->OnClipPath(floats.data(), static_cast<int32_t>(floats.size()),
                         cmd.i[0]);
        break;
      }
      case DrawOp::kSaveLayerAlpha:
        sink->OnSaveLayerAlpha(cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3], cmd.i[0]);
        break;
      case DrawOp::kDrawRenderNode:
        if (cmd.render_node != nullptr) {
          DrawGuestRenderNodeToSink(static_cast<GuestRenderNode*>(cmd.render_node),
                                    sink, 0, 0);
        }
        break;
      case DrawOp::kFillRect:
        sink->OnFillRect(cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3], cmd.color);
        break;
      case DrawOp::kFillRectGradient: {
        const int32_t stop_count = cmd.i[3];
        if (stop_count <= 0 || stop_count > 64) break;
        float shader_params[4] = {};
        float local_matrix[6] = {1, 0, 0, 1, 0, 0};
        auto fbits = [](uint32_t bits) {
          float v = 0.0f;
          std::memcpy(&v, &bits, sizeof(v));
          return v;
        };
        if (cmd.bits.size() >= 10u + static_cast<size_t>(stop_count) * 2u) {
          for (int k = 0; k < 4; ++k) shader_params[k] = fbits(cmd.bits[k]);
          for (int k = 0; k < 6; ++k) local_matrix[k] = fbits(cmd.bits[4 + k]);
        }
        std::vector<int32_t> colors(static_cast<size_t>(stop_count));
        std::vector<float> positions(static_cast<size_t>(stop_count));
        for (int32_t k = 0; k < stop_count; ++k) {
          colors[static_cast<size_t>(k)] =
              cmd.bits.size() > 10u + static_cast<size_t>(k)
                  ? static_cast<int32_t>(cmd.bits[10u + static_cast<size_t>(k)])
                  : 0;
          positions[static_cast<size_t>(k)] =
              cmd.bits.size() > 10u + static_cast<size_t>(stop_count) +
                                      static_cast<size_t>(k)
                  ? fbits(cmd.bits[10u + static_cast<size_t>(stop_count) +
                                   static_cast<size_t>(k)])
                  : 0.0f;
        }
        sink->OnFillRectGradient(cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3], cmd.i[0],
                                 shader_params, colors.data(), positions.data(),
                                 stop_count, cmd.i[1], local_matrix,
                                 cmd.i[4] != 0, cmd.i[2]);
        break;
      }
      case DrawOp::kDrawText: {
        const uint16_t* chars =
            cmd.text.empty() ? nullptr
                             : reinterpret_cast<const uint16_t*>(cmd.text.data());
        const int64_t font_handle =
            static_cast<int64_t>(static_cast<uint32_t>(cmd.i[4])) |
            (static_cast<int64_t>(static_cast<uint32_t>(cmd.i[5])) << 32);
        const float scale_x = cmd.f[1] > 0.0f ? cmd.f[1] : 1.0f;
        sink->OnDrawTextStyled(chars, static_cast<int32_t>(cmd.text.size()),
                               cmd.i[0], cmd.i[1], cmd.f[0], cmd.color, cmd.i[2],
                               static_cast<float>(cmd.i[3]) / 4096.0f,
                               font_handle, scale_x);
        break;
      }
      case DrawOp::kDrawBitmap: {
        if (cmd.image_bits != nullptr) {
          int32_t paint_alpha = 255;
          int32_t filter_mode = -1;
          int32_t blend_mode = -1;
          uint32_t filter_color = cmd.color;
          if ((cmd.i[7] & 0x100000) != 0) {
            paint_alpha = cmd.i[7] & 0xff;
            filter_mode = ((cmd.i[7] >> 8) & 0x1f) - 1;
            blend_mode = ((cmd.i[7] >> 13) & 0x1f) - 1;
          } else {
            filter_color = 0;
          }
          sink->OnDrawBitmapShared(cmd.i[0], cmd.i[1], cmd.i[2], cmd.i[3], cmd.i[4],
                                   cmd.i[5], cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3],
                                   cmd.image_bits, paint_alpha, filter_color,
                                   filter_mode, blend_mode);
          break;
        }
        const int32_t* pixels =
            cmd.bits.empty() ? nullptr
                             : reinterpret_cast<const int32_t*>(cmd.bits.data());
        sink->OnDrawBitmap(cmd.i[0], cmd.i[1], cmd.i[2], cmd.i[3], cmd.i[4],
                           cmd.i[5], cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3],
                           pixels);
        break;
      }
      case DrawOp::kDrawLine:
        sink->OnDrawLine(cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3],
                         static_cast<float>(cmd.i[0]) / 4096.0f, cmd.color,
                         cmd.i[1]);
        break;
      case DrawOp::kDrawCircle:
        sink->OnDrawCircle(cmd.f[0], cmd.f[1], cmd.f[2], cmd.i[0] != 0,
                           static_cast<float>(cmd.i[1]) / 4096.0f, cmd.color,
                           cmd.i[2]);
        break;
      case DrawOp::kDrawRoundRect:
        sink->OnDrawRoundRect(cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3],
                              static_cast<float>(cmd.i[0]) / 4096.0f,
                              static_cast<float>(cmd.i[1]) / 4096.0f,
                              cmd.i[2] != 0,
                              static_cast<float>(cmd.i[3]) / 4096.0f, cmd.color,
                              cmd.i[4]);
        break;
      case DrawOp::kDrawPath: {
        if (!cmd.bits.empty()) {
          std::vector<float> path_cmds(cmd.bits.size());
          std::memcpy(path_cmds.data(), cmd.bits.data(),
                      cmd.bits.size() * sizeof(float));
          sink->OnDrawPathStyled(path_cmds.data(), static_cast<int32_t>(path_cmds.size()),
                           cmd.i[5], cmd.i[0], static_cast<float>(cmd.i[1]) / 4096.0f,
                           cmd.color, cmd.i[2], cmd.i[3], cmd.i[4] != 0,
                           cmd.f[0], cmd.i[6], cmd.i[7]);
        }
        break;
      }
      case DrawOp::kDrawPathShader: {
        const int32_t path_count = cmd.i[7];
        if (path_count <= 0 ||
            cmd.bits.size() < static_cast<size_t>(path_count) + 6u ||
            cmd.image_bits == nullptr) {
          break;
        }
        std::vector<float> path_cmds(static_cast<size_t>(path_count));
        std::memcpy(path_cmds.data(), cmd.bits.data(),
                    static_cast<size_t>(path_count) * sizeof(float));
        float shader_matrix[6] = {1, 0, 0, 1, 0, 0};
        for (int k = 0; k < 6; ++k) {
          uint32_t bits = cmd.bits[static_cast<size_t>(path_count) +
                                   static_cast<size_t>(k)];
          std::memcpy(&shader_matrix[k], &bits, sizeof(float));
        }
        sink->OnDrawPathShader(
            path_cmds.data(), path_count, cmd.i[5], cmd.i[0],
            static_cast<float>(cmd.i[1]) / 4096.0f, cmd.color, cmd.i[2],
            cmd.i[3], cmd.i[4] != 0, shader_matrix,
            static_cast<int32_t>(cmd.f[2]), static_cast<int32_t>(cmd.f[3]),
            cmd.image_bits, static_cast<int32_t>(cmd.f[0]),
            static_cast<int32_t>(cmd.f[1]));
        break;
      }
      case DrawOp::kDrawArc: {
        uint32_t start_bits = static_cast<uint32_t>(cmd.i[0]);
        uint32_t sweep_bits = static_cast<uint32_t>(cmd.i[1]);
        float start_angle = 0.0f;
        float sweep_angle = 0.0f;
        std::memcpy(&start_angle, &start_bits, sizeof(start_angle));
        std::memcpy(&sweep_angle, &sweep_bits, sizeof(sweep_angle));
        sink->OnDrawArc(cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3], start_angle,
                        sweep_angle, cmd.i[2] != 0, cmd.i[3] != 0,
                        static_cast<float>(cmd.i[4]) / 4096.0f, cmd.color,
                        cmd.i[5], cmd.i[6]);
        break;
      }
    }
  }
}

Value RenderNodeNativeInit(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  VField* f = FindInstanceField(self->klass, "mNativePtr");
  if (f == nullptr) return Value{};
  GuestRenderNode* rn = new GuestRenderNode();
  SetLField(self, f->offset, reinterpret_cast<int64_t>(rn));
  SyncRenderNodeFields(self, rn);
  static std::atomic<int64_t> next_id{1};
  VField* uid = FindInstanceField(self->klass, "mUniqueId");
  if (uid != nullptr) SetLField(self, uid->offset, next_id.fetch_add(1));
  return Value{};
}

Value RenderNodeSyncState(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  GuestRenderNode* rn = UnwrapRenderNode(self);
  if (rn != nullptr) SyncRenderNodeFields(self, rn);
  return Value{};
}

Value RenderNodeBeginRecording(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  *ok = true;
  GuestRenderNode* rn = UnwrapRenderNode(self);
  if (rn == nullptr) return Value{};
  SyncRenderNodeFields(self, rn);
  int32_t w = -1;
  int32_t h = -1;
  if (n >= 2) {
    w = args[0].i;
    h = args[1].i;
  } else {
    const int32_t left = RenderNodeFieldI(self, "mLeft", 0);
    const int32_t top = RenderNodeFieldI(self, "mTop", 0);
    const int32_t right = RenderNodeFieldI(self, "mRight", 0);
    const int32_t bottom = RenderNodeFieldI(self, "mBottom", 0);
    w = right - left;
    h = bottom - top;
  }
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  rn->recorder.Clear();
  if (rn->recording_canvas == nullptr || rn->rec_w != w || rn->rec_h != h) {
    Canvas* rec = new Canvas(w, h);
    rn->recording_canvas = rec;
    rn->rec_w = w;
    rn->rec_h = h;
  }
  rn->recording_canvas->SetDrawSink(&rn->recorder);
  rn->recording_canvas->SetRenderNodeRecorderOwner(rn);
  rn->has_display_list = true;
  VObject* obj =
      WrapCanvasWithDesc(state, "Landroid/graphics/RecordingCanvas;", rn->recording_canvas);
  Value v{};
  v.ref = obj;
  return v;
}

Value RenderNodeEndRecording(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  GuestRenderNode* rn = UnwrapRenderNode(self);
  if (rn == nullptr) return Value{};
  if (rn->recording_canvas != nullptr) {
    rn->recording_canvas->SetDrawSink(nullptr);
    rn->recording_canvas->SetRenderNodeRecorderOwner(nullptr);
  }
  return Value{};
}

Value RenderNodeHasDisplayList(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  GuestRenderNode* rn = UnwrapRenderNode(self);
  Value v{};
  v.i = rn != nullptr && rn->has_display_list ? 1 : 0;
  return v;
}

Value RenderNodeDiscardDisplayList(VMState& state, VObject* self, const Value* args,
                                   size_t n, bool* ok) {
  (void)state;
  (void)args;
  (void)n;
  *ok = true;
  GuestRenderNode* rn = UnwrapRenderNode(self);
  if (rn != nullptr) {
    rn->has_display_list = false;
    rn->recorder.Clear();
    if (rn->recording_canvas != nullptr) {
    rn->recording_canvas->SetDrawSink(nullptr);
    rn->recording_canvas->SetRenderNodeRecorderOwner(nullptr);
  }
  }
  return Value{};
}

void DrawGuestRenderNodeToSink(GuestRenderNode* rn, nestvm::render::DrawSink* sink,
                               int32_t fallback_w, int32_t fallback_h) {
  if (rn == nullptr || sink == nullptr || !rn->has_display_list) return;
  int32_t w = rn->right - rn->left;
  int32_t h = rn->bottom - rn->top;
  if (w <= 0) w = fallback_w > 0 ? fallback_w : rn->rec_w;
  if (h <= 0) h = fallback_h > 0 ? fallback_h : rn->rec_h;
  const float alpha = rn->alpha;
  const float tx = rn->tx;
  const float ty = rn->ty;
  const float sx = rn->sx;
  const float sy = rn->sy;
  const float rz = rn->rz;
  float px = rn->pivot_set ? rn->px : 0.0f;
  float py = rn->pivot_set ? rn->py : 0.0f;

  sink->OnSave();
  int restores = 1;
  if (rn->left + tx != 0.0f || rn->top + ty != 0.0f) {
    sink->OnTranslate(static_cast<float>(rn->left) + tx,
                      static_cast<float>(rn->top) + ty);
  }
  if (rn->clip_to_bounds && w > 0 && h > 0) {
    sink->OnClipRect(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
  } else if (rn->clip_set) {
    sink->OnClipRect(static_cast<float>(rn->clip_l),
                     static_cast<float>(rn->clip_t),
                     static_cast<float>(rn->clip_r),
                     static_cast<float>(rn->clip_b));
  }
  if (alpha < 0.999f) {
    const int32_t a = static_cast<int32_t>(std::lround(
        std::max(0.0f, std::min(1.0f, alpha)) * 255.0f));
    sink->OnSaveLayerAlpha(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h), a);
    restores += 1;
  }
  if (sx != 1.0f || sy != 1.0f || rz != 0.0f) {
    if (px != 0.0f || py != 0.0f) sink->OnTranslate(px, py);
    const float rad = rz * 3.14159265358979323846f / 180.0f;
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const float m[6] = {c * sx, s * sx, -s * sy, c * sy, 0.0f, 0.0f};
    sink->OnConcatMatrix(m);
    if (px != 0.0f || py != 0.0f) sink->OnTranslate(-px, -py);
  }
  ReplayRenderNodeCommands(rn->recorder.stream(), sink);
  for (int i = 0; i < restores; ++i) sink->OnRestore();
}

Value CanvasDrawRenderNode(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 1 || args[0].ref == nullptr) return Value{};
  VObject* node = reinterpret_cast<VObject*>(args[0].ref);
  GuestRenderNode* rn = UnwrapRenderNode(node);
  {
    static std::atomic<int> dbg{0};
    if (dbg.fetch_add(1) < 12) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                          "drawRN rn=%p dl=%d l=%d t=%d r=%d b=%d cmds=%zu",
                          static_cast<void*>(rn), rn && rn->has_display_list ? 1 : 0,
                          rn ? rn->left : 0, rn ? rn->top : 0,
                          rn ? rn->right : 0, rn ? rn->bottom : 0,
                          rn ? rn->recorder.stream().size() : 0);
    }
  }
  if (rn == nullptr || !rn->has_display_list) return Value{};
  nestvm::render::DrawSink* sink = cx->draw_sink();
  if (sink == nullptr) return Value{};
  // AOSP：RenderNode 录制期间 drawRenderNode 只写入子节点引用；回放时再按
  // 子节点当前属性展开，故父层不重录也能反映子层 alpha/transform 变化。
  if (cx->render_node_owner() != nullptr) {
    sink->OnDrawRenderNode(rn);
    return Value{};
  }
  DrawGuestRenderNodeToSink(rn, sink, cx->Width(), cx->Height());
  return Value{};
}

Value CanvasRotate1(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 1) cx->Rotate(args[0].f);
  return Value{};
}

Value CanvasRotate3(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 3) cx->Rotate(args[0].f, args[1].f, args[2].f);
  return Value{};
}

Value CanvasScale2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 2) cx->Scale(args[0].f, args[1].f);
  return Value{};
}

Value CanvasScale4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 4) cx->Scale(args[0].f, args[1].f, args[2].f, args[3].f);
  return Value{};
}

Value CanvasSkew(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 2) cx->Skew(args[0].f, args[1].f);
  return Value{};
}

Value CanvasConcat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 1 && args[0].ref != nullptr) {
    float m[6];
    MatrixRead6(reinterpret_cast<VObject*>(args[0].ref), m);
    cx->Concat(m);
  }
  return Value{};
}

Value CanvasGetMatrix(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 1 && args[0].ref != nullptr) {
    float m[6];
    cx->GetMatrix6(m);
    MatrixWrite6(reinterpret_cast<VObject*>(args[0].ref), m);
  }
  return Value{};
}

Value CanvasSetMatrix(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 1 && args[0].ref != nullptr) {
    float m[6];
    MatrixRead6(reinterpret_cast<VObject*>(args[0].ref), m);
    cx->SetMatrix6(m);
  }
  return Value{};
}

Value CanvasSave(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = cx->Save();
  return r;
}

static void LayerAlphaDiag(VMState& state, int32_t alpha, const char* fn) {
  (void)state;
  if (alpha != 0) return;
  static std::atomic<int> n{0};
  if (n.fetch_add(1) >= 6) return;
  __android_log_print(ANDROID_LOG_INFO, "NestVmLayerDiag", "%s alpha=0", fn);
  runtime::ExecutionContext* ctx = runtime::CurrentExecutionContext();
  if (ctx == nullptr) return;
  int depth = static_cast<int>(ctx->frame_stack.size());
  for (int i = depth - 1, k = 0; i >= 0 && k < 10; --i, ++k) {
    const runtime::Frame* f = ctx->frame_stack[static_cast<size_t>(i)];
    if (f == nullptr || f->method == nullptr || f->method->declaring == nullptr) continue;
    __android_log_print(ANDROID_LOG_INFO, "NestVmLayerDiag", "  at %s.%s@%u",
                        f->method->declaring->descriptor.c_str(),
                        f->method->name.c_str(), f->dex_pc);
  }
}

Value CanvasSaveLayerPaint(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr || n < 5) {
    *ok = false;
    return Value{};
  }
  Value r{};
  int32_t la = PaintAlpha(reinterpret_cast<VObject*>(args[4].ref));
  LayerAlphaDiag(state, la, "saveLayerPaint");
  r.i = cx->SaveLayerAlpha(args[0].f, args[1].f, args[2].f, args[3].f, la);
  return r;
}

Value CanvasSaveLayerRectF(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr || n < 2) {
    *ok = false;
    return Value{};
  }
  float bounds[4] = {0, 0, static_cast<float>(cx->Width()),
                     static_cast<float>(cx->Height())};
  if (args[0].ref != nullptr) {
    RectReadF(reinterpret_cast<VObject*>(args[0].ref), bounds);
  }
  int32_t alpha = PaintAlpha(reinterpret_cast<VObject*>(args[1].ref));
  LayerAlphaDiag(state, alpha, "saveLayerRectF");
  Value r{};
  r.i = cx->SaveLayerAlpha(bounds[0], bounds[1], bounds[2], bounds[3], alpha);
  return r;
}

Value CanvasSaveLayerAlpha(VMState& state, VObject* self, const Value* args,
                           size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  float bounds[4] = {0, 0, static_cast<float>(cx->Width()),
                     static_cast<float>(cx->Height())};
  int32_t alpha = 255;
  if (n == 2 || n == 3) {
    if (args[0].ref != nullptr) {
      RectReadF(reinterpret_cast<VObject*>(args[0].ref), bounds);
    }
    alpha = std::max(0, std::min(255, args[1].i));
  } else if (n >= 5) {
    bounds[0] = args[0].f;
    bounds[1] = args[1].f;
    bounds[2] = args[2].f;
    bounds[3] = args[3].f;
    alpha = std::max(0, std::min(255, args[4].i));
  }
  LayerAlphaDiag(state, alpha, "saveLayerAlpha");
  Value r{};
  r.i = cx->SaveLayerAlpha(bounds[0], bounds[1], bounds[2], bounds[3], alpha);
  return r;
}

Value CanvasRestore(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  cx->Restore();
  return Value{};
}

Value CanvasRestoreToCount(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n >= 1) cx->RestoreToCount(args[0].i);
  return Value{};
}

Value CanvasClipRectF4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  Value r{};
  if (n >= 4) {
    r.i = cx->ClipRectF(args[0].f, args[1].f, args[2].f, args[3].f) ? 1 : 0;
  } else {
    r.i = 1;
  }
  return r;
}

Value CanvasClipRectI4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  Value r{};
  if (n >= 4) {
    r.i = cx->ClipRectF(static_cast<float>(args[0].i), static_cast<float>(args[1].i),
                        static_cast<float>(args[2].i), static_cast<float>(args[3].i))
              ? 1
              : 0;
  } else {
    r.i = 1;
  }
  return r;
}

Value CanvasClipRectObj(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = 1;
  if (n >= 1 && args[0].ref != nullptr) {
    int32_t ir[4];
    float fr[4];
    if (RectReadI(reinterpret_cast<VObject*>(args[0].ref), ir)) {
      r.i = cx->ClipRectF(static_cast<float>(ir[0]), static_cast<float>(ir[1]),
                          static_cast<float>(ir[2]), static_cast<float>(ir[3]))
                ? 1
                : 0;
    } else if (RectReadF(reinterpret_cast<VObject*>(args[0].ref), fr)) {
      r.i = cx->ClipRectF(fr[0], fr[1], fr[2], fr[3]) ? 1 : 0;
    }
  }
  return r;
}

Value CanvasClipRectOp(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  return CanvasClipRectObj(state, self, args, n, ok);
}

Value CanvasClipRectOpF(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  Value r{};
  if (n >= 5) {
    r.i = cx->ClipRectOp(args[0].f, args[1].f, args[2].f, args[3].f, args[4].i) ? 1 : 0;
  }
  return r;
}

bool ReadPathCommands(VMState& state, VObject* path,
                      std::vector<float>* commands, int32_t* fill_type) {
  if (path == nullptr || commands == nullptr) return false;
  Value encoded;
  if (!CallVirtual(state, path, "getCommandData", {}, "[F", nullptr, 0,
                   &encoded) ||
      encoded.ref == nullptr) {
    state.ClearException();
    return false;
  }
  VArray* data = reinterpret_cast<VArray*>(encoded.ref);
  commands->resize(static_cast<size_t>(std::max(0, data->length)));
  for (int32_t i = 0; i < data->length; ++i) {
    uint32_t bits = static_cast<uint32_t>(data->load_raw(i));
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    (*commands)[static_cast<size_t>(i)] = value;
  }
  Value fill;
  if (CallVirtual(state, path, "getFillTypeOrdinal", {}, "I", nullptr, 0,
                  &fill)) {
    *fill_type = fill.i;
  }
  return !commands->empty();
}

Value CanvasClipPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr || n < 1 || args[0].ref == nullptr) {
    *ok = false;
    return Value{};
  }
  std::vector<float> commands;
  int32_t fill_type = 0;
  if (!ReadPathCommands(state, reinterpret_cast<VObject*>(args[0].ref),
                        &commands, &fill_type)) {
    return Value{};
  }
  if (cx->draw_sink() != nullptr) {
    cx->draw_sink()->OnClipPath(commands.data(),
                                static_cast<int32_t>(commands.size()),
                                fill_type);
  }
  if (cx->has_external_pixels()) {
    cx->ClipPathMask(commands, fill_type);
  }
  Value r{};
  r.i = 1;
  return r;
}

Value CanvasDrawText4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (cx->draw_sink() != nullptr) {
    g_cd_text++; g_cd_total++;
    static std::atomic<int> td{0};
    if (td.fetch_add(1) < 40) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmRender", "drawText cx=%p sink=%p w=%d h=%d",
                          (void*)cx, (void*)cx->draw_sink(), cx->Width(), cx->Height());
    }
  }
  if (n < 4 || args[0].ref == nullptr) return Value{};
  VString* text = reinterpret_cast<VString*>(args[0].ref);
  VObject* paint = n >= 4 ? reinterpret_cast<VObject*>(args[3].ref) : nullptr;
  cx->DrawTextStyled(text->chars(), text->length,
                     static_cast<int32_t>(std::lround(args[1].f)),
                     static_cast<int32_t>(std::lround(args[2].f)),
                     PaintTextSize(paint), PaintColor(paint),
                     PaintTextAlignOrdinal(paint), PaintLetterSpacing(paint),
                     PaintFontHandle(paint), PaintTextScaleX(paint));
  return Value{};
}

Value CanvasDrawText6(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 6 || args[0].ref == nullptr) return Value{};
  // (text, start, end, x, y, paint) —— text 可为 String 或 char[]。
  int32_t start = args[1].i;
  int32_t end = args[2].i;
  VObject* paint = reinterpret_cast<VObject*>(args[5].ref);
  const uint16_t* chars = nullptr;
  int32_t len = 0;
  ObjHeader* tobj = args[0].ref;
  if (tobj->klass != nullptr && tobj->klass->descriptor == "Ljava/lang/String;") {
    VString* text = reinterpret_cast<VString*>(tobj);
    if (start < 0) start = 0;
    if (end > text->length) end = text->length;
    if (end < start) end = start;
    chars = text->chars() + start;
    len = end - start;
  } else if (tobj->klass != nullptr && tobj->klass->descriptor == "[C") {
    VArray* arr = reinterpret_cast<VArray*>(tobj);
    if (start < 0) start = 0;
    if (end > arr->length) end = arr->length;
    if (end < start) end = start;
    static thread_local std::vector<uint16_t> tl_buf;
    tl_buf.clear();
    for (int32_t i = start; i < end; i++) {
      tl_buf.push_back(static_cast<uint16_t>(arr->load_raw(i) & 0xffffu));
    }
    chars = tl_buf.data();
    len = end - start;
  } else {
    // 通用 CharSequence（SpannableString / SpannedString / 自定义实现）：
    // 虚分派 toString() 取文本内容，再按下标切片（AOSP Canvas.drawText 语义）。
    Value ts{};
    if (CallVirtual(state, reinterpret_cast<VObject*>(tobj), "toString", {},
                    "Ljava/lang/String;", nullptr, 0, &ts) &&
        ts.ref != nullptr) {
      VString* text = reinterpret_cast<VString*>(ts.ref);
      if (start < 0) start = 0;
      if (end > text->length) end = text->length;
      if (end < start) end = start;
      chars = text->chars() + start;
      len = end - start;
    } else {
      return Value{};
    }
  }
  cx->DrawTextStyled(chars, len, static_cast<int32_t>(std::lround(args[3].f)),
                     static_cast<int32_t>(std::lround(args[4].f)),
                     PaintTextSize(paint), PaintColor(paint),
                     PaintTextAlignOrdinal(paint), PaintLetterSpacing(paint),
                     PaintFontHandle(paint), PaintTextScaleX(paint));
  return Value{};
}

// Canvas.drawTextRun(text, start, end, ctxStart, ctxEnd, x, y, isRtl, paint)
// 现代 Compose（TextLine/TextAndroidCanvas）与 framework TextLine 的主绘制入口。
// 简化整形：忽略上下文范围，按 [start,end) 子串在 (x,y) 基线处绘制。
Value CanvasDrawTextRun(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 9 || args[0].ref == nullptr) return Value{};
  int32_t start = args[1].i;
  int32_t end = args[2].i;
  VObject* paint = reinterpret_cast<VObject*>(args[8].ref);
  const uint16_t* chars = nullptr;
  int32_t len = 0;
  ObjHeader* tobj = args[0].ref;
  if (tobj->klass != nullptr && tobj->klass->descriptor == "Ljava/lang/String;") {
    VString* text = reinterpret_cast<VString*>(tobj);
    if (start < 0) start = 0;
    if (end > text->length) end = text->length;
    if (end < start) end = start;
    chars = text->chars() + start;
    len = end - start;
  } else if (tobj->klass != nullptr && tobj->klass->descriptor == "[C") {
    VArray* arr = reinterpret_cast<VArray*>(tobj);
    if (start < 0) start = 0;
    if (end > arr->length) end = arr->length;
    if (end < start) end = start;
    static thread_local std::vector<uint16_t> tl_buf;
    tl_buf.clear();
    for (int32_t i = start; i < end; i++) {
      tl_buf.push_back(static_cast<uint16_t>(arr->load_raw(i) & 0xffffu));
    }
    chars = tl_buf.data();
    len = end - start;
  } else {
    Value ts{};
    if (CallVirtual(state, reinterpret_cast<VObject*>(tobj), "toString", {},
                    "Ljava/lang/String;", nullptr, 0, &ts) &&
        ts.ref != nullptr) {
      VString* text = reinterpret_cast<VString*>(ts.ref);
      if (start < 0) start = 0;
      if (end > text->length) end = text->length;
      if (end < start) end = start;
      chars = text->chars() + start;
      len = end - start;
    } else {
      return Value{};
    }
  }
  cx->DrawTextStyled(chars, len, static_cast<int32_t>(std::lround(args[5].f)),
                     static_cast<int32_t>(std::lround(args[6].f)),
                     PaintTextSize(paint), PaintColor(paint),
                     PaintTextAlignOrdinal(paint), PaintLetterSpacing(paint),
                     PaintFontHandle(paint), PaintTextScaleX(paint));
  return Value{};
}

Value CanvasDrawLine(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 5) return Value{};
  VObject* paint = reinterpret_cast<VObject*>(args[4].ref);
  nestvm::runtime::SkiaShaderSpec shader;
  if (ReadPaintShader(paint, &shader) || cx->has_external_pixels()) {
    std::vector<float> commands;
    commands.push_back(0);
    commands.push_back(args[0].f);
    commands.push_back(args[1].f);
    commands.push_back(1);
    commands.push_back(args[2].f);
    commands.push_back(args[3].f);
    if (RasterizePathCommands(cx, commands, 0, paint, shader)) return Value{};
  }
  cx->DrawLineF(args[0].f, args[1].f, args[2].f, args[3].f, PaintStrokeWidth(paint),
                PaintColor(paint), PaintStrokeCapOrdinal(paint));
  return Value{};
}

Value CanvasDrawLines(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 2 || args[0].ref == nullptr) return Value{};
  VArray* pts = reinterpret_cast<VArray*>(args[0].ref);
  VObject* paint = reinterpret_cast<VObject*>(args[1].ref);
  auto slot_f = [&](int i) {
    uint32_t bits = static_cast<uint32_t>(pts->load_raw(i));
    float v = 0;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
  };
  int32_t pairs = pts->length / 2;
  for (int32_t i = 0; i + 1 < pairs; i += 2) {
    cx->DrawLineF(slot_f(i * 2), slot_f(i * 2 + 1), slot_f(i * 2 + 2), slot_f(i * 2 + 3),
                  PaintStrokeWidth(paint), PaintColor(paint), PaintStrokeCapOrdinal(paint));
  }
  return Value{};
}

// 带 xfermode（如 CLEAR/DST_OUT）的几何图形：直接记入矢量路径命令流，
// 由宿主 Skia 在真实图层内做 PorterDuff 合成；不能先光栅化到透明小位图，
// 否则依赖目标像素的模式会在空位图上变成透明并被跳过。
bool TryRecordDirectBlendPath(Canvas* cx,
                              const std::vector<float>& commands,
                              int32_t fill_type, VObject* paint,
                              const nestvm::runtime::SkiaShaderSpec& shader) {
  if (cx == nullptr || commands.empty() || cx->draw_sink() == nullptr ||
      cx->has_external_pixels()) {
    return false;
  }
  // 纯色几何（可带 xfermode / BlurMaskFilter）直接进矢量路径命令流：
  // 带 CLEAR/DST_OUT 等 PorterDuff 模式的形状若先光栅化到独立透明小位图，
  // 合成模式在空位图上会得到全透明结果（例如引导页的镂空高亮遮罩）。
  // 遮罩模糊半径/模糊样式与 blend mode 一并交给宿主 Skia 在真实图层中绘制。
  if (shader.type != nestvm::runtime::SkiaShaderSpec::Type::kNone ||
      shader.filter_mode >= 0) {
    return false;
  }
  const int32_t style = PaintStyleOrdinal(paint);
  const float stroke = std::max(0.0f, PaintStrokeWidth(paint));
  cx->DrawPathCommands(commands.data(), static_cast<int32_t>(commands.size()),
                       fill_type, style, stroke, PaintColor(paint),
                       PaintStrokeCapOrdinal(paint),
                       PaintStrokeJoinOrdinal(paint), PaintAntiAlias(paint),
                       shader.mask_blur_radius, shader.mask_blur_style,
                       shader.blend_mode);
  return true;
}

// 录制面（draw sink 在场、非 Canvas(Bitmap) 外置像素面）上的渐变矩形：
// AOSP Paint(shader + xfermode) 语义直接进 draw 命令流，由宿主 Skia 用
// Shader/PorterDuffXfermode 复现；无法表达的组合返回 false 走原光栅路径。
bool TryRecordGradientRect(Canvas* cx, float l, float t, float r, float b,
                           VObject* paint,
                           const nestvm::runtime::SkiaShaderSpec& shader) {
  if (cx == nullptr || cx->draw_sink() == nullptr ||
      cx->has_external_pixels()) {
    return false;
  }
  if (PaintStyleOrdinal(paint) != 0 || PaintStrokeWidth(paint) > 0.0f) {
    return false;
  }
  int32_t gradient_type = 0;
  if (shader.type == nestvm::runtime::SkiaShaderSpec::Type::kLinear) {
    gradient_type = 1;
  } else if (shader.type == nestvm::runtime::SkiaShaderSpec::Type::kRadial) {
    gradient_type = 2;
  } else {
    return false;
  }
  if (shader.colors.empty()) return false;
  std::vector<float> positions = shader.positions;
  if (positions.size() != shader.colors.size()) {
    positions.resize(shader.colors.size());
    const int32_t n = static_cast<int32_t>(shader.colors.size());
    for (int32_t i = 0; i < n; ++i) {
      positions[static_cast<size_t>(i)] =
          n > 1 ? static_cast<float>(i) / static_cast<float>(n - 1) : 0.0f;
    }
  }
  cx->draw_sink()->OnFillRectGradient(
      l, t, r, b, gradient_type, shader.params, shader.colors.data(),
      positions.data(), static_cast<int32_t>(shader.colors.size()),
      shader.tile_mode, shader.local_matrix, shader.has_local_matrix,
      shader.blend_mode);
  return true;
}

Value CanvasDrawRectF4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (cx->draw_sink() != nullptr) { g_cd_rect++; g_cd_total++; }
  if (n < 5) return Value{};
  VObject* paint = reinterpret_cast<VObject*>(args[4].ref);
  nestvm::runtime::SkiaShaderSpec shader;
  if (ReadPaintShader(paint, &shader) || cx->has_external_pixels() ||
      PaintStyleOrdinal(paint) != 0 || PaintStrokeWidth(paint) > 0.0f) {
    if (TryRecordDirectBlendPath(
            cx, RectPathCommands(args[0].f, args[1].f, args[2].f, args[3].f),
            0, paint, shader)) {
      return Value{};
    }
    if (TryRecordGradientRect(cx, args[0].f, args[1].f, args[2].f, args[3].f,
                              paint, shader)) {
      return Value{};
    }
    RasterizePathCommands(
        cx, RectPathCommands(args[0].f, args[1].f, args[2].f, args[3].f),
        0, paint, shader);
    return Value{};
  }
  cx->FillRectF(args[0].f, args[1].f, args[2].f, args[3].f, PaintColor(paint));
  return Value{};
}

Value CanvasDrawRectObj(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 2 || args[0].ref == nullptr) return Value{};
  VObject* paint = reinterpret_cast<VObject*>(args[1].ref);
  int32_t ir[4];
  float fr[4];
  nestvm::runtime::SkiaShaderSpec shader;
  const bool complexPaint = ReadPaintShader(paint, &shader) ||
                            cx->has_external_pixels() ||
                            PaintStyleOrdinal(paint) != 0 ||
                            PaintStrokeWidth(paint) > 0.0f;
  if (RectReadI(reinterpret_cast<VObject*>(args[0].ref), ir)) {
    if (complexPaint) {
      if (!TryRecordDirectBlendPath(
              cx, RectPathCommands(ir[0], ir[1], ir[2], ir[3]), 0, paint,
              shader) &&
          !TryRecordGradientRect(cx, ir[0], ir[1], ir[2], ir[3], paint,
                                 shader)) {
        RasterizePathCommands(cx, RectPathCommands(ir[0], ir[1], ir[2], ir[3]),
                              0, paint, shader);
      }
    } else {
      cx->FillRect(ir[0], ir[1], ir[2], ir[3], PaintColor(paint));
    }
  } else if (RectReadF(reinterpret_cast<VObject*>(args[0].ref), fr)) {
    if (complexPaint) {
      if (!TryRecordDirectBlendPath(
              cx, RectPathCommands(fr[0], fr[1], fr[2], fr[3]), 0, paint,
              shader) &&
          !TryRecordGradientRect(cx, fr[0], fr[1], fr[2], fr[3], paint,
                                 shader)) {
        RasterizePathCommands(cx, RectPathCommands(fr[0], fr[1], fr[2], fr[3]),
                              0, paint, shader);
      }
    } else {
      cx->FillRectF(fr[0], fr[1], fr[2], fr[3], PaintColor(paint));
    }
  }
  return Value{};
}

Value CanvasDrawCircle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 4) return Value{};
  VObject* paint = reinterpret_cast<VObject*>(args[3].ref);
  nestvm::runtime::SkiaShaderSpec shader;
  if (ReadPaintShader(paint, &shader) || cx->has_external_pixels()) {
    if (!TryRecordDirectBlendPath(
            cx, CirclePathCommands(args[0].f, args[1].f, args[2].f), 0, paint,
            shader)) {
      RasterizePathCommands(
          cx, CirclePathCommands(args[0].f, args[1].f, args[2].f), 0, paint,
          shader);
    }
    return Value{};
  }
  int style = PaintStyleOrdinal(paint);
  bool fill = style != 1;  // FILL / FILL_AND_STROKE
  cx->DrawCircleF(args[0].f, args[1].f, args[2].f, fill, PaintStrokeWidth(paint),
                  PaintColor(paint), style);
  return Value{};
}

Value CanvasDrawArcObj(VMState& state, VObject* self, const Value* args, size_t n,
                       bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 5 || args[0].ref == nullptr) return Value{};
  float rect[4];
  if (!RectReadF(reinterpret_cast<VObject*>(args[0].ref), rect))
    return Value{};
  VObject* paint = reinterpret_cast<VObject*>(args[4].ref);
  const float start_angle = args[1].f;
  const float sweep_angle = args[2].f;
  const bool use_center = args[3].i != 0;
  if (paint == nullptr || sweep_angle == 0.0f) return Value{};
  nestvm::runtime::SkiaShaderSpec shader;
  const bool has_shader = ReadPaintShader(paint, &shader);
  if (has_shader || cx->has_external_pixels()) {
    if (!TryRecordDirectBlendPath(
            cx, ArcPathCommands(rect[0], rect[1], rect[2], rect[3],
                                start_angle, sweep_angle, use_center),
            0, paint, shader)) {
      RasterizePathCommands(
          cx, ArcPathCommands(rect[0], rect[1], rect[2], rect[3], start_angle,
                              sweep_angle, use_center),
          0, paint, shader);
    }
    return Value{};
  }
  int style = PaintStyleOrdinal(paint);
  bool fill = style != 1;  // FILL / FILL_AND_STROKE
  cx->DrawArcF(rect[0], rect[1], rect[2], rect[3], start_angle, sweep_angle,
               use_center, fill, PaintStrokeWidth(paint), PaintColor(paint),
               style, PaintStrokeCapOrdinal(paint));
  return Value{};
}

Value CanvasDrawArc8(VMState& state, VObject* self, const Value* args, size_t n,
                     bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 8) return Value{};
  VObject* paint = reinterpret_cast<VObject*>(args[7].ref);
  const float start_angle = args[4].f;
  const float sweep_angle = args[5].f;
  const bool use_center = args[6].i != 0;
  if (paint == nullptr || sweep_angle == 0.0f) return Value{};
  nestvm::runtime::SkiaShaderSpec shader;
  const bool has_shader = ReadPaintShader(paint, &shader);
  if (has_shader || cx->has_external_pixels()) {
    if (!TryRecordDirectBlendPath(
            cx, ArcPathCommands(args[0].f, args[1].f, args[2].f, args[3].f,
                                start_angle, sweep_angle, use_center),
            0, paint, shader)) {
      RasterizePathCommands(
          cx, ArcPathCommands(args[0].f, args[1].f, args[2].f, args[3].f,
                              start_angle, sweep_angle, use_center),
          0, paint, shader);
    }
    return Value{};
  }
  int style = PaintStyleOrdinal(paint);
  bool fill = style != 1;
  cx->DrawArcF(args[0].f, args[1].f, args[2].f, args[3].f, start_angle,
               sweep_angle, use_center, fill, PaintStrokeWidth(paint),
               PaintColor(paint), style, PaintStrokeCapOrdinal(paint));
  return Value{};
}

Value CanvasDrawRoundRect6(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (cx->draw_sink() != nullptr) { g_cd_rr++; g_cd_total++; }
  if (n < 7) return Value{};
  const float rx = args[4].f;
  const float ry = args[5].f;
  VObject* paint = reinterpret_cast<VObject*>(args[6].ref);
  nestvm::runtime::SkiaShaderSpec shader;
  if (ReadPaintShader(paint, &shader) || cx->has_external_pixels()) {
    const std::vector<float> commands = RoundedRectPathCommands(
        args[0].f, args[1].f, args[2].f, args[3].f, rx, ry);
    if (!TryRecordDirectBlendPath(cx, commands, 0, paint, shader)) {
      RasterizePathCommands(cx, commands, 0, paint, shader);
    }
    return Value{};
  }
  int style = PaintStyleOrdinal(paint);
  cx->DrawRoundRectF(args[0].f, args[1].f, args[2].f, args[3].f, rx, ry,
                     style != 1, PaintStrokeWidth(paint), PaintColor(paint),
                     style);
  return Value{};
}

Value CanvasDrawRoundRectObj(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 4) return Value{};
  float rect[4];
  if (!RectReadF(reinterpret_cast<VObject*>(args[0].ref), rect)) return Value{};
  VObject* paint = reinterpret_cast<VObject*>(args[3].ref);
  nestvm::runtime::SkiaShaderSpec shader;
  if (ReadPaintShader(paint, &shader) || cx->has_external_pixels()) {
    const std::vector<float> commands = RoundedRectPathCommands(
        rect[0], rect[1], rect[2], rect[3], args[1].f, args[2].f);
    if (!TryRecordDirectBlendPath(cx, commands, 0, paint, shader)) {
      RasterizePathCommands(cx, commands, 0, paint, shader);
    }
    return Value{};
  }
  int style = PaintStyleOrdinal(paint);
  cx->DrawRoundRectF(rect[0], rect[1], rect[2], rect[3], args[1].f, args[2].f,
                     style != 1, PaintStrokeWidth(paint), PaintColor(paint), style);
  return Value{};
}

// Paint.shader 为 BitmapShader 时读取位图引用/平铺模式/局部矩阵（AOSP
// Canvas.drawPath + BitmapShader 语义，如 Fresco 圆角图片）。位图引用走
// ShareGuestBitmapPixels 与 Canvas.drawBitmap 同一共享缓存，不复制像素。
struct PaintBitmapShaderInfo {
  std::shared_ptr<const nestvm::render::BitmapPayload> pixels;
  int32_t width = 0;
  int32_t height = 0;
  float matrix[6] = {1, 0, 0, 1, 0, 0};
  int32_t tile_x = 0;
  int32_t tile_y = 0;
};

bool ReadPaintBitmapShader(VMState& state, VObject* paint,
                           PaintBitmapShaderInfo* out) {
  if (paint == nullptr || out == nullptr) return false;
  VField* sf = FindInstanceField(paint->klass, "mShader");
  if (sf == nullptr) return false;
  VObject* shader = reinterpret_cast<VObject*>(GetRefField(paint, sf->offset));
  if (shader == nullptr || shader->klass == nullptr ||
      shader->klass->descriptor != "Landroid/graphics/BitmapShader;") {
    return false;
  }
  VField* bf = FindInstanceField(shader->klass, "mBitmap");
  VObject* bitmap =
      bf == nullptr ? nullptr
                    : reinterpret_cast<VObject*>(GetRefField(shader, bf->offset));
  if (bitmap == nullptr) return false;
  EnsureBitmapPixels(state, bitmap);
  int32_t w = 0;
  int32_t h = 0;
  const int32_t* buf = nullptr;
  if (!BitmapRead(bitmap, &w, &h, &buf) || buf == nullptr) return false;
  auto shared = ShareGuestBitmapPixels(bitmap, buf, w, h);
  if (shared == nullptr) return false;
  out->pixels = std::move(shared);
  out->width = w;
  out->height = h;
  VField* tx = FindInstanceField(shader->klass, "tileModeX");
  VField* ty = FindInstanceField(shader->klass, "tileModeY");
  out->tile_x = tx == nullptr ? 0 : GetIField(shader, tx->offset);
  out->tile_y = ty == nullptr ? 0 : GetIField(shader, ty->offset);
  VField* lm = FindInstanceField(shader->klass, "mLocalMatrix");
  if (lm != nullptr) {
    VObject* matrix = reinterpret_cast<VObject*>(GetRefField(shader, lm->offset));
    if (matrix != nullptr) MatrixRead6(matrix, out->matrix);
  }
  return true;
}

Value CanvasDrawPath(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 2 || args[0].ref == nullptr) return Value{};
  VObject* path = reinterpret_cast<VObject*>(args[0].ref);
  VObject* paint = reinterpret_cast<VObject*>(args[1].ref);
  const int32_t style = PaintStyleOrdinal(paint);
  const uint32_t color = PaintColor(paint);
  const float stroke = std::max(0.0f, PaintStrokeWidth(paint));
  const int32_t cap = PaintStrokeCapOrdinal(paint);
  Value command_value;
  std::vector<float> command_data;
  if (CallVirtual(state, path, "getCommandData", {}, "[F", nullptr, 0,
                  &command_value) &&
      command_value.ref != nullptr) {
    VArray* commands = reinterpret_cast<VArray*>(command_value.ref);
    command_data.resize(static_cast<size_t>(std::max(0, commands->length)));
    for (int32_t i = 0; i < commands->length; i++) {
      uint32_t bits = static_cast<uint32_t>(commands->load_raw(i));
      float value = 0.0f;
      std::memcpy(&value, &bits, sizeof(value));
      command_data[static_cast<size_t>(i)] = value;
    }
  }
  int fill_type = 0;
  Value fill_value;
  if (CallVirtual(state, path, "getFillTypeOrdinal", {}, "I", nullptr, 0,
                  &fill_value)) {
    fill_type = fill_value.i;
  }
  nestvm::runtime::SkiaShaderSpec shader;
  const bool has_shader = ReadPaintShader(paint, &shader);
  // AOSP HWUI 语义：Canvas.drawPath 只把矢量 Path 记进显示列表（RenderNode），
  // 栅格化由宿主 GPU 完成。VM 之前在这里用 Skia 软件光栅化整条路径，再把
  // 位图块拷进命令流 —— 圆角图片（Fresco RoundedBitmapDrawable）这类 drawPath
  // 单次就要几百毫秒。只有 Paint 带 shader（需要 Skia 取样）或外置像素面
  // （Canvas(Bitmap)）时才保留 CPU 光栅化回退。
  if (!command_data.empty() && !cx->has_external_pixels()) {
    if (!has_shader) {
      cx->DrawPathCommands(command_data.data(),
                           static_cast<int32_t>(command_data.size()),
                           fill_type, style, stroke, color, cap,
                           PaintStrokeJoinOrdinal(paint), PaintAntiAlias(paint),
                           shader.mask_blur_radius, shader.mask_blur_style,
                           shader.blend_mode);
      return Value{};
    }
    PaintBitmapShaderInfo bitmap_shader;
    if (shader.type == nestvm::runtime::SkiaShaderSpec::Type::kBitmap &&
        ReadPaintBitmapShader(state, paint, &bitmap_shader)) {
      cx->DrawPathCommandsShader(
          command_data.data(), static_cast<int32_t>(command_data.size()),
          fill_type, style, stroke, color, cap, PaintStrokeJoinOrdinal(paint),
          PaintAntiAlias(paint), bitmap_shader.matrix, bitmap_shader.tile_x,
          bitmap_shader.tile_y, bitmap_shader.pixels, bitmap_shader.width,
          bitmap_shader.height);
      return Value{};
    }
  }
  // CPU 回退路径：先取轮廓点（光栅化边界与扫描线回退都用它）。
  Value encoded;
  if (!CallVirtual(state, path, "getRenderPathData", {}, "[F", nullptr, 0, &encoded) ||
      encoded.ref == nullptr) {
    state.ClearException();
    return Value{};
  }
  VArray* data = reinterpret_cast<VArray*>(encoded.ref);
  auto slot_f = [&](int32_t index) {
    uint32_t bits = static_cast<uint32_t>(data->load_raw(index));
    float value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
  };
  if (data->length < 1) return Value{};
  int32_t contour_count = static_cast<int32_t>(slot_f(0));
  std::vector<std::vector<std::pair<float, float>>> contours;
  int32_t cursor = 1;
  for (int32_t contour = 0; contour < contour_count; contour++) {
    if (cursor + 1 >= data->length) break;
    int32_t point_count = static_cast<int32_t>(slot_f(cursor++));
    cursor++;  // closed flag; segment geometry already contains the closing edge
    std::vector<std::pair<float, float>> points;
    for (int32_t i = 0; i < point_count && cursor + 1 < data->length; i++) {
      float x = slot_f(cursor++);
      float y = slot_f(cursor++);
      points.push_back({x, y});
    }
    if (points.size() >= 2) contours.push_back(std::move(points));
  }
  if (contours.empty()) return Value{};
  float min_x = contours[0][0].first;
  float min_y = contours[0][0].second;
  float max_x = min_x;
  float max_y = min_y;
  for (const auto& contour : contours) {
    for (const auto& point : contour) {
      min_x = std::min(min_x, point.first);
      min_y = std::min(min_y, point.second);
      max_x = std::max(max_x, point.first);
      max_y = std::max(max_y, point.second);
    }
  }
  float padding = std::max(2.0f, stroke + 2.0f) + shader.mask_blur_radius * 3.0f;
  int raster_left = static_cast<int32_t>(std::floor(min_x - padding));
  int raster_top = static_cast<int32_t>(std::floor(min_y - padding));
  int raster_width =
      static_cast<int32_t>(std::ceil(max_x + padding)) - raster_left;
  int raster_height =
      static_cast<int32_t>(std::ceil(max_y + padding)) - raster_top;
  if (!command_data.empty() && raster_width > 0 && raster_height > 0 &&
      static_cast<int64_t>(raster_width) * raster_height <= 16 * 1024 * 1024) {
    nestvm::runtime::SkiaShaderSpec host_shader = shader;
    int32_t blend_mode = -1;
    if (cx->has_external_pixels()) {
      blend_mode = shader.blend_mode;
      host_shader.blend_mode = -1;
    }
    std::vector<int32_t> pixels;
    const bool raster_ok = nestvm::runtime::RequestSkiaPathRaster(
            command_data, fill_type, raster_left, raster_top,
            raster_width, raster_height, static_cast<int32_t>(color), stroke,
            style, cap, PaintStrokeJoinOrdinal(paint), PaintAntiAlias(paint),
            &pixels, &host_shader);
    if (raster_ok) {
      cx->DrawBitmapBlock(pixels.data(), raster_width, raster_height, 0, 0,
                          raster_width, raster_height,
                          static_cast<float>(raster_left),
                          static_cast<float>(raster_top),
                          static_cast<float>(raster_left + raster_width),
                          static_cast<float>(raster_top + raster_height), {},
                          blend_mode);
#if NESTVM_VIEW_DIAG
      if (nestvm::runtime::ViewDiagBump("drawpath:skia-bitmap") <= 20) {
        NESTVM_VIEW_LOG("drawPath SKIA-BITMAP w=%d h=%d style=%d stroke=%.2f", raster_width,
                       raster_height, style, stroke);
      }
#endif
      return Value{};
    }
  }
#if NESTVM_VIEW_DIAG
  if (nestvm::runtime::ViewDiagBump("drawpath:scanline") <= 20) {
    NESTVM_VIEW_LOG("drawPath SCANLINE-FALLBACK contours=%zu style=%d stroke=%.2f",
                   contours.size(), style, stroke);
  }
#endif
  if (style != 1) {
    float top = min_y;
    float bottom = max_y;
    float fill_step = std::max(1.0f, std::min(2.0f, stroke <= 0 ? 1.0f : stroke));
    for (float y = top; y <= bottom; y += fill_step) {
      std::vector<float> crossings;
      for (const auto& contour : contours) {
        for (size_t i = 0; i < contour.size(); i++) {
          const auto& a = contour[i];
          const auto& b = contour[(i + 1) % contour.size()];
          if ((a.second > y) == (b.second > y) || a.second == b.second) continue;
          float t = (y - a.second) / (b.second - a.second);
          crossings.push_back(a.first + (b.first - a.first) * t);
        }
      }
      std::sort(crossings.begin(), crossings.end());
      for (size_t i = 0; i + 1 < crossings.size(); i += 2) {
        cx->DrawLineF(crossings[i], y, crossings[i + 1], y, fill_step, color, 0);
      }
    }
  }
  if (style != 0) {
    for (const auto& contour : contours) {
      for (size_t i = 1; i < contour.size(); i++) {
        cx->DrawLineF(contour[i - 1].first, contour[i - 1].second, contour[i].first,
                      contour[i].second, stroke, color, cap);
      }
    }
  }
  return Value{};
}

namespace {
struct BitmapPaintParams {
  int32_t alpha = 255;
  uint32_t color_filter = 0;
  int32_t filter_mode = -1;
  int32_t blend_mode = -1;
};

BitmapPaintParams ReadBitmapPaint(VObject* paint) {
  BitmapPaintParams out;
  if (paint == nullptr) return out;
  out.alpha = PaintAlpha(paint);
  nestvm::runtime::SkiaShaderSpec shader;
  if (ReadPaintShader(paint, &shader)) {
    out.color_filter = shader.filter_color;
    out.filter_mode = shader.filter_mode;
    out.blend_mode = shader.blend_mode;
  }
  return out;
}
}  // namespace

Value CanvasDrawBitmap4(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 3 || args[0].ref == nullptr) return Value{};
  int32_t w = 0;
  int32_t h = 0;
  const int32_t* buf = nullptr;
  VObject* bo = reinterpret_cast<VObject*>(args[0].ref);
  EnsureBitmapPixels(state, bo);
  if (!BitmapRead(bo, &w, &h, &buf) || buf == nullptr) {
    return Value{};
  }
  CopyBitmapEncodedBytes(cx->bitmap_owner(), reinterpret_cast<VObject*>(args[0].ref));
  VObject* paint = n >= 4 ? reinterpret_cast<VObject*>(args[3].ref) : nullptr;
  BitmapPaintParams pp = ReadBitmapPaint(paint);
  cx->DrawBitmapBlock(buf, w, h, 0, 0, w, h, args[1].f, args[2].f, args[1].f + w,
                      args[2].f + h, ShareGuestBitmapPixels(bo, buf, w, h),
                      pp.blend_mode, pp.alpha, pp.color_filter, pp.filter_mode);
  return Value{};
}

Value CanvasDrawBitmapMatrix(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 3 || args[0].ref == nullptr) return Value{};
  int32_t w = 0;
  int32_t h = 0;
  const int32_t* buf = nullptr;
  VObject* bo = reinterpret_cast<VObject*>(args[0].ref);
  EnsureBitmapPixels(state, bo);
  if (!BitmapRead(bo, &w, &h, &buf) || buf == nullptr) {
    return Value{};
  }
  CopyBitmapEncodedBytes(cx->bitmap_owner(), reinterpret_cast<VObject*>(args[0].ref));
  auto shared_bits = ShareGuestBitmapPixels(bo, buf, w, h);
  float m[6];
  MatrixRead6(reinterpret_cast<VObject*>(args[1].ref), m);
  VObject* paint = n >= 3 ? reinterpret_cast<VObject*>(args[2].ref) : nullptr;
  BitmapPaintParams pp = ReadBitmapPaint(paint);
  int32_t save = cx->Save();
  cx->Concat(m);
  cx->DrawBitmapBlock(buf, w, h, 0, 0, w, h, 0, 0, static_cast<float>(w),
                      static_cast<float>(h), shared_bits, pp.blend_mode,
                      pp.alpha, pp.color_filter, pp.filter_mode);
  cx->RestoreToCount(save);
  return Value{};
}

Value CanvasDrawBitmapRect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 4 || args[0].ref == nullptr) return Value{};
  int32_t w = 0;
  int32_t h = 0;
  const int32_t* buf = nullptr;
  VObject* bo = reinterpret_cast<VObject*>(args[0].ref);
  EnsureBitmapPixels(state, bo);
  if (!BitmapRead(bo, &w, &h, &buf) || buf == nullptr) {
    return Value{};
  }
  CopyBitmapEncodedBytes(cx->bitmap_owner(), reinterpret_cast<VObject*>(args[0].ref));
  auto shared_bits = ShareGuestBitmapPixels(bo, buf, w, h);
  int32_t sr[4];
  if (!RectReadI(reinterpret_cast<VObject*>(args[1].ref), sr)) {
    sr[0] = 0;
    sr[1] = 0;
    sr[2] = w;
    sr[3] = h;
  }
  float dr[4];
  int32_t dri[4];
  VObject* dst_obj = args[2].ref != nullptr
      ? reinterpret_cast<VObject*>(args[2].ref) : nullptr;
  const bool dst_is_f = dst_obj != nullptr && dst_obj->klass != nullptr &&
      dst_obj->klass->descriptor == "Landroid/graphics/RectF;";
  if (dst_is_f) {
    if (!RectReadF(dst_obj, dr)) {
      dr[0] = 0; dr[1] = 0; dr[2] = w; dr[3] = h;
    }
  } else {
    if (!RectReadI(dst_obj, dri)) {
      dri[0] = 0;
      dri[1] = 0;
      dri[2] = w;
      dri[3] = h;
    }
    for (int i = 0; i < 4; i++) dr[i] = static_cast<float>(dri[i]);
  }
  VObject* paint = n >= 4 ? reinterpret_cast<VObject*>(args[3].ref) : nullptr;
  BitmapPaintParams pp = ReadBitmapPaint(paint);
  cx->DrawBitmapBlock(buf, w, h, sr[0], sr[1], sr[2], sr[3], dr[0], dr[1], dr[2], dr[3],
                      shared_bits, pp.blend_mode, pp.alpha, pp.color_filter,
                      pp.filter_mode);
  return Value{};
}

Value CanvasDrawRGB(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  if (n < 3) return Value{};
  uint32_t color = 0xFF000000u | (static_cast<uint32_t>(args[0].i & 0xFF) << 16) |
                   (static_cast<uint32_t>(args[1].i & 0xFF) << 8) |
                   static_cast<uint32_t>(args[2].i & 0xFF);
  cx->FillRectF(-1e6f, -1e6f, 1e6f, 1e6f, color);
  return Value{};
}

Value CanvasGetWidth(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = cx->Width();
  return r;
}

Value CanvasGetHeight(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  (void)args;
  (void)n;
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = cx->Height();
  return r;
}

Value CanvasGetClipBounds(VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
  *ok = true;
  Canvas* cx = UnwrapCanvas(state, self);
  if (cx == nullptr) {
    *ok = false;
    return Value{};
  }
  Value r{};
  r.i = 0;
  if (n >= 1 && args[0].ref != nullptr) {
    int32_t b[4];
    if (cx->GetClipBounds(b)) {
      VObject* ro = reinterpret_cast<VObject*>(args[0].ref);
      static const char* kNames[4] = {"left", "top", "right", "bottom"};
      for (int i = 0; i < 4; i++) {
        VField* f = FindInstanceField(ro->klass, kNames[i]);
        if (f != nullptr) SetIField(ro, f->offset, b[i]);
      }
      r.i = 1;
    }
  }
  return r;
}

// ---- 方法登记（幂等） ----

void AddIntrinsic(VClass* klass, const char* name, std::vector<std::string> params,
                  const char* ret, uint32_t access, IntrinsicFn fn) {
  if (klass == nullptr) return;
  // 同签名已存在（api_stubs.inc 的补桩先于本渲染管线登记）时以真实实现覆盖：
  // 补桩是 ReturnZero*/NoOp 默认语义，若在此静默跳过，View.measure/layout 会
  // 永远落到补桩上（宿主 render_smoke 的尺寸断言全 0）。覆盖只改 builtin 骨架
  // 的 native_fn，不影响 guest dex 方法。
  for (auto& m : klass->direct_methods) {
    if (m.name == name && m.return_type == ret && m.param_types == params) {
      if (m.Code() != nullptr) return;
      m.declaring = klass;
      m.access_flags = access;
      m.code = nullptr;
      m.SetNativeFn(ToIntrinsicSlot(fn));
      return;
    }
  }
  for (auto& m : klass->virtual_methods) {
    if (m.name == name && m.return_type == ret && m.param_types == params) {
      if (m.Code() != nullptr) return;
      m.declaring = klass;
      m.access_flags = access;
      m.code = nullptr;
      m.SetNativeFn(ToIntrinsicSlot(fn));
      return;
    }
  }
  VMethod m;
  m.declaring = klass;
  m.name = name;
  m.param_types = std::move(params);
  m.return_type = ret;
  std::string shorty;
  shorty.push_back(ret[0] == 'L' || ret[0] == '[' ? 'L' : ret[0]);
  for (const auto& p : m.param_types) {
    shorty.push_back(p[0] == 'L' || p[0] == '[' ? 'L' : p[0]);
  }
  m.access_flags = access;
  m.code = nullptr;
  m.SetNativeFn(ToIntrinsicSlot(fn));
  klass->direct_methods.push_back(std::move(m));
}

// android.graphics.Canvas（lib owner，C11）：类、实例字段 mNativePtr 与两条 <init>
// 字节码都由 runtime-lib 提供，这里只把 lib 声明的 native 方法绑到既有 Canvas* 实现
// （AddIntrinsic 对已存在同签名且无码的方法就是设置 native_fn）。宿主不再建类，
// 同 descriptor 也不再有第二个 owner。
void BindCanvasClass(VClass* k) {
  if (k == nullptr) return;
  // lib 的 <init> 是真实字节码，只绑它 invoke-direct 的两个私有 native 初始化桩。
  constexpr uint32_t kInitAccess = 0x0102u;  // ACC_PRIVATE | ACC_NATIVE
  AddIntrinsic(k, "nativeInitEmpty", {}, "V", kInitAccess, CanvasCtor);
  AddIntrinsic(k, "nativeInitBitmap", {"Landroid/graphics/Bitmap;"}, "V", kInitAccess,
               CanvasCtorBitmap);
  AddIntrinsic(k, "translate", {"F", "F"}, "V", kAccPublic, CanvasTranslate);
  AddIntrinsic(k, "rotate", {"F"}, "V", kAccPublic, CanvasRotate1);
  AddIntrinsic(k, "rotate", {"F", "F", "F"}, "V", kAccPublic, CanvasRotate3);
  AddIntrinsic(k, "scale", {"F", "F"}, "V", kAccPublic, CanvasScale2);
  AddIntrinsic(k, "scale", {"F", "F", "F", "F"}, "V", kAccPublic, CanvasScale4);
  AddIntrinsic(k, "skew", {"F", "F"}, "V", kAccPublic, CanvasSkew);
  AddIntrinsic(k, "concat", {"Landroid/graphics/Matrix;"}, "V", kAccPublic, CanvasConcat);
  AddIntrinsic(k, "getMatrix", {"Landroid/graphics/Matrix;"}, "V", kAccPublic, CanvasGetMatrix);
  AddIntrinsic(k, "setMatrix", {"Landroid/graphics/Matrix;"}, "V", kAccPublic, CanvasSetMatrix);
  AddIntrinsic(k, "save", {}, "I", kAccPublic, CanvasSave);
  AddIntrinsic(k, "saveLayer", {"F", "F", "F", "F", "Landroid/graphics/Paint;"}, "I", kAccPublic,
               CanvasSaveLayerPaint);
  AddIntrinsic(k, "saveLayer", {"F", "F", "F", "F", "Landroid/graphics/Paint;", "I"}, "I",
               kAccPublic, CanvasSaveLayerPaint);
  AddIntrinsic(k, "saveLayer", {"Landroid/graphics/RectF;", "Landroid/graphics/Paint;"}, "I",
               kAccPublic, CanvasSaveLayerRectF);
  AddIntrinsic(k, "saveLayer", {"Landroid/graphics/RectF;", "Landroid/graphics/Paint;", "I"}, "I",
               kAccPublic, CanvasSaveLayerRectF);
  AddIntrinsic(k, "saveLayerAlpha", {"F", "F", "F", "F", "I", "I"}, "I", kAccPublic,
               CanvasSaveLayerAlpha);
  AddIntrinsic(k, "saveLayerAlpha", {"F", "F", "F", "F", "I"}, "I", kAccPublic,
               CanvasSaveLayerAlpha);
  AddIntrinsic(k, "saveLayerAlpha", {"Landroid/graphics/RectF;", "I", "I"}, "I", kAccPublic,
               CanvasSaveLayerAlpha);
  AddIntrinsic(k, "saveLayerAlpha", {"Landroid/graphics/RectF;", "I"}, "I", kAccPublic,
               CanvasSaveLayerAlpha);
  AddIntrinsic(k, "restore", {}, "V", kAccPublic, CanvasRestore);
  AddIntrinsic(k, "restoreToCount", {"I"}, "V", kAccPublic, CanvasRestoreToCount);
  AddIntrinsic(k, "clipRect", {"F", "F", "F", "F"}, "Z", kAccPublic, CanvasClipRectF4);
  AddIntrinsic(k, "clipRect", {"I", "I", "I", "I"}, "Z", kAccPublic, CanvasClipRectI4);
  AddIntrinsic(k, "clipRect", {"Landroid/graphics/Rect;"}, "Z", kAccPublic, CanvasClipRectObj);
  AddIntrinsic(k, "clipRect", {"Landroid/graphics/RectF;"}, "Z", kAccPublic, CanvasClipRectObj);
  AddIntrinsic(k, "nativeClipRectOp", {"F", "F", "F", "F", "I"}, "Z", kAccPublic,
               CanvasClipRectOpF);
  AddIntrinsic(k, "clipPath", {"Landroid/graphics/Path;"}, "Z", kAccPublic, CanvasClipPath);
  AddIntrinsic(k, "drawText",
               {"Ljava/lang/String;", "F", "F", "Landroid/graphics/Paint;"}, "V", kAccPublic,
               CanvasDrawText4);
  AddIntrinsic(k, "drawText",
               {"Ljava/lang/String;", "I", "I", "F", "F", "Landroid/graphics/Paint;"}, "V",
               kAccPublic, CanvasDrawText6);
  AddIntrinsic(k, "drawText",
               {"[C", "I", "I", "F", "F", "Landroid/graphics/Paint;"}, "V", kAccPublic,
               CanvasDrawText6);
  AddIntrinsic(k, "drawText",
               {"Ljava/lang/CharSequence;", "I", "I", "F", "F", "Landroid/graphics/Paint;"}, "V",
               kAccPublic, CanvasDrawText6);
  AddIntrinsic(k, "drawTextRun",
               {"Ljava/lang/CharSequence;", "I", "I", "I", "I", "F", "F", "Z",
                "Landroid/graphics/Paint;"}, "V", kAccPublic, CanvasDrawTextRun);
  AddIntrinsic(k, "drawTextRun",
               {"[C", "I", "I", "I", "I", "F", "F", "Z", "Landroid/graphics/Paint;"}, "V",
               kAccPublic, CanvasDrawTextRun);
  AddIntrinsic(k, "drawLine",
               {"F", "F", "F", "F", "Landroid/graphics/Paint;"}, "V", kAccPublic, CanvasDrawLine);
  AddIntrinsic(k, "drawLines", {"[F", "Landroid/graphics/Paint;"}, "V", kAccPublic,
               CanvasDrawLines);
  AddIntrinsic(k, "drawRect",
               {"F", "F", "F", "F", "Landroid/graphics/Paint;"}, "V", kAccPublic, CanvasDrawRectF4);
  AddIntrinsic(k, "drawRect",
               {"Landroid/graphics/Rect;", "Landroid/graphics/Paint;"}, "V", kAccPublic,
               CanvasDrawRectObj);
  AddIntrinsic(k, "drawRect",
               {"Landroid/graphics/RectF;", "Landroid/graphics/Paint;"}, "V", kAccPublic,
               CanvasDrawRectObj);
  AddIntrinsic(k, "drawCircle",
               {"F", "F", "F", "Landroid/graphics/Paint;"}, "V", kAccPublic, CanvasDrawCircle);
  AddIntrinsic(k, "drawArc",
               {"Landroid/graphics/RectF;", "F", "F", "Z",
                "Landroid/graphics/Paint;"}, "V", kAccPublic, CanvasDrawArcObj);
  AddIntrinsic(k, "drawArc",
               {"F", "F", "F", "F", "F", "F", "Z",
                "Landroid/graphics/Paint;"}, "V", kAccPublic, CanvasDrawArc8);
  AddIntrinsic(k, "drawRoundRect",
               {"F", "F", "F", "F", "F", "F", "Landroid/graphics/Paint;"}, "V",
               kAccPublic, CanvasDrawRoundRect6);
  AddIntrinsic(k, "drawRoundRect",
               {"Landroid/graphics/RectF;", "F", "F", "Landroid/graphics/Paint;"}, "V",
               kAccPublic, CanvasDrawRoundRectObj);
  AddIntrinsic(k, "drawPath",
               {"Landroid/graphics/Path;", "Landroid/graphics/Paint;"}, "V", kAccPublic,
               CanvasDrawPath);
  AddIntrinsic(k, "drawBitmap",
               {"Landroid/graphics/Bitmap;", "F", "F", "Landroid/graphics/Paint;"}, "V",
               kAccPublic, CanvasDrawBitmap4);
  AddIntrinsic(k, "drawBitmap",
               {"Landroid/graphics/Bitmap;", "Landroid/graphics/Matrix;",
                "Landroid/graphics/Paint;"},
               "V", kAccPublic, CanvasDrawBitmapMatrix);
  AddIntrinsic(k, "drawBitmap",
               {"Landroid/graphics/Bitmap;", "Landroid/graphics/Rect;",
                "Landroid/graphics/Rect;", "Landroid/graphics/Paint;"},
               "V", kAccPublic, CanvasDrawBitmapRect);
  AddIntrinsic(k, "drawBitmap",
               {"Landroid/graphics/Bitmap;", "Landroid/graphics/Rect;",
                "Landroid/graphics/RectF;", "Landroid/graphics/Paint;"},
               "V", kAccPublic, CanvasDrawBitmapRect);
  AddIntrinsic(k, "drawRGB", {"I", "I", "I"}, "V", kAccPublic, CanvasDrawRGB);
  AddIntrinsic(k, "getWidth", {}, "I", kAccPublic, CanvasGetWidth);
  AddIntrinsic(k, "getHeight", {}, "I", kAccPublic, CanvasGetHeight);
  AddIntrinsic(k, "getClipBounds", {"Landroid/graphics/Rect;"}, "Z", kAccPublic,
               CanvasGetClipBounds);
  AddIntrinsic(k, "setBitmap", {"Landroid/graphics/Bitmap;"}, "V", kAccPublic, CanvasSetBitmap);
  AddIntrinsic(k, "nativeIsBitmap", {}, "Z", kAccPublic, CanvasIsBitmap);
  AddIntrinsic(k, "drawRenderNode", {"Landroid/graphics/RenderNode;"}, "V", kAccPublic,
               CanvasDrawRenderNode);
}

void BindRenderNodeClass(VClass* k) {
  if (k == nullptr) return;
  constexpr uint32_t kInitAccess = 0x0102u;  // ACC_PRIVATE | ACC_NATIVE
  AddIntrinsic(k, "nativeInit", {}, "V", kInitAccess, RenderNodeNativeInit);
  AddIntrinsic(k, "nativeSyncState", {}, "V", kInitAccess, RenderNodeSyncState);
  AddIntrinsic(k, "beginRecording", {}, "Landroid/graphics/RecordingCanvas;", kAccPublic,
               RenderNodeBeginRecording);
  AddIntrinsic(k, "beginRecording", {"I", "I"}, "Landroid/graphics/RecordingCanvas;",
               kAccPublic, RenderNodeBeginRecording);
  AddIntrinsic(k, "endRecording", {}, "V", kAccPublic, RenderNodeEndRecording);
  AddIntrinsic(k, "discardDisplayList", {}, "V", kAccPublic, RenderNodeDiscardDisplayList);
  AddIntrinsic(k, "hasDisplayList", {}, "Z", kAccPublic, RenderNodeHasDisplayList);
}

}  // namespace

std::shared_ptr<const nestvm::render::BitmapPayload> EncodeGuestBitmapPayload(
    VObject* bitmap, bool allow_cache) {
  return EncodeGuestBitmapPayloadImpl(bitmap, allow_cache);
}

bool IsGuestBitmapVolatile(runtime::VObject* bitmap) {
  if (bitmap == nullptr) return false;
  std::lock_guard<std::mutex> lock(g_draw_bitmap_cache_mu);
  return g_draw_bitmap_volatile.count(bitmap) != 0;
}

void DispatchViewComputeScroll(VMState& state, VObject* root) {
  DispatchViewComputeScrollInternal(state, root);
}

// ---- Canvas ----

int32_t TextScale(float text_size) {
  float ts = text_size > 0 ? text_size : 15.0f;
  int32_t s = static_cast<int32_t>(std::lround(ts / 8.0f));
  return s < 1 ? 1 : s;
}

// Host smoke-test reference for the Paint fallback metrics. Production
// TextView measurement goes through guest Paint/VmHostFonts and does not call these.
// 推进宽度必须与 guest Paint.measureText 同源：guest 侧优先走 VmHostFonts
// （宿主真字体），这里此前只有 8s 字符格，同一字符串同一 textSize 会给出两个
// 不同的宽度（实测 35 字符 @33px：网格 1120px vs 真字体 498px），任何
// wrap_content 文本框都会因此被裁。桥不可用时仍回落网格，保持无宿主环境
// （单测/引导）的口径不变。
int32_t TextMeasureWidth(const uint16_t* chars, int32_t len, float text_size) {
  if (chars == nullptr || len <= 0) return 0;
  float host_width = -1.0f;
  if (nestvm::runtime::HostMeasureTextUtf16(chars, len, text_size, &host_width)
      && host_width >= 0.0f) {
    return static_cast<int32_t>(std::lround(host_width));
  }
  int32_t max_len = 0;
  int32_t cur = 0;
  for (int32_t i = 0; i < len; i++) {
    if (chars[i] == u'\n') {
      max_len = std::max(max_len, cur);
      cur = 0;
    } else {
      cur++;
    }
  }
  max_len = std::max(max_len, cur);
  return max_len * 8 * TextScale(text_size);
}

int32_t TextMeasureHeight(const uint16_t* chars, int32_t len, float text_size) {
  if (chars == nullptr || len <= 0) return 0;
  int32_t lines = 1;
  for (int32_t i = 0; i < len; i++) {
    if (chars[i] == u'\n') lines++;
  }
  return lines * 10 * TextScale(text_size);
}

int32_t MakeMeasureSpec(int32_t size, int32_t mode) { return (size & 0x3fffffff) | mode; }
int32_t GetSpecSize(int32_t spec) { return spec & 0x3fffffff; }
int32_t GetSpecMode(int32_t spec) { return spec & ~0x3fffffff; }

// ---- 登记 ----

void RegisterRenderCanvasBootstrap(ClassLinker* linker) {
  if (linker == nullptr) return;
  // 类归 lib：只补 native 绑定。类缺失时静默返回，由首次真实 Canvas 调用暴露
  // UnsatisfiedLinkError（诊断保真），不再在这里合成类。
  BindCanvasClass(linker->FindClass("Landroid/graphics/Canvas;"));
  BindRenderNodeClass(linker->FindClass("Landroid/graphics/RenderNode;"));
}

void RegisterRenderPipeline(ClassLinker* linker) {
  if (linker == nullptr) return;
  nestvm::runtime::ResetGuestDrawableResources();
  VClass* view = linker->FindClass("Landroid/view/View;");
  VClass* view_group = linker->FindClass("Landroid/view/ViewGroup;");
  VClass* linear_layout = linker->FindClass("Landroid/widget/LinearLayout;");
  if (view == nullptr || view_group == nullptr || linear_layout == nullptr) {
    return;  // RegisterFrameworkBuiltins 未跑
  }

  // View：measure/layout/draw 面（onXxx 默认实现可覆写、super 可调）
  AddIntrinsic(view, "measure", {"I", "I"}, "V", kAccPublic, ViewMeasure);
  AddIntrinsic(view, "onMeasure", {"I", "I"}, "V", kAccPublic, ViewOnMeasure);
  AddIntrinsic(view, "layout", {"I", "I", "I", "I"}, "V", kAccPublic, ViewLayout);
  AddIntrinsic(view, "onLayout", {"Z", "I", "I", "I", "I"}, "V", kAccPublic, NoOp);
  AddIntrinsic(view, "draw", {"Landroid/graphics/Canvas;"}, "V", kAccPublic, ViewDraw);
  AddIntrinsic(view, "nativeSetBackgroundResource", {"I"}, "V", kAccPrivate,
               [](VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
                 *ok = true;
                 if (n >= 1) {
                   if (args[0].i == 0) {
                     SetViewBackgroundResource(state, self, 0);
                   } else {
                     SetViewBackgroundResource(state, self, args[0].i);
                   }
                 }
                 return Value{};
               });
  AddIntrinsic(view, "nativeSetBackgroundTint", {"I"}, "V", kAccPrivate,
               [](VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
                 *ok = true;
                 if (n >= 1) SetViewBackgroundTint(state, self, args[0].i);
                 return Value{};
               });
  AddIntrinsic(view, "beginViewDraw", {"Landroid/graphics/Canvas;"}, "Z", kAccPrivate,
               ViewBeginViewDraw);
  AddIntrinsic(view, "endViewDraw", {"Landroid/graphics/Canvas;", "Z", "Z"}, "V",
               kAccPrivate, ViewEndViewDraw);
  AddIntrinsic(view, "beginViewOverlayDraw", {"Landroid/graphics/Canvas;"}, "Z",
               kAccPrivate, ViewBeginViewOverlayDraw);
  AddIntrinsic(view, "endViewOverlayDraw",
               {"Landroid/graphics/Canvas;", "Z", "Z"}, "V", kAccPrivate,
               ViewEndViewOverlayDraw);
  AddIntrinsic(view, "beginViewForegroundDraw", {"Landroid/graphics/Canvas;"},
               "Z", kAccPrivate, ViewBeginViewForegroundDraw);
  AddIntrinsic(view, "endViewForegroundDraw",
               {"Landroid/graphics/Canvas;", "Z", "Z"}, "V", kAccPrivate,
               ViewEndViewForegroundDraw);
  AddIntrinsic(view, "nativePushViewport",
               {"Landroid/graphics/Canvas;", "I", "I"}, "V", kAccPrivate,
               ViewPushViewport);
  AddIntrinsic(view, "nativePopViewport", {"Landroid/graphics/Canvas;"}, "V",
               kAccPrivate, ViewPopViewport);
  AddIntrinsic(view, "onDraw", {"Landroid/graphics/Canvas;"}, "V", kAccPublic, NoOp);
  AddIntrinsic(view, "setMeasuredDimension", {"I", "I"}, "V", kAccPublic, SetMeasuredDimension);
  AddIntrinsic(view, "getMeasuredWidth", {}, "I", kAccPublic, GetMeasuredWidth);
  AddIntrinsic(view, "getMeasuredHeight", {}, "I", kAccPublic, GetMeasuredHeight);
  AddIntrinsic(view, "getWidth", {}, "I", kAccPublic, GetWidth);
  AddIntrinsic(view, "getMeasuredState", {}, "I", kAccPublic, GetMeasuredState);
  AddIntrinsic(view, "getMeasuredWidthAndState", {}, "I", kAccPublic, GetMeasuredWidthAndState);
  AddIntrinsic(view, "getMeasuredHeightAndState", {}, "I", kAccPublic, GetMeasuredHeightAndState);
  AddIntrinsic(view, "setMinimumWidth", {"I"}, "V", kAccPublic, ViewSetMinimumWidth);
  AddIntrinsic(view, "setMinimumHeight", {"I"}, "V", kAccPublic, ViewSetMinimumHeight);
  AddIntrinsic(view, "getMinimumWidth", {}, "I", kAccPublic, ViewGetMinimumWidth);
  AddIntrinsic(view, "getMinimumHeight", {}, "I", kAccPublic, ViewGetMinimumHeight);
  AddIntrinsic(view, "getSuggestedMinimumWidth", {}, "I", kAccPublic, ViewGetMinimumWidth);
  AddIntrinsic(view, "getSuggestedMinimumHeight", {}, "I", kAccPublic, ViewGetMinimumHeight);
  AddIntrinsic(view, "getHeight", {}, "I", kAccPublic, GetHeight);
  AddIntrinsic(view, "getDrawingRect", {"Landroid/graphics/Rect;"}, "V", kAccPublic,
               [](VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
                 *ok = true;
                 if (n < 1 || args[0].ref == nullptr) return Value{};
                 VObject* rect =
                     reinterpret_cast<VObject*>(const_cast<ObjHeader*>(args[0].ref));
                 int32_t width = GetWidth(state, self, nullptr, 0, ok).i;
                 int32_t height = GetHeight(state, self, nullptr, 0, ok).i;
                 auto set = [&](const char* name, int32_t value) {
                   if (VField* field = FindInstanceField(rect->klass, name)) {
                     SetIField(rect, field->offset, value);
                   }
                 };
                 set("left", 0);
                 set("top", 0);
                 set("right", width);
                 set("bottom", height);
                 *ok = true;
                 return Value{};
               });
  AddIntrinsic(view, "setBackgroundColor", {"I"}, "V", kAccPublic, SetBackgroundColor);
  AddIntrinsic(view, "setFocusable", {"I"}, "V", kAccPublic, ViewSetFocusable);
  AddIntrinsic(view, "setFocusable", {"Z"}, "V", kAccPublic, ViewSetFocusable);
  AddIntrinsic(view, "isFocusable", {}, "Z", kAccPublic, ViewGetFocusable);
  AddIntrinsic(view, "setPressed", {"Z"}, "V", kAccPublic,
               [](VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
                 *ok = true;
                 if (n < 1) return Value{};
                 state.guest.input.touch_pressed[self] = args[0].i != 0;
                 nestvm::runtime::RefreshViewDrawableState(state, self);
                 RequestGuestLayout(state);
                 return Value{};
               });
  AddIntrinsic(view, "isPressed", {}, "Z", kAccPublic,
               [](VMState& state, VObject* self, const Value*, size_t, bool* ok) {
                 *ok = true;
                 Value result{};
                 auto found = state.guest.input.touch_pressed.find(self);
                 result.i = found != state.guest.input.touch_pressed.end() && found->second
                                ? 1 : 0;
                 return result;
               });
  AddIntrinsic(view, "isClickable", {}, "Z", kAccPublic,
               [](VMState& state, VObject* self, const Value*, size_t, bool* ok) {
                 *ok = true;
                 Value result{};
                 result.i = nestvm::bridge::HasGuestClickListener(state, self) ? 1 : 0;
                 return result;
               });
  AddIntrinsic(view, "isLongClickable", {}, "Z", kAccPublic,
               [](VMState& state, VObject* self, const Value*, size_t, bool* ok) {
                 *ok = true;
                 Value result{};
                 result.i =
                     nestvm::bridge::HasGuestLongClickListener(state, self) ? 1 : 0;
                 return result;
               });
  AddIntrinsic(view, "setOnFocusChangeListener",
               {"Landroid/view/View$OnFocusChangeListener;"}, "V", kAccPublic,
               ViewSetFocusListener);
  AddIntrinsic(view, "getOnFocusChangeListener", {},
               "Landroid/view/View$OnFocusChangeListener;", kAccPublic, ViewGetFocusListener);
  AddIntrinsic(view, "requestFocus", {}, "Z", kAccPublic, ViewRequestFocus);
  AddIntrinsic(view, "requestFocus", {"I"}, "Z", kAccPublic, ViewRequestFocus);
  AddIntrinsic(view, "requestFocus", {"I", "Landroid/graphics/Rect;"}, "Z", kAccPublic,
               ViewRequestFocus);
  AddIntrinsic(view, "setNextFocusUpId", {"I"}, "V", kAccPublic,
               [](VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
                 *ok = true;
                 if (n >= 1) nestvm::runtime::SetViewNextFocusId(state, self, 0, args[0].i);
                 return Value{};
               });
  AddIntrinsic(view, "setNextFocusDownId", {"I"}, "V", kAccPublic,
               [](VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
                 *ok = true;
                 if (n >= 1) nestvm::runtime::SetViewNextFocusId(state, self, 1, args[0].i);
                 return Value{};
               });
  AddIntrinsic(view, "setNextFocusLeftId", {"I"}, "V", kAccPublic,
               [](VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
                 *ok = true;
                 if (n >= 1) nestvm::runtime::SetViewNextFocusId(state, self, 2, args[0].i);
                 return Value{};
               });
  AddIntrinsic(view, "setNextFocusRightId", {"I"}, "V", kAccPublic,
               [](VMState& state, VObject* self, const Value* args, size_t n, bool* ok) {
                 *ok = true;
                 if (n >= 1) nestvm::runtime::SetViewNextFocusId(state, self, 3, args[0].i);
                 return Value{};
               });
  AddIntrinsic(view, "getNextFocusUpId", {}, "I", kAccPublic,
               [](VMState& state, VObject* self, const Value*, size_t, bool* ok) {
                 *ok = true;
                 Value r{};
                 r.i = nestvm::runtime::GetViewNextFocusId(state, self, 0);
                 return r;
               });
  AddIntrinsic(view, "getNextFocusDownId", {}, "I", kAccPublic,
               [](VMState& state, VObject* self, const Value*, size_t, bool* ok) {
                 *ok = true;
                 Value r{};
                 r.i = nestvm::runtime::GetViewNextFocusId(state, self, 1);
                 return r;
               });
  AddIntrinsic(view, "getNextFocusLeftId", {}, "I", kAccPublic,
               [](VMState& state, VObject* self, const Value*, size_t, bool* ok) {
                 *ok = true;
                 Value r{};
                 r.i = nestvm::runtime::GetViewNextFocusId(state, self, 2);
                 return r;
               });
  AddIntrinsic(view, "getNextFocusRightId", {}, "I", kAccPublic,
               [](VMState& state, VObject* self, const Value*, size_t, bool* ok) {
                 *ok = true;
                 Value r{};
                 r.i = nestvm::runtime::GetViewNextFocusId(state, self, 3);
                 return r;
               });
  AddIntrinsic(view, "clearFocus", {}, "V", kAccPublic, ViewClearFocus);
  AddIntrinsic(view, "isFocused", {}, "Z", kAccPublic, ViewIsFocused);
  AddIntrinsic(view, "hasFocus", {}, "Z", kAccPublic, ViewIsFocused);
  AddIntrinsic(view, "setScaleX", {"F"}, "V", kAccPublic, ViewSetScaleX);
  AddIntrinsic(view, "setScaleY", {"F"}, "V", kAccPublic, ViewSetScaleY);
  AddIntrinsic(view, "getScaleX", {}, "F", kAccPublic, ViewGetScaleX);
  AddIntrinsic(view, "getScaleY", {}, "F", kAccPublic, ViewGetScaleY);

  // TextView 不在这里注册：它是反射面（HostBridgeResolveClass）的宿主类，
  // 语义归宿主 Java，C++ 不复制它的公开方法面。
  AddIntrinsic(view_group, "setClipChildren", {"Z"}, "V", kAccPublic,
               ViewGroupSetClipChildren);
  AddIntrinsic(view_group, "getClipChildren", {}, "Z", kAccPublic,
               ViewGroupGetClipChildren);
  // AOSP ViewGroup 钩子默认空实现（addView 时 CallVirtual 派发覆写）
  AddIntrinsic(view_group, "nativePushOverlaySuppress",
               {"Landroid/graphics/Canvas;"}, "V", kAccPrivate,
               ViewPushOverlaySuppress);
  AddIntrinsic(view_group, "nativePopOverlaySuppress",
               {"Landroid/graphics/Canvas;"}, "V", kAccPrivate,
               ViewPopOverlaySuppress);
  AddIntrinsic(view_group, "onViewAdded", {"Landroid/view/View;"}, "V", kAccPublic, NoOp);
  AddIntrinsic(view_group, "onViewRemoved", {"Landroid/view/View;"}, "V", kAccPublic, NoOp);

  // ViewGroup 子测量方法面（DrawerLayout/FrameLayout 等 guest onMeasure 消费）
  AddIntrinsic(view_group, "measureChildWithMargins",
               {"Landroid/view/View;", "I", "I", "I", "I"}, "V", kAccPublic,
               VGMeasureChildWithMargins);
  AddIntrinsic(view_group, "measureChild",
               {"Landroid/view/View;", "I", "I"}, "V", kAccPublic, VGMeasureChild);

  // LinearLayout：纵向 measure/layout（布局参数/边距/水平 gravity 感知）
  AddIntrinsic(linear_layout, "onMeasure", {"I", "I"}, "V", kAccPublic, LLOnMeasure);
  AddIntrinsic(linear_layout, "onLayout", {"Z", "I", "I", "I", "I"}, "V", kAccPublic, LLOnLayout);

  // 资源布局容器（FrameLayout/RelativeLayout 近似面）
  for (const char* desc : {"Landroid/widget/FrameLayout;", "Landroid/widget/RelativeLayout;"}) {
    VClass* container = linker->FindClass(desc);
    if (container == nullptr) continue;
    AddIntrinsic(container, "onMeasure", {"I", "I"}, "V", kAccPublic, ContainerOnMeasure);
    AddIntrinsic(container, "onLayout", {"Z", "I", "I", "I", "I"}, "V", kAccPublic,
                 ContainerOnLayout);
  }
  // HorizontalScrollView：子项宽度无界测量（横向 TabLayout 内容可宽于视口）
  if (VClass* hscroll = linker->FindClass("Landroid/widget/HorizontalScrollView;")) {
    AddIntrinsic(hscroll, "onMeasure", {"I", "I"}, "V", kAccPublic, HSOnMeasure);
    AddIntrinsic(hscroll, "onLayout", {"Z", "I", "I", "I", "I"}, "V", kAccPublic, HSOnLayout);
  }
  // ScrollView：单子项高度无界测量（内容可高于视口），宿主真 ScrollView 承担滚动
  if (VClass* scroll = linker->FindClass("Landroid/widget/ScrollView;")) {
    AddIntrinsic(scroll, "onMeasure", {"I", "I"}, "V", kAccPublic, SVOnMeasure);
    AddIntrinsic(scroll, "onLayout", {"Z", "I", "I", "I", "I"}, "V", kAccPublic, SVOnLayout);
  }
  // ProgressBar：横向固有高度面
  if (VClass* progress = linker->FindClass("Landroid/widget/ProgressBar;")) {
    AddIntrinsic(progress, "onMeasure", {"I", "I"}, "V", kAccPublic, PBOnMeasure);
  }
  // SeekBar：拖拽条视觉高度面（ProgressBar.onMeasure 的 8px 会把 thumb 压扁）
  if (VClass* seek_bar = linker->FindClass("Landroid/widget/SeekBar;")) {
    AddIntrinsic(seek_bar, "onMeasure", {"I", "I"}, "V", kAccPublic, SBOnMeasure);
  }
  // RatingBar：星级视觉高度面（同 SeekBar，宿主原生星级出画）
  if (VClass* rating_bar = linker->FindClass("Landroid/widget/RatingBar;")) {
    AddIntrinsic(rating_bar, "onMeasure", {"I", "I"}, "V", kAccPublic, SBOnMeasure);
  }

  // android.graphics.Canvas / RenderNode（lib owner，C11）：只补 native 绑定（幂等）
  BindCanvasClass(linker->FindClass("Landroid/graphics/Canvas;"));
  BindRenderNodeClass(linker->FindClass("Landroid/graphics/RenderNode;"));

}

VObject* WrapCanvas(VMState& state, Canvas* native) {
  if (native == nullptr) return nullptr;
  VClass* k = state.linker->FindClass("Landroid/graphics/Canvas;");
  if (k == nullptr) return nullptr;
  // 字段偏移以 lib 类布局为准（不再假定 mNativePtr 落在 offset 0）。
  VField* slot = FindInstanceField(k, "mNativePtr");
  if (slot == nullptr) return nullptr;
  VObject* o = state.linker->AllocObject(k);
  if (o == nullptr) return nullptr;
  SetLField(o, slot->offset, reinterpret_cast<int64_t>(native));
  return o;
}

// Activity.addContentView 覆盖层（AOSP decor content parent 左上叠放）：
// traversal 后按窗口原点 measure/layout（内容树照常在其下）。
bool LayoutAddedContentViews(VMState& state, VObject* activity, int32_t width, int32_t height) {
  for (VObject* view : nestvm::runtime::AddedContentViews(state, activity)) {
    if (view == nullptr) continue;
    ChildLp lp = ReadChildLp(view);
    Value margs[2] = {};
    margs[0].i = lp.width >= 0 ? MakeMeasureSpec(lp.width, kExactly)
                 : lp.width == -1 ? MakeMeasureSpec(width, kExactly)
                                  : MakeMeasureSpec(width, kAtMost);
    margs[1].i = lp.height >= 0 ? MakeMeasureSpec(lp.height, kExactly)
                                : MakeMeasureSpec(height, kAtMost);
    if (!CallVirtual(state, view, "measure", {"I", "I"}, "V", margs, 2, nullptr)) return false;
    int32_t mw = ViewI(view, "mMeasuredWidth");
    int32_t mh = ViewI(view, "mMeasuredHeight");
    Value largs[4] = {};
    largs[0].i = 0;
    largs[1].i = 0;
    largs[2].i = mw;
    largs[3].i = mh;
    if (!CallVirtual(state, view, "layout", {"I", "I", "I", "I"}, "V", largs, 4, nullptr)) {
      return false;
    }
  }
  return true;
}

#if defined(__ANDROID__)
// 整体子树 dump：定位 AppBarLayout 等塌缩容器的内部测量面（一次/进程）。
void DumpViewSubtree(VObject* v, int depth, int* budget) {
  if (v == nullptr || depth > 40 || *budget <= 0) return;
  --*budget;
  int32_t w = ViewI(v, "mRight") - ViewI(v, "mLeft");
  int32_t h = ViewI(v, "mBottom") - ViewI(v, "mTop");
  int32_t mw = ViewI(v, "mMeasuredWidth");
  int32_t mh = ViewI(v, "mMeasuredHeight");
  ChildLp lp = ReadChildLp(v);
  VString* text = ViewText(v);
  NESTVM_VERBOSE_LOGI("NestVmMeasure",
                      "T%*s%s vis=%d b=%d,%d %dx%d m=%dx%d lp=%dx%d ts=%.1f len=%d", depth * 2, "",
                      v->klass != nullptr ? v->klass->descriptor.c_str() : "?",
                      ViewI(v, "mVisibility"), ViewI(v, "mLeft"), ViewI(v, "mTop"), w, h, mw, mh,
                      lp.width, lp.height, static_cast<double>(ViewF(v, "mTextSize")),
                      text != nullptr ? text->length : -1);
  VArray* children = ViewChildren(v);
  if (children == nullptr) return;
  for (int32_t i = 0; i < children->length; i++) {
    DumpViewSubtree(reinterpret_cast<VObject*>(GetArrRef(children, i)), depth + 1, budget);
  }
}

void DumpGuestViewTreeForDiag(VObject* v, const char* tag, int32_t budget) {
  __android_log_print(ANDROID_LOG_INFO, "NestVmRender", "diag tree %s budget=%d", tag, budget);
  int b = budget;
  DumpViewSubtree(v, 0, &b);
}

VObject* FindViewByClass(VObject* v, const char* needle, int depth) {
  if (v == nullptr || depth > 14) return nullptr;
  if (v->klass != nullptr && v->klass->descriptor.find(needle) != std::string::npos) return v;
  VArray* children = ViewChildren(v);
  if (children == nullptr) return nullptr;
  for (int32_t i = 0; i < children->length; i++) {
    if (VObject* hit = FindViewByClass(reinterpret_cast<VObject*>(GetArrRef(children, i)), needle,
                                       depth + 1)) {
      return hit;
    }
  }
  return nullptr;
}

// 布局收敛诊断（一次/进程，限量）：列出"可见但高度/测量高度异常小"的节点，
// 定位文本/容器塌缩的具体类（bounds+ 里也可能高度=4）。
void DumpTinyViews(VObject* v, int depth, int* budget, int* small) {
  if (v == nullptr || depth > 14 || *budget <= 0) return;
  --*budget;
  int32_t w = ViewI(v, "mRight") - ViewI(v, "mLeft");
  int32_t h = ViewI(v, "mBottom") - ViewI(v, "mTop");
  int32_t mw = ViewI(v, "mMeasuredWidth");
  int32_t mh = ViewI(v, "mMeasuredHeight");
  int32_t vis = ViewI(v, "mVisibility");
  bool tiny_bounds = w > 0 && h > 0 && h < 12;
  bool tiny_measured = mw > 0 && mh > 0 && mh < 12;
  if (vis == 0 && (tiny_bounds || tiny_measured) && *small < 48) {
    VString* text = ViewText(v);
    ChildLp lp = ReadChildLp(v);
    NESTVM_VERBOSE_LOGI("NestVmMeasure",
                        "%*s%s b=%d,%d %dx%d m=%dx%d lp=%dx%d ts=%.1f len=%d", depth * 2, "",
                        v->klass != nullptr ? v->klass->descriptor.c_str() : "?", ViewI(v, "mLeft"),
                        ViewI(v, "mTop"), w, h, mw, mh, lp.width, lp.height,
                        static_cast<double>(ViewF(v, "mTextSize")),
                        text != nullptr ? text->length : -1);
    ++*small;
  }
  VArray* children = ViewChildren(v);
  if (children == nullptr) return;
  for (int32_t i = 0; i < children->length; i++) {
    DumpTinyViews(reinterpret_cast<VObject*>(GetArrRef(children, i)), depth + 1, budget, small);
  }
}
#endif

namespace {
// traversal 失败归因：guest 异常 descriptor + message（诊断面；异常清掉，
// phase 记录仍按通用原因）
void LogTraversalFailure(VMState& state, const char* stage) {
#if defined(__ANDROID__)
  if (!state.HasPendingException() || state.pending_exception == nullptr) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmRender", "traversal %s failed (no exception)",
                        stage);
    return;
  }
  ObjHeader* ex = state.pending_exception;
  std::string desc = ex->klass != nullptr ? ex->klass->descriptor : "?";
  std::string msg;
  for (VClass* k = ex->klass; k != nullptr && msg.empty(); k = k->super_class) {
    for (auto& f : k->instance_fields) {
      if (f.name == "detailMessage") {
        ObjHeader* m = nullptr;
        std::memcpy(&m, reinterpret_cast<VObject*>(ex)->field_data() + f.offset, sizeof(m));
        if (m != nullptr) msg = static_cast<VString*>(m)->ToModifiedUtf8();
        break;
      }
    }
  }
  __android_log_print(ANDROID_LOG_INFO, "NestVmRender", "traversal %s failed: %s: %s", stage,
                      desc.c_str(), msg.c_str());
  const auto& bt = state.last_throw_backtrace.get();
  for (size_t i = 0; i < bt.size() && i < 16; i++) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmRender", "  at %s", bt[i].c_str());
  }
#else
  (void)state;
  (void)stage;
#endif
}
}  // namespace

namespace {

struct GuestDrawCaptureSite {
  VObject* view = nullptr;
  int32_t origin_x = 0;
  int32_t origin_y = 0;
};

struct GuestForegroundCaptureSite {
  VObject* view = nullptr;
  int32_t origin_x = 0;
  int32_t origin_y = 0;
};

// 绘制采集 visited 集合：开放寻址 + 世代戳，Reset O(1)、线程局部复用，
// 替代每帧红黑树插入，保持「同一视图只遍历一次」的语义。
class DrawVisitedSet {
 public:
  void Reset() {
    ++generation_;
    if (generation_ == 0) {
      for (uint32_t& stamp : stamps_) stamp = 0;
      generation_ = 1;
    }
    size_ = 0;
  }
  bool Insert(VObject* key) {
    if (keys_.empty()) {
      Rehash(512);
    } else if ((size_ + 1) * 10 >= keys_.size() * 7) {
      Rehash(keys_.size() * 2);
    }
    const size_t mask = keys_.size() - 1;
    size_t slot = SlotFor(key, mask);
    while (stamps_[slot] == generation_) {
      if (keys_[slot] == key) return false;
      slot = (slot + 1) & mask;
    }
    stamps_[slot] = generation_;
    keys_[slot] = key;
    ++size_;
    return true;
  }
  bool Contains(VObject* key) const {
    if (keys_.empty()) return false;
    const size_t mask = keys_.size() - 1;
    size_t slot = SlotFor(key, mask);
    while (stamps_[slot] == generation_) {
      if (keys_[slot] == key) return true;
      slot = (slot + 1) & mask;
    }
    return false;
  }

 private:
  static size_t SlotFor(VObject* key, size_t mask) {
    uintptr_t h = reinterpret_cast<uintptr_t>(key) >> 4;
    h *= 0x9e3779b97f4a7c15ull;
    h ^= h >> 29;
    return static_cast<size_t>(h) & mask;
  }
  void Rehash(size_t capacity) {
    std::vector<VObject*> keys(capacity, nullptr);
    std::vector<uint32_t> stamps(capacity, 0);
    const size_t mask = capacity - 1;
    for (size_t i = 0; i < keys_.size(); ++i) {
      if (stamps_[i] != generation_) continue;
      VObject* key = keys_[i];
      size_t slot = SlotFor(key, mask);
      while (stamps[slot] == 1) slot = (slot + 1) & mask;
      stamps[slot] = 1;
      keys[slot] = key;
    }
    keys_ = std::move(keys);
    stamps_ = std::move(stamps);
    generation_ = 1;
  }
  std::vector<VObject*> keys_;
  std::vector<uint32_t> stamps_;
  uint32_t generation_ = 0;
  size_t size_ = 0;
};

// AOSP 显示列表（RenderNode / RecordingCanvas）语义的通用绘制路径：
// 每个 View 的 onDraw / dispatchDraw 只在自身 invalidate、布局变化或新进入
// 可视树时重新录制；未失效的子树复用上一次录制的命令流（view_draws /
// view_overlay_draws 跨帧保留），不再每帧重跑整棵视图树的 Java draw()。
// 坐标系与 ViewGroup.drawChild 一致：child 原点 = 父原点 - 父滚动 + child.mLeft/mTop。
void CollectGuestDrawSites(VObject* view, int32_t ox, int32_t oy,
                           std::vector<GuestDrawCaptureSite>* sites,
                           DrawVisitedSet* visible_views,
                           std::vector<GuestForegroundCaptureSite>* foreground_sites) {
  if (view == nullptr || view->klass == nullptr) return;
  if (ViewI(view, "mVisibility") != 0) return;  // INVISIBLE / GONE 不绘制
  // 防御 mChildren 异常环（历史脏状态/复用池残留）：已访问视图不再递归，
  // 否则每帧 CollectGuestDrawSites 会无限递归烧满 CPU。
  if (!visible_views->Insert(view)) return;
  if (GuestViewOwnsCanvasDraw(view) || GuestViewOwnsCanvasDispatchDraw(view) ||
      GuestViewOwnsCanvasDrawOverrideCached(view)) {
    sites->push_back(GuestDrawCaptureSite{view, ox, oy});
  }
  if (foreground_sites != nullptr && GuestViewHasForegroundDrawable(view)) {
    foreground_sites->push_back(GuestForegroundCaptureSite{view, ox, oy});
  }
  VField* children_field = FindInstanceField(view->klass, "mChildren");
  if (children_field == nullptr) return;
  VArray* children = reinterpret_cast<VArray*>(GetRefField(view, children_field->offset));
  if (children == nullptr) return;
  const int32_t scroll_x = ViewI(view, "mScrollX");
  const int32_t scroll_y = ViewI(view, "mScrollY");
  for (int32_t i = 0; i < children->length; i++) {
    ObjHeader* ref = nullptr;
    std::memcpy(&ref, children->data() + static_cast<size_t>(i) * 8, sizeof(ref));
    if (ref == nullptr) continue;
    VObject* child = reinterpret_cast<VObject*>(ref);
    const int32_t cx = ox - scroll_x + ViewI(child, "mLeft");
    const int32_t cy = oy - scroll_y + ViewI(child, "mTop");
    CollectGuestDrawSites(child, cx, cy, sites, visible_views, foreground_sites);
  }
}

bool SelectiveGuestDraw(VMState& state, const std::vector<VObject*>& roots,
                        Canvas* canvas, bool force_all) {
  std::vector<GuestDrawCaptureSite> sites;
  std::vector<GuestForegroundCaptureSite> foreground_sites;
  thread_local DrawVisitedSet visible_views;
  visible_views.Reset();
  for (VObject* root : roots) {
    if (root != nullptr) {
      CollectGuestDrawSites(root, 0, 0, &sites, &visible_views,
                            &foreground_sites);
    }
  }
  {
    static uintptr_t last_ah = 0;
    static int last_cnt = -1, last_isz = -1, last_cur = -1, last_kids = -1, last_sx = -999999;
    std::function<void(VObject*, int)> scan_vp = [&](VObject* v, int d) {
      if (!v || !v->klass || d > 18) return;
      if (v->klass->descriptor.find("UnitedViewPager") != std::string::npos) {
        VField* af = FindInstanceField(v->klass, "mAdapter");
        ObjHeader* ah = af ? GetRefField(v, af->offset) : nullptr;
        int cnt = -1;
        if (ah) {
          VObject* av = reinterpret_cast<VObject*>(ah);
          VField* bf = FindInstanceField(av->klass, "b");
          ObjHeader* bh = bf ? GetRefField(av, bf->offset) : nullptr;
          if (bh) {
            VField* sf = FindInstanceField(reinterpret_cast<VObject*>(bh)->klass, "size");
            if (sf) cnt = static_cast<int>(GetIField(reinterpret_cast<VObject*>(bh), sf->offset));
          }
        }
        VField* itf = FindInstanceField(v->klass, "mItems");
        ObjHeader* ih = itf ? GetRefField(v, itf->offset) : nullptr;
        int isz = -1;
        if (ih) {
          VField* sf = FindInstanceField(reinterpret_cast<VObject*>(ih)->klass, "size");
          if (sf) isz = static_cast<int>(GetIField(reinterpret_cast<VObject*>(ih), sf->offset));
        }
        int cur = ViewI(v, "mCurItem");
        int kids = ViewI(v, "mChildrenCount");
        int sx = ViewI(v, "mScrollX");
        if ((uintptr_t)ah != last_ah || cnt != last_cnt || isz != last_isz ||
            cur != last_cur || kids != last_kids || sx != last_sx) {
          last_ah = (uintptr_t)ah; last_cnt = cnt; last_isz = isz; last_cur = cur;
          last_kids = kids; last_sx = sx;
          __android_log_print(ANDROID_LOG_INFO, "NestVmVpDbg",
              "VP adapter=%p pages=%d items=%d cur=%d kids=%d scrollX=%d w=%d",
              (void*)ah, cnt, isz, cur, kids, sx,
              ViewI(v, "mRight") - ViewI(v, "mLeft"));
        }
      }
      VField* cf = FindInstanceField(v->klass, "mChildren");
      if (!cf) return;
      VArray* ch = reinterpret_cast<VArray*>(GetRefField(v, cf->offset));
      if (!ch) return;
      for (int32_t i = 0; i < ch->length && i < 64; i++) {
        ObjHeader* ref = nullptr;
        std::memcpy(&ref, ch->data() + static_cast<size_t>(i) * 8, sizeof(ref));
        if (ref) scan_vp(reinterpret_cast<VObject*>(ref), d + 1);
      }
    };
    for (VObject* root : roots) if (root) scan_vp(root, 0);
  }
  {
    static std::atomic<int> tdbg{0};
    bool interesting = false;
    for (const auto& st : sites) {
      if (st.view && st.view->klass &&
          st.view->klass->descriptor.find("TheseusAncestorLayout") != std::string::npos) interesting = true;
    }
    if (interesting && tdbg.fetch_add(1) < 4) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg", "sites=%zu:", sites.size());
      for (const auto& st : sites) {
        __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
            "  site %s l=%d t=%d r=%d b=%d orig=%d,%d scroll=%d,%d vis=%d",
            st.view->klass ? st.view->klass->descriptor.c_str() : "?",
            ViewI(st.view, "mLeft"), ViewI(st.view, "mTop"),
            ViewI(st.view, "mRight"), ViewI(st.view, "mBottom"),
            st.origin_x, st.origin_y,
            ViewI(st.view, "mScrollX"), ViewI(st.view, "mScrollY"),
            ViewI(st.view, "mVisibility"));
        if (st.view->klass && st.view->klass->descriptor.find("UnitedViewPager") != std::string::npos) {
          int cur = ViewI(st.view, "mCurItem");
          int first = ViewI(st.view, "mFirstLayout");
          int max = ViewI(st.view, "mOffscreenPageLimit");
          VField* af = FindInstanceField(st.view->klass, "mAdapter");
          ObjHeader* ah = af ? GetRefField(st.view, af->offset) : nullptr;
          VField* itf = FindInstanceField(st.view->klass, "mItems");
          ObjHeader* ih = itf ? GetRefField(st.view, itf->offset) : nullptr;
          const char* acls = ah ? reinterpret_cast<VObject*>(ah)->klass->descriptor.c_str() : "null";
          int isz = -1;
          if (ih) {
            VField* sf = FindInstanceField(reinterpret_cast<VObject*>(ih)->klass, "size");
            if (sf) isz = static_cast<int>(GetIField(reinterpret_cast<VObject*>(ih), sf->offset));
            __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                "  VP adapter=%s itemsCls=%s itemsSize=%d cur=%d first=%d max=%d",
                acls, reinterpret_cast<VObject*>(ih)->klass->descriptor.c_str(), isz, cur, first, max);
          } else {
            __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                "  VP adapter=%s items=null cur=%d first=%d max=%d", acls, cur, first, max);
          }
        }
      }
      std::function<void(VObject*, int)> dump_tree = [&](VObject* v, int d) {
        if (!v || !v->klass || d > 14) return;
        if (d <= 10) {
          __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
              "  tree d=%d %s l=%d t=%d r=%d b=%d vis=%d kids=%d",
              d, v->klass->descriptor.c_str(),
              ViewI(v, "mLeft"), ViewI(v, "mTop"),
              ViewI(v, "mRight"), ViewI(v, "mBottom"),
              ViewI(v, "mVisibility"), ViewI(v, "mChildrenCount"));
        }
        if (v->klass->descriptor.find("UnitedViewPager") != std::string::npos) {
          int cur = ViewI(v, "mCurItem");
          int first = ViewI(v, "mFirstLayout");
          int max = ViewI(v, "mOffscreenPageLimit");
          VField* af = FindInstanceField(v->klass, "mAdapter");
          ObjHeader* ah = af ? GetRefField(v, af->offset) : nullptr;
          VField* itf = FindInstanceField(v->klass, "mItems");
          ObjHeader* ih = itf ? GetRefField(v, itf->offset) : nullptr;
          const char* acls = ah ? reinterpret_cast<VObject*>(ah)->klass->descriptor.c_str() : "null";
          int isz = -1;
          if (ih) {
            VField* sf = FindInstanceField(reinterpret_cast<VObject*>(ih)->klass, "size");
            if (sf) isz = static_cast<int>(GetIField(reinterpret_cast<VObject*>(ih), sf->offset));
            __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                "  VP adapter=%s itemsCls=%s itemsSize=%d cur=%d first=%d max=%d",
                acls, reinterpret_cast<VObject*>(ih)->klass->descriptor.c_str(), isz, cur, first, max);
          } else {
            __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                "  VP adapter=%s items=null cur=%d first=%d max=%d", acls, cur, first, max);
          }
        }
        VField* cf = FindInstanceField(v->klass, "mChildren");
        if (!cf) return;
        VArray* ch = reinterpret_cast<VArray*>(GetRefField(v, cf->offset));
        if (!ch) return;
        for (int32_t i = 0; i < ch->length && i < 24; i++) {
          ObjHeader* ref = nullptr;
          std::memcpy(&ref, ch->data() + static_cast<size_t>(i) * 8, sizeof(ref));
          if (ref) dump_tree(reinterpret_cast<VObject*>(ref), d + 1);
        }
      };
      for (VObject* root : roots) {
        if (root) dump_tree(root, 0);
      }
    }
  }
  // 已不在可视树上的视图：丢弃陈旧录制（detach 的 View 不再持有显示列表）。
  for (auto it = state.guest.render.view_draws.begin(); it != state.guest.render.view_draws.end();) {
    if (!visible_views.Contains(it->first)) it = state.guest.render.view_draws.erase(it);
    else ++it;
  }
  for (auto it = state.guest.render.view_overlay_draws.begin();
       it != state.guest.render.view_overlay_draws.end();) {
    if (!visible_views.Contains(it->first)) it = state.guest.render.view_overlay_draws.erase(it);
    else ++it;
  }
  for (auto it = state.guest.render.view_foreground_draws.begin();
       it != state.guest.render.view_foreground_draws.end();) {
    if (!visible_views.Contains(it->first)) {
      it = state.guest.render.view_foreground_draws.erase(it);
    } else {
      ++it;
    }
  }
  // 脏表可能被其它 guest 线程的 invalidate()/invalidateDisplayList() 并发写入：
  // 锁内清理陈旧项并取走本帧要重录的脏标记（录制期间的新 invalidate 会重新
  // 置脏，下一帧再录，语义同 AOSP 显示列表失效）。
  std::vector<bool> site_dirty(sites.size(), false);
  {
    std::lock_guard<std::mutex> lock(state.guest.render.draw_capture_mu);
    for (auto it = state.guest.render.draw_capture_dirty.begin();
         it != state.guest.render.draw_capture_dirty.end();) {
      if (!visible_views.Contains(*it)) it = state.guest.render.draw_capture_dirty.erase(it);
      else ++it;
    }
    for (size_t i = 0; i < sites.size(); i++) {
      // AOSP：新进入可视树的 View 还没有显示列表（RenderNode 首次录制），
      // 即使没有收到显式 invalidate 也必须录制一次，否则首帧空白。
      const bool recorded =
          state.guest.render.view_draws.count(sites[i].view) != 0 ||
          state.guest.render.view_overlay_draws.count(sites[i].view) != 0;
      if (force_all || !recorded ||
          state.guest.render.draw_capture_dirty.count(sites[i].view) != 0) {
        site_dirty[i] = true;
        state.guest.render.draw_capture_dirty.erase(sites[i].view);
      }
    }
  }
  VObject* cx = WrapCanvas(state, canvas);
  if (cx == nullptr) return false;
  int captured_count = 0;
  const auto cap_t0 = std::chrono::steady_clock::now();
  for (size_t site_idx = 0; site_idx < sites.size(); ++site_idx) {
    if (!site_dirty[site_idx]) continue;
    const GuestDrawCaptureSite& site = sites[site_idx];
    const auto site_t0 = std::chrono::steady_clock::now();
    const int32_t save = canvas->Save();
    if (site.origin_x != 0 || site.origin_y != 0) {
      canvas->Translate(site.origin_x, site.origin_y);
    }
    Value darg{};
    darg.ref = cx;
    const bool owns_override = GuestViewOwnsCanvasDrawOverrideCached(site.view);
    ViewDrawCapture* override_frame = nullptr;
    if (owns_override) {
      override_frame = new ViewDrawCapture(state, site.view, canvas);
      canvas->SetDrawSink(&override_frame->tee);
    }
    const bool ok = CallVirtual(state, site.view, "draw", {"Landroid/graphics/Canvas;"}, "V",
                                &darg, 1, nullptr);
    if (override_frame != nullptr) {
      canvas->SetDrawSink(override_frame->previous);
      if (ok) {
        // 自定义 View 覆写 draw(Canvas) 通常在 super.draw 之后绘制叠层
        // （例如前景/选中遮罩），其绘制顺序晚于子 View，应作为 overlay 流。
        if (!GuestViewOwnsCanvasDraw(site.view) && !GuestViewOwnsCanvasDispatchDraw(site.view)) {
        state.guest.render.view_overlay_draws[site.view] = override_frame->recorder.stream();
          state.guest.render.view_draws.erase(site.view);
        } else {
          state.guest.render.view_draws[site.view] = override_frame->recorder.stream();
        }
      }
      delete override_frame;
    }
    if (site.view->klass != nullptr &&
        site.view->klass->descriptor.find("Compose") != std::string::npos) {
      static std::atomic<int> dbg{0};
      if (dbg.fetch_add(1) < 12) {
        auto itd = state.guest.render.view_draws.find(site.view);
        auto ito = state.guest.render.view_overlay_draws.find(site.view);
        __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                            "rec %s ok=%d l=%d t=%d r=%d b=%d vis=%d draw=%zu overlay=%zu",
                            site.view->klass->descriptor.c_str(), ok ? 1 : 0,
                            ViewI(site.view, "mLeft"), ViewI(site.view, "mTop"),
                            ViewI(site.view, "mRight"), ViewI(site.view, "mBottom"),
                            ViewI(site.view, "mVisibility"),
                            itd != state.guest.render.view_draws.end() ? itd->second.size() : 0,
                            ito != state.guest.render.view_overlay_draws.end() ? ito->second.size() : 0);
        if (ito != state.guest.render.view_overlay_draws.end()) {
          int counts[24] = {};
          int clips = 0, fills = 0, texts = 0, layers = 0, rns = 0;
          float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
          for (const auto& cmd : ito->second) {
            int op = static_cast<int>(cmd.op);
            if (op >= 0 && op < 24) counts[op]++;
            if (cmd.op == nestvm::render::DrawOp::kClipRect && clips++ < 6) {
              __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                                  "  clip %.0f,%.0f-%.0f,%.0f",
                                  cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3]);
            }
            if (cmd.op == nestvm::render::DrawOp::kFillRect) {
              fills++;
              minx = std::min(minx, std::min(cmd.f[0], cmd.f[2]));
              miny = std::min(miny, std::min(cmd.f[1], cmd.f[3]));
              maxx = std::max(maxx, std::max(cmd.f[0], cmd.f[2]));
              maxy = std::max(maxy, std::max(cmd.f[1], cmd.f[3]));
              if (fills <= 8) {
                __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                                    "  fill %.0f,%.0f-%.0f,%.0f color=%08x",
                                    cmd.f[0], cmd.f[1], cmd.f[2], cmd.f[3], cmd.color);
              }
            }
            if (cmd.op == nestvm::render::DrawOp::kDrawText) {
              texts++;
              if (texts <= 3) {
                __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                                    "  text n=%zu x=%.0f y=%.0f color=%08x",
                                    cmd.text.size(), cmd.f[0], cmd.f[1], cmd.color);
              }
            }
            if (cmd.op == nestvm::render::DrawOp::kSaveLayerAlpha) layers++;
            if (cmd.op == nestvm::render::DrawOp::kDrawRenderNode) rns++;
          }
          __android_log_print(ANDROID_LOG_INFO, "NestVmComposeDbg",
                              "  sum fills=%d texts=%d layers=%d rns=%d minmax=%.0f,%.0f-%.0f,%.0f ops(save=%d restore=%d trans=%d clip=%d grad=%d path=%d bmp=%d)",
                              fills, texts, layers, rns, minx, miny, maxx, maxy,
                              counts[1], counts[2], counts[4], counts[7], counts[17],
                              counts[21], counts[10]);
        }
      }
    }
    canvas->RestoreToCount(save);
    const long long site_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  std::chrono::steady_clock::now() - site_t0)
                                  .count();
    if (site_ms >= 6 && nestvm::runtime::PerfDiagnosticsEnabled()) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmDrawSite", "%s %lldms w=%d h=%d origin=(%d,%d)",
                          site.view->klass != nullptr ? site.view->klass->descriptor.c_str() : "?",
                          site_ms, ViewI(site.view, "mRight") - ViewI(site.view, "mLeft"),
                          ViewI(site.view, "mBottom") - ViewI(site.view, "mTop"),
                          site.origin_x, site.origin_y);
    }
    if (!ok) {
      LogTraversalFailure(state, "draw");
      state.ClearException();
      return false;
    }
    captured_count++;
  }
  // foreground 命中显示列表缓存：仅对没有 onDraw/dispatchDraw 捕获点的
  // View 单独录制 onDrawForeground（有捕获点的 View 在 View.draw 内已调用）。
  if (!foreground_sites.empty()) {
    std::set<VObject*> drawn_sites;
    for (const GuestDrawCaptureSite& site : sites) drawn_sites.insert(site.view);
    for (const GuestForegroundCaptureSite& site : foreground_sites) {
      if (drawn_sites.count(site.view) != 0) continue;
      bool dirty = false;
      {
        std::lock_guard<std::mutex> lock(state.guest.render.draw_capture_mu);
        const bool recorded =
            state.guest.render.view_foreground_draws.count(site.view) != 0;
        if (force_all || !recorded ||
            state.guest.render.draw_capture_dirty.count(site.view) != 0) {
          dirty = true;
          state.guest.render.draw_capture_dirty.erase(site.view);
        }
      }
      if (!dirty) continue;
      const int32_t save = canvas->Save();
      if (site.origin_x != 0 || site.origin_y != 0) {
        canvas->Translate(site.origin_x, site.origin_y);
      }
      Value farg{};
      farg.ref = cx;
      const bool ok = CallVirtual(state, site.view, "onDrawForeground",
                                  {"Landroid/graphics/Canvas;"}, "V", &farg, 1,
                                  nullptr);
      canvas->RestoreToCount(save);
      if (!ok) {
        if (state.pending_exception != nullptr) state.ClearException();
      }
    }
  }
  const long long cap_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - cap_t0)
                               .count();
  if (cap_ms >= 15 && nestvm::runtime::PerfDiagnosticsEnabled()) {
    __android_log_print(ANDROID_LOG_INFO, "NestVmDraw",
                        "sites=%zu captured=%d capture=%lldms force=%d",
                        sites.size(), captured_count, cap_ms, (int)force_all);
  }
  return true;
}

}  // namespace

namespace {
// AOSP View.getRootView 语义：窗口实际根是 DecorView（ViewRootImpl 进行
// measure/layout 的对象）。Activity.mContentView 可能只是 Decor 内部的
// AppCompat subDecor，其 mParent 链上还有 content 容器与 Decor；只 layout
// mContentView 会让 Decor/content 保持 0 尺寸，破坏 getRootView().getWidth()、
// window token 等依赖根视图几何的通用语义。
VObject* ResolveTraversalRoot(VObject* view) {
  if (view == nullptr) return nullptr;
  for (int depth = 0; depth < 64 && view != nullptr && view->klass != nullptr; ++depth) {
    VField* pf = FindInstanceField(view->klass, "mParent");
    if (pf == nullptr) break;
    VObject* parent = reinterpret_cast<VObject*>(GetRefField(view, pf->offset));
    if (parent == nullptr || parent->klass == nullptr) break;
    if (FindInstanceField(parent->klass, "mLeft") == nullptr) break;
    view = parent;
  }
  return view;
}
}  // namespace

bool PerformTraversals(VMState& state, VObject* content_view, int32_t width, int32_t height,
                       bool do_layout) {
  // setContentView 未调用（无 content view）时，若存在 Dialog 叠加窗口，
  // 该窗口根就是本会话唯一窗口根（AOSP 同形：Activity 可无 content）。
  if (width <= 0 || height <= 0) return false;
  if (content_view == nullptr) {
    nestvm::runtime::DialogWindowInfo probe[8] = {};
    if (nestvm::runtime::CollectDialogWindows(probe, 8) == 0) return false;
    if (!do_layout) {
      // 无主窗口内容：仅计算/绘制叠加窗口自身的自绘内容。
    }
  }

  // measure -> layout -> draw（docs 19.4；根按 EXACTLY 窗口尺寸）。
  // AOSP ViewRootImpl.performTraversals 语义：只有窗口尺寸变化或
  // requestLayout 置脏时才 performMeasure/performLayout，纯 invalidate /
  // 属性动画帧只重绘（performDraw），避免每帧全树 measure/layout。
  const auto trav_t0 = std::chrono::steady_clock::now();
  auto trav_t1 = trav_t0;
  auto trav_t2 = trav_t0;
  if (do_layout && content_view != nullptr) {
    VObject* layout_root = ResolveTraversalRoot(content_view);
    Value margs[2] = {};
    margs[0].i = MakeMeasureSpec(width, kExactly);
    margs[1].i = MakeMeasureSpec(height, kExactly);
    if (!CallVirtual(state, layout_root, "measure", {"I", "I"}, "V", margs, 2, nullptr)) {
      LogTraversalFailure(state, "measure");
      state.ClearException();
      return false;
    }
    trav_t1 = std::chrono::steady_clock::now();
    Value largs[4] = {};
    largs[2].i = width;
    largs[3].i = height;
    if (!CallVirtual(state, layout_root, "layout", {"I", "I", "I", "I"}, "V", largs, 4, nullptr)) {
      LogTraversalFailure(state, "layout");
      state.ClearException();
      return false;
    }
    DispatchViewComputeScroll(state, layout_root);
    trav_t2 = std::chrono::steady_clock::now();
  }
  ResetViewDrawCaptures();
  Canvas canvas(width, height);
  canvas.BeginFrame();  // 缝A：帧起点（命令流清零）
  const auto trav_d0 = std::chrono::steady_clock::now();
  // 显示列表缓存：只重录被 invalidate 的 app-owned 自绘视图；布局帧（do_layout）
  // 全量重录，保证位置/尺寸变化后的录制一致。
  // 只重录被 invalidate / 尺寸变化 / 新进入可视树的 app-owned 自绘视图；
  // 布局位置变化（scroll/offsetTopAndBottom）不触发重录（AOSP RenderNode 语义）。
  // AOSP：Activity 内容根与每个 Dialog/PopupWindow 都是独立窗口根，各自有
  // ViewRootImpl.performTraversals/performDraw。Dialog 内容根的 guest 自绘
  // （例如 ComposeView 的显示列表）必须和主窗口一起录制，否则只有宿主可
  // 物化的属性层可见，自绘内容整块缺失。
  std::vector<VObject*> draw_roots;
  if (content_view != nullptr) draw_roots.push_back(content_view);
  if (content_view == nullptr || do_layout) {
    nestvm::runtime::LayoutDialogWindows(state);
    if (state.HasPendingException()) state.ClearException();
  }
  nestvm::runtime::DialogWindowInfo dialog_windows[8] = {};
  const size_t dialog_count =
      nestvm::runtime::CollectDialogWindows(dialog_windows, 8);
  for (size_t i = 0; i < dialog_count; ++i) {
    if (dialog_windows[i].content != nullptr) {
      draw_roots.push_back(dialog_windows[i].content);
    }
  }
  if (!SelectiveGuestDraw(state, draw_roots, &canvas, /*force_all=*/false)) {
    return false;
  }
  const auto trav_t3 = std::chrono::steady_clock::now();
  {
    auto ms = [](auto a, auto b) {
      return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count();
    };
    long long mt = ms(trav_t0, trav_t1), lt = ms(trav_t1, trav_t2),
              dt = ms(do_layout ? trav_t2 : trav_d0, trav_t3);
    if (mt + lt + dt >= 30 && nestvm::runtime::PerfDiagnosticsEnabled()) {
      __android_log_print(ANDROID_LOG_INFO, "NestVmTrav",
                          "layout=%d measure=%lld layout=%lld draw=%lld ms",
                          (int)do_layout, mt, lt, dt);
    }
  }
  return true;
}

bool RunFirstFramePipeline(VMState& state, VObject* activity,
                           nestvm::render::RenderOutput* output,
                           int32_t width, int32_t height, const PhaseRunner& run_phase,
                           std::string* error) {
  if (activity == nullptr || output == nullptr || run_phase == nullptr) {
    if (error != nullptr) *error = "firstFrame: null activity/output/run_phase";
    return false;
  }
  // 19.6 首帧完成条件首项：launcher Activity RESUMED（驱动器在 onPostResume 后调入）。
  output->MarkCondition(nestvm::render::kActivityResumed);

  // setContentView 落点；若 Activity 未调用 setContentView 而由
  // FragmentManager 把 Fragment 视图挂入 android.R.id.content，则解析为该容器。
  VObject* content = nestvm::runtime::ResolveActivityContentView(state, activity);
  bool ok = true;
  std::string fail_reason;
  auto step = [&](const char* name, const std::function<bool(std::string*)>& body) {
    if (!ok) return;
    std::string reason;
    if (!run_phase(name, [&](std::string* r) {
          if (!body(&reason)) {
            if (r != nullptr) *r = reason;
            return false;
          }
          return true;
        })) {
      ok = false;
      fail_reason = std::string(name) + ": " + reason;
    }
  };

  // 19.6：addView -> WindowManagerGlobal addView（Guest Window attached）
  step("window.attach", [&](std::string* reason) {
    (void)reason;
    // Activity 切换：AOSP 新 Activity 窗口入栈时旧 Activity 窗口与其弹窗退到
    // 后台（不可见/失焦），当前 Activity 的弹窗保持/恢复可见并获得焦点。
    nestvm::framework::WindowManagerFor(state).HideAllActivityWindows();
    nestvm::runtime::SyncOwnerActivityWindowStates(state);
    output->MarkCondition(nestvm::render::kWindowAttached);
    // AOSP ViewRootImpl：窗口 attach 后整树收到 onAttachedToWindow +
    // onWindowVisibilityChanged(VISIBLE)。自定义导航/Pager 常在此启动控制器
    // （自定义导航视图常见形态）；异常不失败首帧。
    nestvm::runtime::SetGuestViewAttached(state, true);
    if (content != nullptr) {
      // AOSP DecorView 背景：主题 android:windowBackground 铺在内容树之后。
      // 内容根节点可能自带透明/自定义背景（如 onDraw/自定义 Drawable），
      // 主题背景仍应位于其下方；宿主快照把 mBackgroundColor 作为 drawable
      // 下层填充，因此即使根节点有 Drawable 也要补上窗口主题底色。
      ObjHeader* content_bg_drawable = nullptr;
      if (VField* bg_field = FindInstanceField(content->klass, "mBackground")) {
        content_bg_drawable = GetRefField(content, bg_field->offset);
      }
      VObject* window_decor =
          nestvm::runtime::ActivityWindowDecorForContentView(state, content);
      ObjHeader* decor_bg =
          nestvm::runtime::ActivityWindowBackgroundForContent(state, content);
      if (decor_bg == nullptr &&
          GetViewBackgroundResource(state, content) == 0 &&
          ViewI(content, "mBackgroundColor") == 0) {
        // AOSP Window 背景属于 decor；宿主开始渲染内容根后，若 decor 还没有
        // 背景则把主题 windowBackground 安装到 decor，由快照层镜像到内容根。
        VObject* bg_target = window_decor != nullptr ? window_decor : content;
        const std::string apk_path = nestvm::runtime::GetContextApkPath();
        int32_t theme = nestvm::runtime::ContextOwnThemeResId(activity);
        if (theme == 0) theme = nestvm::runtime::GetAppThemeResId();
        uint32_t bg_color = 0;
        int32_t bg_res = 0;
        bool resolved = !apk_path.empty()
            && nestvm::runtime::ResolveWindowBackgroundTheme(apk_path, theme, &bg_color, &bg_res);
        if (!resolved && content_bg_drawable == nullptr) {
          // 无显式主题/主题继承平台默认时，按平台默认浅色窗口背景兜底。
          bg_color = 0xFFF1F0F7u;
          bg_res = 0;
        }
        if (bg_res != 0) {
          // 根节点已有自定义 Drawable 时不能覆盖它（资源背景/drawable 只有一个槽）。
          if (bg_target != content || content_bg_drawable == nullptr) {
            SetViewBackgroundResource(state, bg_target, bg_res);
          }
        } else if (bg_color != 0) {
          if (VField* bg_field = FindInstanceField(bg_target->klass, "mBackgroundColor")) {
            SetIField(bg_target, bg_field->offset, static_cast<int32_t>(bg_color));
          }
        }
      }
      nestvm::framework::WindowManagerRuntime& windows =
          nestvm::framework::WindowManagerFor(state);
      windows.RegisterWindow(content,
                             nestvm::session::AppWindowType::kActivity, 0,
                             static_cast<uint32_t>(state.guest.services.vm_process_id));
      windows.UpdateBounds(content, 0, 0, width, height);
      // AOSP 窗口层级：Activity 内容窗口先于/低于同会话 Dialog 窗口；若 Dialog
      // 已在 Activity window.attach 之前 show（onCreate 内弹窗），Activity 根
      // attach 不得把输入焦点从可见 Dialog 抢回底层页面。
      if (!windows.HasVisibleDialogOrPopup()) {
        windows.SetFocus(content, true);
      }
      windows.SetVisibility(content, true);
      // AOSP ViewRootImpl 进行 measure/layout 的对象是窗口根 DecorView；
      // 内容视图只是 Decor 子树。attach 必须从 traversal root 开始，
      // 否则 Decor 与 android.R.id.content 容器保持未附着，子树中
      // getHandler()/getWindowToken()/WindowRecomposer 会拿到 null。
      VObject* attach_root = ResolveTraversalRoot(content);
      VObject* dispatch_root = attach_root != nullptr ? attach_root : content;
      nestvm::runtime::DispatchViewAttached(state, dispatch_root, true);
      nestvm::runtime::DispatchViewWindowInsets(state, dispatch_root);
    }
    // AOSP Activity.onAttachedToWindow：窗口与内容视图树 attach 后回调，
    // 应用常在此 post 首帧后的首帧布局结果/启动初始化逻辑。
    if (activity != nullptr) {
      Value attached_out{};
      if (!CallVirtual(state, activity, "onAttachedToWindow", {}, "V", nullptr, 0,
                       &attached_out)) {
        state.ClearException();
      }
    }
    return true;
  });
  // 19.6/19.4：performTraversals measure->layout->draw -> 缝A draw 命令流
  step("firstFrame.traversal", [&](std::string* reason) {
    if (content == nullptr) {
      nestvm::runtime::DialogWindowInfo dialogs[8] = {};
      if (nestvm::runtime::CollectDialogWindows(dialogs, 8) == 0) {
        *reason = "no content view (setContentView not called)";
        return false;
      }
      // AOSP：Activity 主题窗口可无 content，前景窗口是 Dialog 叠加层
      // （如隐私弹框）。此时对登记窗口执行 measure/layout 并由快照导出。
      nestvm::runtime::LayoutDialogWindows(state);
      if (state.HasPendingException()) state.ClearException();
      output->MarkCondition(nestvm::render::kTraversalComplete);
      return true;
    }
    // 框架呈现优先（桥接语义）：某个 View 的 measure/layout/draw 因本 VM 尚缺
    // 面失败（PAG/字体等）时，不得让整窗不出画——清异常后照常 present 现有树，
    // 宿主物化器按已落字段渲染（无网络也有基础界面）。后续 session tick 随缺失
    // 面补齐逐轮收敛。
    bool traversed = PerformTraversals(state, content, width, height);
    if (!traversed) {
      state.ClearException();
#if defined(__ANDROID__)
      __android_log_print(ANDROID_LOG_INFO, "NestVmRender",
                          "traversal degraded: present without full measure/layout");
#endif
    } else {
      // addContentView 覆盖层面（decor content 叠放）：窗口原点重排（尽力）
      if (!LayoutAddedContentViews(state, activity, width, height)) {
        state.ClearException();
      }
      // AOSP performTraversals：layout 后 dispatchOnGlobalLayout + dispatchOnPreDraw
      // （监听器可能同步产生新 View，需在 draw/present 前再走一轮 measure/layout）。
      // 第一轮 measure/layout 已处理完构造期 requestLayout；清掉全局脏位后
      // 再派发 globalLayout/preDraw，只有监听器确实又请求了布局才重跑整树
      // traversal（首帧关键路径上省掉一次无谓的全树 measure/layout/draw）。
      (void)nestvm::runtime::TakeGuestLayoutRequest(state);
      nestvm::runtime::DispatchViewTreeGlobalLayout(state, content);
      if (state.HasPendingException()) state.ClearException();
      nestvm::runtime::DispatchViewTreePreDraw(state, content);
      if (state.HasPendingException()) state.ClearException();
      if (nestvm::runtime::TakeGuestLayoutRequest(state)) {
        if (!PerformTraversals(state, content, width, height)) {
          state.ClearException();
        }
      }
      // AOSP ViewRootImpl.performTraversals：首帧布局结束后，若窗口根仍无焦点，
      // 向根请求默认焦点（View.FOCUS_DOWN），由 ViewGroup 焦点遍历选中首个
      // 可聚焦后代。应用在 onStart 等布局前请求的焦点此时才有子项可聚焦。
      VObject* focus_root = ResolveTraversalRoot(content);
      if (focus_root != nullptr) {
        Value focused{};
        bool has_focus = CallVirtual(state, focus_root, "findFocus", {},
                                     "Landroid/view/View;", nullptr, 0, &focused);
        if (!has_focus) {
          state.ClearException();
        } else if (focused.ref == nullptr) {
          Value focus_args[1] = {};
          focus_args[0].i = 130;  // View.FOCUS_DOWN
          Value focus_result{};
          if (!CallVirtual(state, focus_root, "requestFocus", {"I"}, "Z",
                           focus_args, 1, &focus_result)) {
            state.ClearException();
          }
        }
      }
    }
#if defined(__ANDROID__)
    // 布局收敛诊断：首帧后打一次"可见但高度塌缩"的节点清单。
    static std::atomic<bool> tiny_dumped{false};
    if (!tiny_dumped.exchange(true, std::memory_order_relaxed)) {
      int budget = 4000;
      int small = 0;
      DumpTinyViews(content, 0, &budget, &small);
      NESTVM_VERBOSE_LOGI("NestVmMeasure", "tiny list done count=%d", small);
      VObject* appbar = FindViewByClass(content, "AppBarLayout", 0);
      int subtree_budget = 120;
      NESTVM_VERBOSE_LOGI("NestVmMeasure", "appbar subtree root=%s",
                          appbar != nullptr ? "found" : "fallback-content");
      DumpViewSubtree(appbar != nullptr ? appbar : content, 0, &subtree_budget);
    }
#endif
    output->MarkCondition(nestvm::render::kTraversalComplete);
    return true;
  });
  // 19.6：HWUI/RenderThread submit（render submitted）
  step("firstFrame.submit", [&](std::string* reason) {
    (void)reason;
    output->MarkCondition(nestvm::render::kRenderSubmitted);
    return true;
  });
  // 19.6：桥轨 present（缝A/缝B）：draw 命令流 + View 树快照 -> PresentViewTree
  // （宿主物化器消费面；自绘位图轨已退役，桥轨是唯一 present 形制）。
  step("firstFrame.present", [&](std::string* reason) {
    nestvm::render::ViewTreeExporterFn exporter =
        nestvm::render::GetViewTreeExporter();
    if (exporter == nullptr) {
      *reason = "view tree exporter not registered (link ui_bridge_protocol)";
      return false;
    }
    if (!exporter(&state, content, width, height, output)) {
      *reason = "view tree export/present rejected";
      return false;
    }
    return true;
  });
  // 19.6：frame-present callback -> mark first guest frame
  step("firstFrame.marked", [&](std::string* reason) {
    if (!output->first_frame_marked()) {
      *reason = "first frame conditions incomplete";
      return false;
    }
    // AOSP ViewRootImpl.handleWindowFocusChanged 在首帧呈现之后才派发；
    // 把焦点回调 + 其触发的再布局移出首帧可见关键路径，由宿主在帧入队后
    // 调用 RunPostFirstFrameFocusDispatch 补跑（新视图随后由 session tick
    // diff present 出画）。这样旧 Activity 画面（如开屏广告“跳过N”）不会
    // 被新 Activity 的焦点回调/二次 traversal 拖住而迟迟不消失。
    return true;
  });

  if (!ok) {
    if (error != nullptr) *error = fail_reason;
    return false;
  }
  return true;
}

void RunPostFirstFrameFocusDispatch(VMState& state, VObject* activity, VObject* content,
                                    int32_t width, int32_t height) {
  if (activity == nullptr) return;
  const auto t0 = std::chrono::steady_clock::now();
  // AOSP ViewRootImpl.handleWindowFocusChanged：首帧后窗口获得焦点，
  // Activity/View 树收到 onWindowFocusChanged(true)，hasWindowFocus() 变真。
  // app 常以此为数据加载闸门；回调异常不影响已呈现的首帧。
  nestvm::runtime::SetGuestWindowFocused(state, true);
  Value focus_args[1] = {};
  focus_args[0].i = 1;
  Value focus_out{};
  if (!CallVirtual(state, activity, "onWindowFocusChanged", {"Z"}, "V", focus_args, 1,
                   &focus_out)) {
    state.ClearException();
  }
  if (content != nullptr &&
      !nestvm::runtime::DispatchWindowFocusChanged(state, content, true)) {
    state.ClearException();
  }
  // 焦点回调里常注册 OnGlobalLayoutListener/创建内容：焦点派发后仅当确实
  // 请求了布局才再走一轮 traversal，新视图在后续 session tick 的 diff present 出画。
  if (content != nullptr) {
    (void)nestvm::runtime::TakeGuestLayoutRequest(state);
    nestvm::runtime::DispatchViewTreeGlobalLayout(state, content);
    if (state.HasPendingException()) state.ClearException();
    if (nestvm::runtime::TakeGuestLayoutRequest(state)) {
      if (!PerformTraversals(state, content, width, height)) {
        state.ClearException();
      }
    }
  }
#if defined(__ANDROID__)
  const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - t0).count();
  NESTVM_DEBUG_LOGI("NestVmProgress",
                      "postframe.focus ok (%lld ms)", ms);
#endif
}

}  // namespace nestvm::framework
